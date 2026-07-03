/**
 * @file bsp_uart.c
 * @brief UART BSP层实现 - 提供线程安全的UART输出
 */

#include "bsp_uart.h"
#include "usart.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ==================== 内部变量 ==================== */

static volatile uint8_t s_uartLock = 0;  // UART输出锁标志
static char s_printfBuf[256];            // printf缓冲区

/* ==================== 内部函数 ==================== */

/**
 * @brief 尝试获取UART锁
 * @retval 1=成功, 0=失败（锁已被占用）
 */
static uint8_t uart_try_lock(void)
{
    // 禁用中断以实现原子操作
    __disable_irq();
    if (s_uartLock == 0)
    {
        s_uartLock = 1;
        __enable_irq();
        return 1;
    }
    __enable_irq();
    return 0;
}

/**
 * @brief 释放UART锁
 */
static void uart_unlock(void)
{
    s_uartLock = 0;
}

/* ==================== 公共函数实现 ==================== */

/**
 * @brief 初始化UART BSP层
 */
void BSP_UART_Init(void)
{
    s_uartLock = 0;
    memset(s_printfBuf, 0, sizeof(s_printfBuf));
}

/**
 * @brief 线程安全的printf输出
 */
int BSP_UART_Printf(const char *fmt, ...)
{
    // 等待获取锁
    while (uart_try_lock() == 0)
    {
        // 短暂延时后重试
        for (volatile uint32_t i = 0; i < 100; i++)
        {
            __NOP();
        }
    }

    va_list args;
    va_start(args, fmt);

    // 格式化到缓冲区
    int len = vsnprintf(s_printfBuf, sizeof(s_printfBuf), fmt, args);

    va_end(args);

    // 输出到UART（使用HAL的阻塞传输，此时已有锁保护）
    if (len > 0)
    {
        HAL_UART_Transmit(&huart1, (uint8_t *)s_printfBuf, len, HAL_MAX_DELAY);
    }

    // 释放锁
    uart_unlock();

    return len;
}

/**
 * @brief 锁定UART输出
 * @note  用于保护多行输出的原子性
 */
void BSP_UART_Lock(void)
{
    // 等待获取锁
    while (uart_try_lock() == 0)
    {
        for (volatile uint32_t i = 0; i < 100; i++)
        {
            __NOP();
        }
    }
}

/**
 * @brief 解锁UART输出
 */
void BSP_UART_Unlock(void)
{
    uart_unlock();
}