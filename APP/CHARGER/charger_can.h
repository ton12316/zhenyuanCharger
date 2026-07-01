/**
 * @file charger_can.h
 * @brief 充电器CAN命令定义和数据结构
 */

#ifndef CHARGER_CAN_H
#define CHARGER_CAN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*=========================================================
 CAN ID 定义
=========================================================*/

/** CAN ID 结构: 0x08 + 命令字 + 源地址 + 目标地址 */
#define CAN_ID_PREFIX        0x08
#define CAN_ADDR_MONITOR    0x30  /* 监控板地址 */

/** CAN 命令字 */
#define CAN_CMD_SET_VI_SW    0x50  /* 设置电压、电流、开关机 */
#define CAN_CMD_SET_PRIORITY 0x60  /* 设置功率优先级 */
#define CAN_CMD_QUERY_MODULE 0x70  /* 查询整机状态 */
#define CAN_CMD_QUERY_CHANNEL 0x80 /* 查询单路状态 */

/*=========================================================
 CAN 数据结构
=========================================================*/

/** 单路输出状态 */
typedef enum {
    CH_STATE_OFF = 0x00,      /* 机器关机 */
    CH_STATE_STANDBY = 0x01,  /* 机器待机 */
    CH_STATE_PRECHARGE = 0x02, /* 充电待机 */
    CH_STATE_CHARGING = 0x03  /* 正在充电 */
} ch_state_e;

/** 单路告警位定义 */
typedef union {
    uint8_t value;
    struct {
        uint8_t output_overvolt : 1;  /* bit00: 输出过压 */
        uint8_t battery_overvolt : 1; /* bit01: 电池过压 */
        uint8_t output_overcurr : 1;  /* bit02: 输出过流 */
        uint8_t battery_reverse : 1;   /* bit03: 电池反接 */
        uint8_t output_short : 1;     /* bit04: 输出短路 */
        uint8_t reserved : 3;         /* bit05-07: 保留 */
    };
} ch_alarm_t;

/** 整机警告位定义 */
typedef union {
    uint16_t value;
    struct {
        uint16_t grid_overvolt : 1;   /* bit00: 电网过压 */
        uint16_t grid_undervolt : 1;  /* bit01: 电网欠压 */
        uint16_t reserved1 : 1;       /* bit02: 保留 */
        uint16_t pfc_overtemp : 1;    /* bit03: PFC过温 */
        uint16_t env_overtemp : 1;    /* bit04: 环境过温 */
        uint16_t reserved2 : 1;       /* bit05: 保留 */
        uint16_t llc_output_overvolt : 1; /* bit06: LLC输出过压 */
        uint16_t llc_output_undervolt : 1; /* bit07: LLC输出欠压 */
        uint16_t reserved3 : 4;       /* bit08-11: 保留 */
        uint16_t comm_fail : 1;       /* bit12: 通讯失败 */
        uint16_t reserved4 : 3;       /* bit13-15: 保留 */
    };
} module_warning_t;

/** 整机状态位定义 */
typedef union {
    uint8_t value;
    struct {
        uint8_t charging : 1;         /* bit00: 正在充电 */
        uint8_t env_derating : 1;     /* bit01: 环境过温降额 */
        uint8_t pfc_derating : 1;     /* bit02: PFC过温降额 */
        uint8_t grid_derating : 1;    /* bit03: 电网欠压降额 */
        uint8_t reserved : 4;         /* bit04-07: 保留 */
    };
} module_status_t;

/** 0x08 50 回复数据结构 */
typedef struct {
    uint16_t voltage;        /* 输出端口电压 (700=70V) */
    uint16_t current;        /* 输出端口电流 (1000=10A) */
    ch_state_e state;        /* 单路输出状态 */
    ch_alarm_t alarm;        /* 单路告警 */
    uint16_t power_limit;    /* 功率限流 (500=5A) */
} can_0x50_reply_t;

/** 0x08 70 回复数据结构 */
typedef struct {
    uint8_t env_temp;        /* 环境温度 (偏移40°, 0x3C=20°) */
    uint8_t pfc_temp;        /* PFC温度 (偏移40°) */
    uint16_t grid_voltage;   /* 电网电压 (2200=220V) */
    uint8_t llc_voltage;     /* LLC电压 (88=88V) */
    module_warning_t warning; /* 整机警告 */
    module_status_t status;  /* 整机状态 */
} can_0x70_reply_t;

/** 0x08 80 回复数据结构 */
typedef struct {
    uint16_t cmd_voltage;    /* 命令电压 (700=70V) */
    uint16_t output_voltage; /* 输出电容电压 (700=70V) */
    uint16_t cmd_current;    /* 命令电流 (1000=10A) */
    uint8_t llc_switch;      /* LLC开关机 (0x01开, 0x02关) */
} can_0x80_reply_t;

/*=========================================================
 CAN 命令接口
=========================================================*/

/**
 * @brief CAN命令回调接口（由APP层实现）
 */
typedef struct {
    /**
     * @brief 发送CAN命令（返回0表示成功）
     * @param cmd CAN命令字 (0x50, 0x60, 0x70, 0x80)
     * @param target_addr 目标地址 (80, 81...)
     * @param data 发送数据
     * @param len 数据长度
     * @param reply_data 回复数据缓冲区
     * @param reply_data_len 回复数据长度
     */
    int (*send_command)(uint8_t cmd, uint8_t target_addr,
                       const uint8_t *data, uint8_t len,
                       uint8_t *reply_data, uint8_t *reply_data_len);
} charger_can_iface_t;

#ifdef __cplusplus
}
#endif

#endif /* CHARGER_CAN_H */