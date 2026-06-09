/**
 * SmartReefTank Display V2
 *
 * LVGL + ST7789 240x320, four-key navigation.
 */

#include "display.h"
#include "input_task.h"
#include "reef_types.h"
#include "st7789.h"
#include "ds3231.h"
#include "cloud_task.h"
#include "actuator.h"
#include "esp_log.h"
#include "lvgl.h"
#include "widgets/lv_canvas.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *TAG = "display";

#define UI_BG          0x0F1820
#define UI_SURFACE     0x18232C
#define UI_SURFACE_2   0x20303A
#define UI_TEXT        0xE6EEF2
#define UI_MUTED       0x8EA0A8
#define UI_ACCENT      0x36B6A5
#define UI_GOOD        0x42C77B
#define UI_WARN        0xD8B449
#define UI_BAD         0xE15D5D
#define UI_LINE        0x2B3B45

#define UI_SAFE_X      20
#define UI_SAFE_Y      20
#define UI_SAFE_W      196

#define FONT_SMALL     (&lv_font_simsun_16_cjk)
#define FONT_BODY      (&lv_font_simsun_16_cjk)
#define FONT_TITLE     (&lv_font_simsun_16_cjk)
#define FONT_NUMBER    (&lv_font_montserrat_24)

typedef enum {
    PAGE_SPLASH = 0,
    PAGE_DASHBOARD,
    PAGE_CONTROL_CENTER,
    PAGE_SETTINGS,
    PAGE_TEMP,
    PAGE_PH,
    PAGE_WATER,
    PAGE_LIGHT,
    PAGE_NETWORK,
    PAGE_SYSTEM,
    PAGE_FACTORY_RESET,
    PAGE_FEEDING,
    PAGE_ABOUT,
    PAGE_COUNT
} page_id_t;

typedef enum {
    UI_MODE_BROWSE = 0,
    UI_MODE_EDIT
} ui_mode_t;

typedef struct {
    const char *title;
    page_id_t target;
} menu_item_t;

static lv_obj_t *s_screens[PAGE_COUNT];
static page_id_t s_page_stack[8];
static int s_stack_depth;
static int s_cursor;
static ui_mode_t s_ui_mode;

static lv_style_t s_style_screen;
static lv_style_t s_style_row;
static lv_style_t s_style_row_sel;

static lv_obj_t *s_dash_time;
static lv_obj_t *s_dash_wifi;
static lv_obj_t *s_dash_cloud;
static lv_obj_t *s_dash_health_canvas;
static lv_obj_t *s_dash_health_text;
static lv_color_t s_health_canvas_buf[64 * 64];
static lv_obj_t *s_dash_temp;
static lv_obj_t *s_dash_temp_ok;
static lv_obj_t *s_dash_ph;
static lv_obj_t *s_dash_ph_ok;
static lv_obj_t *s_dash_water;
static lv_obj_t *s_dash_water_ok;
static lv_obj_t *s_dash_light;
static lv_obj_t *s_dash_light_ok;
static lv_obj_t *s_dash_mode;
static lv_obj_t *s_dash_alarm;
static lv_obj_t *s_dash_id;

static lv_obj_t *s_menu_rows[PAGE_COUNT][8];
static const menu_item_t *s_active_menu;
static int s_active_menu_count;

static lv_obj_t *s_detail_rows[PAGE_COUNT][7];
static lv_obj_t *s_detail_values[PAGE_COUNT][7];
static int s_detail_count;
static uint16_t s_ph_cal_adc7;
static uint16_t s_ph_cal_adc10;
static bool s_factory_confirm;

static const menu_item_t s_control_menu[] = {
    {"光控制", PAGE_LIGHT},
    {"Feed", PAGE_FEEDING},
    {"AUTO/MAN", PAGE_DASHBOARD},
    {"系统", PAGE_SETTINGS},
};

static const menu_item_t s_settings_menu[] = {
    {"温度", PAGE_TEMP},
    {"pH Cal", PAGE_PH},
    {"水位", PAGE_WATER},
    {"光 Time", PAGE_LIGHT},
    {"WiFi", PAGE_NETWORK},
    {"系统信息", PAGE_SYSTEM},
    {"Reset", PAGE_FACTORY_RESET},
};

static void dashboard_update(void);
static void detail_update(void);

static void st7789_lvgl_flush(lv_disp_drv_t *drv,
                              const lv_area_t *area,
                              lv_color_t *color_map)
{
    uint16_t w = (uint16_t)(area->x2 - area->x1 + 1);
    uint16_t h = (uint16_t)(area->y2 - area->y1 + 1);
    st7789_set_window((uint16_t)area->x1, (uint16_t)area->y1,
                      (uint16_t)area->x2, (uint16_t)area->y2);
    st7789_write_pixels((uint16_t *)color_map, (size_t)w * h);
    lv_disp_flush_ready(drv);
}

static void init_styles(void)
{
    lv_style_init(&s_style_screen);
    lv_style_set_bg_color(&s_style_screen, lv_color_hex(UI_BG));
    lv_style_set_bg_opa(&s_style_screen, LV_OPA_COVER);
    lv_style_set_border_width(&s_style_screen, 0);
    lv_style_set_pad_all(&s_style_screen, 0);

    lv_style_init(&s_style_row);
    lv_style_set_bg_color(&s_style_row, lv_color_hex(UI_SURFACE));
    lv_style_set_bg_opa(&s_style_row, LV_OPA_COVER);
    lv_style_set_border_width(&s_style_row, 0);
    lv_style_set_radius(&s_style_row, 4);
    lv_style_set_pad_all(&s_style_row, 0);

    lv_style_init(&s_style_row_sel);
    lv_style_set_bg_color(&s_style_row_sel, lv_color_hex(UI_SURFACE_2));
    lv_style_set_bg_opa(&s_style_row_sel, LV_OPA_COVER);
    lv_style_set_border_width(&s_style_row_sel, 0);
    lv_style_set_radius(&s_style_row_sel, 4);
    lv_style_set_pad_all(&s_style_row_sel, 0);
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y,
                       const lv_font_t *font, uint32_t color)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

static lv_obj_t *label_box(lv_obj_t *parent, const char *text, int x, int y,
                           int w, const lv_font_t *font, uint32_t color,
                           lv_text_align_t align)
{
    lv_obj_t *obj = label(parent, text, x, y, font, color);
    lv_obj_set_width(obj, w);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(obj, align, 0);
    return obj;
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 4, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
    return obj;
}

static void push_page(page_id_t page)
{
    if (s_stack_depth < (int)(sizeof(s_page_stack) / sizeof(s_page_stack[0]))) {
        s_page_stack[s_stack_depth++] = page;
    }
}

static page_id_t current_page(void)
{
    return s_stack_depth > 0 ? s_page_stack[s_stack_depth - 1] : PAGE_DASHBOARD;
}

static void load_page(page_id_t page)
{
    if (page >= PAGE_COUNT || !s_screens[page]) return;

    s_cursor = 0;
    s_ui_mode = UI_MODE_BROWSE;
    lv_scr_load(s_screens[page]);
    ESP_LOGI(TAG, "Page loaded: %d", page);

    if (page == PAGE_DASHBOARD) dashboard_update();
    else detail_update();
}

static void navigate_to(page_id_t page)
{
    push_page(page);
    load_page(page);
}

static void go_back(void)
{
    if (s_stack_depth > 1) {
        s_stack_depth--;
        load_page(current_page());
    } else {
        s_stack_depth = 0;
        push_page(PAGE_DASHBOARD);
        load_page(PAGE_DASHBOARD);
    }
}

static uint32_t value_color(bool ok)
{
    return ok ? UI_GOOD : UI_BAD;
}

static int reef_health_score(void)
{
    int score = 100;
    float delta = g_latest_sensor.temperature - g_config.temp_target;
    if (delta < 0) delta = -delta;

    score -= (int)(delta * 12.0f);
    if (!g_latest_sensor.water_ok) score -= 35;
    if (g_latest_sensor.temperature <= g_config.temp_low ||
        g_latest_sensor.temperature >= g_config.temp_high) {
        score -= 20;
    }

    if (score < 0) score = 0;
    if (score > 100) score = 100;
    return score;
}

static void health_canvas_draw(int score, uint32_t color)
{
    if (!s_dash_health_canvas) return;

    lv_canvas_fill_bg(s_dash_health_canvas, lv_color_hex(UI_SURFACE), LV_OPA_TRANSP);

    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.width = 8;
    arc.rounded = 1;
    arc.color = lv_color_hex(UI_LINE);
    lv_canvas_draw_arc(s_dash_health_canvas, 32, 32, 25, 0, 360, &arc);

    if (score > 0) {
        int end_angle = 270 + (score * 360) / 100;
        arc.color = lv_color_hex(color);
        if (end_angle <= 360) {
            lv_canvas_draw_arc(s_dash_health_canvas, 32, 32, 25, 270, end_angle, &arc);
        } else {
            lv_canvas_draw_arc(s_dash_health_canvas, 32, 32, 25, 270, 360, &arc);
            lv_canvas_draw_arc(s_dash_health_canvas, 32, 32, 25, 0, end_angle - 360, &arc);
        }
    }

    lv_obj_invalidate(s_dash_health_canvas);
}

static void set_ok_label(lv_obj_t *obj, bool ok)
{
    lv_label_set_text(obj, ok ? "o" : "!");
    lv_obj_set_style_text_color(obj, lv_color_hex(value_color(ok)), 0);
}

static void create_status_bar(lv_obj_t *scr)
{
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_set_size(bar, UI_SAFE_W, 18);
    lv_obj_set_pos(bar, UI_SAFE_X, UI_SAFE_Y);
    lv_obj_set_style_bg_color(bar, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    s_dash_wifi = label_box(bar, "WiFi", 4, 1, 44, FONT_SMALL, UI_MUTED, LV_TEXT_ALIGN_LEFT);
    s_dash_cloud = label_box(bar, "Cloud", 52, 1, 54, FONT_SMALL, UI_MUTED, LV_TEXT_ALIGN_LEFT);
    s_dash_time = label_box(bar, "--:--", 144, 1, 46, FONT_SMALL, UI_TEXT, LV_TEXT_ALIGN_RIGHT);
}

static void create_metric_row(lv_obj_t *parent, int y, const char *name,
                              lv_obj_t **value_out, lv_obj_t **ok_out)
{
    label_box(parent, name, 6, y + 2, 48, FONT_BODY, UI_TEXT, LV_TEXT_ALIGN_LEFT);
    *value_out = label_box(parent, "--", 64, y + 2, 66, FONT_BODY, UI_TEXT, LV_TEXT_ALIGN_LEFT);
    *ok_out = label_box(parent, "o", 142, y + 2, 22, FONT_BODY, UI_GOOD, LV_TEXT_ALIGN_RIGHT);
}

static void create_dashboard_page(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_add_style(scr, &s_style_screen, 0);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
    create_status_bar(scr);

    lv_obj_t *health = panel(scr, UI_SAFE_X, 46, UI_SAFE_W, 66);
    label(health, "健康", 10, 6, FONT_SMALL, UI_MUTED);

    s_dash_health_canvas = lv_canvas_create(health);
    lv_canvas_set_buffer(s_dash_health_canvas, s_health_canvas_buf, 64, 64, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(s_dash_health_canvas, 66, 4);
    lv_obj_clear_flag(s_dash_health_canvas, LV_OBJ_FLAG_CLICKABLE);

    s_dash_health_text = label_box(health, "100%", 66, 25, 64, FONT_NUMBER, UI_TEXT, LV_TEXT_ALIGN_CENTER);

    lv_obj_t *metrics = panel(scr, UI_SAFE_X, 120, UI_SAFE_W, 98);
    create_metric_row(metrics, 4, "温度", &s_dash_temp, &s_dash_temp_ok);
    create_metric_row(metrics, 27, "pH", &s_dash_ph, &s_dash_ph_ok);
    create_metric_row(metrics, 50, "水位", &s_dash_water, &s_dash_water_ok);
    create_metric_row(metrics, 73, "光", &s_dash_light, &s_dash_light_ok);

    lv_obj_t *status = panel(scr, UI_SAFE_X, 226, UI_SAFE_W, 42);
    label(status, "模式", 10, 4, FONT_SMALL, UI_MUTED);
    s_dash_mode = label_box(status, "--", 64, 4, 66, FONT_SMALL, UI_TEXT, LV_TEXT_ALIGN_LEFT);
    label(status, "Alarm", 10, 23, FONT_SMALL, UI_MUTED);
    s_dash_alarm = label_box(status, "--", 64, 23, 66, FONT_SMALL, UI_TEXT, LV_TEXT_ALIGN_LEFT);

    s_dash_id = label_box(scr, "ID: ------", UI_SAFE_X, 278, UI_SAFE_W, FONT_SMALL, UI_MUTED, LV_TEXT_ALIGN_LEFT);

    s_screens[PAGE_DASHBOARD] = scr;
}

static void dashboard_update(void)
{
    char buf[32];
    const char *time_str = ds3231_get_time_string();
    if (s_dash_time) lv_label_set_text(s_dash_time, time_str ? time_str : "--:--");

    if (s_dash_wifi) {
        lv_label_set_text(s_dash_wifi, cloud_is_wifi_connected() ? "WiFi" : "WiFi!");
        lv_obj_set_style_text_color(s_dash_wifi,
            lv_color_hex(cloud_is_wifi_connected() ? UI_GOOD : UI_BAD), 0);
    }
    if (s_dash_cloud) {
        lv_label_set_text(s_dash_cloud, cloud_is_cloud_ok() ? "Cloud" : "OFF");
        lv_obj_set_style_text_color(s_dash_cloud,
            lv_color_hex(cloud_is_cloud_ok() ? UI_GOOD : UI_WARN), 0);
    }

    int score = reef_health_score();
    snprintf(buf, sizeof(buf), "%d%%", score);
    lv_label_set_text(s_dash_health_text, buf);
    uint32_t hc = score >= 70 ? UI_GOOD : (score >= 40 ? UI_WARN : UI_BAD);
    health_canvas_draw(score, hc);
    lv_obj_set_style_text_color(s_dash_health_text, lv_color_hex(hc), 0);

    snprintf(buf, sizeof(buf), "%.1fC", g_latest_sensor.temperature);
    lv_label_set_text(s_dash_temp, buf);
    bool temp_ok = g_latest_sensor.temperature > g_config.temp_low &&
                   g_latest_sensor.temperature < g_config.temp_high;
    set_ok_label(s_dash_temp_ok, temp_ok);

    snprintf(buf, sizeof(buf), "%.2f", g_latest_sensor.ph_value);
    lv_label_set_text(s_dash_ph, buf);
    set_ok_label(s_dash_ph_ok, g_latest_sensor.ph_value >= 8.0f &&
                                g_latest_sensor.ph_value <= 8.5f);

    lv_label_set_text(s_dash_water, g_latest_sensor.water_ok ? "正常" : "Low");
    set_ok_label(s_dash_water_ok, g_latest_sensor.water_ok != 0);

    lv_label_set_text(s_dash_light, g_actuator_status.relay_light ? "ON" : "OFF");
    set_ok_label(s_dash_light_ok, true);

    lv_label_set_text(s_dash_mode, g_config.ctrl_mode ? "AUTO" : "MAN");
    lv_label_set_text(s_dash_alarm, g_config.alarm_enable ? "ON" : "OFF");
    lv_obj_set_style_text_color(s_dash_alarm,
        lv_color_hex(g_config.alarm_enable ? UI_GOOD : UI_MUTED), 0);

    int len = (int)strlen(g_device_id);
    snprintf(buf, sizeof(buf), "ID: %s", len > 6 ? g_device_id + len - 6 : g_device_id);
    lv_label_set_text(s_dash_id, buf);
}

static void refresh_menu_selection(void)
{
    for (int i = 0; i < s_active_menu_count; i++) {
        lv_obj_t *row = s_menu_rows[current_page()][i];
        if (!row) continue;
        lv_obj_remove_style(row, &s_style_row, 0);
        lv_obj_remove_style(row, &s_style_row_sel, 0);
        lv_obj_add_style(row,
                         i == s_cursor ? &s_style_row_sel : &s_style_row, 0);
    }
}

static void create_menu_page(page_id_t page, const char *title,
                             const menu_item_t *items, int count)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_add_style(scr, &s_style_screen, 0);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);

    label_box(scr, title, 12, 12, 160, FONT_TITLE, UI_TEXT, LV_TEXT_ALIGN_LEFT);
    label(scr, "返回", 192, 12, FONT_SMALL, UI_MUTED);

    for (int i = 0; i < count; i++) {
        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_set_size(row, 216, 32);
        lv_obj_set_pos(row, 12, 54 + i * 38);
        lv_obj_add_style(row, i == 0 ? &s_style_row_sel : &s_style_row, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        s_menu_rows[page][i] = row;
        label(row, LV_SYMBOL_RIGHT, 10, 8, FONT_SMALL, UI_ACCENT);
        label_box(row, items[i].title, 30, 7, 170, FONT_BODY, UI_TEXT, LV_TEXT_ALIGN_LEFT);
    }

    s_screens[page] = scr;
}

static void create_detail_page(page_id_t page, const char *title)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_add_style(scr, &s_style_screen, 0);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);

    label_box(scr, title, 12, 12, 160, FONT_TITLE, UI_TEXT, LV_TEXT_ALIGN_LEFT);
    label(scr, "返回", 192, 12, FONT_SMALL, UI_MUTED);

    for (int i = 0; i < 7; i++) {
        s_detail_rows[page][i] = lv_obj_create(scr);
        lv_obj_set_size(s_detail_rows[page][i], 216, 30);
        lv_obj_set_pos(s_detail_rows[page][i], 12, 54 + i * 35);
        lv_obj_add_style(s_detail_rows[page][i], i == 0 ? &s_style_row_sel : &s_style_row, 0);
        lv_obj_clear_flag(s_detail_rows[page][i], LV_OBJ_FLAG_SCROLLABLE);
        label_box(s_detail_rows[page][i], "--", 10, 7, 100, FONT_BODY, UI_TEXT, LV_TEXT_ALIGN_LEFT);
        s_detail_values[page][i] = label_box(s_detail_rows[page][i], "--", 118, 7,
                                             88, FONT_BODY, UI_TEXT, LV_TEXT_ALIGN_RIGHT);
    }

    s_screens[page] = scr;
}

static void set_row(int index, const char *name, const char *value)
{
    page_id_t page = current_page();
    if (index >= 7) return;
    if (!s_detail_rows[page][index]) return;
    lv_obj_t *name_label = lv_obj_get_child(s_detail_rows[page][index], 0);
    lv_label_set_text(name_label, name);
    lv_label_set_text(s_detail_values[page][index], value);
    if (index < s_detail_count) lv_obj_clear_flag(s_detail_rows[page][index], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_detail_rows[page][index], LV_OBJ_FLAG_HIDDEN);
}

static void detail_selection_update(void)
{
    for (int i = 0; i < 7; i++) {
        lv_obj_t *row = s_detail_rows[current_page()][i];
        if (!row) continue;
        lv_obj_remove_style(row, &s_style_row, 0);
        lv_obj_remove_style(row, &s_style_row_sel, 0);
        lv_obj_add_style(row,
                         i == s_cursor ? &s_style_row_sel : &s_style_row, 0);
        lv_obj_set_style_border_width(row,
                                      (s_ui_mode == UI_MODE_EDIT && i == s_cursor) ? 1 : 0, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(UI_ACCENT), 0);
    }
}

static void detail_update(void)
{
    char buf[48];
    page_id_t page = current_page();
    s_detail_count = 0;

    if (page == PAGE_CONTROL_CENTER) {
        s_active_menu = s_control_menu;
        s_active_menu_count = (int)(sizeof(s_control_menu) / sizeof(s_control_menu[0]));
        refresh_menu_selection();
        return;
    }
    if (page == PAGE_SETTINGS) {
        s_active_menu = s_settings_menu;
        s_active_menu_count = (int)(sizeof(s_settings_menu) / sizeof(s_settings_menu[0]));
        refresh_menu_selection();
        return;
    }

    if (page == PAGE_TEMP) {
        s_detail_count = 5;
        snprintf(buf, sizeof(buf), "%.1fC", g_latest_sensor.temperature);
        set_row(0, "当前", buf);
        snprintf(buf, sizeof(buf), "%.1fC", g_config.temp_target);
        set_row(1, "Target", buf);
        snprintf(buf, sizeof(buf), "%.1fC", g_config.temp_hysteresis);
        set_row(2, "回差", buf);
        snprintf(buf, sizeof(buf), "%.1fC", g_config.temp_low);
        set_row(3, "低温Alarm", buf);
        snprintf(buf, sizeof(buf), "%.1fC", g_config.temp_high);
        set_row(4, "高温Alarm", buf);
    } else if (page == PAGE_PH) {
        s_detail_count = 6;
        snprintf(buf, sizeof(buf), "%.2f", g_latest_sensor.ph_value);
        set_row(0, "当前", buf);
        snprintf(buf, sizeof(buf), "%u", g_latest_sensor.ph_adc);
        set_row(1, "ADC", buf);
        snprintf(buf, sizeof(buf), "%.2f", g_config.ph_offset);
        set_row(2, "Offset", buf);
        snprintf(buf, sizeof(buf), "%.2f", g_config.ph_scale);
        set_row(3, "Scale", buf);
        snprintf(buf, sizeof(buf), "%u", s_ph_cal_adc7);
        set_row(4, "pH7 Cal", s_ph_cal_adc7 ? buf : "SET");
        snprintf(buf, sizeof(buf), "%u", s_ph_cal_adc10);
        set_row(5, "pH10 Cal", s_ph_cal_adc10 ? buf : "SET");
    } else if (page == PAGE_WATER) {
        s_detail_count = 3;
        set_row(0, "Status", g_latest_sensor.water_ok ? "正常" : "Low");
        if (g_config.ctrl_mode) {
            snprintf(buf, sizeof(buf), "%s AUTO", g_actuator_status.relay_pump ? "ON" : "OFF");
            set_row(1, "Pump", buf);
        } else {
            set_row(1, "Pump", g_actuator_status.relay_pump ? "ON" : "OFF");
        }
        snprintf(buf, sizeof(buf), "%us", g_config.refill_seconds);
        set_row(2, "Max", buf);
    } else if (page == PAGE_LIGHT) {
        s_detail_count = 5;
        if (g_config.ctrl_mode) {
            snprintf(buf, sizeof(buf), "%s AUTO", g_actuator_status.relay_light ? "ON" : "OFF");
            set_row(0, "Relay", buf);
        } else {
            set_row(0, "Relay", g_actuator_status.relay_light ? "ON" : "OFF");
        }
        snprintf(buf, sizeof(buf), "%02d:%02d", g_config.light_on_h, g_config.light_on_m);
        set_row(1, "ON Time", buf);
        snprintf(buf, sizeof(buf), "%02d:%02d", g_config.light_off_h, g_config.light_off_m);
        set_row(2, "OFF Time", buf);
        set_row(3, "模式", g_config.ctrl_mode ? "AUTO" : "MAN");
        set_row(4, "Level", "N/A");
    } else if (page == PAGE_NETWORK) {
        s_detail_count = 7;
        set_row(0, "WiFi", cloud_is_wifi_connected() ? "OK" : "OFF");
        set_row(1, "SSID", g_config.wifi_ssid[0] ? g_config.wifi_ssid : "-");
        set_row(2, "IP", cloud_get_ip_string());
        int len = (int)strlen(g_device_id);
        snprintf(buf, sizeof(buf), "%s", len > 6 ? g_device_id + len - 6 : g_device_id);
        set_row(3, "ID", buf);
        set_row(4, "AP", cloud_is_config_ap_active() ? "ON" : "OFF");
        set_row(5, "AP IP", cloud_is_config_ap_active() ? cloud_get_config_ap_ip_string() : "-");
        set_row(6, "AP SSID", "SmartReefTank-Setup");
    } else if (page == PAGE_SYSTEM) {
        s_detail_count = 6;
        set_row(0, "FW", "ESP V2");
        set_row(1, "WiFi", cloud_is_wifi_connected() ? "正常" : "OFF");
        set_row(2, "Cloud", cloud_is_cloud_ok() ? "正常" : "WAIT");
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)(xTaskGetTickCount() * portTICK_PERIOD_MS / 1000));
        set_row(3, "Uptime", buf);
        set_row(4, "ID", g_device_id);
        set_row(5, "Code", g_reg_code);
    } else if (page == PAGE_FACTORY_RESET) {
        s_detail_count = 2;
        set_row(0, "Action", s_factory_confirm ? "Again" : "Hold SET");
        set_row(1, "OK?", s_factory_confirm ? "Ready" : "No");
    } else if (page == PAGE_FEEDING) {
        s_detail_count = 1;
        set_row(0, "Feed", "Soon");
    } else if (page == PAGE_ABOUT) {
        s_detail_count = 2;
        set_row(0, "Product", "SmartReefTank");
        set_row(1, "主控", "ESP32-S3");
    }

    for (int i = s_detail_count; i < 7; i++) {
        if (s_detail_rows[page][i]) lv_obj_add_flag(s_detail_rows[page][i], LV_OBJ_FLAG_HIDDEN);
    }
    if (s_cursor >= s_detail_count) s_cursor = s_detail_count - 1;
    if (s_cursor < 0) s_cursor = 0;
    detail_selection_update();
}

static void send_storage_save(void)
{
    g_config_dirty = true;
    if (g_storage_queue) {
        storage_msg_t msg = {.type = STORAGE_SAVE_CONFIG};
        xQueueSend(g_storage_queue, &msg, 0);
    }
}

static void adjust_time(uint8_t *hour, uint8_t *minute, int delta)
{
    int total = (int)(*hour) * 60 + (int)(*minute) + delta * 15;
    while (total < 0) total += 24 * 60;
    total %= 24 * 60;
    *hour = (uint8_t)(total / 60);
    *minute = (uint8_t)(total % 60);
}

static void detail_adjust(int delta)
{
    page_id_t page = current_page();
    if (page == PAGE_TEMP) {
        if (s_cursor == 1) {
            g_config.temp_target += delta * 0.1f;
            if (g_config.temp_target < 18.0f) g_config.temp_target = 18.0f;
            if (g_config.temp_target > 32.0f) g_config.temp_target = 32.0f;
        }
        else if (s_cursor == 2) {
            g_config.temp_hysteresis += delta * 0.1f;
            if (g_config.temp_hysteresis < 0.1f) g_config.temp_hysteresis = 0.1f;
            if (g_config.temp_hysteresis > 3.0f) g_config.temp_hysteresis = 3.0f;
        } else if (s_cursor == 3) {
            g_config.temp_low += delta * 0.5f;
            if (g_config.temp_low < 5.0f) g_config.temp_low = 5.0f;
            if (g_config.temp_low > g_config.temp_high - 0.5f) {
                g_config.temp_low = g_config.temp_high - 0.5f;
            }
        } else if (s_cursor == 4) {
            g_config.temp_high += delta * 0.5f;
            if (g_config.temp_high > 40.0f) g_config.temp_high = 40.0f;
            if (g_config.temp_high < g_config.temp_low + 0.5f) {
                g_config.temp_high = g_config.temp_low + 0.5f;
            }
        }
    } else if (page == PAGE_PH) {
        if (s_cursor == 2) g_config.ph_offset += delta * 0.01f;
        else if (s_cursor == 3) {
            g_config.ph_scale += delta * 0.01f;
            if (g_config.ph_scale < 0.1f) g_config.ph_scale = 0.1f;
        }
    } else if (page == PAGE_WATER) {
        if (s_cursor == 1 && !g_config.ctrl_mode) actuator_relay_pump(!g_actuator_status.relay_pump);
        else if (s_cursor == 2) {
            int v = (int)g_config.refill_seconds + delta;
            if (v < 1) v = 1;
            if (v > 120) v = 120;
            g_config.refill_seconds = (uint8_t)v;
        }
    } else if (page == PAGE_LIGHT) {
        if (s_cursor == 0 && !g_config.ctrl_mode) actuator_relay_light(!g_actuator_status.relay_light);
        else if (s_cursor == 1) adjust_time(&g_config.light_on_h, &g_config.light_on_m, delta);
        else if (s_cursor == 2) adjust_time(&g_config.light_off_h, &g_config.light_off_m, delta);
    } else if (page == PAGE_NETWORK) {
        if (s_cursor == 4) {
            if (cloud_is_config_ap_active()) cloud_stop_config_ap();
            else cloud_start_config_ap();
        }
    }
    detail_update();
}

static void ph_recalculate_calibration(void)
{
    if (!s_ph_cal_adc7 || !s_ph_cal_adc10 || s_ph_cal_adc7 == s_ph_cal_adc10) return;

    float base7 = ((float)s_ph_cal_adc7 * 3.3f / 4095.0f) * 4.24f;
    float base10 = ((float)s_ph_cal_adc10 * 3.3f / 4095.0f) * 4.24f;
    if (base7 == base10) return;

    g_config.ph_scale = 3.0f / (base10 - base7);
    g_config.ph_offset = 7.0f - base7 * g_config.ph_scale;
    send_storage_save();
}

static void handle_menu_key(key_msg_t *msg)
{
    if (msg->event != KEY_EVENT_SHORT && msg->event != KEY_EVENT_REPEAT) return;

    if (msg->id == KEY_ID_UP && s_cursor > 0) {
        s_cursor--;
        refresh_menu_selection();
    } else if (msg->id == KEY_ID_DOWN && s_cursor < s_active_menu_count - 1) {
        s_cursor++;
        refresh_menu_selection();
    } else if (msg->id == KEY_ID_BACK) {
        go_back();
    } else if (msg->id == KEY_ID_SET) {
        if (current_page() == PAGE_CONTROL_CENTER && s_cursor == 2) {
            g_config.ctrl_mode = g_config.ctrl_mode ? 0 : 1;
            send_storage_save();
            go_back();
        } else {
            navigate_to(s_active_menu[s_cursor].target);
        }
    }
}

static void handle_detail_key(key_msg_t *msg)
{
    if (msg->event == KEY_EVENT_LONG && current_page() == PAGE_FACTORY_RESET &&
        msg->id == KEY_ID_SET) {
        if (s_factory_confirm) {
            reef_config_t defaults = REEF_CONFIG_DEFAULT();
            g_config = defaults;
            s_factory_confirm = false;
            send_storage_save();
        } else {
            s_factory_confirm = true;
        }
        detail_update();
        return;
    }

    if (msg->event != KEY_EVENT_SHORT && msg->event != KEY_EVENT_REPEAT) return;

    if (s_ui_mode == UI_MODE_EDIT) {
        if (msg->id == KEY_ID_SET) {
            s_ui_mode = UI_MODE_BROWSE;
            send_storage_save();
            detail_update();
        } else if (msg->id == KEY_ID_BACK) {
            s_ui_mode = UI_MODE_BROWSE;
            detail_update();
        } else if (msg->id == KEY_ID_UP) {
            detail_adjust(1);
        } else if (msg->id == KEY_ID_DOWN) {
            detail_adjust(-1);
        }
        return;
    }

    if (msg->id == KEY_ID_UP && s_cursor > 0) {
        s_cursor--;
        detail_selection_update();
    } else if (msg->id == KEY_ID_DOWN && s_cursor < s_detail_count - 1) {
        s_cursor++;
        detail_selection_update();
    } else if (msg->id == KEY_ID_BACK) {
        s_factory_confirm = false;
        go_back();
    } else if (msg->id == KEY_ID_SET) {
        page_id_t page = current_page();
        if (page == PAGE_NETWORK && s_cursor == 4) {
            if (cloud_is_config_ap_active()) cloud_stop_config_ap();
            else cloud_start_config_ap();
            detail_update();
        } else if (page == PAGE_PH && s_cursor == 4) {
            s_ph_cal_adc7 = g_latest_sensor.ph_adc;
            ph_recalculate_calibration();
            detail_update();
        } else if (page == PAGE_PH && s_cursor == 5) {
            s_ph_cal_adc10 = g_latest_sensor.ph_adc;
            ph_recalculate_calibration();
            detail_update();
        } else if ((page == PAGE_TEMP && s_cursor > 0) ||
            (page == PAGE_PH && s_cursor >= 2) ||
            (page == PAGE_WATER && s_cursor >= 1) ||
            (page == PAGE_LIGHT && s_cursor <= 2)) {
            s_ui_mode = UI_MODE_EDIT;
            detail_selection_update();
        }
    }
}

static void display_handle_key(key_msg_t *msg)
{
    page_id_t page = current_page();

    if (page == PAGE_DASHBOARD) {
        if (msg->event == KEY_EVENT_SHORT && msg->id == KEY_ID_SET) {
            navigate_to(PAGE_CONTROL_CENTER);
        }
        return;
    }

    if (page == PAGE_CONTROL_CENTER || page == PAGE_SETTINGS) handle_menu_key(msg);
    else handle_detail_key(msg);
}

static void create_splash_page(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_add_style(scr, &s_style_screen, 0);
    label(scr, "SmartReefTank", 25, 112, &lv_font_montserrat_24, UI_TEXT);
    label(scr, "Reef Controller", 60, 148, &lv_font_montserrat_14, UI_ACCENT);
    label(scr, "ESP32-S3", 86, 282, FONT_SMALL, UI_MUTED);
    s_screens[PAGE_SPLASH] = scr;
}

static void create_all_pages(void)
{
    create_splash_page();
    create_dashboard_page();
    create_menu_page(PAGE_CONTROL_CENTER, "控制中心", s_control_menu,
                     (int)(sizeof(s_control_menu) / sizeof(s_control_menu[0])));
    create_menu_page(PAGE_SETTINGS, "系统", s_settings_menu,
                     (int)(sizeof(s_settings_menu) / sizeof(s_settings_menu[0])));
    create_detail_page(PAGE_TEMP, "温度");
    create_detail_page(PAGE_PH, "pH Cal");
    create_detail_page(PAGE_WATER, "水位");
    create_detail_page(PAGE_LIGHT, "光");
    create_detail_page(PAGE_NETWORK, "WiFi");
    create_detail_page(PAGE_SYSTEM, "系统");
    create_detail_page(PAGE_FACTORY_RESET, "Reset");
    create_detail_page(PAGE_FEEDING, "Feed");
    create_detail_page(PAGE_ABOUT, "About");
}

void display_show_splash(void)
{
    if (s_screens[PAGE_SPLASH]) lv_scr_load(s_screens[PAGE_SPLASH]);
}

void display_init(void)
{
    ESP_LOGI(TAG, "Initializing ST7789 hardware (240x320)...");
    st7789_init();
    ESP_LOGI(TAG, "Display hardware ready");
}

void ui_task(void *pvParameters)
{
    ESP_LOGI(TAG, "UI Task started (Core %d)", xPortGetCoreID());

    lv_init();

    static lv_disp_draw_buf_t draw_buf;
    static lv_color_t buf1[DISPLAY_WIDTH * 20];
    static lv_color_t buf2[DISPLAY_WIDTH * 20];
    lv_disp_draw_buf_init(&draw_buf, buf1, buf2, DISPLAY_WIDTH * 20);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = DISPLAY_WIDTH;
    disp_drv.ver_res = DISPLAY_HEIGHT;
    disp_drv.draw_buf = &draw_buf;
    disp_drv.flush_cb = st7789_lvgl_flush;
    lv_disp_drv_register(&disp_drv);

    init_styles();
    create_all_pages();

    s_stack_depth = 0;
    push_page(PAGE_SPLASH);
    lv_scr_load(s_screens[PAGE_SPLASH]);
    TickType_t splash_start = xTaskGetTickCount();
    bool splash_done = false;

    key_msg_t key_msg;
    TickType_t last_update = xTaskGetTickCount();

    while (1) {
        while (xQueueReceive(g_key_queue, &key_msg, 0) == pdTRUE) {
            if (!splash_done) {
                splash_done = true;
                s_stack_depth = 0;
                push_page(PAGE_DASHBOARD);
                ESP_LOGI(TAG, "Splash skipped by key, switching to dashboard");
                load_page(PAGE_DASHBOARD);
                continue;
            }
            display_handle_key(&key_msg);
        }

        if (!splash_done &&
            (xTaskGetTickCount() - splash_start) >= pdMS_TO_TICKS(3000)) {
            splash_done = true;
            s_stack_depth = 0;
            push_page(PAGE_DASHBOARD);
            ESP_LOGI(TAG, "Splash timeout, switching to dashboard");
            load_page(PAGE_DASHBOARD);
        }

        TickType_t now = xTaskGetTickCount();
        if ((now - last_update) >= pdMS_TO_TICKS(1000)) {
            last_update = now;
            if (splash_done) {
                if (current_page() == PAGE_DASHBOARD) dashboard_update();
                else detail_update();
            }
        }

        lv_tick_inc(30);
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
}
