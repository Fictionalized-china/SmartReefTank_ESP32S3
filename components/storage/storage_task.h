/**
 * SmartReefTank — StorageTask
 *
 * 职责:
 *   - 启动时从 NVS 加载 g_config, 从 AT24C32 加载 g_temp_history
 *   - 接收异步写回消息 (STORAGE_SAVE_CONFIG / STORAGE_APPEND_TEMP)
 *   - g_config_dirty 标记每 30 秒写回 NVS
 *   - 温度历史写入 AT24C32 (环形缓冲区)
 *
 * Core 0, 优先级 1
 */

#ifndef STORAGE_TASK_H
#define STORAGE_TASK_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 启动时加载配置和历史数据 (在 main.c 初始化阶段调用)
 * 返回: true=加载成功
 */
bool storage_load_all(void);

/**
 * 存储任务入口 (由 main.c 创建)
 */
void storage_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* STORAGE_TASK_H */
