/**
 * SmartReefTank — 协议层 (JSON 命令解析)
 *
 * 负责解析 Cloudflare Worker 下发的 JSON 命令，
 * 以及构造上传用的 JSON 数据。
 */

#ifndef PROTOCOL_CMD_H
#define PROTOCOL_CMD_H

#include "reef_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 解析 Cloudflare Worker 下发的命令 JSON
 * 输入: {"cmd":"light_on"} 或 {"cmd":"set_temp","val":25.5}
 * 输出: cloud_cmd_t
 * 返回: 1=成功, 0=解析失败
 */
int protocol_parse_command(const char *json, cloud_cmd_t *cmd_out);

const char *protocol_cmd_name(cloud_cmd_id_t cmd_id);

/**
 * 构造传感器上传 JSON
 * 格式: {"t":25.6,"ph":8.1,"w":1,"l":1,"h":0,"p":0,...}
 * buf: 输出缓冲区
 * size: 缓冲区大小
 * 返回: 实际写入的字符数 (不含 \0)
 */
int protocol_build_upload_json(const sensor_data_t *sensor,
                                const actuator_status_t *act,
                                const reef_config_t *cfg,
                                char *buf, size_t size);

/**
 * 构造设备状态 JSON (供 /status API 响应格式校验)
 */
int protocol_build_status_json(const sensor_data_t *sensor,
                                const actuator_status_t *act,
                                const reef_config_t *cfg,
                                char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_CMD_H */
