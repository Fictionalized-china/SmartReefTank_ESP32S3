/**
 * AT24C32 EEPROM Driver — Implementation
 */

#include "at24c32.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "at24c32";
static i2c_master_dev_handle_t i2c_dev = NULL;
static i2c_master_bus_handle_t *i2c_bus_ptr = NULL;

/* 外部 I2C 总线句柄 (由 ds3231 初始化, 共享同一总线) */
extern i2c_master_bus_handle_t ds3231_get_i2c_bus(void);

bool at24c32_init(void)
{
    i2c_master_bus_handle_t bus = ds3231_get_i2c_bus();
    if (!bus) {
        ESP_LOGE(TAG, "I2C bus not initialized (ds3231 must init first)");
        return false;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = AT24C32_I2C_ADDR,
        .scl_speed_hz    = 100000,
    };

    esp_err_t ret = i2c_master_bus_add_device(bus, &dev_cfg, &i2c_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add AT24C32 device");
        return false;
    }

    /* 探测设备 */
    ret = i2c_master_probe(bus, AT24C32_I2C_ADDR, pdMS_TO_TICKS(100));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "AT24C32 not detected at 0x%02X", AT24C32_I2C_ADDR);
        return false;
    }

    ESP_LOGI(TAG, "Initialized (addr 0x%02X)", AT24C32_I2C_ADDR);
    return true;
}

bool at24c32_write(uint16_t addr, const uint8_t *data, size_t len)
{
    if (!i2c_dev) return false;

    /* AT24C32 使用 16-bit 地址, 但在 I2C 协议中实际只需要高 12 位 */
    uint8_t buf[2 + len];
    buf[0] = (addr >> 8) & 0xFF;
    buf[1] = addr & 0xFF;
    memcpy(buf + 2, data, len);

    esp_err_t ret = i2c_master_transmit(i2c_dev, buf, len + 2,
                                         pdMS_TO_TICKS(100));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Write failed at addr 0x%04X", addr);
        return false;
    }

    /* EEPROM 写周期 5ms */
    vTaskDelay(pdMS_TO_TICKS(10));
    return true;
}

bool at24c32_read(uint16_t addr, uint8_t *data, size_t len)
{
    if (!i2c_dev) return false;

    uint8_t addr_buf[2];
    addr_buf[0] = (addr >> 8) & 0xFF;
    addr_buf[1] = addr & 0xFF;

    esp_err_t ret = i2c_master_transmit_receive(i2c_dev,
                    addr_buf, 2, data, len, pdMS_TO_TICKS(100));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Read failed at addr 0x%04X", addr);
        return false;
    }

    return true;
}

bool at24c32_write_page(uint16_t addr, const uint8_t *data, size_t len)
{
    size_t remaining = len;
    uint16_t cur_addr = addr;
    size_t offset = 0;

    while (remaining > 0) {
        size_t chunk = remaining;
        uint16_t page_end = ((cur_addr / AT24C32_PAGE_SIZE) + 1) * AT24C32_PAGE_SIZE;
        size_t space = page_end - cur_addr;

        if (chunk > space) chunk = space;

        if (!at24c32_write(cur_addr, data + offset, chunk)) {
            return false;
        }

        cur_addr += (uint16_t)chunk;
        offset += chunk;
        remaining -= chunk;
    }

    return true;
}
