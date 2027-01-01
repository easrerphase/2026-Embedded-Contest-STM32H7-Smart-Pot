# X-CUBE-AI 外部存储配置说明

本文档基于当前工程实际状态整理：

- 工程路径：`<project-root>`
- 模型：`leaf_classifier_int8.tflite`
- 当前工程已启用：`FMC + SDRAM`
- 当前工程未启用：`QUADSPI`

## 1. 先区分两个概念

### External Ram

这是给 **AI 运行时缓冲区** 用的，主要是：

- activations
- 大输入/输出缓冲
- 中间工作区

你当前工程里，这一项已经具备基础条件，因为：

- SDRAM 已经启用
- 链接脚本已经有 `SDRAM 0xC0000000, 32MB`
- MPU 已经给 `0xC0000000` 配了非缓存区

### External Flash

这是给 **模型权重** 用的，通常对应：

- QSPI NOR Flash
- Memory Mapped 模式
- 让 AI 权重直接从外部 Flash 地址空间读取

你当前工程里，这一项 **还不具备条件**，因为 `.ioc` 里还没有启用 `QUADSPI`。

## 2. 你当前这版工程，对应 X-CUBE-AI Advanced Settings 应该怎么选

### Options 页

当前截图里的这两项：

- `Use activation buffer for input buffer`
- `Use activation buffer for the output buffer`

对你现在这个 **224x224 分类模型**，建议继续保持勾选。

原因：

- 当前模型输入 `150528 B`
- 当前模型输出 `6 B`
- 当前 activations 约 `832784 B`
- X-CUBE-AI 报告已经明确写了：`input/output buffers can be used from the activations buffer`

所以这两个勾选和你当前模型是匹配的，不是问题点。

### External Ram 页

如果你准备在 GUI 里显式声明外部 RAM，当前工程应按下面理解：

- 地址基址：`0xC0000000`
- 大小：`32 MB`
- 用途：放 activations / 图像缓冲，不建议先拿来放权重

但要注意一点：

当前 `.ioc` 的 `MEMORYMAP` 里还没有把 SDRAM 作为一个可选 AI 区域显式登记进去，只有：

- `DTCMRAM`
- `RAM`
- `RAM_D2`
- `RAM_D3`
- `ITCMRAM`
- `FLASH`

所以即使你运行时已经手工把一部分 AI 缓冲放进 SDRAM，**CubeMX/X-CUBE-AI 的 GUI 还不一定会把它直接当成一个可选 Memory Pool 显示出来**。

这不代表 SDRAM 不能用，只代表：

- 运行时代码路径已经能用
- 但 GUI 侧的“外部 RAM 声明”还没完全补齐

### External Flash 页

当前这页 **不要启用**。

原因不是模型太小，而是硬件路径还没在工程里打通：

- 当前 `.ioc` 没有 `QUADSPI`
- 也没有外部 Flash 的 memory-mapped 配置
- 也没有在 `MEMORYMAP` 里登记外部 Flash 区域

所以现在如果直接勾 `Use external flash`，属于 GUI 勾上了，但底层条件没齐。

## 3. 这篇文章和你当前工程的关系

参考文章：

- [STM32H743使用QSPI读写W25Q128并内存映射](https://blog.csdn.net/wallace89/article/details/116723123)

这篇文章有参考价值，但它解决的是：

- `STM32H743`
- `QSPI`
- `W25Q128`
- `Memory Mapped`

也就是 **外部 Flash 地址空间映射** 的问题。

它不是在讲 SDRAM，也不是在讲“只要开了 SDRAM 就能给 CubeAI 选 External Flash”。

对你当前工程的真正价值在于：

- 如果后面你要把 AI 权重放到板载 `W25Q256`
- 那么这篇文章可以作为 `QUADSPI + Memory Mapped` 的参考

但它 **不能直接等价替换** 为你现在的 X-CUBE-AI 配置。

## 4. 如果后面真要启用 External Flash，必须先补齐什么

必须先完成下面几项，再去 X-CUBE-AI 里勾 `Use external flash`：

1. 在 CubeMX 中启用 `QUADSPI`
2. 配好 W25Q256 对应引脚和时钟
3. 跑通 `Memory Mapped Mode`
4. 确认外部 Flash 地址窗口
5. 在 `MEMORYMAP` 里登记该地址区
6. 视情况补充 MPU 属性
7. 再让 X-CUBE-AI 使用外部 Flash

对 STM32H743，QSPI 存储器窗口基址通常是：

- `0x90000000`

如果你的板载器件是 `W25Q256`，容量通常按下面理解：

- `256 Mbit = 32 MByte`

那么以后真启用 External Flash，常见填写会是：

- Start Address：`0x90000000`
- Size：`32`

但前提仍然是：**QUADSPI memory-mapped 已经真实跑通**。

## 5. 按你当前工程，最稳的结论

### 现在可以做的

- 保持 `Options` 页这两个 activation 复用勾选
- 继续用 `SDRAM` 放图像缓冲和 AI activations
- 继续沿用当前 `0xC0000000 / 32MB` 的 SDRAM 方案

### 现在不要做的

- 不要直接在 `External Flash` 页勾选 `Use external flash`
- 不要把“已经启用 SDRAM”理解成“已经具备外部 Flash 权重映射条件”

### 如果你的目标是更大模型

正确顺序是：

1. 先把当前 `SDRAM + 当前分类模型` 跑稳
2. 再单独补 `QUADSPI + W25Q256 memory-mapped`
3. 最后再考虑 `External Flash` 放权重

## 6. 当前工程里的直接依据

- `.ioc` 中未出现 `QUADSPI`
- `STM32H743IITX_FLASH.ld` 已声明：
  - `SDRAM (xrw) : ORIGIN = 0xC0000000, LENGTH = 32M`
- `main.c` 已给 `0xC0000000` 建立 MPU 区域
- `stm32h743xx.h` 中 `QSPI_BASE = 0x90000000`

## 7. 一句话结论

你现在这版工程：

- `SDRAM` 是真的已经能给 AI 当外部运行内存用
- `External Flash` 还不能直接开
- 那篇文章应当被当作 **后续补 QUADSPI/W25Q256 映射** 的参考，不是当前这一步的直接配置表
