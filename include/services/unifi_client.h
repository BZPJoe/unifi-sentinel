#pragma once

#include <Arduino.h>

#include "services/settings.h"

namespace services {

struct UnifiSnapshot {
  bool valid = false;
  bool apiReachable = false;
  int httpStatus = 0;

  uint16_t gatewayOnline = 0;
  uint16_t gatewayTotal = 0;
  uint16_t switchOnline = 0;
  uint16_t switchTotal = 0;
  uint16_t apOnline = 0;
  uint16_t apTotal = 0;
  uint16_t deviceOnline = 0;
  uint16_t deviceTotal = 0;
  uint16_t clientTotal = 0;
  int16_t wanLatencyMs = -1;

  String siteId;
  String siteName;
  String error;
  unsigned long fetchedAtMs = 0;
};

UnifiSnapshot unifiFetch(const SentinelSettings& settings);

}  // namespace services
