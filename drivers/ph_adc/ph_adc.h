/**
 * pH Sensor ADC Driver
 *
 * GPIO1 → ADC1_CH0
 * 12-bit 分辨率, 3.3V 参考电压
 * 8 次平均采样, pH = voltage * 4.24 * scale + offset
 */

#ifndef PH_ADC_H
#define PH_ADC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PH_ADC_CHANNEL  ADC_CHANNEL_0  /* GPIO1 */
#define PH_ADC_SAMPLES  8              /* 平均次数 */

/**
 * 初始化 pH ADC (ADC1 Ch0, 12-bit, 3.3V 参考)
 */
void ph_adc_init(void);

/**
 * 读取 pH ADC 原始值 (0-4095)
 */
uint16_t ph_adc_read_raw(void);

/**
 * 计算 pH 值
 * raw: ADC 原始值
 * offset: 零点偏移 (默认 0.0)
 * scale: 斜率校准 (默认 1.0)
 * 返回: pH 值
 */
float ph_adc_to_ph(uint16_t raw, float offset, float scale);

/**
 * 读取并计算 pH 值 (8次平均)
 */
float ph_adc_read_ph(float offset, float scale);

#ifdef __cplusplus
}
#endif

#endif /* PH_ADC_H */
