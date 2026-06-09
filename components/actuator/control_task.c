/**
 * SmartReefTank ControlTask.
 *
 * Runs automatic control and applies commands from CloudTask.
 */

#include "control_task.h"
#include "actuator.h"
#include "ble_task.h"
#include "protocol_cmd.h"
#include "reef_types.h"
#include "ds3231.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>

static const char *TAG = "control";

static void request_config_save(void)
{
    g_config_dirty = true;
    if (g_storage_queue) {
        storage_msg_t msg = {.type = STORAGE_SAVE_CONFIG};
        xQueueSend(g_storage_queue, &msg, 0);
    }
}

static bool parse_hhmm(const char *text, uint8_t *hour, uint8_t *minute)
{
    if (!text || strlen(text) != 5 || text[2] != ':') return false;
    if (text[0] < '0' || text[0] > '9' ||
        text[1] < '0' || text[1] > '9' ||
        text[3] < '0' || text[3] > '9' ||
        text[4] < '0' || text[4] > '9') {
        return false;
    }

    int h = (text[0] - '0') * 10 + (text[1] - '0');
    int m = (text[3] - '0') * 10 + (text[4] - '0');
    if (h > 23 || m > 59) return false;

    *hour = (uint8_t)h;
    *minute = (uint8_t)m;
    return true;
}

static void auto_heater(float current_temp)
{
    if (current_temp < (g_config.temp_target - g_config.temp_hysteresis)) {
        actuator_relay_heater(1);
    } else if (current_temp >= g_config.temp_target) {
        actuator_relay_heater(0);
    }
}

static void auto_light(void)
{
    struct tm ti;
    if (!ds3231_read_time(&ti)) return;

    uint16_t now = ti.tm_hour * 60 + ti.tm_min;
    uint16_t on = g_config.light_on_h * 60 + g_config.light_on_m;
    uint16_t off = g_config.light_off_h * 60 + g_config.light_off_m;

    if (on <= off) {
        actuator_relay_light((now >= on && now < off) ? 1 : 0);
    } else {
        actuator_relay_light((now >= on || now < off) ? 1 : 0);
    }
}

static void auto_pump(uint8_t water_ok)
{
    if (!water_ok) {
        actuator_relay_pump(1);
        g_actuator_status.state = CONTROL_REFILLING;
    } else if (g_actuator_status.state == CONTROL_REFILLING) {
        actuator_relay_pump(0);
        g_actuator_status.state = CONTROL_NORMAL;
    }
}

static void check_alarm(float temp, uint8_t water_ok)
{
    if (!g_config.alarm_enable) return;

    uint8_t alarm = 0;
    if (temp >= g_config.temp_high) alarm = 1;
    if (temp <= g_config.temp_low) alarm = 1;
    if (!water_ok) alarm = 1;

    if (alarm) {
        g_actuator_status.state = CONTROL_ALARM;
    } else if (g_actuator_status.state == CONTROL_ALARM) {
        g_actuator_status.state = CONTROL_NORMAL;
    }
}

static void handle_command(const cloud_cmd_t *cmd)
{
    bool state_changed = true;

    ESP_LOGI(TAG, "Command executing: %s", protocol_cmd_name(cmd->cmd_id));

    switch (cmd->cmd_id) {
    case CMD_LIGHT_ON:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_light(1);
        ESP_LOGI(TAG, "Light set ON");
        break;
    case CMD_LIGHT_OFF:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_light(0);
        ESP_LOGI(TAG, "Light set OFF");
        break;
    case CMD_HEATER_ON:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_heater(1);
        ESP_LOGI(TAG, "Heater set ON");
        break;
    case CMD_HEATER_OFF:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_heater(0);
        ESP_LOGI(TAG, "Heater set OFF");
        break;
    case CMD_PUMP_ON:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_pump(1);
        ESP_LOGI(TAG, "Pump set ON");
        break;
    case CMD_PUMP_OFF:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_pump(0);
        ESP_LOGI(TAG, "Pump set OFF");
        break;
    case CMD_PUMP_TOGGLE:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_pump(!g_actuator_status.relay_pump);
        ESP_LOGI(TAG, "Pump toggled to %s",
                 g_actuator_status.relay_pump ? "ON" : "OFF");
        break;
    case CMD_SET_TEMP:
        g_config.temp_target = (float)cmd->param.int_val / 10.0f;
        request_config_save();
        ESP_LOGI(TAG, "Temp target set to %.1f", g_config.temp_target);
        break;
    case CMD_SET_ALARM:
        g_config.alarm_enable = (uint8_t)cmd->param.int_val;
        request_config_save();
        ESP_LOGI(TAG, "Alarm set %s", g_config.alarm_enable ? "ON" : "OFF");
        break;
    case CMD_SET_LIGHT_ON:
        if (parse_hhmm(cmd->param.str_val, &g_config.light_on_h,
                       &g_config.light_on_m)) {
            request_config_save();
            ESP_LOGI(TAG, "Light on time set to %s", cmd->param.str_val);
        } else {
            ESP_LOGW(TAG, "Invalid light on time: %s", cmd->param.str_val);
        }
        break;
    case CMD_SET_LIGHT_OFF:
        if (parse_hhmm(cmd->param.str_val, &g_config.light_off_h,
                       &g_config.light_off_m)) {
            request_config_save();
            ESP_LOGI(TAG, "Light off time set to %s", cmd->param.str_val);
        } else {
            ESP_LOGW(TAG, "Invalid light off time: %s", cmd->param.str_val);
        }
        break;
    case CMD_MODE_AUTO:
        g_config.ctrl_mode = 1;
        request_config_save();
        g_actuator_status.state = CONTROL_NORMAL;
        ESP_LOGI(TAG, "Control mode set AUTO");
        break;
    case CMD_MODE_MANUAL:
        g_config.ctrl_mode = 0;
        request_config_save();
        actuator_relay_light(0);
        actuator_relay_heater(0);
        actuator_relay_pump(0);
        g_actuator_status.state = CONTROL_MANUAL;
        ESP_LOGI(TAG, "Control mode set MANUAL");
        break;
    case CMD_PING:
        state_changed = false;
        break;
    default:
        state_changed = false;
        break;
    }

    if (state_changed) {
        g_cloud_upload_now = true;
        ble_notify_status();
    }
}

static void alarm_buzzer_heartbeat(void)
{
    static uint32_t last_beep = 0;
    uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;

    if (g_actuator_status.state == CONTROL_ALARM &&
        now - last_beep >= 2000) {
        last_beep = now;
        actuator_buzzer_beep(80);
    }
}

void control_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task started (Core %d)", xPortGetCoreID());

    sensor_msg_t sensor_msg;
    cloud_cmd_t cmd_msg;
    uint32_t refill_start = 0;
    uint8_t refill_active = 0;

    while (1) {
        if (xQueueReceive(g_sensor_queue, &sensor_msg, 0) == pdTRUE) {
            float temp = sensor_msg.data.temperature;

            if (g_config.ctrl_mode == 1) {
                auto_heater(temp);
                auto_light();
                auto_pump(sensor_msg.data.water_ok);
                check_alarm(temp, sensor_msg.data.water_ok);
            }
        }

        if (xQueueReceive(g_command_queue, &cmd_msg, 0) == pdTRUE) {
            handle_command(&cmd_msg);
        }

        alarm_buzzer_heartbeat();

        if (g_actuator_status.state == CONTROL_REFILLING) {
            if (!refill_active) {
                refill_start = xTaskGetTickCount() * portTICK_PERIOD_MS;
                refill_active = 1;
            }

            uint32_t elapsed = xTaskGetTickCount() * portTICK_PERIOD_MS - refill_start;
            if (elapsed >= (uint32_t)g_config.refill_seconds * 1000) {
                actuator_relay_pump(0);
                g_actuator_status.state = CONTROL_NORMAL;
                refill_active = 0;
                ESP_LOGW(TAG, "Refill timeout, pump stopped");
            }
        } else {
            refill_active = 0;
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
