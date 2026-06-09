/**
 * SmartReefTank protocol layer.
 *
 * Parses Cloudflare Worker command JSON and builds upload JSON.
 */

#include "protocol_cmd.h"
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const char *name;
    cloud_cmd_id_t id;
} cmd_map_t;

static const cmd_map_t cmd_map[] = {
    {"light_on",      CMD_LIGHT_ON},
    {"light_off",     CMD_LIGHT_OFF},
    {"heater_on",     CMD_HEATER_ON},
    {"heater_off",    CMD_HEATER_OFF},
    {"pump_on",       CMD_PUMP_ON},
    {"pump_off",      CMD_PUMP_OFF},
    {"pump_toggle",   CMD_PUMP_TOGGLE},
    {"set_temp",      CMD_SET_TEMP},
    {"set_alarm",     CMD_SET_ALARM},
    {"set_light_on",  CMD_SET_LIGHT_ON},
    {"set_light_off", CMD_SET_LIGHT_OFF},
    {"mode_auto",     CMD_MODE_AUTO},
    {"mode_manual",   CMD_MODE_MANUAL},
    {"ping",          CMD_PING},
};

#define CMD_MAP_COUNT (sizeof(cmd_map) / sizeof(cmd_map[0]))

static const char *skip_ws(const char *p)
{
    while (p && *p && isspace((unsigned char)*p)) p++;
    return p;
}

static const char *find_json_key(const char *json, const char *key)
{
    char needle[24];
    snprintf(needle, sizeof(needle), "\"%s\"", key);

    const char *p = json;
    while ((p = strstr(p, needle)) != NULL) {
        p += strlen(needle);
        p = skip_ws(p);
        if (*p == ':') return skip_ws(p + 1);
    }

    return NULL;
}

static int json_get_string(const char *json, const char *key,
                           char *out, size_t out_size)
{
    const char *p = find_json_key(json, key);
    if (!p || *p != '"' || out_size == 0) return 0;
    p++;

    size_t len = 0;
    while (*p && *p != '"' && len + 1 < out_size) {
        if (*p == '\\' && p[1]) p++;
        out[len++] = *p++;
    }

    if (*p != '"') return 0;
    out[len] = 0;
    return 1;
}

static int json_get_number(const char *json, const char *key, float *out)
{
    const char *p = find_json_key(json, key);
    if (!p || !out) return 0;

    char *end = NULL;
    float val = strtof(p, &end);
    if (end == p) return 0;

    *out = val;
    return 1;
}

static int json_get_bool_or_int(const char *json, const char *key, int *out)
{
    const char *p = find_json_key(json, key);
    if (!p || !out) return 0;

    if (strncmp(p, "true", 4) == 0) {
        *out = 1;
        return 1;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out = 0;
        return 1;
    }

    char *end = NULL;
    long val = strtol(p, &end, 10);
    if (end == p) return 0;

    *out = val ? 1 : 0;
    return 1;
}

static cloud_cmd_id_t cmd_name_to_id(const char *name)
{
    if (!name) return CMD_UNKNOWN;

    for (size_t i = 0; i < CMD_MAP_COUNT; i++) {
        if (strcmp(name, cmd_map[i].name) == 0) {
            return cmd_map[i].id;
        }
    }

    return CMD_UNKNOWN;
}

const char *protocol_cmd_name(cloud_cmd_id_t cmd_id)
{
    for (size_t i = 0; i < CMD_MAP_COUNT; i++) {
        if (cmd_map[i].id == cmd_id) return cmd_map[i].name;
    }

    return "unknown";
}

int protocol_parse_command(const char *json, cloud_cmd_t *cmd_out)
{
    char cmd_str[32];

    if (!json || !cmd_out) return 0;
    if (!json_get_string(json, "cmd", cmd_str, sizeof(cmd_str))) return 0;

    memset(cmd_out, 0, sizeof(*cmd_out));
    cmd_out->cmd_id = cmd_name_to_id(cmd_str);
    if (cmd_out->cmd_id == CMD_UNKNOWN) return 0;

    switch (cmd_out->cmd_id) {
    case CMD_SET_TEMP: {
        float val;
        if (!json_get_number(json, "val", &val)) return 0;
        cmd_out->param.int_val = (int16_t)(val * 10.0f);
        break;
    }
    case CMD_SET_ALARM: {
        int val;
        if (!json_get_bool_or_int(json, "val", &val)) return 0;
        cmd_out->param.int_val = (int16_t)val;
        break;
    }
    case CMD_SET_LIGHT_ON:
    case CMD_SET_LIGHT_OFF:
        if (!json_get_string(json, "val", cmd_out->param.str_val,
                             sizeof(cmd_out->param.str_val))) {
            return 0;
        }
        break;
    default:
        break;
    }

    return 1;
}

int protocol_build_upload_json(const sensor_data_t *sensor,
                                const actuator_status_t *act,
                                const reef_config_t *cfg,
                                char *buf, size_t size)
{
    return snprintf(buf, size,
        "{\"device_id\":\"%s\",\"reg_code\":\"%s\","
        "\"t\":%.1f,\"ph\":%.2f,\"w\":%d,\"l\":%d,\"h\":%d,\"p\":%d,"
        "\"mode\":%d,\"tt\":%.1f,"
        "\"th\":%.1f,\"tl\":%.1f,\"alarm\":%d,"
        "\"lon\":\"%02d:%02d\",\"loff\":\"%02d:%02d\","
        "\"refill\":%d,"
        "\"temperature\":%.1f,\"ph_value\":%.2f,\"water_ok\":%d,"
        "\"light\":%d,\"heater\":%d,\"pump\":%d,\"ctrl_mode\":%d,"
        "\"temp_target\":%.1f,\"light_on\":\"%02d:%02d\","
        "\"light_off\":\"%02d:%02d\",\"state\":%d,\"ts\":%lu}",
        g_device_id,
        g_reg_code,
        sensor->temperature,
        sensor->ph_value,
        sensor->water_ok,
        act->relay_light,
        act->relay_heater,
        act->relay_pump,
        cfg->ctrl_mode,
        cfg->temp_target,
        cfg->temp_high,
        cfg->temp_low,
        cfg->alarm_enable,
        cfg->light_on_h, cfg->light_on_m,
        cfg->light_off_h, cfg->light_off_m,
        cfg->refill_seconds,
        sensor->temperature,
        sensor->ph_value,
        sensor->water_ok,
        act->relay_light,
        act->relay_heater,
        act->relay_pump,
        cfg->ctrl_mode,
        cfg->temp_target,
        cfg->light_on_h, cfg->light_on_m,
        cfg->light_off_h, cfg->light_off_m,
        act->state,
        (unsigned long)sensor->timestamp);
}

int protocol_build_status_json(const sensor_data_t *sensor,
                                const actuator_status_t *act,
                                const reef_config_t *cfg,
                                char *buf, size_t size)
{
    return protocol_build_upload_json(sensor, act, cfg, buf, size);
}
