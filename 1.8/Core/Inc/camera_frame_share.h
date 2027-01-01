#ifndef CAMERA_FRAME_SHARE_H
#define CAMERA_FRAME_SHARE_H

#include <stdint.h>

#include "leaf_ai_app.h"

#define CAMERA_FRAME_SHARE_SCORE_COUNT  LEAF_AI_CLASS_COUNT

typedef struct
{
  const uint8_t *jpeg;
  uint32_t jpeg_len;
  uint32_t frame_id;
  uint32_t publish_seq;
  uint16_t width;
  uint16_t height;
  uint8_t ai_valid;
  uint8_t ai_class_id;
  uint8_t ai_score;
  uint8_t scores[CAMERA_FRAME_SHARE_SCORE_COUNT];
} CameraFrameShare_Snapshot_t;

void CameraFrameShare_Init(void);
void CameraFrameShare_Publish(const uint8_t *jpeg,
                              uint32_t jpeg_len,
                              uint16_t width,
                              uint16_t height,
                              uint32_t frame_id,
                              uint8_t ai_valid,
                              uint8_t ai_class_id,
                              uint8_t ai_score,
                              const uint8_t *scores,
                              uint8_t score_count);
uint8_t CameraFrameShare_GetLatest(CameraFrameShare_Snapshot_t *snapshot);

#endif /* CAMERA_FRAME_SHARE_H */
