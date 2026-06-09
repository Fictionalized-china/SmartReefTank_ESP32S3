#ifndef BLE_TASK_H
#define BLE_TASK_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void ble_task_start(void);
bool ble_is_connected(void);
void ble_notify_status(void);

#ifdef __cplusplus
}
#endif

#endif /* BLE_TASK_H */
