#include "camera_frame_share.h"

static CameraFrameShare_Snapshot_t s_latest_frame = {0};

void CameraFrameShare_Init(void)
{
  s_latest_frame.jpeg = (const uint8_t *)0;
  s_latest_frame.jpeg_len = 0U;
  s_latest_frame.frame_id = 0U;
  s_latest_frame.publish_seq = 0U;
  s_latest_frame.width = 0U;
  s_latest_frame.height = 0U;
  s_latest_frame.ai_valid = 0U;
  s_latest_frame.ai_class_id = 0U;
  s_latest_frame.ai_score = 0U;

  for (uint8_t i = 0U; i < CAMERA_FRAME_SHARE_SCORE_COUNT; i++)
  {
    s_latest_frame.scores[i] = 0U;
  }
}

void CameraFrameShare_Publish(const uint8_t *jpeg,
                              uint32_t jpeg_len,
                              uint16_t width,
                              uint16_t height,
                              uint32_t frame_id,
                              uint8_t ai_valid,
                              uint8_t ai_class_id,
                              uint8_t ai_score,
                              const uint8_t *scores,
                              uint8_t score_count)
{
  uint8_t i;

  if ((jpeg == (const uint8_t *)0) || (jpeg_len == 0U))
  {
    return;
  }

  s_latest_frame.jpeg = jpeg;
  s_latest_frame.jpeg_len = jpeg_len;
  s_latest_frame.frame_id = frame_id;
  s_latest_frame.publish_seq++;
  s_latest_frame.width = width;
  s_latest_frame.height = height;
  s_latest_frame.ai_valid = ai_valid;
  s_latest_frame.ai_class_id = ai_class_id;
  s_latest_frame.ai_score = ai_score;

  for (i = 0U; i < CAMERA_FRAME_SHARE_SCORE_COUNT; i++)
  {
    if ((scores != (const uint8_t *)0) && (i < score_count))
    {
      s_latest_frame.scores[i] = scores[i];
    }
    else
    {
      s_latest_frame.scores[i] = 0U;
    }
  }
}

uint8_t CameraFrameShare_GetLatest(CameraFrameShare_Snapshot_t *snapshot)
{
  if ((snapshot == (CameraFrameShare_Snapshot_t *)0) ||
      (s_latest_frame.jpeg == (const uint8_t *)0) ||
      (s_latest_frame.jpeg_len == 0U))
  {
    return 0U;
  }

  *snapshot = s_latest_frame;
  return 1U;
}
