/**
  ******************************************************************************
  * @file    LwIP/LwIP_HTTP_Server_Raw/Src/ethernetif.c
  * @author  MCD Application Team
  * @brief   This file implements Ethernet network interface drivers for lwIP
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2017 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "stm32h7xx_hal.h"
#include "main.h"
#include "lwip/opt.h"
#include "lwip/timeouts.h"
#include "lwip/netif.h"
#include "netif/etharp.h"
#include "lwip/netifapi.h"
#include "lwip/dhcp.h"   /* v38: zbyvajici pronajem pro SIT > DIAGNOSTIKA */
#include "ethernetif.h"
#include "eth.h"      /* heth — ETH handle vlastni generovany eth.c */
#include "lan8742.h"
#include "../../../CM7/Core/Inc/ipc_shared.h"   /* v35: blok `eth` (diagnostika PHY) */
#include <string.h>

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Network interface name */
#define IFNAME0 's'
#define IFNAME1 't'

#define ETH_DMA_TRANSMIT_TIMEOUT                (20U)

/* ⚠️ MUSI se rovnat `heth.Init.RxBuffLen` z generovaneho eth.c (1536), jinak by DMA
 * psala do mensiho bufferu, nez si mysli -> preteceni pameti. */
#define ETH_RX_BUFFER_SIZE            1536U
/* Musi byt mezi ETH_RX_DESC_CNT (4) a 2x tolik. 8 x ~1568 B = ~12,3 kB v SRAM3. */
#define ETH_RX_BUFFER_CNT             8U
#define ETH_TX_BUFFER_MAX             ((ETH_TX_DESC_CNT) * 2U)

/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/*
@Note: This interface is implemented to operate in zero-copy mode only:
        - Rx Buffers will be allocated from LwIP stack Rx memory pool,
          then passed to ETH HAL driver.
        - Tx Buffers will be allocated from LwIP stack memory heap,
          then passed to ETH HAL driver.

@Notes:
  1.a. ETH DMA Rx descriptors must be contiguous, the default count is 4,
       to customize it please redefine ETH_RX_DESC_CNT in ETH GUI (Rx Descriptor Length)
       so that updated value will be generated in stm32xxxx_hal_conf.h
  1.b. ETH DMA Tx descriptors must be contiguous, the default count is 4,
       to customize it please redefine ETH_TX_DESC_CNT in ETH GUI (Tx Descriptor Length)
       so that updated value will be generated in stm32xxxx_hal_conf.h

  2.a. Rx Buffers number must be between ETH_RX_DESC_CNT and 2*ETH_RX_DESC_CNT
  2.b. Rx Buffers must have the same size: ETH_RX_BUFFER_SIZE, this value must
       passed to ETH DMA in the init field (heth.Init.RxBuffLen)
  2.c  The RX Ruffers addresses and sizes must be properly defined to be aligned
       to L1-CACHE line size (32 bytes).
*/

/* Data Type Definitions */
typedef enum
{
  RX_ALLOC_OK       = 0x00,
  RX_ALLOC_ERROR    = 0x01
} RxAllocStatusTypeDef;

typedef struct
{
  struct pbuf_custom pbuf_custom;
  uint8_t buff[(ETH_RX_BUFFER_SIZE + 31) & ~31] __ALIGNED(32);
} RxBuff_t;

/* ⚠️ DMARxDscrTab/DMATxDscrTab ZDE NEDEKLARUJEME — vlastni je generovany `eth.c`
 * a linker je umistuje do `.eth_dma` @0x30040000. Dve definice by kolidovaly. */

/* Memory Pool Declaration */
LWIP_MEMPOOL_DECLARE(RX_POOL, ETH_RX_BUFFER_CNT, sizeof(RxBuff_t), "Zero-copy RX PBUF pool");

#if defined ( __ICCARM__ ) /*!< IAR Compiler */
#pragma location = 0x30000100
extern u8_t memp_memory_RX_POOL_base[];

#elif defined ( __CC_ARM )  /* MDK ARM Compiler */
__attribute__((section(".Rx_PoolSection"))) extern u8_t memp_memory_RX_POOL_base[];

#elif defined ( __ARMCC_VERSION ) /* ARM 6 Compiler */
__attribute__((section(".Rx_PoolSection"))) u8_t memp_memory_RX_POOL_base[];

#elif defined ( __GNUC__ ) /* GNU Compiler */
__attribute__((section(".Rx_PoolSection"))) extern u8_t memp_memory_RX_POOL_base[];

#endif

/* Variable Definitions */
static RxAllocStatusTypeDef RxAllocStatus;

/* Pocitadla vyslani — odlisi "nevysilame vubec" od "vysilame, ale nic se nevraci".
 * ✅ Od v18 (2026-09-19, audit F-0138) je CM7 SKUTECNE CTE: `ipc_cm4_set_eth_tx()`
 * je saturovane uklada do bloku `cm4` sdilene struktury (recyklovana vycpavka
 * `cm4_fault_rsvd`, velikost snapshotu se nezmenila) a UART `status` je tiskne.
 * Do te doby byly citelne VYHRADNE ladici sondou, a ta za behu zabiji I2C4 do
 * power-cyklu — takze diagnoza, ktera stala za nejdelsim ladenim v projektu
 * (TX adresa, 2026-09-08), byla fakticky nedosazitelna.
 * ⚠️ Tady zustavaji volne bezici uint32; saturaci dela AZ publikace, aby se
 * "0 = nevyslal jsem nic" nedalo zamenit s pretocenim citace. */
uint32_t g_eth_tx_ok;
uint32_t g_eth_tx_err;

/* Handle vlastni generovany `eth.c` (deklarace v eth.h). */

/* Private function prototypes -----------------------------------------------*/
u32_t sys_now(void);

int32_t ETH_PHY_IO_Init(void);
int32_t ETH_PHY_IO_DeInit (void);
int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal);
int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal);
int32_t ETH_PHY_IO_GetTick(void);

lan8742_Object_t LAN8742;
lan8742_IOCtx_t  LAN8742_IOCtx = {ETH_PHY_IO_Init,
                               ETH_PHY_IO_DeInit,
                               ETH_PHY_IO_WriteReg,
                               ETH_PHY_IO_ReadReg,
                               ETH_PHY_IO_GetTick};


/* Private functions ---------------------------------------------------------*/
void pbuf_free_custom(struct pbuf *p);
#define ETH_FALLBACK_MS 20000u   /* delka okna, ve kterem se pri lince 100 Mbit bez IP hodnoti chyby prijmu */
#define ETH_FALLBACK_SYM  200u   /* chybnych symbolu PHY za okno (vadny TR1, STATUS #426: ~1 400/s = 28 000 za okno; zdrava linka 0) */
#define ETH_FALLBACK_CRC   20u   /* ramcu s chybou CRC/zarovnani za okno; navic jich musi byt vic nez dobrych */
static void eth_phy_diag(struct netif *netif);
/*******************************************************************************
                       LL Driver Interface ( LwIP stack --> ETH)
*******************************************************************************/
/**
  * @brief In this function, the hardware should be initialized.
  * Called from ethernetif_init().
  *
  * @param netif the already initialized lwip network interface structure
  *        for this ethernetif
  */
static void low_level_init(struct netif *netif)
{
  /* ⚠️ ETH uz inicializoval MX_ETH_Init() z generovaneho `eth.c` — NEdelame to znovu,
   * jen se zeptame na vysledek. Diky tomu zustava `eth.c` uplne netknuty (regen ho
   * prepisuje) a lwIP nemusi znat konfiguraci periferie. */
  if (heth.gState != HAL_ETH_STATE_READY)
  {
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;                 /* degradovane: ETH nejede, zbytek CM4 bezi dal */
  }

  /* 🔴 VYNUCENA vazba na generovany `eth.c` (audit F-0133). ETH DMA plni RX
   * buffery podle `heth.Init.RxBuffLen`, ale velikost bufferu v poolu se odvozuje
   * z `ETH_RX_BUFFER_SIZE` (viz `RxBuff_t`). Kdyz se ty dve hodnoty rozejdou —
   * staci regen s jinym "Rx Buffer Length" v `.ioc` — zapisuje DMA ZA konec pbufu
   * v SRAM3, tedy do `pbuf_custom` hlavicky souseda, coz jsou UKAZATELE.
   * Dosud to drzel jen komentar u `#define`; `_Static_assert` tu nejde, protoze
   * `RxBuffLen` je runtime pole struktury. Radeji rozhrani NEZAPNOUT nez
   * prepisovat pamet — projevi se to jako `NET: DOWN`, ne jako nahodny pad. */
  if (heth.Init.RxBuffLen != ETH_RX_BUFFER_SIZE)
  {
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;
  }

#if LWIP_ARP || LWIP_ETHERNET
  netif->hwaddr_len = ETH_HWADDR_LEN;
  /* ⚠️ MAC se bere Z `heth`, NE z maker ETH_MAC_ADDR*: hardwarovy filtr uz naprogramoval
   * MX_ETH_Init (00:80:E1:...), kdezto makra v hal_conf nesou 02:00:.... Kdyby se lwIP
   * hlasil jinou adresou nez MAC filtr, ARP odpovedi by chodily se spatnym MAC a
   * spojeni by tise nefungovalo. Takhle se nemuzou rozejit. */
  memcpy(netif->hwaddr, heth.Init.MACAddr, ETH_HWADDR_LEN);

  netif->mtu = ETH_MAX_PAYLOAD;
  netif->flags |= NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;
#if LWIP_IGMP
  /* v12: IGMP flag kvuli mDNS (`gpsdo.local`) — bez nej `igmp_joingroup` selze
   * a nedostaneme multicast dotazy na 224.0.0.251. MAC filtr (PassAllMulticast)
   * si nastavuje mdns cast v lwip_app.c zvlast (hardwarova vrstva). */
  netif->flags |= NETIF_FLAG_IGMP;
#endif

  LWIP_MEMPOOL_INIT(RX_POOL);

  LAN8742_RegisterBusIO(&LAN8742, &LAN8742_IOCtx);
  if (LAN8742_Init(&LAN8742) != LAN8742_STATUS_OK)
  {
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;
  }
  ethernet_link_check_state(netif);
#endif /* LWIP_ARP || LWIP_ETHERNET */
}

/**
  * @brief This function should do the actual transmission of the packet. The packet is
  * contained in the pbuf that is passed to the function. This pbuf
  * might be chained.
  *
  * @param netif the lwip network interface structure for this ethernetif
  * @param p the MAC packet to send (e.g. IP packet including MAC addresses and type)
  * @return ERR_OK if the packet could be sent
  *         an err_t value if the packet couldn't be sent
  *
  * @note Returning ERR_MEM here if a DMA queue of your MAC is full can lead to
  *       strange results. You might consider waiting for space in the DMA queue
  *       to become available since the stack doesn't retry to send a packet
  *       dropped because of memory failure (except for the TCP timers).
  */
/* ── Preklad adresy pro ETH DMA ────────────────────────────────────────────
 * 🔴🔴 PRICINA "link UP, ale zadna IP z DHCP" (nalezeno sondou 2026-09-08).
 * ETH DMA je AHB master v domene D2 a vidi tamni SRAM VYHRADNE na systemove
 * adrese `0x30xxxxxx`. Alias `0x10xxxxxx` je jen pohled JADRA CM4 pres jeho
 * vlastni port maticove sbernice — zadny jiny master ho nezna.
 *
 * lwIP ale alokuje TX pbufy ze sve haldy, a ta ZAMERNE lezi v CM4 aliasu
 * (`LWIP_RAM_HEAP_POINTER` se nesmi definovat, jinak by halda spadla do SRAM1
 * = pamet CM7 — viz CLAUDE.md). `q->payload` je proto `0x1002xxxx` a presne
 * takova adresa se dosud zapisovala do TX deskriptoru.
 *
 * Zmereno: TX deskriptor mel `DES0 = 0x1002845E`, `DES2 = 350 B` (velikost
 * DHCP DISCOVER) a `DES3` s `OWN=0`, tedy MAC ho "odbavil" — jenze
 * `MMC TX_PACKET_COUNT = 0`, takze na drat neslo NIC. Link pritom vyjednal
 * 100 Mbit full, protoze autonegotiace bezi mezi PHY a switchem a MAC do ni
 * nemluvi.
 *
 * ⚠️ RX tim netrpi: RX buffery jsou v poolu, ktery linker umistuje do sekce
 * `.Rx_PoolSection` na `0x3004xxxx`, tedy uz systemove. Proto RX deskriptory
 * ukazovaly spravne adresy a chyba se projevila jen na vysilani.
 * ⚠️ Jednou uz jsem tuhle stopu MYLNE vyvratil: precetl jsem sondou obe adresy,
 * videl stejny obsah a uzavrel to. Jenze to dokazuje jen ze oba aliasy miri na
 * tutez fyzickou RAM — NE ze tam DMA dosahne (SKILL §6j). */
#define ETH_CM4_ALIAS_BASE   0x10000000u
#define ETH_CM4_ALIAS_END    0x10050000u
#define ETH_CM4_ALIAS_OFFSET 0x20000000u

static void *eth_dma_addr(void *cpu_addr)
{
  uint32_t a = (uint32_t)cpu_addr;
  if (a >= ETH_CM4_ALIAS_BASE && a < ETH_CM4_ALIAS_END) {
    return (void *)(a + ETH_CM4_ALIAS_OFFSET);
  }
  return cpu_addr;   /* uz je systemova (napr. RX pool v SRAM3) */
}

static err_t low_level_output(struct netif *netif, struct pbuf *p)
{
  uint32_t i = 0U;
  struct pbuf *q = NULL;
  err_t errval = ERR_OK;
  ETH_BufferTypeDef Txbuffer[ETH_TX_DESC_CNT] = {0};
  ETH_TxPacketConfigTypeDef TxConfig;

  memset(Txbuffer, 0 , ETH_TX_DESC_CNT*sizeof(ETH_BufferTypeDef));

  /* Set Tx packet config common parameters */
  memset(&TxConfig, 0 , sizeof(ETH_TxPacketConfig));
  TxConfig.Attributes = ETH_TX_PACKETS_FEATURES_CSUM | ETH_TX_PACKETS_FEATURES_CRCPAD;
  TxConfig.ChecksumCtrl = ETH_CHECKSUM_IPHDR_PAYLOAD_INSERT_PHDR_CALC;
  TxConfig.CRCPadCtrl = ETH_CRC_PAD_INSERT;

  for(q = p; q != NULL; q = q->next)
  {
    if(i >= ETH_TX_DESC_CNT)
    {
      /* Retez pbufu delsi nez pocet TX deskriptoru -> paket se ZAHODI. Dosud
       * bez jakehokoli zaznamu, takze `g_eth_tx_err` zustavalo 0 a diagnostika
       * tvrdila "vysilani je bez chyb" (audit F-0132). Cesta JE dosazitelna:
       * `LWIP_NETIF_TX_SINGLE_PBUF` v `lwipopts.h` neni definovane, takze lwIP
       * smi predat zretezeny TX pbuf. */
      g_eth_tx_err++;
      return ERR_IF;
    }

    Txbuffer[i].buffer = eth_dma_addr(q->payload);   /* viz `eth_dma_addr` */
    Txbuffer[i].len = q->len;

    if(i>0)
    {
      Txbuffer[i-1].next = &Txbuffer[i];
    }

    if(q->next == NULL)
    {
      Txbuffer[i].next = NULL;
    }

    i++;
  }

  TxConfig.Length = p->tot_len;
  TxConfig.TxBuffer = Txbuffer;
  TxConfig.pData = p;

  /* ⚠️ Navratova hodnota se drive ZAHAZOVALA, takze neuspesne vyslani bylo
   * neviditelne. Citac dovoli poznat "vysilame, ale nic nechodi zpet" od
   * "vysilani samo selhava". */
  if (HAL_ETH_Transmit(&heth, &TxConfig, ETH_DMA_TRANSMIT_TIMEOUT) != HAL_OK) {
    g_eth_tx_err++;
    errval = ERR_IF;
  } else {
    g_eth_tx_ok++;
  }

  return errval;
}


/**
  * @brief Should allocate a pbuf and transfer the bytes of the incoming
  * packet from the interface into the pbuf.
  *
  * @param netif the lwip network interface structure for this ethernetif
  * @return a pbuf filled with the received packet (including MAC header)
  *         NULL on memory error
  */
static struct pbuf * low_level_input(struct netif *netif)
{
  struct pbuf *p = NULL;

  if(RxAllocStatus == RX_ALLOC_OK)
  {
    HAL_ETH_ReadData(&heth, (void **)&p);
  }
  return p;

}

/**
  * @brief This function is the ethernetif_input task, it is processed when a packet
  * is ready to be read from the interface. It uses the function low_level_input()
  * that should handle the actual reception of bytes from the network
  * interface. Then the type of the received packet is determined and
  * the appropriate input function is called.
  *
  * @param netif the lwip network interface structure for this ethernetif
  */
void ethernetif_input(struct netif *netif)
{
  struct pbuf *p = NULL;

    do
    {
      p = low_level_input( netif );
      if (p != NULL)
      {
        if (netif->input( p, netif) != ERR_OK )
        {
          pbuf_free(p);
        }
      }

    } while(p!=NULL);

}

/**
  * @brief Should be called at the beginning of the program to set up the
  * network interface. It calls the function low_level_init() to do the
  * actual setup of the hardware.
  *
  * This function should be passed as a parameter to netif_add().
  *
  * @param netif the lwip network interface structure for this ethernetif
  * @return ERR_OK if the loopif is initialized
  *         ERR_MEM if private data couldn't be allocated
  *         any other err_t on error
  */
err_t ethernetif_init(struct netif *netif)
{
  LWIP_ASSERT("netif != NULL", (netif != NULL));

#if LWIP_NETIF_HOSTNAME
  /* Initialize interface hostname */
  netif->hostname = "lwip";
#endif /* LWIP_NETIF_HOSTNAME */

  netif->name[0] = IFNAME0;
  netif->name[1] = IFNAME1;
  /* We directly use etharp_output() here to save a function call.
   * You can instead declare your own function an call etharp_output()
   * from it if you have to do some checks before sending (e.g. if link
   * is available...) */

#if LWIP_IPV4
#if LWIP_ARP || LWIP_ETHERNET
#if LWIP_ARP
  netif->output = etharp_output;
#else
  /* The user should write its own code in low_level_output_arp_off function */
  netif->output = low_level_output_arp_off;
#endif /* LWIP_ARP */
#endif /* LWIP_ARP || LWIP_ETHERNET */
#endif /* LWIP_IPV4 */
  netif->linkoutput = low_level_output;

  /* initialize the hardware */
  low_level_init(netif);

  return ERR_OK;
}

/**
  * @brief  Custom Rx pbuf free callback
  * @param  pbuf: pbuf to be freed
  * @retval None
  */
void pbuf_free_custom(struct pbuf *p)
{
  struct pbuf_custom* custom_pbuf = (struct pbuf_custom*)p;
  LWIP_MEMPOOL_FREE(RX_POOL, custom_pbuf);
   /* If the Rx Buffer Pool was exhausted, signal the ethernetif_input task to
   * call HAL_ETH_GetRxDataBuffer to rebuild the Rx descriptors. */
  if (RxAllocStatus == RX_ALLOC_ERROR)
  {
    RxAllocStatus = RX_ALLOC_OK;
  }
}

/**
  * @brief  Returns the current time in milliseconds
  *         when LWIP_TIMERS == 1 and NO_SYS == 1
  * @param  None
  * @retval Current Time value
  */
u32_t sys_now(void)
{
  return HAL_GetTick();
}
/*******************************************************************************
                       Ethernet MSP Routines
*******************************************************************************/
/**
  * @brief  Initializes the ETH MSP.
  * @param  heth: ETH handle
  * @retval None
  */
/* HAL_ETH_MspInit ZDE NENI — vlastni ho generovany `eth.c` (jinak duplicitni symbol). */

/*******************************************************************************
                       PHI IO Functions
*******************************************************************************/
/**
  * @brief  Initializes the MDIO interface GPIO and clocks.
  * @param  None
  * @retval 0 if OK, -1 if ERROR
  */
int32_t ETH_PHY_IO_Init(void)
{
  /* We assume that MDIO GPIO configuration is already done
     in the ETH_MspInit() else it should be done here
  */

  /* Configure the MDIO Clock */
  HAL_ETH_SetMDIOClockRange(&heth);

  return 0;
}

/**
  * @brief  De-Initializes the MDIO interface .
  * @param  None
  * @retval 0 if OK, -1 if ERROR
  */
int32_t ETH_PHY_IO_DeInit (void)
{
  return 0;
}

/**
  * @brief  Read a PHY register through the MDIO interface.
  * @param  DevAddr: PHY port address
  * @param  RegAddr: PHY register address
  * @param  pRegVal: pointer to hold the register value
  * @retval 0 if OK -1 if Error
  */
int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal)
{
  if(HAL_ETH_ReadPHYRegister(&heth, DevAddr, RegAddr, pRegVal) != HAL_OK)
  {
    return -1;
  }

  return 0;
}

/**
  * @brief  Write a value to a PHY register through the MDIO interface.
  * @param  DevAddr: PHY port address
  * @param  RegAddr: PHY register address
  * @param  RegVal: Value to be written
  * @retval 0 if OK -1 if Error
  */
int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal)
{
  if(HAL_ETH_WritePHYRegister(&heth, DevAddr, RegAddr, RegVal) != HAL_OK)
  {
    return -1;
  }

  return 0;
}

/**
  * @brief  Get the time in millisecons used for internal PHY driver process.
  * @retval Time value
  */
int32_t ETH_PHY_IO_GetTick(void)
{
  return HAL_GetTick();
}

/**
  * @brief  Check the ETH link state then update ETH driver and netif link accordingly.
  * @retval None
  */
void ethernet_link_check_state(struct netif *netif)
{
  ETH_MACConfigTypeDef MACConf = {0};
  int32_t PHYLinkState = 0U;
  uint32_t linkchanged = 0U, speed = 0U, duplex =0U;

  PHYLinkState = LAN8742_GetLinkState(&LAN8742);

  if(netif_is_link_up(netif) && (PHYLinkState <= LAN8742_STATUS_LINK_DOWN))
  {
    HAL_ETH_Stop(&heth);
    netif_set_down(netif);
    netif_set_link_down(netif);
  }
  else if(!netif_is_link_up(netif) && (PHYLinkState > LAN8742_STATUS_LINK_DOWN))
  {
    switch (PHYLinkState)
    {
    case LAN8742_STATUS_100MBITS_FULLDUPLEX:
      duplex = ETH_FULLDUPLEX_MODE;
      speed = ETH_SPEED_100M;
      linkchanged = 1;
      break;
    case LAN8742_STATUS_100MBITS_HALFDUPLEX:
      duplex = ETH_HALFDUPLEX_MODE;
      speed = ETH_SPEED_100M;
      linkchanged = 1;
      break;
    case LAN8742_STATUS_10MBITS_FULLDUPLEX:
      duplex = ETH_FULLDUPLEX_MODE;
      speed = ETH_SPEED_10M;
      linkchanged = 1;
      break;
    case LAN8742_STATUS_10MBITS_HALFDUPLEX:
      duplex = ETH_HALFDUPLEX_MODE;
      speed = ETH_SPEED_10M;
      linkchanged = 1;
      break;
    default:
      break;
    }

    if(linkchanged)
    {
      /* 🔴 Navratove hodnoty se VYHODNOCUJI (audit F-0131). Driv se volalo
       * `HAL_ETH_Start` a hned za nim bezpodminecne `netif_set_up`, takze kdyz
       * se MAC nerozbehl, lwIP i `status` presto hlasily UP — tedy "link UP,
       * ale nic netece". To je NEJDRAZSI symptom tohoto projektu: autonegociace
       * bezi mezi PHY a switchem a MAC do ni nemluvi, takze hlaseny link sam
       * nedokazuje NIC (stalo to sezeni se sondou, viz `eth_dma_addr` nize).
       * ⚠️ Pri chybe zustava netif DOWN, takze dalsi poll (~200 ms) to zkusi
       * znovu — zadne zacykleni: `linkchanged` se pokazde odvodi z aktualniho
       * stavu PHY. A selhani je VIDET bez noveho pocitadla, protoze `net_link`
       * se uz publikuje pres IPC (`status` -> `NET: DOWN`). */
      HAL_StatusTypeDef st = HAL_ETH_GetMACConfig(&heth, &MACConf);
      if (st == HAL_OK)
      {
        MACConf.DuplexMode = duplex;
        MACConf.Speed = speed;
        st = HAL_ETH_SetMACConfig(&heth, &MACConf);
      }
      if (st == HAL_OK)
      {
        st = HAL_ETH_Start(&heth);
      }
      if (st == HAL_OK)
      {
        netif_set_up(netif);
        netif_set_link_up(netif);
      }
    }
  }

  eth_phy_diag(netif);
}

/* Diagnostika PHY pro CM7 (v35, STATUS #426: na desce rev. 2.1 prijem RMII konci chybami CRC). Vola se s kontrolou
 * linky (5x/s), MDIO tu vlastni jen CM4. Pozadavek `phy_req` z CM7 se uplatni zapisem BMCR: vynuceni rychlosti vypne
 * autonegociaci, linka spadne a `ethernet_link_check_state` pri dalsim pruchodu nastavi MAC podle PHY. Registr 26 =
 * citac chybnych symbolu prijmu (jen 100BASE-TX): roste-li, vadi analogova strana (kabel, TR1, zakonceni R29/R30);
 * zustava-li 0 pri chybach CRC v MAC, poskozuje ramce cesta RMII PHY -> MCU. */
/* Jeden pruchod TDR v rezimu MDI (reg27 = 0x8000, TX par) nebo MDIX (0xA000, RX par). Vraci registr 25 po dokonceni,
 * -1 pri chybe MDIO, -2 kdyz test do 1000 ms nedobehl. Postup podle obr. 3-16 datasheetu LAN8742A. */
static int32_t eth_tdr_pair(uint32_t reg27)
{
  uint32_t v;
  if (ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 27u, reg27) < 0) return -1;
  if (ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 25u, 0x8000u) < 0) return -1;   /* TDR Enable */
  const uint32_t t0 = HAL_GetTick();
  for (;;) {
    if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 25u, &v) < 0) return -1;
    if (v & 0x0100u) break;                                                /* 25.8 = TDR Channel Status: hotovo */
    if ((HAL_GetTick() - t0) > 1000u) { v = 0xFFFFu; break; }
    HAL_Delay(1);
  }
  (void)ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 25u, 0u);                     /* TDR vypnout */
  return (v == 0xFFFFu) ? -2 : (int32_t)(v & 0xFFFFu);
}

/* TDR diagnostika kabelu (v36, UART `net tdr`). Vyzaduje vypnutou autonegociaci a Auto-MDIX a vynucenych 100 Mbit FD;
 * linka po dobu testu spadne. Potom se obnovi registr 27 a BMCR podle `phy_act`, `ethernet_link_check_state` linku
 * znovu nahodi. Blokuje CM4 jednotky ms (max ~1 s pri nedobehnuti); IWDG2 je vypnuty. */
static void eth_tdr(void)
{
  uint32_t v, r27 = 0u;
  int ok = 1;
  g_ipc.eth.tdr_link100 = 0u;
  g_ipc.eth.cbln = 0u;
  g_ipc.eth.tdr_mdi = g_ipc.eth.tdr_mdix = 0u;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 31u, &v) >= 0 &&
      ((v >> 2) & 3u) == 2u) {                                              /* SCSR HCDSPEED x10 = 100BASE-TX */
    uint32_t bs;
    if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 1u, &bs) >= 0 && ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 1u, &bs) >= 0 &&
        (bs & 0x0004u)) {                                                   /* BMSR.2 = linka (cteno 2x, latch) */
      g_ipc.eth.tdr_link100 = 1u;
      if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 28u, &v) >= 0) g_ipc.eth.cbln = (uint16_t)v;
    }
  }
  uint32_t r0 = 0x1000u;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 27u, &r27) < 0) ok = 0;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 0u, &r0) < 0) ok = 0;
  int32_t a = -1, b = -1;
  if (ok && ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 0u, 0x2100u) >= 0) {       /* bez AN, 100 Mbit FD */
    HAL_Delay(100);   /* zmereno: hned po prepnuti z 10 Mbit TX par do 500 ms nedobehl */
    a = eth_tdr_pair(0x8000u);                                              /* MDI:  TX par */
    b = eth_tdr_pair(0xA000u);                                              /* MDIX: RX par */
  } else ok = 0;
  if (ok) (void)ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 27u, r27);
  /* Vratit BMCR, ktery byl pred testem (ne odvozeny z `phy_act`: PHY prezije reset STM ve vynucenem rezimu).
   * Bez soft resetu a power-down; pri zapnute AN ji restartovat. */
  r0 &= ~(0x8000u | 0x0800u | 0x0200u);
  if (r0 & 0x1000u) r0 |= 0x0200u;
  (void)ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 0u, r0);
  if (a >= 0) g_ipc.eth.tdr_mdi  = (uint16_t)a;
  if (b >= 0) g_ipc.eth.tdr_mdix = (uint16_t)b;
  g_ipc.eth.tdr_err = (uint8_t)(!ok || a == -1 || b == -1 ? 1u : (a == -2) ? 2u : (b == -2) ? 3u : 0u);
}

/* Je prijem v okne skutecne vadny? Vstup = prirustky citacu za okno. */
static int eth_rx_broken(uint32_t d_sym, uint32_t d_crc, uint32_t d_good)
{
  return d_sym >= ETH_FALLBACK_SYM || (d_crc >= ETH_FALLBACK_CRC && d_crc > d_good);
}

static void eth_phy_diag(struct netif *netif)
{
  uint32_t v;
  if (g_ipc.eth.tdr_req != g_ipc.eth.tdr_done) {                            /* v36: `net tdr` z CM7 */
    const uint8_t r = g_ipc.eth.tdr_req;
    eth_tdr();
    __DMB();
    g_ipc.eth.tdr_done = r;
  }
  /* Automatický ústup na 10 Mbit (v1.2.3, STATUS #426; od v1.5.25 F-0342): jen když linka 100 Mbit drží, síť nemá IP adresu
   * A SOUČASNĚ příjem vykazuje chyby (`eth_rx_broken`). Samotná chybějící IP nestačí: znamená obvykle jen nedostupný DHCP
   * server a vynucených 10 Mbit bez autonegociace by síť zbytečně zhoršilo. Hodnotí se okna po ETH_FALLBACK_MS, čítače se
   * po každém okně berou znovu, aby se ojedinělé chyby nesčítaly hodiny. Po vynucení se už nevrací (phy_act != AUTO);
   * další start zkusí 100 Mbit znovu. */
  {
    static uint32_t t_up, sym0, crc0, good0;
    static uint8_t  bad;                                     /* vadna okna za sebou */
    const uint32_t now  = HAL_GetTick();
    const uint32_t sym  = g_ipc.eth.symerr_total;
    const uint32_t crc  = *(const volatile uint32_t *)(ETH_BASE + 0x794u) + *(const volatile uint32_t *)(ETH_BASE + 0x798u);
    const uint32_t good = *(const volatile uint32_t *)(ETH_BASE + 0x7C4u);   /* MMC: CRC, zarovnani, dobre unicast */
    const int sp100 = g_ipc.eth.valid && ((g_ipc.eth.scsr >> 2) & 3u) == 2u; /* SCSR: 100BASE-TX */
    if (!netif_is_link_up(netif) || !sp100 || g_ipc.eth.phy_act != IPC_PHY_AUTO ||
        !ip4_addr_isany_val(*netif_ip4_addr(netif))) {
      t_up = 0u;
    } else if (t_up == 0u) {
      t_up = now ? now : 1u;
      sym0 = sym; crc0 = crc; good0 = good; bad = 0u;
    } else if ((now - t_up) > ETH_FALLBACK_MS) {
      /* Dve vadna okna za sebou: jednorazove chyby po zasunuti kabelu nestaci. */
      bad = eth_rx_broken(sym - sym0, crc - crc0, good - good0) ? (uint8_t)(bad + 1u) : 0u;
      if (bad >= 2u && g_ipc.eth.phy_req == IPC_PHY_AUTO) {
        g_ipc.eth.phy_req = IPC_PHY_10FD;
        bad = 0u;
      }
      t_up = now ? now : 1u;                                 /* dalsi okno */
      sym0 = sym; crc0 = crc; good0 = good;
    }
  }
  /* v1.5.1: PHY prezije reset STM (napajeni i hodiny bezi dal), takze si drzi vynuceny rezim z minuleho behu (`net phy 10`
   * nebo automaticky ustup na 10 Mbit), zatimco `phy_act` po startu CM4 hlasi AUTO. Prvni pruchod proto srovna BMCR s AUTO. */
  {
    static uint8_t s_bmcr_sync;
    if (!s_bmcr_sync) {
      s_bmcr_sync = 1u;
      if (g_ipc.eth.phy_req == IPC_PHY_AUTO && g_ipc.eth.phy_act == IPC_PHY_AUTO &&
          ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 0u, &v) >= 0 && !(v & 0x1000u))
        (void)ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 0u, 0x1200u);           /* AN zapnout + restart */
    }
  }
  const uint8_t req = g_ipc.eth.phy_req;
  if (req != g_ipc.eth.phy_act &&
      (req == IPC_PHY_AUTO || req == IPC_PHY_10FD || req == IPC_PHY_100FD)) {
    const uint32_t bmcr = (req == IPC_PHY_10FD)  ? 0x0100u :     /* duplex, 10 Mbit, bez AN */
                          (req == IPC_PHY_100FD) ? 0x2100u :     /* duplex, 100 Mbit, bez AN */
                                                   0x1200u;      /* AN zapnuto + restart AN */
    if (ETH_PHY_IO_WriteReg(LAN8742.DevAddr, 0u, bmcr) >= 0) g_ipc.eth.phy_act = req;
  }
  int ok = 1;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 0u,  &v) >= 0) g_ipc.eth.bmcr = (uint16_t)v; else ok = 0;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 1u,  &v) >= 0) g_ipc.eth.bmsr = (uint16_t)v; else ok = 0;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 17u, &v) >= 0) g_ipc.eth.mcsr = (uint16_t)v; else ok = 0;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 26u, &v) >= 0) g_ipc.eth.symerr = (uint16_t)v; else ok = 0;
  if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 31u, &v) >= 0) g_ipc.eth.scsr = (uint16_t)v; else ok = 0;
  /* v37: delka kabelu za behu (reg28 CBLN plati jen pri lince 100BASE-TX, DS tab. 3-11) a automaticky TDR, kdyz linka
   * > 5 s chybi (nejvys 1x / 10 s): ukaze zkrat nebo preruseni i se vzdalenosti. TDR pri lince nespoustet, shodil by ji. */
  {
    const int lk = netif_is_link_up(netif);
    uint16_t cb = 0xFFFFu;
    if (ok && lk && ((g_ipc.eth.scsr >> 2) & 3u) == 2u && ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 28u, &v) >= 0) cb = (uint16_t)v;
    g_ipc.eth.cbln_now = cb;
    static uint32_t t_down, t_tdr;
    const uint32_t now = HAL_GetTick();
    /* v38: vypadky linky, doba drzeni, protejsek, polarita, chybne symboly celkem, brana a pronajem DHCP. */
    static uint8_t lk_prev;
    static uint32_t t_up, t_drop;
    static uint16_t sym_prev;
    static uint8_t sym_have;
    if (lk && !lk_prev) t_up = now ? now : 1u;
    if (!lk && lk_prev) { g_ipc.eth.link_drops++; t_drop = now ? now : 1u; t_up = 0u; }
    static uint16_t s_aner_sticky;                        /* v1.5.5: latch-clear bity ANER drzene do dalsiho vypadku linky */
    if (!lk) s_aner_sticky = 0u;
    lk_prev = (uint8_t)lk;
    g_ipc.eth.up_s = (lk && t_up) ? (now - t_up) / 1000u : 0u;
    g_ipc.eth.since_drop_s = t_drop ? (now - t_drop) / 1000u : 0xFFFFFFFFu;
    if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 5u, &v) >= 0)  g_ipc.eth.anlpar = (uint16_t)v;
    if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 27u, &v) >= 0) g_ipc.eth.r27 = (uint16_t)v;
    {   /* v1.5.5: registr 6 (ANER) a 18 (Special Modes) do `phy_misc` */
      uint32_t a6 = 0u, a18 = 0u;
      if (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 6u, &a6) >= 0 && ETH_PHY_IO_ReadReg(LAN8742.DevAddr, 18u, &a18) >= 0) {
        s_aner_sticky |= (uint16_t)(a6 & 0x0012u);
        g_ipc.eth.phy_misc = (uint16_t)(((a6 & 0x000Du) | s_aner_sticky) | ((a18 & 0xFFu) << 5) | 0x2000u);
      }
    }
    if (ok) {                                             /* registr 26 je 16b a pretece: scitat prirustky */
      const uint16_t se = g_ipc.eth.symerr;
      if (sym_have) g_ipc.eth.symerr_total += (uint16_t)(se - sym_prev);
      sym_prev = se; sym_have = 1u;
    }
    g_ipc.eth.gw = lk ? netif_ip4_gw(netif)->addr : 0u;
    {
      const struct dhcp *d = netif_dhcp_data(netif);
      uint32_t ls = 0u;
      if (lk && d && !ip4_addr_isany_val(*netif_ip4_addr(netif)) && d->t0_timeout > d->lease_used)
        ls = (uint32_t)(d->t0_timeout - d->lease_used) * DHCP_COARSE_TIMER_SECS;
      g_ipc.eth.lease_s = ls;
    }
    if (lk || !ok) {
      t_down = 0u;
    } else if (t_down == 0u) {
      t_down = now ? now : 1u;
    } else if ((now - t_down) > 5000u && (t_tdr == 0u || (now - t_tdr) > 10000u)) {
      eth_tdr();
      t_tdr = now ? now : 1u;
      __DMB();
      g_ipc.eth.tdr_auto_n++;
    }
  }
  g_ipc.eth.valid = (uint8_t)ok;
  g_ipc.eth.polls++;
}
void HAL_ETH_RxAllocateCallback(uint8_t **buff)
{
  struct pbuf_custom *p = LWIP_MEMPOOL_ALLOC(RX_POOL);
  if (p)
  {
    /* Get the buff from the struct pbuf address. */
    *buff = (uint8_t *)p + offsetof(RxBuff_t, buff);
    p->custom_free_function = pbuf_free_custom;
    /* Initialize the struct pbuf.
    * This must be performed whenever a buffer's allocated because it may be
    * changed by lwIP or the app, e.g., pbuf_free decrements ref. */
    pbuf_alloced_custom(PBUF_RAW, 0, PBUF_REF, p, *buff, ETH_RX_BUFFER_SIZE);
  }
  else
  {
    RxAllocStatus = RX_ALLOC_ERROR;
    *buff = NULL;
  }
}

void HAL_ETH_RxLinkCallback(void **pStart, void **pEnd, uint8_t *buff, uint16_t Length)
{
  struct pbuf **ppStart = (struct pbuf **)pStart;
  struct pbuf **ppEnd = (struct pbuf **)pEnd;
  struct pbuf *p = NULL;

  /* Get the struct pbuf from the buff address. */
  p = (struct pbuf *)(buff - offsetof(RxBuff_t, buff));
  p->next = NULL;
  p->tot_len = 0;
  p->len = Length;

  /* Chain the buffer. */
  if (!*ppStart)
  {
    /* The first buffer of the packet. */
    *ppStart = p;
  }
  else
  {
    /* Chain the buffer to the end of the packet. */
    (*ppEnd)->next = p;
  }
  *ppEnd  = p;

  /* Update the total length of all the buffers of the chain. Each pbuf in the chain should have its tot_len
   * set to its own length, plus the length of all the following pbufs in the chain. */
  for (p = *ppStart; p != NULL; p = p->next)
  {
    p->tot_len += Length;
  }

  /* ⚠️ ZADNA cache maintenance: CM4 nema D-cache (CMSIS pro nej `SCB_InvalidateDCache_by_Addr`
   * ani nedefinuje). Prave proto ETH patri na CM4 — na CM7 by tohle byla klasicka past. */
  (void)buff; (void)Length;
}

/* 🔴 `HAL_ETH_TxFreeCallback` tu ZAMERNE NENI (audit F-0134). Verze ze prikladu ST
 * delala `pbuf_free((struct pbuf *)buff)` — tedy uvolnovala pbuf, ktery si
 * `low_level_output` v zero-copy navrhu ST predtim privlastnil pres `pbuf_ref()`.
 * My `pbuf_ref()` NEVOLAME (pbufy uvolnuje lwIP sam), takze ten callback byl
 * nabita zbran: dnes nestrilel jen proto, ze ho nikdo nevola — `HAL_ETH_Transmit`
 * (blokujici varianta, kterou pouzivame) ho nevola a `HAL_ETH_ReleaseTxPacket`
 * nevola v celem projektu nikdo. Prvni krok ke zvyseni propustnosti by ho probudil
 * a zpusobil DVOJI uvolneni pbufu = poskozena lwIP halda, projevujici se nahodne
 * a daleko od priciny. HAL ma `__weak` variantu, takze odstranenim se nic nerozbije.
 *
 * ⚠️ AZ PREJDES NA `HAL_ETH_Transmit_IT` (nebo zacnes volat `HAL_ETH_ReleaseTxPacket`),
 * musis udelat OBOJI NARAZ: vratit tento callback A pridat `pbuf_ref(p)` do
 * `low_level_output` pred vyslanim. Jedno bez druheho je bud dvoji uvolneni
 * (callback bez `pbuf_ref`), nebo unik pameti (`pbuf_ref` bez callbacku). */


