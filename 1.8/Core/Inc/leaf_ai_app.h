#ifndef __LEAF_AI_APP_H
#define __LEAF_AI_APP_H

#include "main.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LEAF_AI_INPUT_WIDTH       224U
#define LEAF_AI_INPUT_HEIGHT      224U
#define LEAF_AI_INPUT_CHANNELS    3U
#define LEAF_AI_CLASS_COUNT       4U
#define LEAF_AI_CURL_THRESHOLD    50U
#define LEAF_AI_DOT_THRESHOLD     55U
#define LEAF_AI_YELLOW_THRESHOLD  70U
typedef enum
{
  LEAF_AI_STATUS_OK = 0,
  LEAF_AI_STATUS_NOT_READY,
  LEAF_AI_STATUS_DECODE_UNAVAILABLE,
  LEAF_AI_STATUS_DECODE_FAILED,
  LEAF_AI_STATUS_RUN_FAILED
} LeafAI_Status;

typedef struct
{
  uint8_t class_index;
  uint8_t score;
  uint8_t confidence;
  uint8_t scores[LEAF_AI_CLASS_COUNT];
  uint8_t confidences[LEAF_AI_CLASS_COUNT];
} LeafAI_Result;

void LeafAI_Init(void);
uint8_t LeafAI_IsReady(void);
LeafAI_Status LeafAI_RunOnJpeg(const uint8_t *jpeg, uint32_t jpeg_len, LeafAI_Result *result);
LeafAI_Status LeafAI_DecodeAndPreprocessTest(const uint8_t *jpeg,
                                             uint32_t jpeg_len,
                                             uint16_t *decoded_width,
                                             uint16_t *decoded_height);
void LeafAI_PreprocessRgb565ToRgb888Input(const uint16_t *src,
                                          uint16_t src_width,
                                          uint16_t src_height,
                                          uint8_t *dst);
const char *LeafAI_ClassName(uint8_t class_index);

/*
 * Provide this function from a JPEG decoder module.
 * It should decode the JPEG into RGB565 pixels and write width/height.
 * Return 1 on success, 0 on failure/unavailable.
 */
uint8_t LeafAI_DecodeJpegToRgb565(const uint8_t *jpeg,
                                  uint32_t jpeg_len,
                                  uint16_t *rgb565,
                                  uint16_t *width,
                                  uint16_t *height);

#ifdef __cplusplus
}
#endif

#endif
