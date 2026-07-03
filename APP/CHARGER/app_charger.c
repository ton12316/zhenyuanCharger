#include "app_charger.h"
#include <stdio.h>
#include <string.h>

/* ==================== 内部变量 ==================== */

static CAN_HandleTypeDef *s_chargerCan = NULL;
static Charger_Status s_chargerStatus = {0};
static uint32_t s_lastQueryTime = 0;
static uint8_t s_autoPrintEnable = 1;  // 自动打印开关
static uint8_t s_periodicQueryEnabled = 0;  // 周期性查询使能标志
static uint8_t s_currentPriority[4] = {1, 2, 3, 4};  // 当前优先级（4路）

/* 回调函数指针 */
static void (*s_broadcastCallback)(void) = NULL;
static void (*s_queryCompleteCallback)(void) = NULL;
static uint8_t s_pendingBroadcastCount = 0;  // 待接收的广播帧计数
static uint8_t s_pendingQueryCount = 0;      // 待接收的查询帧计数（0x0870 + 0x80 + 0x81）

/* ==================== 辅助函数 ==================== */

/**
 * @brief 地址转索引 (0x80->0, 0x81->1, 0x82->2, 0x83->3)
 */
static uint8_t Charger_AddrToIndex(uint8_t addr)
{
    if (addr < CHARGER_CH_ADDR_MIN || addr > CHARGER_CH_ADDR_MAX)
    {
        return 0xFF;  // 无效地址
    }
    return addr - CHARGER_CH_ADDR_MIN;
}

/**
 * @brief 构建 CAN ID
 * @param cmd       命令码 (如 0x0850)
 * @param src_addr  源地址
 * @param dst_addr  目的地址
 * @return 完整的 29 位 CAN ID
 */
static uint32_t Charger_BuildCanId(uint16_t cmd, uint8_t src_addr, uint8_t dst_addr)
{
    return ((uint32_t)cmd << 16) | ((uint32_t)src_addr << 8) | (uint32_t)dst_addr;
}

/**
 * @brief 解析 CAN ID 获取命令码
 * 注意：命令码高字节的低4位是特殊标志，需要忽略
 */
static uint16_t Charger_GetCmdFromId(uint32_t can_id)
{
    uint16_t cmd_high = (can_id >> 24) & 0x0F;   // 高字节只取低4位
    uint16_t cmd_low = (can_id >> 16) & 0xFF;    // 低字节
    return (cmd_high << 8) | cmd_low;            // 直接组合，不交换
}

/**
 * @brief 解析 CAN ID 获取源地址
 */
static uint8_t Charger_GetSrcAddrFromId(uint32_t can_id)
{
    return (can_id >> 8) & 0xFF;
}

/* ==================== API 函数 ==================== */

/**
 * @brief 初始化充电器模块
 */
int Charger_Init(CAN_HandleTypeDef *hcan)
{
    if (hcan == NULL)
    {
        return -1;
    }

    s_chargerCan = hcan;

    // 初始化状态
    memset(&s_chargerStatus, 0, sizeof(Charger_Status));

    // 初始化各通道地址
    for (uint8_t i = 0; i < CHARGER_CHANNEL_NUM; i++)
    {
        s_chargerStatus.channels[i].addr = CHARGER_CH_ADDR_MIN + i;
        s_chargerStatus.channels[i].channel = i + 1;
    }

    // 等待 CAN 稳定
    HAL_Delay(100);

    return 0;
}

/**
 * @brief 设置充电通道输出电压、电流和开关
 */
int Charger_SetOutput(uint8_t ch_addr, float voltage, float current, uint8_t on_off)
{
    if (s_chargerCan == NULL || ch_addr < CHARGER_CH_ADDR_MIN || ch_addr > CHARGER_CH_ADDR_MAX)
    {
        return -1;
    }

    CAN_TxMsgTypeDef txMsg;
    uint16_t volt_int = (uint16_t)(voltage / CHARGER_VOLTAGE_SCALE);
    uint16_t curr_int = (uint16_t)(current / CHARGER_CURRENT_SCALE);
    uint8_t ch_index = Charger_AddrToIndex(ch_addr);

    // 构建 CAN ID: 0x0850xxxx (扩展帧)
    txMsg.id = Charger_BuildCanId(CHARGER_CMD_SET_OUTPUT, CHARGER_MONITOR_ADDR, ch_addr) | 0x80000000U;  // 设置扩展帧标志
    txMsg.type = CAN_FRAME_DATA;
    txMsg.dlc = 5;  // 数据长度 5 字节

    // 数据格式: [开关, 电压H, 电压L, 电流H, 电流L]
    // off时: 开关=0x02, 电压电流=0
    // on时:  开关=0x01, 使用设定值
    if (on_off == CHARGER_STATE_OFF) {
        // 关机: 0x02 00 00 00 00
        txMsg.data[0] = CHARGER_STATE_OFF;
        txMsg.data[1] = 0x00;
        txMsg.data[2] = 0x00;
        txMsg.data[3] = 0x00;
        txMsg.data[4] = 0x00;
    } else {
        // 开机: 0x01 + 电压电流值
        txMsg.data[0] = CHARGER_STATE_ON;
        txMsg.data[1] = (volt_int >> 8) & 0xFF;
        txMsg.data[2] = volt_int & 0xFF;
        txMsg.data[3] = (curr_int >> 8) & 0xFF;
        txMsg.data[4] = curr_int & 0xFF;
    }

    if (CAN_Transmit(s_chargerCan, &txMsg, 100) == 0)
    {
        // 更新本地状态
        s_chargerStatus.channels[ch_index].voltage_set = voltage;
        s_chargerStatus.channels[ch_index].current_set = current;
        s_chargerStatus.channels[ch_index].state = on_off;
        return 0;
    }

    return -1;
}

/**
 * @brief 设置功率分配优先级
 */
int Charger_SetPriority(const uint8_t *priority)
{
    if (s_chargerCan == NULL || priority == NULL)
    {
        return -1;
    }

    CAN_TxMsgTypeDef txMsg;

    // 构建 CAN ID: 0x0860xxxx (扩展帧)
    txMsg.id = Charger_BuildCanId(CHARGER_CMD_SET_PRIORITY, CHARGER_MONITOR_ADDR, CHARGER_CH_ADDR_MIN) | 0x80000000U;
    txMsg.type = CAN_FRAME_DATA;
    txMsg.dlc = 4;  // 只发 4 字节优先级

    // 数据格式: [ch1优先级, ch2优先级, ch3优先级, ch4优先级]
    for (uint8_t i = 0; i < 4; i++)
    {
        txMsg.data[i] = priority[i];
    }

    // 保存优先级值
    memcpy(s_currentPriority, priority, 4);

    return CAN_Transmit(s_chargerCan, &txMsg, 100);
}

/**
 * @brief 查询模块整机状态
 */
int Charger_QueryModuleStatus(void)
{
    if (s_chargerCan == NULL)
    {
        return -1;
    }

    CAN_TxMsgTypeDef txMsg;

    // 构建 CAN ID: 0x0870xxxx (扩展帧)
    txMsg.id = Charger_BuildCanId(CHARGER_CMD_QUERY_MODULE, CHARGER_MONITOR_ADDR, CHARGER_CH_ADDR_MIN) | 0x80000000U;
    txMsg.type = CAN_FRAME_DATA;
    txMsg.dlc = 5;
    memset(txMsg.data, 0, 5);

    return CAN_Transmit(s_chargerCan, &txMsg, 100);
}

/**
 * @brief 查询指定通道内部状态
 */
int Charger_QueryChannelStatus(uint8_t ch_addr)
{
    if (s_chargerCan == NULL || ch_addr < CHARGER_CH_ADDR_MIN || ch_addr > CHARGER_CH_ADDR_MAX)
    {
        return -1;
    }

    CAN_TxMsgTypeDef txMsg;

    // 构建 CAN ID: 0x0880xxxx (扩展帧)
    txMsg.id = Charger_BuildCanId(CHARGER_CMD_QUERY_CHANNEL, CHARGER_MONITOR_ADDR, ch_addr) | 0x80000000U;
    txMsg.type = CAN_FRAME_DATA;
    txMsg.dlc = 5;
    memset(txMsg.data, 0, 5);

    return CAN_Transmit(s_chargerCan, &txMsg, 100);
}

/**
 * @brief 获取指定通道状态
 */
int Charger_GetChannelStatus(uint8_t ch_addr, Charger_ChannelStatus *status)
{
    if (status == NULL || ch_addr < CHARGER_CH_ADDR_MIN || ch_addr > CHARGER_CH_ADDR_MAX)
    {
        return -1;
    }

    uint8_t idx = Charger_AddrToIndex(ch_addr);
    memcpy(status, &s_chargerStatus.channels[idx], sizeof(Charger_ChannelStatus));
    return 0;
}

/**
 * @brief 获取模块整机状态
 */
int Charger_GetModuleStatus(Charger_ModuleStatus *status)
{
    if (status == NULL)
    {
        return -1;
    }

    memcpy(status, &s_chargerStatus.module, sizeof(Charger_ModuleStatus));
    return 0;
}

/**
 * @brief 检查指定通道通讯是否超时
 */
uint8_t Charger_IsChannelTimeout(uint8_t ch_addr)
{
    if (ch_addr < CHARGER_CH_ADDR_MIN || ch_addr > CHARGER_CH_ADDR_MAX)
    {
        return 1;
    }

    uint8_t idx = Charger_AddrToIndex(ch_addr);
    if (s_chargerStatus.channels[idx].last_rx_time == 0)
    {
        return 1;  // 从未收到过数据
    }

    return (HAL_GetTick() - s_chargerStatus.channels[idx].last_rx_time) > CHARGER_COMM_TIMEOUT;
}

/**
 * @brief 解析设置输出响应 (0x0850)
 * 数据格式: [电压H, 电压L, 电流H, 电流L, 状态H, 状态L, 功率限流H, 功率限流L]
 */
static void Charger_ParseSetOutputResp(uint8_t src_addr, const uint8_t *data, uint8_t dlc)
{
    if (dlc < 8) return;

    uint8_t idx = Charger_AddrToIndex(src_addr);
    if (idx >= CHARGER_CHANNEL_NUM) return;

    // 只处理 0x80 和 0x81
    if (src_addr != 0x80 && src_addr != 0x81) return;

    // 数据格式: [电压H, 电压L, 电流H, 电流L, 状态H, 状态L, 功率限流H, 功率限流L]
    // 电压: 0.1V/unit, 电流: 0.01A/unit
    uint16_t voltage = (data[0] << 8) | data[1];
    uint16_t current = (data[2] << 8) | data[3];
    uint16_t power_limit = (data[6] << 8) | data[7];

    s_chargerStatus.channels[idx].voltage_out = voltage * CHARGER_VOLTAGE_SCALE;
    s_chargerStatus.channels[idx].current_out = current * CHARGER_CURRENT_SCALE;
    s_chargerStatus.channels[idx].power_limit = power_limit * CHARGER_CURRENT_SCALE;
    s_chargerStatus.channels[idx].status = data[4];  // 状态字节（低字节）
    s_chargerStatus.channels[idx].fault = data[5];   // 告警字节
    s_chargerStatus.channels[idx].last_rx_time = HAL_GetTick();
    s_chargerStatus.channels[idx].online = 1;

    // 自动打印状态更新
    if (s_autoPrintEnable)
    {
        printf("[RX] Ch 0x%02X Status Updated\r\n", src_addr);
        Charger_PrintChannelStatus(src_addr);
    }

    // 追踪广播响应计数（等待0x80和0x81都响应）
    s_pendingBroadcastCount |= (1 << idx);
    if (s_pendingBroadcastCount == 0x03)  // 0x80和0x81都响应
    {
        s_pendingBroadcastCount = 0;  // 重置计数
        if (s_broadcastCallback != NULL)
        {
            s_broadcastCallback();  // 触发广播回调
        }
    }
}

/**
 * @brief 解析设置优先级响应 (0x0860)
 */
static void Charger_ParseSetPriorityResp(const uint8_t *data, uint8_t dlc)
{
    if (dlc < CHARGER_CHANNEL_NUM) return;

    // 优先级不需要特殊处理，发送时已保存
    // 这里可以验证回复是否正确
}

/**
 * @brief 解析模块整机状态响应 (0x0870)
 * 数据格式: [环境温度-40, PFC温度-40, 电网电压H, 电网电压L, LLC电压(单字节), 故障L, 故障H, 状态]
 */
static void Charger_ParseModuleStatusResp(const uint8_t *data, uint8_t dlc)
{
    if (dlc < 8) return;

    // 温度: 减去 40 度偏置
    s_chargerStatus.module.temperature = data[0] - 40;

    // 电网电压: uint16_t, scale 0.1
    uint16_t grid_volt = (data[2] << 8) | data[3];
    s_chargerStatus.module.grid_voltage = grid_volt * CHARGER_GRID_VOLT_SCALE;

    // LLC电压: 单字节，直接就是电压值
    s_chargerStatus.module.llc_voltage = data[4];

    // 故障和状态标志位
    s_chargerStatus.module.fault = (data[6] << 8) | data[5];  // 小端序
    s_chargerStatus.module.status = data[7];

    // 自动打印模块状态
    if (s_autoPrintEnable)
    {
        printf("[RX] Module Status Updated\r\n");
        Charger_PrintModuleStatus();
    }

    // 标记收到0x0870响应，触发查询完成回调（立即发送STATE）
    s_pendingQueryCount |= 0x01;
    if (s_queryCompleteCallback != NULL)
    {
        s_queryCompleteCallback();  // 触发查询完成回调
    }
}

/**
 * @brief 解析单路状态响应 (0x0880)
 * 数据格式: [命令电压H, 命令电压L, 输出电容电压H, 输出电容电压L, 命令电流H, 命令电流L, LLC开关机, 保留]
 */
static void Charger_ParseChannelStatusResp(uint8_t src_addr, const uint8_t *data, uint8_t dlc)
{
    if (dlc < 8) return;

    uint8_t idx = Charger_AddrToIndex(src_addr);
    if (idx >= CHARGER_CHANNEL_NUM) return;

    // 只处理 0x80 和 0x81
    if (src_addr != 0x80 && src_addr != 0x81) return;

    // 数据格式: [命令电压H, 命令电压L, 输出电容电压H, 输出电容电压L, 命令电流H, 命令电流L, LLC开关机, 保留]
    // 电压: 0.1V/unit, 电流: 0.01A/unit
    uint16_t cmd_voltage = (data[0] << 8) | data[1];
    uint16_t out_voltage = (data[2] << 8) | data[3];
    uint16_t cmd_current = (data[4] << 8) | data[5];

    s_chargerStatus.channels[idx].voltage_set = cmd_voltage * CHARGER_VOLTAGE_SCALE;
    s_chargerStatus.channels[idx].current_set = cmd_current * CHARGER_CURRENT_SCALE;
    s_chargerStatus.channels[idx].voltage_out = out_voltage * CHARGER_VOLTAGE_SCALE;
    s_chargerStatus.channels[idx].status = data[6];  // LLC开关机状态
    s_chargerStatus.channels[idx].last_rx_time = HAL_GetTick();
    s_chargerStatus.channels[idx].online = 1;

    // 自动打印通道状态
    if (s_autoPrintEnable)
    {
        printf("[RX] Ch 0x%02X Query Response\r\n", src_addr);
        Charger_PrintChannelStatus(src_addr);
    }

    // 追踪查询响应计数（等待0x0870 + 0x80 + 0x81都响应）
    // 0x80设置bit 1, 0x81设置bit 2
    s_pendingQueryCount |= (1 << (idx + 1));
    if (s_pendingQueryCount == 0x07)  // 0x0870 + 0x80 + 0x81都响应
    {
        s_pendingQueryCount = 0;  // 重置计数
        if (s_queryCompleteCallback != NULL)
        {
            s_queryCompleteCallback();  // 触发查询完成回调
        }
    }
}

/**
 * @brief 处理接收到的 CAN 消息
 */
void Charger_ProcessRx(CAN_RxMsgTypeDef *rxMsg)
{
    if (rxMsg == NULL || rxMsg->dlc < 5)
    {
        return;
    }

    // 调试：打印 ID 解析
    uint16_t cmd_high = (rxMsg->id >> 24) & 0x0F;
    uint16_t cmd_low = (rxMsg->id >> 16) & 0xFF;
    uint16_t cmd = (cmd_high << 8) | cmd_low;
    uint8_t src = (rxMsg->id >> 8) & 0xFF;
    uint8_t dst = rxMsg->id & 0xFF;
    printf("[DEBUG] ID=0x%08lX -> cmd=0x%04X, src=0x%02X, dst=0x%02X\r\n",
           (unsigned long)rxMsg->id, cmd, src, dst);

    // 获取源地址（来自哪个通道）
    uint8_t src_addr = Charger_GetSrcAddrFromId(rxMsg->id);

    switch (cmd)
    {
        case CHARGER_CMD_SET_OUTPUT:
            Charger_ParseSetOutputResp(src_addr, rxMsg->data, rxMsg->dlc);
            break;

        case CHARGER_CMD_SET_PRIORITY:
            Charger_ParseSetPriorityResp(rxMsg->data, rxMsg->dlc);
            break;

        case CHARGER_CMD_QUERY_MODULE:
            Charger_ParseModuleStatusResp(rxMsg->data, rxMsg->dlc);
            break;

        case CHARGER_CMD_QUERY_CHANNEL:
            Charger_ParseChannelStatusResp(src_addr, rxMsg->data, rxMsg->dlc);
            break;

        default:
            break;
    }
}

/**
 * @brief 充电器周期任务
 */
void Charger_Task(void)
{
    uint32_t now = HAL_GetTick();

    // 只有在周期性查询使能时才进行定时查询
    if (s_periodicQueryEnabled)
    {
        // 每 10 秒查询一次模块状态
        if (now - s_lastQueryTime >= 10000)
        {
            s_lastQueryTime = now;

            // 重置查询计数器
            s_pendingQueryCount = 0;

            // 查询模块整机状态
            Charger_QueryModuleStatus();

            // 查询所有使用的通道状态 (0x80, 0x81)
            Charger_QueryChannelStatus(0x80);
            Charger_QueryChannelStatus(0x81);
        }
    }

    // 检测各通道通讯超时
    for (uint8_t i = 0; i < CHARGER_CHANNEL_NUM; i++)
    {
        if (Charger_IsChannelTimeout(CHARGER_CH_ADDR_MIN + i))
        {
            s_chargerStatus.channels[i].online = 0;
        }
    }
}

/* ==================== 打印函数 ==================== */

/**
 * @brief 打印指定通道状态
 */
void Charger_PrintChannelStatus(uint8_t ch_addr)
{
    uint8_t idx = Charger_AddrToIndex(ch_addr);
    if (idx >= CHARGER_CHANNEL_NUM)
    {
        printf("Charger 0x%02X: Invalid address\r\n", ch_addr);
        return;
    }

    Charger_ChannelStatus *ch = &s_chargerStatus.channels[idx];

    // 转换为整数值用于打印 (scale 0.1)
    int16_t v_set = (int16_t)(ch->voltage_set * 10);
    int16_t c_set = (int16_t)(ch->current_set * 10);
    int16_t v_out = (int16_t)(ch->voltage_out * 10);
    int16_t c_out = (int16_t)(ch->current_out * 10);
    int16_t p_lim = (int16_t)(ch->power_limit * 10);

    printf("========== Ch 0x%02X ==========\r\n", ch_addr);
    printf("输出: %s\r\n", ch->state ? "开机" : "关机");
    printf("设定电压: %d.%d V\r\n", v_set / 10, v_set % 10);
    printf("设定电流: %d.%d A\r\n", c_set / 10, c_set % 10);
    printf("输出电压: %d.%d V\r\n", v_out / 10, v_out % 10);
    printf("输出电流: %d.%d A\r\n", c_out / 10, c_out % 10);
    printf("功率限流: %d.%d A\r\n", p_lim / 10, p_lim % 10);
    printf("状态字节: 0x%02X\r\n", ch->status);
    printf("故障字节: 0x%02X\r\n", ch->fault);
    printf("==========================\r\n");
}

/**
 * @brief 打印模块整机状态
 */
void Charger_PrintModuleStatus(void)
{
    // 转换为整数值用于打印
    // 温度 scale 0.5, 电压 scale 0.1
    int16_t temp = (int16_t)(s_chargerStatus.module.temperature * 2);  // 0.5 = 1/2
    int16_t grid_v = (int16_t)(s_chargerStatus.module.grid_voltage * 10);
    int16_t llc_v = (int16_t)(s_chargerStatus.module.llc_voltage * 10);

    printf("========== Module Status ==========\r\n");
    printf("温度: %d.%d C\r\n", temp / 2, (temp % 2) * 5);
    printf("电网电压: %d.%d V\r\n", grid_v / 10, grid_v % 10);
    printf("LLC电压: %d.%d V\r\n", llc_v / 10, llc_v % 10);
    printf("状态字节: 0x%02X\r\n", s_chargerStatus.module.status);
    printf("故障字节: 0x%02X\r\n", s_chargerStatus.module.fault);
    printf("==================================\r\n");
}

/**
 * @brief 打印所有通道状态
 */
void Charger_PrintAllStatus(void)
{
    // 打印模块状态
    Charger_PrintModuleStatus();

    // 打印各通道状态
    for (uint8_t i = 0; i < 2; i++)  // 只打印使用的 0x80, 0x81
    {
        Charger_PrintChannelStatus(CHARGER_CH_ADDR_MIN + i);
    }
}

/**
 * @brief 设置自动打印开关
 */
void Charger_SetAutoPrint(uint8_t enable)
{
    s_autoPrintEnable = enable;
    printf("Charger Auto Print: %s\r\n", enable ? "ON" : "OFF");
}

/**
 * @brief 关闭指定通道输出
 */
int Charger_CloseChannel(uint8_t ch_addr)
{
    if (ch_addr < CHARGER_CH_ADDR_MIN || ch_addr > CHARGER_CH_ADDR_MAX)
    {
        return -1;
    }

    // 发送关机命令，电压电流设为0
    return Charger_SetOutput(ch_addr, 0.0f, 0.0f, CHARGER_STATE_OFF);
}

/**
 * @brief 关闭所有充电通道输出
 */
int Charger_CloseAll(void)
{
    int ret = 0;

    // 关闭所有使用的通道 (0x80, 0x81)
    for (uint8_t i = 0; i < 2; i++)
    {
        if (Charger_CloseChannel(CHARGER_CH_ADDR_MIN + i) != 0)
        {
            ret = -1;
        }
    }

    return ret;
}

/**
 * @brief 使能周期性查询（10秒上报）
 */
void Charger_EnablePeriodicQuery(void)
{
    s_periodicQueryEnabled = 1;
    s_lastQueryTime = HAL_GetTick();  // 重置计时器
    printf("[Charger] Periodic query ENABLED\r\n");
}

/**
 * @brief 禁能周期性查询
 */
void Charger_DisablePeriodicQuery(void)
{
    s_periodicQueryEnabled = 0;
    printf("[Charger] Periodic query DISABLED\r\n");
}

/**
 * @brief 获取当前设置的优先级
 * @param priority 输出缓冲区，至少5字节
 * @retval 0: 成功, -1: 失败
 */
int Charger_GetPriority(uint8_t *priority)
{
    if (priority == NULL)
    {
        return -1;
    }

    // 复制当前优先级值（4路）
    memcpy(priority, s_currentPriority, 4);

    // 第5个字节填充默认值（保持与5元素数组的兼容性）
    priority[4] = 5;

    return 0;
}

/**
 * @brief 注册广播帧回调
 * @param callback 回调函数指针
 */
void Charger_RegisterBroadcastCallback(void (*callback)(void))
{
    s_broadcastCallback = callback;
    printf("[Charger] Broadcast callback registered\r\n");
}

/**
 * @brief 注册查询完成回调
 * @param callback 回调函数指针
 */
void Charger_RegisterQueryCompleteCallback(void (*callback)(void))
{
    s_queryCompleteCallback = callback;
    printf("[Charger] Query complete callback registered\r\n");
}
