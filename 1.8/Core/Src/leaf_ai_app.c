#include "leaf_ai_app.h"
#include "ov2640_config.h"
#include "qspi_ai_flash.h"
#include "sdram_app.h"
#include <stdio.h>
#include <string.h>

#if (LEAF_AI_ENABLE != 0U)
#if defined(__has_include)
#if __has_include("yolo.h") && __has_include("yolo_data.h") && __has_include("ai_platform.h")
#define LEAF_AI_HAS_NETWORK 1
#include "ai_platform.h"
#include "yolo.h"
#include "yolo_data.h"
#else
#define LEAF_AI_HAS_NETWORK 0
#endif
#else
#define LEAF_AI_HAS_NETWORK 0
#endif
#else
#define LEAF_AI_HAS_NETWORK 0
#endif

#define LEAF_AI_RGB565_BUFFER_ADDR   (SDRAM_BASE_ADDR + (2U * 1024U * 1024U))
#define LEAF_AI_RGB565_MAX_PIXELS    (800U * 600U)
#define LEAF_AI_TEST_MAX_PIXELS      (LEAF_AI_INPUT_WIDTH * LEAF_AI_INPUT_HEIGHT)
#define LEAF_AI_INPUT_BYTES          (LEAF_AI_INPUT_WIDTH * LEAF_AI_INPUT_HEIGHT * LEAF_AI_INPUT_CHANNELS)
#define LEAF_AI_YOLO_CHANNELS        (4U + LEAF_AI_CLASS_COUNT)
#define LEAF_AI_YOLO_ANCHORS         1029U
#define LEAF_AI_YOLO_CLASS_OFFSET    4U
#define LEAF_AI_DISEASE_CLASS_FIRST  1U
#define LEAF_AI_YOLO_TOPK            8U
#define LEAF_AI_YOLO_MARGIN_GAIN     4U
#if (LEAF_AI_HAS_NETWORK != 0)
#define LEAF_AI_OUTPUT_BYTES         AI_YOLO_OUT_1_SIZE_BYTES
#else
#define LEAF_AI_OUTPUT_BYTES         LEAF_AI_CLASS_COUNT
#endif

static uint8_t leaf_ai_input[LEAF_AI_INPUT_BYTES]
  __attribute__((section(".ai_sdram_buffer"), aligned(32)));
static uint8_t leaf_ai_output[LEAF_AI_OUTPUT_BYTES]
  __attribute__((section(".ai_sdram_buffer"), aligned(32)));
static uint8_t leaf_ai_ready = 0U;

static const char * const leaf_ai_class_names[LEAF_AI_CLASS_COUNT] =
{
  "normal_leaf",
  "curl",
  "dot",
  "yellow"
};

#if (LEAF_AI_DECODE_AFTER_SEND_TEST != 0U)
static uint16_t leaf_ai_test_rgb565[LEAF_AI_TEST_MAX_PIXELS]
  __attribute__((section(".ai_internal_d2_buffer"), aligned(32)));
static uint8_t leaf_ai_test_input[LEAF_AI_INPUT_WIDTH * LEAF_AI_INPUT_HEIGHT * LEAF_AI_INPUT_CHANNELS]
  __attribute__((section(".ai_internal_d1_buffer"), aligned(32)));
#endif

#if (LEAF_AI_HAS_NETWORK != 0)
static ai_handle leaf_ai_network = AI_HANDLE_NULL;
AI_ALIGNED(32)
static ai_u8 leaf_ai_activations[AI_YOLO_DATA_ACTIVATION_1_SIZE]
  __attribute__((section(".ai_sdram_buffer")));
#if (LEAF_AI_USE_QSPI_WEIGHTS != 0U)
AI_ALIGNED(32)
static ai_u8 leaf_ai_weights[AI_YOLO_DATA_WEIGHTS_SIZE]
  __attribute__((section(".ai_sdram_buffer")));
#endif
#endif

static void leaf_ai_allow_unaligned_access(const char *tag)
{
  uint32_t ccr_before = SCB->CCR;

  if ((SCB->CCR & SCB_CCR_UNALIGN_TRP_Msk) != 0U)
  {
    SCB->CCR &= ~SCB_CCR_UNALIGN_TRP_Msk;
    __DSB();
    __ISB();
  }

  printf("leaf ai ccr %s before=0x%08lX after=0x%08lX\r\n",
         tag,
         (unsigned long)ccr_before,
         (unsigned long)SCB->CCR);
}

static void leaf_ai_clean_invalidate_cache(const void *addr, uint32_t len)
{
  uint32_t start;
  uint32_t end;

  if (((SCB->CCR & SCB_CCR_DC_Msk) == 0U) || (addr == NULL) || (len == 0U))
  {
    return;
  }

  start = (uint32_t)addr & ~31U;
  end = ((uint32_t)addr + len + 31U) & ~31U;
  SCB_CleanInvalidateDCache_by_Addr((uint32_t *)start, (int32_t)(end - start));
}

static uint8_t leaf_ai_probe_region32(const char *tag, volatile uint32_t *base, uint32_t words)
{
  uint32_t backup[8];
  uint32_t count = (words > 8U) ? 8U : words;

  if ((tag == NULL) || (base == NULL) || (count == 0U))
  {
    printf("leaf ai probe bad args\r\n");
    return 0U;
  }

  printf("leaf ai probe %s addr=%p words=%lu\r\n",
         tag,
         (const void *)base,
         (unsigned long)count);

  for (uint32_t i = 0U; i < count; ++i)
  {
    backup[i] = base[i];
  }

  for (uint32_t i = 0U; i < count; ++i)
  {
    uint32_t pattern = 0xA5000000UL ^ (i * 0x11111111UL);
    base[i] = pattern;
  }

  for (uint32_t i = 0U; i < count; ++i)
  {
    uint32_t pattern = 0xA5000000UL ^ (i * 0x11111111UL);
    uint32_t value = base[i];
    if (value != pattern)
    {
      printf("leaf ai probe %s fail idx=%lu exp=0x%08lX got=0x%08lX\r\n",
             tag,
             (unsigned long)i,
             (unsigned long)pattern,
             (unsigned long)value);
      for (uint32_t j = 0U; j < count; ++j)
      {
        base[j] = backup[j];
      }
      return 0U;
    }
  }

  for (uint32_t i = 0U; i < count; ++i)
  {
    base[i] = backup[i];
  }

  printf("leaf ai probe %s ok\r\n", tag);
  return 1U;
}

static uint8_t leaf_ai_score_to_confidence(uint8_t score)
{
  return (uint8_t)(((uint32_t)score * 100U + 127U) / 255U);
}

static uint8_t leaf_ai_margin_to_confidence(uint8_t margin)
{
  uint32_t amplified = (uint32_t)margin * LEAF_AI_YOLO_MARGIN_GAIN;

  if (amplified > 255U)
  {
    amplified = 255U;
  }

  return leaf_ai_score_to_confidence((uint8_t)amplified);
}

static void leaf_ai_topk_insert(uint8_t *top_values, uint8_t value)
{
  for (uint32_t i = 0U; i < LEAF_AI_YOLO_TOPK; ++i)
  {
    if (value > top_values[i])
    {
      for (uint32_t j = LEAF_AI_YOLO_TOPK - 1U; j > i; --j)
      {
        top_values[j] = top_values[j - 1U];
      }
      top_values[i] = value;
      break;
    }
  }
}

static uint8_t leaf_ai_topk_average(const uint8_t *top_values)
{
  uint32_t sum = 0U;

  for (uint32_t i = 0U; i < LEAF_AI_YOLO_TOPK; ++i)
  {
    sum += top_values[i];
  }

  return (uint8_t)((sum + (LEAF_AI_YOLO_TOPK / 2U)) / LEAF_AI_YOLO_TOPK);
}

static void leaf_ai_postprocess_yolo(LeafAI_Result *result)
{
  uint32_t disease_sum_interleaved = 0U;
  uint32_t disease_sum_planar = 0U;
  uint8_t use_planar = 0U;
  uint8_t top_values[LEAF_AI_CLASS_COUNT][LEAF_AI_YOLO_TOPK] = { 0 };

  memset(result, 0, sizeof(*result));

  if (LEAF_AI_OUTPUT_BYTES < (LEAF_AI_YOLO_CHANNELS * LEAF_AI_YOLO_ANCHORS))
  {
    printf("yolo output size mismatch bytes=%lu need=%lu\r\n",
           (unsigned long)LEAF_AI_OUTPUT_BYTES,
           (unsigned long)(LEAF_AI_YOLO_CHANNELS * LEAF_AI_YOLO_ANCHORS));
    return;
  }

  for (uint32_t cls = 0U; cls < LEAF_AI_CLASS_COUNT; ++cls)
  {
    uint8_t interleaved_best = 0U;
    uint8_t planar_best = 0U;

    for (uint32_t anchor = 0U; anchor < LEAF_AI_YOLO_ANCHORS; ++anchor)
    {
      uint8_t interleaved_score =
        leaf_ai_output[(anchor * LEAF_AI_YOLO_CHANNELS) + LEAF_AI_YOLO_CLASS_OFFSET + cls];
      uint8_t planar_score =
        leaf_ai_output[((LEAF_AI_YOLO_CLASS_OFFSET + cls) * LEAF_AI_YOLO_ANCHORS) + anchor];

      if (interleaved_score > interleaved_best)
      {
        interleaved_best = interleaved_score;
      }
      if (planar_score > planar_best)
      {
        planar_best = planar_score;
      }
    }

    if (cls >= LEAF_AI_DISEASE_CLASS_FIRST)
    {
      disease_sum_interleaved += interleaved_best;
      disease_sum_planar += planar_best;
    }

    result->scores[cls] = interleaved_best;
    result->confidences[cls] = leaf_ai_score_to_confidence(interleaved_best);
  }

  use_planar = ((disease_sum_interleaved == 0U) && (disease_sum_planar != 0U)) ? 1U : 0U;

  for (uint32_t anchor = 0U; anchor < LEAF_AI_YOLO_ANCHORS; ++anchor)
  {
    uint8_t normal_score;

    if (use_planar != 0U)
    {
      normal_score = leaf_ai_output[(LEAF_AI_YOLO_CLASS_OFFSET * LEAF_AI_YOLO_ANCHORS) + anchor];
    }
    else
    {
      normal_score = leaf_ai_output[(anchor * LEAF_AI_YOLO_CHANNELS) + LEAF_AI_YOLO_CLASS_OFFSET];
    }

    for (uint32_t cls = LEAF_AI_DISEASE_CLASS_FIRST; cls < LEAF_AI_CLASS_COUNT; ++cls)
    {
      uint8_t disease_score;
      uint8_t margin = 0U;

      if (use_planar != 0U)
      {
        disease_score =
          leaf_ai_output[((LEAF_AI_YOLO_CLASS_OFFSET + cls) * LEAF_AI_YOLO_ANCHORS) + anchor];
      }
      else
      {
        disease_score =
          leaf_ai_output[(anchor * LEAF_AI_YOLO_CHANNELS) + LEAF_AI_YOLO_CLASS_OFFSET + cls];
      }

      if (disease_score > normal_score)
      {
        margin = (uint8_t)(disease_score - normal_score);
      }
      leaf_ai_topk_insert(top_values[cls], margin);
    }
  }

  for (uint32_t cls = LEAF_AI_DISEASE_CLASS_FIRST; cls < LEAF_AI_CLASS_COUNT; ++cls)
  {
    result->scores[cls] = leaf_ai_topk_average(top_values[cls]);
    result->confidences[cls] = leaf_ai_margin_to_confidence(result->scores[cls]);
  }

  printf("yolo layout=%s post=topk_margin\r\n", (use_planar != 0U) ? "planar" : "interleaved");

  for (uint32_t cls = LEAF_AI_DISEASE_CLASS_FIRST; cls < LEAF_AI_CLASS_COUNT; ++cls)
  {
    if (result->scores[cls] > result->score)
    {
      result->score = result->scores[cls];
      result->confidence = result->confidences[cls];
      result->class_index = (uint8_t)cls;
    }
  }
}

__weak uint8_t LeafAI_DecodeJpegToRgb565(const uint8_t *jpeg,
                                         uint32_t jpeg_len,
                                         uint16_t *rgb565,
                                         uint16_t *width,
                                         uint16_t *height)
{
  (void)jpeg;
  (void)jpeg_len;
  (void)rgb565;
  (void)width;
  (void)height;
  return 0U;
}

void LeafAI_Init(void)
{
#if (LEAF_AI_HAS_NETWORK != 0)
  const ai_handle acts[] = { leaf_ai_activations };
  const ai_handle *weights = NULL;
  ai_error err;

  leaf_ai_allow_unaligned_access("init");

#if (LEAF_AI_USE_QSPI_WEIGHTS != 0U)
  static const uint8_t yolo_head_expected[16] =
  {
    0xA3U, 0x00U, 0x00U, 0x00U, 0x57U, 0x00U, 0x00U, 0x00U,
    0x00U, 0x00U, 0x00U, 0x40U, 0x40U, 0x40U, 0x40U, 0x40U
  };
  static const ai_handle qspi_sdram_weights[] = { leaf_ai_weights };

  printf("yolo qspi copy begin size=%lu\r\n", (unsigned long)AI_YOLO_DATA_WEIGHTS_SIZE);
  if (QSPIAIFlash_BeginIndirect() == 0U)
  {
    printf("yolo qspi indirect fail\r\n");
    leaf_ai_ready = 0U;
    return;
  }
  if (QSPIAIFlash_Read(QSPI_AI_FLASH_WEIGHTS_OFFSET, leaf_ai_weights, AI_YOLO_DATA_WEIGHTS_SIZE) == 0U)
  {
    printf("yolo qspi read fail\r\n");
    leaf_ai_ready = 0U;
    return;
  }
  if (memcmp(leaf_ai_weights, yolo_head_expected, sizeof(yolo_head_expected)) != 0)
  {
    printf("yolo qspi weights header mismatch\r\n");
    leaf_ai_ready = 0U;
    return;
  }
  leaf_ai_clean_invalidate_cache(leaf_ai_weights, AI_YOLO_DATA_WEIGHTS_SIZE);
  weights = qspi_sdram_weights;
  printf("yolo qspi copy ok addr=%p size=%lu\r\n",
         (void *)leaf_ai_weights,
         (unsigned long)AI_YOLO_DATA_WEIGHTS_SIZE);
#endif

  err = ai_yolo_create_and_init(&leaf_ai_network, acts, weights);
  leaf_ai_ready = (err.type == AI_ERROR_NONE) ? 1U : 0U;
  if (leaf_ai_ready == 0U)
  {
    printf("yolo init fail type=%d code=%d\r\n", err.type, err.code);
  }
  else
  {
    printf("yolo init ok act=%lu out=%lu\r\n",
           (unsigned long)AI_YOLO_DATA_ACTIVATION_1_SIZE,
           (unsigned long)AI_YOLO_OUT_1_SIZE_BYTES);
  }
#else
  leaf_ai_ready = 0U;
#endif
}

uint8_t LeafAI_IsReady(void)
{
  return leaf_ai_ready;
}

LeafAI_Status LeafAI_RunOnJpeg(const uint8_t *jpeg, uint32_t jpeg_len, LeafAI_Result *result)
{
  uint16_t width = 0U;
  uint16_t height = 0U;
  uint16_t *rgb565 = (uint16_t *)LEAF_AI_RGB565_BUFFER_ADDR;

  if ((jpeg == NULL) || (jpeg_len == 0U) || (result == NULL))
  {
    printf("leaf ai bad args\r\n");
    return LEAF_AI_STATUS_DECODE_FAILED;
  }

  printf("leaf ai decode begin len=%lu\r\n", (unsigned long)jpeg_len);
  if (LeafAI_DecodeJpegToRgb565(jpeg, jpeg_len, rgb565, &width, &height) == 0U)
  {
    printf("leaf ai decode fail\r\n");
    return LEAF_AI_STATUS_DECODE_UNAVAILABLE;
  }
  printf("leaf ai decode ok %ux%u\r\n", (unsigned int)width, (unsigned int)height);

  if (((uint32_t)width * (uint32_t)height) > LEAF_AI_RGB565_MAX_PIXELS)
  {
    printf("leaf ai size fail\r\n");
    return LEAF_AI_STATUS_DECODE_FAILED;
  }

  printf("leaf ai preprocess begin\r\n");
  LeafAI_PreprocessRgb565ToRgb888Input(rgb565, width, height, leaf_ai_input);
  printf("leaf ai preprocess ok\r\n");

#if (LEAF_AI_HAS_NETWORK != 0)
  {
    ai_buffer *input;
    ai_buffer *output;
    ai_i32 batch;
    uint32_t tick_before_run;
    uint32_t tick_after_run;

    if ((leaf_ai_ready == 0U) || (leaf_ai_network == AI_HANDLE_NULL))
    {
      printf("leaf ai not ready\r\n");
      return LEAF_AI_STATUS_NOT_READY;
    }

    printf("yolo network begin\r\n");
    input = ai_yolo_inputs_get(leaf_ai_network, NULL);
    output = ai_yolo_outputs_get(leaf_ai_network, NULL);
    if ((input == NULL) || (output == NULL))
    {
      printf("yolo io desc null in=%p out=%p\r\n", (void *)input, (void *)output);
      return LEAF_AI_STATUS_RUN_FAILED;
    }

    printf("yolo io app_in=%p net_in=%p net_out=%p act=%p\r\n",
           (void *)leaf_ai_input,
           (void *)input[0].data,
           (void *)output[0].data,
           (void *)leaf_ai_activations);
    if (leaf_ai_probe_region32("app_in", (volatile uint32_t *)leaf_ai_input, 8U) == 0U)
    {
      return LEAF_AI_STATUS_RUN_FAILED;
    }
    if (leaf_ai_probe_region32("app_out", (volatile uint32_t *)leaf_ai_output, 8U) == 0U)
    {
      return LEAF_AI_STATUS_RUN_FAILED;
    }
    if (leaf_ai_probe_region32("act", (volatile uint32_t *)leaf_ai_activations, 8U) == 0U)
    {
      return LEAF_AI_STATUS_RUN_FAILED;
    }

    printf("yolo input bind addr=%p bytes=%lu\r\n",
           (void *)leaf_ai_input,
           (unsigned long)LEAF_AI_INPUT_BYTES);
    input[0].data = AI_HANDLE_PTR(leaf_ai_input);
    printf("yolo output bind addr=%p bytes=%lu\r\n",
           (void *)leaf_ai_output,
           (unsigned long)LEAF_AI_OUTPUT_BYTES);
    output[0].data = AI_HANDLE_PTR(leaf_ai_output);
    printf("yolo io bound net_in=%p net_out=%p\r\n",
           (void *)input[0].data,
           (void *)output[0].data);

    printf("yolo run enter\r\n");
    leaf_ai_allow_unaligned_access("run");
    leaf_ai_clean_invalidate_cache(leaf_ai_input, LEAF_AI_INPUT_BYTES);
    leaf_ai_clean_invalidate_cache(leaf_ai_output, LEAF_AI_OUTPUT_BYTES);
    leaf_ai_clean_invalidate_cache(leaf_ai_activations, AI_YOLO_DATA_ACTIVATION_1_SIZE);
    tick_before_run = HAL_GetTick();
    batch = ai_yolo_run(leaf_ai_network, input, output);
    tick_after_run = HAL_GetTick();
    leaf_ai_clean_invalidate_cache(leaf_ai_output, LEAF_AI_OUTPUT_BYTES);
    printf("yolo run exit batch=%ld dt=%lu\r\n",
           (long)batch,
           (unsigned long)(tick_after_run - tick_before_run));
    if (batch != 1)
    {
      printf("yolo network fail batch=%ld\r\n", (long)batch);
      return LEAF_AI_STATUS_RUN_FAILED;
    }
    printf("yolo network ok\r\n");

    printf("yolo out head=");
    for (uint32_t i = 0U; (i < 16U) && (i < LEAF_AI_OUTPUT_BYTES); ++i)
    {
      printf("%u", (unsigned int)leaf_ai_output[i]);
      if ((i + 1U) < 16U)
      {
        printf(",");
      }
    }
    printf("\r\n");

    leaf_ai_postprocess_yolo(result);
    printf("yolo result curl=%u%% dot=%u%% yellow=%u%% margin=%u,%u,%u\r\n",
           (unsigned int)result->confidences[1],
           (unsigned int)result->confidences[2],
           (unsigned int)result->confidences[3],
           (unsigned int)result->scores[1],
           (unsigned int)result->scores[2],
           (unsigned int)result->scores[3]);
    return LEAF_AI_STATUS_OK;
  }
#else
  (void)result;
  return LEAF_AI_STATUS_NOT_READY;
#endif
}

LeafAI_Status LeafAI_DecodeAndPreprocessTest(const uint8_t *jpeg,
                                             uint32_t jpeg_len,
                                             uint16_t *decoded_width,
                                             uint16_t *decoded_height)
{
#if (LEAF_AI_DECODE_AFTER_SEND_TEST != 0U)
  uint16_t width = 0U;
  uint16_t height = 0U;

  if ((jpeg == NULL) || (jpeg_len == 0U))
  {
    return LEAF_AI_STATUS_DECODE_FAILED;
  }

  if (LeafAI_DecodeJpegToRgb565(jpeg, jpeg_len, leaf_ai_test_rgb565, &width, &height) == 0U)
  {
    return LEAF_AI_STATUS_DECODE_UNAVAILABLE;
  }

  if (((uint32_t)width * (uint32_t)height) > LEAF_AI_TEST_MAX_PIXELS)
  {
    return LEAF_AI_STATUS_DECODE_FAILED;
  }

  LeafAI_PreprocessRgb565ToRgb888Input(leaf_ai_test_rgb565, width, height, leaf_ai_test_input);

  if (decoded_width != NULL)
  {
    *decoded_width = width;
  }
  if (decoded_height != NULL)
  {
    *decoded_height = height;
  }
  return LEAF_AI_STATUS_OK;
#else
  (void)jpeg;
  (void)jpeg_len;
  (void)decoded_width;
  (void)decoded_height;
  return LEAF_AI_STATUS_DECODE_UNAVAILABLE;
#endif
}

void LeafAI_PreprocessRgb565ToRgb888Input(const uint16_t *src,
                                          uint16_t src_width,
                                          uint16_t src_height,
                                          uint8_t *dst)
{
  uint32_t scaled_width;
  uint32_t scaled_height;
  uint32_t x_offset;
  uint32_t y_offset;
  uint32_t scale_x;
  uint32_t scale_y;

  if ((src == NULL) || (dst == NULL) || (src_width == 0U) || (src_height == 0U))
  {
    return;
  }

  memset(dst, 0, LEAF_AI_INPUT_WIDTH * LEAF_AI_INPUT_HEIGHT * LEAF_AI_INPUT_CHANNELS);

  if ((src_width * LEAF_AI_INPUT_HEIGHT) >= (src_height * LEAF_AI_INPUT_WIDTH))
  {
    scaled_width = LEAF_AI_INPUT_WIDTH;
    scaled_height = ((uint32_t)src_height * LEAF_AI_INPUT_WIDTH) / src_width;
  }
  else
  {
    scaled_height = LEAF_AI_INPUT_HEIGHT;
    scaled_width = ((uint32_t)src_width * LEAF_AI_INPUT_HEIGHT) / src_height;
  }

  if (scaled_width == 0U)
  {
    scaled_width = 1U;
  }
  if (scaled_height == 0U)
  {
    scaled_height = 1U;
  }

  x_offset = (LEAF_AI_INPUT_WIDTH - scaled_width) / 2U;
  y_offset = (LEAF_AI_INPUT_HEIGHT - scaled_height) / 2U;
  scale_x = (((uint32_t)src_width) << 16) / scaled_width;
  scale_y = (((uint32_t)src_height) << 16) / scaled_height;

  for (uint32_t y = 0U; y < scaled_height; ++y)
  {
    uint32_t src_y = (y * scale_y) >> 16;
    if (src_y >= src_height)
    {
      src_y = src_height - 1U;
    }

    for (uint32_t x = 0U; x < scaled_width; ++x)
    {
      uint32_t src_x = (x * scale_x) >> 16;
      uint16_t p;
      uint8_t *out;

      if (src_x >= src_width)
      {
        src_x = src_width - 1U;
      }

      p = src[(src_y * src_width) + src_x];
      out = &dst[(((y + y_offset) * LEAF_AI_INPUT_WIDTH) + (x + x_offset)) * LEAF_AI_INPUT_CHANNELS];
      out[0] = (uint8_t)(((p >> 11) & 0x1FU) << 3);
      out[1] = (uint8_t)(((p >> 5) & 0x3FU) << 2);
      out[2] = (uint8_t)((p & 0x1FU) << 3);
    }
  }
}

const char *LeafAI_ClassName(uint8_t class_index)
{
  if (class_index >= LEAF_AI_CLASS_COUNT)
  {
    return "unknown";
  }

  return leaf_ai_class_names[class_index];
}
