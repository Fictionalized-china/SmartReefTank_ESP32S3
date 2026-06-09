/**
 * SmartReefTank — CloudTask
 *
 * 职责:
 *   - WiFi 连接管理 (STA 模式, 自动重连)
 *   - 每 10 秒 POST /upload (上传传感器数据)
 *   - 每 5 秒 GET /cmd (拉取云端命令)
 *   - 命令推送到 CommandQueue (→ ControlTask)
 *   - 离线上传缓存 (100 条环形缓冲区, 恢复后补传)
 *   - OTA 框架 (Phase 1.1 实现)
 *
 * Core 0, 优先级 3
 */

#ifndef CLOUD_TASK_H
#define CLOUD_TASK_H

#include "reef_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* API 配置 */
#define CLOUD_API_HOST  "api.tap041120.online"
#define CLOUD_API_PORT  443
#define CLOUD_API_KEY   "smartreef-2026-v3"
#define CLOUD_API_UPLOAD_PATH  "/upload"
#define CLOUD_API_CMD_PATH     "/cmd"
#define CLOUD_API_ACK_PATH     "/ack"
#define CLOUD_API_HEALTH_PATH  "/health"

#define CLOUD_UPLOAD_INTERVAL_MS  60000
#define CLOUD_CMD_POLL_INTERVAL_MS 60000
#define CLOUD_RECONNECT_MS         10000

/**
 * 注册码生成 (基于 WiFi STA MAC, CRC-16/ARC)
 * 在 WiFi 连接成功后调用
 */
void cloud_gen_regcode(void);

/**
 * 初始化 WiFi
 */
void cloud_init_wifi(void);

bool cloud_is_wifi_connected(void);
bool cloud_is_cloud_ok(void);
bool cloud_is_config_ap_active(void);
const char *cloud_get_ip_string(void);
const char *cloud_get_config_ap_ip_string(void);
void cloud_start_config_ap(void);
void cloud_stop_config_ap(void);

/**
 * 云端任务入口 (由 main.c 创建)
 */
void cloud_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_TASK_H */
