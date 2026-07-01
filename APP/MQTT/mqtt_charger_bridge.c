/**
 * @file mqtt_charger_bridge.c
 * @brief MQTT与充电器CAN的桥接层
 */

#include "app_mqtt.h"
#include "app_charger.h"
#include <stdio.h>
#include <string.h>

/**
 * @brief 开机控制
 */
static int bridge_power_on(const uint8_t *channels, uint8_t count, const uint8_t *priority, charger_mode_e mode)
{
    printf("[BRIDGE] Power ON: %d channels, mode=%d\r\n", count, mode);

    /* 根据模式确定电流值 (电压统一 75.6V) */
    float voltage = 75.6f;
    float current = 0.0f;

    switch (mode) {
        case CHARGER_MODE_SLOW:
            current = 5.0f;
            printf("[BRIDGE] Mode: SLOW (5A)\r\n");
            break;
        case CHARGER_MODE_NORMAL:
            current = 10.0f;
            printf("[BRIDGE] Mode: NORMAL (10A)\r\n");
            break;
        case CHARGER_MODE_FAST:
            current = 20.0f;
            printf("[BRIDGE] Mode: FAST (20A)\r\n");
            break;
        default:
            current = 10.0f;  /* 默认 NORMAL */
            printf("[BRIDGE] Mode: UNKNOWN, using NORMAL (10A)\r\n");
            break;
    }

    /* 1. 设置每个通道开机 */
    for (uint8_t i = 0; i < count; i++) {
        uint8_t addr = channels[i];
        printf("[BRIDGE] Set Ch 0x%02X ON: %.1fV, %.1fA\r\n", addr, voltage, current);
        if (Charger_SetOutput(addr, voltage, current, CHARGER_STATE_ON) != 0) {
            printf("[BRIDGE] Failed to set Ch 0x%02X\r\n", addr);
            return -1;
        }
        HAL_Delay(10);  /* 短暂延迟 */
    }

    /* 2. 设置功率优先级（只发一次） */
    printf("[BRIDGE] Set priority: %d,%d,%d,%d,%d\r\n",
           priority[0], priority[1], priority[2], priority[3], priority[4]);
    if (Charger_SetPriority(priority) != 0) {
        printf("[BRIDGE] Failed to set priority\r\n");
        return -1;
    }

    HAL_Delay(50);  /* 等待回复 */

    return 0;
}

/**
 * @brief 关机控制
 */
static int bridge_power_off(const uint8_t *channels, uint8_t count)
{
    printf("[BRIDGE] Power OFF: %d channels\r\n", count);

    /* 关闭所有通道 */
    return Charger_CloseAll();
}

/**
 * @brief 查询整机状态
 */
static int bridge_query_module(void)
{
    // printf("[BRIDGE] Query module status\r\n");
    return Charger_QueryModuleStatus();
}

/**
 * @brief 查询通道状态
 */
static int bridge_query_channels(const uint8_t *channels, uint8_t count)
{
    // printf("[BRIDGE] Query %d channels\r\n", count);

    for (uint8_t i = 0; i < count; i++) {
        Charger_QueryChannelStatus(channels[i]);
    }

    return 0;
}

/**
 * @brief 设置单路输出
 */
static int bridge_set_ch(uint8_t addr, float voltage, float current, uint8_t on_off)
{
    printf("[BRIDGE] SET_CH: 0x%02X, %.1fV, %.1fA, state=%d\r\n", addr, voltage, current, on_off);

    /* 参数范围检查 */
    if (voltage < 45.0f || voltage > 90.0f) {
        printf("[BRIDGE] Voltage out of range (45-90V)\r\n");
        return -1;
    }
    if (current < 0.0f || current > 20.0f) {
        printf("[BRIDGE] Current out of range (0-20A)\r\n");
        return -1;
    }

    return Charger_SetOutput(addr, voltage, current, on_off);
}

/**
 * @brief 设置双路同步输出
 */
static int bridge_set_power(const uint8_t *channels, float voltage, float current, uint8_t on_off)
{
    printf("[BRIDGE] SET_POWER: Ch[0x%02X,0x%02X], %.1fV, %.1fA, state=%d\r\n",
           channels[0], channels[1], voltage, current, on_off);

    /* 参数范围检查 */
    if (voltage < 45.0f || voltage > 90.0f) {
        printf("[BRIDGE] Voltage out of range (45-90V)\r\n");
        return -1;
    }
    if (current < 0.0f || current > 20.0f) {
        printf("[BRIDGE] Current out of range (0-20A)\r\n");
        return -1;
    }

    /* 设置两个通道 */
    for (uint8_t i = 0; i < 2; i++) {
        if (Charger_SetOutput(channels[i], voltage, current, on_off) != 0) {
            printf("[BRIDGE] Failed to set Ch 0x%02X\r\n", channels[i]);
            return -1;
        }
        HAL_Delay(10);
    }

    return 0;
}

/**
 * @brief 设置功率优先级
 */
static int bridge_set_priority(const uint8_t *priority)
{
    printf("[BRIDGE] SET_PRIORITY: [%d,%d,%d,%d]\r\n",
           priority[0], priority[1], priority[2], priority[3]);

    return Charger_SetPriority(priority);
}

/**
 * @brief 获取充电器状态
 */
static void bridge_get_state(app_mqtt_state_t *state)
{
    if (state == NULL) {
        return;
    }

    /* 从Charger获取模块状态 */
    Charger_ModuleStatus module_status;
    if (Charger_GetModuleStatus(&module_status) == 0) {
        state->module.te = module_status.temperature;
        state->module.tp = module_status.temperature;  /* 暂用同一温度 */
        state->module.gv = module_status.grid_voltage;
        state->module.lv = module_status.llc_voltage;
        state->module.fc = module_status.fault;
        state->module.ws = module_status.status;
    }

    /* 获取各通道状态 */
    for (uint8_t i = 0; i < state->channel_count && i < 8; i++) {
        uint8_t addr = 0x80 + i;  /* 默认地址 */
        Charger_ChannelStatus ch_status;

        if (Charger_GetChannelStatus(addr, &ch_status) == 0) {
            /* 转换地址字符串 */
            static char addr_str[8][4];
            snprintf(addr_str[i], sizeof(addr_str[i]), "%02X", addr);
            state->channels[i].addr = addr_str[i];

            /* 转换状态 */
            state->channels[i].online = ch_status.online;
            state->channels[i].vs = ch_status.voltage_set;
            state->channels[i].is = ch_status.current_set;
            state->channels[i].vo = ch_status.voltage_out;
            state->channels[i].vo_real = ch_status.voltage_out;
            state->channels[i].io_real = ch_status.current_out;
            state->channels[i].power_limit = (uint16_t)(ch_status.power_limit * 10);
            state->channels[i].alarm = ch_status.fault;

            /* 状态映射 */
            switch (ch_status.status) {
                case 0x00: state->channels[i].rs = RUN_STATE_STANDBY; break;
                case 0x01: state->channels[i].rs = RUN_STATE_STANDBY; break;
                case 0x02: state->channels[i].rs = RUN_STATE_PRECHARGE; break;
                case 0x03: state->channels[i].rs = RUN_STATE_CHARGING; break;
                default: state->channels[i].rs = RUN_STATE_STANDBY; break;
            }
        }
    }
}

/* 导出接口 */
const app_mqtt_ctrl_iface_t g_mqtt_charger_bridge = {
    .power_on = bridge_power_on,
    .power_off = bridge_power_off,
    .query_module = bridge_query_module,
    .query_channels = bridge_query_channels,
    .get_state = bridge_get_state,
    .set_ch = bridge_set_ch,
    .set_power = bridge_set_power,
    .set_priority = bridge_set_priority
};

/**
 * @brief 获取MQTT-Charger桥接接口
 */
const app_mqtt_ctrl_iface_t* mqtt_charger_bridge_get_iface(void)
{
    return &g_mqtt_charger_bridge;
}