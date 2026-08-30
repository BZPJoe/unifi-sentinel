#include "services/unifi_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <cmath>

namespace services {
namespace {

constexpr uint32_t kHttpTimeoutMs = 9000;
constexpr unsigned long kInventoryRefreshMs = 30000UL;
constexpr unsigned long kEnhancedRefreshMs = 15000UL;

struct JsonResponse {
  bool ok = false;
  int status = 0;
  String error;
  JsonDocument document;
};

struct InventoryCache {
  bool valid = false;
  uint32_t keyFingerprint = 0;
  String consoleHost;
  String requestedSiteId;
  unsigned long fetchedAtMs = 0;
  UnifiSnapshot snapshot;
};

struct OptionalTelemetryCache {
  bool valid = false;
  uint32_t keyFingerprint = 0;
  String consoleHost;
  String gatewayMac;
  unsigned long fetchedAtMs = 0;
  unsigned long attemptedAtMs = 0;
  UnifiSnapshot snapshot;
};

InventoryCache inventoryCache;
OptionalTelemetryCache enhancedCache;

uint32_t fingerprint(const String& value) {
  uint32_t hash = 2166136261UL;
  for (size_t index = 0; index < value.length(); ++index) {
    hash ^= static_cast<uint8_t>(value[index]);
    hash *= 16777619UL;
  }
  return hash;
}

String localApiUrl(const SentinelSettings& settings, const String& path) {
  return "https://" + settings.consoleHost +
         "/proxy/network/integration/v1" + path;
}

JsonResponse getJsonUrl(const String& url, const String& headerName,
                        const String& credential, const char* rootCa) {
  JsonResponse response;
  WiFiClientSecure tls;
  if (rootCa) {
    tls.setCACert(rootCa);
  } else {
    // UniFi consoles commonly use a locally issued certificate. Traffic is
    // still encrypted on the LAN; public cloud calls never use this mode.
    tls.setInsecure();
  }
  tls.setTimeout(kHttpTimeoutMs / 1000);

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  http.setUserAgent("UniFi-Sentinel");
  const char* responseHeaders[] = {"Content-Encoding", "Content-Type",
                                   "Retry-After"};
  http.collectHeaders(responseHeaders,
                      sizeof(responseHeaders) / sizeof(responseHeaders[0]));
  if (!http.begin(tls, url)) {
    response.error = "Could not open the telemetry connection";
    return response;
  }
  http.addHeader("Accept", "application/json");
  http.addHeader("Accept-Encoding", "identity");
  if (!headerName.isEmpty() && !credential.isEmpty()) {
    http.addHeader(headerName, credential);
  }
  response.status = http.GET();
  if (response.status < 200 || response.status >= 300) {
    response.error = "Telemetry API returned HTTP " + String(response.status);
    const String retryAfter = http.header("Retry-After");
    if (!retryAfter.isEmpty()) response.error += " (retry " + retryAfter + "s)";
    http.end();
    return response;
  }

  String payload = http.getString();
  const String contentType = http.header("Content-Type");
  const String encoding = http.header("Content-Encoding");
  const size_t payloadLength = payload.length();
  http.end();

  const DeserializationError jsonError =
      deserializeJson(response.document, payload);
  payload.clear();
  if (jsonError) {
    response.error = "Invalid telemetry response: ";
    response.error += jsonError.c_str();
    response.error += " (" + contentType;
    if (!encoding.isEmpty()) response.error += ", " + encoding;
    response.error += ", " + String(payloadLength) + " bytes)";
    return response;
  }

  response.ok = true;
  return response;
}

JsonResponse getLocalJson(const SentinelSettings& settings,
                          const String& path) {
  return getJsonUrl(localApiUrl(settings, path), "X-API-Key", settings.apiKey,
                    nullptr);
}

String lowerCopy(String value) {
  value.toLowerCase();
  return value;
}

String deviceSearchText(JsonObjectConst device) {
  String text;
  const char* keys[] = {"type", "deviceType", "model", "name", "shortname",
                        "productLine"};
  for (const char* key : keys) {
    const char* value = device[key] | "";
    text += ' ';
    text += value;
  }
  for (JsonVariantConst feature : device["features"].as<JsonArrayConst>()) {
    const char* name = feature.as<const char*>();
    if (name) {
      text += ' ';
      text += name;
    }
  }
  return lowerCopy(text);
}

enum class DeviceKind { kOther, kGateway, kSwitch, kAccessPoint };

DeviceKind classifyDevice(JsonObjectConst device) {
  const String text = deviceSearchText(device);
  if (text.indexOf("gateway") >= 0 || text.indexOf("routing") >= 0 ||
      text.indexOf("udm") >= 0 || text.indexOf("uxg") >= 0 ||
      text.indexOf("ucg") >= 0) {
    return DeviceKind::kGateway;
  }
  if (text.indexOf("accesspoint") >= 0 || text.indexOf("access_point") >= 0 ||
      text.indexOf("access point") >= 0 || text.indexOf("wireless") >= 0 ||
      text.indexOf("wifi") >= 0 || text.indexOf("u6") >= 0 ||
      text.indexOf("u7") >= 0) {
    return DeviceKind::kAccessPoint;
  }
  if (text.indexOf("switching") >= 0 || text.indexOf("switch") >= 0 ||
      text.indexOf("usw") >= 0) {
    return DeviceKind::kSwitch;
  }
  return DeviceKind::kOther;
}

bool deviceIsOnline(JsonObjectConst device) {
  String state = device["state"] | "";
  state.toUpperCase();
  return state == "ONLINE" || state == "CONNECTED" || state == "ACTIVE";
}

void setFailure(UnifiSnapshot& snapshot, const JsonResponse& response) {
  snapshot.apiReachable = false;
  snapshot.httpStatus = response.status;
  snapshot.error = response.error;
}

void copyInventory(const UnifiSnapshot& source, UnifiSnapshot& destination) {
  destination.gatewayOnline = source.gatewayOnline;
  destination.gatewayTotal = source.gatewayTotal;
  destination.switchOnline = source.switchOnline;
  destination.switchTotal = source.switchTotal;
  destination.apOnline = source.apOnline;
  destination.apTotal = source.apTotal;
  destination.deviceOnline = source.deviceOnline;
  destination.deviceTotal = source.deviceTotal;
  destination.clientTotal = source.clientTotal;
  destination.siteId = source.siteId;
  destination.siteName = source.siteName;
  destination.gatewayId = source.gatewayId;
  destination.gatewayMac = source.gatewayMac;
  destination.gatewayModel = source.gatewayModel;
  destination.gatewayFirmware = source.gatewayFirmware;
}

bool cacheMatches(const InventoryCache& cache,
                  const SentinelSettings& settings) {
  return cache.valid && cache.keyFingerprint == fingerprint(settings.apiKey) &&
         cache.consoleHost == settings.consoleHost &&
         cache.requestedSiteId == settings.siteId;
}

bool refreshInventory(const SentinelSettings& settings,
                      UnifiSnapshot& snapshot) {
  String siteId = settings.siteId;
  if (siteId.isEmpty()) {
    JsonResponse sites = getLocalJson(settings, "/sites?limit=25");
    if (!sites.ok) {
      setFailure(snapshot, sites);
      return false;
    }
    JsonArrayConst data = sites.document["data"].as<JsonArrayConst>();
    if (data.isNull() || data.size() == 0) {
      snapshot.apiReachable = true;
      snapshot.httpStatus = sites.status;
      snapshot.error = "No UniFi Network site was returned";
      return false;
    }
    siteId = data[0]["id"] | "";
    snapshot.siteName = data[0]["name"] | "";
    if (siteId.isEmpty()) {
      snapshot.apiReachable = true;
      snapshot.httpStatus = sites.status;
      snapshot.error = "The UniFi site has no ID";
      return false;
    }
  }
  snapshot.siteId = siteId;

  JsonResponse devices =
      getLocalJson(settings, "/sites/" + siteId + "/devices?limit=200");
  if (!devices.ok) {
    setFailure(snapshot, devices);
    return false;
  }

  JsonArrayConst deviceData = devices.document["data"].as<JsonArrayConst>();
  snapshot.deviceTotal = devices.document["totalCount"] | deviceData.size();
  for (JsonObjectConst device : deviceData) {
    const bool online = deviceIsOnline(device);
    if (online) ++snapshot.deviceOnline;
    switch (classifyDevice(device)) {
      case DeviceKind::kGateway:
        ++snapshot.gatewayTotal;
        if (online) ++snapshot.gatewayOnline;
        if (snapshot.gatewayId.isEmpty() || online) {
          snapshot.gatewayId = device["id"] | "";
          snapshot.gatewayMac = device["macAddress"] | "";
          snapshot.gatewayModel = device["model"] | "";
          snapshot.gatewayFirmware = device["firmwareVersion"] | "";
        }
        break;
      case DeviceKind::kSwitch:
        ++snapshot.switchTotal;
        if (online) ++snapshot.switchOnline;
        break;
      case DeviceKind::kAccessPoint:
        ++snapshot.apTotal;
        if (online) ++snapshot.apOnline;
        break;
      case DeviceKind::kOther:
        break;
    }
  }

  JsonResponse clients =
      getLocalJson(settings, "/sites/" + siteId + "/clients?limit=1");
  if (!clients.ok) {
    setFailure(snapshot, clients);
    return false;
  }
  JsonArrayConst clientData = clients.document["data"].as<JsonArrayConst>();
  snapshot.clientTotal = clients.document["totalCount"] | clientData.size();

  inventoryCache.valid = true;
  inventoryCache.keyFingerprint = fingerprint(settings.apiKey);
  inventoryCache.consoleHost = settings.consoleHost;
  inventoryCache.requestedSiteId = settings.siteId;
  inventoryCache.fetchedAtMs = millis();
  inventoryCache.snapshot = snapshot;
  return true;
}

void fetchGatewayStatistics(const SentinelSettings& settings,
                            UnifiSnapshot& snapshot) {
  if (snapshot.siteId.isEmpty() || snapshot.gatewayId.isEmpty()) return;
  JsonResponse statistics = getLocalJson(
      settings, "/sites/" + snapshot.siteId + "/devices/" +
                    snapshot.gatewayId + "/statistics/latest");
  if (!statistics.ok) {
    snapshot.error = statistics.error;
    snapshot.httpStatus = statistics.status;
    return;
  }

  JsonObjectConst data = statistics.document.as<JsonObjectConst>();
  if (statistics.document["data"].is<JsonObjectConst>()) {
    data = statistics.document["data"].as<JsonObjectConst>();
  }
  if (data.isNull()) return;

  snapshot.gatewayCpuPct = data["cpuUtilizationPct"] | -1.0f;
  snapshot.gatewayMemoryPct = data["memoryUtilizationPct"] | -1.0f;
  snapshot.gatewayLoad1Min = data["loadAverage1Min"] | -1.0f;
  snapshot.gatewayUptimeSec = data["uptimeSec"] | 0ULL;
  JsonObjectConst uplink = data["uplink"].as<JsonObjectConst>();
  if (!uplink.isNull()) {
    snapshot.wanUploadBps = uplink["txRateBps"] | 0ULL;
    snapshot.wanDownloadBps = uplink["rxRateBps"] | 0ULL;
  }
  snapshot.gatewayStatsValid =
      snapshot.gatewayCpuPct >= 0.0f || snapshot.gatewayMemoryPct >= 0.0f ||
      !uplink.isNull();
}

String enhancedConsoleHost(String host) {
  if (host.startsWith("[")) return host;
  const int colon = host.lastIndexOf(':');
  if (colon > 0) host.remove(colon);
  return host;
}

void copyEnhancedTelemetry(const UnifiSnapshot& source,
                           UnifiSnapshot& destination) {
  destination.enhancedStatsValid = source.enhancedStatsValid;
  destination.gatewayStoragePct = source.gatewayStoragePct;
  destination.gatewayTemperatureC = source.gatewayTemperatureC;
  destination.ispIdentityValid = source.ispIdentityValid;
  destination.ispQualityValid = source.ispQualityValid;
  destination.wanStateValid = source.wanStateValid;
  destination.wanPrimaryAlive = source.wanPrimaryAlive;
  destination.wanSecondaryPresent = source.wanSecondaryPresent;
  destination.wanSecondaryAlive = source.wanSecondaryAlive;
  destination.ispAverageLatencyMs = source.ispAverageLatencyMs;
  destination.ispMinimumLatencyMs = source.ispMinimumLatencyMs;
  destination.ispMaximumLatencyMs = source.ispMaximumLatencyMs;
  destination.ispUptimePct = source.ispUptimePct;
  destination.ispName = source.ispName;
  destination.secondaryIspName = source.secondaryIspName;
  destination.ispMetricTimeMs = source.ispMetricTimeMs;
  destination.enhancedError = source.enhancedError;
}

void maybeFetchEnhancedTelemetry(const SentinelSettings& settings,
                                 UnifiSnapshot& snapshot) {
  if (settings.enhancedToken.isEmpty()) return;
  const uint32_t key = fingerprint(settings.enhancedToken);
  const bool sameSource = enhancedCache.keyFingerprint == key &&
                          enhancedCache.consoleHost == settings.consoleHost;
  const bool due = !sameSource || enhancedCache.attemptedAtMs == 0 ||
                   millis() - enhancedCache.attemptedAtMs >=
                       kEnhancedRefreshMs;
  if (due) {
    enhancedCache.attemptedAtMs = millis();
    const String url = "https://" + enhancedConsoleHost(settings.consoleHost) +
                       ":9445/v1/health";
    JsonResponse response = getJsonUrl(url, "X-Sentinel-Token",
                                       settings.enhancedToken, nullptr);
    if (response.ok) {
      UnifiSnapshot next;
      next.gatewayStoragePct = response.document["storagePct"] | -1.0f;
      next.gatewayTemperatureC = response.document["temperatureC"] | -1.0f;
      next.ispName = response.document["ispName"] | "";
      next.secondaryIspName = response.document["secondaryIspName"] | "";
      next.wanStateValid = response.document["wanAlive"].is<bool>();
      next.wanPrimaryAlive = response.document["wanAlive"] | false;
      next.wanSecondaryPresent =
          response.document["secondaryWanPresent"] | false;
      next.wanSecondaryAlive =
          response.document["secondaryWanAlive"] | false;
      next.ispAverageLatencyMs = static_cast<int16_t>(lroundf(
          response.document["latencyAvgMs"] | -1.0f));
      next.ispMinimumLatencyMs = static_cast<int16_t>(lroundf(
          response.document["latencyMinMs"] | -1.0f));
      next.ispMaximumLatencyMs = static_cast<int16_t>(lroundf(
          response.document["latencyMaxMs"] | -1.0f));
      next.ispUptimePct = response.document["wanUptime24hPct"] | -1.0f;
      next.ispMetricTimeMs = response.document["metricTimeMs"] | 0ULL;
      next.ispIdentityValid = !next.ispName.isEmpty();
      next.ispQualityValid = next.wanStateValid ||
                             next.ispAverageLatencyMs >= 0 ||
                             next.ispUptimePct >= 0.0f;
      next.enhancedStatsValid = next.gatewayStoragePct >= 0.0f ||
                                next.gatewayTemperatureC >= 0.0f ||
                                next.ispIdentityValid || next.ispQualityValid;
      enhancedCache.valid = next.enhancedStatsValid;
      enhancedCache.keyFingerprint = key;
      enhancedCache.consoleHost = settings.consoleHost;
      enhancedCache.fetchedAtMs = millis();
      enhancedCache.snapshot = next;
    } else if (enhancedCache.valid && sameSource) {
      enhancedCache.snapshot.enhancedError = response.error;
    } else {
      enhancedCache.valid = false;
      snapshot.enhancedError = response.error;
    }
  }
  if (enhancedCache.valid &&
      enhancedCache.keyFingerprint == fingerprint(settings.enhancedToken) &&
      enhancedCache.consoleHost == settings.consoleHost) {
    copyEnhancedTelemetry(enhancedCache.snapshot, snapshot);
  }
}

}  // namespace

UnifiSnapshot unifiFetch(const SentinelSettings& settings) {
  UnifiSnapshot snapshot;
  if (settings.consoleHost.isEmpty()) {
    snapshot.error = "UniFi console address is missing";
    return snapshot;
  }
  if (settings.apiKey.isEmpty()) {
    snapshot.error = "Read-only UniFi API key is missing";
    return snapshot;
  }

  const bool matchingInventory = cacheMatches(inventoryCache, settings);
  const bool inventoryDue = !matchingInventory ||
                            millis() - inventoryCache.fetchedAtMs >=
                                kInventoryRefreshMs;
  if (matchingInventory) copyInventory(inventoryCache.snapshot, snapshot);
  if (inventoryDue) {
    UnifiSnapshot refreshed;
    if (refreshInventory(settings, refreshed)) {
      snapshot = refreshed;
    } else if (!matchingInventory) {
      return refreshed;
    }
  }

  snapshot.apiReachable = true;
  snapshot.httpStatus = 200;
  fetchGatewayStatistics(settings, snapshot);
  maybeFetchEnhancedTelemetry(settings, snapshot);

  snapshot.valid = true;
  snapshot.fetchedAtMs = millis();
  return snapshot;
}

}  // namespace services
