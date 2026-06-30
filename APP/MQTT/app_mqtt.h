/**
 * @file app_mqtt.h
 * @brief MQTT应用层协议处理 - 状态上传、命令解析、应答发送
 *
 * @par 架构
 * - APP/MQTT：纯协议处理，通过数据接口获取数据
 * - TEST/：模拟数据实现
 * - APP/Charger：未来真实的充电器数据接口
 */

#ifndef APP_MQTT_H
#define APP_MQTT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*=========================================================
 数据接口定义（由数据源实现）
=========================================================*/

/** 运行状态枚举 */
typedef enum {
    RUN_STATE_STANDBY = 0,    /* 待机关机 */
    RUN_STATE_PRECHARGE,      /* 预充电中 */
    RUN_STATE_CHARGING,       /* 充电中 */
    RUN_STATE_DISCHARGING,    /* 放电中 */
    RUN_STATE_DISCH_WAIT,     /* 放电等待 */
    RUN_STATE_DISCH_END_WAIT  /* 放电结束等待 */
} run_state_e;

/** 系统开关状态 */
typedef enum {
    SYSTEM_STATE_OFF = 0,     /* 关机 */
    SYSTEM_STATE_ON           /* 开机 */
} system_state_e;

/** 通道状态结构 */
typedef struct {
    const char *addr;      /* 模块地址 */
    uint8_t online;        /* 在线状态 */
    run_state_e rs;       /* 运行状态 */
    float vs;              /* 设定电压(V) */
    float is;              /* 设定电流(A) */
    float vo;              /* 输出端电压(V) */
} app_mqtt_channel_t;

/** 模块信息结构 */
typedef struct {
    float te;              /* 环境温度(℃) */
    float tp;              /* PFC温度(℃) */
    float gv;              /* 电网电压(V) */
    float lv;              /* LLC电压(V) */
    uint8_t fc;            /* 故障代码(bit位) */
    uint8_t ws;            /* 工作状态(bit位) */
} app_mqtt_module_t;

/** 充电器状态结构（用于状态上报） */
typedef struct {
    uint8_t valid;         /* 数据有效标志 */
    uint16_t frame_seq;    /* 帧序号 */
    app_mqtt_module_t module;
    app_mqtt_channel_t channels[8];  /* 最多8个通道 */
    uint8_t channel_count;           /* 实际通道数量 */
} app_mqtt_state_t;

/** SET_MODE命令参数 */
typedef struct {
    const char *mode;      /* SLOW/NORMAL/FAST */
    const char *state;     /* on/off */
} app_mqtt_set_mode_param_t;

/**
 * @brief 数据获取接口（由数据源实现）
 */
typedef struct {
    /**
     * @brief 获取充电器状态
     * @param[out] state 状态数据输出
     */
    void (*get_state)(app_mqtt_state_t *state);

    /**
     * @brief 处理SET_MODE命令
     * @param[in] param 命令参数
     * @return 0=成功, -1=失败
     */
    int (*handle_set_mode)(const app_mqtt_set_mode_param_t *param);

    /**
     * @brief 向CAN总线发送广播数据（开机后每10秒调用）
     * @note 暂时为模拟实现，未来调用BSP/CAN模块
     */
    void (*can_broadcast)(void);
} app_mqtt_data_iface_t;

/*=========================================================
 公共API
=========================================================*/

/**
 * @brief 初始化APP层MQTT模块
 * @param[in] data_iface 数据接口（可实现为模拟数据或真实数据）
 */
void app_mqtt_init(const app_mqtt_data_iface_t *data_iface);

/**
 * @brief 处理MQTT应用层逻辑（在mqtt_client_process之后调用）
 */
void app_mqtt_process(void);

/**
 * @brief 触发状态上传（立即发送一次状态）
 */
void app_mqtt_publish_state(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_MQTT_H */
