/**
 * @file app_mqtt.c
 * @brief MQTT应用层协议处理实现
 */

#include "app_mqtt.h"
#include "mqtt_client.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

/*=========================================================
 私有变量
=========================================================*/

static const app_mqtt_data_iface_t *s_data_iface = NULL;
static uint32_t s_state_publish_ms = 0;       /* 状态上报定时器 */
static uint32_t s_ack_publish_ms = 0;         /* 应答上报定时器 */
static uint8_t s_cmd_rx_buf[MQTT_CMD_RX_BUF_MAX];
static system_state_e s_system_state = SYSTEM_STATE_OFF;  /* 系统开关状态 */

/*=========================================================
 内部函数声明
=========================================================*/

/**
 * @brief 构建状态上报JSON
 */
static void build_state_json(cJSON *root, const app_mqtt_state_t *state);

/**
 * @brief 构建应答JSON（完整状态）
 */
static void build_ack_json(cJSON *root, const app_mqtt_state_t *state);

/**
 * @brief 处理SET_MODE命令
 */
static void handle_set_mode_cmd(cJSON *cmd_obj);

/**
 * @brief 发送命令应答（完整状态）
 */
static void send_cmd_ack(const char *cmd, int success, const char *msg);

/*=========================================================
 公共函数实现
=========================================================*/

void app_mqtt_init(const app_mqtt_data_iface_t *data_iface)
{
    s_data_iface = data_iface;
    s_state_publish_ms = 0;
    s_ack_publish_ms = 0;
    s_system_state = SYSTEM_STATE_OFF;
}

void app_mqtt_process(void)
{
    if (s_data_iface == NULL) {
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
            app_mqtt_publish_state();
        }

        /* 周期应答（每10秒） */
        if (now - s_ack_publish_ms >= 10000) {
            s_ack_publish_ms = now;

            /* 先发送CAN总线广播 */
            if (s_data_iface->can_broadcast) {
                s_data_iface->can_broadcast();
            }

            /* 再发送charger/ack（完整状态） */
            send_cmd_ack("SET_MODE", 1, NULL);
        }
    }
}

void app_mqtt_publish_state(void)
{
    if (s_data_iface == NULL) {
        return;
    }

    app_mqtt_state_t state;
    memset(&state, 0, sizeof(state));

    /* 通过数据接口获取状态 */
    s_data_iface->get_state(&state);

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

static void build_ack_json(cJSON *root, const app_mqtt_state_t *state)
{
    /* cm: cmd-命令类型 */
    cJSON_AddStringToObject(root, "cm", "SET_MODE");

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
        cJSON_AddNumberToObject(ch_item, "ac", 0);  /* 告警码 */
        cJSON_AddNumberToObject(ch_item, "pl", 5.0f);  /* 功率限制 */
        cJSON_AddItemToArray(ch, ch_item);
    }
    cJSON_AddItemToObject(root, "ch", ch);

    /* pr: priority-通道优先级数组 */
    cJSON *pr = cJSON_CreateArray();
    cJSON_AddItemToArray(pr, cJSON_CreateNumber(1));
    cJSON_AddItemToArray(pr, cJSON_CreateNumber(2));
    cJSON_AddItemToArray(pr, cJSON_CreateNumber(3));
    cJSON_AddItemToArray(pr, cJSON_CreateNumber(4));
    cJSON_AddItemToArray(pr, cJSON_CreateNumber(5));
    cJSON_AddItemToObject(root, "pr", pr);
}

static void handle_set_mode_cmd(cJSON *cmd_obj)
{
    if (s_data_iface == NULL || s_data_iface->handle_set_mode == NULL) {
        send_cmd_ack("SET_MODE", 0, "数据接口未实现");
        return;
    }

    cJSON *mode_item = cJSON_GetObjectItem(cmd_obj, "mode");
    cJSON *state_item = cJSON_GetObjectItem(cmd_obj, "state");

    app_mqtt_set_mode_param_t param;
    param.mode = (mode_item && cJSON_IsString(mode_item)) ? mode_item->valuestring : "unknown";
    param.state = (state_item && cJSON_IsString(state_item)) ? state_item->valuestring : "unknown";

    /* 打印命令内容 */
    printf("[APP_MQTT] SET_MODE: mode=%s, state=%s\r\n", param.mode, param.state);

    /* 调用数据接口处理命令 */
    int ret = s_data_iface->handle_set_mode(&param);

    if (ret == 0) {
        /* 更新系统状态 */
        if (strcmp(param.state, "on") == 0) {
            s_system_state = SYSTEM_STATE_ON;
            s_ack_publish_ms = HAL_GetTick();  /* 启动定时器 */
            printf("[APP_MQTT] System turned ON\r\n");
        } else if (strcmp(param.state, "off") == 0) {
            s_system_state = SYSTEM_STATE_OFF;
            printf("[APP_MQTT] System turned OFF, stopping periodic ACK\r\n");
        } else {
            printf("[APP_MQTT] Unknown state: %s\r\n", param.state);
        }
    } else {
        printf("[APP_MQTT] Command handler failed: %d\r\n", ret);
    }

    /* 发送应答（开机或关机都应答） */
    send_cmd_ack("SET_MODE", (ret == 0), NULL);
}

static void send_cmd_ack(const char *cmd, int success, const char *msg)
{
    cJSON *root = cJSON_CreateObject();
    if (root) {
        if (success) {
            /* 获取当前状态 */
            app_mqtt_state_t state;
            memset(&state, 0, sizeof(state));
            if (s_data_iface && s_data_iface->get_state) {
                s_data_iface->get_state(&state);
            }
            build_ack_json(root, &state);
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
