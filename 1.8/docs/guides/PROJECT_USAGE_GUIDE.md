# 工程使用说明

本文档面向第一次接手该工程的同学，重点回答三个问题：

1. 这个工程怎么运行
2. 需要改哪些宏和配置
3. 识别结果从哪里拿

## 1. 快速运行

### 1.1 当前默认模式

当前工程默认使用：

```c
#define OV2640_CAMERA_BASELINE_TEST  1U
#define LEAF_AI_ENABLE               1U
```

配置位置：

- `Core/Inc/ov2640_config.h`

该模式会执行：

1. 初始化 GPIO、DMA、MDMA、USART1、FMC
2. 初始化 USB CDC、DCMI、CRC、DMA2D、JPEG
3. 初始化 AI
4. 进入连续拍照和识别循环

### 1.2 运行后典型串口日志

```text
uart1 boot
before fmc
after fmc
before ai init
after ai init
capture loop start
capture start
jpeg marker found
jpeg ok len=8858
ai run begin
leaf ai network ok
ai result class=unknown idx=6 score=194
ai run end
```

### 1.3 上位机接图

在工程目录下执行：

```powershell
cd <project-root>\tools
py .\receive_jpeg.py COM9
```

说明：

- `COM9` 以设备管理器实际串口号为准
- USB CDC 负责传图片
- USART1 负责输出更稳定的调试日志

## 2. main.c 现在怎么理解

当前 [main.c](../../Core/Src/main.c) 已简化为：

1. 配置 MPU
2. 开启 I-Cache / D-Cache
3. `HAL_Init()`
4. `SystemClock_Config()`
5. 调用 `ProjectApp_Run()`

也就是说：

- `main.c` 只负责底层启动
- 业务逻辑统一进入：
  - [project_app.c](../../Core/Src/project_app.c)

## 3. project_app.c 的职责

[project_app.c](../../Core/Src/project_app.c) 是现在的应用层总入口，主要包含四条路径：

### 3.1 `ProjectApp_RunCdcOnly`

用途：

- 只验证 USB CDC 和 USART1
- 不碰摄像头，不碰 SDRAM

适合：

- USB 枚举异常
- 串口丢失
- 板子刚改完时钟后先做最小验证

### 3.2 `ProjectApp_RunSdramOnly`

用途：

- 单独验证 FMC + SDRAM
- 通过 CDC/UART 输出初始化和测试结果

适合：

- SDRAM 是否跑通还不确定
- 想把 AI 问题和 SDRAM 问题拆开

### 3.3 `ProjectApp_RunCameraBaseline`

用途：

- 使用当前稳定摄像头链路
- 可选启用 JPEG 解码和 AI

适合：

- 绝大多数当前调试工作
- 相机、JPEG、AI 联调

### 3.4 `ProjectApp_RunFullApplication`

用途：

- 走 CubeAI 模板初始化和全部外设初始化
- 保留为完整工程模式

适合：

- 后面系统功能逐步补全后使用

## 4. 关键宏怎么改

这些宏都在：

- [ov2640_config.h](../../Core/Inc/ov2640_config.h)

### 4.1 工作模式

```c
#define OV2640_CDC_ONLY_TEST         0U
#define OV2640_SDRAM_ONLY_TEST       0U
#define OV2640_CAMERA_BASELINE_TEST  1U
```

建议：

- 只开一个测试模式
- 正常摄像头 + AI 调试时用 `OV2640_CAMERA_BASELINE_TEST`

### 4.2 AI 相关

```c
#define LEAF_AI_ENABLE               1U
#define LEAF_AI_DECODE_AFTER_SEND_TEST 0U
#define LEAF_AI_USE_SDRAM_BUFFERS    1U
#define LEAF_AI_USE_CUBE_TEMPLATE    0U
```

说明：

- `LEAF_AI_ENABLE=1`：启用真正推理
- `LEAF_AI_DECODE_AFTER_SEND_TEST=1`：只做 JPEG 解码和预处理，不做推理
- `LEAF_AI_USE_CUBE_TEMPLATE=0`：禁用 Cube 生成的示例循环，避免和自定义流程抢控制权

### 4.3 图像参数

```c
#define OV2640_FRAME_WIDTH           224U
#define OV2640_FRAME_HEIGHT          224U
#define OV2640_JPEG_MAX_BYTES        (120U * 1024U)
#define OV2640_JPEG_QS               4U
```

说明：

- 当前 AI 输入固定为 `224x224`
- 当前摄像头也直接拍 `224x224 JPEG`
- `OV2640_JPEG_QS` 越小通常质量越高，文件越大

### 4.4 识别阈值

在：

- [leaf_ai_app.h](../../Core/Inc/leaf_ai_app.h)

当前配置：

```c
#define LEAF_AI_SCORE_THRESHOLD   220U
```

说明：

- 最大分数小于 `220` 时判为 `unknown`
- 这样可以先挡掉手、桌面、线材等非叶片误判

## 5. 识别结果从哪里拿

### 5.1 结果结构体

定义在：

- [leaf_ai_app.h](../../Core/Inc/leaf_ai_app.h)

```c
typedef struct
{
  uint8_t class_index;
  uint8_t score;
  uint8_t scores[LEAF_AI_CLASS_COUNT];
} LeafAI_Result;
```

### 5.2 调用位置

在：

- [ov2640_app.c](../../Core/Src/ov2640_app.c)

调用流程：

1. `capture_jpeg()`
2. `run_leaf_ai_on_jpeg()`
3. `LeafAI_RunOnJpeg(jpeg, len, &result)`
4. 打印：
   - `class_index`
   - `score`
   - `class name`

### 5.3 当前结果解释

例如：

```text
ai result class=healthy idx=0 score=194
```

表示：

- 最高类是 `healthy`
- 量化分数是 `194`

但因为工程已经启用阈值，如果 `194 < 220`，最终应该被判成：

```text
ai result class=unknown idx=6 score=194
```

## 6. 想接入后续控制逻辑时怎么做

建议在 `ov2640_app.c` 的 `run_leaf_ai_on_jpeg()` 成功分支中扩展：

1. `class=healthy`：不动作
2. `class=unknown`：不上报浇水，只记录日志
3. `class=yellowing / leaf_spot / leaf_edge_burn`：上报 ESP32 或触发提醒

建议不要直接在 `leaf_ai_app.c` 里做业务动作，因为该模块应该只负责推理，不负责控制。

## 7. 当前推荐调试顺序

1. `CDC_ONLY`
   目的：
   先确认串口和 USB 正常

2. `SDRAM_ONLY`
   目的：
   先确认 FMC/SDRAM 初始化和测试正常

3. `CAMERA_BASELINE_TEST + AI 关闭`
   目的：
   先确认摄像头稳定出图

4. `CAMERA_BASELINE_TEST + AI 开启`
   目的：
   联调 JPEG 解码、预处理和推理

## 8. 常见问题

### 8.1 为什么图像能发出来，但 AI 卡住

优先检查：

- `SDRAM` 的 MPU 属性
- `X-CUBE-AI` 是否还把输入输出放在 activations 里
- 输入输出缓冲区是否已经手动绑定

### 8.2 为什么不是植物也会识别成 healthy

因为模型现在只有叶片相关类别，没有“非叶片”类别。

临时应对：

- 使用 `LEAF_AI_SCORE_THRESHOLD`

长期建议：

- 增加 `non_leaf` 或 `background` 类重新训练

### 8.3 为什么 Generate Code 后容易坏

因为以下内容经常被 CubeMX 重写：

- `main.c`
- `fmc.c`
- `dcmi.c`
- `usart.c`
- `USB_DEVICE/*`
- `app_x-cube-ai.c`

详细处理方法见：

- [CubeMX 保护指南](./CUBEMX_PROTECTION_GUIDE.md)
