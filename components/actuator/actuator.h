/**
 * SmartReefTank — 执行器驱动 (继电器 + 蜂鸣器)
 *
 * GPIO5=灯光继电器, GPIO6=加热继电器, GPIO14=水泵继电器, GPIO21=蜂鸣器
 * 低电平吸合, 高电平释放
 */

#ifndef ACTUATOR_H
#define ACTUATOR_H

#include "reef_types.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RELAY_LIGHT_GPIO   5
#define RELAY_HEATER_GPIO  6
#define RELAY_PUMP_GPIO    14
#define BUZZER_GPIO        21

/**
 * 初始化执行器 GPIO
 */
void actuator_init(void);

/**
 * 继电器控制
 */
void actuator_relay_light(uint8_t on);
void actuator_relay_heater(uint8_t on);
void actuator_relay_pump(uint8_t on);

/**
 * 蜂鸣器
 */
void actuator_buzzer_on(void);
void actuator_buzzer_off(void);
void actuator_buzzer_beep(int duration_ms);

/**
 * 获取当前执行器状态快照
 */
const actuator_status_t *actuator_get_status(void);

extern actuator_status_t g_actuator_status;

#ifdef __cplusplus
}
#endif

#endif /* ACTUATOR_H */
