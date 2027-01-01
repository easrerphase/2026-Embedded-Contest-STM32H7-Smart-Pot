#include "camera_ai_task.h"

#include "app_data.h"
#include "camera_frame_share.h"
#include "leaf_ai_app.h"
#include "main.h"
#include "ov2640_app.h"

void CameraAI_Task_Init(void)
{
  uint8_t i;

  g_app_runtime.ai.class_id = 0xFFU;
  g_app_runtime.ai.score = 0U;
  g_app_runtime.ai.valid = 0U;
  for (i = 0U; i < LEAF_AI_CLASS_COUNT; i++)
  {
    g_app_runtime.ai.scores[i] = 0U;
  }
  g_app_runtime.ai.update_tick = 0U;
  g_app_runtime.ai.frame_count = 0U;
  CameraFrameShare_Init();
}

void CameraAI_Task_Poll(void)
{
  /*
   * Keep the existing friend-provided camera + AI pipeline unchanged.
   * This wrapper only adapts the top-level project architecture.
   */
  OV2640_App_Run();
}
