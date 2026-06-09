/**
 * SmartReefTank — ControlTask (控制任务)
 *
 * 职责:
 *   - 从 SensorQueue 消费传感器数据
 *   - 从 CommandQueue 消费云端命令
 *   - 运行控制状态机 (NORMAL/MANUAL/ALARM/REFILLING)
 *   - 控制继电器和蜂鸣器
 *
 * Core 0, 优先级 4
 */

#ifndef CONTROL_TASK_H
#define CONTROL_TASK_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 控制任务入口 (由 main.c 创建)
 */
void control_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_TASK_H */
