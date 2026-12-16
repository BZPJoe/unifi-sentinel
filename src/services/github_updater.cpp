#include "services/github_updater.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>
#include <time.h>

#include <algorithm>
#include <array>

#include "config.h"

namespace services {
namespace {

constexpr uint32_t kHttpTimeoutMs = 15000;
constexpr uint32_t kDownloadIdleTimeoutMs = 60000;
constexpr uint32_t kClockTimeoutMs = 8000;
constexpr size_t kManifestLimitBytes = 4096;
constexpr size_t kDownloadBufferBytes = 1024;

// GitHub currently uses separate public CA chains for raw content and the
// github.com release redirect. Keep both roots in firmware so every hop is
// authenticated without disabling TLS certificate checks.
constexpr char kGithubRootCAs[] PROGMEM = R"pem(-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICOjCCAcGgAwIBAgIQQvLM2htpN0RfFf51KBC49DAKBggqhkjOPQQDAzBfMQsw
CQYDVQQGEwJHQjEYMBYGA1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQDEy1T
ZWN0aWdvIFB1YmxpYyBTZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBFNDYwHhcN
MjEwMzIyMDAwMDAwWhcNNDYwMzIxMjM1OTU5WjBfMQswCQYDVQQGEwJHQjEYMBYG
A1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQDEy1TZWN0aWdvIFB1YmxpYyBT
ZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBFNDYwdjAQBgcqhkjOPQIBBgUrgQQA
IgNiAAR2+pmpbiDt+dd34wc7qNs9Xzjoq1WmVk/WSOrsfy2qw7LFeeyZYX8QeccC
WvkEN/U0NSt3zn8gj1KjAIns1aeibVvjS5KToID1AZTc8GgHHs3u/iVStSBDHBv+
6xnOQ6OjQjBAMB0GA1UdDgQWBBTRItpMWfFLXyY4qp3W7usNw/upYTAOBgNVHQ8B
Af8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjOPQQDAwNnADBkAjAn7qRa
qCG76UeXlImldCBteU/IvZNeWBj7LRoAasm4PdCkT0RHlAFWovgzJQxC36oCMB3q
4S6ILuH5px0CMk7yn2xVdOOurvulGu7t0vzCAxHrRVxgED1cf5kDW21USAGKcw==
-----END CERTIFICATE-----
)pem";

using Version = std::array<uint32_t, 3>;

struct Manifest {
  Version parts{};
  String version;
  String url;
  String sha256;
  size_t size = 0;
};

GithubUpdateResult failure(const String& message, bool checked = false) {
  GithubUpdateResult result;
  result.checked = checked;
  result.message = message;
  return result;
}

bool ensureClock() {
  if (time(nullptr) > 1700000000) return true;
  configTime(0, 0, "time.cloudflare.com", "pool.ntp.org");
  const unsigned long started = millis();
  while (time(nullptr) <= 1700000000 &&
         millis() - started < kClockTimeoutMs) {
    delay(100);
  }
  return time(nullptr) > 1700000000;
}

// Match the MAJOR.MINOR.PATCH format emitted by create_release_manifest.py.
bool parseVersion(const String& version, Version& parts) {
  size_t pos = 0;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i && (pos >= version.length() || version[pos++] != '.')) return false;
    const size_t start = pos;
    uint32_t value = 0;
    while (pos < version.length() && version[pos] >= '0' && version[pos] <= '9') {
      const uint32_t digit = version[pos++] - '0';
      if (value > (UINT32_MAX - digit) / 10) return false;
      value = value * 10 + digit;
    }
    if (pos == start) return false;
    parts[i] = value;
  }
  return pos == version.length();
}

String digestHex(const uint8_t digest[32]) {
  static constexpr char kHex[] = "0123456789abcdef";
  String output;
  output.reserve(64);
  for (size_t index = 0; index < 32; ++index) {
    output += kHex[digest[index] >> 4];
    output += kHex[digest[index] & 0x0f];
  }
  return output;
}

bool validManifest(Manifest& manifest) {
  if (!parseVersion(manifest.version, manifest.parts) ||
      manifest.size == 0 || manifest.size > ESP.getFreeSketchSpace() ||
      manifest.sha256.length() != 64) {
    return false;
  }
  for (size_t i = 0; i < 64; ++i) {
    const char c = manifest.sha256[i];
    if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return false;
  }
  // Only the application image for this release belongs in an OTA slot.
  const String expectedUrl =
      "https://github.com/" + String(config::kGithubOwner) + "/" +
      config::kGithubRepo + "/releases/download/v" + manifest.version +
      "/unifi-sentinel-v" + manifest.version + "-app.bin";
  return !expectedUrl.isEmpty() && manifest.url == expectedUrl;
}

// ArduinoJson stops at the first complete object. Keep the cursor so a
// second object or trailing garbage cannot be silently ignored.
struct ManifestReader {
  const String& body;
  size_t pos;

  int read() {
    return pos < body.length() ? static_cast<unsigned char>(body[pos++]) : -1;
  }

  bool onlyWhitespaceLeft() {
    for (int c = read(); c != -1; c = read()) {
      if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return false;
    }
    return true;
  }
};

GithubUpdateResult loadManifest(Manifest& manifest) {
  WiFiClientSecure tls;
  tls.setCACert(kGithubRootCAs);
  tls.setTimeout(kHttpTimeoutMs / 1000);

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setRedirectLimit(4);
  http.setUserAgent("UniFi-Sentinel/" + String(config::kFirmwareVersion));
  if (!http.begin(tls, config::kGithubManifestUrl)) {
    return failure("Could not open the GitHub update manifest");
  }

  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    http.end();
    return failure("GitHub manifest returned HTTP " + String(status));
  }
  const int contentLength = http.getSize();
  if (contentLength > static_cast<int>(kManifestLimitBytes)) {
    http.end();
    return failure("GitHub update manifest is too large", true);
  }

  String payload = http.getString();
  http.end();
  if (payload.length() > kManifestLimitBytes) {
    return failure("GitHub update manifest is too large", true);
  }

  if (contentLength >= 0 && payload.length() != static_cast<size_t>(contentLength)) {
    return failure("GitHub update manifest is incomplete", true);
  }

  JsonDocument document;
  ManifestReader reader{payload, 0};
  if (deserializeJson(document, reader) || !reader.onlyWhitespaceLeft()) {
    return failure("GitHub update manifest is invalid", true);
  }
  payload.clear();

  manifest.version = document["version"] | "";
  manifest.url = document["url"] | "";
  manifest.sha256 = document["sha256"] | "";
  manifest.sha256.toLowerCase();
  manifest.size = document["size"].as<uint32_t>();
  // Reject non-integer sizes and JSON strings truncated at an embedded NUL.
  if (!document["size"].is<uint32_t>() ||
      document["version"].as<JsonString>().size() != manifest.version.length() ||
      document["url"].as<JsonString>().size() != manifest.url.length() ||
      document["sha256"].as<JsonString>().size() != manifest.sha256.length() ||
      !validManifest(manifest)) {
    return failure("GitHub update manifest failed validation", true);
  }

  GithubUpdateResult result;
  result.checked = true;
  result.manifestValidated = true;
  result.message = "GitHub manifest checked";
  return result;
}

String installFirmware(const Manifest& manifest) {
  WiFiClientSecure tls;
  tls.setCACert(kGithubRootCAs);
  tls.setTimeout(kHttpTimeoutMs / 1000);

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setRedirectLimit(6);
  http.setUserAgent("UniFi-Sentinel/" + String(config::kFirmwareVersion));
  if (!http.begin(tls, manifest.url)) {
    return "Could not open the GitHub firmware download";
  }

  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    http.end();
    return "GitHub firmware returned HTTP " + String(status);
  }
  const int contentLength = http.getSize();
  if (contentLength >= 0 && static_cast<size_t>(contentLength) != manifest.size) {
    http.end();
    return "GitHub firmware size does not match the manifest";
  }
  WiFiClient* stream = http.getStreamPtr();
  if (!stream) {
    http.end();
    return "GitHub firmware stream unavailable";
  }
  if (!Update.begin(manifest.size, U_FLASH)) {
    const String message = "OTA could not start: " + String(Update.errorString());
    http.end();
    return message;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  bool hashOk = mbedtls_sha256_starts_ret(&sha, 0) == 0;
  uint8_t buffer[kDownloadBufferBytes];
  size_t received = 0;
  unsigned long lastDataMs = millis();
  bool writeOk = true;
  while (hashOk && received < manifest.size) {
    const int available = stream->available();
    if (available > 0) {
      const size_t wanted = std::min(
          {static_cast<size_t>(available), sizeof(buffer), manifest.size - received});
      const int count = stream->readBytes(buffer, wanted);
      if (count <= 0 || Update.write(buffer, count) != static_cast<size_t>(count)) {
        writeOk = false;
        break;
      }
      hashOk = mbedtls_sha256_update_ret(&sha, buffer, count) == 0;
      received += count;
      lastDataMs = millis();
      continue;
    }
    // A GitHub release download passes through an HTTPS redirect. The remote
    // socket can report disconnected while the ESP32 TLS layer is still
    // decrypting buffered bytes, so connection state alone is not proof that
    // the file ended early. Keep draining the stream until it is complete or
    // no data has arrived for the full idle window.
    if (millis() - lastDataMs > kDownloadIdleTimeoutMs) {
      writeOk = false;
      break;
    }
    delay(5);
  }

  uint8_t digest[32];
  hashOk = hashOk && mbedtls_sha256_finish_ret(&sha, digest) == 0;
  mbedtls_sha256_free(&sha);
  http.end();

  if (!hashOk) {
    Update.abort();
    return "GitHub firmware SHA-256 calculation failed";
  }
  if (!writeOk || received != manifest.size) {
    Update.abort();
    return "GitHub firmware stopped at " + String(received) + "/" +
           String(manifest.size) + " bytes";
  }
  if (!digestHex(digest).equalsIgnoreCase(manifest.sha256)) {
    Update.abort();
    return "GitHub firmware checksum did not match";
  }
  if (!Update.end()) {
    const String message = "OTA validation failed: " + String(Update.errorString());
    Update.abort();
    return message;
  }

  const String message = "Installed v" + manifest.version + "; restarting";
  Serial.println(message);
  delay(500);
  ESP.restart();
  return message;
}

}  // namespace

GithubUpdateResult githubUpdaterCheckAndInstall() {
  if (WiFi.status() != WL_CONNECTED) {
    return failure("Update check skipped: Wi-Fi is offline");
  }
  if (!ensureClock()) {
    return failure("Update check waiting for network time");
  }

  Manifest manifest;
  GithubUpdateResult result = loadManifest(manifest);
  if (!result.manifestValidated) return result;

  Version current{};
  if (!parseVersion(config::kFirmwareVersion, current)) {
    result.message = "Installed firmware version is invalid";
    return result;
  }
  if (manifest.parts <= current) {
    result.message = "Firmware is current (v" +
                     String(config::kFirmwareVersion) + ")";
    return result;
  }

  Serial.printf("GitHub update available: %s -> %s\n",
                config::kFirmwareVersion, manifest.version.c_str());
  result.updateFound = true;
  result.message = installFirmware(manifest);
  return result;
}

}  // namespace services
