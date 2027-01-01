# 2026 嵌入式系统设计竞赛 · 基于 STM32H7 边缘 AI 的植物状态监测与智能花盆系统

面向家庭盆栽与教学实验场景的边缘 AI 智能花盆系统，以 **STM32H743IIT6** 为主控，结合 **ESP32-S3** 实现端云协同监测与控制。

## 系统简介

- **边缘视觉与 AI**：OV2640 图像采集 + 硬件 JPEG 解码 + X-CUBE-AI 四类叶片状态识别（`normal_leaf`、`curl`、`dot`、`yellow`）。
- **环境监测与执行**：光照、土壤湿度、温湿度采集与水泵自动/手动控制。
- **存储架构**：外部 SDRAM 用作图像与 AI 推理缓冲，`W25Q256` QSPI Flash 存储模型权重。
- **无线通信**：STM32 通过 `USART2` 向 ESP32-S3 发送 JSON 状态帧与 JPEG 分包，ESP32-S3 经 Wi-Fi/HTTP 对接后端与微信小程序。

## 目录结构

```text
.
├── 1.8/
│   ├── Core/                                # STM32CubeMX 外设初始化与应用任务
│   ├── Drivers/ & Middlewares/              # HAL 库、CMSIS 与 USB 中间件
│   ├── X-CUBE-AI/                           # 生成的边缘 AI 推理代码
│   ├── CubeMX_Protect/                      # CubeMX 重生成保护脚本
│   ├── SDRAM_PORT_PACKAGE/                  # SDRAM 移植参考包
│   ├── tools/receive_jpeg.py                # 串口 JPEG 收图调试脚本
│   ├── esp32_h7_to_miniprogram_bridge(1).ino # ESP32-S3 联网桥接固件
│   └── 1.ioc                                # CubeMX 工程配置
└── 基于STM32H7边缘AI的植物状态监测与智能花盆系统_技术文档(1).docx
```

## 快速配置

烧录 ESP32-S3 固件前，请在 `1.8/esp32_h7_to_miniprogram_bridge(1).ino` 中修改以下占位配置：

```cpp
const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char *BACKEND_HOST = "http://192.168.137.1:3000";
```
