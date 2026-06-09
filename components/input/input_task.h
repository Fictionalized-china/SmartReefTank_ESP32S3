/**
 * SmartReefTank — InputTask (按键扫描)
 *
 * 职责:
 *   - 每 10ms 扫描 4 个按键 (GPIO15~18)
 *   - 消抖 (30ms)
 *   - 识别短按/长按/连发事件
 *   - 推送事件到 KeyQueue (→ UITask)
 *
 * Core 1, 优先级 5
 */

#ifndef INPUT_TASK_H
#define INPUT_TASK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 按键 ID */
typedef enum {
    KEY_ID_SET  = 0,
    KEY_ID_UP   = 1,
    KEY_ID_DOWN = 2,
    KEY_ID_BACK = 3,
} key_id_t;

/* 按键事件类型 */
typedef enum {
    KEY_EVENT_SHORT  = 1,   /* 短按 (<1s) */
    KEY_EVENT_LONG   = 2,   /* 长按 (≥1s) */
    KEY_EVENT_REPEAT = 3,   /* 长按连发 (每 200ms) */
    KEY_EVENT_DOUBLE = 4,   /* 双击 (预留) */
} key_event_t;

/* 按键消息 */
typedef struct {
    key_id_t    id;
    key_event_t event;
} key_msg_t;

/**
 * 按键硬件初始化
 */
void input_init(void);

/**
 * 按键扫描任务 (由 main.c 创建)
 */
void input_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* INPUT_TASK_H */
