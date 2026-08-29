#include "services/unifi_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>

#include <cmath>

namespace services {
namespace {

constexpr uint32_t kHttpTimeoutMs = 9000;

struct JsonResponse {
  bool ok = false;
  int status = 0;
  String error;
  JsonDocument document;
};

String apiUrl(const SentinelSettings& settings, const String& path) {
  String url = "https://";
  url += settings.consoleHost;
  url += "/proxy/network/integration/v1";
  url += path;
  return url;
}

JsonResponse getJson(const SentinelSettings& settings, const String& path) {
  JsonResponse response;
  WiFiClientSecure tls;
  // UniFi consoles commonly use a locally issued certificate. Traffic remains
  // encrypted on the LAN; certificate pinning can be added for fixed installs.
  tls.setInsecure();
  tls.setTimeout(kHttpTimeoutMs / 1000);

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  const char* responseHeaders[] = {"Content-Encoding", "Content-Type"};
  http.collectHeaders(responseHeaders,
                      sizeof(responseHeaders) / sizeof(responseHeaders[0]));
  if (!http.begin(tls, apiUrl(settings, path))) {
    response.error = "Could not open the UniFi API connection";
    return response;
  }
  http.addHeader("Accept", "application/json");
  // The ESP32 HTTP client does not transparently decompress gzip/brotli.
  // Request uncompressed JSON; HTTPClient then removes UniFi's chunk framing.
  http.addHeader("Accept-Encoding", "identity");
  http.addHeader("X-API-Key", settings.apiKey);
  response.status = http.GET();
  if (response.status < 200 || response.status >= 300) {
    response.error = "UniFi API returned HTTP " + String(response.status);
    http.end();
    return response;
  }

  // HTTPClient removes chunk framing while assembling the response body.
  // Parsing http.getStream() directly fails for UniFi's chunked JSON replies.
  String payload = http.getString();
  const String contentType = http.header("Content-Type");
  const String encoding = http.header("Content-Encoding");
  const size_t payloadLength = payload.length();
  http.end();

  const DeserializationError jsonError =
      deserializeJson(response.document, payload);
  if (jsonError) {
    response.error = "Invalid UniFi API response: ";
    response.error += jsonError.c_str();
    response.error += " (";
    response.error += contentType;
    if (!encoding.isEmpty()) {
      response.error += ", encoding ";
      response.error += encoding;
    }
    response.error += ", ";
    response.error += String(payloadLength);
    response.error += " bytes)";
    return response;
  }

  payload.clear();
  response.ok = true;
  return response;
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
      text.indexOf("access point") >= 0 ||
      text.indexOf("wireless") >= 0 || text.indexOf("wifi") >= 0 ||
      text.indexOf("u6") >= 0 || text.indexOf("u7") >= 0) {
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

int16_t probeWanLatency() {
  // The official Network API exposes gateway throughput/load but not WAN
  // latency. A TCP handshake to Cloudflare's anycast resolver supplies the
  // live WAN reachability number shown by the HUD without another library.
  WiFiClient probe;
  probe.setTimeout(1500);
  const unsigned long started = millis();
  const bool connected = probe.connect(IPAddress(1, 1, 1, 1), 443, 1500);
  const unsigned long elapsed = millis() - started;
  probe.stop();
  if (!connected || elapsed > 9999UL) return -1;
  return static_cast<int16_t>(elapsed);
}

void setFailure(UnifiSnapshot& snapshot, const JsonResponse& response) {
  snapshot.apiReachable = false;
  snapshot.httpStatus = response.status;
  snapshot.error = response.error;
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

  String siteId = settings.siteId;
  if (siteId.isEmpty()) {
    JsonResponse sites = getJson(settings, "/sites?limit=25");
    if (!sites.ok) {
      setFailure(snapshot, sites);
      return snapshot;
    }
    JsonArrayConst data = sites.document["data"].as<JsonArrayConst>();
    if (data.isNull() || data.size() == 0) {
      snapshot.apiReachable = true;
      snapshot.httpStatus = sites.status;
      snapshot.error = "No UniFi Network site was returned";
      return snapshot;
    }
    siteId = data[0]["id"] | "";
    snapshot.siteName = data[0]["name"] | "";
    if (siteId.isEmpty()) {
      snapshot.apiReachable = true;
      snapshot.httpStatus = sites.status;
      snapshot.error = "The UniFi site has no ID";
      return snapshot;
    }
  }
  snapshot.siteId = siteId;

  JsonResponse devices =
      getJson(settings, "/sites/" + siteId + "/devices?limit=200");
  if (!devices.ok) {
    setFailure(snapshot, devices);
    return snapshot;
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
      getJson(settings, "/sites/" + siteId + "/clients?limit=1");
  if (!clients.ok) {
    setFailure(snapshot, clients);
    return snapshot;
  }
  JsonArrayConst clientData = clients.document["data"].as<JsonArrayConst>();
  snapshot.clientTotal = clients.document["totalCount"] | clientData.size();

  snapshot.wanLatencyMs = probeWanLatency();

  snapshot.valid = true;
  snapshot.apiReachable = true;
  snapshot.httpStatus = 200;
  snapshot.error = "";
  snapshot.fetchedAtMs = millis();
  return snapshot;
}

}  // namespace services
