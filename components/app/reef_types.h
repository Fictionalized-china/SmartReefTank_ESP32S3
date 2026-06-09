/**
 * SmartReefTank ESP32-S3 V1.0 — 全局类型定义
 *
 * 本项目所有组件共享的数据结构、配置枚举、消息类型。
 */

#ifndef REEF_TYPES_H
#define REEF_TYPES_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 传感器原始数据 (AcquireTask 输出)
 * ================================================================ */

typedef struct {
    float    temperature;    /* 温度 °C */
    float    ph_value;       /* pH 值 */
    uint16_t ph_adc;         /* pH ADC 原始值 (0-4095) */
    uint8_t  water_ok;       /* 水位: 1=正常, 0=缺水 */
    uint32_t timestamp;      /* Unix 时间戳 (秒) */
} sensor_data_t;

/* 传感器消息类型 */
typedef enum {
    SENSOR_TEMP    = 0x01,   /* 仅温度更新 */
    SENSOR_PH      = 0x02,   /* 仅 pH 更新 */
    SENSOR_LEVEL   = 0x04,   /* 仅水位更新 */
    SENSOR_ALL     = 0x07    /* 全部更新 */
} sensor_msg_type_t;

/* 传感器消息 (推送到 SensorQueue) */
typedef struct {
    sensor_msg_type_t type;
    sensor_data_t     data;
} sensor_msg_t;

/* ================================================================
 * 控制状态机 (ControlTask)
 * ================================================================ */

typedef enum {
    CONTROL_NORMAL    = 0,   /* 正常运行 (自动模式) */
    CONTROL_MANUAL    = 1,   /* 手动模式 */
    CONTROL_ALARM     = 2,   /* 报警状态 */
    CONTROL_REFILLING = 3,   /* 正在补水 */
    CONTROL_FEEDING   = 4    /* 喂食模式 (Phase 2预留) */
} control_state_t;

/* 执行器状态 (全局可见，供 UI 和 Cloud 读取) */
typedef struct {
    uint8_t  relay_light;    /* 灯光: 1=开, 0=关 */
    uint8_t  relay_heater;   /* 加热: 1=开, 0=关 */
    uint8_t  relay_pump;     /* 水泵: 1=开, 0=关 */
    uint8_t  buzzer_active;  /* 蜂鸣器: 1=响, 0=停 */
    control_state_t state;   /* 当前控制状态 */
} actuator_status_t;

/* ================================================================
 * 云端命令 (CloudTask → CommandQueue → ControlTask)
 * ================================================================ */

typedef enum {
    CMD_LIGHT_ON    = 0,
    CMD_LIGHT_OFF   = 1,
    CMD_HEATER_ON   = 2,
    CMD_HEATER_OFF  = 3,
    CMD_PUMP_ON     = 4,
    CMD_PUMP_OFF    = 5,
    CMD_PUMP_TOGGLE = 6,
    CMD_SET_TEMP    = 7,
    CMD_SET_ALARM   = 8,
    CMD_SET_LIGHT_ON  = 9,
    CMD_SET_LIGHT_OFF = 10,
    CMD_MODE_AUTO   = 11,
    CMD_MODE_MANUAL = 12,
    CMD_PING        = 13,
    CMD_UNKNOWN     = 0xFF
} cloud_cmd_id_t;

typedef struct {
    cloud_cmd_id_t cmd_id;
    union {
        float    float_val;    /* 温度值、pH 值 */
        int16_t  int_val;      /* 整数值 */
        char     str_val[16];  /* 字符串值 (如 "08:00") */
    } param;
} cloud_cmd_t;

/* ================================================================
 * 配置数据 (NVS 持久化, 启动时一次性加载到 RAM)
 * ================================================================ */

typedef struct {
    /* 温度控制 */
    float    temp_target;      /* 目标温度 °C (默认 25.5) */
    float    temp_hysteresis;  /* 回差 °C (默认 0.5) */

    /* 报警 */
    float    temp_high;        /* 高温报警阈值 (默认 30.0) */
    float    temp_low;         /* 低温报警阈值 (默认 18.0) */
    uint8_t  alarm_enable;     /* 报警开关: 1=启用 */

    /* 灯光定时 */
    uint8_t  light_on_h;       /* 开灯时 (0-23) */
    uint8_t  light_on_m;       /* 开灯分 (0-59) */
    uint8_t  light_off_h;      /* 关灯时 */
    uint8_t  light_off_m;      /* 关灯分 */

    /* pH 校准 */
    float    ph_offset;        /* pH 零点偏移 */
    float    ph_scale;         /* pH 斜率 */

    /* 补水 */
    uint8_t  refill_seconds;   /* 补水泵最长运行秒数 */

    /* 控制模式 */
    uint8_t  ctrl_mode;        /* 0=手动, 1=自动 */

    /* WiFi */
    char     wifi_ssid[33];
    char     wifi_pass[65];

    /* 系统 */
    uint8_t  lcd_brightness;   /* LCD 亮度 1-10 */

    /* Phase 2 预留 */
    uint8_t  wave_mode;        /* 造浪模式 */
    uint8_t  led_ramp_enable;  /* 日出日落开关 */
    uint8_t  feeder_enable;    /* 喂食模式开关 */
} reef_config_t;

/* 默认配置 */
#define REEF_CONFIG_DEFAULT() { \
    .temp_target     = 25.5f,   \
    .temp_hysteresis = 0.5f,    \
    .temp_high       = 30.0f,   \
    .temp_low        = 18.0f,   \
    .alarm_enable    = 1,       \
    .light_on_h      = 8,       \
    .light_on_m      = 0,       \
    .light_off_h     = 20,      \
    .light_off_m     = 0,       \
    .ph_offset       = 0.0f,    \
    .ph_scale        = 1.0f,    \
    .refill_seconds  = 10,      \
    .ctrl_mode       = 1,       \
    .wifi_ssid       = "CMCC-EDSZ", \
    .wifi_pass       = "bWFL9XcX", \
    .lcd_brightness  = 7,       \
    .wave_mode       = 0,       \
    .led_ramp_enable = 0,       \
    .feeder_enable   = 0        \
}

/* 全局配置镜像 (启动时加载, 运行时各任务直接读取) */
extern reef_config_t g_config;
extern volatile bool g_config_dirty;
extern actuator_status_t g_actuator_status;

/* ================================================================
 * 温度历史记录 (AT24C32, 48点/30min间隔)
 * ================================================================ */

#define TEMP_HISTORY_POINTS  48
#define TEMP_HISTORY_INTERVAL_MIN 30

typedef struct {
    float    temp;            /* 温度 °C */
    uint8_t  hour;            /* 记录小时 (0-23) */
    uint8_t  minute;          /* 记录分钟 (0-59) */
    uint8_t  day;             /* 记录日 (1-31) */
} temp_record_t;

/* 全局温度历史缓存 (启动时从 AT24C32 加载) */
extern temp_record_t g_temp_history[TEMP_HISTORY_POINTS];
extern uint16_t g_temp_history_count;

/* ================================================================
 * 离线上传缓存 (CloudTask, 环形缓冲区 100 条)
 * ================================================================ */

#define UPLOAD_CACHE_SIZE 100

typedef struct {
    uint32_t ts;              /* Unix 时间戳 */
    char     json[512];       /* JSON 字符串 */
} upload_record_t;

/* ================================================================
 * 存储层消息 (各任务 → StorageQueue)
 * ================================================================ */

typedef enum {
    STORAGE_SAVE_CONFIG = 0,  /* 保存配置到 NVS */
    STORAGE_APPEND_TEMP = 1,  /* 追加一条温度记录到 AT24C32 */
    STORAGE_LOAD_HISTORY = 2, /* 重新加载温度历史 */
} storage_msg_type_t;

typedef struct {
    storage_msg_type_t type;
    union {
        float temp_val;       /* 温度值 (用于 APPEND_TEMP) */
    } data;
} storage_msg_t;

/* ================================================================
 * 全局队列句柄 (在 main.c 中创建)
 * ================================================================ */

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

extern QueueHandle_t g_sensor_queue;    /* sensor_msg_t */
extern QueueHandle_t g_command_queue;   /* cloud_cmd_t */
extern QueueHandle_t g_key_queue;       /* 按键事件 */
extern QueueHandle_t g_storage_queue;   /* storage_msg_t */

/* 最新传感器数据快照 (AcquireTask 写, ControlTask/CloudTask 读) */
extern sensor_data_t g_latest_sensor;

/* 需要 CloudTask 尽快上传一次状态 */
extern volatile bool g_cloud_upload_now;

/* ================================================================
 * 设备身份
 * ================================================================ */

extern char g_device_id[13];   /* WiFi MAC 12位 Hex */
extern char g_reg_code[7];     /* MAC CRC-16 6位十进制 */

#ifdef __cplusplus
}
#endif

#endif /* REEF_TYPES_H */
