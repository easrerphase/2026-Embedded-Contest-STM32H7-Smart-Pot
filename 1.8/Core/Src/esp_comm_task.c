#include "esp_comm_task.h"

#include <stdio.h>
#include <string.h>

#include "app_data.h"
#include "camera_frame_share.h"
#include "leaf_ai_app.h"
#include "main.h"
#include "ov2640_config.h"
#include "sensor_task.h"
#include "usart.h"

#define ESP_COMM_TASK_JSON_INTERVAL_MS       2000U
#define ESP_COMM_TASK_IMAGE_INTERVAL_MS      10000U
#define ESP_COMM_TASK_JSON_PACKET_MAX_LEN    384U
#define ESP_COMM_TASK_IMAGE_CHUNK_BYTES      512U
#define ESP_COMM_TASK_IMAGE_HEADER_BYTES     12U
#define ESP_COMM_TASK_IMAGE_BEGIN_BYTES      (12U + CAMERA_FRAME_SHARE_SCORE_COUNT)
#define ESP_COMM_TASK_IMAGE_END_BYTES        6U
#define ESP_COMM_TASK_IMAGE_PACKET_MAX_LEN   (ESP_COMM_TASK_IMAGE_HEADER_BYTES + ESP_COMM_TASK_IMAGE_CHUNK_BYTES)
#define ESP_COMM_TASK_TYPE_IMG_BEGIN         0xB1U
#define ESP_COMM_TASK_TYPE_IMG_DATA          0xB2U
#define ESP_COMM_TASK_TYPE_IMG_END           0xB3U
#define ESP_COMM_TASK_SOF0                   0x55U
#define ESP_COMM_TASK_SOF1                   0xAAU
#define ESP_COMM_TASK_TX_TIMEOUT_MS          100U

typedef enum
{
  ESP_COMM_IMAGE_IDLE = 0,
  ESP_COMM_IMAGE_SEND_BEGIN,
  ESP_COMM_IMAGE_SEND_DATA,
  ESP_COMM_IMAGE_SEND_END
} ESPComm_ImageState_t;

static uint8_t s_tx_enabled = 0U;
static uint32_t s_tx_number = 0U;
static uint32_t s_last_json_tick = 0U;
static uint32_t s_last_image_start_tick = 0U;
static uint32_t s_last_image_publish_seq = 0U;
static ESPComm_ImageState_t s_image_state = ESP_COMM_IMAGE_IDLE;
static uint8_t s_image_buf[OV2640_JPEG_MAX_BYTES] __attribute__((section(".RAM_SDRAM"), aligned(32)));
static uint32_t s_image_len = 0U;
static uint32_t s_image_frame_id = 0U;
static uint32_t s_image_publish_seq = 0U;
static uint32_t s_image_offset = 0U;
static uint16_t s_image_width = 0U;
static uint16_t s_image_height = 0U;
static uint16_t s_image_packet_index = 0U;
static uint8_t s_image_ai_valid = 0U;
static uint8_t s_image_ai_class_id = 0U;
static uint8_t s_image_ai_score = 0U;
static uint8_t s_image_scores[CAMERA_FRAME_SHARE_SCORE_COUNT] = {0};

static void ESPComm_Task_SyncAiFromLatestFrame(void)
{
  CameraFrameShare_Snapshot_t snapshot;
  uint8_t i;

  if (CameraFrameShare_GetLatest(&snapshot) == 0U)
  {
    return;
  }

  g_app_runtime.ai.frame_count = snapshot.publish_seq;
  g_app_runtime.ai.valid = snapshot.ai_valid;
  g_app_runtime.ai.class_id = snapshot.ai_class_id;
  g_app_runtime.ai.score = snapshot.ai_score;
  for (i = 0U; i < CAMERA_FRAME_SHARE_SCORE_COUNT; i++)
  {
    g_app_runtime.ai.scores[i] = snapshot.scores[i];
  }
}

static uint16_t ESPComm_Task_RawToPercentX10(uint16_t raw)
{
  uint32_t percent_x10;

  percent_x10 = ((uint32_t)(65535U - raw) * 1000U) + (65535U / 2U);
  percent_x10 /= 65535U;
  if (percent_x10 > 1000U)
  {
    percent_x10 = 1000U;
  }

  return (uint16_t)percent_x10;
}

static uint16_t ESPComm_Task_BuildJson(char *buf, uint16_t buf_size)
{
  int len;
  const char *temp_sign;
  unsigned int temp_abs_x10;
  unsigned int temp_int;
  unsigned int temp_frac;
  uint16_t light_percent_x10;
  uint16_t soil_percent_x10;
  unsigned int humi_int;
  unsigned int humi_frac;

  if ((buf == NULL) || (buf_size == 0U))
  {
    return 0U;
  }

  ESPComm_Task_SyncAiFromLatestFrame();

  temp_sign = (g_app_runtime.sensor.air_temp_x10 < 0) ? "-" : "";
  temp_abs_x10 = (g_app_runtime.sensor.air_temp_x10 < 0)
               ? (unsigned int)(-g_app_runtime.sensor.air_temp_x10)
               : (unsigned int)g_app_runtime.sensor.air_temp_x10;
  temp_int = temp_abs_x10 / 10U;
  temp_frac = temp_abs_x10 % 10U;
  light_percent_x10 = ESPComm_Task_RawToPercentX10(g_app_runtime.sensor.light_raw);
  soil_percent_x10 = ESPComm_Task_RawToPercentX10(g_app_runtime.sensor.soil_raw);
  humi_int = (unsigned int)(g_app_runtime.sensor.air_humi_x10 / 10U);
  humi_frac = (unsigned int)(g_app_runtime.sensor.air_humi_x10 % 10U);

  len = snprintf(buf,
                 buf_size,
                 "{\"number\":%lu,\"frame_id\":%lu,\"mode\":\"%s\",\"warning\":%u,\"pump_on\":%u,\"light\":%u.%u,"
                 "\"soil\":%u.%u,\"temp\":%s%u.%u,\"humi\":%u.%u,\"ai_valid\":%u,"
                 "\"ai_name\":\"%s\",\"ai_score\":%u,\"scores\":[%u,%u,%u,%u]}\r\n",
                 (unsigned long)s_tx_number,
                 (unsigned long)g_app_runtime.ai.frame_count,
                 (g_app_runtime.control.mode_auto != 0U) ? "AUTO" : "MANUAL",
                 (unsigned int)g_app_runtime.sensor.water_level_state,
                 (unsigned int)g_app_runtime.control.pump_active,
                 (unsigned int)(light_percent_x10 / 10U),
                 (unsigned int)(light_percent_x10 % 10U),
                 (unsigned int)(soil_percent_x10 / 10U),
                 (unsigned int)(soil_percent_x10 % 10U),
                 temp_sign,
                 temp_int,
                 temp_frac,
                 humi_int,
                 humi_frac,
                 (unsigned int)g_app_runtime.ai.valid,
                 LeafAI_ClassName(g_app_runtime.ai.class_id),
                 (unsigned int)g_app_runtime.ai.score,
                 (unsigned int)g_app_runtime.ai.scores[0],
                 (unsigned int)g_app_runtime.ai.scores[1],
                 (unsigned int)g_app_runtime.ai.scores[2],
                 (unsigned int)g_app_runtime.ai.scores[3]);
  if (len <= 0)
  {
    return 0U;
  }

  if ((uint16_t)len >= buf_size)
  {
    return (uint16_t)(buf_size - 1U);
  }

  return (uint16_t)len;
}

static void ESPComm_Task_WriteU16LE(uint8_t *buf, uint16_t value)
{
  buf[0] = (uint8_t)(value & 0xFFU);
  buf[1] = (uint8_t)((value >> 8) & 0xFFU);
}

static void ESPComm_Task_WriteU32LE(uint8_t *buf, uint32_t value)
{
  buf[0] = (uint8_t)(value & 0xFFU);
  buf[1] = (uint8_t)((value >> 8) & 0xFFU);
  buf[2] = (uint8_t)((value >> 16) & 0xFFU);
  buf[3] = (uint8_t)((value >> 24) & 0xFFU);
}

static uint16_t ESPComm_Task_BuildImageHeader(uint8_t *buf,
                                              uint8_t type,
                                              uint32_t frame_id,
                                              uint16_t packet_index,
                                              uint16_t payload_len)
{
  if (buf == NULL)
  {
    return 0U;
  }

  buf[0] = ESP_COMM_TASK_SOF0;
  buf[1] = ESP_COMM_TASK_SOF1;
  buf[2] = type;
  buf[3] = 0U;
  ESPComm_Task_WriteU32LE(&buf[4], frame_id);
  ESPComm_Task_WriteU16LE(&buf[8], packet_index);
  ESPComm_Task_WriteU16LE(&buf[10], payload_len);

  return ESP_COMM_TASK_IMAGE_HEADER_BYTES;
}

static HAL_StatusTypeDef ESPComm_Task_SendBytes(const uint8_t *buf, uint16_t len)
{
  if ((buf == NULL) || (len == 0U) || (huart2.Instance != USART2))
  {
    return HAL_ERROR;
  }

  return HAL_UART_Transmit(&huart2, (uint8_t *)buf, len, ESP_COMM_TASK_TX_TIMEOUT_MS);
}

static uint8_t ESPComm_Task_StartImageTx(uint32_t now)
{
  CameraFrameShare_Snapshot_t snapshot;

  if (s_image_state != ESP_COMM_IMAGE_IDLE)
  {
    return 0U;
  }

  if (CameraFrameShare_GetLatest(&snapshot) == 0U)
  {
    return 0U;
  }

  if (snapshot.publish_seq == s_last_image_publish_seq)
  {
    return 0U;
  }

  if ((snapshot.jpeg_len == 0U) || (snapshot.jpeg_len > (uint32_t)sizeof(s_image_buf)))
  {
    return 0U;
  }

  memcpy(s_image_buf, snapshot.jpeg, (size_t)snapshot.jpeg_len);

  s_image_len = snapshot.jpeg_len;
  s_image_frame_id = snapshot.frame_id;
  s_image_publish_seq = snapshot.publish_seq;
  s_image_width = snapshot.width;
  s_image_height = snapshot.height;
  s_image_offset = 0U;
  s_image_packet_index = 0U;
  s_image_ai_valid = snapshot.ai_valid;
  s_image_ai_class_id = snapshot.ai_class_id;
  s_image_ai_score = snapshot.ai_score;
  memcpy(s_image_scores, snapshot.scores, sizeof(s_image_scores));

  s_last_image_start_tick = now;
  s_image_state = ESP_COMM_IMAGE_SEND_BEGIN;
  return 1U;
}

static uint8_t ESPComm_Task_SendImageBegin(void)
{
  uint8_t packet[ESP_COMM_TASK_IMAGE_HEADER_BYTES + ESP_COMM_TASK_IMAGE_BEGIN_BYTES];
  uint16_t len;

  len = ESPComm_Task_BuildImageHeader(packet,
                                      ESP_COMM_TASK_TYPE_IMG_BEGIN,
                                      s_image_frame_id,
                                      0U,
                                      ESP_COMM_TASK_IMAGE_BEGIN_BYTES);
  ESPComm_Task_WriteU16LE(&packet[len + 0U], s_image_width);
  ESPComm_Task_WriteU16LE(&packet[len + 2U], s_image_height);
  ESPComm_Task_WriteU32LE(&packet[len + 4U], s_image_len);
  packet[len + 8U] = s_image_ai_valid;
  packet[len + 9U] = s_image_ai_class_id;
  packet[len + 10U] = s_image_ai_score;
  packet[len + 11U] = CAMERA_FRAME_SHARE_SCORE_COUNT;
  memcpy(&packet[len + 12U], s_image_scores, CAMERA_FRAME_SHARE_SCORE_COUNT);
  len = (uint16_t)(len + ESP_COMM_TASK_IMAGE_BEGIN_BYTES);

  if (ESPComm_Task_SendBytes(packet, len) != HAL_OK)
  {
    return 0U;
  }

  s_image_state = ESP_COMM_IMAGE_SEND_DATA;
  return 1U;
}

static uint8_t ESPComm_Task_SendImageData(void)
{
  uint8_t packet[ESP_COMM_TASK_IMAGE_PACKET_MAX_LEN];
  uint16_t payload_len;
  uint16_t len;

  if (s_image_offset >= s_image_len)
  {
    s_image_state = ESP_COMM_IMAGE_SEND_END;
    return 1U;
  }

  payload_len = (uint16_t)((s_image_len - s_image_offset) > ESP_COMM_TASK_IMAGE_CHUNK_BYTES
                         ? ESP_COMM_TASK_IMAGE_CHUNK_BYTES
                         : (s_image_len - s_image_offset));

  len = ESPComm_Task_BuildImageHeader(packet,
                                      ESP_COMM_TASK_TYPE_IMG_DATA,
                                      s_image_frame_id,
                                      s_image_packet_index,
                                      payload_len);
  memcpy(&packet[len], &s_image_buf[s_image_offset], payload_len);
  len = (uint16_t)(len + payload_len);

  if (ESPComm_Task_SendBytes(packet, len) != HAL_OK)
  {
    return 0U;
  }

  s_image_offset += payload_len;
  s_image_packet_index++;

  if (s_image_offset >= s_image_len)
  {
    s_image_state = ESP_COMM_IMAGE_SEND_END;
  }

  return 1U;
}

static uint8_t ESPComm_Task_SendImageEnd(void)
{
  uint8_t packet[ESP_COMM_TASK_IMAGE_HEADER_BYTES + ESP_COMM_TASK_IMAGE_END_BYTES];
  uint16_t len;

  len = ESPComm_Task_BuildImageHeader(packet,
                                      ESP_COMM_TASK_TYPE_IMG_END,
                                      s_image_frame_id,
                                      s_image_packet_index,
                                      ESP_COMM_TASK_IMAGE_END_BYTES);
  ESPComm_Task_WriteU16LE(&packet[len + 0U], s_image_packet_index);
  ESPComm_Task_WriteU32LE(&packet[len + 2U], s_image_len);
  len = (uint16_t)(len + ESP_COMM_TASK_IMAGE_END_BYTES);

  if (ESPComm_Task_SendBytes(packet, len) != HAL_OK)
  {
    return 0U;
  }

  s_last_image_publish_seq = s_image_publish_seq;
  s_image_state = ESP_COMM_IMAGE_IDLE;
  return 1U;
}

static void ESPComm_Task_PollImageTx(void)
{
  switch (s_image_state)
  {
    case ESP_COMM_IMAGE_SEND_BEGIN:
      (void)ESPComm_Task_SendImageBegin();
      break;

    case ESP_COMM_IMAGE_SEND_DATA:
      (void)ESPComm_Task_SendImageData();
      break;

    case ESP_COMM_IMAGE_SEND_END:
      (void)ESPComm_Task_SendImageEnd();
      break;

    case ESP_COMM_IMAGE_IDLE:
    default:
      break;
  }
}

void ESPComm_Task_Init(void)
{
  s_tx_enabled = 1U;
  s_tx_number = 0U;
  s_last_json_tick = 0U;
  s_last_image_start_tick = 0U;
  s_last_image_publish_seq = 0U;
  s_image_state = ESP_COMM_IMAGE_IDLE;
  s_image_len = 0U;
  s_image_frame_id = 0U;
  s_image_publish_seq = 0U;
  s_image_offset = 0U;
  s_image_width = 0U;
  s_image_height = 0U;
  s_image_packet_index = 0U;
  s_image_ai_valid = 0U;
  s_image_ai_class_id = 0U;
  s_image_ai_score = 0U;
  memset(s_image_scores, 0, sizeof(s_image_scores));
}

void ESPComm_Task_Poll(void)
{
  char packet[ESP_COMM_TASK_JSON_PACKET_MAX_LEN];
  uint16_t len;
  uint32_t now = HAL_GetTick();

  if (s_tx_enabled == 0U)
  {
    return;
  }

  if (huart2.Instance != USART2)
  {
    return;
  }

  if (s_image_state != ESP_COMM_IMAGE_IDLE)
  {
    ESPComm_Task_PollImageTx();
    return;
  }

  if (((now - s_last_image_start_tick) >= ESP_COMM_TASK_IMAGE_INTERVAL_MS) &&
      (ESPComm_Task_StartImageTx(now) != 0U))
  {
    ESPComm_Task_PollImageTx();
    return;
  }

  if ((now - s_last_json_tick) < ESP_COMM_TASK_JSON_INTERVAL_MS)
  {
    return;
  }

  len = ESPComm_Task_BuildJson(packet, (uint16_t)sizeof(packet));
  if (len == 0U)
  {
    return;
  }

  if (HAL_UART_Transmit(&huart2, (uint8_t *)packet, len, ESP_COMM_TASK_TX_TIMEOUT_MS) == HAL_OK)
  {
    s_tx_number++;
    s_last_json_tick = now;
  }
}
