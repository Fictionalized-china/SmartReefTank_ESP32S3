/**
 * SmartReefTank — AcquireTask Implementation
 */

#include "acquire_task.h"
#include "reef_types.h"
#include "ble_task.h"
#include "ds18b20.h"
#include "ph_adc.h"
#include "ds3231.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "acquire";

#define WATER_LEVEL_GPIO  38  /* 浮球水位开关 */
#define ACQUIRE_INTERVAL_MS  2000

void acquire_init(void)
{
    /* DS18B20 (GPIO4) */
    ds18b20_init();

    /* pH ADC (GPIO1) */
    ph_adc_init();

    /* 水位浮球 (GPIO38, 内部上拉) */
    gpio_config_t wl_cfg = {
        .pin_bit_mask = (1ULL << WATER_LEVEL_GPIO),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&wl_cfg);

    ESP_LOGI(TAG, "Hardware initialized");
}

void acquire_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task started (Core %d, interval %d ms)",
             xPortGetCoreID(), ACQUIRE_INTERVAL_MS);

    TickType_t last_wake = xTaskGetTickCount();

    while (1) {
        sensor_msg_t msg;
        memset(&msg, 0, sizeof(msg));
        msg.type = SENSOR_ALL;

        /* --- DS18B20 温度 --- */
        ds18b20_start_convert();
        vTaskDelay(pdMS_TO_TICKS(100));  /* 等待转换完成 */
        float temp = ds18b20_read_temp();
        if (temp > -100.0f) {  /* 有效数据 */
            msg.data.temperature = temp;
            msg.type |= SENSOR_TEMP;
        } else {
            msg.data.temperature = 0.0f;
        }

        /* --- pH ADC (8 次平均) --- */
        msg.data.ph_value = ph_adc_read_ph(g_config.ph_offset,
                                            g_config.ph_scale);
        msg.data.ph_adc = ph_adc_read_raw();  /* 最后一次原始值 */
        msg.type |= SENSOR_PH;

        /* --- 水位浮球 --- */
        msg.data.water_ok = (gpio_get_level(WATER_LEVEL_GPIO) == 0) ? 1 : 0;
        msg.type |= SENSOR_LEVEL;

        /* --- 时间戳 --- */
        struct tm ti;
        if (ds3231_read_time(&ti)) {
            msg.data.timestamp = (uint32_t)mktime(&ti);
        }

        /* 推送数据到 ControlTask */
        if (g_sensor_queue) {
            xQueueSend(g_sensor_queue, &msg, pdMS_TO_TICKS(100));
        }

        /* 更新全局传感器快照 (供 CloudTask 上传) */
        memcpy(&g_latest_sensor, &msg.data, sizeof(g_latest_sensor));
        ble_notify_status();

        /* 推送温度历史到 StorageTask (每个 30min 采集周期触发) */
        if (ds3231_read_time(&ti)) {
            uint8_t current_interval = (ti.tm_hour * 60 + ti.tm_min) /
                                        TEMP_HISTORY_INTERVAL_MIN;
            static uint8_t last_interval = 0xFF;
            if (current_interval != last_interval) {
                last_interval = current_interval;
                storage_msg_t s_msg = {
                    .type = STORAGE_APPEND_TEMP,
                    .data.temp_val = msg.data.temperature,
                };
                if (g_storage_queue) {
                    xQueueSend(g_storage_queue, &s_msg,
                               pdMS_TO_TICKS(100));
                }
            }
        }

        ESP_LOGD(TAG, "Temp=%.1f pH=%.1f Water=%d",
                 msg.data.temperature, msg.data.ph_value,
                 msg.data.water_ok);

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(ACQUIRE_INTERVAL_MS));
    }
}
