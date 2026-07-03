/**
 * @file app_mqtt.c
 * @brief MQTT应用层协议处理实现
 */

#include "app_mqtt.h"
#include "mqtt_client.h"
#include "cJSON.h"
#include "app_charger.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>  // for abs()

/* 外部引用回调类型 */
typedef void (*Charger_BroadcastCallback_t)(void);
extern void Charger_RegisterBroadcastCallback(Charger_BroadcastCallback_t callback);

typedef void (*Charger_QueryCompleteCallback_t)(void);
extern void Charger_RegisterQueryCompleteCallback(Charger_QueryCompleteCallback_t callback);

/*=========================================================
 私有变量
=========================================================*/

static const app_mqtt_ctrl_iface_t *s_ctrl_iface = NULL;
static uint32_t s_state_publish_ms = 0;       /* 状态上报定时器 */
static uint8_t s_cmd_rx_buf[256];           /* 命令接收缓冲区 */
static system_state_e s_system_state = SYSTEM_STATE_OFF;  /* 系统开关状态 */
static uint16_t s_frame_seq = 0;              /* 帧序号 */
static char s_json_tx_buf[512];              /* JSON组包缓冲区 */
static uint8_t s_pending_ack = 0;            /* 待发送ACK标志：下次广播时发送ACK */

/* 通道配置（可配置） */
static uint8_t s_channels[] = {0x80, 0x81};  /* 使用的通道地址 */
static uint8_t s_channel_count = 2;          /* 通道数量 */
static uint8_t s_priority[] = {1, 2, 3, 4, 5};  /* 默认优先级 */

/* 当前命令请求的通道地址（用于ACK响应） */
static uint8_t s_requested_channels[8] = {0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87};
static uint8_t s_requested_channel_count = 2;  /* 默认返回2个通道 */

/*=========================================================
 内部函数声明
=========================================================*/

/**
 * @brief 验证JSON字段类型和存在性
 * @param obj JSON对象
 * @param field_name 字段名称
 * @param expected_type 期望类型 (s=string, n=number, a=array, b=bool)
 * @param required 是否必需字段 (1=必需, 0=可选)
 * @return 1=验证通过, 0=验证失败
 */
static int validate_field(cJSON *obj, const char *field_name, char expected_type, int required);

/**
 * @brief 验证字符串字段是否匹配允许的值列表
 * @param value 要验证的字符串值
 * @param allowed_values 允许的值列表（以NULL结尾）
 * @return 1=匹配, 0=不匹配
 */
static int validate_string_value(const char *value, const char *const *allowed_values);

/**
 * @brief 验证数值范围
 * @param value 要验证的数值
 * @param min 最小值
 * @param max 最大值
 * @return 1=在范围内, 0=超出范围
 */
static int validate_number_range(double value, double min, double max);

/**
 * @brief 处理SET_MODE命令
 */
static void handle_set_mode_cmd(cJSON *cmd_obj);

/**
 * @brief 处理SET_POWER命令（双路同步输出）
 */
static void handle_set_power_cmd(cJSON *cmd_obj);

/**
 * @brief 处理SET_CH命令（单路独立设置）
 */
static void handle_set_ch_cmd(cJSON *cmd_obj);

/**
 * @brief 处理SET_PRIORITY命令
 */
static void handle_set_priority_cmd(cJSON *cmd_obj);

/**
 * @brief 广播帧回调（收到两个通道的0x08 50广播后触发）
 */
static void on_broadcast_received(void);

/**
 * @brief 查询完成回调（收到所有查询回复后触发状态上报）
 */
static void on_query_complete(void);
/**
 * @brief 发送命令应答（完整状态）
 */
static void send_cmd_ack(const char *cmd, int success, const char *msg);

/**
 * @brief 执行开机流程
 */
static int do_power_on(charger_mode_e mode);

/**
 * @brief 执行关机流程
 */
static int do_power_off(void);

/*=========================================================
 公共函数实现
=========================================================*/

void app_mqtt_init(const app_mqtt_ctrl_iface_t *ctrl_iface)
{
    s_ctrl_iface = ctrl_iface;
    s_state_publish_ms = 0;
    s_system_state = SYSTEM_STATE_OFF;
    s_frame_seq = 0;

    /* 注册广播帧回调到Charger */
    Charger_RegisterBroadcastCallback(on_broadcast_received);

    /* 注册查询完成回调到Charger */
    Charger_RegisterQueryCompleteCallback(on_query_complete);
}

void app_mqtt_process(void)
{
    if (s_ctrl_iface == NULL) {
        return;
    }

    uint32_t now = HAL_GetTick();

    /* 1. 检查并处理下行命令 */
    uint16_t payload_len = 0;
    if (mqtt_client_take_cmd_payload((char *)s_cmd_rx_buf, sizeof(s_cmd_rx_buf), &payload_len)) {
        cJSON *root = cJSON_Parse((char *)s_cmd_rx_buf);
        if (root) {
            cJSON *cmd_item = cJSON_GetObjectItem(root, "cmd");
            if (cmd_item && cJSON_IsString(cmd_item)) {
                const char *cmd = cmd_item->valuestring;

                if (strcmp(cmd, "SET_MODE") == 0) {
                    handle_set_mode_cmd(root);
                } else if (strcmp(cmd, "SET_POWER") == 0) {
                    handle_set_power_cmd(root);
                } else if (strcmp(cmd, "SET_CH") == 0) {
                    handle_set_ch_cmd(root);
                } else if (strcmp(cmd, "SET_PRIORITY") == 0) {
                    handle_set_priority_cmd(root);
                } else {
                    send_cmd_ack(cmd, 0, "未知命令");
                }
            }
            cJSON_Delete(root);
        }
    }

    /* 2. 只有开机后才进行周期性状态查询（每10秒） */
    /* 注：查询由Charger_Task()负责，这里不需要重复查询 */
}

void app_mqtt_publish_state(void)
{
    if (s_ctrl_iface == NULL) {
        return;
    }

    app_mqtt_state_t state;
    memset(&state, 0, sizeof(state));

    /* 增加帧序号 */
    s_frame_seq++;
    if (s_frame_seq >= 65535) {
        s_frame_seq = 0;
    }
    state.frame_seq = s_frame_seq;
    state.valid = 1;
    state.channel_count = s_channel_count;
    memcpy(state.priority, s_priority, sizeof(s_priority));

    /* 通过控制接口获取状态 */
    s_ctrl_iface->get_state(&state);

    /* 转换浮点数为整数 (x10用于打印一位小数) */
    int32_t te_int = (int32_t)(state.module.te * 10);
    int32_t tp_int = (int32_t)(state.module.tp * 10);
    int32_t gv_int = (int32_t)(state.module.gv * 10);
    int32_t lv_int = (int32_t)(state.module.lv * 10);

    /* 使用sprintf组包JSON - 整数格式，使用abs确保余数为正 */
    snprintf(s_json_tx_buf, sizeof(s_json_tx_buf),
        "{\"vd\":%d,\"fs\":%d,\"md\":{\"te\":%d.%d,\"tp\":%d.%d,\"gv\":%d.%d,\"lv\":%d.%d,\"fc\":%d,\"ws\":%d},\"ch\":[",
        state.valid, state.frame_seq,
        (int)(te_int / 10), (int)abs(te_int % 10),
        (int)(tp_int / 10), (int)abs(tp_int % 10),
        (int)(gv_int / 10), (int)abs(gv_int % 10),
        (int)(lv_int / 10), (int)abs(lv_int % 10),
        (int)state.module.fc, (int)state.module.ws);

    int len = strlen(s_json_tx_buf);

    /* 添加通道数组 */
    for (uint8_t i = 0; i < s_channel_count; i++) {
        if (i > 0) {
            len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, ",");
        }

        int32_t vs_int = (int32_t)(state.channels[i].vs * 10);
        int32_t is_int = (int32_t)(state.channels[i].is * 10);
        int32_t vo_int = (int32_t)(state.channels[i].vo * 10);

        len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len,
            "{\"ad\":\"%s\",\"ol\":%d,\"rs\":%d,\"vs\":%d.%d,\"is\":%d.%d,\"vo\":%d.%d}",
            state.channels[i].addr, state.channels[i].online, state.channels[i].rs,
            (int)(vs_int / 10), (int)abs(vs_int % 10),
            (int)(is_int / 10), (int)abs(is_int % 10),
            (int)(vo_int / 10), (int)abs(vo_int % 10));
    }

    /* 闭合JSON */
    snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, "]}");

    mqtt_client_publish_string(MQTT_STATE_TOPIC, s_json_tx_buf, 0, 0);
}

/*=========================================================
 验证辅助函数实现
=========================================================*/

/**
 * @brief 允许的mode值列表
 */
static const char *const ALLOWED_MODES[] = {"SLOW", "NORMAL", "FAST", NULL};

/**
 * @brief 允许的state值列表
 */
static const char *const ALLOWED_STATES[] = {"on", "off", NULL};

static int validate_field(cJSON *obj, const char *field_name, char expected_type, int required)
{
    cJSON *item = cJSON_GetObjectItem(obj, field_name);

    /* 字段不存在 */
    if (item == NULL) {
        if (required) {
            printf("[APP_MQTT] Validation error: Missing required field '%s'\r\n", field_name);
            return 0;
        }
        return 1;  /* 可选字段不存在也算通过 */
    }

    /* 类型检查 */
    int type_ok = 0;
    switch (expected_type) {
        case 's':  /* string */
            type_ok = cJSON_IsString(item);
            break;
        case 'n':  /* number */
            type_ok = cJSON_IsNumber(item);
            break;
        case 'a':  /* array */
            type_ok = cJSON_IsArray(item);
            break;
        case 'b':  /* bool */
            type_ok = cJSON_IsBool(item);
            break;
        default:
            printf("[APP_MQTT] Validation error: Unknown type code '%c'\r\n", expected_type);
            return 0;
    }

    if (!type_ok) {
        printf("[APP_MQTT] Validation error: Field '%s' has wrong type (expected %c)\r\n",
               field_name, expected_type);
        return 0;
    }

    return 1;
}

static int validate_string_value(const char *value, const char *const *allowed_values)
{
    if (value == NULL || allowed_values == NULL) {
        return 0;
    }

    for (int i = 0; allowed_values[i] != NULL; i++) {
        if (strcmp(value, allowed_values[i]) == 0) {
            return 1;  /* 匹配 */
        }
    }

    return 0;  /* 不匹配 */
}

static int validate_number_range(double value, double min, double max)
{
    return (value >= min && value <= max) ? 1 : 0;
}

/*=========================================================
 内部函数实现
=========================================================*/

static void handle_set_mode_cmd(cJSON *cmd_obj)
{
    /* ========== 字段验证 ========== */
    /* 1. 验证必需字段存在且类型正确 */
    if (!validate_field(cmd_obj, "mode", 's', 1)) {
        send_cmd_ack("SET_MODE", 0, "Missing or invalid 'mode' field (required string)");
        return;
    }
    if (!validate_field(cmd_obj, "state", 's', 1)) {
        send_cmd_ack("SET_MODE", 0, "Missing or invalid 'state' field (required string)");
        return;
    }

    /* 2. 获取字段值 */
    cJSON *mode_item = cJSON_GetObjectItem(cmd_obj, "mode");
    cJSON *state_item = cJSON_GetObjectItem(cmd_obj, "state");
    const char *mode_str = mode_item->valuestring;
    const char *state_str = state_item->valuestring;

    printf("[APP_MQTT] SET_MODE: mode=%s, state=%s\r\n", mode_str, state_str);

    /* 3. 验证mode值必须在允许列表中 */
    if (!validate_string_value(mode_str, ALLOWED_MODES)) {
        printf("[APP_MQTT] Invalid mode value: '%s' (allowed: SLOW, NORMAL, FAST)\r\n", mode_str);
        send_cmd_ack("SET_MODE", 0, "Invalid 'mode' value (must be SLOW, NORMAL, or FAST)");
        return;
    }

    /* 4. 验证state值必须在允许列表中 */
    if (!validate_string_value(state_str, ALLOWED_STATES)) {
        printf("[APP_MQTT] Invalid state value: '%s' (allowed: on, off)\r\n", state_str);
        send_cmd_ack("SET_MODE", 0, "Invalid 'state' value (must be 'on' or 'off')");
        return;
    }

    /* ========== 命令处理 ========== */
    /* 解析充电模式 */
    charger_mode_e mode = CHARGER_MODE_NORMAL;
    if (strcmp(mode_str, "SLOW") == 0) {
        mode = CHARGER_MODE_SLOW;
    } else if (strcmp(mode_str, "NORMAL") == 0) {
        mode = CHARGER_MODE_NORMAL;
    } else if (strcmp(mode_str, "FAST") == 0) {
        mode = CHARGER_MODE_FAST;
    }

    int ret = -1;

    /* 保存请求的通道地址（使用全局配置的通道） */
    memcpy(s_requested_channels, s_channels, s_channel_count);
    s_requested_channel_count = s_channel_count;

    if (strcmp(state_str, "on") == 0) {
        ret = do_power_on(mode);
        if (ret == 0) {
            s_system_state = SYSTEM_STATE_ON;
            s_state_publish_ms = HAL_GetTick();
            s_pending_ack = 1;  /* 标记待发送ACK */
            printf("[APP_MQTT] System turned ON (mode=%s)\r\n", mode_str);
            /* Ack将在broadcast回调中发送，等待CAN回复 */
        } else {
            /* 失败时立即发送ack */
            send_cmd_ack("SET_MODE", 0, "Power on failed");
        }
    } else {  /* state == "off" */
        ret = do_power_off();
        if (ret == 0) {
            s_system_state = SYSTEM_STATE_OFF;
            s_pending_ack = 1;  /* 标记待发送ACK */
            printf("[APP_MQTT] System turned OFF\r\n");
            /* 关机也需要等待CAN回复，在broadcast回调中发送ack */
        } else {
            /* 失败时立即发送ack */
            send_cmd_ack("SET_MODE", 0, "Power off failed");
        }
    }
}

static int do_power_on(charger_mode_e mode)
{
    if (s_ctrl_iface == NULL || s_ctrl_iface->power_on == NULL) {
        return -1;
    }

    /* 调用控制接口开机 */
    int ret = s_ctrl_iface->power_on(s_channels, s_channel_count, s_priority, mode);

    /* 开机成功后，启动周期性查询（10秒上报） */
    if (ret == 0) {
        Charger_EnablePeriodicQuery();
    }

    return ret;
}

static int do_power_off(void)
{
    if (s_ctrl_iface == NULL || s_ctrl_iface->power_off == NULL) {
        return -1;
    }

    /* 调用控制接口关机 */
    int ret = s_ctrl_iface->power_off(s_channels, s_channel_count);

    /* 关机成功后，停止周期性查询（停止10秒上报） */
    if (ret == 0) {
        Charger_DisablePeriodicQuery();
    }

    return ret;
}

static void send_cmd_ack(const char *cmd, int success, const char *msg)
{
    if (success) {
        /* 获取当前状态 */
        app_mqtt_state_t state;
        memset(&state, 0, sizeof(state));
        state.frame_seq = s_frame_seq;
        state.valid = 1;
        state.channel_count = s_requested_channel_count;

        /* 保存请求的通道地址到state中，供get_state使用 */
        memcpy(state.requested_channels, s_requested_channels, s_requested_channel_count);
        state.requested_channel_count = s_requested_channel_count;

        if (s_ctrl_iface && s_ctrl_iface->get_state) {
            s_ctrl_iface->get_state(&state);
        }

        /* 获取充电器确认的优先级（从0x0860回复中读取） */
        uint8_t priority_from_charger[5] = {1, 2, 3, 4, 5};  /* 默认值 */
        Charger_GetPriority(priority_from_charger);

        /* 使用sprintf组包charger/ack JSON - 整数格式，使用abs确保余数为正 */
        snprintf(s_json_tx_buf, sizeof(s_json_tx_buf),
            "{\"cm\":\"%s\",\"re\":\"OK\",\"ch\":[", cmd);

        int len = strlen(s_json_tx_buf);

        /* 添加通道数组 */
        for (uint8_t i = 0; i < s_channel_count; i++) {
            if (i > 0) {
                len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, ",");
            }

            int32_t vs_int = (int32_t)(state.channels[i].vs * 10);
            int32_t is_int = (int32_t)(state.channels[i].is * 10);
            int32_t pl_int = (int32_t)(state.channels[i].power_limit);

            len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len,
                "{\"ad\":\"%s\",\"vs\":%d.%d,\"is\":%d.%d,\"rs\":%d,\"ac\":%d,\"pl\":%d.%d}",
                state.channels[i].addr,
                (int)(vs_int / 10), (int)abs(vs_int % 10),
                (int)(is_int / 10), (int)abs(is_int % 10),
                state.channels[i].rs,
                state.channels[i].alarm,
                (int)(pl_int / 100), (int)abs(pl_int % 100));
        }

        /* 添加优先级数组（使用充电器确认的值）并闭合JSON */
        len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, "],\"pr\":[");
        for (uint8_t i = 0; i < 5; i++) {
            if (i > 0) {
                len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, ",");
            }
            len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, "%d", priority_from_charger[i]);
        }
        snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, "]}");

        mqtt_client_publish_string(MQTT_ACK_TOPIC, s_json_tx_buf, 0, 0);
    } else {
        /* 失败应答 */
        if (msg) {
            snprintf(s_json_tx_buf, sizeof(s_json_tx_buf),
                "{\"cm\":\"%s\",\"re\":\"FAIL\",\"ms\":\"%s\"}", cmd, msg);
        } else {
            snprintf(s_json_tx_buf, sizeof(s_json_tx_buf),
                "{\"cm\":\"%s\",\"re\":\"FAIL\"}", cmd);
        }
        mqtt_client_publish_string(MQTT_ACK_TOPIC, s_json_tx_buf, 0, 0);
    }
}

/**
 * @brief 处理SET_POWER命令（双路同步输出）
 */
static void handle_set_power_cmd(cJSON *cmd_obj)
{
    /* ========== 字段验证 ========== */
    /* 1. 验证必需字段存在且类型正确 */
    if (!validate_field(cmd_obj, "channels", 'a', 1)) {
        send_cmd_ack("SET_POWER", 0, "Missing or invalid 'channels' field (required array)");
        return;
    }
    if (!validate_field(cmd_obj, "cc", 'n', 1)) {
        send_cmd_ack("SET_POWER", 0, "Missing or invalid 'cc' field (required number)");
        return;
    }
    if (!validate_field(cmd_obj, "cv", 'n', 1)) {
        send_cmd_ack("SET_POWER", 0, "Missing or invalid 'cv' field (required number)");
        return;
    }
    if (!validate_field(cmd_obj, "state", 's', 1)) {
        send_cmd_ack("SET_POWER", 0, "Missing or invalid 'state' field (required string)");
        return;
    }

    /* 2. 获取字段值 */
    cJSON *channels_item = cJSON_GetObjectItem(cmd_obj, "channels");
    cJSON *cc_item = cJSON_GetObjectItem(cmd_obj, "cc");
    cJSON *cv_item = cJSON_GetObjectItem(cmd_obj, "cv");
    cJSON *state_item = cJSON_GetObjectItem(cmd_obj, "state");

    const char *state_str = state_item->valuestring;
    float current = (float)cJSON_GetNumberValue(cc_item);
    float voltage = (float)cJSON_GetNumberValue(cv_item);

    /* 3. 验证state值必须在允许列表中 */
    if (!validate_string_value(state_str, ALLOWED_STATES)) {
        printf("[APP_MQTT] SET_POWER: Invalid state '%s' (allowed: on, off)\r\n", state_str);
        send_cmd_ack("SET_POWER", 0, "Invalid 'state' value (must be 'on' or 'off')");
        return;
    }

    /* 4. 验证数值范围 */
    if (!validate_number_range(voltage, 45.0, 90.0)) {
        printf("[APP_MQTT] SET_POWER: Invalid voltage %.1fV (range: 45-90V)\r\n", voltage);
        send_cmd_ack("SET_POWER", 0, "Invalid 'cv' value (must be 45-90V)");
        return;
    }
    if (!validate_number_range(current, 0.0, 20.0)) {
        printf("[APP_MQTT] SET_POWER: Invalid current %.1fA (range: 0-20A)\r\n", current);
        send_cmd_ack("SET_POWER", 0, "Invalid 'cc' value (must be 0-20A)");
        return;
    }

    /* 5. 验证channels数组必须包含2个元素 */
    int ch_count = cJSON_GetArraySize(channels_item);
    if (ch_count != 2) {
        printf("[APP_MQTT] SET_POWER: Invalid channels count %d (must be 2)\r\n", ch_count);
        send_cmd_ack("SET_POWER", 0, "Invalid 'channels' array (must contain 2 addresses)");
        return;
    }

    /* ========== 命令处理 ========== */
    /* 解析channels数组 */
    uint8_t channels[2] = {0x80, 0x81};
    for (int i = 0; i < 2; i++) {
        cJSON *ch_item = cJSON_GetArrayItem(channels_item, i);
        if (ch_item && cJSON_IsString(ch_item)) {
            channels[i] = (uint8_t)strtol(ch_item->valuestring, NULL, 0);
        }
    }

    /* 保存请求的通道地址，用于ACK响应 */
    s_requested_channels[0] = channels[0];
    s_requested_channels[1] = channels[1];
    s_requested_channel_count = 2;

    /* 解析state */
    uint8_t on_off = (strcmp(state_str, "on") == 0) ? CHARGER_STATE_ON : CHARGER_STATE_OFF;

    printf("[APP_MQTT] SET_POWER: Ch[0x%02X,0x%02X], %d.%dV, %d.%dA, %s\r\n",
           channels[0], channels[1],
           (int)voltage, (int)(voltage * 10) % 10,
           (int)current, (int)(current * 10) % 10,
           state_str);

    /* 调用控制接口 */
    int ret = -1;
    if (s_ctrl_iface && s_ctrl_iface->set_power) {
        ret = s_ctrl_iface->set_power(channels, voltage, current, on_off);
    }

    /* 延迟等待CAN回复 */
    if (ret == 0) {
        HAL_Delay(50);
    }

    send_cmd_ack("SET_POWER", (ret == 0), NULL);
}

/**
 * @brief 处理SET_CH命令（单路独立设置）
 */
static void handle_set_ch_cmd(cJSON *cmd_obj)
{
    /* ========== 字段验证 ========== */
    /* 1. 验证必需字段存在且类型正确 */
    if (!validate_field(cmd_obj, "addr", 's', 1)) {
        send_cmd_ack("SET_CH", 0, "Missing or invalid 'addr' field (required string)");
        return;
    }
    if (!validate_field(cmd_obj, "cc", 'n', 1)) {
        send_cmd_ack("SET_CH", 0, "Missing or invalid 'cc' field (required number)");
        return;
    }
    if (!validate_field(cmd_obj, "cv", 'n', 1)) {
        send_cmd_ack("SET_CH", 0, "Missing or invalid 'cv' field (required number)");
        return;
    }
    if (!validate_field(cmd_obj, "state", 's', 1)) {
        send_cmd_ack("SET_CH", 0, "Missing or invalid 'state' field (required string)");
        return;
    }

    /* 2. 获取字段值 */
    cJSON *addr_item = cJSON_GetObjectItem(cmd_obj, "addr");
    cJSON *cc_item = cJSON_GetObjectItem(cmd_obj, "cc");
    cJSON *cv_item = cJSON_GetObjectItem(cmd_obj, "cv");
    cJSON *state_item = cJSON_GetObjectItem(cmd_obj, "state");

    const char *addr_str = addr_item->valuestring;
    const char *state_str = state_item->valuestring;
    float current = (float)cJSON_GetNumberValue(cc_item);
    float voltage = (float)cJSON_GetNumberValue(cv_item);

    /* 3. 验证state值必须在允许列表中 */
    if (!validate_string_value(state_str, ALLOWED_STATES)) {
        printf("[APP_MQTT] SET_CH: Invalid state '%s' (allowed: on, off)\r\n", state_str);
        send_cmd_ack("SET_CH", 0, "Invalid 'state' value (must be 'on' or 'off')");
        return;
    }

    /* 4. 验证数值范围 */
    if (!validate_number_range(voltage, 45.0, 90.0)) {
        printf("[APP_MQTT] SET_CH: Invalid voltage %.1fV (range: 45-90V)\r\n", voltage);
        send_cmd_ack("SET_CH", 0, "Invalid 'cv' value (must be 45-90V)");
        return;
    }
    if (!validate_number_range(current, 0.0, 20.0)) {
        printf("[APP_MQTT] SET_CH: Invalid current %.1fA (range: 0-20A)\r\n", current);
        send_cmd_ack("SET_CH", 0, "Invalid 'cc' value (must be 0-20A)");
        return;
    }

    /* 5. 验证地址范围 (0x80 - 0x83) */
    uint8_t addr = (uint8_t)strtol(addr_str, NULL, 0);
    if (addr < 0x80 || addr > 0x83) {
        printf("[APP_MQTT] SET_CH: Invalid addr 0x%02X (range: 0x80-0x83)\r\n", addr);
        send_cmd_ack("SET_CH", 0, "Invalid 'addr' value (must be 0x80-0x83)");
        return;
    }

    /* ========== 命令处理 ========== */
    /* 保存请求的通道地址，用于ACK响应 */
    s_requested_channels[0] = addr;
    s_requested_channel_count = 1;

    uint8_t on_off = (strcmp(state_str, "on") == 0) ? CHARGER_STATE_ON : CHARGER_STATE_OFF;

    printf("[APP_MQTT] SET_CH: 0x%02X, %d.%dV, %d.%dA, %s\r\n", addr,
           (int)voltage, (int)(voltage * 10) % 10,
           (int)current, (int)(current * 10) % 10,
           state_str);

    /* 调用控制接口 */
    int ret = -1;
    if (s_ctrl_iface && s_ctrl_iface->set_ch) {
        ret = s_ctrl_iface->set_ch(addr, voltage, current, on_off);
    }

    /* 延迟等待CAN回复 */
    if (ret == 0) {
        HAL_Delay(50);
    }

    send_cmd_ack("SET_CH", (ret == 0), NULL);
}

/**
 * @brief 处理SET_PRIORITY命令
 */
static void handle_set_priority_cmd(cJSON *cmd_obj)
{
    /* ========== 字段验证 ========== */
    /* 1. 验证必需字段存在且类型正确 */
    if (!validate_field(cmd_obj, "priority", 'a', 1)) {
        send_cmd_ack("SET_PRIORITY", 0, "Missing or invalid 'priority' field (required array)");
        return;
    }

    /* 2. 获取字段值 */
    cJSON *priority_item = cJSON_GetObjectItem(cmd_obj, "priority");
    int pri_count = cJSON_GetArraySize(priority_item);

    /* 3. 验证数组长度必须为5 */
    if (pri_count != 5) {
        printf("[APP_MQTT] SET_PRIORITY: Invalid array size %d (must be 5)\r\n", pri_count);
        send_cmd_ack("SET_PRIORITY", 0, "Invalid 'priority' array (must contain 5 elements)");
        return;
    }

    /* ========== 命令处理 ========== */
    /* 解析priority数组 */
    uint8_t priority[5] = {1, 2, 3, 4, 5};  /* 默认值 */
    int valid_count = 0;

    for (int i = 0; i < 5; i++) {
        cJSON *pri_item = cJSON_GetArrayItem(priority_item, i);
        if (pri_item && cJSON_IsNumber(pri_item)) {
            priority[i] = (uint8_t)cJSON_GetNumberValue(pri_item);
            valid_count++;
        }
    }

    /* 验证所有元素都是数字 */
    if (valid_count != 5) {
        printf("[APP_MQTT] SET_PRIORITY: Invalid array elements (only %d/5 are numbers)\r\n", valid_count);
        send_cmd_ack("SET_PRIORITY", 0, "Invalid 'priority' array (all elements must be numbers)");
        return;
    }

    printf("[APP_MQTT] SET_PRIORITY: [%d,%d,%d,%d,%d]\r\n",
           priority[0], priority[1], priority[2], priority[3], priority[4]);

    /* 更新全局优先级 */
    memcpy(s_priority, priority, 5);

    /* 调用控制接口 */
    int ret = -1;
    if (s_ctrl_iface && s_ctrl_iface->set_priority) {
        ret = s_ctrl_iface->set_priority(priority);
    }

    /* 延迟等待CAN回复 */
    if (ret == 0) {
        HAL_Delay(50);
    }

    /* 发送应答（使用sprintf组包） */
    if (ret == 0) {
        int len = snprintf(s_json_tx_buf, sizeof(s_json_tx_buf),
            "{\"cm\":\"SET_PRIORITY\",\"re\":\"OK\",\"pr\":[");
        for (int i = 0; i < 5; i++) {
            if (i > 0) {
                len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, ",");
            }
            len += snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, "%d", priority[i]);
        }
        snprintf(s_json_tx_buf + len, sizeof(s_json_tx_buf) - len, "]}");
    } else {
        snprintf(s_json_tx_buf, sizeof(s_json_tx_buf), "{\"cm\":\"SET_PRIORITY\",\"re\":\"FAIL\"}");
    }

    mqtt_client_publish_string(MQTT_ACK_TOPIC, s_json_tx_buf, 0, 0);
}

/**
 * @brief 广播帧回调（收到两个通道的0x08 50广播后触发）
 */
static void on_broadcast_received(void)
{
    /* 开机状态下，每次收到广播都发送ACK */
    if (s_system_state == SYSTEM_STATE_ON) {
        printf("[APP_MQTT] Broadcast received, sending charger/ack\r\n");
        send_cmd_ack("SET_MODE", 1, NULL);
    } else if (s_pending_ack) {
        /* 关机时，如果有待发送ACK，发送一次 */
        printf("[APP_MQTT] Broadcast received, sending charger/ack (shutdown)\r\n");
        send_cmd_ack("SET_MODE", 1, NULL);
        s_pending_ack = 0;
    } else {
        printf("[APP_MQTT] Broadcast received, system OFF, no ACK\r\n");
    }
}

/**
 * @brief 查询完成回调（收到所有查询回复后触发状态上报）
 */
static void on_query_complete(void)
{
    printf("[APP_MQTT] Query complete, publishing charger/state\r\n");

    /* 只发布charger/state状态 */
    app_mqtt_publish_state();
}
