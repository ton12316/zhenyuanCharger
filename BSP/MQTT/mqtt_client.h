/**
 * @file mqtt_client.h
 * @brief lwIP MQTT：连 Broker、订阅、发布；下行 @ref MQTT_CMD_TOPIC 可注册回调。
 *
 * @par 调用顺序
 * 1. @ref mqtt_client_init
 * 2. 主循环：@c MX_LWIP_Process() → @ref mqtt_client_process → @ref mqtt_client_take_cmd_payload（取走 charger/cmd 负载）
 * 3. 发布：@ref mqtt_client_is_mqtt_connected 为真即可 PUBLISH；@ref mqtt_client_is_session_ready 表示订阅 SUBACK 已齐
 *
 * @par 下行负载
 * TCP 回调里只 @c memcpy；完整帧后由 @ref mqtt_client_take_cmd_payload 从协议栈侧取出。
 * 回显建议用 @c UART1_Log_Write 等轻量输出，勿在 @ref mqtt_client_process 附近用大块 @c printf（易栈深/阻塞）。
 * 应答 JSON 用栈缓冲 @c snprintf（勿用 @c %.2f，nano libc 下无浮点格式化）。
 *
 * @par 串口日志（由 @c MQTT_LINK_LOG_MODE 控制）
 * - 0：静默直到就绪后只打一行汇总
 * - 1：就绪前按 @ref MQTT_LINK_LOG_POLL_MS 周期打印连接中
 */
#ifndef MQTT_CLIENT_H
#define MQTT_CLIENT_H

#include <stddef.h>
#include <stdint.h>
#include "lwip/err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MQTT_STATE_TOPIC  "charger/state"
#define MQTT_ACK_TOPIC    "charger/ack"
/** 命令下行主题（与 @c mqtt_client.c 中 @c s_sub_topics 一致） */
#define MQTT_CMD_TOPIC    "charger/cmd"

/** MQTT Broker：数字 IPv4 或域名（需 @c LWIP_DNS）；与 @c lwip.c 静态网段 192.168.1.x 对齐 */
#ifndef MQTT_BROKER_HOSTNAME
#define MQTT_BROKER_HOSTNAME  "192.168.0.200"
#endif

#ifndef MQTT_CMD_RX_BUF_MAX
/** @ref MQTT_CMD_TOPIC 单帧负载最大字节数（含 @c \\0）；与 @c mqtt_client.c 收包缓冲一致 */
#define MQTT_CMD_RX_BUF_MAX  0x800U
#endif

/**
 * 0 = 静默直到就绪后只打一行汇总
 * 1 = 就绪前按 @ref MQTT_LINK_LOG_POLL_MS 周期打印「连接中」状态，就绪后停止
 */
#ifndef MQTT_LINK_LOG_MODE
#define MQTT_LINK_LOG_MODE  0
#endif

#ifndef MQTT_LINK_LOG_POLL_MS
#define MQTT_LINK_LOG_POLL_MS  1000U
#endif

void mqtt_client_init(void);
void mqtt_client_try_connect(void);
void mqtt_client_process(void);
int mqtt_client_is_mqtt_connected(void);
/** CONNACK 成功且 SUBACK 已全部收到（或无需订阅）后为真，再安全发布 */
int mqtt_client_is_session_ready(void);

err_t mqtt_client_publish_string(const char *topic, const char *payload, uint8_t qos, uint8_t retain);

/**
 * 取走一帧 @ref MQTT_CMD_TOPIC 下行负载（若有）。在 @ref mqtt_client_process 之后于主循环中调用。
 * @return 1 已复制到 @a buf 并清空内部状态；0 当前无新数据
 */
int mqtt_client_take_cmd_payload(char *buf, size_t buf_size, uint16_t *payload_len_out);

#ifdef __cplusplus
}
#endif

#endif /* MQTT_CLIENT_H */
