#include "project_app.h"

#include "adc.h"
#include "camera_ai_task.h"
#include "comm_task.h"
#include "control_task.h"
#include "crc.h"
#include "dcmi.h"
#include "dma.h"
#include "dma2d.h"
#include "esp_comm_task.h"
#include "fmc.h"
#include "gpio.h"
#include "jpeg.h"
#include "leaf_ai_app.h"
#include "mdma.h"
#include "ov2640_app.h"
#include "ov2640_config.h"
#include "qspi_ai_flash.h"
#include "qspi_flash_test.h"
#include "quadspi.h"
#include "sdram_app.h"
#include "sdram_port.h"
#include "sensor_task.h"
#include "usart.h"
#include "usb_device.h"
#include "usbd_cdc.h"
#include "usbd_cdc_if.h"

#include <string.h>

extern USBD_HandleTypeDef hUsbDeviceFS;

/*
 * 这些测试变量放在 SDRAM 段里，既能验证链接脚本是否生效，
 * 也能给后续定位 FMC/SDRAM 问题留一个最小观察点。
 */
SDRAM_SECTION uint32_t SDRAM_Buf1;
SDRAM_SECTION uint32_t SDRAM_Buf2;
SDRAM_SECTION uint32_t SDRAM_Buf3;
SDRAM_SECTION uint32_t SDRAM_Buf4;

static void ProjectApp_RunCdcOnly(void);
static void ProjectApp_RunQspiFlashTest(void);
static void ProjectApp_RunQspiAiUartProgrammer(void);
static void ProjectApp_RunSdramOnly(void);
static void ProjectApp_RunCameraBaseline(void);
static void ProjectApp_RunFullApplication(void);
static void ProjectApp_MainLoopCamera(void);
static void ProjectApp_ProbeQspiAiWeights(void);
static void ProjectApp_Uart1SendText(const char *text);
static void ProjectApp_Uart1SendHex8(uint8_t value);
static void ProjectApp_Uart1SendHex32(uint32_t value);
static void ProjectApp_Uart1SendBuffer(const uint8_t *buf, uint32_t len);
static void ProjectApp_CdcSendText(const char *text);
static void ProjectApp_Uart1Heartbeat(void);
static void ProjectApp_CdcHeartbeat(void);

int __io_putchar(int ch)
{
  uint8_t data = (uint8_t)ch;
  (void)HAL_UART_Transmit(&huart1, &data, 1U, 1000U);
  return ch;
}

void ProjectApp_Run(void)
{
#if (QSPI_FLASH_TEST_MODE != 0U)
  ProjectApp_RunQspiFlashTest();
#elif (OV2640_CDC_ONLY_TEST != 0U)
  ProjectApp_RunCdcOnly();
#elif (OV2640_SDRAM_ONLY_TEST != 0U)
  ProjectApp_RunSdramOnly();
#elif (OV2640_CAMERA_BASELINE_TEST != 0U)
  ProjectApp_RunCameraBaseline();
#else
  ProjectApp_RunFullApplication();
#endif
}

static void ProjectApp_RunQspiFlashTest(void)
{
  uint8_t test_done = 0U;

  MX_GPIO_Init();
  MX_USART1_UART_Init();
  ProjectApp_Uart1SendText("uart1 boot\r\n");
  MX_USB_DEVICE_Init();
  MX_QUADSPI_Init();
  ProjectApp_Uart1SendText("qspi init ok\r\n");

#if (QSPI_AI_UART_PROGRAM_MODE != 0U)
  ProjectApp_RunQspiAiUartProgrammer();
  for (;;)
  {
    ProjectApp_Uart1Heartbeat();
  }
#endif

  for (;;)
  {
    if (test_done == 0U)
    {
      test_done = 1U;
      ProjectApp_Uart1SendText("qspi test start\r\n");
      if (QSPIFlash_TestRun() != 0U)
      {
        ProjectApp_Uart1SendText("qspi test result=pass\r\n");
        ProjectApp_ProbeQspiAiWeights();
      }
      else
      {
        ProjectApp_Uart1SendText("qspi test result=fail\r\n");
      }
    }

    ProjectApp_Uart1Heartbeat();
#if (OV2640_CDC_HEARTBEAT != 0U)
    ProjectApp_CdcHeartbeat();
#endif
  }
}

static void ProjectApp_RunQspiAiUartProgrammer(void)
{
  enum
  {
    QSPI_AI_PROGRAM_CHUNK_BYTES = 256U,
    QSPI_AI_PROGRAM_EXPECTED_SIZE = 2618008UL
  };
  static uint8_t rx_buf[QSPI_AI_PROGRAM_CHUNK_BYTES];
  static const uint8_t magic_expected[4] = { 'Y', 'A', 'I', 'W' };
  uint8_t magic[4];
  uint8_t size_raw[4];
  uint8_t head[16];
  uint32_t size;
  uint32_t offset = 0U;
  uint32_t next_progress = 0U;

  ProjectApp_Uart1SendText("qspi ai uart programmer ready\r\n");
  ProjectApp_Uart1SendText("send magic YAIW + uint32 size + raw bin\r\n");

  if (HAL_UART_Receive(&huart1, magic, sizeof(magic), HAL_MAX_DELAY) != HAL_OK)
  {
    ProjectApp_Uart1SendText("qspi ai recv magic fail\r\n");
    return;
  }
  if (memcmp(magic, magic_expected, sizeof(magic_expected)) != 0)
  {
    ProjectApp_Uart1SendText("qspi ai bad magic\r\n");
    return;
  }

  if (HAL_UART_Receive(&huart1, size_raw, sizeof(size_raw), 5000U) != HAL_OK)
  {
    ProjectApp_Uart1SendText("qspi ai recv size fail\r\n");
    return;
  }

  size = ((uint32_t)size_raw[0]) |
         ((uint32_t)size_raw[1] << 8U) |
         ((uint32_t)size_raw[2] << 16U) |
         ((uint32_t)size_raw[3] << 24U);
  ProjectApp_Uart1SendText("qspi ai size=0x");
  ProjectApp_Uart1SendHex32(size);
  ProjectApp_Uart1SendText("\r\n");

  if ((size == 0U) || (size > (32UL * 1024UL * 1024UL)))
  {
    ProjectApp_Uart1SendText("qspi ai bad size\r\n");
    return;
  }
  if (size != QSPI_AI_PROGRAM_EXPECTED_SIZE)
  {
    ProjectApp_Uart1SendText("qspi ai size warn not current yolo_data.bin\r\n");
  }

  if (QSPIAIFlash_BeginIndirect() == 0U)
  {
    ProjectApp_Uart1SendText("qspi ai indirect fail\r\n");
    return;
  }

  ProjectApp_Uart1SendText("qspi ai erase begin\r\n");
  if (QSPIAIFlash_EraseRange(QSPI_AI_FLASH_WEIGHTS_OFFSET, size) == 0U)
  {
    ProjectApp_Uart1SendText("qspi ai erase fail\r\n");
    return;
  }
  ProjectApp_Uart1SendText("qspi ai erase ok\r\n");
  ProjectApp_Uart1SendText("qspi ai send raw now\r\n");

  while (offset < size)
  {
    uint32_t remain = size - offset;
    uint32_t chunk = (remain > QSPI_AI_PROGRAM_CHUNK_BYTES) ? QSPI_AI_PROGRAM_CHUNK_BYTES : remain;

    if (HAL_UART_Receive(&huart1, rx_buf, (uint16_t)chunk, 10000U) != HAL_OK)
    {
      ProjectApp_Uart1SendText("qspi ai recv data fail offset=0x");
      ProjectApp_Uart1SendHex32(offset);
      ProjectApp_Uart1SendText("\r\n");
      return;
    }

    if (QSPIAIFlash_Write(QSPI_AI_FLASH_WEIGHTS_OFFSET + offset, rx_buf, chunk) == 0U)
    {
      ProjectApp_Uart1SendText("qspi ai write fail offset=0x");
      ProjectApp_Uart1SendHex32(offset);
      ProjectApp_Uart1SendText("\r\n");
      return;
    }

    offset += chunk;
    if (offset >= next_progress)
    {
      ProjectApp_Uart1SendText("qspi ai written=0x");
      ProjectApp_Uart1SendHex32(offset);
      ProjectApp_Uart1SendText("\r\n");
      next_progress += 0x00010000UL;
    }
  }

  if (QSPIAIFlash_Read(QSPI_AI_FLASH_WEIGHTS_OFFSET, head, sizeof(head)) == 0U)
  {
    ProjectApp_Uart1SendText("qspi ai verify read fail\r\n");
    return;
  }

  ProjectApp_Uart1SendText("qspi ai verify head=");
  ProjectApp_Uart1SendBuffer(head, (uint32_t)sizeof(head));
  ProjectApp_Uart1SendText("\r\n");
  ProjectApp_Uart1SendText("qspi ai program done\r\n");

  ProjectApp_ProbeQspiAiWeights();
}

static void ProjectApp_RunCdcOnly(void)
{
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  ProjectApp_Uart1SendText("uart1 boot\r\n");
  MX_USB_DEVICE_Init();

  for (;;)
  {
    ProjectApp_Uart1Heartbeat();
#if (OV2640_CDC_HEARTBEAT != 0U)
    ProjectApp_CdcHeartbeat();
#endif
  }
}

static void ProjectApp_RunSdramOnly(void)
{
  uint8_t sdram_stage = 0U;
  uint8_t sdram_init_ok = 0U;

  MX_GPIO_Init();
  MX_USART1_UART_Init();
  ProjectApp_Uart1SendText("uart1 boot\r\n");
  MX_USB_DEVICE_Init();

  for (;;)
  {
    ProjectApp_Uart1Heartbeat();

    if ((sdram_stage == 0U) && (hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED))
    {
      ProjectApp_CdcSendText("before fmc\r\n");
      sdram_stage = 1U;
    }
    else if (sdram_stage == 1U)
    {
      MX_FMC_Init();
      ProjectApp_CdcSendText("after fmc\r\n");
      sdram_stage = 2U;
    }
    else if (sdram_stage == 2U)
    {
      ProjectApp_CdcSendText("sdram init start\r\n");
      sdram_init_ok = SDRAM_App_InitSafe();
      ProjectApp_CdcSendText((sdram_init_ok != 0U) ? "sdram init ok\r\n" : "sdram init fail\r\n");
      sdram_stage = 3U;
    }
    else if (sdram_stage == 3U)
    {
      if (sdram_init_ok != 0U)
      {
        ProjectApp_CdcSendText("sdram test start\r\n");
        ProjectApp_CdcSendText((SDRAM_App_Test() != 0U) ? "sdram test ok\r\n" : "sdram test fail\r\n");
      }
      sdram_stage = 4U;
    }

#if (OV2640_CDC_HEARTBEAT != 0U)
    ProjectApp_CdcHeartbeat();
#endif
  }
}

static void ProjectApp_RunCameraBaseline(void)
{
  MX_GPIO_Init();
  MX_DMA_Init();
#if ((LEAF_AI_DECODE_AFTER_SEND_TEST != 0U) || (LEAF_AI_ENABLE != 0U))
  MX_MDMA_Init();
#endif
  MX_USART1_UART_Init();
  ProjectApp_Uart1SendText("uart1 boot\r\n");
  ProjectApp_Uart1SendText("before fmc\r\n");
  MX_FMC_Init();
  ProjectApp_Uart1SendText("after fmc\r\n");
  printf("SDRAM init OK\r\n");
  ProjectApp_Uart1SendText("before sdram test\r\n");
  SDRAM_Port_PrintBasicTest(&SDRAM_Buf1, &SDRAM_Buf2, &SDRAM_Buf3, &SDRAM_Buf4);
  ProjectApp_Uart1SendText("after sdram test\r\n");
  MX_USB_DEVICE_Init();
  MX_DCMI_Init();
  MX_CRC_Init();
#if ((LEAF_AI_ENABLE != 0U) && (LEAF_AI_USE_QSPI_WEIGHTS != 0U))
  MX_QUADSPI_Init();
#endif
#if ((LEAF_AI_DECODE_AFTER_SEND_TEST != 0U) || (LEAF_AI_ENABLE != 0U))
  MX_DMA2D_Init();
  MX_JPEG_Init();
  HAL_NVIC_SetPriority(MDMA_IRQn, 6, 0);
  HAL_NVIC_SetPriority(JPEG_IRQn, 6, 0);
#endif
#if (LEAF_AI_ENABLE != 0U)
  ProjectApp_Uart1SendText("before ai init\r\n");
  LeafAI_Init();
  ProjectApp_Uart1SendText("after ai init\r\n");
#endif
  HAL_NVIC_SetPriority(OTG_FS_IRQn, 0, 0);
  HAL_NVIC_SetPriority(DCMI_IRQn, 5, 0);
  HAL_NVIC_SetPriority(DMA1_Stream0_IRQn, 5, 0);

  ProjectApp_MainLoopCamera();
}

static void ProjectApp_RunFullApplication(void)
{
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_MDMA_Init();
  MX_DCMI_Init();
  MX_CRC_Init();
  MX_FMC_Init();
  MX_DMA2D_Init();
  MX_JPEG_Init();
  MX_USART1_UART_Init();
  MX_ADC1_Init();
  MX_USART2_UART_Init();
  ProjectApp_Uart1SendText("uart1 boot\r\n");
#if ((LEAF_AI_ENABLE != 0U) && (LEAF_AI_USE_QSPI_WEIGHTS != 0U))
  ProjectApp_Uart1SendText("before qspi\r\n");
  MX_QUADSPI_Init();
  ProjectApp_Uart1SendText("after qspi\r\n");
#endif
  ProjectApp_Uart1SendText("before sdram print\r\n");
  printf("SDRAM init OK\r\n");
  SDRAM_Port_PrintBasicTest(&SDRAM_Buf1, &SDRAM_Buf2, &SDRAM_Buf3, &SDRAM_Buf4);
  ProjectApp_Uart1SendText("after sdram print\r\n");
#if (LEAF_AI_ENABLE != 0U)
  ProjectApp_Uart1SendText("before ai init\r\n");
  LeafAI_Init();
  ProjectApp_Uart1SendText((LeafAI_IsReady() != 0U) ? "after ai init ready\r\n" : "after ai init not ready\r\n");
#endif
  HAL_NVIC_SetPriority(OTG_FS_IRQn, 0, 0);
  HAL_NVIC_SetPriority(DCMI_IRQn, 5, 0);
  HAL_NVIC_SetPriority(DMA1_Stream0_IRQn, 5, 0);
#if (LEAF_AI_ENABLE != 0U)
  HAL_NVIC_SetPriority(MDMA_IRQn, 6, 0);
  HAL_NVIC_SetPriority(JPEG_IRQn, 6, 0);
#endif
  Sensor_Task_Init();
  Control_Task_Init();
  CameraAI_Task_Init();
  Comm_Task_Init();
  ESPComm_Task_Init();

  for (;;)
  {
    //MX_X_CUBE_AI_Process();
    ProjectApp_Uart1Heartbeat();
#if (OV2640_CDC_HEARTBEAT != 0U)
    ProjectApp_CdcHeartbeat();
#endif
    Sensor_Task_Poll();
    Control_Task_Poll();
    Comm_Task_Poll();
    ESPComm_Task_Poll();
    CameraAI_Task_Poll();
  }
}

static void ProjectApp_MainLoopCamera(void)
{
  for (;;)
  {
    ProjectApp_Uart1Heartbeat();
#if (OV2640_CDC_HEARTBEAT != 0U)
    ProjectApp_CdcHeartbeat();
#endif
    OV2640_App_Run();
  }
}

static void ProjectApp_ProbeQspiAiWeights(void)
{
  static const uint8_t yolo_head_expected[16] =
  {
    0xA3U, 0x00U, 0x00U, 0x00U, 0x57U, 0x00U, 0x00U, 0x00U,
    0x00U, 0x00U, 0x00U, 0x40U, 0x40U, 0x40U, 0x40U, 0x40U
  };
  uint8_t head[16];
  const volatile uint8_t *qspi = (const volatile uint8_t *)QSPI_AI_FLASH_BASE_ADDR;
  uint8_t match = 1U;

  ProjectApp_Uart1SendText("qspi ai mmap start\r\n");
  if (QSPIAIFlash_InitMemoryMapped() == 0U)
  {
    ProjectApp_Uart1SendText("qspi ai mmap fail\r\n");
    return;
  }

  for (uint32_t i = 0U; i < sizeof(head); ++i)
  {
    head[i] = qspi[i];
    if (head[i] != yolo_head_expected[i])
    {
      match = 0U;
    }
  }

  ProjectApp_Uart1SendText("qspi ai head=");
  ProjectApp_Uart1SendBuffer(head, (uint32_t)sizeof(head));
  ProjectApp_Uart1SendText("\r\n");
  ProjectApp_Uart1SendText((match != 0U) ? "qspi ai yolo weights header ok\r\n"
                                         : "qspi ai yolo weights header mismatch\r\n");
}

static void ProjectApp_Uart1SendText(const char *text)
{
  uint16_t len = 0U;

  if (text == NULL)
  {
    return;
  }

  while ((text[len] != '\0') && (len < 255U))
  {
    ++len;
  }

  if (len != 0U)
  {
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)text, len, 1000U);
  }
}

static void ProjectApp_Uart1SendHex8(uint8_t value)
{
  static const char hex[] = "0123456789ABCDEF";
  uint8_t out[2];

  out[0] = (uint8_t)hex[(value >> 4U) & 0x0FU];
  out[1] = (uint8_t)hex[value & 0x0FU];
  (void)HAL_UART_Transmit(&huart1, out, 2U, 1000U);
}

static void ProjectApp_Uart1SendHex32(uint32_t value)
{
  ProjectApp_Uart1SendHex8((uint8_t)((value >> 24U) & 0xFFU));
  ProjectApp_Uart1SendHex8((uint8_t)((value >> 16U) & 0xFFU));
  ProjectApp_Uart1SendHex8((uint8_t)((value >> 8U) & 0xFFU));
  ProjectApp_Uart1SendHex8((uint8_t)(value & 0xFFU));
}

static void ProjectApp_Uart1SendBuffer(const uint8_t *buf, uint32_t len)
{
  if (buf == NULL)
  {
    return;
  }

  for (uint32_t i = 0U; i < len; ++i)
  {
    if (i != 0U)
    {
      ProjectApp_Uart1SendText(" ");
    }
    ProjectApp_Uart1SendHex8(buf[i]);
  }
}

static void ProjectApp_CdcSendText(const char *text)
{
  USBD_CDC_HandleTypeDef *hcdc;
  uint16_t len = 0U;

  if ((text == NULL) || (hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED))
  {
    return;
  }

  hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
  if ((hcdc == NULL) || (hcdc->TxState != 0U))
  {
    return;
  }

  while ((text[len] != '\0') && (len < 255U))
  {
    ++len;
  }

  if (len > 0U)
  {
    (void)CDC_Transmit_FS((uint8_t *)text, len);
  }
}

static void ProjectApp_Uart1Heartbeat(void)
{
#if (OV2640_UART1_HEARTBEAT != 0U)
  static uint32_t last_tick = 0U;

  if ((HAL_GetTick() - last_tick) < 1000U)
  {
    return;
  }

  last_tick = HAL_GetTick();
  ProjectApp_Uart1SendText("uart1 heartbeat\r\n");
#endif
}

static void ProjectApp_CdcHeartbeat(void)
{
  static uint32_t last_tick = 0U;
  static const uint8_t msg[] = "cdc heartbeat\r\n";
  USBD_CDC_HandleTypeDef *hcdc;

  if ((HAL_GetTick() - last_tick) < 1000U)
  {
    return;
  }

  last_tick = HAL_GetTick();
  if (hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED)
  {
    return;
  }

  hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
  if ((hcdc == NULL) || (hcdc->TxState != 0U))
  {
    return;
  }

  (void)CDC_Transmit_FS((uint8_t *)msg, (uint16_t)(sizeof(msg) - 1U));
}
