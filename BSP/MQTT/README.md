# MQTT 使用说明（lwIP 内置客户端 + 本工程封装）

本工程将 **lwIP 自带的 MQTT 客户端**（`Middlewares/Third_Party/LwIP/src/apps/mqtt/mqtt.c`）与 **`Hardware/MQTT` 应用封装**组合使用。本文档替代原 `README.md`，说明两层职责、主要 API、从初始化到改主题/收发消息的用法，以及与本工程相关的注意点。

---

## 1. 分层与耦合程度

| 层次 | 路径 | 职责 |
|------|------|------|
| **协议栈 / 传输** | `mqtt.c` + `altcp` | CONNECT/SUBSCRIBE/PUBLISH 编解码、TCP 收发、请求队列、keep-alive |
| **应用封装** | `mqtt_client.c` / `mqtt_client.h` | Broker 发现（IP 或 DNS）、连接与重试、订阅表、下行负载拼帧、`mqtt_client_publish_string` 等对外 API |

**耦合性结论**

- **与 lwIP 的耦合（协议层）**：MQTT 实现依赖 lwIP 的 `altcp`、`pbuf`、`tcpip` 线程模型，这是 lwIP 应用层组件的正常依赖，**不宜**在无 lwIP 环境下单独复用 `mqtt.c`。
- **与 STM32 / 本工程的耦合（封装层）**：`mqtt_client.c` 依赖 `gnetif`、`HAL_GetTick`、`printf`（经 `main.c` 的 `_write` 重定向）、`MQTT_CMD_TOPIC` 等，属于**工程级适配层**。业务逻辑（例如解析 `{"cmd":"STATUS"}`、向 state 主题发 JSON）应放在 **`main.c` 或其它模块**，通过封装层 API 收发，而不是改 `mqtt.c` 协议逻辑。

**本仓库对 lwIP `mqtt.c` 的修改**

- 可与上游 lwIP 对比；当前以 **协议实现为主**，工程侧问题（如 `mqtt_client_connect()` 内 `memset` 清空回调）在 **封装层**通过 `mqtt_rearm_inpub()` 解决，而不是大改 `mqtt.c`。
- 若在 `mqtt_tcp_recv_cb` / `mqtt_parse_incoming` 增加调试计数，可与 `mqtt_client.c` 中预留的 `g_mqtt_hook_*` 变量对接（当前 **未**在 `mqtt.c` 内递增，仅供调试扩展）。

**缓冲与选项（影响 MQTT 库行为）**

- 在 `LWIP/Target/lwipopts.h` 中可覆盖 `MQTT_VAR_HEADER_BUFFER_LEN`、`MQTT_OUTPUT_RINGBUF_SIZE` 等（见 `lwip/apps/mqtt_opts.h` 默认值说明）。主题过长或单包 payload 过大时需同步增大，否则解析可能断开连接。

---

## 2. lwIP MQTT 主要 API（`lwip/apps/mqtt.h`）

以下为协议层对外接口，**业务代码优先使用下一节的封装 API**；仅在需要绕过封装、自定义订阅/发布流程时直接调用。

| API | 作用 |
|-----|------|
| `mqtt_client_new()` / `mqtt_client_free()` | 分配/释放 `mqtt_client_t` |
| `mqtt_client_connect()` | 建立 TCP 并发送 MQTT CONNECT；**内部会对 `mqtt_client_t` 整体 `memset`，清空 `pub_cb`/`data_cb` 等** |
| `mqtt_disconnect()` | 断开连接 |
| `mqtt_client_is_connected()` | 是否已连接（TCP/MQTT 状态） |
| `mqtt_set_inpub_callback()` | 注册下行 PUBLISH 的「主题头」与「数据分片」回调 |
| `mqtt_subscribe()` / `mqtt_unsubscribe()` | 订阅/取消订阅 |
| `mqtt_publish()` | 向指定主题发布二进制负载（可带完成回调） |
| `struct mqtt_connect_client_info_t` | `client_id`、用户名密码、`keep_alive`、遗嘱等 CONNECT 参数 |

回调类型要点：

- `mqtt_connection_cb_t`：CONNACK 结果或断开通知。
- `mqtt_incoming_publish_cb_t`：收到 PUBLISH 头部（含主题、`tot_len`）。
- `mqtt_incoming_data_cb_t`：payload 分片；`MQTT_DATA_FLAG_LAST` 表示最后一包。

---

## 3. 本工程封装 API（`mqtt_client.h`）

| API | 作用 |
|-----|------|
| `mqtt_client_init()` | `mqtt_client_new()`、填充 `s_conn_info`、首次 `mqtt_set_inpub_callback`（初始化阶段） |
| `mqtt_client_try_connect()` | 在网卡就绪且未在连接中时，解析 `MQTT_BROKER_HOSTNAME`（数字 IP 或 DNS）并发起连接 |
| `mqtt_client_process()` | 主循环中调用：延后日志、连接看门狗、必要时触发 `try_connect`、对齐连接状态 |
| `mqtt_client_is_mqtt_connected()` | 应用层认为 MQTT 已连上（与 lwIP 内部状态可能短暂不一致，由 `process` 纠偏） |
| `mqtt_client_is_session_ready()` | **CONNACK 成功且所有订阅的 SUBACK 已收齐**（或无需订阅）；**建议仅在此为真后再 `PUBLISH`** |
| `mqtt_client_publish_string(const char *topic, const char *payload, qos, retain)` | 以 QoS0/字符串形式发布到任意主题（内部 `mqtt_publish`） |
| `mqtt_client_take_cmd_payload(buf, buf_size, &len_out)` | 若下行 `MQTT_CMD_TOPIC` 上收到完整一帧，拷贝到 `buf` 并返回 1；否则 0 |

---

## 4. 从调用到收发：推荐主循环顺序

```text
MX_LWIP_Init();
mqtt_client_init();

while (1) {
    MX_LWIP_Process();
    mqtt_client_process();

    /* 收：在 process 之后取走一帧 cmd 负载（若有） */
    if (mqtt_client_take_cmd_payload(...)) {
        /* 应用层解析 JSON / 命令，例如 STATUS */
    }

    /* 发：建议在 session ready 后 */
    if (mqtt_client_is_session_ready()) {
        mqtt_client_publish_string(MQTT_STATE_TOPIC, json, 0, 0);
    }
}
```

`mqtt_client_process()` 末尾会调用 **`mqtt_client_try_connect()`**（网卡与 IP 就绪且未在连接中时才真正发起），一般 **无需**在 `main` 里重复调用。

---

## 5. 修改主题

### 5.1 发布用主题（state / alarm / ack）

在 **`mqtt_client.h`** 中修改宏即可，应用层 `mqtt_client_publish_string` 使用相同宏名：

- `MQTT_STATE_TOPIC` — 如 `charger/state/DBU3200`
- `MQTT_ALARM_TOPIC`
- `MQTT_ACK_TOPIC`

### 5.2 订阅用主题（下行命令）

必须 **两处一致**：

1. **`mqtt_client.h`**：`MQTT_CMD_TOPIC`（供应用层比对、日志与文档）。
2. **`mqtt_client.c`**：静态表 `s_sub_topics[]` —— **实际调用 `mqtt_subscribe()` 的字符串列表**。

修改命令主题时，请同时改上述两处，并在 **`mqtt_incoming_publish_cmd()`** 中保持 `strcmp(topic, MQTT_CMD_TOPIC)` 与宏一致，否则收包会被丢弃。

### 5.3 Broker 地址

- 优先在 **`mqtt_client.h`** 定义或覆盖 `MQTT_BROKER_HOSTNAME`（数字 IPv4 或域名；域名需 `LWIP_DNS`）。
- 端口在 **`mqtt_client.c`** 顶部 `MQTT_BROKER_PORT_TCP`（默认 1883）。

---

## 6. 发送消息

- 使用 **`mqtt_client_publish_string(topic, payload, qos, retain)`**。
- `payload` 为 C 字符串（以 `\0` 结尾）；二进制请改用 lwIP 的 **`mqtt_publish()`** 并自行传长度。
- **不要在 lwIP TCP/MQTT 回调里长时间 `printf` 或大块栈分配**；封装层已将连接日志延后到 `mqtt_client_process` 中刷新。

---

## 7. 接收消息

1. lwIP 在收到 SUBSCRIBE 对应主题的 PUBLISH 时，调用已注册的 **`mqtt_incoming_publish_cmd` / `mqtt_incoming_data_cmd`**（封装层内部），在 RAM 中拼出一帧。
2. 主循环在 **`mqtt_client_process()` 之后** 调用 **`mqtt_client_take_cmd_payload()`** 取走拷贝；取走后内部标志清零，等待下一帧。
3. 应用层对 `buf` 内 JSON/文本做解析（本工程 **`main.c`** 使用轻量字符串解析，**未**使用 cJSON）。

单帧最大长度：**`MQTT_CMD_RX_BUF_MAX`**（与 `s_cmd_rx_buf` 一致，默认见 `mqtt_client.h`）。超长包会被丢弃。

---

## 8. `mqtt_client.c` 顶部可改参数（摘要）

| 宏 | 含义 |
|----|------|
| `MQTT_BROKER_PORT_TCP` | Broker TCP 端口 |
| `MQTT_CLIENT_ID_STR` / `USER` / `PASS` | CONNECT 身份字段 |
| `MQTT_KEEP_ALIVE_S` | Keep-alive 秒 |
| `MQTT_DNS_RETRY_DELAY_MS` | DNS/连接失败后重试间隔 |
| `MQTT_CONNECT_WATCHDOG_MS` | 长时间无 CONNACK 则断开重试 |

头文件中：`MQTT_LINK_LOG_MODE`、`MQTT_LINK_LOG_POLL_MS` 控制连接过程串口输出详细程度。

---

## 9. 必读陷阱（与「改过库」强相关）

1. **`mqtt_client_connect()` 内的 `memset`**  
   会清空 **`data_cb` / `pub_cb`**。本工程在 **`mqtt_client_connect()` 返回 `ERR_OK` 之后** 立即调用 **`mqtt_rearm_inpub()`** 重新 `mqtt_set_inpub_callback`。若在 connect **之前**单独 rearm，会被 memset 抹掉，下行 PUBLISH 时 **`data_cb` 为空可能 HardFault**（lwIP `mqtt_message_received` 对 `data_cb` 无 NULL 判断）。

2. **回调上下文**  
   下行回调运行在 **lwIP/tcpip** 相关上下文，应只做 **memcpy、置标志**；复杂逻辑放到主循环。

3. **浮点打印**  
   若使用 newlib-nano 且未启用 float 的 `printf`，避免在 JSON 里直接用 `%.2f`；可用整数格式化或自定义小数转换（见 `main.c` 中 `fmt_double_2dec`）。

---

## 10. 文件索引

| 文件 | 说明 |
|------|------|
| `Hardware/MQTT/mqtt_client.h` | 对外 API、主题宏、Broker 名、`MQTT_CMD_RX_BUF_MAX` |
| `Hardware/MQTT/mqtt_client.c` | 连接、DNS、订阅表、下行缓冲、延后日志 |
| `Hardware/MQTT/README.md` | 本文档 |
| `Middlewares/Third_Party/LwIP/src/apps/mqtt/mqtt.c` | lwIP MQTT 协议实现 |
| `Middlewares/Third_Party/LwIP/src/include/lwip/apps/mqtt.h` | lwIP MQTT 头文件 |
| `Middlewares/Third_Party/LwIP/src/include/lwip/apps/mqtt_opts.h` | 默认缓冲区、超时等选项 |
| `LWIP/Target/lwipopts.h` | 本工程对 `MQTT_*` 选项的覆盖 |

---

## 11. 与旧版 README 的差异说明

原 README 中提到的 **cJSON**、**`mqtt_client_subscribe_topic`**、**`mqtt_client_take_command_json`**、**`MQTT_SIM_TX_ENABLE`** / **`MQTT_STATUS_LOG_INTERVAL_MS`** 等 **已不适用于当前分支**。当前下行路径为 **`mqtt_client_take_cmd_payload`** + 应用层自解析；订阅列表为 **`mqtt_client.c` 内 `s_sub_topics[]`**。
