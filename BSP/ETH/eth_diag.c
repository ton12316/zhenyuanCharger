/**
 * @file eth_diag.c
 * @brief Console diagnostics: PHY ID, link, HAL gState, netif/IP (ASCII only)
 */

#include "eth_diag.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "main.h"
#include "lwip.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "stm32f4xx_hal_eth.h"

#include "lan8742.h"

#if (ETH_DIAG_PRINT_PORT == 1)
#include "usbd_cdc_if.h"
#endif

extern ETH_HandleTypeDef heth;
extern struct netif gnetif;

#ifndef ETH_DIAG_PRINTF_BUF_SIZE
#define ETH_DIAG_PRINTF_BUF_SIZE 256
#endif

static void eth_diag_write(const char *s, size_t len)
{
#if (ETH_DIAG_PRINT_PORT == 1)
  /* USB CDC: best-effort, may drop when BUSY */
  (void)CDC_Transmit_FS((uint8_t *)s, (uint16_t)len);
#else
  /* UART/printf: assume printf is retargeted */
  (void)fwrite(s, 1, len, stdout);
#endif
}

static void eth_diag_printf(const char *fmt, ...)
{
  char buf[ETH_DIAG_PRINTF_BUF_SIZE];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);

  if (n <= 0)
  {
    return;
  }
  size_t len = (size_t)n;
  if (len >= sizeof(buf))
  {
    len = sizeof(buf) - 1U;
  }
  eth_diag_write(buf, len);
}

static uint32_t eth_diag_read_phy_u16(uint32_t reg)
{
  uint32_t val = 0;
  (void)HAL_ETH_ReadPHYRegister(&heth, LAN8742A_PHY_ADDRESS, reg, &val);
  return (val & 0xFFFFU);
}

void eth_diag_print_phy_id_once(void)
{
  uint32_t id2 = eth_diag_read_phy_u16(LAN8742_PHYI1R);
  uint32_t id3 = eth_diag_read_phy_u16(LAN8742_PHYI2R);
  uint32_t id32 = ((id2 & 0xFFFFU) << 16) | (id3 & 0xFFFFU);

  eth_diag_printf("[ETH] PHY ID reg2=0x%04lX reg3=0x%04lX combined=0x%08lX\r\n",
                  (unsigned long)(id2 & 0xFFFFU),
                  (unsigned long)(id3 & 0xFFFFU),
                  (unsigned long)id32);
}

void eth_diag_print_periodic(void)
{
  uint32_t bsr = eth_diag_read_phy_u16(LAN8742_BSR);
  int phy_link = (bsr & LAN8742_BSR_LINK_STATUS) ? 1 : 0;

  eth_diag_printf("[ETH] BSR=0x%04lX phy_link=%d gState=0x%lX up=%d lnk=%d ip=%s\r\n",
                  (unsigned long)(bsr & 0xFFFFU),
                  phy_link,
                  (unsigned long)heth.gState,
                  netif_is_up(&gnetif) ? 1 : 0,
                  netif_is_link_up(&gnetif) ? 1 : 0,
                  ip4addr_ntoa(netif_ip4_addr(&gnetif)));
}

