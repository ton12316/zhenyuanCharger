#include "bsp_can.h"

/* ==================== 内部变量 ==================== */

// CAN 接收回调函数指针
static CAN_RxCallback s_canRxCallback[2] = {NULL, NULL};  // [0] = FIFO0, [1] = FIFO1

// CAN 句柄全局变量 (用于中断回调)
static CAN_HandleTypeDef *s_canHandle = NULL;

/* ==================== 初始化和配置 ==================== */

/**
 * @brief 初始化 CAN 模块
 */
int CAN_Init(CAN_HandleTypeDef *hcan)
{
    if (hcan == NULL)
    {
        return -1;
    }

    s_canHandle = hcan;

    // 启动 CAN
    if (HAL_CAN_Start(hcan) != HAL_OK)
    {
        return -1;
    }

    return 0;
}

/**
 * @brief 反初始化 CAN 模块
 */
int CAN_DeInit(CAN_HandleTypeDef *hcan)
{
    if (hcan == NULL)
    {
        return -1;
    }

    // 停止 CAN
    if (HAL_CAN_Stop(hcan) != HAL_OK)
    {
        return -1;
    }

    // 清除回调
    s_canRxCallback[0] = NULL;
    s_canRxCallback[1] = NULL;
    s_canHandle = NULL;

    return 0;
}

/**
 * @brief 配置 CAN 过滤器
 */
int CAN_FilterConfig(CAN_HandleTypeDef *hcan, CAN_FilterConfTypeDef *filter)
{
    CAN_FilterTypeDef halFilter;

    if (hcan == NULL || filter == NULL)
    {
        return -1;
    }

    // 填充 HAL 过滤器结构
    halFilter.FilterBank = filter->bank;
    halFilter.FilterMode = filter->mode;
    halFilter.FilterScale = filter->scale;
    halFilter.FilterIdHigh = filter->filterIdHigh;
    halFilter.FilterIdLow = filter->filterIdLow;
    halFilter.FilterMaskIdHigh = filter->maskIdHigh;
    halFilter.FilterMaskIdLow = filter->maskIdLow;
    halFilter.FilterFIFOAssignment = filter->fifoAssignment;
    halFilter.FilterActivation = filter->activation;
    halFilter.SlaveStartFilterBank = 14;  // STM32F407 CAN1: 过滤器组 0-13

    // 配置过滤器 (需要在 CAN_Start 之前或停止后配置)
    if (HAL_CAN_ConfigFilter(hcan, &halFilter) != HAL_OK)
    {
        return -1;
    }

    return 0;
}

/* ==================== 发送函数 ==================== */

/**
 * @brief 阻塞发送 CAN 消息 (标准帧)
 */
int CAN_TransmitStd(CAN_HandleTypeDef *hcan, uint32_t id, uint8_t *data, uint8_t len, uint32_t timeout)
{
    CAN_TxHeaderTypeDef txHeader;
    uint32_t txMailbox;

    if (hcan == NULL || data == NULL || len > 8)
    {
        return -1;
    }

    // 配置发送头
    txHeader.StdId = id;
    txHeader.ExtId = 0;
    txHeader.IDE = CAN_ID_STD;       // 标准帧
    txHeader.RTR = CAN_RTR_DATA;     // 数据帧
    txHeader.DLC = len;
    txHeader.TransmitGlobalTime = DISABLE;

    // 发送
    if (HAL_CAN_AddTxMessage(hcan, &txHeader, data, &txMailbox) != HAL_OK)
    {
        return -1;
    }

    // 等待发送完成
    uint32_t startTime = HAL_GetTick();
    uint32_t freeLevel = HAL_CAN_GetTxMailboxesFreeLevel(hcan);
    while ((freeLevel != 3) &&  // 3 个邮箱都空闲表示发送完成
           ((HAL_GetTick() - startTime) < timeout))
    {
        freeLevel = HAL_CAN_GetTxMailboxesFreeLevel(hcan);
    }

    // 检查是否超时
    if (HAL_CAN_GetTxMailboxesFreeLevel(hcan) != 3)
    {
        return -1;
    }

    return 0;
}

/**
 * @brief 阻塞发送 CAN 消息 (扩展帧)
 */
int CAN_TransmitExt(CAN_HandleTypeDef *hcan, uint32_t id, uint8_t *data, uint8_t len, uint32_t timeout)
{
    CAN_TxHeaderTypeDef txHeader;
    uint32_t txMailbox;

    if (hcan == NULL || data == NULL || len > 8)
    {
        return -1;
    }

    // 配置发送头
    txHeader.StdId = 0;
    txHeader.ExtId = id;
    txHeader.IDE = CAN_ID_EXT;       // 扩展帧
    txHeader.RTR = CAN_RTR_DATA;      // 数据帧
    txHeader.DLC = len;
    txHeader.TransmitGlobalTime = DISABLE;

    // 发送
    if (HAL_CAN_AddTxMessage(hcan, &txHeader, data, &txMailbox) != HAL_OK)
    {
        return -1;
    }

    // 等待发送完成
    uint32_t startTime = HAL_GetTick();
    uint32_t freeLevel = HAL_CAN_GetTxMailboxesFreeLevel(hcan);
    while ((freeLevel != 3) &&  // 3 个邮箱都空闲表示发送完成
           ((HAL_GetTick() - startTime) < timeout))
    {
        freeLevel = HAL_CAN_GetTxMailboxesFreeLevel(hcan);
    }

    // 检查是否超时
    if (HAL_CAN_GetTxMailboxesFreeLevel(hcan) != 3)
    {
        return -1;
    }

    return 0;
}

/**
 * @brief 阻塞发送 CAN 消息 (使用消息结构)
 */
int CAN_Transmit(CAN_HandleTypeDef *hcan, CAN_TxMsgTypeDef *txMsg, uint32_t timeout)
{
    CAN_TxHeaderTypeDef txHeader;
    uint32_t txMailbox;

    if (hcan == NULL || txMsg == NULL || txMsg->dlc > 8)
    {
        return -1;
    }

    // 配置发送头
    // 通过 ID 数值范围判断扩展帧 (扩展帧 ID > 0x7FF)
    if (txMsg->id > 0x7FF)
    {
        txHeader.StdId = 0;
        txHeader.ExtId = txMsg->id;  // 直接使用 29 位 ID
        txHeader.IDE = CAN_ID_EXT;
    }
    else
    {
        txHeader.StdId = txMsg->id & 0x7FFU;
        txHeader.ExtId = 0;
        txHeader.IDE = CAN_ID_STD;
    }

    txHeader.RTR = (txMsg->type == CAN_FRAME_REMOTE) ? CAN_RTR_REMOTE : CAN_RTR_DATA;
    txHeader.DLC = txMsg->dlc;
    txHeader.TransmitGlobalTime = DISABLE;

    // 发送
    if (HAL_CAN_AddTxMessage(hcan, &txHeader, txMsg->data, &txMailbox) != HAL_OK)
    {
        return -1;
    }

    // 等待发送完成
    uint32_t startTime = HAL_GetTick();
    uint32_t freeLevel = HAL_CAN_GetTxMailboxesFreeLevel(hcan);
    while ((freeLevel != 3) &&  // 3 个邮箱都空闲表示发送完成
           ((HAL_GetTick() - startTime) < timeout))
    {
        freeLevel = HAL_CAN_GetTxMailboxesFreeLevel(hcan);
    }

    // 检查是否超时
    if (HAL_CAN_GetTxMailboxesFreeLevel(hcan) != 3)
    {
        return -1;
    }

    return 0;
}

/**
 * @brief 非阻塞发送 CAN 消息
 */
int CAN_Transmit_IT(CAN_HandleTypeDef *hcan, CAN_TxMsgTypeDef *txMsg)
{
    CAN_TxHeaderTypeDef txHeader;
    uint32_t txMailbox;

    if (hcan == NULL || txMsg == NULL || txMsg->dlc > 8)
    {
        return -1;
    }

    // 配置发送头
    // 通过 ID 数值范围判断扩展帧 (扩展帧 ID > 0x7FF)
    if (txMsg->id > 0x7FF)
    {
        txHeader.StdId = 0;
        txHeader.ExtId = txMsg->id;  // 直接使用 29 位 ID
        txHeader.IDE = CAN_ID_EXT;
    }
    else
    {
        txHeader.StdId = txMsg->id & 0x7FFU;
        txHeader.ExtId = 0;
        txHeader.IDE = CAN_ID_STD;
    }

    txHeader.RTR = (txMsg->type == CAN_FRAME_REMOTE) ? CAN_RTR_REMOTE : CAN_RTR_DATA;
    txHeader.DLC = txMsg->dlc;
    txHeader.TransmitGlobalTime = DISABLE;

    // 发送 (非阻塞)
    if (HAL_CAN_AddTxMessage(hcan, &txHeader, txMsg->data, &txMailbox) != HAL_OK)
    {
        return -1;
    }

    return 0;
}

/* ==================== 接收函数 ==================== */

/**
 * @brief 轮询接收 CAN 消息
 */
int CAN_Receive(CAN_HandleTypeDef *hcan, CAN_RxMsgTypeDef *rxMsg, uint8_t fifo)
{
    CAN_RxHeaderTypeDef rxHeader;

    if (hcan == NULL || rxMsg == NULL)
    {
        return -1;
    }

    // 检查 FIFO 中是否有消息
    if (HAL_CAN_GetRxFifoFillLevel(hcan, fifo) == 0)
    {
        return -1;  // 无数据
    }

    // 获取消息
    if (HAL_CAN_GetRxMessage(hcan, fifo, &rxHeader, rxMsg->data) != HAL_OK)
    {
        return -1;
    }

    // 填充接收结构
    if (rxHeader.IDE == CAN_ID_EXT)
    {
        // 扩展帧：只保存原始 29 位 ID，不添加扩展帧标志
        rxMsg->id = rxHeader.ExtId;
    }
    else
    {
        rxMsg->id = rxHeader.StdId;
    }
    rxMsg->dlc = rxHeader.DLC;
    rxMsg->fifo = fifo;
    rxMsg->timestamp = HAL_GetTick();

    return 0;
}

/**
 * @brief 启动中断接收模式
 */
int CAN_Receive_IT(CAN_HandleTypeDef *hcan, uint8_t fifo, CAN_RxCallback callback)
{
    if (hcan == NULL || callback == NULL)
    {
        return -1;
    }

    // 保存回调函数
    s_canRxCallback[fifo] = callback;

    // 激活接收中断
    if (fifo == CAN_RX_FIFO0)
    {
        HAL_CAN_ActivateNotification(hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
    }
    else
    {
        HAL_CAN_ActivateNotification(hcan, CAN_IT_RX_FIFO1_MSG_PENDING);
    }

    return 0;
}

/**
 * @brief 停止中断接收
 */
int CAN_Receive_Stop(CAN_HandleTypeDef *hcan, uint8_t fifo)
{
    if (hcan == NULL)
    {
        return -1;
    }

    // 清除回调函数
    s_canRxCallback[fifo] = NULL;

    // 停用接收中断
    if (fifo == CAN_RX_FIFO0)
    {
        HAL_CAN_DeactivateNotification(hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
    }
    else
    {
        HAL_CAN_DeactivateNotification(hcan, CAN_IT_RX_FIFO1_MSG_PENDING);
    }

    return 0;
}

/**
 * @brief 使能 CAN 中断
 */
int CAN_EnableRxNotification(CAN_HandleTypeDef *hcan, uint8_t fifo)
{
    if (hcan == NULL)
    {
        return -1;
    }

    if (fifo == CAN_RX_FIFO0)
    {
        __HAL_CAN_ENABLE_IT(hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
    }
    else
    {
        __HAL_CAN_ENABLE_IT(hcan, CAN_IT_RX_FIFO1_MSG_PENDING);
    }

    return 0;
}

/**
 * @brief 禁用 CAN 中断
 */
int CAN_DisableRxNotification(CAN_HandleTypeDef *hcan, uint8_t fifo)
{
    if (hcan == NULL)
    {
        return -1;
    }

    if (fifo == CAN_RX_FIFO0)
    {
        __HAL_CAN_DISABLE_IT(hcan, CAN_IT_RX_FIFO0_MSG_PENDING);
    }
    else
    {
        __HAL_CAN_DISABLE_IT(hcan, CAN_IT_RX_FIFO1_MSG_PENDING);
    }

    return 0;
}

/* ==================== 辅助函数 ==================== */

/**
 * @brief 检查 CAN 是否处于活动状态
 */
uint8_t CAN_IsReady(CAN_HandleTypeDef *hcan)
{
    if (hcan == NULL)
    {
        return 0;
    }

    return (hcan->State == HAL_CAN_STATE_READY ||
            hcan->State == HAL_CAN_STATE_LISTENING);
}

/**
 * @brief 获取 CAN 错误状态
 */
uint32_t CAN_GetError(CAN_HandleTypeDef *hcan)
{
    if (hcan == NULL)
    {
        return 0xFFFFFFFFU;
    }

    return HAL_CAN_GetError(hcan);
}

/**
 * @brief 清除 CAN 错误标志
 */
int CAN_ClearError(CAN_HandleTypeDef *hcan)
{
    if (hcan == NULL)
    {
        return -1;
    }

    // HAL 的错误清除在操作中自动处理
    // 这里返回状态检查
    return (HAL_CAN_GetError(hcan) == HAL_CAN_ERROR_NONE) ? 0 : -1;
}

/* ==================== HAL 回调函数 (用户需要在 stm32f4xx_it.c 中调用) ==================== */

/**
 * @brief FIFO0 消息挂起回调 (需要在 HAL_CAN_RxFifo0MsgPendingCallback 中调用)
 */
void CAN_RxFifo0Callback(void)
{
    CAN_RxMsgTypeDef rxMsg;
    uint8_t fifo = CAN_RX_FIFO0;

    if (s_canHandle == NULL)
    {
        return;
    }

    // 接收消息
    if (CAN_Receive(s_canHandle, &rxMsg, fifo) == 0)
    {
        // 调用用户回调
        if (s_canRxCallback[fifo] != NULL)
        {
            s_canRxCallback[fifo](&rxMsg);
        }
    }
}

/**
 * @brief FIFO1 消息挂起回调 (需要在 HAL_CAN_RxFifo1MsgPendingCallback 中调用)
 */
void CAN_RxFifo1Callback(void)
{
    CAN_RxMsgTypeDef rxMsg;
    uint8_t fifo = CAN_RX_FIFO1;

    if (s_canHandle == NULL)
    {
        return;
    }

    // 接收消息
    if (CAN_Receive(s_canHandle, &rxMsg, fifo) == 0)
    {
        // 调用用户回调
        if (s_canRxCallback[fifo] != NULL)
        {
            s_canRxCallback[fifo](&rxMsg);
        }
    }
}

/* ==================== 快捷过滤器配置函数 ==================== */

/**
 * @brief 配置标准帧过滤器 (掩码模式, 接收所有)
 */
int CAN_FilterConfigMaskAll(CAN_HandleTypeDef *hcan, uint32_t filterBank, uint32_t fifo)
{
    CAN_FilterConfTypeDef filter;

    filter.filterIdHigh = 0x0000;
    filter.filterIdLow = 0x0000;
    filter.maskIdHigh = 0x0000;
    filter.maskIdLow = 0x0000;
    filter.fifoAssignment = fifo;
    filter.bank = filterBank;
    filter.mode = CAN_FILTERMODE_IDMASK;
    filter.scale = CAN_FILTERSCALE_32BIT;
    filter.activation = ENABLE;

    return CAN_FilterConfig(hcan, &filter);
}

/**
 * @brief 配置标准帧过滤器 (掩码模式, 接收指定 ID)
 */
int CAN_FilterConfigStdId(CAN_HandleTypeDef *hcan, uint32_t filterBank, uint16_t id, uint16_t mask, uint32_t fifo)
{
    CAN_FilterConfTypeDef filter;

    // STM32F4 的过滤器配置比较特殊
    // 标准帧: IdHigh = ID<<5, MaskHigh = Mask<<5
    filter.filterIdHigh = (id << 5);
    filter.filterIdLow = 0x0000;
    filter.maskIdHigh = (mask << 5);
    filter.maskIdLow = 0x0000;
    filter.fifoAssignment = fifo;
    filter.bank = filterBank;
    filter.mode = CAN_FILTERMODE_IDMASK;
    filter.scale = CAN_FILTERSCALE_16BIT;
    filter.activation = ENABLE;

    return CAN_FilterConfig(hcan, &filter);
}

/**
 * @brief 配置扩展帧过滤器 (掩码模式)
 */
int CAN_FilterConfigExtId(CAN_HandleTypeDef *hcan, uint32_t filterBank, uint32_t id, uint32_t mask, uint32_t fifo)
{
    CAN_FilterConfTypeDef filter;

    // 扩展帧 ID 需要分成高 16 位和低 16 位
    // 注意: STM32F4 的过滤器布局比较复杂
    filter.filterIdHigh = (id >> 13) & 0xFFFF;
    filter.filterIdLow = ((id & 0x1FFF) << 3) | 0x0004;  // IDE=1 (扩展帧)
    filter.maskIdHigh = (mask >> 13) & 0xFFFF;
    filter.maskIdLow = ((mask & 0x1FFF) << 3) | 0x0004;
    filter.fifoAssignment = fifo;
    filter.bank = filterBank;
    filter.mode = CAN_FILTERMODE_IDMASK;
    filter.scale = CAN_FILTERSCALE_32BIT;
    filter.activation = ENABLE;

    return CAN_FilterConfig(hcan, &filter);
}
