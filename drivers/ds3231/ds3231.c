/**
 * DS3231 RTC Driver — Implementation
 *
 * BCD 编码的 DS3231 寄存器读写。
 */

#include "ds3231.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include <string.h>

static const char *TAG = "ds3231";
static i2c_master_bus_handle_t i2c_bus = NULL;
static i2c_master_dev_handle_t i2c_dev = NULL;
static char g_time_str[6] = "--:--";

/* ================================================================
 * I2C 读写工具
 * ================================================================ */

static esp_err_t i2c_write_reg(uint8_t reg_addr, const uint8_t *data, size_t len)
{
    uint8_t buf[len + 1];
    buf[0] = reg_addr;
    memcpy(buf + 1, data, len);
    return i2c_master_transmit(i2c_dev, buf, len + 1, pdMS_TO_TICKS(100));
}

static esp_err_t i2c_read_reg(uint8_t reg_addr, uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(i2c_dev, &reg_addr, 1,
                                        data, len, pdMS_TO_TICKS(100));
}

/* ================================================================
 * BCD 转换
 * ================================================================ */

static inline uint8_t dec2bcd(uint8_t val) {
    return ((val / 10) << 4) | (val % 10);
}

static inline uint8_t bcd2dec(uint8_t val) {
    return ((val >> 4) * 10) + (val & 0x0F);
}

/* ================================================================
 * 初始化
 * ================================================================ */

bool ds3231_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port     = I2C_NUM_0,
        .sda_io_num   = DS3231_I2C_SDA_GPIO,
        .scl_io_num   = DS3231_I2C_SCL_GPIO,
        .clk_source   = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus));

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = DS3231_I2C_ADDR,
        .scl_speed_hz    = 100000,
    };

    esp_err_t ret = i2c_master_bus_add_device(i2c_bus, &dev_cfg, &i2c_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add DS3231 device");
        return false;
    }

    /* 探测设备 */
    ret = i2c_master_probe(i2c_bus, DS3231_I2C_ADDR, pdMS_TO_TICKS(100));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "DS3231 not detected at 0x%02X", DS3231_I2C_ADDR);
        return false;
    }

    ESP_LOGI(TAG, "Initialized (I2C 100kHz, addr 0x%02X)", DS3231_I2C_ADDR);
    return true;
}

i2c_master_bus_handle_t ds3231_get_i2c_bus(void)
{
    return i2c_bus;
}

/* ================================================================
 * 时间读写
 * ================================================================ */

bool ds3231_read_time(struct tm *timeinfo)
{
    uint8_t regs[7];
    if (i2c_read_reg(0x00, regs, 7) != ESP_OK) {
        return false;
    }

    timeinfo->tm_sec  = bcd2dec(regs[0] & 0x7F);
    timeinfo->tm_min  = bcd2dec(regs[1]);
    timeinfo->tm_hour = bcd2dec(regs[2] & 0x3F);
    timeinfo->tm_wday = bcd2dec(regs[3]) - 1;  /* DS3231: 1-7 → tm: 0-6 */
    timeinfo->tm_mday = bcd2dec(regs[4]);
    timeinfo->tm_mon  = bcd2dec(regs[5] & 0x1F) - 1;  /* DS3231: 1-12 → tm: 0-11 */
    timeinfo->tm_year = bcd2dec(regs[6]) + 100;         /* DS3231: 0-99 → tm: years since 1900 */

    return true;
}

bool ds3231_write_time(const struct tm *timeinfo)
{
    uint8_t regs[7];
    regs[0] = dec2bcd(timeinfo->tm_sec);
    regs[1] = dec2bcd(timeinfo->tm_min);
    regs[2] = dec2bcd(timeinfo->tm_hour);
    regs[3] = dec2bcd(timeinfo->tm_wday + 1);
    regs[4] = dec2bcd(timeinfo->tm_mday);
    regs[5] = dec2bcd(timeinfo->tm_mon + 1);
    regs[6] = dec2bcd(timeinfo->tm_year - 100);

    return i2c_write_reg(0x00, regs, 7) == ESP_OK;
}

void ds3231_get_time_str(char *buf, size_t size)
{
    struct tm ti;
    if (ds3231_read_time(&ti)) {
        snprintf(buf, size, "%02d:%02d", ti.tm_hour, ti.tm_min);
    } else {
        strncpy(buf, "--:--", size);
    }
}

const char *ds3231_get_time_string(void)
{
    struct tm ti;
    if (ds3231_read_time(&ti)) {
        snprintf(g_time_str, sizeof(g_time_str),
                 "%02d:%02d", ti.tm_hour, ti.tm_min);
    }
    return g_time_str;
}
