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

  // Supported local Network API telemetry from the adopted gateway.
  bool gatewayStatsValid = false;
  float gatewayCpuPct = -1.0f;
  float gatewayMemoryPct = -1.0f;
  float gatewayLoad1Min = -1.0f;
  uint64_t gatewayUptimeSec = 0;
  uint64_t wanDownloadBps = 0;
  uint64_t wanUploadBps = 0;
  String gatewayId;
  String gatewayMac;
  String gatewayModel;
  String gatewayFirmware;

  // Official Site Manager ISP telemetry. These values are five-minute
  // samples, cached separately from the fast local Network API poll.
  bool ispIdentityValid = false;
  bool ispQualityValid = false;
  int16_t ispAverageLatencyMs = -1;
  int16_t ispMaximumLatencyMs = -1;
  float ispPacketLossPct = -1.0f;
  float ispUptimePct = -1.0f;
  String ispName;
  String ispOrganization;
  String ispAsn;
  String ispMetricTime;
  String cloudSiteId;
  String cloudHostId;
  String cloudError;

  // Optional read-only Enhanced UDM bridge for telemetry that Ubiquiti does
  // not expose through the supported Network API.
  bool enhancedStatsValid = false;
  float gatewayStoragePct = -1.0f;
  float gatewayTemperatureC = -1.0f;
  String enhancedError;

  String siteId;
  String siteName;
  String error;
  unsigned long fetchedAtMs = 0;
};

UnifiSnapshot unifiFetch(const SentinelSettings& settings);

}  // namespace services
