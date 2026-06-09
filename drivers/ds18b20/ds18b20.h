/**
 * DS18B20 Temperature Sensor Driver
 *
 * 基于软件 OneWire，精度 12-bit (0.0625°C)
 * 读取失败返回 DS18B20_NODATA
 */

#ifndef DS18B20_H
#define DS18B20_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DS18B20_NODATA  (-999.0f)
#define DS18B20_GPIO    4

/**
 * 初始化 DS18B20 (GPIO4)
 */
void ds18b20_init(void);

/**
 * 启动温度转换 (发送 0x44)
 * 返回: true=成功
 */
bool ds18b20_start_convert(void);

/**
 * 读取温度值 (发送 0xBE, 读取 9 字节 Scratchpad)
 * 返回: 温度 °C (浮点), 失败返回 DS18B20_NODATA
 *
 * 注意: 调用前需先 ds18b20_start_convert() 并等待 ~100ms
 */
float ds18b20_read_temp(void);

#ifdef __cplusplus
}
#endif

#endif /* DS18B20_H */
