#pragma once

#include <Arduino.h>

namespace services {

struct SentinelSettings {
  String consoleHost;
  String apiKey;
  String siteManagerApiKey;
  String siteId;
  String enhancedToken;
  uint16_t pollSeconds = 5;
  uint8_t brightness = 255;
  uint16_t latencyWarnMs = 80;
};

void settingsInit();
SentinelSettings settingsGet();
bool settingsSave(const SentinelSettings& settings);
void settingsClear();
bool settingsHasApiKey();

String normalizeConsoleHost(String value);

}  // namespace services
