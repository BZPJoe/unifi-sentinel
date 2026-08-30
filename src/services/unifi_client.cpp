#include "services/unifi_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <cmath>
#include <ctime>

namespace services {
namespace {

constexpr uint32_t kHttpTimeoutMs = 9000;
constexpr unsigned long kInventoryRefreshMs = 30000UL;
constexpr unsigned long kCloudRefreshMs = 5UL * 60UL * 1000UL;
constexpr unsigned long kCloudRetryMs = 60UL * 1000UL;
constexpr unsigned long kEnhancedRefreshMs = 15000UL;

// api.ui.com currently chains to Amazon Root CA 1. Unlike the locally issued
// console certificate, the public Site Manager connection must be verified
// because it carries the user's API key across the internet.
constexpr char kAmazonRootCa1[] PROGMEM = R"pem(-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
)pem";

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
OptionalTelemetryCache cloudCache;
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

JsonResponse getCloudJson(const SentinelSettings& settings,
                          const String& path) {
  const String& credential = settings.siteManagerApiKey.isEmpty()
                                 ? settings.apiKey
                                 : settings.siteManagerApiKey;
  return getJsonUrl("https://api.ui.com" + path, "X-API-Key", credential,
                    kAmazonRootCa1);
}

uint32_t cloudKeyFingerprint(const SentinelSettings& settings) {
  return fingerprint(settings.siteManagerApiKey.isEmpty()
                         ? settings.apiKey
                         : settings.siteManagerApiKey);
}

String lowerCopy(String value) {
  value.toLowerCase();
  return value;
}

String normalizedMac(String value) {
  value.toLowerCase();
  value.replace(":", "");
  value.replace("-", "");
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

bool makeMetricWindow(String& beginTimestamp, String& endTimestamp) {
  const time_t now = time(nullptr);
  if (now < 1700000000) {
    configTime(0, 0, "time.cloudflare.com", "pool.ntp.org");
    return false;
  }
  const time_t begin = now - 20 * 60;
  struct tm beginUtc {};
  struct tm endUtc {};
  gmtime_r(&begin, &beginUtc);
  gmtime_r(&now, &endUtc);
  char beginBuffer[25];
  char endBuffer[25];
  strftime(beginBuffer, sizeof(beginBuffer), "%Y-%m-%dT%H:%M:%SZ", &beginUtc);
  strftime(endBuffer, sizeof(endBuffer), "%Y-%m-%dT%H:%M:%SZ", &endUtc);
  beginTimestamp = beginBuffer;
  endTimestamp = endBuffer;
  beginTimestamp.replace(":", "%3A");
  endTimestamp.replace(":", "%3A");
  return true;
}

void copyCloudTelemetry(const UnifiSnapshot& source,
                        UnifiSnapshot& destination) {
  destination.ispIdentityValid = source.ispIdentityValid;
  destination.ispQualityValid = source.ispQualityValid;
  destination.ispAverageLatencyMs = source.ispAverageLatencyMs;
  destination.ispMaximumLatencyMs = source.ispMaximumLatencyMs;
  destination.ispPacketLossPct = source.ispPacketLossPct;
  destination.ispUptimePct = source.ispUptimePct;
  destination.ispName = source.ispName;
  destination.ispOrganization = source.ispOrganization;
  destination.ispAsn = source.ispAsn;
  destination.ispMetricTime = source.ispMetricTime;
  destination.cloudSiteId = source.cloudSiteId;
  destination.cloudHostId = source.cloudHostId;
  destination.cloudError = source.cloudError;
}

void refreshCloudTelemetry(const SentinelSettings& settings,
                           UnifiSnapshot& snapshot) {
  cloudCache.attemptedAtMs = millis();
  UnifiSnapshot next;

  JsonResponse sites = getCloudJson(settings, "/v1/sites?pageSize=100");
  if (!sites.ok) {
    if (sites.status == 401) {
      sites.error =
          "Site Manager rejected the saved key (HTTP 401). Create a Site "
          "Manager API key at unifi.ui.com; do not reuse the local Network "
          "API key.";
    }
    if (cloudCache.valid) {
      cloudCache.snapshot.cloudError = sites.error;
      copyCloudTelemetry(cloudCache.snapshot, snapshot);
    } else {
      snapshot.cloudError = sites.error;
    }
    return;
  }

  const String wantedMac = normalizedMac(snapshot.gatewayMac);
  JsonObjectConst matchedSite;
  JsonArrayConst siteData = sites.document["data"].as<JsonArrayConst>();
  for (JsonObjectConst site : siteData) {
    if (matchedSite.isNull()) matchedSite = site;
    const String candidate = normalizedMac(site["meta"]["gatewayMac"] | "");
    if (!wantedMac.isEmpty() && candidate == wantedMac) {
      matchedSite = site;
      break;
    }
  }
  if (matchedSite.isNull()) {
    snapshot.cloudError = "Site Manager returned no matching site";
    return;
  }

  next.cloudSiteId = matchedSite["siteId"] | "";
  next.cloudHostId = matchedSite["hostId"] | "";
  next.ispName = matchedSite["statistics"]["ispInfo"]["name"] | "";
  next.ispOrganization =
      matchedSite["statistics"]["ispInfo"]["organization"] | "";
  next.ispUptimePct =
      matchedSite["statistics"]["percentages"]["wanUptime"] | -1.0f;
  next.ispIdentityValid = !next.ispName.isEmpty() ||
                          !next.ispOrganization.isEmpty();

  String beginTimestamp;
  String endTimestamp;
  if (!makeMetricWindow(beginTimestamp, endTimestamp)) {
    next.cloudError = "Waiting for network time before ISP metrics";
  } else {
    const String path = "/ea/isp-metrics/5m?beginTimestamp=" + beginTimestamp +
                        "&endTimestamp=" + endTimestamp;
    JsonResponse metrics = getCloudJson(settings, path);
    if (!metrics.ok) {
      next.cloudError = metrics.error;
    } else {
      JsonObjectConst latestWan;
      String latestMetricTime;
      for (JsonObjectConst item : metrics.document["data"].as<JsonArrayConst>()) {
        const String itemSiteId = item["siteId"] | "";
        const String itemHostId = item["hostId"] | "";
        if ((!next.cloudSiteId.isEmpty() && itemSiteId != next.cloudSiteId) ||
            (!next.cloudHostId.isEmpty() && itemHostId != next.cloudHostId)) {
          continue;
        }
        for (JsonObjectConst period : item["periods"].as<JsonArrayConst>()) {
          const String metricTime = period["metricTime"] | "";
          JsonObjectConst wan = period["data"]["wan"].as<JsonObjectConst>();
          if (!wan.isNull() &&
              (latestMetricTime.isEmpty() || metricTime > latestMetricTime)) {
            latestMetricTime = metricTime;
            latestWan = wan;
          }
        }
      }
      if (!latestWan.isNull()) {
        next.ispAverageLatencyMs = latestWan["avgLatency"] | -1;
        next.ispMaximumLatencyMs = latestWan["maxLatency"] | -1;
        next.ispPacketLossPct = latestWan["packetLoss"] | -1.0f;
        next.ispUptimePct = latestWan["uptime"] | next.ispUptimePct;
        next.ispAsn = latestWan["ispAsn"] | "";
        if (next.ispName.isEmpty()) next.ispName = latestWan["ispName"] | "";
        next.ispMetricTime = latestMetricTime;
        next.ispQualityValid = next.ispAverageLatencyMs >= 0 ||
                               next.ispPacketLossPct >= 0.0f ||
                               next.ispUptimePct >= 0.0f;
      } else {
        next.cloudError = "No recent ISP quality sample was returned";
      }
    }
  }

  cloudCache.valid = next.ispIdentityValid || next.ispQualityValid;
  cloudCache.keyFingerprint = cloudKeyFingerprint(settings);
  cloudCache.consoleHost = settings.consoleHost;
  cloudCache.gatewayMac = normalizedMac(snapshot.gatewayMac);
  cloudCache.fetchedAtMs = millis();
  cloudCache.snapshot = next;
  copyCloudTelemetry(next, snapshot);
}

void maybeFetchCloudTelemetry(const SentinelSettings& settings,
                              UnifiSnapshot& snapshot) {
  const uint32_t key = cloudKeyFingerprint(settings);
  const String gatewayMac = normalizedMac(snapshot.gatewayMac);
  const bool sameSource = cloudCache.keyFingerprint == key &&
                          cloudCache.consoleHost == settings.consoleHost &&
                          cloudCache.gatewayMac == gatewayMac;
  const unsigned long retryInterval =
      cloudCache.valid && cloudCache.snapshot.ispQualityValid
          ? kCloudRefreshMs
          : kCloudRetryMs;
  const bool due = !sameSource || cloudCache.attemptedAtMs == 0 ||
                   millis() - cloudCache.attemptedAtMs >= retryInterval;
  if (due) refreshCloudTelemetry(settings, snapshot);
  if (sameSource && cloudCache.valid) {
    copyCloudTelemetry(cloudCache.snapshot, snapshot);
  }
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
      next.enhancedStatsValid = next.gatewayStoragePct >= 0.0f ||
                                next.gatewayTemperatureC >= 0.0f;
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
  maybeFetchCloudTelemetry(settings, snapshot);
  maybeFetchEnhancedTelemetry(settings, snapshot);

  snapshot.valid = true;
  snapshot.fetchedAtMs = millis();
  return snapshot;
}

}  // namespace services
