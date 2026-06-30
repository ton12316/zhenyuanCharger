#ifndef __BSP_CAN_H
#define __BSP_CAN_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 配置定义 ==================== */

// 使用 HAL 已定义的宏:
// CAN_ID_STD            - 标准帧 ID (11-bit)
// CAN_ID_EXT            - 扩展帧 ID (29-bit)
// CAN_RX_FIFO0, CAN_RX_FIFO1  - 接收 FIFO

// 自定义配置
#define CAN_FRAME_DATA        0x00000001U  // 数据帧
#define CAN_FRAME_REMOTE      0x00000002U  // 远程帧

// 发送超时 (ms)
#define CAN_TX_TIMEOUT_DEFAULT     100

/* ==================== 数据结构 ==================== */

/**
 * @brief CAN 发送消息结构
 */
typedef struct {
    uint32_t id;           // CAN ID (标准帧: 0-0x7FF, 扩展帧: >0x7FF)
    uint32_t dlc;          // 数据长度 (0-8)
    uint8_t  data[8];      // 数据载荷
    uint32_t type;         // 帧类型: CAN_FRAME_DATA 或 CAN_FRAME_REMOTE
} CAN_TxMsgTypeDef;

/**
 * @brief CAN 接收消息结构
 */
typedef struct {
    uint32_t id;           // CAN ID
    uint32_t dlc;          // 数据长度
    uint8_t  data[8];      // 数据载荷
    uint32_t timestamp;    // 接收时间戳 (如果支持)
    uint8_t  fifo;         // 接收自哪个 FIFO (CAN_RX_FIFO0/1)
} CAN_RxMsgTypeDef;

/**
 * @brief CAN 过滤器配置结构 (简化版)
 */
typedef struct {
    uint32_t filterIdHigh;     // 过滤器 ID 高 16 位
    uint32_t filterIdLow;      // 过滤器 ID 低 16 位
    uint32_t maskIdHigh;       // 屏蔽 ID 高 16 位
    uint32_t maskIdLow;        // 屏蔽 ID 低 16 位
    uint32_t fifoAssignment;   // FIFO 分配 (CAN_RX_FIFO0/1)
    uint32_t bank;             // 过滤器组编号 (0-13 for CAN1)
    uint32_t mode;             // CAN_FILTERMODE_IDMASK 或 CAN_FILTERMODE_IDLIST
    uint32_t scale;            // CAN_FILTERSCALE_16BIT 或 CAN_FILTERSCALE_32BIT
    uint32_t activation;       // ENABLE 或 DISABLE
} CAN_FilterConfTypeDef;

/**
 * @brief CAN 回调函数类型
 */
typedef void (*CAN_RxCallback)(CAN_RxMsgTypeDef *rxMsg);

/* ==================== 初始化和配置 ==================== */

/**
 * @brief 初始化 CAN 模块
 * @param hcan  CAN 句柄指针
 * @retval 0: 成功, -1: 失败
 * @note   仅启动 CAN，不配置过滤器
 */
int CAN_Init(CAN_HandleTypeDef *hcan);

/**
 * @brief 反初始化 CAN 模块
 * @param hcan  CAN 句柄指针
 * @retval 0: 成功, -1: 失败
 */
int CAN_DeInit(CAN_HandleTypeDef *hcan);

/**
 * @brief 配置 CAN 过滤器
 * @param hcan   CAN 句柄指针
 * @param filter 过滤器配置结构
 * @retval 0: 成功, -1: 失败
 * @note   需要在 CAN_Init 之后调用
 */
int CAN_FilterConfig(CAN_HandleTypeDef *hcan, CAN_FilterConfTypeDef *filter);

/**
 * @brief 配置标准帧过滤器 (掩码模式, 接收所有)
 * @param hcan  CAN 句柄指针
 * @param filterBank 过滤器组编号
 * @param fifo  FIFO 分配 (CAN_RX_FIFO0/1)
 * @retval 0: 成功, -1: 失败
 */
int CAN_FilterConfigMaskAll(CAN_HandleTypeDef *hcan, uint32_t filterBank, uint32_t fifo);

/**
 * @brief 配置标准帧过滤器 (掩码模式, 接收指定 ID)
 * @param hcan  CAN 句柄指针
 * @param filterBank 过滤器组编号
 * @param id    标准 ID (11-bit)
 * @param mask  ID 掩码
 * @param fifo  FIFO 分配
 * @retval 0: 成功, -1: 失败
 */
int CAN_FilterConfigStdId(CAN_HandleTypeDef *hcan, uint32_t filterBank, uint16_t id, uint16_t mask, uint32_t fifo);

/**
 * @brief 配置扩展帧过滤器 (掩码模式)
 * @param hcan  CAN 句柄指针
 * @param filterBank 过滤器组编号
 * @param id    扩展 ID (29-bit)
 * @param mask  ID 掩码
 * @param fifo  FIFO 分配
 * @retval 0: 成功, -1: 失败
 */
int CAN_FilterConfigExtId(CAN_HandleTypeDef *hcan, uint32_t filterBank, uint32_t id, uint32_t mask, uint32_t fifo);

/* ==================== 发送函数 ==================== */

/**
 * @brief 阻塞发送 CAN 消息 (标准帧)
 * @param hcan   CAN 句柄指针
 * @param id     标准 ID (11-bit, 0-0x7FF)
 * @param data   数据指针
 * @param len    数据长度 (0-8)
 * @param timeout 超时时间 (ms)
 * @retval 0: 成功, -1: 失败
 */
int CAN_TransmitStd(CAN_HandleTypeDef *hcan, uint32_t id, uint8_t *data, uint8_t len, uint32_t timeout);

/**
 * @brief 阻塞发送 CAN 消息 (扩展帧)
 * @param hcan   CAN 句柄指针
 * @param id     扩展 ID (29-bit, 0-0x1FFFFFFF)
 * @param data   数据指针
 * @param len    数据长度 (0-8)
 * @param timeout 超时时间 (ms)
 * @retval 0: 成功, -1: 失败
 */
int CAN_TransmitExt(CAN_HandleTypeDef *hcan, uint32_t id, uint8_t *data, uint8_t len, uint32_t timeout);

/**
 * @brief 阻塞发送 CAN 消息 (使用消息结构)
 * @param hcan     CAN 句柄指针
 * @param txMsg    发送消息结构
 * @param timeout  超时时间 (ms)
 * @retval 0: 成功, -1: 失败
 */
int CAN_Transmit(CAN_HandleTypeDef *hcan, CAN_TxMsgTypeDef *txMsg, uint32_t timeout);

/**
 * @brief 非阻塞发送 CAN 消息
 * @param hcan   CAN 句柄指针
 * @param txMsg  发送消息结构
 * @retval 0: 成功, -1: 失败
 * @note   发送完成后触发 HAL_CAN_TxMailbox0CompleteCallback 等回调
 */
int CAN_Transmit_IT(CAN_HandleTypeDef *hcan, CAN_TxMsgTypeDef *txMsg);

/* ==================== 接收函数 ==================== */

/**
 * @brief 轮询接收 CAN 消息
 * @param hcan   CAN 句柄指针
 * @param rxMsg  接收消息结构
 * @param fifo   FIFO 号 (CAN_RX_FIFO0/1)
 * @retval 0: 接收到数据, -1: 无数据
 */
int CAN_Receive(CAN_HandleTypeDef *hcan, CAN_RxMsgTypeDef *rxMsg, uint8_t fifo);

/**
 * @brief 启动中断接收模式
 * @param hcan      CAN 句柄指针
 * @param fifo      FIFO 号 (CAN_RX_FIFO0/1)
 * @param callback  接收回调函数
 * @retval 0: 成功, -1: 失败
 * @note   启动后，收到消息会调用回调函数
 */
int CAN_Receive_IT(CAN_HandleTypeDef *hcan, uint8_t fifo, CAN_RxCallback callback);

/**
 * @brief 停止中断接收
 * @param hcan  CAN 句柄指针
 * @param fifo  FIFO 号
 * @retval 0: 成功, -1: 失败
 */
int CAN_Receive_Stop(CAN_HandleTypeDef *hcan, uint8_t fifo);

/**
 * @brief 使能 CAN 中断
 * @param hcan  CAN 句柄指针
 * @param fifo  FIFO 号
 * @retval 0: 成功, -1: 失败
 */
int CAN_EnableRxNotification(CAN_HandleTypeDef *hcan, uint8_t fifo);

/**
 * @brief 禁用 CAN 中断
 * @param hcan  CAN 句柄指针
 * @param fifo  FIFO 号
 * @retval 0: 成功, -1: 失败
 */
int CAN_DisableRxNotification(CAN_HandleTypeDef *hcan, uint8_t fifo);

/* ==================== 辅助函数 ==================== */

/**
 * @brief 检查 CAN 是否处于活动状态
 * @param hcan  CAN 句柄指针
 * @retval 1: 活动, 0: 非活动
 */
uint8_t CAN_IsReady(CAN_HandleTypeDef *hcan);

/**
 * @brief 获取 CAN 错误状态
 * @param hcan  CAN 句柄指针
 * @retval 错误代码
 */
uint32_t CAN_GetError(CAN_HandleTypeDef *hcan);

/**
 * @brief 清除 CAN 错误标志
 * @param hcan  CAN 句柄指针
 * @retval 0: 成功, -1: 失败
 */
int CAN_ClearError(CAN_HandleTypeDef *hcan);

/* ==================== HAL 回调函数 ==================== */

/**
 * @brief FIFO0 消息挂起回调 (在 HAL_CAN_RxFifo0MsgPendingCallback 中调用)
 * @note  用户需在 stm32f4xx_it.c 中实现 HAL_CAN_RxFifo0MsgPendingCallback
 */
void CAN_RxFifo0Callback(void);

/**
 * @brief FIFO1 消息挂起回调 (在 HAL_CAN_RxFifo1MsgPendingCallback 中调用)
 * @note  用户需在 stm32f4xx_it.c 中实现 HAL_CAN_RxFifo1MsgPendingCallback
 */
void CAN_RxFifo1Callback(void);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_CAN_H */
