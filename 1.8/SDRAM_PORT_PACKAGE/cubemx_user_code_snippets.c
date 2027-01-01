/* main.c USER CODE BEGIN Includes */
#include "sdram_port.h"
/* main.c USER CODE END Includes */

/* main.c USER CODE BEGIN 0 */
SDRAM_SECTION uint32_t SDRAM_Buf1;
SDRAM_SECTION uint32_t SDRAM_Buf2;
SDRAM_SECTION uint32_t SDRAM_Buf3;
SDRAM_SECTION uint32_t SDRAM_Buf4;

int __io_putchar(int ch)
{
  uint8_t data = (uint8_t)ch;
  (void)HAL_UART_Transmit(&huart1, &data, 1U, 1000U);
  return ch;
}
/* main.c USER CODE END 0 */

/* main.c USER CODE BEGIN 2, after MX_FMC_Init() */
printf("SDRAM init OK\r\n");
SDRAM_Port_PrintBasicTest(&SDRAM_Buf1, &SDRAM_Buf2, &SDRAM_Buf3, &SDRAM_Buf4);
/* main.c USER CODE END 2 */

/* MX_FMC_Init() USER CODE BEGIN FMC_Init 2 */
SDRAM_Port_InitSequence(&hsdram1);
/* MX_FMC_Init() USER CODE END FMC_Init 2 */

/* stm32h7xx_hal_msp.c USER CODE BEGIN FMC_MspInit 0 */
__HAL_RCC_SYSCFG_CLK_ENABLE();
#if defined(SYSCFG_SWITCH_PC2)
  (void)HAL_SYSCFG_AnalogSwitchConfig(SYSCFG_SWITCH_PC2, SYSCFG_SWITCH_PC2_CLOSE);
#endif
#if defined(SYSCFG_SWITCH_PC3)
  (void)HAL_SYSCFG_AnalogSwitchConfig(SYSCFG_SWITCH_PC3, SYSCFG_SWITCH_PC3_CLOSE);
#endif
/* stm32h7xx_hal_msp.c USER CODE END FMC_MspInit 0 */

/* stm32h7xx_hal_msp.c USER CODE BEGIN FMC_MspInit 1 */
HAL_NVIC_DisableIRQ(FMC_IRQn);
/* stm32h7xx_hal_msp.c USER CODE END FMC_MspInit 1 */
