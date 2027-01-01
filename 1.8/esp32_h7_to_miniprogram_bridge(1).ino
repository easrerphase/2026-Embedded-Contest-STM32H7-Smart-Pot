#include <HTTPClient.h>
#include <WiFi.h>
#include <stdlib.h>

static const bool USE_MOCK_H7_INPUT = false;

const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char *BACKEND_HOST = "http://192.168.137.1:3000";
const char *DEVICE_ID = "esp32s3_001";
const int STATUS_LED_PIN = 48;

const uint32_t H7_UART_BAUD = 115200U;
const int H7_UART_RX_PIN = 16;
const int H7_UART_TX_PIN = 17;
const size_t H7_UART_RX_BUFFER_BYTES = 8192U;

const unsigned long WIFI_RETRY_INTERVAL_MS = 10000UL;
const unsigned long MOCK_STATUS_INTERVAL_MS = 2000UL;
const unsigned long COMMAND_POLL_INTERVAL_MS = 1200UL;
const unsigned long WATER_PULSE_MS = 3000UL;

const size_t SCORE_COUNT = 4U;
const size_t RAW_SCORE_COUNT = 6U;
const size_t H7_TEXT_LINE_MAX = 384U;
const size_t IMG_PACKET_HEADER_SIZE = 12U;
const size_t IMG_BEGIN_PAYLOAD_SIZE = 18U;
const size_t IMG_END_PAYLOAD_SIZE = 6U;
const size_t IMG_MAX_PACKET_PAYLOAD = 768U;
const size_t IMG_MAX_JPEG_SIZE = 512U * 1024U;

const uint8_t IMG_SOF0 = 0x55;
const uint8_t IMG_SOF1 = 0xAA;
const uint8_t IMG_TYPE_BEGIN = 0xB1;
const uint8_t IMG_TYPE_DATA = 0xB2;
const uint8_t IMG_TYPE_END = 0xB3;

const char *AI_CLASS_NAMES[SCORE_COUNT] = {
  "normal_leaf",
  "curl",
  "dot",
  "yellow"
};

const char *MOCK_STATUS_MESSAGES[] = {
  "{\"number\":514,\"frame_id\":0,\"mode\":\"MANUAL\",\"warning\":0,\"pump_on\":0,\"light\":74.4,\"soil\":1.0,\"temp\":28.8,\"humi\":86.6,\"ai_valid\":0,\"ai_name\":\"unknown\",\"ai_score\":0,\"scores\":[0,0,0,0]}",
  "{\"number\":515,\"frame_id\":0,\"mode\":\"MANUAL\",\"warning\":0,\"pump_on\":0,\"light\":74.5,\"soil\":1.2,\"temp\":28.8,\"humi\":86.6,\"ai_valid\":0,\"ai_name\":\"unknown\",\"ai_score\":0,\"scores\":[0,0,0,0]}"
};

const size_t MOCK_STATUS_MESSAGE_COUNT = sizeof(MOCK_STATUS_MESSAGES) / sizeof(MOCK_STATUS_MESSAGES[0]);

struct DeviceStatus {
  unsigned long number;
  unsigned long frameId;
  String mode;
  int warning;
  int pumpOn;
  float light;
  float soil;
  float temp;
  float humi;
  int aiValid;
  String aiName;
  int aiScore;
  int scores[SCORE_COUNT];
};

struct ImageFrameState {
  bool active;
  uint32_t frameId;
  uint16_t width;
  uint16_t height;
  uint32_t jpegSize;
  uint8_t aiValid;
  uint8_t aiClassId;
  uint8_t aiScore;
  uint8_t scoreCount;
  int scores[SCORE_COUNT];
  uint16_t nextPacketIndex;
  uint16_t receivedPacketCount;
  size_t receivedBytes;
  uint8_t *jpegBuffer;
};

enum H7ParserState {
  H7_FIND_SOF = 0,
  H7_READ_HEADER = 1,
  H7_READ_PAYLOAD = 2
};

DeviceStatus currentStatus = {
  0UL,
  0UL,
  "MANUAL",
  0,
  0,
  0.0f,
  0.0f,
  0.0f,
  0.0f,
  0,
  "unknown",
  0,
  {0, 0, 0, 0}
};

ImageFrameState imageFrame = {
  false,
  0UL,
  0U,
  0U,
  0UL,
  0U,
  0U,
  0U,
  0U,
  {0, 0, 0, 0},
  0U,
  0U,
  0U,
  nullptr
};

unsigned long lastWifiRetryAt = 0UL;
unsigned long lastMockStatusAt = 0UL;
unsigned long lastCommandPollAt = 0UL;
unsigned long mockWaterPulseEndsAt = 0UL;
unsigned long mockNumberCounter = 514UL;
size_t mockStatusIndex = 0U;

bool mockModeOverrideActive = false;
String mockModeOverride = "MANUAL";
String h7TextBuffer;

H7ParserState h7ParserState = H7_FIND_SOF;
bool h7SawPendingSof0 = false;
uint8_t h7PacketHeader[IMG_PACKET_HEADER_SIZE];
size_t h7PacketHeaderOffset = 0U;
uint8_t h7PacketPayload[IMG_MAX_PACKET_PAYLOAD];
size_t h7PacketPayloadOffset = 0U;
uint16_t h7PacketPayloadLength = 0U;
uint8_t h7PacketType = 0U;
uint32_t h7PacketFrameId = 0U;
uint16_t h7PacketIndex = 0U;

void setStatusLedColor(int red, int green, int blue) {
  neopixelWrite(STATUS_LED_PIN, red, green, blue);
}

void showWifiDisconnected() {
  setStatusLedColor(18, 0, 0);
}

void showWifiConnectedIdle() {
  setStatusLedColor(0, 0, 18);
}

void showPostSuccess() {
  setStatusLedColor(0, 18, 0);
}

void showPostFail() {
  setStatusLedColor(18, 12, 0);
}

void showCommandReceived() {
  setStatusLedColor(12, 0, 18);
}

void showWaterPulseActive() {
  setStatusLedColor(0, 18, 18);
}

String buildStatusApiUrl() {
  return String(BACKEND_HOST) + "/device/status";
}

String buildCommandApiUrl() {
  return String(BACKEND_HOST) + "/device/command?device_id=" + DEVICE_ID;
}

String buildImageApiUrl() {
  String url = String(BACKEND_HOST) + "/device/image";
  url += "?device_id=";
  url += DEVICE_ID;
  url += "&frame_id=";
  url += String(imageFrame.frameId);
  url += "&width=";
  url += String(imageFrame.width);
  url += "&height=";
  url += String(imageFrame.height);
  url += "&jpeg_size=";
  url += String((unsigned long)imageFrame.jpegSize);
  url += "&ai_valid=";
  url += String(imageFrame.aiValid);
  url += "&ai_class_id=";
  url += String(imageFrame.aiClassId);
  url += "&ai_score=";
  url += String(imageFrame.aiScore);
  url += "&score_count=";
  url += String(imageFrame.scoreCount);
  url += "&scores=";

  for (size_t index = 0U; index < SCORE_COUNT; ++index) {
    if (index > 0U) {
      url += ",";
    }
    url += String(imageFrame.scores[index]);
  }

  return url;
}

void connectWifi() {
  Serial.print("Connecting Wi-Fi: ");
  Serial.println(WIFI_SSID);
  showWifiDisconnected();
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

String escapeJson(const String &input) {
  String output;
  output.reserve(input.length() + 8U);

  for (size_t index = 0U; index < input.length(); ++index) {
    const char c = input[index];
    if (c == '\\' || c == '"') {
      output += '\\';
    }
    output += c;
  }

  return output;
}

bool parseUnsignedLongSlice(const String &slice, unsigned long &target) {
  char *endPtr = nullptr;
  const unsigned long value = strtoul(slice.c_str(), &endPtr, 10);
  if (endPtr == slice.c_str()) {
    return false;
  }

  target = value;
  return true;
}

bool parseIntSlice(const String &slice, int &target) {
  char *endPtr = nullptr;
  const long value = strtol(slice.c_str(), &endPtr, 10);
  if (endPtr == slice.c_str()) {
    return false;
  }

  target = (int)value;
  return true;
}

bool parseFloatSlice(const String &slice, float &target) {
  char *endPtr = nullptr;
  const float value = strtof(slice.c_str(), &endPtr);
  if (endPtr == slice.c_str()) {
    return false;
  }

  target = value;
  return true;
}

bool extractJsonStringField(const String &json, const char *key, String &target) {
  const String prefix = String("\"") + key + "\":\"";
  int start = json.indexOf(prefix);
  if (start < 0) {
    return false;
  }

  start += prefix.length();
  const int end = json.indexOf('"', start);
  if (end < 0) {
    return false;
  }

  target = json.substring(start, end);
  return true;
}

bool extractJsonNumberSlice(const String &json, const char *key, String &slice) {
  const String prefix = String("\"") + key + "\":";
  int start = json.indexOf(prefix);
  if (start < 0) {
    return false;
  }

  start += prefix.length();
  while (start < (int)json.length() && json[start] == ' ') {
    start += 1;
  }

  int end = start;
  while (end < (int)json.length()) {
    const char c = json[end];
    if ((c >= '0' && c <= '9') || c == '.' || c == '-') {
      end += 1;
      continue;
    }
    break;
  }

  if (end <= start) {
    return false;
  }

  slice = json.substring(start, end);
  return true;
}

bool extractJsonIntField(const String &json, const char *key, int &target) {
  String slice;
  return extractJsonNumberSlice(json, key, slice) && parseIntSlice(slice, target);
}

bool extractJsonUnsignedLongField(const String &json, const char *key, unsigned long &target) {
  String slice;
  return extractJsonNumberSlice(json, key, slice) && parseUnsignedLongSlice(slice, target);
}

bool extractJsonFloatField(const String &json, const char *key, float &target) {
  String slice;
  return extractJsonNumberSlice(json, key, slice) && parseFloatSlice(slice, target);
}

int maxIntValue(int left, int right) {
  return left > right ? left : right;
}

void mapRawScoresToDisplayScores(const int raw[RAW_SCORE_COUNT], int target[SCORE_COUNT]) {
  target[0] = raw[0];
  target[1] = maxIntValue(raw[1], raw[2]);
  target[2] = maxIntValue(raw[3], raw[4]);
  target[3] = raw[5];
}

uint8_t mapRawAiClassIdToDisplayId(uint8_t rawClassId) {
  switch (rawClassId) {
    case 0U:
      return 0U;
    case 1U:
    case 2U:
      return 1U;
    case 3U:
    case 4U:
      return 2U;
    case 5U:
      return 3U;
    default:
      return 0U;
  }
}

String normalizeAiName(const String &rawName) {
  String normalized = rawName;
  normalized.trim();

  if (normalized == "healthy" || normalized == "normal_leaf") {
    return "normal_leaf";
  }

  if (normalized == "leaf_curl_down" || normalized == "leaf_curl_up" || normalized == "curl") {
    return "curl";
  }

  if (normalized == "leaf_edge_burn" || normalized == "leaf_spot" || normalized == "dot") {
    return "dot";
  }

  if (normalized == "yellowing" || normalized == "yellow") {
    return "yellow";
  }

  return normalized;
}

bool extractJsonScores(const String &json, int target[SCORE_COUNT]) {
  const String prefix = "\"scores\":[";
  const int start = json.indexOf(prefix);
  if (start < 0) {
    return false;
  }

  const int bodyStart = start + prefix.length();
  const int end = json.indexOf(']', bodyStart);
  if (end < 0) {
    return false;
  }

  const String slice = json.substring(bodyStart, end);
  int parsedValues[RAW_SCORE_COUNT] = {0, 0, 0, 0, 0, 0};
  int cursor = 0;
  size_t parsedCount = 0U;

  while (cursor < (int)slice.length() && parsedCount < RAW_SCORE_COUNT) {
    const int comma = slice.indexOf(',', cursor);
    String part = comma >= 0 ? slice.substring(cursor, comma) : slice.substring(cursor);
    int parsed = 0;
    part.trim();
    parseIntSlice(part, parsed);
    parsedValues[parsedCount++] = parsed;
    cursor = comma < 0 ? slice.length() : comma + 1;
  }

  if (parsedCount >= RAW_SCORE_COUNT) {
    mapRawScoresToDisplayScores(parsedValues, target);
    return true;
  }

  for (size_t index = 0U; index < SCORE_COUNT; ++index) {
    target[index] = index < parsedCount ? parsedValues[index] : 0;
  }

  return true;
}

void applyMockOverrides() {
  if (mockModeOverrideActive) {
    currentStatus.mode = mockModeOverride;
  }

  if (mockWaterPulseEndsAt > millis()) {
    currentStatus.pumpOn = 1;
    showWaterPulseActive();
  } else {
    currentStatus.pumpOn = 0;
  }
}

void applyStatusJson(const String &line, bool fromMock) {
  unsigned long number = currentStatus.number;
  unsigned long frameId = currentStatus.frameId;
  String mode = currentStatus.mode;
  int warning = currentStatus.warning;
  int pumpOn = currentStatus.pumpOn;
  float light = currentStatus.light;
  float soil = currentStatus.soil;
  float temp = currentStatus.temp;
  float humi = currentStatus.humi;
  int aiValid = currentStatus.aiValid;
  String aiName = currentStatus.aiName;
  int aiScore = currentStatus.aiScore;
  int scores[SCORE_COUNT] = {0, 0, 0, 0};

  extractJsonUnsignedLongField(line, "number", number);
  extractJsonUnsignedLongField(line, "frame_id", frameId);
  extractJsonStringField(line, "mode", mode);
  extractJsonIntField(line, "warning", warning);
  extractJsonIntField(line, "pump_on", pumpOn);
  extractJsonFloatField(line, "light", light);
  extractJsonFloatField(line, "soil", soil);
  extractJsonFloatField(line, "temp", temp);
  extractJsonFloatField(line, "humi", humi);
  extractJsonIntField(line, "ai_valid", aiValid);
  extractJsonStringField(line, "ai_name", aiName);
  extractJsonIntField(line, "ai_score", aiScore);
  extractJsonScores(line, scores);

  currentStatus.number = fromMock ? mockNumberCounter++ : number;
  currentStatus.frameId = frameId;
  currentStatus.mode = mode;
  currentStatus.warning = warning;
  currentStatus.pumpOn = pumpOn;
  currentStatus.light = light;
  currentStatus.soil = soil;
  currentStatus.temp = temp;
  currentStatus.humi = humi;
  currentStatus.aiValid = aiValid;
  currentStatus.aiName = normalizeAiName(aiName);
  currentStatus.aiScore = aiScore;

  for (size_t index = 0U; index < SCORE_COUNT; ++index) {
    currentStatus.scores[index] = scores[index];
  }

  if (fromMock) {
    applyMockOverrides();
  }

  Serial.print("STM32 JSON -> ");
  Serial.println(line);
}

String buildStatusJson() {
  String json = "{";
  json += "\"device_id\":\"";
  json += DEVICE_ID;
  json += "\",";
  json += "\"online\":true,";
  json += "\"number\":";
  json += String(currentStatus.number);
  json += ",";
  json += "\"frame_id\":";
  json += String(currentStatus.frameId);
  json += ",";
  json += "\"mode\":\"";
  json += currentStatus.mode;
  json += "\",";
  json += "\"warning\":";
  json += String(currentStatus.warning);
  json += ",";
  json += "\"pump_on\":";
  json += String(currentStatus.pumpOn);
  json += ",";
  json += "\"light\":";
  json += String(currentStatus.light, 1);
  json += ",";
  json += "\"soil\":";
  json += String(currentStatus.soil, 1);
  json += ",";
  json += "\"temp\":";
  json += String(currentStatus.temp, 1);
  json += ",";
  json += "\"humi\":";
  json += String(currentStatus.humi, 1);
  json += ",";
  json += "\"ai_valid\":";
  json += String(currentStatus.aiValid);
  json += ",";
  json += "\"ai_name\":\"";
  json += escapeJson(currentStatus.aiName);
  json += "\",";
  json += "\"ai_score\":";
  json += String(currentStatus.aiScore);
  json += ",";
  json += "\"scores\":[";

  for (size_t index = 0U; index < SCORE_COUNT; ++index) {
    if (index > 0U) {
      json += ",";
    }
    json += String(currentStatus.scores[index]);
  }

  json += "]}";
  return json;
}

bool postDeviceStatus() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Skipped status POST: Wi-Fi disconnected.");
    showPostFail();
    return false;
  }

  HTTPClient http;
  const String url = buildStatusApiUrl();
  const String payload = buildStatusJson();

  http.begin(url);
  http.addHeader("Content-Type", "application/json");

  Serial.print("POST status -> ");
  Serial.println(payload);

  const int httpCode = http.POST(payload);
  Serial.print("POST status code -> ");
  Serial.println(httpCode);

  if (httpCode > 0) {
    Serial.print("POST status response -> ");
    Serial.println(http.getString());
    showPostSuccess();
    http.end();
    return true;
  }

  Serial.print("POST status error -> ");
  Serial.println(http.errorToString(httpCode));
  showPostFail();
  http.end();
  return false;
}

bool postDeviceImage() {
  if (!imageFrame.active || imageFrame.jpegBuffer == nullptr || imageFrame.receivedBytes == 0U) {
    Serial.println("Skipped image POST: no complete JPEG frame.");
    return false;
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Skipped image POST: Wi-Fi disconnected.");
    showPostFail();
    return false;
  }

  HTTPClient http;
  const String url = buildImageApiUrl();

  http.begin(url);
  http.addHeader("Content-Type", "application/octet-stream");

  Serial.print("POST image frame -> ");
  Serial.print(imageFrame.frameId);
  Serial.print(", bytes -> ");
  Serial.println((unsigned long)imageFrame.receivedBytes);

  const int httpCode = http.POST((uint8_t *)imageFrame.jpegBuffer, imageFrame.receivedBytes);
  Serial.print("POST image code -> ");
  Serial.println(httpCode);

  if (httpCode > 0) {
    Serial.print("POST image response -> ");
    Serial.println(http.getString());
    showPostSuccess();
    http.end();
    return true;
  }

  Serial.print("POST image error -> ");
  Serial.println(http.errorToString(httpCode));
  showPostFail();
  http.end();
  return false;
}

void resetImageFrame(const char *reason) {
  if (reason && reason[0] != '\0') {
    Serial.print("Reset image frame -> ");
    Serial.println(reason);
  }

  if (imageFrame.jpegBuffer != nullptr) {
    free(imageFrame.jpegBuffer);
  }

  imageFrame.active = false;
  imageFrame.frameId = 0U;
  imageFrame.width = 0U;
  imageFrame.height = 0U;
  imageFrame.jpegSize = 0U;
  imageFrame.aiValid = 0U;
  imageFrame.aiClassId = 0U;
  imageFrame.aiScore = 0U;
  imageFrame.scoreCount = 0U;
  imageFrame.nextPacketIndex = 0U;
  imageFrame.receivedPacketCount = 0U;
  imageFrame.receivedBytes = 0U;
  imageFrame.jpegBuffer = nullptr;

  for (size_t index = 0U; index < SCORE_COUNT; ++index) {
    imageFrame.scores[index] = 0;
  }
}

uint16_t readLe16(const uint8_t *buffer) {
  return (uint16_t)buffer[0] | ((uint16_t)buffer[1] << 8);
}

uint32_t readLe32(const uint8_t *buffer) {
  return (uint32_t)buffer[0] |
         ((uint32_t)buffer[1] << 8) |
         ((uint32_t)buffer[2] << 16) |
         ((uint32_t)buffer[3] << 24);
}

void syncStatusFromImageMeta() {
  currentStatus.frameId = imageFrame.frameId;
  currentStatus.aiValid = imageFrame.aiValid;
  currentStatus.aiScore = imageFrame.aiScore;

  if (imageFrame.aiClassId < SCORE_COUNT) {
    currentStatus.aiName = AI_CLASS_NAMES[imageFrame.aiClassId];
  }

  for (size_t index = 0U; index < SCORE_COUNT; ++index) {
    currentStatus.scores[index] = imageFrame.scores[index];
  }
}

bool beginImageFrame(uint32_t frameId,
                     uint16_t width,
                     uint16_t height,
                     uint32_t jpegSize,
                     uint8_t aiValid,
                     uint8_t aiClassId,
                     uint8_t aiScore,
                     uint8_t scoreCount,
                     const uint8_t *scoresRaw) {
  int rawScores[RAW_SCORE_COUNT] = {0, 0, 0, 0, 0, 0};
  resetImageFrame("");

  if (jpegSize == 0U || jpegSize > IMG_MAX_JPEG_SIZE) {
    Serial.print("Rejected image frame, jpeg_size -> ");
    Serial.println((unsigned long)jpegSize);
    return false;
  }

  uint8_t *buffer = (uint8_t *)malloc(jpegSize);
  if (buffer == nullptr) {
    Serial.print("malloc failed for jpeg_size -> ");
    Serial.println((unsigned long)jpegSize);
    return false;
  }

  imageFrame.active = true;
  imageFrame.frameId = frameId;
  imageFrame.width = width;
  imageFrame.height = height;
  imageFrame.jpegSize = jpegSize;
  imageFrame.aiValid = aiValid;
  imageFrame.aiClassId = mapRawAiClassIdToDisplayId(aiClassId);
  imageFrame.aiScore = aiScore;
  imageFrame.scoreCount = SCORE_COUNT;
  imageFrame.nextPacketIndex = 0U;
  imageFrame.receivedPacketCount = 0U;
  imageFrame.receivedBytes = 0U;
  imageFrame.jpegBuffer = buffer;

  for (size_t index = 0U; index < RAW_SCORE_COUNT; ++index) {
    rawScores[index] = index < scoreCount ? scoresRaw[index] : 0;
  }
  mapRawScoresToDisplayScores(rawScores, imageFrame.scores);

  syncStatusFromImageMeta();

  Serial.print("IMG_BEGIN frame -> ");
  Serial.print(imageFrame.frameId);
  Serial.print(", size -> ");
  Serial.print((unsigned long)imageFrame.jpegSize);
  Serial.print(", width -> ");
  Serial.print(imageFrame.width);
  Serial.print(", height -> ");
  Serial.println(imageFrame.height);
  return true;
}

bool appendImageData(uint32_t frameId, uint16_t packetIndex, const uint8_t *payload, uint16_t payloadLength) {
  if (!imageFrame.active) {
    Serial.println("Ignored IMG_DATA: no active frame.");
    return false;
  }

  if (imageFrame.frameId != frameId) {
    resetImageFrame("frame_id mismatch on IMG_DATA");
    return false;
  }

  if (packetIndex != imageFrame.nextPacketIndex) {
    resetImageFrame("packet_index mismatch on IMG_DATA");
    return false;
  }

  if (imageFrame.receivedBytes + payloadLength > imageFrame.jpegSize) {
    resetImageFrame("jpeg_size overflow on IMG_DATA");
    return false;
  }

  memcpy(imageFrame.jpegBuffer + imageFrame.receivedBytes, payload, payloadLength);
  imageFrame.receivedBytes += payloadLength;
  imageFrame.receivedPacketCount += 1U;
  imageFrame.nextPacketIndex += 1U;
  return true;
}

bool finishImageFrame(uint32_t frameId, uint16_t packetIndex, const uint8_t *payload, uint16_t payloadLength) {
  if (!imageFrame.active) {
    Serial.println("Ignored IMG_END: no active frame.");
    return false;
  }

  if (imageFrame.frameId != frameId || payloadLength != IMG_END_PAYLOAD_SIZE) {
    resetImageFrame("invalid IMG_END header");
    return false;
  }

  const uint16_t totalPackets = readLe16(payload);
  const uint32_t jpegSize = readLe32(payload + 2U);

  if (packetIndex != totalPackets) {
    resetImageFrame("IMG_END packet_index mismatch");
    return false;
  }

  if (imageFrame.receivedPacketCount != totalPackets) {
    resetImageFrame("IMG_END total_packets mismatch");
    return false;
  }

  if (imageFrame.receivedBytes != jpegSize || imageFrame.receivedBytes != imageFrame.jpegSize) {
    resetImageFrame("IMG_END jpeg_size mismatch");
    return false;
  }

  Serial.print("IMG_END frame -> ");
  Serial.print(frameId);
  Serial.print(", packets -> ");
  Serial.print(totalPackets);
  Serial.print(", bytes -> ");
  Serial.println((unsigned long)imageFrame.receivedBytes);

  postDeviceImage();
  resetImageFrame("");
  return true;
}

void handleImagePacket(uint8_t type,
                       uint32_t frameId,
                       uint16_t packetIndex,
                       const uint8_t *payload,
                       uint16_t payloadLength) {
  if (type == IMG_TYPE_BEGIN) {
    if (payloadLength != IMG_BEGIN_PAYLOAD_SIZE) {
      Serial.println("Dropped IMG_BEGIN: payload length mismatch.");
      return;
    }

    const uint16_t width = readLe16(payload);
    const uint16_t height = readLe16(payload + 2U);
    const uint32_t jpegSize = readLe32(payload + 4U);
    const uint8_t aiValid = payload[8];
    const uint8_t aiClassId = payload[9];
    const uint8_t aiScore = payload[10];
    const uint8_t scoreCount = payload[11];
    beginImageFrame(frameId, width, height, jpegSize, aiValid, aiClassId, aiScore, scoreCount, payload + 12U);
    return;
  }

  if (type == IMG_TYPE_DATA) {
    appendImageData(frameId, packetIndex, payload, payloadLength);
    return;
  }

  if (type == IMG_TYPE_END) {
    finishImageFrame(frameId, packetIndex, payload, payloadLength);
  }
}

void resetPacketParser() {
  h7ParserState = H7_FIND_SOF;
  h7SawPendingSof0 = false;
  h7PacketHeaderOffset = 0U;
  h7PacketPayloadOffset = 0U;
  h7PacketPayloadLength = 0U;
  h7PacketType = 0U;
  h7PacketFrameId = 0U;
  h7PacketIndex = 0U;
}

void flushTextLine() {
  if (!h7TextBuffer.length()) {
    return;
  }

  String line = h7TextBuffer;
  h7TextBuffer = "";

  line.trim();
  if (!line.length()) {
    return;
  }

  if (line[0] == '{') {
    applyStatusJson(line, false);
    postDeviceStatus();
    return;
  }

  String normalized = line;
  normalized.toUpperCase();

  Serial.print("STM32 ACK -> ");
  Serial.println(line);

  if (normalized.startsWith("OK:MODE=AUTO") || normalized.startsWith("OK MODE=AUTO")) {
    showCommandReceived();
    currentStatus.mode = "AUTO";
    if (USE_MOCK_H7_INPUT) {
      mockModeOverrideActive = true;
      mockModeOverride = "AUTO";
    }
    postDeviceStatus();
    return;
  }

  if (normalized.startsWith("OK:MODE=MANUAL") || normalized.startsWith("OK MODE=MANUAL")) {
    showCommandReceived();
    currentStatus.mode = "MANUAL";
    if (USE_MOCK_H7_INPUT) {
      mockModeOverrideActive = true;
      mockModeOverride = "MANUAL";
    }
    postDeviceStatus();
    return;
  }

  if (normalized.startsWith("OK:PUMP=ON") || normalized.startsWith("OK PUMP=ON")) {
    showWaterPulseActive();
    currentStatus.pumpOn = 1;
    if (USE_MOCK_H7_INPUT) {
      mockWaterPulseEndsAt = millis() + WATER_PULSE_MS;
    }
    postDeviceStatus();
  }
}

void feedTextByte(uint8_t incoming) {
  if (incoming == '\r' || incoming == '\n' || incoming == ';') {
    flushTextLine();
    return;
  }

  if (incoming == '\t') {
    incoming = ' ';
  }

  if (incoming < 32U || incoming > 126U) {
    return;
  }

  h7TextBuffer += (char)incoming;
  if (h7TextBuffer.length() > H7_TEXT_LINE_MAX) {
    Serial.println("Dropped overlong USART2 text line.");
    h7TextBuffer = "";
  }
}

bool parsePacketHeader() {
  h7PacketType = h7PacketHeader[2];
  h7PacketFrameId = readLe32(h7PacketHeader + 4U);
  h7PacketIndex = readLe16(h7PacketHeader + 8U);
  h7PacketPayloadLength = readLe16(h7PacketHeader + 10U);

  if (h7PacketType != IMG_TYPE_BEGIN && h7PacketType != IMG_TYPE_DATA && h7PacketType != IMG_TYPE_END) {
    Serial.println("Dropped image packet: unknown type.");
    resetPacketParser();
    return false;
  }

  if (h7PacketPayloadLength > IMG_MAX_PACKET_PAYLOAD) {
    Serial.println("Dropped image packet: payload too large.");
    resetPacketParser();
    return false;
  }

  if (h7PacketType == IMG_TYPE_BEGIN && h7PacketPayloadLength != IMG_BEGIN_PAYLOAD_SIZE) {
    Serial.println("Dropped image packet: IMG_BEGIN payload mismatch.");
    resetPacketParser();
    return false;
  }

  if (h7PacketType == IMG_TYPE_END && h7PacketPayloadLength != IMG_END_PAYLOAD_SIZE) {
    Serial.println("Dropped image packet: IMG_END payload mismatch.");
    resetPacketParser();
    return false;
  }

  h7PacketPayloadOffset = 0U;
  h7ParserState = H7_READ_PAYLOAD;
  return true;
}

void handlePacketPayloadComplete() {
  handleImagePacket(h7PacketType, h7PacketFrameId, h7PacketIndex, h7PacketPayload, h7PacketPayloadLength);
  resetPacketParser();
}

void processH7Byte(uint8_t incoming) {
  if (h7ParserState == H7_READ_HEADER) {
    h7PacketHeader[h7PacketHeaderOffset++] = incoming;
    if (h7PacketHeaderOffset >= IMG_PACKET_HEADER_SIZE) {
      parsePacketHeader();
    }
    return;
  }

  if (h7ParserState == H7_READ_PAYLOAD) {
    if (h7PacketPayloadOffset < h7PacketPayloadLength) {
      h7PacketPayload[h7PacketPayloadOffset++] = incoming;
    }

    if (h7PacketPayloadOffset >= h7PacketPayloadLength) {
      handlePacketPayloadComplete();
    }
    return;
  }

  if (!h7SawPendingSof0) {
    if (incoming == IMG_SOF0) {
      h7SawPendingSof0 = true;
      return;
    }

    feedTextByte(incoming);
    return;
  }

  if (incoming == IMG_SOF1) {
    h7PacketHeader[0] = IMG_SOF0;
    h7PacketHeader[1] = IMG_SOF1;
    h7PacketHeaderOffset = 2U;
    h7PacketPayloadOffset = 0U;
    h7PacketPayloadLength = 0U;
    h7ParserState = H7_READ_HEADER;
    h7SawPendingSof0 = false;
    return;
  }

  feedTextByte(IMG_SOF0);
  h7SawPendingSof0 = false;

  if (incoming == IMG_SOF0) {
    h7SawPendingSof0 = true;
    return;
  }

  feedTextByte(incoming);
}

void simulateH7Command(const String &command) {
  if (command == "AUTO") {
    flushTextLine();
    h7TextBuffer = "OK:MODE=AUTO";
    flushTextLine();
    return;
  }

  if (command == "MANUAL") {
    flushTextLine();
    h7TextBuffer = "OK:MODE=MANUAL";
    flushTextLine();
    return;
  }

  if (command == "WATER") {
    flushTextLine();
    h7TextBuffer = "OK:PUMP=ON";
    flushTextLine();
  }
}

void sendCommandToH7(const String &command) {
  Serial.print("ESP -> STM32 CMD -> ");
  Serial.println(command);
  showCommandReceived();

  if (USE_MOCK_H7_INPUT) {
    simulateH7Command(command);
    return;
  }

  Serial2.print(command);
  Serial2.print("\r\n");
}

void translateBackendCommand(const String &response) {
  if (response.indexOf("\"has_command\":true") < 0) {
    return;
  }

  Serial.print("Backend command -> ");
  Serial.println(response);

  if (response.indexOf("\"command\":\"set_mode\"") >= 0) {
    String targetMode;
    if (extractJsonStringField(response, "mode", targetMode)) {
      targetMode.trim();
      targetMode.toUpperCase();
      if (targetMode == "AUTO" || targetMode == "MANUAL") {
        sendCommandToH7(targetMode);
      }
    }
    return;
  }

  if (response.indexOf("\"command\":\"manual_water\"") >= 0) {
    sendCommandToH7("WATER");
    return;
  }

  if (response.indexOf("\"command\":\"manual_pump\"") >= 0) {
    int pumpOn = 0;
    if (extractJsonIntField(response, "pump_on", pumpOn) && pumpOn == 1) {
      sendCommandToH7("WATER");
    } else {
      Serial.println("manual_pump=0 is not supported by current USART2 protocol.");
    }
  }
}

void pollBackendCommand() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  HTTPClient http;
  const String url = buildCommandApiUrl();

  http.begin(url);
  const int httpCode = http.GET();
  Serial.print("POLL code -> ");
  Serial.println(httpCode);

  if (httpCode > 0) {
    translateBackendCommand(http.getString());
  } else {
    Serial.print("POLL error -> ");
    Serial.println(http.errorToString(httpCode));
  }

  http.end();
}

bool isImageTransferBusy() {
  return imageFrame.active ||
         h7ParserState != H7_FIND_SOF ||
         h7SawPendingSof0 ||
         h7PacketHeaderOffset != 0U ||
         h7PacketPayloadOffset != 0U;
}

void loadNextMockStatus() {
  applyStatusJson(String(MOCK_STATUS_MESSAGES[mockStatusIndex]), true);
  postDeviceStatus();
  mockStatusIndex = (mockStatusIndex + 1U) % MOCK_STATUS_MESSAGE_COUNT;
}

void readRealH7Serial() {
  while (Serial2.available() > 0) {
    const uint8_t incoming = (uint8_t)Serial2.read();
    processH7Byte(incoming);
  }
}

void updateMockWaterPulse() {
  if (!USE_MOCK_H7_INPUT) {
    return;
  }

  const bool pulseActive = mockWaterPulseEndsAt > millis();
  if (!pulseActive && currentStatus.pumpOn != 0) {
    currentStatus.pumpOn = 0;
    postDeviceStatus();
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("ESP32 H7 -> mini program bridge started.");
  Serial.println(USE_MOCK_H7_INPUT ? "Mode: MOCK status" : "Mode: REAL USART2 text + image");
  setStatusLedColor(10, 10, 10);

  resetPacketParser();
  resetImageFrame("");

  if (!USE_MOCK_H7_INPUT) {
    Serial2.setRxBufferSize(H7_UART_RX_BUFFER_BYTES);
    Serial2.begin(H7_UART_BAUD, SERIAL_8N1, H7_UART_RX_PIN, H7_UART_TX_PIN);
  }

  connectWifi();
}

void loop() {
  const unsigned long now = millis();

  if (USE_MOCK_H7_INPUT) {
    if (now - lastMockStatusAt >= MOCK_STATUS_INTERVAL_MS) {
      lastMockStatusAt = now;
      loadNextMockStatus();
    }
    updateMockWaterPulse();
  } else {
    readRealH7Serial();
  }

  if (WiFi.status() != WL_CONNECTED) {
    showWifiDisconnected();
    if (now - lastWifiRetryAt >= WIFI_RETRY_INTERVAL_MS) {
      lastWifiRetryAt = now;
      Serial.println("Wi-Fi not connected, retrying...");
      WiFi.disconnect(true, true);
      connectWifi();
    }
  } else if (mockWaterPulseEndsAt > now || currentStatus.pumpOn == 1) {
    showWaterPulseActive();
  } else {
    showWifiConnectedIdle();
  }

  if (!isImageTransferBusy() && (now - lastCommandPollAt >= COMMAND_POLL_INTERVAL_MS)) {
    lastCommandPollAt = now;
    pollBackendCommand();
  }
}
