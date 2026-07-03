/**
 * @file app_mqtt.h
 * @brief MQTT应用层协议处理 - 状态上传、命令解析、应答发送
 *
 * @par 架构
 * - APP/MQTT：纯协议处理，通过数据接口获取数据
 * - APP/CHARGER：真实的充电器CAN通信接口
 */

#ifndef APP_MQTT_H
#define APP_MQTT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*=========================================================
 数据接口定义（连接到APP/CHARGER）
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

/** 充电模式枚举 */
typedef enum {
    CHARGER_MODE_SLOW = 0,    /* 慢充 5A */
    CHARGER_MODE_NORMAL,      /* 正常 10A */
    CHARGER_MODE_FAST         /* 快充 20A */
} charger_mode_e;

/** 通道状态结构 */
typedef struct {
    const char *addr;      /* 模块地址 */
    uint8_t online;        /* 在线状态 */
    run_state_e rs;       /* 运行状态 */
    float vs;              /* 设定电压(V) */
    float is;              /* 设定电流(A) */
    float vo;              /* 输出端电压(V) */
    float vo_real;         /* 实际输出电压(V) */
    float io_real;         /* 实际输出电流(A) */
    uint16_t power_limit;  /* 功率限流(A*10) */
    uint8_t alarm;         /* 告警字节 */
} app_mqtt_channel_t;

/** 模块信息结构 */
typedef struct {
    float te;              /* 环境温度(℃) */
    float tp;              /* PFC温度(℃) */
    float gv;              /* 电网电压(V) */
    float lv;              /* LLC电压(V) */
    uint16_t fc;           /* 整机警告(bit位) */
    uint8_t ws;            /* 整机状态(bit位) */
} app_mqtt_module_t;

/** 充电器状态结构（用于状态上报） */
typedef struct {
    uint8_t valid;         /* 数据有效标志 */
    uint16_t frame_seq;    /* 帧序号 */
    app_mqtt_module_t module;
    app_mqtt_channel_t channels[8];  /* 最多8个通道 */
    uint8_t channel_count;           /* 实际通道数量 */
    uint8_t priority[5];            /* 优先级数组 */
    uint8_t requested_channels[8];   /* 请求的通道地址（用于ACK响应） */
    uint8_t requested_channel_count; /* 请求的通道数量 */
} app_mqtt_state_t;

/**
 * @brief 充电器控制接口（连接到APP/CHARGER）
 */
typedef struct {
    /**
     * @brief 开机控制
     * @param[in] channels 通道地址数组
     * @param[in] count 通道数量
     * @param[in] priority 优先级数组
     * @param[in] mode 充电模式 (SLOW=5A, NORMAL=10A, FAST=20A)
     * @return 0=成功, -1=失败
     */
    int (*power_on)(const uint8_t *channels, uint8_t count, const uint8_t *priority, charger_mode_e mode);

    /**
     * @brief 关机控制
     * @param[in] channels 通道地址数组
     * @param[in] count 通道数量
     * @return 0=成功, -1=失败
     */
    int (*power_off)(const uint8_t *channels, uint8_t count);

    /**
     * @brief 查询整机状态
     * @return 0=成功, -1=失败
     */
    int (*query_module)(void);

    /**
     * @brief 查询通道状态
     * @param[in] channels 通道地址数组
     * @param[in] count 通道数量
     * @return 0=成功, -1=失败
     */
    int (*query_channels)(const uint8_t *channels, uint8_t count);

    /**
     * @brief 获取充电器状态
     * @param[out] state 状态数据输出
     */
    void (*get_state)(app_mqtt_state_t *state);

    /**
     * @brief 设置单路输出
     * @param[in] addr 通道地址 (0x80-0x83)
     * @param[in] voltage 电压 (45-90V)
     * @param[in] current 电流 (0-20A)
     * @param[in] on_off 开关状态 (0=关, 1=开)
     * @return 0=成功, -1=失败
     */
    int (*set_ch)(uint8_t addr, float voltage, float current, uint8_t on_off);

    /**
     * @brief 设置双路同步输出
     * @param[in] channels 通道地址数组 (2个通道)
     * @param[in] voltage 电压 (45-90V)
     * @param[in] current 电流 (0-20A)
     * @param[in] on_off 开关状态 (0=关, 1=开)
     * @return 0=成功, -1=失败
     */
    int (*set_power)(const uint8_t *channels, float voltage, float current, uint8_t on_off);

    /**
     * @brief 设置功率优先级
     * @param[in] priority 优先级数组 [ch1,ch2,ch3,ch4]
     * @return 0=成功, -1=失败
     */
    int (*set_priority)(const uint8_t *priority);
} app_mqtt_ctrl_iface_t;

/*=========================================================
 公共API
=========================================================*/

/**
 * @brief 初始化APP层MQTT模块
 * @param[in] ctrl_iface 控制接口（连接到APP/CHARGER）
 */
void app_mqtt_init(const app_mqtt_ctrl_iface_t *ctrl_iface);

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