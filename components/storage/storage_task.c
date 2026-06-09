/**
 * SmartReefTank — StorageTask Implementation
 */

#include "storage_task.h"
#include "reef_types.h"
#include "at24c32.h"
#include "ds3231.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "storage";
#define STORAGE_NVS_NAMESPACE "reef_cfg"

/* ================================================================
 * NVS 配置加载/保存
 * ================================================================ */

static bool nvs_load_config(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(STORAGE_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "No saved config in NVS, using defaults");
        return false;
    }

    nvs_get_u8(handle, "ctrl_mode", &g_config.ctrl_mode);

    /* 浮点值通过 blob 存储 */
    size_t size = sizeof(g_config);
    err = nvs_get_blob(handle, "config", &g_config, &size);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Config loaded from NVS");
    } else {
        ESP_LOGW(TAG, "Config blob not found, using defaults");
        nvs_close(handle);
        return false;
    }

    nvs_close(handle);
    return true;
}

static void nvs_save_config(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(STORAGE_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS for write");
        return;
    }

    err = nvs_set_blob(handle, "config", &g_config, sizeof(g_config));
    if (err == ESP_OK) {
        nvs_commit(handle);
        ESP_LOGI(TAG, "Config saved to NVS");
    } else {
        ESP_LOGE(TAG, "Failed to write config blob");
    }

    nvs_close(handle);
}

/* ================================================================
 * AT24C32 温度历史加载/保存
 * ================================================================ */

static void at24c32_load_history(void)
{
    /* 读取历史计数 */
    uint16_t count = 0;
    at24c32_read(AT24C32_HISTORY_COUNT_ADDR, (uint8_t *)&count, sizeof(count));

    if (count == 0 || count == 0xFFFF) {
        g_temp_history_count = 0;
        return;
    }

    /* 最多加载 48 条 */
    uint16_t load_count = (count > AT24C32_HISTORY_MAX) ?
                           AT24C32_HISTORY_MAX : count;

    for (uint16_t i = 0; i < load_count; i++) {
        uint16_t addr = AT24C32_HISTORY_ADDR + i * sizeof(temp_record_t);
        at24c32_read(addr, (uint8_t *)&g_temp_history[i],
                     sizeof(temp_record_t));
    }

    g_temp_history_count = load_count;
    ESP_LOGI(TAG, "History loaded: %d records", g_temp_history_count);
}

static void at24c32_append_temp(float temp)
{
    struct tm ti;

    /* 获取当前时间 */
    if (!ds3231_read_time(&ti)) {
        ESP_LOGW(TAG, "Cannot append history: RTC not available");
        return;
    }

    temp_record_t record = {
        .temp   = temp,
        .hour   = (uint8_t)ti.tm_hour,
        .minute = (uint8_t)ti.tm_min,
        .day    = (uint8_t)ti.tm_mday,
    };

    /* 环形写入 */
    uint16_t idx = g_temp_history_count % AT24C32_HISTORY_MAX;
    uint16_t addr = AT24C32_HISTORY_ADDR + idx * sizeof(temp_record_t);

    if (at24c32_write(addr, (uint8_t *)&record, sizeof(record))) {
        g_temp_history_count++;
        if (g_temp_history_count > AT24C32_HISTORY_MAX * 2) {
            g_temp_history_count = AT24C32_HISTORY_MAX;  /* 防溢出 */
        }

        /* 更新计数 */
        at24c32_write(AT24C32_HISTORY_COUNT_ADDR,
                      (uint8_t *)&g_temp_history_count,
                      sizeof(g_temp_history_count));

        /* 同步更新 RAM 缓存 */
        if (idx < AT24C32_HISTORY_MAX) {
            g_temp_history[idx] = record;
        }

        ESP_LOGD(TAG, "History appended: %.1f °C at %02d:%02d",
                 temp, ti.tm_hour, ti.tm_min);
    }
}

/* ================================================================
 * 公开 API
 * ================================================================ */

bool storage_load_all(void)
{
    ESP_LOGI(TAG, "Loading storage...");

    /* NVS 初始化 */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* 加载配置 */
    nvs_load_config();

    /* 初始化 AT24C32 并加载温度历史 */
    if (at24c32_init()) {
        at24c32_load_history();
    } else {
        ESP_LOGW(TAG, "AT24C32 not available, history disabled");
    }

    ESP_LOGI(TAG, "Storage ready");
    return true;
}

/* ================================================================
 * 主任务
 * ================================================================ */

void storage_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task started (Core %d)", xPortGetCoreID());

    storage_msg_t msg;

    while (1) {
        /* 等待消息 (或 30 秒超时检查脏标记) */
        if (xQueueReceive(g_storage_queue, &msg, pdMS_TO_TICKS(30000))
            == pdTRUE) {
            switch (msg.type) {
            case STORAGE_SAVE_CONFIG:
                nvs_save_config();
                g_config_dirty = false;
                break;
            case STORAGE_APPEND_TEMP:
                at24c32_append_temp(msg.data.temp_val);
                break;
            case STORAGE_LOAD_HISTORY:
                at24c32_load_history();
                break;
            }
        }

        /* 每 30 秒检查脏标记，自动保存 */
        if (g_config_dirty) {
            nvs_save_config();
            g_config_dirty = false;
        }
    }
}
