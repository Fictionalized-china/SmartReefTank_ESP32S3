/**
 * SmartReefTank — AcquireTask (传感器采集)
 *
 * 职责:
 *   - 每 2 秒采集 DS18B20 / pH / 浮球 / DS3231
 *   - 组装 sensor_msg_t 推送到 SensorQueue
 *   - 仅负责采集, 不包含自动控制或报警逻辑
 *
 * Core 0, 优先级 3
 */

#ifndef ACQUIRE_TASK_H
#define ACQUIRE_TASK_H

#include "reef_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 初始化采集硬件 (DS18B20, pH ADC, 水位 GPIO)
 */
void acquire_init(void);

/**
 * 采集任务入口 (由 main.c 创建)
 */
void acquire_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* ACQUIRE_TASK_H */
