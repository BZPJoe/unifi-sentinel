#include "ui/sentinel_display.h"

#include <lgfx/v1/lgfx_fonts.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "config.h"
#include "hardware/display.h"

extern "C" {
extern const uint8_t _binary_data_sentinel_face_png_start[] asm(
    "_binary_data_sentinel_face_png_start");
extern const uint8_t _binary_data_sentinel_face_png_end[] asm(
    "_binary_data_sentinel_face_png_end");
}

namespace lgfx_fonts = lgfx::v1::fonts;

namespace ui {
namespace {

constexpr int kVerticalOffset = 4;

// The approved HUD is drawn once. These small sprites cover only the exact
// live fields, so later updates never repaint the rings or background artwork.
constexpr int kStatusX = 66;
constexpr int kStatusY = 89 + kVerticalOffset;
constexpr int kStatusW = 108;
constexpr int kStatusH = 16;

constexpr int kHeartbeatX = 74;
constexpr int kHeartbeatY = 105 + kVerticalOffset;
constexpr int kHeartbeatW = 92;
constexpr int kHeartbeatH = 13;
constexpr unsigned long kHeartbeatFrameMs = 125UL;

constexpr int kPacketRailX = 98;
constexpr int kPacketRailY = 41 + kVerticalOffset;
constexpr int kPacketRailW = 44;
constexpr int kPacketRailH = 11;

constexpr int kSideTraceLeftX = 0;
constexpr int kSideTraceRightX = 209;
constexpr int kSideTraceY = 120 + kVerticalOffset;
constexpr int kSideTraceW = 31;
constexpr int kSideTraceH = 11;

constexpr int kBeaconW = 16;
constexpr int kBeaconH = 5;
constexpr int kApBeaconX = 8;
constexpr int kApBeaconY = 78 + kVerticalOffset;
constexpr int kSwitchBeaconX = 216;
constexpr int kSwitchBeaconY = 78 + kVerticalOffset;
constexpr int kGatewayBeaconX = 112;
constexpr int kGatewayBeaconY = 181 + kVerticalOffset;

constexpr int kNodeCenterX = 120;
constexpr int kNodeCenterY = 120 + kVerticalOffset;
constexpr int kNodeRadius = 50;
constexpr int kCoreMaskRadius = 51;

constexpr int kWanX = 66;
constexpr int kWanY = 118 + kVerticalOffset;
constexpr int kWanW = 108;
constexpr int kWanH = 23;

constexpr int kClientsX = 66;
constexpr int kClientsY = 141 + kVerticalOffset;
constexpr int kClientsW = 108;
constexpr int kClientsH = 13;
constexpr unsigned long kTelemetryDetailFrameMs = 3200UL;

constexpr int kSideValueW = 44;
constexpr int kSideValueH = 38;
constexpr int kDownloadX = 0;
constexpr int kDownloadY = 86 + kVerticalOffset;
constexpr int kUploadX = 196;
constexpr int kUploadY = 86 + kVerticalOffset;

constexpr int kArcGlyphW = 16;
constexpr int kArcGlyphH = 20;
constexpr float kResourceArcRadius = 104.0f;
constexpr float kResourceArcCenterY = kNodeCenterY + 2.0f;

constexpr int kSmallFieldW = 44;
constexpr int kSmallFieldH = 24;
constexpr int kGatewayX = 98;
constexpr int kGatewayY = 199 + kVerticalOffset;

constexpr uint16_t kCoreBlack = 0x0002;
constexpr uint16_t kSpriteTransparent = 0xF81F;
constexpr uint16_t kCyanSoft = 0x777F;
constexpr uint16_t kGreenSoft = 0x77B2;
constexpr uint16_t kAmber = 0xFE05;
constexpr uint16_t kRed = 0xFA08;
constexpr uint16_t kCyanDim = 0x11EF;
constexpr uint16_t kGreenDim = 0x1365;
constexpr uint16_t kAmberDim = 0x7A02;
constexpr uint16_t kRedDim = 0x7804;

bool displayReady = false;
bool fieldsReady = false;
bool wifiUp = false;
bool apiConfigured = false;
uint16_t latencyWarnMs = 80;
services::UnifiSnapshot latest;
unsigned long lastHeartbeatFrameMs = 0;
uint8_t telemetryDetailFrame = 0;
unsigned long lastTelemetryDetailFrameMs = 0;
bool dataNodesDrawn = false;
int previousTopNodeX = 0;
int previousTopNodeY = 0;
int previousBottomNodeX = 0;
int previousBottomNodeY = 0;
char previousCpuText[12] = {};
char previousRamText[12] = {};

LGFX_Sprite statusField(&tft);
LGFX_Sprite heartbeatField(&tft);
LGFX_Sprite packetRailField(&tft);
LGFX_Sprite sideTraceField(&tft);
LGFX_Sprite beaconField(&tft);
LGFX_Sprite wanField(&tft);
LGFX_Sprite clientsField(&tft);
LGFX_Sprite sideValueField(&tft);
LGFX_Sprite arcGlyphField(&tft);
LGFX_Sprite smallField(&tft);

bool nominal() {
  if (!latest.valid || !latest.apiReachable) return false;
  if (latest.deviceTotal > 0 && latest.deviceOnline != latest.deviceTotal)
    return false;
  if (latest.gatewayCpuPct >= 90.0f || latest.gatewayMemoryPct >= 92.0f)
    return false;
  if (latest.gatewayStoragePct >= 90.0f ||
      latest.gatewayTemperatureC >= 80.0f)
    return false;
  if (latest.ispAverageLatencyMs >= 0 &&
      latest.ispAverageLatencyMs > latencyWarnMs)
    return false;
  if (latest.wanStateValid && !latest.wanPrimaryAlive) return false;
  return latest.ispUptimePct < 0.0f || latest.ispUptimePct >= 99.0f;
}

const char* statusText() {
  if (!wifiUp) return apiConfigured ? "WIFI OFF" : "SETUP";
  if (!apiConfigured) return "CONFIGURE";
  if (!latest.valid) return latest.error.isEmpty() ? "CONNECT" : "API ERROR";
  return nominal() ? "NOMINAL" : "DEGRADED";
}

uint16_t statusColor() {
  if (nominal()) return kGreenSoft;
  if (!wifiUp || !apiConfigured || !latest.valid) return kAmber;
  return kRed;
}

bool createField(LGFX_Sprite& field, int width, int height) {
  field.setColorDepth(16);
  return field.createSprite(width, height) != nullptr;
}

bool createLiveFields() {
  return createField(statusField, kStatusW, kStatusH) &&
         createField(heartbeatField, kHeartbeatW, kHeartbeatH) &&
         createField(packetRailField, kPacketRailW, kPacketRailH) &&
         createField(sideTraceField, kSideTraceW, kSideTraceH) &&
         createField(beaconField, kBeaconW, kBeaconH) &&
         createField(wanField, kWanW, kWanH) &&
         createField(clientsField, kClientsW, kClientsH) &&
         createField(sideValueField, kSideValueW, kSideValueH) &&
         createField(arcGlyphField, kArcGlyphW, kArcGlyphH) &&
         createField(smallField, kSmallFieldW, kSmallFieldH);
}

void prepareTextField(LGFX_Sprite& field, uint16_t color) {
  field.fillSprite(kCoreBlack);
  field.setTextDatum(textdatum_t::middle_center);
  field.setTextColor(color, kCoreBlack);
}

// The center telemetry sits inside a circular opening in the static HUD.
// Mask the rectangular update sprites to that opening so their corners never
// paint over the green/cyan rings. The transparent pixels leave the template
// untouched while the black interior still clears the previous live value.
void maskFieldToCore(LGFX_Sprite& field, int fieldX, int fieldY, int width,
                     int height) {
  constexpr int kRadiusSquared = kCoreMaskRadius * kCoreMaskRadius;
  for (int row = 0; row < height; ++row) {
    const int deltaY = fieldY + row - kNodeCenterY;
    const int remaining = kRadiusSquared - deltaY * deltaY;
    if (remaining <= 0) {
      field.fillRect(0, row, width, 1, kSpriteTransparent);
      continue;
    }

    const int halfWidth = static_cast<int>(sqrtf(remaining));
    const int left = std::max(0, kNodeCenterX - halfWidth - fieldX);
    const int right =
        std::min(width - 1, kNodeCenterX + halfWidth - fieldX);
    if (left > 0) field.fillRect(0, row, left, 1, kSpriteTransparent);
    if (right < width - 1) {
      field.fillRect(right + 1, row, width - right - 1, 1,
                     kSpriteTransparent);
    }
  }
}

void drawStatusField() {
  if (!fieldsReady) return;
  const char* state = statusText();
  prepareTextField(statusField, statusColor());
  statusField.setFont(&lgfx_fonts::Font2);
  statusField.setTextSize(strlen(state) > 7 ? 0.64f : 0.78f);
  statusField.drawString(state, kStatusW / 2, kStatusH / 2);
  maskFieldToCore(statusField, kStatusX, kStatusY, kStatusW, kStatusH);
  statusField.pushSprite(kStatusX, kStatusY, kSpriteTransparent);
}

void drawHeartbeatField() {
  if (!fieldsReady) return;
  heartbeatField.fillSprite(kCoreBlack);
  const uint16_t color = statusColor();
  const int centerY = kHeartbeatH / 2;
  int previousY = centerY;
  for (int x = 2; x <= kHeartbeatW - 2; x += 2) {
    const float phase = x * 0.57f + millis() * 0.004f;
    const float centerDistance =
        fabsf(x - kHeartbeatW * 0.5f) / (kHeartbeatW * 0.58f);
    const float envelope = std::max(0.18f, 1.0f - centerDistance);
    const int y = centerY + static_cast<int>(
                                      sinf(phase) * 3.3f * envelope +
                                      sinf(phase * 2.47f) * 1.12f);
    heartbeatField.drawLine(x - 2, previousY, x, y, color);
    previousY = y;
  }
  maskFieldToCore(heartbeatField, kHeartbeatX, kHeartbeatY, kHeartbeatW,
                  kHeartbeatH);
  heartbeatField.pushSprite(kHeartbeatX, kHeartbeatY, kSpriteTransparent);
}

void drawPacketRailField() {
  if (!fieldsReady) return;
  packetRailField.fillSprite(kCoreBlack);
  constexpr int kSegments = 10;
  const int head = (millis() / kHeartbeatFrameMs) % kSegments;
  for (int segment = 0; segment < kSegments; ++segment) {
    const int trail = (head - segment + kSegments) % kSegments;
    uint16_t color = 0x01A8;
    if (trail == 0) {
      color = statusColor();
    } else if (trail == 1 || trail == 2) {
      color = kCyanSoft;
    }
    packetRailField.fillRect(segment * 4, 2, 3, 6, color);
  }
  packetRailField.pushSprite(kPacketRailX, kPacketRailY);
}

void drawSideTraceField(bool left) {
  if (!fieldsReady) return;
  sideTraceField.fillSprite(kCoreBlack);
  const uint16_t color = latest.gatewayStatsValid
                             ? (left ? kCyanSoft : kGreenSoft)
                             : statusColor();
  const uint64_t rate = left ? latest.wanDownloadBps : latest.wanUploadBps;
  const float rateMotion =
      std::min(0.018f, static_cast<float>(rate) / 10000000000.0f);
  const float direction = left ? 1.0f : -1.0f;
  int previousY = kSideTraceH / 2;
  for (int x = 2; x < kSideTraceW; x += 2) {
    const float phase =
        x * 0.72f + direction * millis() * (0.004f + rateMotion);
    const int y = kSideTraceH / 2 +
                  static_cast<int>(sinf(phase) * 2.1f +
                                   sinf(phase * 2.3f) * 0.8f);
    sideTraceField.drawLine(x - 2, previousY, x, y, color);
    previousY = y;
  }
  sideTraceField.pushSprite(left ? kSideTraceLeftX : kSideTraceRightX,
                            kSideTraceY);
}

uint16_t dimColor(uint16_t color) {
  if (color == kGreenSoft) return kGreenDim;
  if (color == kAmber) return kAmberDim;
  if (color == kRed) return kRedDim;
  return kCyanDim;
}

uint16_t deviceHealthColor(uint16_t online, uint16_t total) {
  if (!latest.valid) return statusColor();
  return (total > 0 && online < total) ? kAmber : kGreenSoft;
}

void drawBeaconField(int x, int y, uint16_t color, int phaseOffset) {
  if (!fieldsReady) return;
  beaconField.fillSprite(kCoreBlack);
  const int phase = ((millis() / kHeartbeatFrameMs) + phaseOffset) % 16;
  const bool bright = phase <= 3 || phase >= 13;
  beaconField.fillRoundRect(1, 1, 14, 3, 1,
                            bright ? color : dimColor(color));
  beaconField.pushSprite(x, y);
}

void drawBeaconFields() {
  drawBeaconField(kApBeaconX, kApBeaconY,
                  latest.gatewayStatsValid ? kCyanSoft : statusColor(), 0);
  drawBeaconField(kSwitchBeaconX, kSwitchBeaconY,
                  latest.gatewayStatsValid ? kGreenSoft : statusColor(), 5);
  drawBeaconField(
      kGatewayBeaconX, kGatewayBeaconY,
      deviceHealthColor(latest.gatewayOnline, latest.gatewayTotal), 10);
}

void drawDataNodes() {
  if (!displayReady) return;
  if (dataNodesDrawn) {
    tft.fillCircle(previousTopNodeX, previousTopNodeY, 2, kCoreBlack);
    tft.fillCircle(previousBottomNodeX, previousBottomNodeY, 2, kCoreBlack);
  }

  const float travel = sinf(millis() * 0.0015f);
  const float topAngle = -1.57f + travel * 0.68f;
  const float bottomAngle = 1.57f - travel * 0.68f;
  previousTopNodeX =
      kNodeCenterX + static_cast<int>(cosf(topAngle) * kNodeRadius);
  previousTopNodeY =
      kNodeCenterY + static_cast<int>(sinf(topAngle) * kNodeRadius);
  previousBottomNodeX =
      kNodeCenterX + static_cast<int>(cosf(bottomAngle) * kNodeRadius);
  previousBottomNodeY =
      kNodeCenterY + static_cast<int>(sinf(bottomAngle) * kNodeRadius);

  tft.fillCircle(previousTopNodeX, previousTopNodeY, 2, kCyanSoft);
  tft.fillCircle(previousBottomNodeX, previousBottomNodeY, 2, statusColor());
  dataNodesDrawn = true;
}

void drawMotionFields() {
  drawHeartbeatField();
  drawPacketRailField();
  drawSideTraceField(true);
  drawSideTraceField(false);
  drawBeaconFields();
  drawDataNodes();
}

void drawWanField() {
  if (!fieldsReady) return;
  String identity = latest.ispName;
  identity.trim();
  identity.toUpperCase();
  if (identity.length() > 19) identity.remove(19);
  const bool localError = identity.isEmpty() && !latest.enhancedError.isEmpty();
  const char* text = !identity.isEmpty()
                         ? identity.c_str()
                         : (localError ? "LOCAL ERR" : "LOCAL WAIT");
  prepareTextField(wanField, localError ? kAmber : kCyanSoft);
  if (identity.length() > 11 && identity.indexOf(' ') > 0) {
    int split = -1;
    int bestDistance = 100;
    for (int index = 1; index < static_cast<int>(identity.length()) - 1;
         ++index) {
      if (identity[index] != ' ') continue;
      const int distance = abs(index - static_cast<int>(identity.length()) / 2);
      if (distance < bestDistance) {
        bestDistance = distance;
        split = index;
      }
    }
    String firstLine = identity.substring(0, split);
    String secondLine = identity.substring(split + 1);
    const size_t longest = std::max(firstLine.length(), secondLine.length());
    wanField.setFont(&lgfx_fonts::Font0);
    wanField.setTextSize(longest > 14 ? 0.90f : 1.05f);
    wanField.drawString(firstLine, kWanW / 2, 6);
    wanField.drawString(secondLine, kWanW / 2, 17);
  } else if (identity.length() > 11) {
    wanField.setFont(&lgfx_fonts::Font0);
    wanField.setTextSize(0.88f);
    wanField.drawString(text, kWanW / 2, kWanH / 2);
  } else {
    wanField.setFont(&lgfx_fonts::Font2);
    wanField.setTextSize(identity.length() > 8 ? 0.70f : 0.82f);
    wanField.drawString(text, kWanW / 2, kWanH / 2);
  }
  maskFieldToCore(wanField, kWanX, kWanY, kWanW, kWanH);
  wanField.pushSprite(kWanX, kWanY, kSpriteTransparent);
}

void drawClientsField() {
  if (!fieldsReady) return;
  char text[28];
  uint16_t color = kCyanSoft;
  switch (telemetryDetailFrame) {
    case 0:
      if (latest.valid) {
        snprintf(text, sizeof(text), "%u CLIENTS", latest.clientTotal);
      } else {
        snprintf(text, sizeof(text), "CLIENTS --");
      }
      break;
    case 1:
      if (latest.enhancedStatsValid) {
        snprintf(text, sizeof(text), "DSK %.0f%% TMP %.0fC",
                 latest.gatewayStoragePct, latest.gatewayTemperatureC);
        if (latest.gatewayStoragePct >= 90.0f ||
            latest.gatewayTemperatureC >= 80.0f)
          color = kAmber;
      } else {
        snprintf(text, sizeof(text), "DSK -- TMP --");
      }
      break;
    default:
      if (latest.wanStateValid && !latest.wanPrimaryAlive) {
        snprintf(text, sizeof(text), "WAN OFFLINE");
        color = kAmber;
      } else if (latest.ispQualityValid) {
        snprintf(text, sizeof(text), "LAT %dms UP %.0f",
                 latest.ispAverageLatencyMs, latest.ispUptimePct);
        if (latest.ispAverageLatencyMs > latencyWarnMs ||
            (latest.ispUptimePct >= 0.0f && latest.ispUptimePct < 99.0f))
          color = kAmber;
      } else {
        snprintf(text, sizeof(text), "QUALITY WAIT");
      }
      break;
  }
  prepareTextField(clientsField, kCyanSoft);
  clientsField.setFont(&lgfx_fonts::Font0);
  clientsField.setTextColor(color, kCoreBlack);
  clientsField.setTextSize(strlen(text) > 16 ? 0.86f : 1.0f);
  clientsField.drawString(text, kClientsW / 2, kClientsH / 2);
  maskFieldToCore(clientsField, kClientsX, kClientsY, kClientsW,
                  kClientsH);
  clientsField.pushSprite(kClientsX, kClientsY, kSpriteTransparent);
}

void formatSideRate(uint64_t bitsPerSecond, char* output, size_t size) {
  if (bitsPerSecond >= 1000000000ULL) {
    snprintf(output, size, "%.1fG", bitsPerSecond / 1000000000.0);
  } else if (bitsPerSecond >= 10000000ULL) {
    snprintf(output, size, "%.0fM", bitsPerSecond / 1000000.0);
  } else if (bitsPerSecond >= 1000000ULL) {
    snprintf(output, size, "%.1fM", bitsPerSecond / 1000000.0);
  } else if (bitsPerSecond >= 1000ULL) {
    snprintf(output, size, "%.0fK", bitsPerSecond / 1000.0);
  } else {
    snprintf(output, size, "%llu",
             static_cast<unsigned long long>(bitsPerSecond));
  }
}

void drawSideValue(bool download) {
  if (!fieldsReady) return;
  sideValueField.fillSprite(kCoreBlack);
  const uint16_t color = download ? kCyanSoft : kGreenSoft;
  sideValueField.setTextDatum(textdatum_t::middle_center);
  sideValueField.setTextColor(color, kCoreBlack);
  sideValueField.setFont(&lgfx_fonts::Font0);
  sideValueField.setTextSize(1.08f);
  sideValueField.drawString(download ? "DL" : "UL", kSideValueW / 2, 9);

  char value[9] = "--";
  if (latest.gatewayStatsValid) {
    formatSideRate(download ? latest.wanDownloadBps : latest.wanUploadBps,
                   value, sizeof(value));
  }
  sideValueField.setFont(&lgfx_fonts::Font2);
  sideValueField.setTextSize(strlen(value) > 4 ? 0.82f : 1.08f);
  sideValueField.drawString(value, kSideValueW / 2, 27);
  sideValueField.pushSprite(download ? kDownloadX : kUploadX,
                            download ? kDownloadY : kUploadY);
}

void drawResourceArcText(const char* text, bool cpu, uint16_t color) {
  constexpr float kDegreesToRadians = 0.01745329252f;
  const size_t length = strlen(text);
  for (size_t index = 0; index < length; ++index) {
    const float angle =
        cpu ? 149.0f - index * 6.1f : 67.6f - index * 6.1f;
    const float radians = angle * kDegreesToRadians;
    const float x = kNodeCenterX + cosf(radians) * kResourceArcRadius;
    const float y = kResourceArcCenterY +
                    sinf(radians) * kResourceArcRadius;

    arcGlyphField.fillSprite(kSpriteTransparent);
    arcGlyphField.setTextDatum(textdatum_t::middle_center);
    arcGlyphField.setTextColor(color, kSpriteTransparent);
    arcGlyphField.setFont(&lgfx_fonts::Font2);
    arcGlyphField.setTextSize(length > 7 ? 0.80f : 0.90f);
    char glyph[2] = {text[index], '\0'};
    arcGlyphField.drawString(glyph, kArcGlyphW / 2, kArcGlyphH / 2);
    arcGlyphField.setPivot(kArcGlyphW / 2, kArcGlyphH / 2);
    arcGlyphField.pushRotateZoom(x, y, angle - 90.0f, 1.0f, 1.0f,
                                 kSpriteTransparent);
  }
}

void drawResourceValue(bool cpu) {
  if (!fieldsReady) return;
  const float value = cpu ? latest.gatewayCpuPct : latest.gatewayMemoryPct;
  const bool warning = value >= (cpu ? 90.0f : 92.0f);
  const uint16_t color =
      warning ? kAmber : (cpu ? kCyanSoft : kGreenSoft);
  char text[12];
  value >= 0.0f
      ? snprintf(text, sizeof(text), "%s %02.0f%%", cpu ? "CPU" : "RAM",
                 value)
      : snprintf(text, sizeof(text), "%s --%%", cpu ? "CPU" : "RAM");

  char* previous = cpu ? previousCpuText : previousRamText;
  if (previous[0] != '\0') {
    drawResourceArcText(previous, cpu, kCoreBlack);
  }
  drawResourceArcText(text, cpu, color);
  snprintf(previous, 12, "%s", text);
}

void drawSmallValue(uint16_t value, uint16_t total, int x, int y) {
  if (!fieldsReady) return;
  char text[5];
  total > 0 ? snprintf(text, sizeof(text), "%02u", value)
            : snprintf(text, sizeof(text), "--");
  prepareTextField(smallField,
                   (total > 0 && value < total) ? kAmber : kCyanSoft);
  smallField.setFont(&lgfx_fonts::Font2);
  smallField.setTextSize(1.05f);
  smallField.drawString(text, kSmallFieldW / 2, kSmallFieldH / 2);
  smallField.pushSprite(x, y);
}

void drawCenterTextFields() {
  drawStatusField();
  drawWanField();
  drawClientsField();
}

void drawAllTextFields() {
  if (!displayReady || !fieldsReady) return;
  drawSideValue(true);
  drawSideValue(false);
  drawResourceValue(true);
  drawResourceValue(false);
  drawSmallValue(latest.gatewayOnline, latest.gatewayTotal, kGatewayX,
                 kGatewayY);
  drawCenterTextFields();
  drawMotionFields();
}

bool drawTemplate() {
  const size_t length = static_cast<size_t>(
      _binary_data_sentinel_face_png_end - _binary_data_sentinel_face_png_start);
  tft.fillRect(0, 0, config::kDisplayWidth, kVerticalOffset, kCoreBlack);
  return tft.drawPng(_binary_data_sentinel_face_png_start, length, 0,
                     kVerticalOffset, config::kDisplayWidth,
                     config::kDisplayHeight);
}

}  // namespace

void sentinelDisplayBegin() {
  displayReady = true;
  previousCpuText[0] = '\0';
  previousRamText[0] = '\0';
  dataNodesDrawn = false;
  if (!drawTemplate()) tft.fillScreen(TFT_BLACK);
  fieldsReady = createLiveFields();
  drawAllTextFields();
  lastHeartbeatFrameMs = millis();
  lastTelemetryDetailFrameMs = millis();
}

void sentinelDisplaySetConnectivity(bool wifiConnected, bool configured) {
  if (wifiUp == wifiConnected && apiConfigured == configured) return;
  wifiUp = wifiConnected;
  apiConfigured = configured;
  drawCenterTextFields();
}

void sentinelDisplaySetLatencyWarning(uint16_t latencyMs) {
  if (latencyWarnMs == latencyMs) return;
  latencyWarnMs = latencyMs;
  drawStatusField();
  drawWanField();
}

void sentinelDisplaySetSnapshot(const services::UnifiSnapshot& snapshot) {
  latest = snapshot;
  drawAllTextFields();
}

void sentinelDisplayAnimate() {
  if (!displayReady || !fieldsReady ||
      millis() - lastHeartbeatFrameMs < kHeartbeatFrameMs) {
    return;
  }
  lastHeartbeatFrameMs = millis();
  drawMotionFields();
  if (millis() - lastTelemetryDetailFrameMs >= kTelemetryDetailFrameMs) {
    lastTelemetryDetailFrameMs = millis();
    telemetryDetailFrame = (telemetryDetailFrame + 1) % 3;
    drawClientsField();
  }
}

}  // namespace ui
