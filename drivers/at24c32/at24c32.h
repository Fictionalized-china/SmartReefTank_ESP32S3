/**
 * AT24C32 EEPROM Driver (I2C)
 *
 * I2C 地址: 0x57
 * 容量: 32Kbit (4096 bytes)
 * 页大小: 32 bytes
 * 与 DS3231 共享 I2C 总线 (GPIO7/GPIO8)
 */

#ifndef AT24C32_H
#define AT24C32_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AT24C32_I2C_ADDR    0x57
#define AT24C32_PAGE_SIZE   32
#define AT24C32_TOTAL_SIZE  4096

/**
 * 温度历史存储区域
 * 每条记录固定 8 字节 (float temp + uint8 hour + uint8 min + uint8 day + uint8 reserved)
 */
#define AT24C32_HISTORY_ADDR   0x0000
#define AT24C32_HISTORY_COUNT_ADDR  (AT24C32_HISTORY_ADDR + 48*8)  /* 2 字节计数 */
#define AT24C32_HISTORY_MAX    48

/**
 * 初始化 AT24C32 I2C 接口
 * 返回: true=成功
 */
bool at24c32_init(void);

/**
 * 写入数据
 */
bool at24c32_write(uint16_t addr, const uint8_t *data, size_t len);

/**
 * 读取数据
 */
bool at24c32_read(uint16_t addr, uint8_t *data, size_t len);

/**
 * 页边界对齐写入 (跨页自动分割)
 */
bool at24c32_write_page(uint16_t addr, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* AT24C32_H */
