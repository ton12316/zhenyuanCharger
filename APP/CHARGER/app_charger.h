#ifndef __APP_CHARGER_H
#define __APP_CHARGER_H

#include "stm32f4xx_hal.h"
#include "bsp_can.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 配置定义 ==================== */

// 监控板地址（本设备）
#define CHARGER_MONITOR_ADDR        0x30

// 充电通道地址范围 (每个通道独立地址)
#define CHARGER_CH_ADDR_MIN         0x80
#define CHARGER_CH_ADDR_MAX         0x83

// 支持的通道数量
#define CHARGER_CHANNEL_NUM         4

// 通讯超时时间 (ms) - 40s 无通讯会关机
#define CHARGER_COMM_TIMEOUT        35000

// 数据倍率
#define CHARGER_VOLTAGE_SCALE       0.1f   // 电压: 0.1V/unit
#define CHARGER_CURRENT_SCALE       0.01f  // 电流: 0.01A/unit
#define CHARGER_TEMP_SCALE          0.5f   // 温度: 0.5°C/unit
#define CHARGER_GRID_VOLT_SCALE     0.1f   // 电网电压: 0.1V/unit

// CAN ID 功能码
#define CHARGER_CMD_SET_OUTPUT      0x0850  // 设置电压、电流、开关
#define CHARGER_CMD_SET_PRIORITY    0x0860  // 设置功率优先级
#define CHARGER_CMD_QUERY_MODULE    0x0870  // 查询模块整机状态
#define CHARGER_CMD_QUERY_CHANNEL   0x0880  // 查询单路状态

// 开关状态
#define CHARGER_STATE_OFF           0x02
#define CHARGER_STATE_ON            0x01

/* ==================== 数据结构 ==================== */

/**
 * @brief 单个充电通道状态
 */
typedef struct {
    uint8_t     addr;           // 通道地址 (0x80-0x83)
    uint8_t     channel;        // 通道号 (1-4)
    uint8_t     state;          // 开关状态
    float       voltage_set;    // 设定电压 (V)
    float       current_set;    // 设定电流 (A)
    float       voltage_out;    // 输出电压 (V)
    float       current_out;    // 输出电流 (A)
    float       power_limit;    // 功率限流值 (A)
    uint8_t     status;         // 状态字节
    uint8_t     fault;          // 故障字节
    uint32_t    last_rx_time;   // 最后接收时间
    uint8_t     online;         // 在线标志
} Charger_ChannelStatus;

/**
 * @brief 充电器模块整机状态
 */
typedef struct {
    float       temperature;    // 内部温度 (°C)
    float       grid_voltage;   // 电网电压 (V)
    float       llc_voltage;    // LLC输出电压 (V)
    uint8_t     fault;          // 故障字节
    uint8_t     status;         // 状态字节
} Charger_ModuleStatus;

/**
 * @brief 充电器完整状态
 */
typedef struct {
    Charger_ModuleStatus     module;          // 整机状态
    Charger_ChannelStatus    channels[CHARGER_CHANNEL_NUM];  // 4路通道状态
    uint32_t                last_query_time;  // 最后查询时间
} Charger_Status;

/* ==================== API 函数 ==================== */

/**
 * @brief 初始化充电器模块
 * @param hcan  CAN 句柄
 * @retval 0: 成功, -1: 失败
 */
int Charger_Init(CAN_HandleTypeDef *hcan);

/**
 * @brief 设置充电通道输出电压、电流和开关
 * @param ch_addr    通道地址 (0x80-0x83)
 * @param voltage    电压 (V)
 * @param current    电流 (A)
 * @param on_off     开关 (CHARGER_STATE_ON/OFF)
 * @retval 0: 成功, -1: 失败
 * @note   例: Charger_SetOutput(0x80, 50.0, 2.0, CHARGER_STATE_ON);
 */
int Charger_SetOutput(uint8_t ch_addr, float voltage, float current, uint8_t on_off);

/**
 * @brief 设置功率分配优先级
 * @param priority   4路优先级数组 [1-4], 1最高
 * @retval 0: 成功, -1: 失败
 * @note   例: uint8_t pri[] = {1,2,3,4}; Charger_SetPriority(pri);
 */
int Charger_SetPriority(const uint8_t *priority);

/**
 * @brief 查询模块整机状态
 * @retval 0: 成功, -1: 失败
 */
int Charger_QueryModuleStatus(void);

/**
 * @brief 查询指定通道内部状态
 * @param ch_addr  通道地址 (0x80-0x83)
 * @retval 0: 成功, -1: 失败
 */
int Charger_QueryChannelStatus(uint8_t ch_addr);

/**
 * @brief 获取指定通道状态
 * @param ch_addr  通道地址 (0x80-0x83)
 * @param status   状态结构指针
 * @retval 0: 成功, -1: 失败
 */
int Charger_GetChannelStatus(uint8_t ch_addr, Charger_ChannelStatus *status);

/**
 * @brief 获取模块整机状态
 * @param status  状态结构指针
 * @retval 0: 成功
 */
int Charger_GetModuleStatus(Charger_ModuleStatus *status);

/**
 * @brief 处理接收到的 CAN 消息
 * @param rxMsg  接收消息指针
 * @note  在 CAN 接收回调中调用
 */
void Charger_ProcessRx(CAN_RxMsgTypeDef *rxMsg);

/**
 * @brief 充电器周期任务
 * @note  需要在主循环中周期调用，建议100ms调用一次
 *       - 检测通讯超时
 *       - 定期查询状态
 */
void Charger_Task(void);

/**
 * @brief 检查指定通道通讯是否超时
 * @param ch_addr  通道地址 (0x80-0x83)
 * @retval 1: 超时, 0: 正常
 */
uint8_t Charger_IsChannelTimeout(uint8_t ch_addr);

/**
 * @brief 打印指定通道状态
 * @param ch_addr  通道地址 (0x80-0x83)
 */
void Charger_PrintChannelStatus(uint8_t ch_addr);

/**
 * @brief 打印模块整机状态
 */
void Charger_PrintModuleStatus(void);

/**
 * @brief 打印所有通道状态
 */
void Charger_PrintAllStatus(void);

/**
 * @brief 设置自动打印开关
 * @param enable  1=开启自动打印, 0=关闭
 */
void Charger_SetAutoPrint(uint8_t enable);

/**
 * @brief 关闭指定通道输出
 * @param ch_addr  通道地址 (0x80-0x83)
 * @retval 0: 成功, -1: 失败
 */
int Charger_CloseChannel(uint8_t ch_addr);

/**
 * @brief 关闭所有充电通道输出
 * @retval 0: 成功, -1: 失败
 */
int Charger_CloseAll(void);

/**
 * @brief 使能周期性查询（10秒上报）
 */
void Charger_EnablePeriodicQuery(void);

/**
 * @brief 禁能周期性查询
 */
void Charger_DisablePeriodicQuery(void);

/**
 * @brief 获取当前设置的优先级
 * @param priority 输出缓冲区，至少5字节
 * @retval 0: 成功, -1: 失败
 */
int Charger_GetPriority(uint8_t *priority);

/**
 * @brief 注册广播帧回调
 * @param callback 回调函数指针
 * @note 当收到0x80和0x81的0x0850广播响应后触发
 */
void Charger_RegisterBroadcastCallback(void (*callback)(void));

/**
 * @brief 注册查询完成回调
 * @param callback 回调函数指针
 * @note 当收到0x0870模块状态响应后触发
 */
void Charger_RegisterQueryCompleteCallback(void (*callback)(void));

#ifdef __cplusplus
}
#endif

#endif /* __APP_CHARGER_H */
