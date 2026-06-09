#include "ble_task.h"
#include "protocol_cmd.h"
#include "reef_types.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/ble_gatt.h"
#include "host/ble_gap.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "os/os_mbuf.h"
#include "esp_timer.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "ble";

/* 0000fff0-0000-1000-8000-00805f9b34fb */
static const ble_uuid128_t SVC_UUID =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
                     0x00, 0x10, 0x00, 0x00, 0xf0, 0xff, 0x00, 0x00);
static const ble_uuid128_t CMD_UUID =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
                     0x00, 0x10, 0x00, 0x00, 0xf1, 0xff, 0x00, 0x00);
static const ble_uuid128_t STATUS_UUID =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
                     0x00, 0x10, 0x00, 0x00, 0xf2, 0xff, 0x00, 0x00);
static const ble_uuid128_t IDENT_UUID =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
                     0x00, 0x10, 0x00, 0x00, 0xf3, 0xff, 0x00, 0x00);

static uint8_t s_connected = 0;
static uint8_t s_own_addr_type;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_status_val_handle;
static bool s_status_notify_enabled = false;
static int64_t s_last_notify_us = 0;

void ble_store_config_init(void);

bool ble_is_connected(void)
{
    return s_connected != 0;
}

static uint8_t build_status_packet(uint8_t *buf, size_t size)
{
    static uint8_t seq = 0;
    if (!buf || size < 11) return 0;

    int16_t temp_x10 = (int16_t)(g_latest_sensor.temperature * 10.0f);
    uint16_t ph_x100 = (uint16_t)(g_latest_sensor.ph_value * 100.0f);
    uint8_t flags = 0;
    if (g_actuator_status.relay_light) flags |= 0x01;
    if (g_actuator_status.relay_heater) flags |= 0x02;
    if (g_actuator_status.relay_pump) flags |= 0x04;

    buf[0] = 'S';
    buf[1] = 1;
    buf[2] = (uint8_t)(temp_x10 & 0xff);
    buf[3] = (uint8_t)((temp_x10 >> 8) & 0xff);
    buf[4] = (uint8_t)(ph_x100 & 0xff);
    buf[5] = (uint8_t)((ph_x100 >> 8) & 0xff);
    buf[6] = g_latest_sensor.water_ok ? 1 : 0;
    buf[7] = flags;
    buf[8] = g_config.ctrl_mode ? 1 : 0;
    buf[9] = g_config.alarm_enable ? 1 : 0;
    buf[10] = seq++;
    return 11;
}

static int append_status(struct os_mbuf *om)
{
    uint8_t packet[11];
    uint8_t len = build_status_packet(packet, sizeof(packet));
    if (len == 0) return BLE_ATT_ERR_UNLIKELY;
    return os_mbuf_append(om, packet, len) == 0 ?
        0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int append_identity(struct os_mbuf *om)
{
    char text[24];
    int n = snprintf(text, sizeof(text), "I%s,%s", g_device_id, g_reg_code);
    if (n < 0) return BLE_ATT_ERR_UNLIKELY;
    if (n >= (int)sizeof(text)) n = sizeof(text) - 1;
    return os_mbuf_append(om, text, (uint16_t)n) == 0 ?
        0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

void ble_notify_status(void)
{
    if (!s_connected || !s_status_notify_enabled ||
        s_conn_handle == BLE_HS_CONN_HANDLE_NONE || s_status_val_handle == 0) {
        return;
    }

    int64_t now = esp_timer_get_time();
    if (now - s_last_notify_us < 500000) {
        return;
    }
    s_last_notify_us = now;

    uint8_t packet[11];
    uint8_t len = build_status_packet(packet, sizeof(packet));
    if (len == 0) return;

    struct os_mbuf *om = os_msys_get_pkthdr((uint16_t)len, 0);
    if (!om) {
        ESP_LOGW(TAG, "BLE notify skipped, no mbuf");
        return;
    }

    if (os_mbuf_append(om, packet, len) != 0) {
        os_mbuf_free_chain(om);
        return;
    }

    int rc = ble_gatts_notify_custom(s_conn_handle, s_status_val_handle, om);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE notify failed: %d", rc);
    }
}

static int handle_command_write(struct ble_gatt_access_ctxt *ctxt)
{
    char json[128];
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len >= sizeof(json)) len = sizeof(json) - 1;

    int rc = ble_hs_mbuf_to_flat(ctxt->om, json, len, NULL);
    if (rc != 0) return BLE_ATT_ERR_UNLIKELY;
    json[len] = 0;

    cloud_cmd_t cmd;
    if (!protocol_parse_command(json, &cmd)) {
        ESP_LOGW(TAG, "Invalid BLE command: %s", json);
        return BLE_ATT_ERR_UNLIKELY;
    }

    ESP_LOGI(TAG, "BLE command received: %s raw=%s",
             protocol_cmd_name(cmd.cmd_id), json);

    if (!g_command_queue ||
        xQueueSend(g_command_queue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGW(TAG, "Command queue full for BLE command");
        return BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    ble_notify_status();

    return 0;
}

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    const ble_uuid_t *uuid = ctxt->chr->uuid;
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ble_uuid_cmp(uuid, &CMD_UUID.u) == 0 &&
        ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return handle_command_write(ctxt);
    }

    if (ble_uuid_cmp(uuid, &STATUS_UUID.u) == 0 &&
        ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        return append_status(ctxt->om);
    }

    if (ble_uuid_cmp(uuid, &IDENT_UUID.u) == 0 &&
        ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        return append_identity(ctxt->om);
    }

    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &SVC_UUID.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &CMD_UUID.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &STATUS_UUID.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_status_val_handle,
            },
            {
                .uuid = &IDENT_UUID.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_READ,
            },
            {0}
        },
    },
    {0}
};

static void start_advertising(void);

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        s_connected = event->connect.status == 0;
        s_conn_handle = s_connected ? event->connect.conn_handle :
                                      BLE_HS_CONN_HANDLE_NONE;
        s_status_notify_enabled = false;
        ESP_LOGI(TAG, "BLE %s", s_connected ? "connected" : "connect failed");
        if (!s_connected) start_advertising();
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        s_connected = 0;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_status_notify_enabled = false;
        ESP_LOGI(TAG, "BLE disconnected");
        start_advertising();
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_status_val_handle) {
            s_status_notify_enabled = event->subscribe.cur_notify;
            ESP_LOGI(TAG, "BLE status notify %s",
                     s_status_notify_enabled ? "enabled" : "disabled");
            if (s_status_notify_enabled) ble_notify_status();
        }
        return 0;

    case BLE_GAP_EVENT_NOTIFY_TX:
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        start_advertising();
        return 0;

    default:
        return 0;
    }
}

static void start_advertising(void)
{
    struct ble_hs_adv_fields fields = {0};
    const char *name = ble_svc_gap_device_name();
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (const uint8_t *)name;
    fields.name_len = strlen(name);
    fields.name_is_complete = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    fields.tx_pwr_lvl_is_present = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE adv fields failed: %d", rc);
        return;
    }

    struct ble_hs_adv_fields rsp_fields = {0};
    rsp_fields.uuids128 = (ble_uuid128_t *)&SVC_UUID;
    rsp_fields.num_uuids128 = 1;
    rsp_fields.uuids128_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE scan response failed: %d", rc);
        return;
    }

    struct ble_gap_adv_params params = {0};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = BLE_GAP_ADV_ITVL_MS(300);
    params.itvl_max = BLE_GAP_ADV_ITVL_MS(320);

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &params, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE advertising start failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "BLE advertising as SmartReef-%s",
                 strlen(g_device_id) > 6 ? g_device_id + 6 : g_device_id);
    }
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE address unavailable: %d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE address infer failed: %d", rc);
        return;
    }
    start_advertising();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "BLE host reset: %d", reason);
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_task_start(void)
{
    char name[24];
    snprintf(name, sizeof(name), "SmartReef-%s",
             strlen(g_device_id) > 6 ? g_device_id + 6 : g_device_id);

    esp_err_t ret = nimble_port_init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "NimBLE init failed: %s", esp_err_to_name(ret));
        return;
    }

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(name);

    int rc = ble_gatts_count_cfg(gatt_svcs);
    if (rc == 0) rc = ble_gatts_add_svcs(gatt_svcs);
    if (rc != 0) {
        ESP_LOGW(TAG, "GATT service init failed: %d", rc);
        return;
    }

    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();

    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "BLE task started");
}
