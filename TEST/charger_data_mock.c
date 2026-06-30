/**
 * @file charger_data_mock.c
 * @brief 充电器模拟数据实现
 */

#include "charger_data_mock.h"
#include <stdio.h>
#include <string.h>

/*=========================================================
 模拟数据
=========================================================*/

static uint16_t s_frame_seq = 0;

static app_mqtt_state_t s_mock_state = {
    .valid = 1,
    .frame_seq = 0,
    .module = {
        .te = 20.0f,
        .tp = 20.0f,
        .gv = 220.0f,
        .lv = 88.0f,
        .fc = 0,
        .ws = 0x01
    },
    .channels = {
        {"80", 1, RUN_STATE_CHARGING, 50.0f, 2.0f, 50.0f},
        {"81", 1, RUN_STATE_CHARGING, 50.0f, 2.0f, 50.0f}
    },
    .channel_count = 2
};

/*=========================================================数据接口实现
=========================================================*/

/**
 * @brief 获取充电器状态（模拟数据）
 */
static void mock_get_state(app_mqtt_state_t *state)
{
    if (state) {
        /* 更新帧序号 */
        s_frame_seq++;
        if (s_frame_seq >= 65535) {
            s_frame_seq = 0;
        }

        /* 复制模拟数据 */
        memcpy(state, &s_mock_state, sizeof(app_mqtt_state_t));
        state->frame_seq = s_frame_seq;
    }
}

/**
 * @brief 处理SET_MODE命令（模拟实现）
 */
static int mock_handle_set_mode(const app_mqtt_set_mode_param_t *param)
{
    if (param == NULL) {
        return -1;
    }

    printf("[MOCK] SET_MODE: mode=%s, state=%s\r\n", param->mode, param->state);

    /* 更新模拟数据 */
    if (strcmp(param->state, "on") == 0) {
        for (int i = 0; i < s_mock_state.channel_count; i++) {
            s_mock_state.channels[i].rs = RUN_STATE_CHARGING;
        }
        printf("[MOCK] System started - channels set to CHARGING\r\n");
    } else if (strcmp(param->state, "off") == 0) {
        for (int i = 0; i < s_mock_state.channel_count; i++) {
            s_mock_state.channels[i].rs = RUN_STATE_STANDBY;
        }
        printf("[MOCK] System stopped - channels set to STANDBY\r\n");
    }

    return 0;
}

/**
 * @brief CAN总线广播（模拟实现）
 * @note 未来调用BSP/CAN模块发送广播数据
 */
static void mock_can_broadcast(void)
{
    printf("[MOCK] CAN broadcast sent\r\n");
    /* TODO: 未来调用BSP/CAN模块 */
    /* BSP/CAN: bsp_can_send_broadcast(...); */
}

/*=========================================================
 导出接口
=========================================================*/

static const app_mqtt_data_iface_t s_mock_data_iface = {
    .get_state = mock_get_state,
    .handle_set_mode = mock_handle_set_mode,
    .can_broadcast = mock_can_broadcast
};

const app_mqtt_data_iface_t* charger_data_mock_get_iface(void)
{
    return &s_mock_data_iface;
}
