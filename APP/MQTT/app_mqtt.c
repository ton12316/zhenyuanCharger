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

/*=========================================================
 私有变量
=========================================================*/

static const app_mqtt_ctrl_iface_t *s_ctrl_iface = NULL;
static uint32_t s_state_publish_ms = 0;       /* 状态上报定时器 */
static uint32_t s_ack_publish_ms = 0;         /* 应答上报定时器 */
static uint8_t s_cmd_rx_buf[MQTT_CMD_RX_BUF_MAX];
static system_state_e s_system_state = SYSTEM_STATE_OFF;  /* 系统开关状态 */
static uint16_t s_frame_seq = 0;              /* 帧序号 */

/* 通道配置（可配置） */
static uint8_t s_channels[] = {0x80, 0x81};  /* 使用的通道地址 */
static uint8_t s_channel_count = 2;          /* 通道数量 */
static uint8_t s_priority[] = {1, 2, 3, 4, 5}; /* 默认优先级 */

/*=========================================================
 内部函数声明
=========================================================*/

/**
 * @brief 从Charger_Status转换为MQTT状态
 */
static void convert_charger_to_mqtt_state(app_mqtt_state_t *state);

/**
 * @brief 构建状态上报JSON
 */
static void build_state_json(cJSON *root, const app_mqtt_state_t *state);

/**
 * @brief 构建应答JSON（完整状态）
 */
static void build_ack_json(cJSON *root, const app_mqtt_state_t *state, const char *cmd);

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
    s_ack_publish_ms = 0;
    s_system_state = SYSTEM_STATE_OFF;
    s_frame_seq = 0;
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

    /* 2. 只有开机后才进行周期性上报 */
    if (s_system_state == SYSTEM_STATE_ON) {
        /* 状态上报（每10秒） */
        if (now - s_state_publish_ms >= 10000) {
            s_state_publish_ms = now;

            /* 查询状态 */
            s_ctrl_iface->query_module();
            s_ctrl_iface->query_channels(s_channels, s_channel_count);

            /* 延迟等待CAN回复 */
            HAL_Delay(50);

            /* 发送状态 */
            app_mqtt_publish_state();
        }

        /* 周期应答（每10秒，自动收到0x08 50广播） */
        if (now - s_ack_publish_ms >= 10000) {
            s_ack_publish_ms = now;

            /* 发送charger/ack（完整状态） */
            send_cmd_ack("SET_MODE", 1, NULL);
        }
    }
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

    cJSON *root = cJSON_CreateObject();
    if (root) {
        build_state_json(root, &state);

        char *json_str = cJSON_PrintUnformatted(root);
        if (json_str) {
            mqtt_client_publish_string(MQTT_STATE_TOPIC, json_str, 0, 0);
            cJSON_free(json_str);
        }
        cJSON_Delete(root);
    }
}

/*=========================================================
 内部函数实现
=========================================================*/

static void convert_charger_to_mqtt_state(app_mqtt_state_t *state)
{
    if (state == NULL) {
        return;
    }

    /* 从APP/CHARGER获取状态 */
    Charger_ModuleStatus module_status;
    Charger_GetModuleStatus(&module_status);

    state->module.te = module_status.temperature;
    state->module.tp = module_status.temperature;  /* 暂用同一温度 */
    state->module.gv = module_status.grid_voltage;
    state->module.lv = module_status.llc_voltage;
    state->module.fc = module_status.fault;
    state->module.ws = module_status.status;

    /* 获取各通道状态 */
    for (uint8_t i = 0; i < s_channel_count; i++) {
        uint8_t addr = s_channels[i];
        Charger_ChannelStatus ch_status;

        if (Charger_GetChannelStatus(addr, &ch_status) == 0) {
            /* 转换地址字符串 */
            static char addr_str[2][4];
            snprintf(addr_str[i], sizeof(addr_str[i]), "%02X", addr);
            state->channels[i].addr = addr_str[i];

            /* 转换状态 */
            state->channels[i].online = ch_status.online;
            switch (ch_status.status) {
                case 0x00: state->channels[i].rs = RUN_STATE_STANDBY; break;
                case 0x01: state->channels[i].rs = RUN_STATE_STANDBY; break;
                case 0x02: state->channels[i].rs = RUN_STATE_PRECHARGE; break;
                case 0x03: state->channels[i].rs = RUN_STATE_CHARGING; break;
                default: state->channels[i].rs = RUN_STATE_STANDBY; break;
            }

            state->channels[i].vs = ch_status.voltage_set;
            state->channels[i].is = ch_status.current_set;
            state->channels[i].vo = ch_status.voltage_out;
            state->channels[i].vo_real = ch_status.voltage_out;
            state->channels[i].io_real = ch_status.current_out;
            state->channels[i].power_limit = (uint16_t)(ch_status.power_limit * 10);
            state->channels[i].alarm = ch_status.fault;
        }
    }
}

static void build_state_json(cJSON *root, const app_mqtt_state_t *state)
{
    /* vd: valid-数据有效标志 */
    cJSON_AddNumberToObject(root, "vd", state->valid);

    /* fs: frame_seq-帧序号 */
    cJSON_AddNumberToObject(root, "fs", state->frame_seq);

    /* md: module-模块信息 */
    cJSON *md = cJSON_CreateObject();
    cJSON_AddNumberToObject(md, "te", state->module.te);
    cJSON_AddNumberToObject(md, "tp", state->module.tp);
    cJSON_AddNumberToObject(md, "gv", state->module.gv);
    cJSON_AddNumberToObject(md, "lv", state->module.lv);
    cJSON_AddNumberToObject(md, "fc", state->module.fc);
    cJSON_AddNumberToObject(md, "ws", state->module.ws);
    cJSON_AddItemToObject(root, "md", md);

    /* ch: channels-通道数组 */
    cJSON *ch = cJSON_CreateArray();
    for (uint8_t i = 0; i < state->channel_count; i++) {
        cJSON *ch_item = cJSON_CreateObject();
        cJSON_AddStringToObject(ch_item, "ad", state->channels[i].addr);
        cJSON_AddNumberToObject(ch_item, "ol", state->channels[i].online);
        cJSON_AddNumberToObject(ch_item, "rs", state->channels[i].rs);
        cJSON_AddNumberToObject(ch_item, "vs", state->channels[i].vs);
        cJSON_AddNumberToObject(ch_item, "is", state->channels[i].is);
        cJSON_AddNumberToObject(ch_item, "vo", state->channels[i].vo);
        cJSON_AddItemToArray(ch, ch_item);
    }
    cJSON_AddItemToObject(root, "ch", ch);
}

static void build_ack_json(cJSON *root, const app_mqtt_state_t *state, const char *cmd)
{
    /* cm: cmd-命令类型 */
    cJSON_AddStringToObject(root, "cm", cmd);

    /* re: result-执行结果 */
    cJSON_AddStringToObject(root, "re", "OK");

    /* ch: channels-通道数组（完整状态） */
    cJSON *ch = cJSON_CreateArray();
    for (uint8_t i = 0; i < state->channel_count; i++) {
        cJSON *ch_item = cJSON_CreateObject();
        cJSON_AddStringToObject(ch_item, "ad", state->channels[i].addr);
        cJSON_AddNumberToObject(ch_item, "vs", state->channels[i].vs);
        cJSON_AddNumberToObject(ch_item, "is", state->channels[i].is);
        cJSON_AddNumberToObject(ch_item, "rs", state->channels[i].rs);
        cJSON_AddNumberToObject(ch_item, "ac", state->channels[i].alarm);
        cJSON_AddNumberToObject(ch_item, "pl", (double)state->channels[i].power_limit / 10.0);
        cJSON_AddItemToArray(ch, ch_item);
    }
    cJSON_AddItemToObject(root, "ch", ch);

    /* pr: priority-通道优先级数组 */
    cJSON *pr = cJSON_CreateArray();
    for (uint8_t i = 0; i < 5; i++) {
        cJSON_AddItemToArray(pr, cJSON_CreateNumber(state->priority[i]));
    }
    cJSON_AddItemToObject(root, "pr", pr);
}

static void handle_set_mode_cmd(cJSON *cmd_obj)
{
    cJSON *mode_item = cJSON_GetObjectItem(cmd_obj, "mode");
    cJSON *state_item = cJSON_GetObjectItem(cmd_obj, "state");

    const char *mode_str = (mode_item && cJSON_IsString(mode_item)) ? mode_item->valuestring : "unknown";
    const char *state_str = (state_item && cJSON_IsString(state_item)) ? state_item->valuestring : "unknown";

    printf("[APP_MQTT] SET_MODE: mode=%s, state=%s\r\n", mode_str, state_str);

    /* 解析充电模式 */
    charger_mode_e mode = CHARGER_MODE_NORMAL;  /* 默认 NORMAL */
    if (strcmp(mode_str, "SLOW") == 0) {
        mode = CHARGER_MODE_SLOW;
    } else if (strcmp(mode_str, "NORMAL") == 0) {
        mode = CHARGER_MODE_NORMAL;
    } else if (strcmp(mode_str, "FAST") == 0) {
        mode = CHARGER_MODE_FAST;
    } else {
        printf("[APP_MQTT] Unknown mode: %s, using NORMAL\r\n", mode_str);
    }

    int ret = -1;

    if (strcmp(state_str, "on") == 0) {
        ret = do_power_on(mode);
        if (ret == 0) {
            s_system_state = SYSTEM_STATE_ON;
            s_state_publish_ms = HAL_GetTick();
            s_ack_publish_ms = HAL_GetTick();
            printf("[APP_MQTT] System turned ON\r\n");
        }
    } else if (strcmp(state_str, "off") == 0) {
        ret = do_power_off();
        if (ret == 0) {
            s_system_state = SYSTEM_STATE_OFF;
            printf("[APP_MQTT] System turned OFF\r\n");
        }
    } else {
        printf("[APP_MQTT] Unknown state: %s\r\n", state_str);
    }

    send_cmd_ack("SET_MODE", (ret == 0), NULL);
}

static int do_power_on(charger_mode_e mode)
{
    if (s_ctrl_iface == NULL || s_ctrl_iface->power_on == NULL) {
        return -1;
    }

    /* 调用控制接口开机 */
    return s_ctrl_iface->power_on(s_channels, s_channel_count, s_priority, mode);
}

static int do_power_off(void)
{
    if (s_ctrl_iface == NULL || s_ctrl_iface->power_off == NULL) {
        return -1;
    }

    /* 调用控制接口关机 */
    return s_ctrl_iface->power_off(s_channels, s_channel_count);
}

static void send_cmd_ack(const char *cmd, int success, const char *msg)
{
    cJSON *root = cJSON_CreateObject();
    if (root) {
        if (success) {
            /* 获取当前状态 */
            app_mqtt_state_t state;
            memset(&state, 0, sizeof(state));
            state.frame_seq = s_frame_seq;
            state.valid = 1;
            state.channel_count = s_channel_count;
            memcpy(state.priority, s_priority, sizeof(s_priority));

            if (s_ctrl_iface && s_ctrl_iface->get_state) {
                s_ctrl_iface->get_state(&state);
            }

            build_ack_json(root, &state, cmd);
        } else {
            /* 失败应答 */
            cJSON_AddStringToObject(root, "cm", cmd);
            cJSON_AddStringToObject(root, "re", "FAIL");
            if (msg) {
                cJSON_AddStringToObject(root, "ms", msg);
            }
        }

        char *json_str = cJSON_PrintUnformatted(root);
        if (json_str) {
            mqtt_client_publish_string(MQTT_ACK_TOPIC, json_str, 0, 0);
            cJSON_free(json_str);
        }
        cJSON_Delete(root);
    }
}

/**
 * @brief 处理SET_POWER命令（双路同步输出）
 */
static void handle_set_power_cmd(cJSON *cmd_obj)
{
    cJSON *channels_item = cJSON_GetObjectItem(cmd_obj, "channels");
    cJSON *cc_item = cJSON_GetObjectItem(cmd_obj, "cc");
    cJSON *cv_item = cJSON_GetObjectItem(cmd_obj, "cv");
    cJSON *state_item = cJSON_GetObjectItem(cmd_obj, "state");

    /* 解析channels数组 */
    uint8_t channels[2] = {0x80, 0x81};  /* 默认值 */
    if (channels_item && cJSON_IsArray(channels_item)) {
        int ch_count = cJSON_GetArraySize(channels_item);
        if (ch_count >= 2) {
            for (int i = 0; i < 2 && i < ch_count; i++) {
                cJSON *ch_item = cJSON_GetArrayItem(channels_item, i);
                if (ch_item && cJSON_IsString(ch_item)) {
                    const char *addr_str = ch_item->valuestring;
                    /* 从 "0x80" 格式转换为数字 */
                    channels[i] = (uint8_t)strtol(addr_str, NULL, 0);
                }
            }
        }
    }

    /* 解析电流和电压 */
    float current = (cc_item && cJSON_IsNumber(cc_item)) ? (float)cJSON_GetNumberValue(cc_item) : 0.0f;
    float voltage = (cv_item && cJSON_IsNumber(cv_item)) ? (float)cJSON_GetNumberValue(cv_item) : 0.0f;

    /* 解析state */
    const char *state_str = (state_item && cJSON_IsString(state_item)) ? state_item->valuestring : "unknown";

    /* 验证state值 */
    uint8_t on_off;
    if (strcmp(state_str, "on") == 0) {
        on_off = CHARGER_STATE_ON;
    } else if (strcmp(state_str, "off") == 0) {
        on_off = CHARGER_STATE_OFF;
    } else {
        printf("[APP_MQTT] SET_POWER: Invalid state '%s'\r\n", state_str);
        send_cmd_ack("SET_POWER", 0, "Invalid state, must be 'on' or 'off'");
        return;
    }

    printf("[APP_MQTT] SET_POWER: Ch[0x%02X,0x%02X], %.1fV, %.1fA, %s\r\n",
           channels[0], channels[1], voltage, current, state_str);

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
    cJSON *addr_item = cJSON_GetObjectItem(cmd_obj, "addr");
    cJSON *cc_item = cJSON_GetObjectItem(cmd_obj, "cc");
    cJSON *cv_item = cJSON_GetObjectItem(cmd_obj, "cv");
    cJSON *state_item = cJSON_GetObjectItem(cmd_obj, "state");

    /* 解析地址 */
    uint8_t addr = 0x80;  /* 默认值 */
    if (addr_item && cJSON_IsString(addr_item)) {
        addr = (uint8_t)strtol(addr_item->valuestring, NULL, 0);
    }

    /* 解析电流和电压 */
    float current = (cc_item && cJSON_IsNumber(cc_item)) ? (float)cJSON_GetNumberValue(cc_item) : 0.0f;
    float voltage = (cv_item && cJSON_IsNumber(cv_item)) ? (float)cJSON_GetNumberValue(cv_item) : 0.0f;

    /* 解析state */
    const char *state_str = (state_item && cJSON_IsString(state_item)) ? state_item->valuestring : "unknown";

    /* 验证state值 */
    uint8_t on_off;
    if (strcmp(state_str, "on") == 0) {
        on_off = CHARGER_STATE_ON;
    } else if (strcmp(state_str, "off") == 0) {
        on_off = CHARGER_STATE_OFF;
    } else {
        printf("[APP_MQTT] SET_CH: Invalid state '%s'\r\n", state_str);
        send_cmd_ack("SET_CH", 0, "Invalid state, must be 'on' or 'off'");
        return;
    }

    printf("[APP_MQTT] SET_CH: 0x%02X, %.1fV, %.1fA, %s\r\n", addr, voltage, current, state_str);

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
    cJSON *priority_item = cJSON_GetObjectItem(cmd_obj, "priority");

    /* 解析priority数组 */
    uint8_t priority[4] = {1, 2, 3, 4};  /* 默认值 */
    if (priority_item && cJSON_IsArray(priority_item)) {
        int pri_count = cJSON_GetArraySize(priority_item);
        for (int i = 0; i < 4 && i < pri_count; i++) {
            cJSON *pri_item = cJSON_GetArrayItem(priority_item, i);
            if (pri_item && cJSON_IsNumber(pri_item)) {
                priority[i] = (uint8_t)cJSON_GetNumberValue(pri_item);
            }
        }
    }

    printf("[APP_MQTT] SET_PRIORITY: [%d,%d,%d,%d]\r\n",
           priority[0], priority[1], priority[2], priority[3]);

    /* 更新全局优先级 */
    memcpy(s_priority, priority, 4);

    /* 调用控制接口 */
    int ret = -1;
    if (s_ctrl_iface && s_ctrl_iface->set_priority) {
        ret = s_ctrl_iface->set_priority(priority);
    }

    /* 延迟等待CAN回复 */
    if (ret == 0) {
        HAL_Delay(50);
    }

    /* 发送应答 */
    cJSON *root = cJSON_CreateObject();
    if (root) {
        cJSON_AddStringToObject(root, "cm", "SET_PRIORITY");
        if (ret == 0) {
            cJSON_AddStringToObject(root, "re", "OK");
            /* 添加priority数组 */
            cJSON *pri_array = cJSON_CreateArray();
            for (int i = 0; i < 4; i++) {
                cJSON_AddItemToArray(pri_array, cJSON_CreateNumber(priority[i]));
            }
            cJSON_AddItemToObject(root, "priority", pri_array);
        } else {
            cJSON_AddStringToObject(root, "re", "FAIL");
        }

        char *json_str = cJSON_PrintUnformatted(root);
        if (json_str) {
            mqtt_client_publish_string(MQTT_ACK_TOPIC, json_str, 0, 0);
            cJSON_free(json_str);
        }
        cJSON_Delete(root);
    }
}