/**
 * @file bsp_uart.h
 * @brief UART BSP层 - 提供线程安全的UART输出
 */

#ifndef __BSP_UART_H
#define __BSP_UART_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/**
 * @brief 初始化UART BSP层
 * @note  必须在使用print保护功能前调用
 */
void BSP_UART_Init(void);

/**
 * @brief 线程安全的printf输出
 * @param fmt  格式化字符串
 * @note     内部使用互斥保护，防止输出交错
 */
int BSP_UART_Printf(const char *fmt, ...);

/**
 * @brief 锁定UART输出
 * @note  用于保护多行输出的原子性
 */
void BSP_UART_Lock(void);

/**
 * @brief 解锁UART输出
 */
void BSP_UART_Unlock(void);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_UART_H */