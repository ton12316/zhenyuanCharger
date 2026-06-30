/**
 * @file mqtt_client.c
 * @brief lwIP MQTT 客户端：连接 + 订阅 + 上传发布；下行 cmd 由 @ref mqtt_client_take_cmd_payload 取走。
 *
 * @par 设计要点
 * - @c mqtt_client_connect() 内部会 @c memset 整个 @c mqtt_client_t ，会清空「下行 PUBLISH 回调指针」，
 *   故必须在 @c mqtt_client_connect 返回 @c ERR_OK 之后立刻调用 @ref mqtt_rearm_inpub （若在 connect 之前
 *   调用会被 memset 抹掉，收到 PUBLISH 时 @c data_cb 为空会 HardFault）。
 * - lwIP 收到下行 PUBLISH 时会调用 @c data_cb ；若为 NULL 会踩空指针，因此提供 @ref mqtt_incoming_data_nop 。
 * - 连接相关日志不能放在 lwIP 的 TCP 收包回调里直接 printf（易阻塞 UART、栈深），用位图延后到
 *   @ref mqtt_client_process 里 @ref mqtt_deflog_flush 打印。
 *
 * @par Broker 地址
 * 修改 @c MQTT_BROKER_HOSTNAME ：当前与 @c lwip.c 静态网段一致（192.168.1.x）；串口会打印 @c [MQTT] broker … -> …
 */

#include "mqtt_client.h"

#include <stddef.h>
#include <string.h>
#include <stdio.h>

#include "main.h"
#include "lwip/apps/mqtt.h"
#include "lwip/opt.h"
#if LWIP_DNS
#include "lwip/dns.h"
#endif
#include "lwip/ip4_addr.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"

/* ========== 可改参数 ========== */

#define MQTT_BROKER_PORT_TCP   1883U

#define MQTT_CLIENT_ID_STR     "mqttx_ARM"
#define MQTT_CLIENT_USER_STR   "ARM"
#define MQTT_CLIENT_PASS_STR   "123456"

#ifndef MQTT_KEEP_ALIVE_S
#define MQTT_KEEP_ALIVE_S      60U
#endif
#ifndef MQTT_DNS_RETRY_DELAY_MS
#define MQTT_DNS_RETRY_DELAY_MS  3000U
#endif
#ifndef MQTT_CONNECT_WATCHDOG_MS
/** 已发起 TCP+MQTT 但长时间无 CONNACK 则断开并重试 */
#define MQTT_CONNECT_WATCHDOG_MS  20000U
#endif

/** 订阅主题表：按需增删字符串常量 */
static const char *const s_sub_topics[] = {
  MQTT_CMD_TOPIC,
};
#define MQTT_SUB_N  (sizeof(s_sub_topics) / sizeof(s_sub_topics[0]))

extern struct netif gnetif;

/*
 * 与 Middlewares/.../mqtt.c 中 mqtt_tcp_recv_cb 内嵌统计配合，便于调试器观察是否卡在解析。
 * 不在此文件打印，避免刷屏；需要时在调试器里看变量即可。
 */
volatile uint32_t g_mqtt_hook_tcp_recv_enter;
volatile uint32_t g_mqtt_hook_tcp_recv_exit;
volatile uint32_t g_mqtt_hook_parse_enter;
volatile uint32_t g_mqtt_hook_parse_exit;

/* ========== 静态状态 ==========
 * s_connect_attempted : 本周期已调用 try_connect 发起连接，成功/失败前不再重入（单飞）
 * s_mqtt_connected      : 应用层认为 CONNACK 已成功（与 lwIP 内部状态可能短暂不一致，由 process 纠偏）
 * s_dns_retry_not_before_ms : DNS/连接失败后，在此 tick 之前不再重试
 */
static mqtt_client_t *s_client;
static struct mqtt_connect_client_info_t s_conn_info;
static char s_client_id_buf[32];

static uint8_t s_inited;
static uint8_t s_connect_attempted;
static uint8_t s_mqtt_connected;
static uint32_t s_dns_retry_not_before_ms;
static uint32_t s_connect_start_ms;

/** CONNACK 且 SUBACK 收齐（或无需订阅）后为 1 */
static uint8_t s_session_ready;
/** 已打印过「就绪」汇总行，断线重连前不再重复 */
static uint8_t s_ready_logged;
static uint8_t s_suback_count;

#if MQTT_LINK_LOG_MODE == 1
static uint32_t s_progress_log_ms;
#endif

/** @ref MQTT_CMD_TOPIC 下行：lwIP 回调里只 memcpy，主循环用 @ref mqtt_client_take_cmd_payload 取走 */
static char s_cmd_rx_buf[MQTT_CMD_RX_BUF_MAX];
static uint16_t s_cmd_rx_used;
static uint8_t s_cmd_rx_active;
static volatile uint8_t s_cmd_rx_done;
/** 同一段 TCP 里又来新 cmd 且上一帧尚未被 process 取走时丢弃计数（调试用） */
static uint32_t s_cmd_rx_drop_cnt;

/* 延后日志：在 lwIP/DNS 回调里只置位，主循环 printf */
#define DEFLOG_CONN_FAIL         (1u << 1)
#define DEFLOG_DNS_FAIL          (1u << 2)
#define DEFLOG_BROKER_RESOLVED   (1u << 3)
#define DEFLOG_MQTT_CONNECT_ERR  (1u << 4)

static volatile uint32_t s_deflog_bits;
static int s_deflog_conn_status;
static err_t s_deflog_mqtt_conn_err;
static char s_deflog_host[48];
static char s_deflog_ip[48];

static void mqtt_pub_req_cb(void *arg, err_t result);
static void mqtt_connection_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status);
static void mqtt_subscribe_cb(void *arg, err_t result);
static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *callback_arg);
static void mqtt_incoming_publish_cmd(void *arg, const char *topic, u32_t tot_len);
static void mqtt_incoming_data_cmd(void *arg, const u8_t *data, u16_t len, u8_t flags);
static void mqtt_cmd_rx_reset(void);
static void mqtt_rearm_inpub(void);
static void mqtt_deflog_flush(void);
static void mqtt_reset_session_flags(void);
static void mqtt_print_ready_line(void);
#if MQTT_LINK_LOG_MODE == 1
static void mqtt_maybe_log_connect_progress(uint32_t now);
#endif

/** 在 @c mqtt_client_connect 返回 @c ERR_OK 之后调用，重新挂接下行回调（connect 内 memset 会清空它们） */
static void mqtt_rearm_inpub(void)
{
  if (s_client != NULL) {
    mqtt_set_inpub_callback(s_client, mqtt_incoming_publish_cmd, mqtt_incoming_data_cmd, NULL);
  }
}

static void mqtt_cmd_rx_reset(void)
{
  s_cmd_rx_active = 0U;
  s_cmd_rx_done = 0U;
  s_cmd_rx_used = 0U;
  s_cmd_rx_buf[0] = '\0';
  /* s_cmd_rx_drop_cnt 保留便于诊断 */
}

int mqtt_client_take_cmd_payload(char *buf, size_t buf_size, uint16_t *payload_len_out)
{
  uint16_t n;

  if (buf == NULL || buf_size == 0U || payload_len_out == NULL) {
    return 0;
  }
  if (s_cmd_rx_done == 0U) {
    return 0;
  }

  n = s_cmd_rx_used;
  if (n >= buf_size) {
    n = (uint16_t)(buf_size - 1U);
  }
  (void)memcpy(buf, s_cmd_rx_buf, n);
  buf[n] = '\0';
  *payload_len_out = n;

  s_cmd_rx_done = 0U;
  s_cmd_rx_used = 0U;
  s_cmd_rx_buf[0] = '\0';
  return 1;
}

/** 下行 PUBLISH 头：仅处理 @ref MQTT_CMD_TOPIC */
static void mqtt_incoming_publish_cmd(void *arg, const char *topic, u32_t tot_len)
{
  (void)arg;

  if (topic == NULL) {
    return;
  }
  if (strcmp(topic, MQTT_CMD_TOPIC) != 0) {
    return;
  }

  /*
   * 禁止在 TCP 收包/解析路径里调用用户回调（曾用 mqtt_flush_cmd_rx_pending+printf 导致 lwIP/以太网卡死）。
   * 若上一帧已收齐但 process 尚未派发，又来新 Publish：丢弃旧帧（同 TCP 段连发两帧时偶发）。
   */
  if (s_cmd_rx_done != 0U) {
    s_cmd_rx_drop_cnt++;
  }
  s_cmd_rx_done = 0U;
  s_cmd_rx_used = 0U;
  s_cmd_rx_active = 0U;
  s_cmd_rx_buf[0] = '\0';

  if (tot_len >= (u32_t)MQTT_CMD_RX_BUF_MAX) {
    return;
  }

  s_cmd_rx_active = 1U;
  if (tot_len == 0U) {
    s_cmd_rx_buf[0] = '\0';
    s_cmd_rx_used = 0U;
    s_cmd_rx_active = 0U;
    s_cmd_rx_done = 1U;
  }
}

/** 下行负载分片：拼入 @ref s_cmd_rx_buf */
static void mqtt_incoming_data_cmd(void *arg, const u8_t *data, u16_t len, u8_t flags)
{
  (void)arg;

  if (s_cmd_rx_active == 0U) {
    return;
  }
  if (len > 0U && data != NULL) {
    uint16_t room = (uint16_t)((MQTT_CMD_RX_BUF_MAX - 1U) - s_cmd_rx_used);
    uint16_t n = (len < room) ? len : room;
    if (n > 0U) {
      (void)memcpy(s_cmd_rx_buf + s_cmd_rx_used, data, n);
      s_cmd_rx_used = (uint16_t)(s_cmd_rx_used + n);
    }
  }
  if ((flags & MQTT_DATA_FLAG_LAST) != 0U) {
    s_cmd_rx_buf[s_cmd_rx_used] = '\0';
    s_cmd_rx_active = 0U;
    s_cmd_rx_done = 1U;
  }
}

/** QoS>0 发布时 lwIP 可能异步回调；此处不处理结果 */
static void mqtt_pub_req_cb(void *arg, err_t result)
{
  (void)arg;
  (void)result;
}

static void mqtt_reset_session_flags(void)
{
  s_session_ready = 0U;
  s_ready_logged = 0U;
  s_suback_count = 0U;
#if MQTT_LINK_LOG_MODE == 1
  s_progress_log_ms = 0U;
#endif
  mqtt_cmd_rx_reset();
}

/** SUBACK：lwIP 在 TCP 上下文回调，仅计数、不 printf */
static void mqtt_subscribe_cb(void *arg, err_t result)
{
  (void)arg;
  if (result == ERR_OK) {
    s_suback_count++;
    if (s_suback_count >= MQTT_SUB_N) {
      s_session_ready = 1U;
    }
  } else {
    s_suback_count = 0U;
  }
}

static void mqtt_print_ready_line(void)
{
  size_t i;

  printf("[MQTT] ready link=%d ip=%s att=%u conn=%u suback=%u/%u",
         (int)netif_is_link_up(&gnetif),
         ip4addr_ntoa(netif_ip4_addr(&gnetif)),
         (unsigned)s_connect_attempted, (unsigned)s_mqtt_connected,
         (unsigned)s_suback_count, (unsigned)MQTT_SUB_N);
  if (MQTT_SUB_N > 0U) {
    printf(" subscribed:");
    for (i = 0U; i < MQTT_SUB_N; i++) {
      printf(" [%u]%s", (unsigned)i, s_sub_topics[i]);
    }
  }
  printf("\r\n");
}

#if MQTT_LINK_LOG_MODE == 1
static void mqtt_maybe_log_connect_progress(uint32_t now)
{
  if (s_session_ready != 0U || s_ready_logged != 0U) {
    return;
  }
  if (!s_inited || s_client == NULL) {
    return;
  }
  if (s_progress_log_ms != 0U &&
      (int32_t)(now - s_progress_log_ms) < (int32_t)MQTT_LINK_LOG_POLL_MS) {
    return;
  }
  s_progress_log_ms = now;
  printf("[MQTT] connecting link=%d ip=%s att=%u conn=%u sub=%u/%u\r\n",
         (int)netif_is_link_up(&gnetif),
         ip4addr_ntoa(netif_ip4_addr(&gnetif)),
         (unsigned)s_connect_attempted, (unsigned)s_mqtt_connected,
         (unsigned)s_suback_count, (unsigned)MQTT_SUB_N);
}
#endif

static void mqtt_deflog_flush(void)
{
  uint32_t bits = s_deflog_bits;
  if (bits == 0u) {
    return;
  }
  s_deflog_bits = 0u;

  if ((bits & DEFLOG_DNS_FAIL) != 0u) {
    printf("[MQTT] DNS failed for %s\r\n", s_deflog_host[0] ? s_deflog_host : "?");
  }
  if ((bits & DEFLOG_BROKER_RESOLVED) != 0u) {
    printf("[MQTT] server %s -> %s\r\n", s_deflog_host[0] ? s_deflog_host : "?", s_deflog_ip);
  }
  if ((bits & DEFLOG_MQTT_CONNECT_ERR) != 0u) {
    printf("[MQTT] mqtt_client_connect err=%d\r\n", (int)s_deflog_mqtt_conn_err);
  }
  if ((bits & DEFLOG_CONN_FAIL) != 0u) {
    printf("[MQTT] disconnected status=%d\r\n", s_deflog_conn_status);
  }
}

/**
 * MQTT 会话回调：CONNACK 结果或 TCP 断开通知。
 * CONNACK 成功后按 @c s_sub_topics 发起订阅；就绪由 SUBACK 回调计数。
 */
static void mqtt_connection_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status)
{
  (void)arg;
  (void)client;
  if (status == MQTT_CONNECT_ACCEPTED) {
    err_t err;
    size_t i;

    s_mqtt_connected = 1U;
    s_connect_start_ms = 0U;
    s_suback_count = 0U;
    s_session_ready = 0U;

    if (MQTT_SUB_N == 0U) {
      s_session_ready = 1U;
      return;
    }

    for (i = 0U; i < MQTT_SUB_N; i++) {
      err = mqtt_subscribe(s_client, s_sub_topics[i], 0, mqtt_subscribe_cb, NULL);
      if (err != ERR_OK) {
        s_suback_count = 0U;
        s_mqtt_connected = 0U;
        s_connect_attempted = 0U;
        s_dns_retry_not_before_ms = HAL_GetTick() + MQTT_DNS_RETRY_DELAY_MS;
        (void)mqtt_disconnect(s_client);
        return;
      }
    }
  } else {
    s_mqtt_connected = 0U;
    s_deflog_conn_status = (int)status;
    s_deflog_bits |= DEFLOG_CONN_FAIL;
    s_connect_attempted = 0U;
    s_connect_start_ms = 0U;
    s_dns_retry_not_before_ms = HAL_GetTick() + MQTT_DNS_RETRY_DELAY_MS;
    mqtt_reset_session_flags();
  }
}

/**
 * DNS 异步结果：失败则退避；成功则 @c mqtt_client_connect ，并在其 @c ERR_OK 之后 @ref mqtt_rearm_inpub
 * （connect 内 memset 会清空下行回调，必须在返回后重挂）。
 */
static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *callback_arg)
{
  (void)callback_arg;
  err_t err;

  if (ipaddr == NULL) {
    (void)memset(s_deflog_host, 0, sizeof(s_deflog_host));
    if (name != NULL) {
      (void)strncpy(s_deflog_host, name, sizeof(s_deflog_host) - 1u);
    }
    s_deflog_bits |= DEFLOG_DNS_FAIL;
    s_connect_attempted = 0U;
    s_dns_retry_not_before_ms = HAL_GetTick() + MQTT_DNS_RETRY_DELAY_MS;
    mqtt_reset_session_flags();
    return;
  }

  s_dns_retry_not_before_ms = 0U;
  (void)memset(s_deflog_host, 0, sizeof(s_deflog_host));
  (void)memset(s_deflog_ip, 0, sizeof(s_deflog_ip));
  if (name != NULL) {
    (void)strncpy(s_deflog_host, name, sizeof(s_deflog_host) - 1u);
  }
  (void)strncpy(s_deflog_ip, ipaddr_ntoa(ipaddr), sizeof(s_deflog_ip) - 1u);
  s_deflog_bits |= DEFLOG_BROKER_RESOLVED;

  if (s_client == NULL) {
    return;
  }

  mqtt_reset_session_flags();

  err = mqtt_client_connect(s_client, ipaddr, MQTT_BROKER_PORT_TCP, mqtt_connection_cb, NULL, &s_conn_info);
  if (err == ERR_OK) {
    mqtt_rearm_inpub();
  }
  if (err != ERR_OK) {
    s_deflog_mqtt_conn_err = err;
    s_deflog_bits |= DEFLOG_MQTT_CONNECT_ERR;
    s_connect_attempted = 0U;
    s_dns_retry_not_before_ms = HAL_GetTick() + MQTT_DNS_RETRY_DELAY_MS;
  }
}

#if LWIP_DNS
/** 解析域名前设置 DNS 服务器（网关或 8.8.8.8），无串口输出以减体积 */
static void mqtt_setup_dns(void)
{
  ip_addr_t dns;
  const ip4_addr_t *gw = netif_ip4_gw(&gnetif);
  if (gw != NULL && !ip4_addr_isany(gw)) {
    ip_addr_copy_from_ip4(dns, *gw);
    dns_setserver(0, &dns);
  } else {
    IP_ADDR4(&dns, 8, 8, 8, 8);
    dns_setserver(0, &dns);
  }
  IP_ADDR4(&dns, 8, 8, 8, 8);
  dns_setserver(1, &dns);
}
#endif

void mqtt_client_init(void)
{
  if (s_inited) {
    return;
  }

  s_client = mqtt_client_new();
  if (s_client == NULL) {
    printf("[MQTT] mqtt_client_new failed\r\n");
    return;
  }

  memset(&s_conn_info, 0, sizeof(s_conn_info));
  (void)snprintf(s_client_id_buf, sizeof(s_client_id_buf), "%s_%08lX",
                 MQTT_CLIENT_ID_STR, (unsigned long)HAL_GetUIDw0());
  s_conn_info.client_id = s_client_id_buf;
  s_conn_info.client_user = MQTT_CLIENT_USER_STR;
  s_conn_info.client_pass = MQTT_CLIENT_PASS_STR;
  s_conn_info.keep_alive = MQTT_KEEP_ALIVE_S;

  mqtt_rearm_inpub();
  s_inited = 1U;
}

void mqtt_client_try_connect(void)
{
  ip_addr_t broker_ip;
#if LWIP_DNS
  err_t err;
#endif

  if (!s_inited || s_client == NULL || s_connect_attempted) {
    return;
  }
  /* 网线未通、网卡未 up、无 IPv4 时不连 */
  if (!netif_is_link_up(&gnetif) || !netif_is_up(&gnetif)) {
    return;
  }
  if (ip4_addr_isany(netif_ip4_addr(&gnetif))) {
    return;
  }
  if (s_dns_retry_not_before_ms != 0U &&
      (int32_t)(HAL_GetTick() - s_dns_retry_not_before_ms) < 0) {
    return;
  }

  s_connect_attempted = 1U;
  s_connect_start_ms = HAL_GetTick();

  if (ipaddr_aton(MQTT_BROKER_HOSTNAME, &broker_ip)) {
    dns_found_cb(MQTT_BROKER_HOSTNAME, &broker_ip, NULL);
    return;
  }

#if LWIP_DNS
  mqtt_setup_dns();
  err = dns_gethostbyname(MQTT_BROKER_HOSTNAME, &broker_ip, dns_found_cb, NULL);
  if (err == ERR_OK) {
    dns_found_cb(MQTT_BROKER_HOSTNAME, &broker_ip, NULL);
  } else if (err != ERR_INPROGRESS) {
    s_connect_attempted = 0U;
  }
#else
  s_connect_attempted = 0U;
#endif
}

int mqtt_client_is_mqtt_connected(void)
{
  if (s_client == NULL) {
    return 0;
  }
  return (int)mqtt_client_is_connected(s_client);
}

int mqtt_client_is_session_ready(void)
{
  return (s_session_ready != 0U) ? 1 : 0;
}

err_t mqtt_client_publish_string(const char *topic, const char *payload, uint8_t qos, uint8_t retain)
{
  size_t plen;

  if (s_client == NULL || topic == NULL) {
    return ERR_ARG;
  }
  plen = payload ? strlen(payload) : 0U;
  return mqtt_publish(s_client, topic, payload, (u16_t)plen, qos, retain, mqtt_pub_req_cb, NULL);
}

/**
 * 主循环中调用：打印延后日志、对齐连接状态、连接看门狗、MODE1 连接进度、就绪汇总一行、触发 try_connect 。
 */
void mqtt_client_process(void)
{
  uint32_t now = HAL_GetTick();

  mqtt_deflog_flush();

  if (s_inited && s_client != NULL && s_mqtt_connected != 0u && !mqtt_client_is_connected(s_client)) {
    s_mqtt_connected = 0U;
    s_connect_attempted = 0U;
    s_dns_retry_not_before_ms = HAL_GetTick() + MQTT_DNS_RETRY_DELAY_MS;
    mqtt_reset_session_flags();
  }

#if MQTT_LINK_LOG_MODE == 1
  mqtt_maybe_log_connect_progress(now);
#endif

  if (s_inited && s_client != NULL && s_session_ready != 0U && s_ready_logged == 0U) {
    mqtt_print_ready_line();
    s_ready_logged = 1U;
#if MQTT_LINK_LOG_MODE == 1
    s_progress_log_ms = 0U;
#endif
  }

  if (s_connect_attempted && !s_mqtt_connected && (s_connect_start_ms != 0U) &&
      ((int32_t)(now - s_connect_start_ms) >= (int32_t)MQTT_CONNECT_WATCHDOG_MS)) {
    mqtt_disconnect(s_client);
    s_connect_attempted = 0U;
    s_connect_start_ms = 0U;
    s_dns_retry_not_before_ms = now + MQTT_DNS_RETRY_DELAY_MS;
    mqtt_reset_session_flags();
  }

  mqtt_client_try_connect();
}
