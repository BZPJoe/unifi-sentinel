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
constexpr int kStatusX = 70;
constexpr int kStatusY = 88 + kVerticalOffset;
constexpr int kStatusW = 100;
constexpr int kStatusH = 22;

constexpr int kHeartbeatX = 78;
constexpr int kHeartbeatY = 107 + kVerticalOffset;
constexpr int kHeartbeatW = 84;
constexpr int kHeartbeatH = 14;
constexpr unsigned long kHeartbeatFrameMs = 125UL;

constexpr int kPacketRailX = 100;
constexpr int kPacketRailY = 47 + kVerticalOffset;
constexpr int kPacketRailW = 40;
constexpr int kPacketRailH = 10;

constexpr int kSideTraceLeftX = 6;
constexpr int kSideTraceRightX = 203;
constexpr int kSideTraceY = 120 + kVerticalOffset;
constexpr int kSideTraceW = 31;
constexpr int kSideTraceH = 11;

constexpr int kBeaconW = 16;
constexpr int kBeaconH = 5;
constexpr int kApBeaconX = 16;
constexpr int kApBeaconY = 78 + kVerticalOffset;
constexpr int kSwitchBeaconX = 207;
constexpr int kSwitchBeaconY = 78 + kVerticalOffset;
constexpr int kGatewayBeaconX = 112;
constexpr int kGatewayBeaconY = 176 + kVerticalOffset;

constexpr int kNodeCenterX = 120;
constexpr int kNodeCenterY = 120 + kVerticalOffset;
constexpr int kNodeRadius = 46;
constexpr int kCoreMaskRadius = 47;

constexpr int kWanX = 70;
constexpr int kWanY = 121 + kVerticalOffset;
constexpr int kWanW = 100;
constexpr int kWanH = 15;

constexpr int kClientsX = 70;
constexpr int kClientsY = 136 + kVerticalOffset;
constexpr int kClientsW = 100;
constexpr int kClientsH = 13;

constexpr int kSmallFieldW = 40;
constexpr int kSmallFieldH = 22;
constexpr int kApX = 2;
constexpr int kApY = 97 + kVerticalOffset;
constexpr int kSwitchX = 198;
constexpr int kSwitchY = 97 + kVerticalOffset;
constexpr int kGatewayX = 100;
constexpr int kGatewayY = 193 + kVerticalOffset;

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
bool dataNodesDrawn = false;
int previousTopNodeX = 0;
int previousTopNodeY = 0;
int previousBottomNodeX = 0;
int previousBottomNodeY = 0;

LGFX_Sprite statusField(&tft);
LGFX_Sprite heartbeatField(&tft);
LGFX_Sprite packetRailField(&tft);
LGFX_Sprite sideTraceField(&tft);
LGFX_Sprite beaconField(&tft);
LGFX_Sprite wanField(&tft);
LGFX_Sprite clientsField(&tft);
LGFX_Sprite smallField(&tft);

bool nominal() {
  if (!latest.valid || !latest.apiReachable) return false;
  if (latest.deviceTotal > 0 && latest.deviceOnline != latest.deviceTotal)
    return false;
  return latest.wanLatencyMs < 0 || latest.wanLatencyMs <= latencyWarnMs;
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
  statusField.setTextSize(strlen(state) > 7 ? 0.82f : 1.05f);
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
  const uint16_t color =
      left ? ((latest.apTotal > 0 && latest.apOnline < latest.apTotal)
                  ? kAmber
                  : kGreenSoft)
           : ((latest.switchTotal > 0 &&
               latest.switchOnline < latest.switchTotal)
                  ? kAmber
                  : kGreenSoft);
  const float direction = left ? 1.0f : -1.0f;
  int previousY = kSideTraceH / 2;
  for (int x = 2; x < kSideTraceW; x += 2) {
    const float phase = x * 0.72f + direction * millis() * 0.006f;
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
                  deviceHealthColor(latest.apOnline, latest.apTotal), 0);
  drawBeaconField(kSwitchBeaconX, kSwitchBeaconY,
                  deviceHealthColor(latest.switchOnline, latest.switchTotal),
                  5);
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
  char text[20];
  if (latest.valid && latest.wanLatencyMs >= 0) {
    snprintf(text, sizeof(text), "WAN %d ms", latest.wanLatencyMs);
  } else if (!wifiUp && !apiConfigured) {
    snprintf(text, sizeof(text), "JOIN WIFI");
  } else {
    snprintf(text, sizeof(text), "WAN -- ms");
  }
  prepareTextField(wanField, statusColor());
  wanField.setFont(&lgfx_fonts::Font2);
  wanField.setTextSize(0.72f);
  wanField.drawString(text, kWanW / 2, kWanH / 2);
  maskFieldToCore(wanField, kWanX, kWanY, kWanW, kWanH);
  wanField.pushSprite(kWanX, kWanY, kSpriteTransparent);
}

void drawClientsField() {
  if (!fieldsReady) return;
  char text[22];
  latest.valid ? snprintf(text, sizeof(text), "%u CLIENTS", latest.clientTotal)
               : snprintf(text, sizeof(text), "-- CLIENTS");
  prepareTextField(clientsField, kCyanSoft);
  clientsField.setFont(&lgfx_fonts::Font0);
  clientsField.setTextSize(1.0f);
  clientsField.drawString(text, kClientsW / 2, kClientsH / 2);
  maskFieldToCore(clientsField, kClientsX, kClientsY, kClientsW,
                  kClientsH);
  clientsField.pushSprite(kClientsX, kClientsY, kSpriteTransparent);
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
  drawSmallValue(latest.apOnline, latest.apTotal, kApX, kApY);
  drawSmallValue(latest.switchOnline, latest.switchTotal, kSwitchX, kSwitchY);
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
  if (!drawTemplate()) tft.fillScreen(TFT_BLACK);
  fieldsReady = createLiveFields();
  drawAllTextFields();
  lastHeartbeatFrameMs = millis();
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
}

}  // namespace ui
