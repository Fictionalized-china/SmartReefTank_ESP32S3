/**
 * ST7789 SPI LCD Driver — Implementation
 *
 * 硬件: SPI2_HOST, 40MHz, Mode 0
 * 显示: 240×320, RGB565, MADCTL=0x00 (可根据实际调整)
 */

#include "st7789.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "st7789";
static spi_device_handle_t spi_dev = NULL;

/* ================================================================
 * 初始化序列
 * ================================================================ */

static const uint8_t init_cmds[] = {
    /* 软件复位 */
    0x01, 0x80, 120,

    /* 退出睡眠 */
    0x11, 0x80, 120,

    /* 颜色格式: 16-bit RGB565 */
    0x3A, 0x01, 0x55, 0,

    /* MADCTL — 竖屏方向 (无旋转, BGR字节序 — 与面板匹配) */
    0x36, 0x01, 0x08, 0,

    /* 正常显示 */
    0x13, 0x80, 10,

    /* 显示开启 */
    0x29, 0x80, 100,
};

/* ================================================================
 * SPI 配置
 * ================================================================ */

void st7789_init(void)
{
    esp_err_t ret;

    /* GPIO 初始化 (CS, DC, RST) */
    gpio_config_t io_cfg = {
        .pin_bit_mask = (1ULL << ST7789_CS_GPIO) |
                        (1ULL << ST7789_DC_GPIO) |
                        (1ULL << ST7789_RST_GPIO),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);

    gpio_set_level(ST7789_CS_GPIO, 1);
    gpio_set_level(ST7789_DC_GPIO, 0);

    /* 硬件复位 */
    gpio_set_level(ST7789_RST_GPIO, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(ST7789_RST_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    /* SPI 主机配置 */
    spi_bus_config_t bus_cfg = {
        .mosi_io_num     = ST7789_MOSI_GPIO,
        .miso_io_num     = -1,
        .sclk_io_num     = ST7789_SCK_GPIO,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = ST7789_WIDTH * ST7789_HEIGHT * 2 + 8,
    };

    ret = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    ESP_ERROR_CHECK(ret);

    spi_device_interface_config_t dev_cfg = {
        .mode           = 0,                            /* CPOL=0, CPHA=0 */
        .clock_speed_hz = 40 * 1000 * 1000,             /* 40MHz */
        .spics_io_num   = ST7789_CS_GPIO,
        .queue_size     = 7,
        .flags          = SPI_DEVICE_NO_DUMMY,
    };

    ret = spi_bus_add_device(SPI2_HOST, &dev_cfg, &spi_dev);
    ESP_ERROR_CHECK(ret);

    /* 执行初始化序列 */
    const uint8_t *cmd = init_cmds;
    size_t remaining = sizeof(init_cmds);
    while (remaining > 0) {
        uint8_t reg = cmd[0];
        uint8_t type = cmd[1];

        if (type == 0x80) {
            /* 无参数命令 */
            st7789_send_cmd(reg);
            uint8_t delay_ms = cmd[2];
            if (delay_ms > 0) vTaskDelay(pdMS_TO_TICKS(delay_ms));
            cmd += 3;
            remaining -= 3;
        } else {
            /* 带参数命令 */
            uint8_t len = type;
            st7789_send_cmd(reg);
            st7789_send_data(cmd + 2, len);
            uint8_t delay_ms = cmd[2 + len];
            if (delay_ms > 0) vTaskDelay(pdMS_TO_TICKS(delay_ms));
            cmd += 3 + len;
            remaining -= (3 + len);
        }
    }

    /*
     * Power-on diagnostic pattern. If these color bands appear but the UI does
     * not, the raw ST7789 path is good and the issue is in the LVGL/UI layer.
     */
    st7789_fill_rect(0, 0, ST7789_WIDTH, ST7789_HEIGHT / 3, 0xF800);
    st7789_fill_rect(0, ST7789_HEIGHT / 3, ST7789_WIDTH, ST7789_HEIGHT / 3, 0x07E0);
    st7789_fill_rect(0, (ST7789_HEIGHT / 3) * 2, ST7789_WIDTH,
                     ST7789_HEIGHT - (ST7789_HEIGHT / 3) * 2, 0x001F);
    vTaskDelay(pdMS_TO_TICKS(250));
    st7789_fill_screen(0x0000);

    ESP_LOGI(TAG, "Initialized (240x320, SPI 40MHz, RGB565)");
}

/* ================================================================
 * 基本操作
 * ================================================================ */

void st7789_send_cmd(uint8_t cmd)
{
    gpio_set_level(ST7789_DC_GPIO, 0);  /* 命令模式 */

    spi_transaction_t t = {
        .length    = 8,
        .tx_buffer = &cmd,
    };
    spi_device_transmit(spi_dev, &t);
}

void st7789_send_data(const uint8_t *data, size_t len)
{
    gpio_set_level(ST7789_DC_GPIO, 1);  /* 数据模式 */

    spi_transaction_t t = {
        .length    = len * 8,
        .tx_buffer = data,
    };
    spi_device_transmit(spi_dev, &t);
}

void st7789_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t data[4];

    /* 列地址 */
    st7789_send_cmd(0x2A);
    data[0] = (x0 >> 8) & 0xFF;
    data[1] = x0 & 0xFF;
    data[2] = (x1 >> 8) & 0xFF;
    data[3] = x1 & 0xFF;
    st7789_send_data(data, 4);

    /* 行地址 */
    st7789_send_cmd(0x2B);
    data[0] = (y0 >> 8) & 0xFF;
    data[1] = y0 & 0xFF;
    data[2] = (y1 >> 8) & 0xFF;
    data[3] = y1 & 0xFF;
    st7789_send_data(data, 4);

    /* 写 RAM */
    st7789_send_cmd(0x2C);
}

void st7789_write_pixels(const uint16_t *data, size_t len)
{
    gpio_set_level(ST7789_DC_GPIO, 1);

    /* ESP32 小端 → ST7789 大端: 逐像素高低字节交换 */
    static uint16_t swap_buf[512];
    size_t remain = len;

    while (remain > 0) {
        size_t batch = (remain > 512) ? 512 : remain;
        for (size_t i = 0; i < batch; i++) {
            uint16_t c = data[i];
            swap_buf[i] = (uint16_t)((c << 8) | (c >> 8));
        }
        spi_transaction_t t = {
            .length    = batch * 16,
            .tx_buffer = swap_buf,
        };
        spi_device_transmit(spi_dev, &t);
        data   += batch;
        remain -= batch;
    }
}

void st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                       uint16_t color)
{
    if (w == 0 || h == 0) return;

    st7789_set_window(x, y, x + w - 1, y + h - 1);

    /* 批量填充 (DMA 模式) */
    size_t pixel_count = (size_t)w * h;

    /* 用栈上缓冲区批量填充, 避免大内存分配 */
    static uint16_t fill_buf[ST7789_WIDTH * 2];  /* 缓存两行 */

    if (pixel_count <= sizeof(fill_buf) / sizeof(fill_buf[0])) {
        for (size_t i = 0; i < pixel_count; i++) {
            fill_buf[i] = color;
        }
        st7789_write_pixels(fill_buf, pixel_count);
    } else {
        for (size_t i = 0; i < w * 2 && i < sizeof(fill_buf) / sizeof(uint16_t); i++) {
            fill_buf[i] = color;
        }
        size_t rows_per_batch = sizeof(fill_buf) / sizeof(uint16_t) / w;
        if (rows_per_batch == 0) rows_per_batch = 1;

        for (uint16_t row = 0; row < h; row += (uint16_t)rows_per_batch) {
            uint16_t batch = ((uint16_t)rows_per_batch < h - row) ?
                             (uint16_t)rows_per_batch : (h - row);
            st7789_set_window(x, y + row, x + w - 1, y + row + batch - 1);
            st7789_write_pixels(fill_buf, (size_t)w * batch);
        }
    }
}

void st7789_fill_screen(uint16_t color)
{
    st7789_fill_rect(0, 0, ST7789_WIDTH, ST7789_HEIGHT, color);
}

void st7789_backlight(uint8_t on)
{
    /* 背光固定接 3.3V, 不需要控制 */
    (void)on;
}

void st7789_set_madctl(uint8_t value)
{
    st7789_send_cmd(0x36);
    uint8_t data = value;
    st7789_send_data(&data, 1);
}
