/**
 * SmartReefTank — 执行器驱动实现
 */

#include "actuator.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "actuator";

void actuator_init(void)
{
    gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << RELAY_LIGHT_GPIO) |
                        (1ULL << RELAY_HEATER_GPIO) |
                        (1ULL << RELAY_PUMP_GPIO) |
                        (1ULL << BUZZER_GPIO),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&out_cfg);

    /* 初始全关 (高电平 = 释放) */
    gpio_set_level(RELAY_LIGHT_GPIO, 1);
    gpio_set_level(RELAY_HEATER_GPIO, 1);
    gpio_set_level(RELAY_PUMP_GPIO, 1);
    gpio_set_level(BUZZER_GPIO, 0);

    g_actuator_status.relay_light   = 0;
    g_actuator_status.relay_heater  = 0;
    g_actuator_status.relay_pump    = 0;
    g_actuator_status.buzzer_active = 0;

    ESP_LOGI(TAG, "Initialized (relays=off, buzzer=off)");
}

/* 继电器: 低电平吸合 */
void actuator_relay_light(uint8_t on)
{
    g_actuator_status.relay_light = on;
    gpio_set_level(RELAY_LIGHT_GPIO, on ? 0 : 1);
}

void actuator_relay_heater(uint8_t on)
{
    g_actuator_status.relay_heater = on;
    gpio_set_level(RELAY_HEATER_GPIO, on ? 0 : 1);
}

void actuator_relay_pump(uint8_t on)
{
    g_actuator_status.relay_pump = on;
    gpio_set_level(RELAY_PUMP_GPIO, on ? 0 : 1);
}

void actuator_buzzer_on(void)
{
    g_actuator_status.buzzer_active = 1;
    gpio_set_level(BUZZER_GPIO, 1);
}

void actuator_buzzer_off(void)
{
    g_actuator_status.buzzer_active = 0;
    gpio_set_level(BUZZER_GPIO, 0);
}

void actuator_buzzer_beep(int duration_ms)
{
    actuator_buzzer_on();
    vTaskDelay(pdMS_TO_TICKS(duration_ms));
    actuator_buzzer_off();
}

const actuator_status_t *actuator_get_status(void)
{
    return &g_actuator_status;
}
