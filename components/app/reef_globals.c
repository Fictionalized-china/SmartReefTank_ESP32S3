/**
 * SmartReefTank — 全局变量定义
 *
 * 所有组件共享的状态变量，在 main.c 中初始化。
 */

#include "reef_types.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/* 配置镜像 (启动时从 NVS 加载) */
reef_config_t g_config = REEF_CONFIG_DEFAULT();
volatile bool  g_config_dirty = false;

/* 温度历史缓存 (48 点, 30min 间隔) */
temp_record_t g_temp_history[TEMP_HISTORY_POINTS];
uint16_t      g_temp_history_count = 0;

/* 设备身份 */
char g_device_id[13] = "000000000000";
char g_reg_code[7]   = "000000";

/* 全局队列句柄 */
QueueHandle_t g_sensor_queue  = NULL;
QueueHandle_t g_command_queue = NULL;
QueueHandle_t g_key_queue     = NULL;
QueueHandle_t g_storage_queue = NULL;

/* 执行器状态 (ControlTask 维护, UI/Cloud 读取) */
actuator_status_t g_actuator_status = {
    .relay_light    = 0,
    .relay_heater   = 0,
    .relay_pump     = 0,
    .buzzer_active  = 0,
    .state          = CONTROL_NORMAL,
};

/* 最新传感器数据快照 (AcquireTask 写, ControlTask/CloudTask 读) */
sensor_data_t g_latest_sensor = {0};

volatile bool g_cloud_upload_now = false;
