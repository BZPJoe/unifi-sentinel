#include "services/github_updater.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>
#include <time.h>

#include <algorithm>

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

struct Manifest {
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

int nextVersionPart(const String& version, int& position) {
  while (position < static_cast<int>(version.length()) &&
         (version[position] < '0' || version[position] > '9')) {
    ++position;
  }
  int value = 0;
  while (position < static_cast<int>(version.length()) &&
         version[position] >= '0' && version[position] <= '9') {
    value = value * 10 + (version[position] - '0');
    ++position;
  }
  return value;
}

bool versionIsNewer(const String& candidate, const String& current) {
  int candidatePosition = 0;
  int currentPosition = 0;
  for (int part = 0; part < 3; ++part) {
    const int candidatePart = nextVersionPart(candidate, candidatePosition);
    const int currentPart = nextVersionPart(current, currentPosition);
    if (candidatePart != currentPart) return candidatePart > currentPart;
  }
  return false;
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

bool validManifest(const Manifest& manifest) {
  const String expectedPrefix =
      "https://github.com/" + String(config::kGithubOwner) + "/" +
      config::kGithubRepo + "/releases/download/";
  return !manifest.version.isEmpty() && manifest.url.startsWith(expectedPrefix) &&
         manifest.sha256.length() == 64 && manifest.size > 0;
}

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

  JsonDocument document;
  const DeserializationError error = deserializeJson(document, payload);
  payload.clear();
  if (error) return failure("GitHub update manifest is invalid", true);

  manifest.version = document["version"] | "";
  manifest.url = document["url"] | "";
  manifest.sha256 = document["sha256"] | "";
  manifest.sha256.toLowerCase();
  manifest.size = document["size"] | 0;
  if (!validManifest(manifest)) {
    return failure("GitHub update manifest failed validation", true);
  }

  GithubUpdateResult result;
  result.checked = true;
  result.message = "GitHub manifest checked";
  return result;
}

GithubUpdateResult installFirmware(const Manifest& manifest) {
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
    return failure("Could not open the GitHub firmware download", true);
  }

  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    http.end();
    return failure("GitHub firmware returned HTTP " + String(status), true);
  }
  const int contentLength = http.getSize();
  if (contentLength > 0 && static_cast<size_t>(contentLength) != manifest.size) {
    http.end();
    return failure("GitHub firmware size does not match the manifest", true);
  }
  if (!Update.begin(manifest.size, U_FLASH)) {
    const String message = "OTA could not start: " + String(Update.errorString());
    http.end();
    return failure(message, true);
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts_ret(&sha, 0);

  WiFiClient* stream = http.getStreamPtr();
  uint8_t buffer[kDownloadBufferBytes];
  size_t received = 0;
  unsigned long lastDataMs = millis();
  bool writeOk = true;
  while (received < manifest.size) {
    const size_t available = stream->available();
    if (available > 0) {
      const size_t wanted =
          std::min(available, std::min(sizeof(buffer), manifest.size - received));
      const int count = stream->readBytes(buffer, wanted);
      if (count <= 0 || Update.write(buffer, count) != static_cast<size_t>(count)) {
        writeOk = false;
        break;
      }
      mbedtls_sha256_update_ret(&sha, buffer, count);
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
  mbedtls_sha256_finish_ret(&sha, digest);
  mbedtls_sha256_free(&sha);
  http.end();

  if (!writeOk || received != manifest.size) {
    Update.abort();
    return failure("GitHub firmware stopped at " + String(received) + "/" +
                       String(manifest.size) + " bytes",
                   true);
  }
  if (!digestHex(digest).equalsIgnoreCase(manifest.sha256)) {
    Update.abort();
    return failure("GitHub firmware checksum did not match", true);
  }
  if (!Update.end()) {
    return failure("OTA validation failed: " + String(Update.errorString()),
                   true);
  }

  GithubUpdateResult result;
  result.checked = true;
  result.updateFound = true;
  result.message = "Installed v" + manifest.version + "; restarting";
  Serial.println(result.message);
  delay(500);
  ESP.restart();
  return result;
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
  if (!result.checked) return result;
  if (!versionIsNewer(manifest.version, config::kFirmwareVersion)) {
    result.message = "Firmware is current (v" +
                     String(config::kFirmwareVersion) + ")";
    return result;
  }

  result.updateFound = true;
  Serial.printf("GitHub update available: %s -> %s\n",
                config::kFirmwareVersion, manifest.version.c_str());
  return installFirmware(manifest);
}

}  // namespace services
