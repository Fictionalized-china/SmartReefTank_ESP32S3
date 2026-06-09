/**
 * SmartReefTank — InputTask Implementation
 *
 * 4 键 Nokia 式操作:
 *   GPIO15 = SET  (确认/进入)
 *   GPIO16 = UP   (上/增加)
 *   GPIO17 = DOWN (下/减少)
 *   GPIO18 = BACK (返回)
 *
 * 消抖: 3 次 10ms 扫描确认 = 30ms
 * 长按: 持续按下 ≥1s
 * 连发: 长按后每 200ms 触发
 */

#include "input_task.h"
#include "reef_types.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "input";

#define KEY_SCAN_MS         10
#define KEY_DEBOUNCE_CNT    3     /* 3 * 10ms = 30ms */
#define KEY_LONG_MS         1000  /* 1s 长按 */
#define KEY_REPEAT_MS       200   /* 连发间隔 */
#define KEY_COUNT           4

static const int key_gpios[KEY_COUNT] = {15, 16, 17, 18};

typedef struct {
    int      gpio;
    uint8_t  stable_state;     /* 消抖后的稳定状态 (0=按下, 1=松开) */
    uint8_t  debounce_cnt;     /* 消抖计数 */
    uint32_t press_start_ms;   /* 按下时刻 (ms) */
    uint32_t last_repeat_ms;   /* 上次连发时刻 */
    uint8_t  long_sent;        /* 长按事件是否已发送 */
} key_state_t;

static key_state_t s_keys[KEY_COUNT];

/* ================================================================
 * 硬件初始化
 * ================================================================ */

void input_init(void)
{
    for (int i = 0; i < KEY_COUNT; i++) {
        gpio_config_t cfg = {
            .pin_bit_mask = (1ULL << key_gpios[i]),
            .mode         = GPIO_MODE_INPUT,
            .pull_up_en   = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type    = GPIO_INTR_DISABLE,
        };
        gpio_config(&cfg);

        s_keys[i].gpio         = key_gpios[i];
        s_keys[i].stable_state = 1;  /* 初始松开 */
        s_keys[i].debounce_cnt = 0;
        s_keys[i].press_start_ms = 0;
        s_keys[i].last_repeat_ms = 0;
        s_keys[i].long_sent = 0;
    }

    ESP_LOGI(TAG, "Initialized (4 keys, GPIO15-18)");
}

/* ================================================================
 * 主任务
 * ================================================================ */

void input_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task started (Core %d, scan %dms)",
             xPortGetCoreID(), KEY_SCAN_MS);

    while (1) {
        uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;

        for (int i = 0; i < KEY_COUNT; i++) {
            int raw = gpio_get_level(s_keys[i].gpio);  /* 0=按下, 1=松开 */

            /* 消抖 */
            if (raw == s_keys[i].stable_state) {
                s_keys[i].debounce_cnt = 0;
            } else {
                s_keys[i].debounce_cnt++;
                if (s_keys[i].debounce_cnt >= KEY_DEBOUNCE_CNT) {
                    /* 状态翻转 */
                    uint8_t old = s_keys[i].stable_state;
                    s_keys[i].stable_state = raw ? 1 : 0;
                    s_keys[i].debounce_cnt = 0;

                    if (old == 1 && raw == 0) {
                        /* 按下 */
                        s_keys[i].press_start_ms = now;
                        s_keys[i].long_sent = 0;
                        s_keys[i].last_repeat_ms = 0;
                    } else if (old == 0 && raw == 1) {
                        if (!s_keys[i].long_sent) {
                            key_msg_t msg = {
                                .id    = (key_id_t)i,
                                .event = KEY_EVENT_SHORT,
                            };
                            xQueueSend(g_key_queue, &msg, 0);
                            ESP_LOGI(TAG, "Key %d short (GPIO%d), queued", i, key_gpios[i]);
                        }
                    }
                }
            }

            /* 长按 / 连发检测 */
            if (s_keys[i].stable_state == 0) {
                uint32_t elapsed = now - s_keys[i].press_start_ms;

                /* 连发 */
                if (s_keys[i].long_sent &&
                    now - s_keys[i].last_repeat_ms >= KEY_REPEAT_MS) {
                    s_keys[i].last_repeat_ms = now;
                    key_msg_t msg = {
                        .id    = (key_id_t)i,
                        .event = KEY_EVENT_REPEAT,
                    };
                    xQueueSend(g_key_queue, &msg, 0);
                }

                /* 长按 */
                if (!s_keys[i].long_sent && elapsed >= KEY_LONG_MS) {
                    s_keys[i].long_sent = 1;
                    s_keys[i].last_repeat_ms = now;
                    key_msg_t msg = {
                        .id    = (key_id_t)i,
                        .event = KEY_EVENT_LONG,
                    };
                    xQueueSend(g_key_queue, &msg, 0);
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(KEY_SCAN_MS));
    }
}
