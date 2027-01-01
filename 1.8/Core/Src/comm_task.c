#include "comm_task.h"

#include <stdarg.h>
#include <stdio.h>

#include "app_data.h"
#include "leaf_ai_app.h"
#include "main.h"
#include "usart.h"

#define COMM_TASK_TX_INTERVAL_MS  1000U
#define COMM_TASK_PACKET_MAX_LEN  384U

static uint16_t Comm_Task_AppendText(char *buf, uint16_t buf_size, uint16_t offset, const char *text)
{
  int len;

  if ((buf == NULL) || (text == NULL) || (offset >= buf_size))
  {
    return offset;
  }

  len = snprintf(&buf[offset], (size_t)(buf_size - offset), "%s", text);
  if (len <= 0)
  {
    return offset;
  }

  if ((uint16_t)len >= (uint16_t)(buf_size - offset))
  {
    return (uint16_t)(buf_size - 1U);
  }

  return (uint16_t)(offset + (uint16_t)len);
}

static uint16_t Comm_Task_AppendFormat(char *buf, uint16_t buf_size, uint16_t offset, const char *fmt, ...)
{
  int len;
  va_list args;

  if ((buf == NULL) || (fmt == NULL) || (offset >= buf_size))
  {
    return offset;
  }

  va_start(args, fmt);
  len = vsnprintf(&buf[offset], (size_t)(buf_size - offset), fmt, args);
  va_end(args);

  if (len <= 0)
  {
    return offset;
  }

  if ((uint16_t)len >= (uint16_t)(buf_size - offset))
  {
    return (uint16_t)(buf_size - 1U);
  }

  return (uint16_t)(offset + (uint16_t)len);
}

static uint16_t Comm_Task_BuildPacket(char *buf, uint16_t buf_size)
{
  uint16_t len = 0U;
  uint8_t i;
  uint32_t total_seconds;
  uint32_t hours;
  uint32_t minutes;
  uint32_t seconds;
  uint32_t water_gap_seconds;
  int16_t temp_x10;
  uint16_t humi_x10;

  if ((buf == NULL) || (buf_size == 0U))
  {
    return 0U;
  }

  total_seconds = g_app_runtime.sensor.light_on_time_ms / 1000U;
  hours = total_seconds / 3600U;
  minutes = (total_seconds % 3600U) / 60U;
  seconds = total_seconds % 60U;
  water_gap_seconds = (g_app_runtime.control.last_watering_tick == 0U)
                    ? 0U
                    : ((HAL_GetTick() - g_app_runtime.control.last_watering_tick) / 1000U);
  temp_x10 = g_app_runtime.sensor.air_temp_x10;
  humi_x10 = g_app_runtime.sensor.air_humi_x10;

  len = Comm_Task_AppendText(buf, buf_size, len, "ai_scores=");
  for (i = 0U; i < LEAF_AI_CLASS_COUNT; i++)
  {
    len = Comm_Task_AppendFormat(buf,
                                 buf_size,
                                 len,
                                 "%s:%u",
                                 LeafAI_ClassName(i),
                                 (unsigned int)g_app_runtime.ai.scores[i]);
    if ((uint8_t)(i + 1U) < LEAF_AI_CLASS_COUNT)
    {
      len = Comm_Task_AppendText(buf, buf_size, len, ",");
    }
  }
  len = Comm_Task_AppendText(buf, buf_size, len, "\r\n");

  len = Comm_Task_AppendFormat(buf,
                               buf_size,
                               len,
                               "seq=%lu,mode=%s,warning=%u,pump_req=%u,pump_on=%u,water_gap_s=%lu,light=%u,soil=%u,temp=%d.%dC,humi=%u.%u%%,light_time=%02lu:%02lu:%02lu,ai_valid=%u,ai_idx=%u,ai_name=%s,ai_score=%u\r\n",
                               (unsigned long)g_app_runtime.comm.packet_seq,
                               (g_app_runtime.control.mode_auto != 0U) ? "AUTO" : "MANUAL",
                               (unsigned int)g_app_runtime.sensor.water_level_state,
                               (unsigned int)g_app_runtime.control.pump_request,
                               (unsigned int)g_app_runtime.control.pump_active,
                               (unsigned long)water_gap_seconds,
                               (unsigned int)g_app_runtime.sensor.light_raw,
                               (unsigned int)g_app_runtime.sensor.soil_raw,
                               (int)(temp_x10 / 10),
                               (temp_x10 >= 0) ? (int)(temp_x10 % 10) : (int)((-temp_x10) % 10),
                               (unsigned int)(humi_x10 / 10U),
                               (unsigned int)(humi_x10 % 10U),
                               (unsigned long)hours,
                               (unsigned long)minutes,
                               (unsigned long)seconds,
                               (unsigned int)g_app_runtime.ai.valid,
                               (unsigned int)g_app_runtime.ai.class_id,
                               LeafAI_ClassName(g_app_runtime.ai.class_id),
                               (unsigned int)g_app_runtime.ai.score);

  return len;
}

void Comm_Task_Init(void)
{
  g_app_runtime.comm.packet_seq = 0U;
  g_app_runtime.comm.last_tx_tick = 0U;
  g_app_runtime.comm.last_tx_bytes = 0U;
  g_app_runtime.comm.tx_enabled = 1U;
  g_app_runtime.comm.last_tx_status = 0U;
}

void Comm_Task_Poll(void)
{
  static uint32_t last_tick = 0U;
  char packet[COMM_TASK_PACKET_MAX_LEN];
  uint16_t len;
  uint32_t now = HAL_GetTick();

  if (g_app_runtime.comm.tx_enabled == 0U)
  {
    return;
  }

  if ((now - last_tick) < COMM_TASK_TX_INTERVAL_MS)
  {
    return;
  }
  last_tick = now;

  if (huart1.Instance != USART1)
  {
    g_app_runtime.comm.last_tx_status = 0U;
    return;
  }

  len = Comm_Task_BuildPacket(packet, (uint16_t)sizeof(packet));
  if (len == 0U)
  {
    g_app_runtime.comm.last_tx_status = 0U;
    return;
  }

  if (HAL_UART_Transmit(&huart1, (uint8_t *)packet, len, 100U) == HAL_OK)
  {
    g_app_runtime.comm.packet_seq++;
    g_app_runtime.comm.last_tx_tick = now;
    g_app_runtime.comm.last_tx_bytes = len;
    g_app_runtime.comm.last_tx_status = 1U;
  }
  else
  {
    g_app_runtime.comm.last_tx_status = 0U;
  }
}
