/**
 * DS3231 RTC Driver (I2C)
 *
 * I2C 地址: 0x68
 * GPIO8=SCL, GPIO7=SDA (100kHz)
 */

#ifndef DS3231_H
#define DS3231_H

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "driver/i2c_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DS3231_I2C_ADDR     0x68
#define DS3231_I2C_SCL_GPIO  8
#define DS3231_I2C_SDA_GPIO  7

/**
 * 初始化 DS3231 I2C 接口
 * 返回: true=成功, false=设备未检测到
 */
bool ds3231_init(void);

/**
 * 读取 DS3231 时间
 * 返回: true=成功
 */
bool ds3231_read_time(struct tm *timeinfo);

/**
 * 写入 DS3231 时间
 */
bool ds3231_write_time(const struct tm *timeinfo);

/**
 * 获取格式化的时间字符串 "HH:MM"
 */
void ds3231_get_time_str(char *buf, size_t size);

/**
 * 获取全局时间字符串 (供 UI 状态栏)
 * 返回: 全局缓冲区指针 "HH:MM"
 */
const char *ds3231_get_time_string(void);

/**
 * 获取 I2C 总线句柄 (供 AT24C32 等设备共享同一总线)
 */
i2c_master_bus_handle_t ds3231_get_i2c_bus(void);

#ifdef __cplusplus
}
#endif

#endif /* DS3231_H */
