/**
 * SmartReefTank — Timekeeper (NTP 时间同步)
 *
 * 职责:
 *   - 启动时从 DS3231 加载系统时间
 *   - WiFi 连接后通过 NTP 校时
 *   - 每日凌晨 3:00 自动校准
 *   - 校时后写回 DS3231
 */

#ifndef TIMEKEEPER_H
#define TIMEKEEPER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 从 DS3231 加载系统时间
 * 返回: true=成功
 */
bool timekeeper_load_from_rtc(void);

/**
 * 通过 SNTP 同步网络时间
 * 返回: true=同步成功
 */
bool timekeeper_sync_ntp(void);

/**
 * 将系统时间写回 DS3231
 */
bool timekeeper_save_to_rtc(void);

/**
 * 时间守护任务 (每日凌晨 3:00 NTP 校时)
 * Core 0, 优先级 1
 */
void timekeeper_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* TIMEKEEPER_H */
