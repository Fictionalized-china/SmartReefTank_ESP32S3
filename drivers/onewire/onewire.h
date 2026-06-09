/**
 * Software OneWire Driver for ESP32-S3
 *
 * GPIO4 → DS18B20 DQ (需外部 4.7KΩ 上拉到 3.3V)
 *
 * 基于 ESP-IDF 的 gpio_set_level + ets_delay_us 实现。
 * 2 秒一次的单次温度读取场景，软件 OneWire 完全够用。
 */

#ifndef ONEWIRE_H
#define ONEWIRE_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 初始化 OneWire (配置 GPIO4 为开漏输出)
 */
void onewire_init(int gpio_pin);

/**
 * 复位总线, 检测从机存在
 * 返回: true=有设备应答, false=无设备
 */
bool onewire_reset(void);

/**
 * 写一个 bit
 */
void onewire_write_bit(uint8_t bit);

/**
 * 读一个 bit
 */
uint8_t onewire_read_bit(void);

/**
 * 写一个字节
 */
void onewire_write_byte(uint8_t data);

/**
 * 读一个字节
 */
uint8_t onewire_read_byte(void);

/**
 * 计算 Dallas CRC-8
 */
uint8_t onewire_crc8(const uint8_t *data, uint8_t len);

#ifdef __cplusplus
}
#endif

#endif /* ONEWIRE_H */
