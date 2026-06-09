/**
 * DS18B20 Temperature Sensor Driver — Implementation
 */

#include "ds18b20.h"
#include "onewire.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* DS18B20 ROM 命令 */
#define DS18B20_CMD_CONVERT_T      0x44
#define DS18B20_CMD_READ_SCRATCHPAD 0xBE

void ds18b20_init(void)
{
    onewire_init(DS18B20_GPIO);
}

bool ds18b20_start_convert(void)
{
    if (!onewire_reset()) return false;
    onewire_write_byte(0xCC);  /* Skip ROM */
    onewire_write_byte(DS18B20_CMD_CONVERT_T);
    return true;
}

float ds18b20_read_temp(void)
{
    uint8_t scratchpad[9];

    if (!onewire_reset()) return DS18B20_NODATA;

    onewire_write_byte(0xCC);  /* Skip ROM */
    onewire_write_byte(DS18B20_CMD_READ_SCRATCHPAD);

    for (int i = 0; i < 9; i++) {
        scratchpad[i] = onewire_read_byte();
    }

    /* CRC-8 校验 */
    if (onewire_crc8(scratchpad, 8) != scratchpad[8]) {
        return DS18B20_NODATA;
    }

    /* 温度计算 (12-bit 分辨率) */
    int16_t raw = (int16_t)(scratchpad[1] << 8) | scratchpad[0];

    /* 检查是否上电默认值 85°C (850 × 0.0625) */
    if (raw == 0x0550) {
        return DS18B20_NODATA;
    }

    return (float)raw / 16.0f;
}
