# USART2 ESP Protocol Current

本文件描述 `1.8` 当前工程代码里，`STM32 <-> ESP` 通过 `USART2` 的实际通信协议。

适用工程路径：

- `<project-root>`

适用代码来源：

- `Core/Src/esp_comm_task.c`
- `Core/Src/control_task.c`
- `Core/Src/usart.c`
- `Core/Src/leaf_ai_app.c`

## 1. 串口参数

- 串口：`USART2`
- 波特率：`115200`
- 数据位：`8`
- 停止位：`1`
- 校验位：`None`
- STM32 引脚：
- `PA2 -> USART2_TX`
- `PA3 -> USART2_RX`

## 2. USART2 上承载的内容

当前 `USART2` 同时承载 3 类数据：

- `STM32 -> ESP`：周期性状态 `JSON`
- `STM32 -> ESP`：图片二进制分包
- `ESP -> STM32`：控制命令

注意：

- 图片不是 `Base64`
- 图片不是 `JSON`
- 图片是原始 `JPEG` 二进制字节流分包
- `USART2` 上既有文本也有二进制，ESP 必须同时支持两种解析

## 3. STM32 -> ESP 状态 JSON

### 3.1 发送周期

- 默认每 `2` 秒发送一次
- 当正在发送图片分包时，JSON 会暂时停发

### 3.2 当前实际格式

示例：

```json
{"number":12,"frame_id":15,"mode":"MANUAL","warning":1,"pump_on":0,"light":55.4,"soil":72.1,"temp":28.1,"humi":90.5,"ai_valid":1,"ai_name":"normal_leaf","ai_score":51,"scores":[51,24,36,60]}
```

### 3.3 字段说明

- `number`
- `USART2` 成功发送 JSON 的计数器
- 每发出 1 条 JSON 自增 1

- `frame_id`
- 最近一次有效 AI 图像帧编号
- 来自相机帧发布结果

- `mode`
- `MANUAL` 或 `AUTO`

- `warning`
- 浮球告警输入
- `1`：高电平
- `0`：低电平

- `pump_on`
- 水泵当前是否正在工作
- `1`：工作中
- `0`：关闭

- `light`
- 光照百分比，保留 `1` 位小数
- 当前换算方式：`raw=65535 -> 0.0`，`raw=0 -> 100.0`

- `soil`
- 土壤湿度百分比，保留 `1` 位小数
- 当前换算方式：`raw=65535 -> 0.0`，`raw=0 -> 100.0`

- `temp`
- 温度，单位 `C`
- 当前传输为数字，不带 `C` 字符

- `humi`
- 湿度，单位 `%`
- 当前传输为数字，不带 `%` 字符

- `ai_valid`
- `1`：AI 结果有效
- `0`：AI 结果无效

- `ai_name`
- AI 类名字符串

- `ai_score`
- 当前最终结果的主分数

- `scores`
- 固定 `4` 个分数
- 当前顺序固定如下：
- `scores[0] = normal_leaf`
- `scores[1] = curl`
- `scores[2] = dot`
- `scores[3] = yellow`

## 4. AI 类别定义

当前工程实际类别顺序如下：

| class_id | class_name |
| --- | --- |
| 0 | `normal_leaf` |
| 1 | `curl` |
| 2 | `dot` |
| 3 | `yellow` |

当 `ai_valid = 0` 时：

- `ai_name = "unknown"`
- `ai_score = 0`
- `scores = [0,0,0,0]`

## 5. STM32 -> ESP 图片分包协议

### 5.1 当前发送行为

- `STM32` 相机帧间隔当前为 `2` 秒
- `USART2` 默认每 `10` 秒检查一次是否有新图
- 只有“上一次发图之后出现了新图”才会启动一次图片发送
- 一张图发送顺序固定为：
- `IMG_BEGIN`
- 若干个 `IMG_DATA`
- `IMG_END`

### 5.2 包类型

| type | 含义 |
| --- | --- |
| `0xB1` | `IMG_BEGIN` |
| `0xB2` | `IMG_DATA` |
| `0xB3` | `IMG_END` |

### 5.3 通用包头

每个图片包都有固定 `12` 字节包头，全部为小端：

| 偏移 | 长度 | 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | 1 | `sof0` | 固定 `0x55` |
| 1 | 1 | `sof1` | 固定 `0xAA` |
| 2 | 1 | `type` | 包类型 |
| 3 | 1 | `reserved` | 固定 `0x00` |
| 4 | 4 | `frame_id` | `uint32_le` |
| 8 | 2 | `packet_index` | `uint16_le` |
| 10 | 2 | `payload_len` | `uint16_le` |

注意：

- 所有多字节字段都是小端
- ESP 必须按 `payload_len` 动态读取负载
- 不允许把 `IMG_BEGIN` 长度写死成旧版的 `18`

## 6. IMG_BEGIN 实际格式

### 6.1 包头字段

- `type = 0xB1`
- `packet_index = 0`
- `payload_len = 16`

### 6.2 负载字段

当前 `IMG_BEGIN` 负载固定 `16` 字节：

| 偏移 | 长度 | 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | 2 | `width` | `uint16_le` |
| 2 | 2 | `height` | `uint16_le` |
| 4 | 4 | `jpeg_size` | `uint32_le` |
| 8 | 1 | `ai_valid` | `0/1` |
| 9 | 1 | `ai_class_id` | `0~3` |
| 10 | 1 | `ai_score` | 主分数 |
| 11 | 1 | `score_count` | 当前固定为 `4` |
| 12 | 4 | `scores[4]` | 4 类分数 |

### 6.3 `scores[4]` 顺序

| 下标 | 类别 |
| --- | --- |
| 0 | `normal_leaf` |
| 1 | `curl` |
| 2 | `dot` |
| 3 | `yellow` |

### 6.4 整包总长度

`IMG_BEGIN` 整包总长度为：

- `12` 字节包头
- `16` 字节负载
- 总共 `28` 字节

## 7. IMG_DATA 实际格式

### 7.1 包头字段

- `type = 0xB2`
- `packet_index = 当前 JPEG 数据分包序号`
- `payload_len = 当前包 JPEG 字节数`

### 7.2 负载内容

- 负载就是 JPEG 原始字节流片段
- 当前单包最大负载：`512` 字节

因此：

- 第 1 个数据包：`packet_index = 0`
- 第 2 个数据包：`packet_index = 1`
- 依次递增

## 8. IMG_END 实际格式

### 8.1 包头字段

- `type = 0xB3`
- `packet_index = total_packets`
- `payload_len = 6`

### 8.2 负载字段

| 偏移 | 长度 | 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | 2 | `total_packets` | `uint16_le` |
| 2 | 4 | `jpeg_size` | `uint32_le` |

ESP 收到 `IMG_END` 后应校验：

- 已收 `IMG_DATA` 包数是否等于 `total_packets`
- 已拼接 JPEG 总字节数是否等于 `jpeg_size`

## 9. 一张图的完整发送顺序示例

```text
IMG_BEGIN(frame_id=15, payload_len=16)
IMG_DATA(packet_index=0, len=512)
IMG_DATA(packet_index=1, len=512)
IMG_DATA(packet_index=2, len=512)
...
IMG_END(total_packets=N, jpeg_size=xxxx)
```

注意：

- `STM32` 代码发送顺序固定是 `BEGIN -> DATA -> END`
- 如果 ESP 打印 `Ignored IMG_DATA: no active frame`
- 说明 ESP 没有正确识别 `IMG_BEGIN`
- 最常见原因是 `IMG_BEGIN` 仍按旧版长度解析，导致字节流错位

## 10. ESP 侧解析要求

### 10.1 必须同时支持文本和二进制

因为 `USART2` 上既有：

- `JSON`
- 图片二进制包
- 控制回执文本

所以 ESP 不能只写一个“按行收文本”的解析器。

### 10.2 推荐解析方式

- 在原始串口字节流中优先查找 `0x55 0xAA`
- 找到后按二进制图片包解析
- 其他可打印 ASCII 再交给文本行解析器

建议：

- 图片包解析优先级高于文本行解析
- `payload_len` 必须动态读取
- `score_count` 必须动态读取
- 不要写死旧版 `scores[6]`
- 不要写死旧版 `IMG_BEGIN payload_len=18`

## 11. ESP -> STM32 控制命令

### 11.1 命令结束符

以下字符会被 STM32 视为一条命令结束：

- `\r`
- `\n`
- `;`

建议 ESP 统一发送：

```text
\r\n
```

### 11.2 命令预处理

STM32 收到命令后会先：

- 去掉空格
- 去掉 `tab`
- 小写转大写

因此以下命令会被视为等价：

- `AUTO`
- `auto`
- ` mode = auto `

### 11.3 切换自动模式

支持以下任一命令：

- `AUTO`
- `MODE=AUTO`
- `M=1`

成功后回发：

```text
OK:MODE=AUTO
```

### 11.4 切换手动模式

支持以下任一命令：

- `MANUAL`
- `MODE=MANUAL`
- `M=0`

成功后回发：

```text
OK:MODE=MANUAL
```

### 11.5 手动浇水

支持以下任一命令：

- `WATER`
- `WATER=1`
- `PUMP=1`

成功接收后立即回发：

```text
OK:PUMP=ON
```

实际行为：

- 水泵引脚拉高 `3` 秒
- `3` 秒后自动关闭
- 当前没有串口停泵命令

### 11.6 默认模式

- 上电默认模式：`MANUAL`

## 12. ESP 调试建议

如果 ESP 侧已经看到：

- 文本 JSON
- 串口助手里的乱码 JPEG

但又打印：

```text
Ignored IMG_DATA: no active frame.
```

优先检查以下问题：

- 是否仍按旧版 `IMG_BEGIN payload_len=18` 解析
- 是否仍按旧版 `scores[6]` 解析
- 是否没有按包头 `payload_len` 动态读取
- 是否文本解析器把二进制流吃掉了
- 是否没有以 `0x55 0xAA` 作为图片包同步头

## 13. 当前协议未包含的机制

当前版本没有这些功能：

- ACK
- 重传
- CRC
- 丢包恢复
- 多帧缓存队列

因此 ESP 第一版实现建议：

- 按顺序接收
- 校验长度
- 当前帧错误就整帧丢弃
- 等下一帧重新开始

