# OV2640 摄像头技术说明

本文档记录当前工程中 OV2640 摄像头链路的真实实现方式，重点说明为什么这样配，以及哪些地方最容易出问题。

## 1. 当前采集链路

```text
OV2640 输出 JPEG 字节流
  -> DCMI 按 8bit 并行数据采集
  -> DMA1_Stream0 写入 RAM_D1 缓冲区
  -> 软件扫描 JPEG SOI/EOI
  -> USB CDC 发送 JPEG
  -> 本地 AI 流程可选继续解码并推理
```

对应核心文件：

- [ov2640_app.c](../../Core/Src/ov2640_app.c)
- [ov2640_sccb.c](../../Core/Src/ov2640_sccb.c)
- [dcmi.c](../../Core/Src/dcmi.c)

## 2. 为什么 DCMI 不能开 JPEG 模式

当前稳定方案是：

- OV2640 自己输出 JPEG
- STM32 的 DCMI 只当作 8bit 并行口来收字节流

因此 `DCMI_JPEG_DISABLE` 必须保持关闭。

原因：

1. 摄像头已经完成了 JPEG 压缩，STM32 不需要再用 DCMI JPEG 模式二次解释
2. 当前工程的后续流程依赖于软件自己扫描 `FF D8` 和 `FF D9`
3. 实际调试中，强行打开 DCMI JPEG 模式更容易出现：
   - 帧同步异常
   - 长度不稳定
   - 图像撕裂
   - 头尾判断错误

## 3. 当前极性配置

在：

- [ov2640_config.h](../../Core/Inc/ov2640_config.h)

当前宏为：

```c
#define OV2640_DCMI_PCLK_RISING      1U
#define OV2640_DCMI_VSYNC_HIGH       0U
#define OV2640_DCMI_HREF_HIGH        0U
```

对应到 `dcmi.c` 的实际含义：

- PCLK：上升沿采样
- VSYNC：低有效
- HREF/HSYNC：低有效

这是当前工程实测能稳定出图的组合。

## 4. 当前数据线映射

当前连接关系如下：

| OV2640 信号 | STM32 引脚 |
| --- | --- |
| D0 | PC6 |
| D1 | PC7 |
| D2 | PC8 |
| D3 | PC9 |
| D4 | PC11 |
| D5 | PD3 |
| D6 | PB8 |
| D7 | PB9 |
| PCLK | PA6 |
| VSYNC | PB7 |
| HREF | PH8 |
| SCCB SCL | PB4 |
| SCCB SDA | PB3 |
| RESET | PA15 |
| PWDN | PG10 |
| FLASH | PA8 |

注意：

- 模块自带晶振，不使用外部 XCLK
- 不要把 `PA8` 配成 MCO，因为当前板上 `PA8` 接的是补光灯

## 5. 摄像头初始化顺序

当前初始化函数：

- `OV2640_App_Init()`

内部大致流程：

1. 等待调试输出可用
2. 初始化 SCCB GPIO
3. 上电复位 OV2640
4. 软复位寄存器
5. 读取 MID / PID
6. 下发初始化表
7. 配置输出格式为 JPEG
8. 配置输出尺寸
9. 配置 JPEG 质量和时钟分频

关键点：

- 摄像头寄存器初始化表在：
  - [ov2640_tables.h](../../Core/Inc/ov2640_tables.h)
- 时钟分频和画幅在：
  - [ov2640_config.h](../../Core/Inc/ov2640_config.h)

## 6. 采集流程

主循环里调用：

- `OV2640_App_Run()`

关键步骤：

1. 按拍照间隔触发
2. `capture_jpeg()` 开始采集
3. DMA 写入 `jpeg_buf`
4. 扫描 JPEG 头尾
5. 发送帧头和 JPEG 数据
6. 可选执行：
   - `run_leaf_ai_decode_test_on_jpeg()`
   - `run_leaf_ai_on_jpeg()`

## 7. 为什么之前会出现撕裂和绿图

历史调试中出现过以下典型问题：

### 7.1 图像撕裂

常见原因：

- DCMI 极性不匹配
- DMA 没按当前配置重新初始化
- 帧起始没对齐
- 摄像头 PCLK 过快

当前工程的缓解措施：

- 用当前已验证过的 PCLK/VSYNC/HREF 极性组合
- 在采集启动前重新配置 DMA
- 丢弃前几帧暖机帧
- 保守设置：
  - `OV2640_CLK_DIV`
  - `OV2640_PCLK_DIV`

### 7.2 绿图

常见原因：

- DMA2D 输入颜色格式和 JPEG 输出格式不匹配
- YCbCr 转 RGB565 阶段配置错误
- 图像翻转方式插到了错误位置

当前稳定策略：

- 保持摄像头输出 JPEG
- 先做 JPEG 硬解码
- 再用 DMA2D 从 YCbCr 转 RGB565
- 不在 JPEG 字节层做“旋转”

## 8. 当前关键宏

位于：

- [ov2640_config.h](../../Core/Inc/ov2640_config.h)

建议重点关注：

```c
#define OV2640_FRAME_WIDTH           224U
#define OV2640_FRAME_HEIGHT          224U
#define OV2640_JPEG_MAX_BYTES        (120U * 1024U)
#define OV2640_JPEG_QS               4U
#define OV2640_CLK_DIV               0U
#define OV2640_PCLK_DIV              2U
#define OV2640_DISCARD_FRAMES        2U
```

## 9. 当前调试输出路径

### 9.1 UART1

用途：

- 最稳定的底层日志
- 适合看故障和初始化过程

### 9.2 USB CDC

用途：

- 图片数据输出
- 文本日志辅助输出

是否把摄像头日志镜像到 CDC，由以下宏决定：

```c
#define OV2640_CDC_CAMERA_LOG        0U
```

当前建议保持 `0`，避免图片流被日志污染。

## 10. 调摄像头时的推荐顺序

1. 先确认 `USART1` 调试正常
2. 再确认 `USB CDC` 能枚举
3. 再确认 `OV2640` 能读到正确 ID
4. 再确认 JPEG 能发出来
5. 最后再叠加本地 AI

如果一上来就把所有环节同时打开，排错会非常慢。
