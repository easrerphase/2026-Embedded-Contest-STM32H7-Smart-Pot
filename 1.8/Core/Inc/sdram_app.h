#ifndef __SDRAM_APP_H
#define __SDRAM_APP_H

#include "main.h"

#define SDRAM_BASE_ADDR       ((uint32_t)0xC0000000U)
#define SDRAM_SIZE_BYTES      (32U * 1024U * 1024U)
#define SDRAM_REFRESH_COUNT   ((uint32_t)761U)

#define SDRAM_MODEREG_BURST_LENGTH_1             ((uint16_t)0x0000U)
#define SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL      ((uint16_t)0x0000U)
#define SDRAM_MODEREG_CAS_LATENCY_2              ((uint16_t)0x0020U)
#define SDRAM_MODEREG_CAS_LATENCY_3              ((uint16_t)0x0030U)
#define SDRAM_MODEREG_OPERATING_MODE_STANDARD    ((uint16_t)0x0000U)
#define SDRAM_MODEREG_WRITEBURST_MODE_SINGLE     ((uint16_t)0x0200U)

void SDRAM_App_Init(void);
uint8_t SDRAM_App_InitSafe(void);
uint8_t SDRAM_App_Test(void);

#endif
