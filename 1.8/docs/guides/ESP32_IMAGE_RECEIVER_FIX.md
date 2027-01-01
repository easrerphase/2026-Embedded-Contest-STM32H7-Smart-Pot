# ESP32 Image Receiver Fix

本文件用于说明为什么当前 `ESP32` 侧图片接收失败，以及接收端代码需要如何修改，才能和 `1.8` 工程里的 `STM32 USART2` 图片协议保持一致。

适用 STM32 工程：

- `<project-root>`

适用 ESP 接收代码：

- `<project-root>\esp32_h7_to_miniprogram_bridge(1).ino`

## 1. 当前现象

ESP 串口日志会出现：

```text
Ignored IMG_DATA: no active frame.
```

这说明：

- `ESP` 已经收到了 `IMG_DATA`
- 但 `ESP` 没有成功建立当前图片帧状态
- 也就是说，前面的 `IMG_BEGIN` 没有被正确识别

## 2. 根因

根因不是 STM32 没有发图片，而是 `ESP` 接收端仍然残留旧版 6 分类协议逻辑。

### 2.1 STM32 当前实际协议

当前 `1.8` 工程里，`STM32` 发出的 `IMG_BEGIN` 是新格式：

- `score_count = 4`
- `scores[4]`
- `IMG_BEGIN payload_len = 16`

实际负载结构如下：

| 偏移 | 长度 | 字段 |
| --- | --- | --- |
| 0 | 2 | `width` |
| 2 | 2 | `height` |
| 4 | 4 | `jpeg_size` |
| 8 | 1 | `ai_valid` |
| 9 | 1 | `ai_class_id` |
| 10 | 1 | `ai_score` |
| 11 | 1 | `score_count` |
| 12 | 4 | `scores[4]` |

总负载长度：

- `16` 字节

### 2.2 ESP 当前错误逻辑

当前 `esp32_h7_to_miniprogram_bridge(1).ino` 里仍然写着旧版常量：

```cpp
const size_t RAW_SCORE_COUNT = 6U;
const size_t IMG_BEGIN_PAYLOAD_SIZE = 18U;
```

并且仍然强制要求：

```cpp
if (h7PacketType == IMG_TYPE_BEGIN && h7PacketPayloadLength != IMG_BEGIN_PAYLOAD_SIZE)
```

这意味着：

- STM32 发来 `IMG_BEGIN payload_len = 16`
- ESP 却要求 `18`
- 所以前面的 `IMG_BEGIN` 会被直接丢弃
- 后面的 `IMG_DATA` 虽然收到，但因为当前没有活动帧，就会打印：

```text
Ignored IMG_DATA: no active frame.
```

## 3. 当前 STM32 图片协议关键点

### 3.1 包头

每个图片包固定 `12` 字节头：

| 偏移 | 长度 | 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | 1 | `sof0` | 固定 `0x55` |
| 1 | 1 | `sof1` | 固定 `0xAA` |
| 2 | 1 | `type` | `0xB1/0xB2/0xB3` |
| 3 | 1 | `reserved` | 固定 `0x00` |
| 4 | 4 | `frame_id` | 小端 |
| 8 | 2 | `packet_index` | 小端 |
| 10 | 2 | `payload_len` | 小端 |

### 3.2 图片包类型

| type | 含义 |
| --- | --- |
| `0xB1` | `IMG_BEGIN` |
| `0xB2` | `IMG_DATA` |
| `0xB3` | `IMG_END` |

### 3.3 当前 AI 顺序

当前 `scores[4]` 顺序固定为：

| 下标 | 类别 |
| --- | --- |
| 0 | `normal_leaf` |
| 1 | `curl` |
| 2 | `dot` |
| 3 | `yellow` |

## 4. ESP 接收端必须修改的点

下面这些点必须改，否则仍然会失败。

### 4.1 把 `RAW_SCORE_COUNT` 从 `6` 改成 `4`

当前错误：

```cpp
const size_t RAW_SCORE_COUNT = 6U;
```

应改为：

```cpp
const size_t RAW_SCORE_COUNT = 4U;
```

### 4.2 把 `IMG_BEGIN_PAYLOAD_SIZE` 从 `18` 改成 `16`

当前错误：

```cpp
const size_t IMG_BEGIN_PAYLOAD_SIZE = 18U;
```

应改为：

```cpp
const size_t IMG_BEGIN_PAYLOAD_SIZE = 16U;
```

### 4.3 删除旧版 6 类压缩映射逻辑

当前代码仍在做旧版 6 类转 4 类：

- `mapRawScoresToDisplayScores(...)`
- `mapRawAiClassIdToDisplayId(...)`

这套逻辑是旧协议残留。

当前 STM32 已经直接发 4 类：

- 不需要再把 `6 -> 4`
- 不需要再把旧 `ai_class_id` 映射成新 `ai_class_id`

因此建议：

- 删除 `mapRawScoresToDisplayScores(...)`
- 删除 `mapRawAiClassIdToDisplayId(...)`
- 直接按 `scores[4]` 使用
- 直接按 `ai_class_id` 使用

### 4.4 `beginImageFrame(...)` 直接使用收到的 4 类分数

当前错误思路：

- 先读成 `rawScores[6]`
- 再做旧版压缩映射

当前正确思路：

- `scoreCount` 应该直接为 `4`
- 直接复制 `scoresRaw[0..3]` 到 `imageFrame.scores[0..3]`

### 4.5 `extractJsonScores(...)` 也不要再按旧 6 类兼容

当前 JSON 已经是：

```json
"scores":[a,b,c,d]
```

所以：

- 不需要 `RAW_SCORE_COUNT = 6`
- 不需要旧版 6 类转 4 类压缩逻辑
- 直接按 4 个值解析即可

## 5. 建议改法

### 5.1 常量改成这样

```cpp
const size_t SCORE_COUNT = 4U;
const size_t RAW_SCORE_COUNT = 4U;
const size_t IMG_BEGIN_PAYLOAD_SIZE = 16U;
```

### 5.2 `IMG_BEGIN` 解析逻辑改成这样

```cpp
const uint16_t width = readLe16(payload);
const uint16_t height = readLe16(payload + 2U);
const uint32_t jpegSize = readLe32(payload + 4U);
const uint8_t aiValid = payload[8];
const uint8_t aiClassId = payload[9];
const uint8_t aiScore = payload[10];
const uint8_t scoreCount = payload[11];
```

然后要求：

- `scoreCount` 应为 `4`
- `scores` 从 `payload + 12` 开始连续取 `4` 个字节

### 5.3 `beginImageFrame(...)` 建议逻辑

建议直接：

```cpp
imageFrame.aiClassId = aiClassId;
imageFrame.scoreCount = scoreCount;

for (size_t i = 0; i < SCORE_COUNT; ++i) {
  imageFrame.scores[i] = (i < scoreCount) ? scoresRaw[i] : 0;
}
```

不要再做旧版 6 类兼容映射。

## 6. 修改完成后的预期日志

### 6.1 当前错误日志

```text
Ignored IMG_DATA: no active frame.
```

### 6.2 修改正确后应看到

应先看到类似：

```text
IMG_BEGIN frame -> 15, size -> 10352, width -> 224, height -> 224
```

然后结束时看到：

```text
IMG_END frame -> 15, packets -> N, bytes -> 10352
POST image frame -> 15, bytes -> 10352
```

如果仍然看到：

```text
Dropped image packet: IMG_BEGIN payload mismatch.
```

说明 `IMG_BEGIN_PAYLOAD_SIZE` 还没改对。

## 7. 需要重点检查的函数

ESP 接收端应重点修改这些位置：

- 常量定义区：
- `RAW_SCORE_COUNT`
- `IMG_BEGIN_PAYLOAD_SIZE`

- 旧版兼容函数：
- `mapRawScoresToDisplayScores(...)`
- `mapRawAiClassIdToDisplayId(...)`

- 图片帧建立函数：
- `beginImageFrame(...)`

- 图片解析入口：
- `handleImagePacket(...)`

- 包头校验：
- `parsePacketHeader()`

- JSON 分数字段解析：
- `extractJsonScores(...)`

## 8. 一句话结论

当前失败原因就是：

- STM32 发的是新协议：`IMG_BEGIN payload_len = 16`，`scores[4]`
- ESP 还在按旧协议：`IMG_BEGIN payload_len = 18`，`RAW_SCORE_COUNT = 6`

只要 ESP 接收端完全切到当前 4 类协议，图片传输就能继续往下走。

