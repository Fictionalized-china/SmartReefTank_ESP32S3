/**
 * pH Sensor ADC Driver — Implementation
 */

#include "ph_adc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

static const char *TAG = "ph_adc";
static adc_oneshot_unit_handle_t adc1_handle = NULL;
static adc_cali_handle_t cali_handle = NULL;

void ph_adc_init(void)
{
    /* ADC1 配置 */
    adc_oneshot_unit_init_cfg_t init_cfg = {
        .unit_id = ADC_UNIT_1,
        .clk_src = ADC_DIGI_CLK_SRC_DEFAULT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_cfg, &adc1_handle));

    /* 通道配置: GPIO1, 12-bit, 3.3V 衰减 */
    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten    = ADC_ATTEN_DB_12,  /* 0~3.3V 量程 */
        .bitwidth = ADC_BITWIDTH_12,  /* 12-bit */
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc1_handle,
                    PH_ADC_CHANNEL, &chan_cfg));

    /* 校准 (ESP32-S3 使用 curve_fitting) */
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id  = ADC_UNIT_1,
        .chan     = PH_ADC_CHANNEL,
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &cali_handle)
        != ESP_OK) {
        cali_handle = NULL;
        ESP_LOGW(TAG, "ADC calibration not available, using raw values");
    }

    ESP_LOGI(TAG, "Initialized (GPIO1, 12-bit, 0-3.3V)");
}

uint16_t ph_adc_read_raw(void)
{
    int raw = 0;
    ESP_ERROR_CHECK(adc_oneshot_read(adc1_handle, PH_ADC_CHANNEL, &raw));
    return (uint16_t)raw;
}

float ph_adc_to_ph(uint16_t raw, float offset, float scale)
{
    float voltage;
    if (cali_handle) {
        int mv = 0;
        adc_cali_raw_to_voltage(cali_handle, raw, &mv);
        voltage = (float)mv / 1000.0f;
    } else {
        voltage = (float)raw * 3.3f / 4095.0f;
    }

    /* pH = voltage * 4.24 * scale + offset
     *   4.24 基于 pH 0-14 → 0-3.3V 的典型映射系数 */
    return voltage * 4.24f * scale + offset;
}

float ph_adc_read_ph(float offset, float scale)
{
    uint32_t sum = 0;
    for (int i = 0; i < PH_ADC_SAMPLES; i++) {
        sum += ph_adc_read_raw();
    }
    uint16_t avg = (uint16_t)(sum / PH_ADC_SAMPLES);
    return ph_adc_to_ph(avg, offset, scale);
}
