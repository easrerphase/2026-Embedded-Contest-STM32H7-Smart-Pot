#include "control_task.h"

#include <string.h>

#include "app_data.h"
#include "gpio.h"
#include "main.h"
#include "usart.h"

#define CONTROL_TASK_INTERVAL_MS            100U
#define CONTROL_PUMP_PORT                   GPIOB
#define CONTROL_PUMP_PIN                    GPIO_PIN_15
#define CONTROL_PUMP_ON_MS                  3000U
#define CONTROL_SOIL_DRY_THRESHOLD          52000U
#define CONTROL_SOIL_VERY_DRY_THRESHOLD     60000U
#define CONTROL_AIR_DRY_THRESHOLD_X10       700U
#define CONTROL_MIN_WATERING_INTERVAL_MS    60000U
#define CONTROL_BT_RX_BUF_SIZE              48U
#define CONTROL_REPLY_TIMEOUT_MS            100U
#define CONTROL_BT_RX_TIMEOUT_MS            300U
#define CONTROL_BT_RX_DMA_BUF_SIZE          256U

static char s_bt_rx_buf[CONTROL_BT_RX_BUF_SIZE];
static uint8_t s_bt_rx_dma_buf[CONTROL_BT_RX_DMA_BUF_SIZE];
static uint8_t s_bt_rx_len = 0U;
static uint16_t s_bt_rx_dma_read_pos = 0U;
static uint8_t s_manual_water_pending = 0U;
static uint32_t s_pump_start_tick = 0U;
static uint32_t s_bt_rx_last_tick = 0U;

static void Control_Task_SendReply(const char *text)
{
  uint16_t len = 0U;

  if ((text == NULL) || (huart2.Instance != USART2))
  {
    return;
  }

  while ((text[len] != '\0') && (len < 255U))
  {
    len++;
  }

  if (len != 0U)
  {
    (void)HAL_UART_Transmit(&huart2, (uint8_t *)text, len, CONTROL_REPLY_TIMEOUT_MS);
  }
}

static void Control_Task_SetPump(uint8_t on)
{
  uint32_t now = HAL_GetTick();

  HAL_GPIO_WritePin(CONTROL_PUMP_PORT,
                    CONTROL_PUMP_PIN,
                    (on != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);

  g_app_runtime.control.pump_active = (on != 0U) ? 1U : 0U;

  if (on != 0U)
  {
    s_pump_start_tick = now;
    g_app_runtime.control.last_watering_tick = now;
  }
  else
  {
    s_pump_start_tick = 0U;
  }
}

static void Control_Task_NormalizeCommand(char *text)
{
  uint8_t src = 0U;
  uint8_t dst = 0U;
  char ch;

  if (text == NULL)
  {
    return;
  }

  while (text[src] != '\0')
  {
    ch = text[src++];

    if ((ch == ' ') || (ch == '\t'))
    {
      continue;
    }

    if ((ch >= 'a') && (ch <= 'z'))
    {
      ch = (char)(ch - ('a' - 'A'));
    }

    text[dst++] = ch;
  }

  text[dst] = '\0';
}

static void Control_Task_ProcessCommand(char *cmd)
{
  if (cmd == NULL)
  {
    return;
  }

  Control_Task_NormalizeCommand(cmd);
  if (cmd[0] == '\0')
  {
    return;
  }

  if ((strcmp(cmd, "AUTO") == 0) ||
      (strcmp(cmd, "MODE=AUTO") == 0) ||
      (strcmp(cmd, "M=1") == 0))
  {
    g_app_runtime.control.mode_auto = 1U;
    Control_Task_SendReply("OK:MODE=AUTO\r\n");
    return;
  }

  if ((strcmp(cmd, "MANUAL") == 0) ||
      (strcmp(cmd, "MODE=MANUAL") == 0) ||
      (strcmp(cmd, "M=0") == 0))
  {
    g_app_runtime.control.mode_auto = 0U;
    Control_Task_SendReply("OK:MODE=MANUAL\r\n");
    return;
  }

  if ((strcmp(cmd, "WATER") == 0) ||
      (strcmp(cmd, "WATER=1") == 0) ||
      (strcmp(cmd, "PUMP=1") == 0))
  {
    s_manual_water_pending = 1U;
    Control_Task_SendReply("OK:PUMP=ON\r\n");
    return;
  }

  if (strstr(cmd, "MODE=AUTO") != NULL)
  {
    g_app_runtime.control.mode_auto = 1U;
    Control_Task_SendReply("OK:MODE=AUTO\r\n");
  }
  else if (strstr(cmd, "MODE=MANUAL") != NULL)
  {
    g_app_runtime.control.mode_auto = 0U;
    Control_Task_SendReply("OK:MODE=MANUAL\r\n");
  }

  if ((strstr(cmd, "WATER=1") != NULL) || (strstr(cmd, "PUMP=1") != NULL))
  {
    s_manual_water_pending = 1U;
    Control_Task_SendReply("OK:PUMP=ON\r\n");
  }
}

static void Control_Task_PollBluetoothRx(void)
{
  uint32_t now;
  uint16_t dma_write_pos;
  uint8_t rx_byte;

  if ((huart2.Instance != USART2) || (huart2.hdmarx == NULL))
  {
    return;
  }

  now = HAL_GetTick();
  if ((s_bt_rx_len != 0U) &&
      ((now - s_bt_rx_last_tick) >= CONTROL_BT_RX_TIMEOUT_MS))
  {
    s_bt_rx_len = 0U;
  }

  dma_write_pos = (uint16_t)(CONTROL_BT_RX_DMA_BUF_SIZE - __HAL_DMA_GET_COUNTER(huart2.hdmarx));
  if (dma_write_pos >= CONTROL_BT_RX_DMA_BUF_SIZE)
  {
    dma_write_pos = 0U;
  }

  while (s_bt_rx_dma_read_pos != dma_write_pos)
  {
    rx_byte = s_bt_rx_dma_buf[s_bt_rx_dma_read_pos];
    s_bt_rx_dma_read_pos++;
    if (s_bt_rx_dma_read_pos >= CONTROL_BT_RX_DMA_BUF_SIZE)
    {
      s_bt_rx_dma_read_pos = 0U;
    }

    s_bt_rx_last_tick = HAL_GetTick();

    if ((rx_byte == '\r') || (rx_byte == '\n') || (rx_byte == ';'))
    {
      if (s_bt_rx_len != 0U)
      {
        s_bt_rx_buf[s_bt_rx_len] = '\0';
        Control_Task_ProcessCommand(s_bt_rx_buf);
        s_bt_rx_len = 0U;
      }
      continue;
    }

    if ((rx_byte < 32U) || (rx_byte > 126U))
    {
      continue;
    }

    if (s_bt_rx_len < (CONTROL_BT_RX_BUF_SIZE - 1U))
    {
      s_bt_rx_buf[s_bt_rx_len++] = (char)rx_byte;
    }
    else
    {
      s_bt_rx_len = 0U;
    }
  }
}

static uint8_t Control_Task_AutoShouldWater(uint32_t now)
{
  uint8_t soil_ready;
  uint8_t air_ready;
  uint8_t interval_ok = 0U;

  soil_ready = (g_app_runtime.sensor.valid_flags & 0x01U) ? 1U : 0U;
  air_ready = (g_app_runtime.sensor.valid_flags & 0x02U) ? 1U : 0U;

  if (soil_ready == 0U)
  {
    return 0U;
  }

  if (g_app_runtime.control.last_watering_tick == 0U)
  {
    interval_ok = 1U;
  }
  else if ((now - g_app_runtime.control.last_watering_tick) >= CONTROL_MIN_WATERING_INTERVAL_MS)
  {
    interval_ok = 1U;
  }

  if (interval_ok == 0U)
  {
    return 0U;
  }

  if (g_app_runtime.sensor.soil_raw >= CONTROL_SOIL_VERY_DRY_THRESHOLD)
  {
    return 1U;
  }

  if ((air_ready != 0U) &&
      (g_app_runtime.sensor.soil_raw >= CONTROL_SOIL_DRY_THRESHOLD) &&
      (g_app_runtime.sensor.air_humi_x10 <= CONTROL_AIR_DRY_THRESHOLD_X10))
  {
    return 1U;
  }

  return 0U;
}

void Control_Task_Init(void)
{
  g_app_runtime.control.mode_auto = 0U;
  g_app_runtime.control.pump_request = 0U;
  g_app_runtime.control.pump_active = 0U;
  g_app_runtime.control.alarm_flags = 0U;
  g_app_runtime.control.last_decision_tick = 0U;
  g_app_runtime.control.last_watering_tick = 0U;

  s_bt_rx_len = 0U;
  s_bt_rx_dma_read_pos = 0U;
  s_manual_water_pending = 0U;
  s_pump_start_tick = 0U;
  s_bt_rx_last_tick = 0U;
  (void)memset(s_bt_rx_dma_buf, 0, sizeof(s_bt_rx_dma_buf));
  (void)USART2_RxDma_Start(s_bt_rx_dma_buf, (uint16_t)sizeof(s_bt_rx_dma_buf));
  Control_Task_SetPump(0U);
}

void Control_Task_Poll(void)
{
  static uint32_t last_tick = 0U;
  uint32_t now = HAL_GetTick();
  uint8_t manual_request = 0U;
  uint8_t auto_request = 0U;

  Control_Task_PollBluetoothRx();

  if ((g_app_runtime.control.pump_active != 0U) &&
      ((now - s_pump_start_tick) >= CONTROL_PUMP_ON_MS))
  {
    Control_Task_SetPump(0U);
  }

  if ((now - last_tick) < CONTROL_TASK_INTERVAL_MS)
  {
    return;
  }
  last_tick = now;

  g_app_runtime.control.pump_request = 0U;
  g_app_runtime.control.alarm_flags = 0U;

  if ((g_app_runtime.sensor.valid_flags & 0x01U) == 0U)
  {
    g_app_runtime.control.alarm_flags |= 0x01U;
  }

  manual_request = s_manual_water_pending;
  s_manual_water_pending = 0U;

  if (g_app_runtime.control.mode_auto != 0U)
  {
    auto_request = Control_Task_AutoShouldWater(now);
  }

  if ((manual_request != 0U) || (auto_request != 0U) || (g_app_runtime.control.pump_active != 0U))
  {
    g_app_runtime.control.pump_request = 1U;
  }

  if (manual_request != 0U)
  {
    Control_Task_SetPump(1U);
  }
  else if ((auto_request != 0U) &&
           (g_app_runtime.control.pump_active == 0U))
  {
    Control_Task_SetPump(1U);
  }

  g_app_runtime.control.last_decision_tick = now;
}
