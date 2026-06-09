/**
 * SmartReefTank — Timekeeper Implementation
 */

#include "timekeeper.h"
#include "ds3231.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <time.h>
#include <sys/time.h>

static const char *TAG = "timekeeper";
static bool s_rtc_available = false;

static void timekeeper_apply_timezone(void)
{
    setenv("TZ", "CST-8", 1);
    tzset();
}

/* ================================================================
 * DS3231 ↔ 系统时间
 * ================================================================ */

bool timekeeper_load_from_rtc(void)
{
    timekeeper_apply_timezone();

    struct tm ti;
    if (!ds3231_read_time(&ti)) {
        ESP_LOGW(TAG, "DS3231 not available");
        s_rtc_available = false;
        return false;
    }

    time_t t = mktime(&ti);
    struct timeval tv = {
        .tv_sec  = t,
        .tv_usec = 0,
    };

    if (settimeofday(&tv, NULL) != 0) {
        ESP_LOGE(TAG, "Failed to set system time from RTC");
        return false;
    }

    s_rtc_available = true;
    ESP_LOGI(TAG, "System time loaded from DS3231: %04d-%02d-%02d %02d:%02d:%02d",
             ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday,
             ti.tm_hour, ti.tm_min, ti.tm_sec);
    return true;
}

/* ================================================================
 * SNTP 网络校时
 * ================================================================ */

static void sntp_callback(struct timeval *tv)
{
    ESP_LOGI(TAG, "SNTP sync complete");
}

bool timekeeper_sync_ntp(void)
{
    timekeeper_apply_timezone();

    ESP_LOGI(TAG, "Starting SNTP sync...");

    /* 中国 NTP 服务器 */
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "ntp.tencent.com");
    esp_sntp_setservername(2, "pool.ntp.org");
    esp_sntp_set_time_sync_notification_cb(sntp_callback);
    esp_sntp_init();

    /* 等待同步 (最多 10 秒) */
    int retry = 0;
    while (sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET &&
           retry < 50) {
        vTaskDelay(pdMS_TO_TICKS(200));
        retry++;
    }

    bool synced = (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED);

    if (synced) {
        ESP_LOGI(TAG, "SNTP sync OK");

        /* 写回 DS3231 */
        timekeeper_save_to_rtc();
    } else {
        ESP_LOGW(TAG, "SNTP sync timeout");
    }

    esp_sntp_stop();
    return synced;
}

bool timekeeper_save_to_rtc(void)
{
    if (!s_rtc_available) return false;

    time_t now;
    time(&now);
    struct tm *ti = localtime(&now);

    if (ds3231_write_time(ti)) {
        ESP_LOGI(TAG, "Time saved to DS3231");
        return true;
    }
    return false;
}

/* ================================================================
 * 时间守护任务
 * ================================================================ */

void timekeeper_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task started (Core %d)", xPortGetCoreID());

    while (1) {
        /* 每小时检查一次 */
        vTaskDelay(pdMS_TO_TICKS(3600000));

        /* 获取当前时间 */
        time_t now;
        time(&now);
        struct tm *ti = localtime(&now);

        /* 凌晨 3:00 校时 */
        if (ti->tm_hour == 3) {
            ESP_LOGI(TAG, "Daily NTP sync triggered (03:00)");
            timekeeper_sync_ntp();
        }
    }
}
