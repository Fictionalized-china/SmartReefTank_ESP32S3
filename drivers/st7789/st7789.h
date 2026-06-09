/**
 * ST7789 SPI LCD Driver (240×240, RGB565)
 *
 * SPI2: GPIO12=SCK, GPIO11=MOSI, GPIO10=CS, GPIO9=RST, GPIO13=DC
 * 频率: 40MHz
 */

#ifndef ST7789_H
#define ST7789_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ST7789_WIDTH   240
#define ST7789_HEIGHT  320

#define ST7789_CS_GPIO   10
#define ST7789_RST_GPIO   9
#define ST7789_DC_GPIO   13
#define ST7789_SCK_GPIO  12
#define ST7789_MOSI_GPIO 11

/* MADCTL 方向配置 (根据屏实际方向调整) */
#define ST7789_MADCTL_MY 0x80
#define ST7789_MADCTL_MX 0x40
#define ST7789_MADCTL_MV 0x20
#define ST7789_MADCTL_BGR 0x08

/**
 * 初始化 ST7789 SPI 接口并执行显示初始化序列
 */
void st7789_init(void);

/**
 * 设置显示区域 (x0,y0)-(x1,y1)
 */
void st7789_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

/**
 * 写入像素数据 (RGB565)
 */
void st7789_write_pixels(const uint16_t *data, size_t len);

/**
 * 填充矩形区域
 */
void st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                       uint16_t color);

/**
 * 全屏填充
 */
void st7789_fill_screen(uint16_t color);

/**
 * 发送命令
 */
void st7789_send_cmd(uint8_t cmd);

/**
 * 发送数据
 */
void st7789_send_data(const uint8_t *data, size_t len);

/**
 * 背光控制
 */
void st7789_backlight(uint8_t on);

/**
 * 设置 MADCTL (显示方向)
 */
void st7789_set_madctl(uint8_t value);

#ifdef __cplusplus
}
#endif

#endif /* ST7789_H */
