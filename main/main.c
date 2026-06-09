/**
 * SmartReefTank ESP32-S3 V1.0 — 主入口 (app_main)
 *
 * 任务架构:
 *   Core 0: StorageTask(1) < TimekeeperTask(1) < AcquireTask(3) < CloudTask(3) < ControlTask(4)
 *   Core 1: UITask(2) < InputTask(5)
 *
 * 数据流:
 *   AcquireTask → SensorQueue → ControlTask → 执行器
 *   CloudTask → CommandQueue → ControlTask
 *   InputTask → KeyQueue → UITask
 *  各任务 → StorageQueue → StorageTask
 *
 * TWDT: ESP-IDF Task Watchdog (全局)
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "nvs_flash.h"
#include "esp_err.h"

/* 组件 */
#include "reef_types.h"
#include "acquire_task.h"
#include "control_task.h"
#include "storage_task.h"
#include "cloud_task.h"
#include "ble_task.h"
#include "input_task.h"
#include "display.h"
#include "timekeeper.h"
#include "actuator.h"
#include "ds3231.h"

static const char *TAG = "main";

static void create_task_checked(TaskFunction_t task_func,
                                const char *name,
                                uint32_t stack_depth,
                                UBaseType_t priority,
                                BaseType_t core_id)
{
    BaseType_t ret = xTaskCreatePinnedToCore(
        task_func, name, stack_depth, NULL, priority, NULL, core_id);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create task %s (stack=%lu, prio=%u, core=%ld)",
                 name, (unsigned long)stack_depth, (unsigned int)priority,
                 (long)core_id);
        abort();
    }
    ESP_LOGI(TAG, "Task %s created (Core %ld, stack=%lu, prio=%u)",
             name, (long)core_id, (unsigned long)stack_depth,
             (unsigned int)priority);
}

static void create_task_checked_caps(TaskFunction_t task_func,
                                     const char *name,
                                     uint32_t stack_depth,
                                     UBaseType_t priority,
                                     BaseType_t core_id,
                                     UBaseType_t caps)
{
    BaseType_t ret = xTaskCreatePinnedToCoreWithCaps(
        task_func, name, stack_depth, NULL, priority, NULL, core_id, caps);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create task %s (stack=%lu, prio=%u, core=%ld, caps=0x%x)",
                 name, (unsigned long)stack_depth, (unsigned int)priority,
                 (long)core_id, (unsigned int)caps);
        abort();
    }
    ESP_LOGI(TAG, "Task %s created (Core %ld, stack=%lu, prio=%u, caps=0x%x)",
             name, (long)core_id, (unsigned long)stack_depth,
             (unsigned int)priority, (unsigned int)caps);
}

/* ================================================================
 * 任务栈大小
 * ================================================================ */

#define STACK_SENSOR    4096
#define STACK_CONTROL   4096
#define STACK_STORAGE   4096
#define STACK_INPUT     2048
#define STACK_UI        8192   /* LVGL + 所有页面创建 */
#define STACK_TIMEKEEPER 3072

/* ================================================================
 * 任务优先级 (较低数字 = 较低优先级)
 * ================================================================ */

#define PRIO_STORAGE     1
#define PRIO_TIMEKEEPER  1
#define PRIO_UI          2
#define PRIO_ACQUIRE     3
#define PRIO_CONTROL     4
#define PRIO_INPUT       5

/* ================================================================
 * main
 * ================================================================ */

void app_main(void)
{
    ESP_LOGI(TAG, "==========================================");
    ESP_LOGI(TAG, " SmartReefTank ESP32-S3 V1.0");
    ESP_LOGI(TAG, " Chip: %s, %d cores, %d MHz",
             CONFIG_IDF_TARGET, portNUM_PROCESSORS, CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
    ESP_LOGI(TAG, "==========================================");

    /* ---- 初始化 NVS ---- */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* ---- 初始化 DS3231 (I2C, 先于 AT24C32) ---- */
    if (!ds3231_init()) {
        ESP_LOGW(TAG, "DS3231 not detected, time functions limited");
    }

    /* ---- 从 RTC 加载系统时间 ---- */
    timekeeper_load_from_rtc();

    /* ---- 存储层加载 (NVS + AT24C32) ---- */
    storage_load_all();

    /* ---- 初始化 WiFi (阻塞, 等待连接) ---- */

    /* ---- 生成注册码 (基于 WiFi MAC) ---- */
    cloud_gen_regcode();

    /* ---- NTP 校时 (WiFi 已连接) ---- */

    /* ---- 创建全局队列 ---- */
    g_sensor_queue  = xQueueCreate(5, sizeof(sensor_msg_t));
    g_command_queue = xQueueCreate(5, sizeof(cloud_cmd_t));
    g_key_queue     = xQueueCreate(10, sizeof(key_msg_t));
    g_storage_queue = xQueueCreate(5, sizeof(storage_msg_t));

    if (!g_sensor_queue || !g_command_queue ||
        !g_key_queue || !g_storage_queue) {
        ESP_LOGE(TAG, "Failed to create queues!");
        abort();
    }

    /* ---- 启动 BLE 近场控制 (小程序优先使用) ---- */
    ble_task_start();

    /* ---- 硬件初始化 ---- */
    acquire_init();     /* DS18B20, pH ADC, 水位 GPIO */
    actuator_init();    /* 继电器, 蜂鸣器 */
    input_init();       /* 按键 GPIO */
    display_init();     /* ST7789 + LVGL */

    /* ---- 配置 TWDT ---- */
    esp_task_wdt_config_t twdt_cfg = {
        .timeout_ms = 10000,
        .idle_core_mask = 0,
        .trigger_panic = true,
    };
    esp_err_t twdt_ret = esp_task_wdt_init(&twdt_cfg);
    if (twdt_ret != ESP_OK && twdt_ret != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(twdt_ret);
    }

    ESP_LOGI(TAG, "==========================================");
    ESP_LOGI(TAG, " System ready, starting tasks...");
    ESP_LOGI(TAG, " Device ID: %s  RegCode: %s",
             g_device_id, g_reg_code);
    ESP_LOGI(TAG, "==========================================");

    /* ---- 创建并启动任务 ---- */

    /* Core 0: 低优先级任务 */
    BaseType_t core0 = 0;
    BaseType_t core1 = 1;

    create_task_checked(storage_task, "Storage", STACK_STORAGE,
                        PRIO_STORAGE, core0);

    create_task_checked(timekeeper_task, "Timekeeper", STACK_TIMEKEEPER,
                        PRIO_TIMEKEEPER, core0);

    /* Core 1: UI 和输入，优先启动，避免 WiFi/HTTPS 占用内部 RAM 后创建失败 */
    create_task_checked_caps(ui_task, "UI", STACK_UI, PRIO_UI, core1,
                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    create_task_checked(input_task, "Input", STACK_INPUT,
                        PRIO_INPUT, core1);

    /* Core 0: 中优先级任务 */
    create_task_checked(acquire_task, "Acquire", STACK_SENSOR,
                        PRIO_ACQUIRE, core0);


    /* Core 0: 控制任务 */
    create_task_checked(control_task, "Control", STACK_CONTROL,
                        PRIO_CONTROL, core0);

    /* ---- 将自己注册到 TWDT ---- */
    esp_task_wdt_add(NULL);

    ESP_LOGI(TAG, "All tasks started, entering watchdog loop");

    /* 主任务: 只负责喂狗 */
    while (1) {
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
