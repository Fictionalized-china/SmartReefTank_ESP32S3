/**
 * SmartReefTank Display V2 public API.
 */

#ifndef DISPLAY_H
#define DISPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

#define DISPLAY_WIDTH   240
#define DISPLAY_HEIGHT  320

void display_init(void);
void ui_task(void *pvParameters);
void display_show_splash(void);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_H */
