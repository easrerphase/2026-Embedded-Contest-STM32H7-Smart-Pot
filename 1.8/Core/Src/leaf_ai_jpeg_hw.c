#include "leaf_ai_app.h"
#include "dma2d.h"
#include "jpeg.h"
#include "ov2640_config.h"
#include "sdram_app.h"
#include "stm32h7xx_hal.h"
#include <stdio.h>

#if defined(HAL_JPEG_MODULE_ENABLED) && defined(HAL_DMA2D_MODULE_ENABLED)

#define LEAF_AI_JPEG_MAX_WIDTH          LEAF_AI_INPUT_WIDTH
#define LEAF_AI_JPEG_MAX_HEIGHT         LEAF_AI_INPUT_HEIGHT
#define LEAF_AI_JPEG_YCBCR_MAX_BYTES    (LEAF_AI_JPEG_MAX_WIDTH * LEAF_AI_JPEG_MAX_HEIGHT * 3U)
#define LEAF_AI_JPEG_TIMEOUT_MS         3000U
#define LEAF_AI_CACHE_LINE_SIZE         32U

static uint8_t leaf_ai_ycbcr_buffer[LEAF_AI_JPEG_YCBCR_MAX_BYTES]
#if (LEAF_AI_USE_SDRAM_BUFFERS != 0U)
  __attribute__((section(".ai_sdram_buffer"), aligned(32)));
#else
  __attribute__((section(".ai_internal_d2_buffer"), aligned(32)));
#endif

static void cache_clean_invalidate_range(const void *addr, uint32_t len)
{
  uint32_t start = (uint32_t)addr & ~(LEAF_AI_CACHE_LINE_SIZE - 1U);
  uint32_t end = ((uint32_t)addr + len + LEAF_AI_CACHE_LINE_SIZE - 1U) &
                 ~(LEAF_AI_CACHE_LINE_SIZE - 1U);

  if (len != 0U)
  {
    SCB_CleanInvalidateDCache_by_Addr((uint32_t *)start, (int32_t)(end - start));
  }
}

static void cache_invalidate_range(const void *addr, uint32_t len)
{
  uint32_t start = (uint32_t)addr & ~(LEAF_AI_CACHE_LINE_SIZE - 1U);
  uint32_t end = ((uint32_t)addr + len + LEAF_AI_CACHE_LINE_SIZE - 1U) &
                 ~(LEAF_AI_CACHE_LINE_SIZE - 1U);

  if (len != 0U)
  {
    SCB_InvalidateDCache_by_Addr((uint32_t *)start, (int32_t)(end - start));
  }
}

static uint32_t jpeg_css_to_dma2d_css(uint32_t jpeg_css)
{
  switch (jpeg_css)
  {
    case JPEG_420_SUBSAMPLING:
      return DMA2D_CSS_420;
    case JPEG_422_SUBSAMPLING:
      return DMA2D_CSS_422;
    case JPEG_444_SUBSAMPLING:
    default:
      return DMA2D_NO_CSS;
  }
}

static uint8_t jpeg_read_size(const uint8_t *jpeg,
                              uint32_t jpeg_len,
                              uint16_t *width,
                              uint16_t *height)
{
  uint32_t i = 2U;

  if ((jpeg == NULL) || (jpeg_len < 10U) || (width == NULL) || (height == NULL))
  {
    return 0U;
  }
  if ((jpeg[0] != 0xFFU) || (jpeg[1] != 0xD8U))
  {
    return 0U;
  }

  while ((i + 8U) < jpeg_len)
  {
    uint8_t marker;
    uint16_t seg_len;

    while ((i < jpeg_len) && (jpeg[i] != 0xFFU))
    {
      i++;
    }
    while ((i < jpeg_len) && (jpeg[i] == 0xFFU))
    {
      i++;
    }
    if (i >= jpeg_len)
    {
      return 0U;
    }

    marker = jpeg[i++];
    if ((marker == 0xD8U) || (marker == 0xD9U))
    {
      continue;
    }
    if ((marker >= 0xD0U) && (marker <= 0xD7U))
    {
      continue;
    }
    if ((i + 2U) > jpeg_len)
    {
      return 0U;
    }

    seg_len = ((uint16_t)jpeg[i] << 8) | jpeg[i + 1U];
    if ((seg_len < 2U) || ((i + seg_len) > jpeg_len))
    {
      return 0U;
    }

    if ((marker >= 0xC0U) && (marker <= 0xC3U))
    {
      if (seg_len < 7U)
      {
        return 0U;
      }
      *height = ((uint16_t)jpeg[i + 3U] << 8) | jpeg[i + 4U];
      *width = ((uint16_t)jpeg[i + 5U] << 8) | jpeg[i + 6U];
      return 1U;
    }

    i += seg_len;
  }

  return 0U;
}

static uint8_t ycbcr_to_rgb565_dma2d(const uint8_t *src,
                                     uint16_t width,
                                     uint16_t height,
                                     uint32_t chroma_subsampling,
                                     uint16_t *dst)
{
  if ((src == NULL) || (dst == NULL) || (width == 0U) || (height == 0U))
  {
    return 0U;
  }

  hdma2d.Init.Mode = DMA2D_M2M_PFC;
  hdma2d.Init.ColorMode = DMA2D_OUTPUT_RGB565;
  hdma2d.Init.OutputOffset = 0U;

  hdma2d.LayerCfg[1].InputOffset = 0U;
  hdma2d.LayerCfg[1].InputColorMode = DMA2D_INPUT_YCBCR;
  hdma2d.LayerCfg[1].AlphaMode = DMA2D_NO_MODIF_ALPHA;
  hdma2d.LayerCfg[1].InputAlpha = 0U;
  hdma2d.LayerCfg[1].AlphaInverted = DMA2D_REGULAR_ALPHA;
  hdma2d.LayerCfg[1].RedBlueSwap = DMA2D_RB_REGULAR;
  hdma2d.LayerCfg[1].ChromaSubSampling = jpeg_css_to_dma2d_css(chroma_subsampling);

  if (HAL_DMA2D_Init(&hdma2d) != HAL_OK)
  {
    return 0U;
  }
  if (HAL_DMA2D_ConfigLayer(&hdma2d, 1U) != HAL_OK)
  {
    return 0U;
  }

  cache_clean_invalidate_range(src, LEAF_AI_JPEG_YCBCR_MAX_BYTES);
  cache_clean_invalidate_range(dst, (uint32_t)width * height * 2U);

  if (HAL_DMA2D_Start(&hdma2d, (uint32_t)src, (uint32_t)dst, width, height) != HAL_OK)
  {
    return 0U;
  }
  if (HAL_DMA2D_PollForTransfer(&hdma2d, LEAF_AI_JPEG_TIMEOUT_MS) != HAL_OK)
  {
    return 0U;
  }

  cache_invalidate_range(dst, (uint32_t)width * height * 2U);
  return 1U;
}

uint8_t LeafAI_DecodeJpegToRgb565(const uint8_t *jpeg,
                                  uint32_t jpeg_len,
                                  uint16_t *rgb565,
                                  uint16_t *width,
                                  uint16_t *height)
{
  JPEG_ConfTypeDef info = {0};
  uint32_t ycbcr_len;
  uint16_t header_width = 0U;
  uint16_t header_height = 0U;

  if ((jpeg == NULL) || (jpeg_len < 4U) || (rgb565 == NULL) || (width == NULL) || (height == NULL))
  {
    return 0U;
  }
  if (jpeg_read_size(jpeg, jpeg_len, &header_width, &header_height) == 0U)
  {
    printf("jpeg header fail\r\n");
    return 0U;
  }
  printf("jpeg header %ux%u\r\n", (unsigned int)header_width, (unsigned int)header_height);
  if ((header_width == 0U) || (header_height == 0U) ||
      (header_width > LEAF_AI_JPEG_MAX_WIDTH) ||
      (header_height > LEAF_AI_JPEG_MAX_HEIGHT))
  {
    printf("jpeg header size reject\r\n");
    return 0U;
  }

  ycbcr_len = LEAF_AI_JPEG_YCBCR_MAX_BYTES;
  ycbcr_len -= (ycbcr_len % 32U);

  cache_clean_invalidate_range(jpeg, jpeg_len);
  cache_clean_invalidate_range(leaf_ai_ycbcr_buffer, ycbcr_len);

  printf("jpeg hw decode begin\r\n");
  if (HAL_JPEG_Decode(&hjpeg,
                      (uint8_t *)jpeg,
                      jpeg_len,
                      leaf_ai_ycbcr_buffer,
                      ycbcr_len,
                      LEAF_AI_JPEG_TIMEOUT_MS) != HAL_OK)
  {
    printf("jpeg hw decode fail\r\n");
    return 0U;
  }
  printf("jpeg hw decode ok\r\n");

  if (HAL_JPEG_GetInfo(&hjpeg, &info) != HAL_OK)
  {
    printf("jpeg info fail\r\n");
    return 0U;
  }
  printf("jpeg info %lux%lu css=%lu\r\n",
         (unsigned long)info.ImageWidth,
         (unsigned long)info.ImageHeight,
         (unsigned long)info.ChromaSubsampling);
  if ((info.ImageWidth == 0U) || (info.ImageHeight == 0U) ||
      (info.ImageWidth > LEAF_AI_JPEG_MAX_WIDTH) ||
      (info.ImageHeight > LEAF_AI_JPEG_MAX_HEIGHT))
  {
    printf("jpeg info size reject\r\n");
    return 0U;
  }

  *width = (uint16_t)info.ImageWidth;
  *height = (uint16_t)info.ImageHeight;

  printf("jpeg dma2d begin\r\n");
  if (ycbcr_to_rgb565_dma2d(leaf_ai_ycbcr_buffer,
                            *width,
                            *height,
                            info.ChromaSubsampling,
                            rgb565) == 0U)
  {
    printf("jpeg dma2d fail\r\n");
    return 0U;
  }
  printf("jpeg dma2d ok\r\n");
  return 1U;
}

#endif
