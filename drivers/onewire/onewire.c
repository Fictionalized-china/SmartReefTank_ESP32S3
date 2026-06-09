/**
 * Software OneWire Driver for ESP32-S3 — Implementation
 */

#include "onewire.h"
#include "driver/gpio.h"
#include "rom/ets_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static int g_onewire_pin = -1;

/* ================================================================
 * 引脚模式切换 (开漏输出 ↔ 输入上拉)
 * ================================================================ */

static void ow_output(void)
{
    gpio_set_direction(g_onewire_pin, GPIO_MODE_OUTPUT_OD);
}

static void ow_input(void)
{
    gpio_set_direction(g_onewire_pin, GPIO_MODE_INPUT);
}

static void ow_low(void)
{
    gpio_set_level(g_onewire_pin, 0);
}

static int ow_read(void)
{
    return gpio_get_level(g_onewire_pin);
}

/* ================================================================
 * 精确微秒延迟 (ets_delay_us)
 * ================================================================ */

#define OW_DELAY_US(us) ets_delay_us(us)

/* ================================================================
 * API
 * ================================================================ */

void onewire_init(int gpio_pin)
{
    g_onewire_pin = gpio_pin;

    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << gpio_pin),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
}

bool onewire_reset(void)
{
    uint8_t presence;

    portDISABLE_INTERRUPTS();

    /* 拉低 480µs */
    ow_output();
    ow_low();
    OW_DELAY_US(480);

    /* 释放总线 70µs */
    ow_input();
    OW_DELAY_US(70);

    /* 读从机应答 */
    presence = ow_read() ? 0 : 1;

    /* 等待复位结束 */
    OW_DELAY_US(410);

    portENABLE_INTERRUPTS();

    return (presence == 1);
}

void onewire_write_bit(uint8_t bit)
{
    portDISABLE_INTERRUPTS();

    ow_output();
    ow_low();

    if (bit) {
        /* 写 1: 拉低 6µs, 释放 64µs */
        OW_DELAY_US(6);
        ow_input();
        OW_DELAY_US(64);
    } else {
        /* 写 0: 拉低 60µs, 释放 10µs */
        OW_DELAY_US(60);
        ow_input();
        OW_DELAY_US(10);
    }

    portENABLE_INTERRUPTS();
}

uint8_t onewire_read_bit(void)
{
    uint8_t bit;

    portDISABLE_INTERRUPTS();

    /* 主机拉低 6µs 启动读时隙 */
    ow_output();
    ow_low();
    OW_DELAY_US(6);

    /* 释放总线, 等 9µs 后采样 */
    ow_input();
    OW_DELAY_US(9);

    bit = ow_read() ? 1 : 0;

    /* 等时隙结束 */
    OW_DELAY_US(55);

    portENABLE_INTERRUPTS();

    return bit;
}

void onewire_write_byte(uint8_t data)
{
    for (uint8_t i = 0; i < 8; i++) {
        onewire_write_bit(data & 0x01);
        data >>= 1;
    }
}

uint8_t onewire_read_byte(void)
{
    uint8_t data = 0;
    for (uint8_t i = 0; i < 8; i++) {
        data >>= 1;
        if (onewire_read_bit()) {
            data |= 0x80;
        }
    }
    return data;
}

/* ================================================================
 * Dallas CRC-8 (poly=0x31, init=0x00)
 * ================================================================ */

uint8_t onewire_crc8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0;
    while (len--) {
        uint8_t inbyte = *data++;
        for (uint8_t i = 0; i < 8; i++) {
            uint8_t mix = (crc ^ inbyte) & 0x01;
            crc >>= 1;
            if (mix) crc ^= 0x8C;
            inbyte >>= 1;
        }
    }
    return crc;
}
