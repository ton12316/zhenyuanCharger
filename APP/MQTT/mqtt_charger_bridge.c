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
            printf("[BRIDGE] Mode: SLOW (75.6V, 5A)\r\n");
            break;
        case CHARGER_MODE_NORMAL:
            current = 10.0f;
            printf("[BRIDGE] Mode: NORMAL (75.6V, 10A)\r\n");
            break;
        case CHARGER_MODE_FAST:
            current = 20.0f;
            printf("[BRIDGE] Mode: FAST (75.6V, 20A)\r\n");
            break;
        default:
            current = 10.0f;  /* 默认 NORMAL */
            printf("[BRIDGE] Mode: UNKNOWN, using NORMAL (75.6V, 10A)\r\n");
            break;
    }

    /* 1. 设置每个通道开机 */
    for (uint8_t i = 0; i < count; i++) {
        uint8_t addr = channels[i];
        int v_int = (int)(voltage * 10);
        int c_int = (int)(current * 10);
        printf("[BRIDGE] Set Ch 0x%02X ON: %d.%dV, %d.%dA\r\n", addr,
               v_int / 10, v_int % 10, c_int / 10, c_int % 10);
        if (Charger_SetOutput(addr, voltage, current, CHARGER_STATE_ON) != 0) {
            printf("[BRIDGE] Failed to set Ch 0x%02X\r\n", addr);
            return -1;
        }
        HAL_Delay(10);  /* 短暂延迟 */
    }

    /* 2. 设置功率优先级（只发一次） */
    printf("[BRIDGE] Set priority: %d,%d,%d,%d\r\n",
           priority[0], priority[1], priority[2], priority[3]);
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
    printf("[BRIDGE] Query module status\r\n");
    return Charger_QueryModuleStatus();
}

/**
 * @brief 查询通道状态
 */
static int bridge_query_channels(const uint8_t *channels, uint8_t count)
{
    printf("[BRIDGE] Query %d channels\r\n", count);

    for (uint8_t i = 0; i < count; i++) {
        printf("[BRIDGE]   Query Ch 0x%02X\r\n", channels[i]);
        Charger_QueryChannelStatus(channels[i]);
    }

    return 0;
}

/**
 * @brief 设置单路输出
 */
static int bridge_set_ch(uint8_t addr, float voltage, float current, uint8_t on_off)
{
    int v_int = (int)(voltage * 10);
    int c_int = (int)(current * 10);
    printf("[BRIDGE] SET_CH: 0x%02X, %d.%dV, %d.%dA, state=%d\r\n", addr,
           v_int / 10, v_int % 10, c_int / 10, c_int % 10, on_off);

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
    int v_int = (int)(voltage * 10);
    int c_int = (int)(current * 10);
    printf("[BRIDGE] SET_POWER: Ch[0x%02X,0x%02X], %d.%dV, %d.%dA, state=%d\r\n",
           channels[0], channels[1],
           v_int / 10, v_int % 10,
           c_int / 10, c_int % 10,
           on_off);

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
        /* 使用请求的通道地址（ACK时）或默认地址（状态上报时） */
        uint8_t addr;
        if (state->requested_channel_count > 0) {
            /* ACK响应：使用请求的通道地址 */
            addr = state->requested_channels[i];
        } else {
            /* 状态上报：使用默认地址 0x80 + i */
            addr = 0x80 + i;
        }
        Charger_ChannelStatus ch_status;

        if (Charger_GetChannelStatus(addr, &ch_status) == 0) {
            /* 转换地址字符串 */
            static char addr_str[8][4];
            snprintf(addr_str[i], sizeof(addr_str[i]), "%02X", addr);
            state->channels[i].addr = addr_str[i];

            /* 转换状态 - 添加数据有效性检查 */
            state->channels[i].online = ch_status.online;

            /*
             * vs 的来源根据场景区分：
             * - ACK响应时（requested_channel_count > 0）：使用 voltage_out（来自0x0850广播的实际输出电压）
             * - STATE上报时（requested_channel_count == 0）：使用 voltage_set（来自0x0880查询的命令电压）
             */
            /* 有效范围: 电压 0-90V, 电流 0-20A */
            float voltage_source;
            if (state->requested_channel_count > 0) {
                /* ACK响应：使用0x0850广播的实际输出电压 */
                voltage_source = ch_status.voltage_out;
            } else {
                /* STATE上报：使用0x0880查询的命令电压 */
                voltage_source = ch_status.voltage_set;
            }

            if (voltage_source >= 0.0f && voltage_source <= 90.0f) {
                state->channels[i].vs = voltage_source;
            } else {
                state->channels[i].vs = 0.0f;  /* 无效值归零 */
            }

            /*
             * is 的来源根据场景区分：
             * - ACK响应时（requested_channel_count > 0）：使用 current_out（来自0x0850广播的实际输出电流）
             * - STATE上报时（requested_channel_count == 0）：使用 current_set（来自0x0880查询的命令电流）
             */
            float current_source;
            if (state->requested_channel_count > 0) {
                /* ACK响应：使用0x0850广播的实际输出电流 */
                current_source = ch_status.current_out;
            } else {
                /* STATE上报：使用0x0880查询的命令电流 */
                current_source = ch_status.current_set;
            }

            if (current_source >= 0.0f && current_source <= 20.0f) {
                state->channels[i].is = current_source;
            } else {
                state->channels[i].is = 0.0f;  /* 无效值归零 */
            }

            /* 输出电压也需要过滤 */
            if (ch_status.voltage_out >= 0.0f && ch_status.voltage_out <= 90.0f) {
                state->channels[i].vo = ch_status.voltage_out;
                state->channels[i].vo_real = ch_status.voltage_out;
            } else {
                state->channels[i].vo = 0.0f;
                state->channels[i].vo_real = 0.0f;
            }

            state->channels[i].io_real = ch_status.current_out;
            state->channels[i].power_limit = (uint16_t)(ch_status.power_limit * 100);  /* 转换为0.01A单位 */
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