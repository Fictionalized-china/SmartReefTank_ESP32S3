/**
 * SmartReefTank CloudTask.
 *
 * WiFi, HTTPS upload, command polling, and SoftAP setup portal.
 */

#include "cloud_task.h"
#include "ble_task.h"
#include "protocol_cmd.h"
#include "reef_types.h"
#include "actuator.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_heap_caps.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include <string.h>
#include <stdlib.h>

static const char *TAG = "cloud";

extern const char root_cert_pem_start[] asm("_binary_root_cert_pem_start");

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

#define CONFIG_AP_SSID "SmartReefTank-Setup"
#define CONFIG_AP_PASS "12345678"
#define CLOUD_CMD_DEDUP_MS 10000
#define CLOUD_HTTP_TIMEOUT_MS 25000
#define CLOUD_HTTP_RETRY_COUNT 2
#define CLOUD_HTTP_RETRY_DELAY_MS 800
#define CLOUD_ACK_TIMEOUT_MS 6000
#define CLOUD_ACK_RETRY_COUNT 2

static EventGroupHandle_t s_wifi_event_group = NULL;
static uint8_t s_wifi_connected = 0;
static uint8_t s_cloud_ok = 0;
static uint8_t s_config_ap_active = 0;
static uint8_t s_config_ap_stop_pending = 0;
static char s_ip_string[16] = "0.0.0.0";
static char s_ap_ip_string[16] = "192.168.4.1";
static httpd_handle_t s_config_httpd = NULL;
static esp_netif_t *s_ap_netif = NULL;
static TickType_t s_config_ap_stop_at = 0;
static uint32_t s_last_cmd_hash = 0;
static TickType_t s_last_cmd_seen_at = 0;

static upload_record_t *s_upload_cache = NULL;
static uint16_t s_cache_head = 0;
static uint16_t s_cache_count = 0;
static uint8_t s_cache_dirty = 0;

typedef struct {
    char *buf;
    size_t size;
    size_t len;
} http_resp_buf_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id != HTTP_EVENT_ON_DATA || !evt->user_data || !evt->data) {
        return ESP_OK;
    }

    http_resp_buf_t *resp = (http_resp_buf_t *)evt->user_data;
    if (!resp->buf || resp->size == 0 || resp->len >= resp->size - 1) {
        return ESP_OK;
    }

    size_t copy_len = (size_t)evt->data_len;
    size_t room = resp->size - 1 - resp->len;
    if (copy_len > room) copy_len = room;

    memcpy(resp->buf + resp->len, evt->data, copy_len);
    resp->len += copy_len;
    resp->buf[resp->len] = 0;
    return ESP_OK;
}

static void cache_init(void)
{
    if (s_upload_cache) return;

    s_upload_cache = heap_caps_calloc(UPLOAD_CACHE_SIZE,
                                      sizeof(upload_record_t),
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_upload_cache) {
        ESP_LOGW(TAG, "Upload cache disabled, PSRAM allocation failed");
    }
}

static uint32_t fnv1a32(const char *text)
{
    uint32_t hash = 2166136261u;
    while (text && *text) {
        hash ^= (uint8_t)*text++;
        hash *= 16777619u;
    }
    return hash;
}

static esp_err_t config_http_get(httpd_req_t *req)
{
    static const char html[] =
        "<!doctype html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>SmartReefTank Setup</title></head>"
        "<body style='font-family:sans-serif;max-width:360px;margin:40px auto'>"
        "<h2>SmartReefTank WiFi</h2>"
        "<form method='post' action='/save'>"
        "<p><input name='ssid' placeholder='WiFi SSID' maxlength='32' style='width:100%;font-size:18px'></p>"
        "<p><input name='pass' placeholder='WiFi Password' maxlength='64' type='password' style='width:100%;font-size:18px'></p>"
        "<p><button style='font-size:18px;width:100%'>Save</button></p>"
        "</form></body></html>";

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

static void url_decode(char *s)
{
    char *src = s;
    char *dst = s;
    while (*src) {
        if (*src == '+') {
            *dst++ = ' ';
            src++;
        } else if (*src == '%' && src[1] && src[2]) {
            char hex[3] = {src[1], src[2], 0};
            *dst++ = (char)strtol(hex, NULL, 16);
            src += 3;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = 0;
}

static void form_get_value(const char *body, const char *key,
                           char *out, size_t out_size)
{
    char pattern[16];
    snprintf(pattern, sizeof(pattern), "%s=", key);
    const char *start = strstr(body, pattern);
    if (!start) {
        out[0] = 0;
        return;
    }

    start += strlen(pattern);
    const char *end = strchr(start, '&');
    size_t len = end ? (size_t)(end - start) : strlen(start);
    if (len >= out_size) len = out_size - 1;
    memcpy(out, start, len);
    out[len] = 0;
    url_decode(out);
}

static esp_err_t config_http_save(httpd_req_t *req)
{
    char body[160] = {0};
    int received = httpd_req_recv(req, body, sizeof(body) - 1);
    if (received <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No body");
        return ESP_FAIL;
    }
    body[received] = 0;

    char ssid[33];
    char pass[65];
    form_get_value(body, "ssid", ssid, sizeof(ssid));
    form_get_value(body, "pass", pass, sizeof(pass));

    if (ssid[0] == 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "SSID required");
        return ESP_FAIL;
    }

    strncpy(g_config.wifi_ssid, ssid, sizeof(g_config.wifi_ssid) - 1);
    g_config.wifi_ssid[sizeof(g_config.wifi_ssid) - 1] = 0;
    strncpy(g_config.wifi_pass, pass, sizeof(g_config.wifi_pass) - 1);
    g_config.wifi_pass[sizeof(g_config.wifi_pass) - 1] = 0;
    g_config_dirty = true;

    if (g_storage_queue) {
        storage_msg_t msg = {.type = STORAGE_SAVE_CONFIG};
        xQueueSend(g_storage_queue, &msg, 0);
    }

    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr(req, "<html><body><h2>Saved</h2><p>Device will reconnect.</p></body></html>");

    wifi_config_t sta_cfg = {0};
    strncpy((char *)sta_cfg.sta.ssid, g_config.wifi_ssid, sizeof(sta_cfg.sta.ssid) - 1);
    strncpy((char *)sta_cfg.sta.password, g_config.wifi_pass, sizeof(sta_cfg.sta.password) - 1);
    esp_wifi_set_config(WIFI_IF_STA, &sta_cfg);
    esp_wifi_connect();

    s_config_ap_stop_pending = 1;
    s_config_ap_stop_at = xTaskGetTickCount() + pdMS_TO_TICKS(5000);
    return ESP_OK;
}

static void config_http_start(void)
{
    if (s_config_httpd) return;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.lru_purge_enable = true;

    if (httpd_start(&s_config_httpd, &cfg) == ESP_OK) {
        httpd_uri_t root = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = config_http_get,
        };
        httpd_uri_t save = {
            .uri = "/save",
            .method = HTTP_POST,
            .handler = config_http_save,
        };
        httpd_register_uri_handler(s_config_httpd, &root);
        httpd_register_uri_handler(s_config_httpd, &save);
    }
}

static void config_http_stop(void)
{
    if (!s_config_httpd) return;
    httpd_stop(s_config_httpd);
    s_config_httpd = NULL;
}

static void wifi_event_handler(void *arg,
                               esp_event_base_t event_base,
                               int32_t event_id,
                               void *event_data)
{
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            esp_wifi_connect();
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            s_wifi_connected = 0;
            s_cloud_ok = 0;
            strncpy(s_ip_string, "0.0.0.0", sizeof(s_ip_string));
            xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
            ESP_LOGW(TAG, "WiFi disconnected, reconnecting...");
            esp_wifi_connect();
        }
    } else if (event_base == IP_EVENT &&
               event_id == IP_EVENT_STA_GOT_IP) {
        s_wifi_connected = 1;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        esp_ip4addr_ntoa(&event->ip_info.ip, s_ip_string, sizeof(s_ip_string));
        ESP_LOGI(TAG, "WiFi connected! IP: " IPSTR,
                 IP2STR(&event->ip_info.ip));
        if (s_config_ap_active) {
            s_config_ap_stop_pending = 1;
            s_config_ap_stop_at = xTaskGetTickCount() + pdMS_TO_TICKS(3000);
        }
    }
}

void cloud_init_wifi(void)
{
    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();

    if (s_ap_netif) {
        esp_netif_ip_info_t ap_ip;
        if (esp_netif_get_ip_info(s_ap_netif, &ap_ip) == ESP_OK) {
            esp_ip4addr_ntoa(&ap_ip.ip, s_ap_ip_string, sizeof(s_ap_ip_string));
        }
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID,
        &wifi_event_handler, NULL, &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP,
        &wifi_event_handler, NULL, &instance_got_ip));

    wifi_config_t wifi_cfg = {0};
    strncpy((char *)wifi_cfg.sta.ssid, g_config.wifi_ssid,
            sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, g_config.wifi_pass,
            sizeof(wifi_cfg.sta.password) - 1);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    ESP_LOGI(TAG, "WiFi initializing (SSID: %s)...", wifi_cfg.sta.ssid);

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE, pdFALSE, pdMS_TO_TICKS(3000));

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "WiFi ready");
    } else {
        ESP_LOGW(TAG, "WiFi connect timeout, continuing with BLE local control");
    }
}

bool cloud_is_wifi_connected(void)
{
    return s_wifi_connected != 0;
}

bool cloud_is_cloud_ok(void)
{
    return s_cloud_ok != 0;
}

bool cloud_is_config_ap_active(void)
{
    return s_config_ap_active != 0;
}

const char *cloud_get_ip_string(void)
{
    return s_ip_string;
}

const char *cloud_get_config_ap_ip_string(void)
{
    return s_ap_ip_string;
}

void cloud_start_config_ap(void)
{
    if (s_config_ap_active) return;

    wifi_config_t ap_cfg = {0};
    strncpy((char *)ap_cfg.ap.ssid, CONFIG_AP_SSID, sizeof(ap_cfg.ap.ssid) - 1);
    strncpy((char *)ap_cfg.ap.password, CONFIG_AP_PASS, sizeof(ap_cfg.ap.password) - 1);
    ap_cfg.ap.ssid_len = strlen(CONFIG_AP_SSID);
    ap_cfg.ap.channel = 6;
    ap_cfg.ap.max_connection = 2;
    ap_cfg.ap.authmode = WIFI_AUTH_WPA_WPA2_PSK;

    if (esp_wifi_set_mode(WIFI_MODE_APSTA) == ESP_OK &&
        esp_wifi_set_config(WIFI_IF_AP, &ap_cfg) == ESP_OK) {
        s_config_ap_active = 1;
        s_config_ap_stop_pending = 0;
        config_http_start();
        ESP_LOGI(TAG, "Config AP started: %s (%s)", CONFIG_AP_SSID, s_ap_ip_string);
    } else {
        ESP_LOGW(TAG, "Failed to start config AP");
    }
}

void cloud_stop_config_ap(void)
{
    if (!s_config_ap_active && !s_config_httpd) return;

    if (esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK) {
        config_http_stop();
        s_config_ap_active = 0;
        s_config_ap_stop_pending = 0;
        ESP_LOGI(TAG, "Config AP stopped");
    }
}

void cloud_gen_regcode(void)
{
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));

    snprintf(g_device_id, sizeof(g_device_id),
             "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    uint16_t crc = 0xFFFF;
    for (int i = 0; i < 6; i++) {
        crc ^= mac[i];
        for (int j = 0; j < 8; j++) {
            if (crc & 0x0001) crc = (crc >> 1) ^ 0xA001;
            else crc >>= 1;
        }
    }

    uint32_t code = crc % 1000000;
    snprintf(g_reg_code, sizeof(g_reg_code), "%06lu", (unsigned long)code);

    ESP_LOGI(TAG, "Device ID: %s, RegCode: %s", g_device_id, g_reg_code);
}

static esp_err_t https_post_ex(const char *path, const char *json_body,
                               char *response, size_t resp_size,
                               int timeout_ms, int retry_count)
{
    char url[256];
    snprintf(url, sizeof(url), "https://%s%s", CLOUD_API_HOST, path);

    esp_err_t err = ESP_FAIL;
    int status = 0;
    for (int attempt = 1; attempt <= retry_count; attempt++) {
        http_resp_buf_t resp = {
            .buf = response,
            .size = response ? resp_size : 0,
            .len = 0,
        };
        if (response && resp_size > 0) response[0] = 0;

        esp_http_client_config_t cfg = {
            .url = url,
            .method = HTTP_METHOD_POST,
            .timeout_ms = timeout_ms,
            .cert_pem = root_cert_pem_start,
            .addr_type = HTTP_ADDR_TYPE_INET,
            .buffer_size = 512,
            .buffer_size_tx = 512,
            .event_handler = http_event_handler,
            .user_data = &resp,
        };

        esp_http_client_handle_t client = esp_http_client_init(&cfg);
        if (!client) {
            err = ESP_ERR_NO_MEM;
            status = 0;
        } else {
            esp_http_client_set_header(client, "Content-Type", "application/json");
            esp_http_client_set_header(client, "X-API-Key", CLOUD_API_KEY);
            esp_http_client_set_post_field(client, json_body, (int)strlen(json_body));

            err = esp_http_client_perform(client);
            status = esp_http_client_get_status_code(client);

            if (err == ESP_OK && status == 200) {
                esp_http_client_cleanup(client);
                ESP_LOGI(TAG, "POST %s ok status=%d attempt=%d", path, status, attempt);
                s_cloud_ok = 1;
                return ESP_OK;
            }

            esp_http_client_cleanup(client);
        }

        ESP_LOGW(TAG, "POST %s attempt %d/%d failed err=%s status=%d heap_int=%lu heap_psram=%lu",
                 path, attempt, retry_count, esp_err_to_name(err), status,
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

        if (attempt < retry_count) {
            vTaskDelay(pdMS_TO_TICKS(CLOUD_HTTP_RETRY_DELAY_MS));
        }
    }

    s_cloud_ok = 0;
    return ESP_FAIL;
}

static esp_err_t https_post(const char *path, const char *json_body,
                            char *response, size_t resp_size)
{
    return https_post_ex(path, json_body, response, resp_size,
                         CLOUD_HTTP_TIMEOUT_MS, CLOUD_HTTP_RETRY_COUNT);
}

static esp_err_t https_ack(void)
{
    return https_post_ex(CLOUD_API_ACK_PATH, "{}", NULL, 0,
                         CLOUD_ACK_TIMEOUT_MS, CLOUD_ACK_RETRY_COUNT);
}

static esp_err_t https_get(const char *path, char *response, size_t resp_size)
{
    char url[256];
    snprintf(url, sizeof(url), "https://%s%s", CLOUD_API_HOST, path);

    esp_err_t err = ESP_FAIL;
    int status = 0;
    for (int attempt = 1; attempt <= CLOUD_HTTP_RETRY_COUNT; attempt++) {
        http_resp_buf_t resp = {
            .buf = response,
            .size = response ? resp_size : 0,
            .len = 0,
        };
        if (response && resp_size > 0) response[0] = 0;

        esp_http_client_config_t cfg = {
            .url = url,
            .method = HTTP_METHOD_GET,
            .timeout_ms = CLOUD_HTTP_TIMEOUT_MS,
            .cert_pem = root_cert_pem_start,
            .addr_type = HTTP_ADDR_TYPE_INET,
            .buffer_size = 512,
            .buffer_size_tx = 512,
            .event_handler = http_event_handler,
            .user_data = &resp,
        };

        esp_http_client_handle_t client = esp_http_client_init(&cfg);
        if (!client) {
            err = ESP_ERR_NO_MEM;
            status = 0;
        } else {
            esp_http_client_set_header(client, "X-API-Key", CLOUD_API_KEY);

            err = esp_http_client_perform(client);
            status = esp_http_client_get_status_code(client);

            if (err == ESP_OK && status == 200) {
                esp_http_client_cleanup(client);
                ESP_LOGI(TAG, "GET %s ok status=%d attempt=%d", path, status, attempt);
                s_cloud_ok = 1;
                return ESP_OK;
            }

            esp_http_client_cleanup(client);
        }

        ESP_LOGW(TAG, "GET %s attempt %d/%d failed err=%s status=%d heap_int=%lu heap_psram=%lu",
                 path, attempt, CLOUD_HTTP_RETRY_COUNT, esp_err_to_name(err), status,
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

        if (attempt < CLOUD_HTTP_RETRY_COUNT) {
            vTaskDelay(pdMS_TO_TICKS(CLOUD_HTTP_RETRY_DELAY_MS));
        }
    }

    s_cloud_ok = 0;
    return ESP_FAIL;
}

static void cache_add(const char *json)
{
    if (!s_upload_cache) return;

    if (s_cache_count >= UPLOAD_CACHE_SIZE) {
        s_cache_head = (s_cache_head + 1) % UPLOAD_CACHE_SIZE;
        s_cache_count = UPLOAD_CACHE_SIZE;
    }

    uint16_t idx = (s_cache_head + s_cache_count) % UPLOAD_CACHE_SIZE;
    strncpy(s_upload_cache[idx].json, json,
            sizeof(s_upload_cache[idx].json) - 1);
    s_upload_cache[idx].json[sizeof(s_upload_cache[idx].json) - 1] = 0;
    s_upload_cache[idx].ts = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    s_cache_count++;
    s_cache_dirty = 1;
}

static void cache_flush(void)
{
    if (!s_upload_cache) return;
    if (s_cache_count == 0 || !s_cache_dirty) return;

    ESP_LOGI(TAG, "Flushing %d cached uploads...", s_cache_count);

    uint16_t flushed = 0;
    for (uint16_t i = 0; i < s_cache_count; i++) {
        uint16_t idx = (s_cache_head + i) % UPLOAD_CACHE_SIZE;
        if (https_post(CLOUD_API_UPLOAD_PATH,
                       s_upload_cache[idx].json, NULL, 0) == ESP_OK) {
            flushed++;
        } else {
            break;
        }
    }

    if (flushed > 0) {
        s_cache_head = (s_cache_head + flushed) % UPLOAD_CACHE_SIZE;
        s_cache_count -= flushed;
        ESP_LOGI(TAG, "Flushed %d uploads, %d remaining",
                 flushed, s_cache_count);
    }

    if (s_cache_count == 0) s_cache_dirty = 0;
}

static void handle_command_response(const char *response, TickType_t now)
{
    cloud_cmd_t cmd;
    if (!response || response[0] == 0) return;

    ESP_LOGI(TAG, "Command poll body: %s", response);

    if (!protocol_parse_command(response, &cmd)) {
        ESP_LOGI(TAG, "Command poll has no executable command");
        return;
    }

    ESP_LOGI(TAG, "Command received: %s raw=%s",
             protocol_cmd_name(cmd.cmd_id), response);

    uint32_t cmd_hash = fnv1a32(response);
    bool duplicate = cmd_hash == s_last_cmd_hash &&
        (now - s_last_cmd_seen_at) < pdMS_TO_TICKS(CLOUD_CMD_DEDUP_MS);

    if (duplicate) {
        ESP_LOGI(TAG, "Command duplicate, ack only: %s",
                 protocol_cmd_name(cmd.cmd_id));
        https_ack();
    } else if (g_command_queue &&
               xQueueSend(g_command_queue, &cmd, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_last_cmd_hash = cmd_hash;
        s_last_cmd_seen_at = now;
        ESP_LOGI(TAG, "Command queued: %s",
                 protocol_cmd_name(cmd.cmd_id));
        https_ack();
    } else {
        ESP_LOGW(TAG, "Command queue full, ack skipped");
    }
}

void cloud_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task started (Core %d)", xPortGetCoreID());
    cache_init();

    TickType_t last_upload = xTaskGetTickCount();
    TickType_t last_cmd_poll = xTaskGetTickCount();

    while (1) {
        if (s_config_ap_stop_pending &&
            (int32_t)(xTaskGetTickCount() - s_config_ap_stop_at) >= 0) {
            cloud_stop_config_ap();
        }

        if (!s_wifi_connected) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        TickType_t now = xTaskGetTickCount();

        if (g_cloud_upload_now ||
            (now - last_upload) >= pdMS_TO_TICKS(CLOUD_UPLOAD_INTERVAL_MS)) {
            g_cloud_upload_now = false;
            last_upload = now;

            char json[768] = {0};
            protocol_build_upload_json(
                &g_latest_sensor,
                actuator_get_status(),
                &g_config,
                json, sizeof(json));

            if (https_post(CLOUD_API_UPLOAD_PATH, json, NULL, 0) == ESP_OK) {
                cache_flush();
            } else {
                cache_add(json);
                ESP_LOGW(TAG, "Upload failed, cached (%d/%d)",
                         s_cache_count, UPLOAD_CACHE_SIZE);
            }
        }

        if (!ble_is_connected() &&
            (now - last_cmd_poll) >= pdMS_TO_TICKS(CLOUD_CMD_POLL_INTERVAL_MS)) {
            last_cmd_poll = now;

            char response[256] = {0};
            if (https_get(CLOUD_API_CMD_PATH, response, sizeof(response)) == ESP_OK) {
                handle_command_response(response, now);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
