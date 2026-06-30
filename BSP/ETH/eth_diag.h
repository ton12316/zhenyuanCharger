/**
 * @file eth_diag.h
 * @brief Ethernet / lwIP diagnostic prints (ASCII)
 *
 * 打印输出宏分支：
 * - 0：串口/printf（依赖工程已有 printf 重定向）
 * - 1：USB CDC（CDC_Transmit_FS）
 */
#ifndef ETH_DIAG_H
#define ETH_DIAG_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 0 = 串口/printf
 * 1 = USB CDC
 */
#ifndef ETH_DIAG_PRINT_PORT
#define ETH_DIAG_PRINT_PORT 1
#endif

/**
 * @brief 上电一次性打印 PHY ID（寄存器 2/3）
 */
void eth_diag_print_phy_id_once(void);

/**
 * @brief 周期打印 PHY BSR、链路、HAL gState、netif 状态、IPv4 地址
 */
void eth_diag_print_periodic(void);

#ifdef __cplusplus
}
#endif

#endif /* ETH_DIAG_H */
