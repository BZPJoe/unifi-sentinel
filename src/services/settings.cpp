#include "services/settings.h"

#include <Preferences.h>

#include "config.h"

namespace services {
namespace {

constexpr char kNamespace[] = "sentinel";
SentinelSettings current;

uint16_t clampPoll(uint16_t value) {
  if (value < 5) return 5;
  if (value > 300) return 300;
  return value;
}

uint8_t clampBrightness(uint16_t value) {
  if (value < 20) return 20;
  if (value > 255) return 255;
  return static_cast<uint8_t>(value);
}

uint16_t clampLatency(uint16_t value) {
  if (value < 10) return 10;
  if (value > 999) return 999;
  return value;
}

}  // namespace

String normalizeConsoleHost(String value) {
  value.trim();
  if (value.startsWith("https://")) value.remove(0, 8);
  if (value.startsWith("http://")) value.remove(0, 7);
  const int slash = value.indexOf('/');
  if (slash >= 0) value.remove(slash);
  while (value.endsWith("/")) value.remove(value.length() - 1);
  return value;
}

void settingsInit() {
  current.consoleHost = config::kDefaultConsoleHost;
  current.apiKey = "";
  current.siteManagerApiKey = "";
  current.siteId = "";
  current.enhancedToken = "";
  current.pollSeconds = config::kDefaultPollSeconds;
  current.brightness = config::kDefaultBrightness;
  current.latencyWarnMs = config::kDefaultLatencyWarnMs;

  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return;
  current.consoleHost = normalizeConsoleHost(
      prefs.getString("host", config::kDefaultConsoleHost));
  current.apiKey = prefs.getString("key", "");
  current.siteManagerApiKey = prefs.getString("cloudkey", "");
  current.siteId = prefs.getString("site", "");
  current.enhancedToken = prefs.getString("enhanced", "");
  current.pollSeconds = clampPoll(
      prefs.getUShort("poll", config::kDefaultPollSeconds));
  current.brightness = clampBrightness(
      prefs.getUChar("bright", config::kDefaultBrightness));
  current.latencyWarnMs = clampLatency(
      prefs.getUShort("warn", config::kDefaultLatencyWarnMs));
  prefs.end();
}

SentinelSettings settingsGet() { return current; }

bool settingsSave(const SentinelSettings& value) {
  SentinelSettings next = value;
  next.consoleHost = normalizeConsoleHost(next.consoleHost);
  next.siteId.trim();
  next.apiKey.trim();
  next.siteManagerApiKey.trim();
  next.enhancedToken.trim();
  next.pollSeconds = clampPoll(next.pollSeconds);
  next.brightness = clampBrightness(next.brightness);
  next.latencyWarnMs = clampLatency(next.latencyWarnMs);
  if (next.consoleHost.isEmpty()) return false;

  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  bool ok = true;
  ok &= prefs.putString("host", next.consoleHost) > 0;
  if (!next.apiKey.isEmpty()) {
    ok &= prefs.putString("key", next.apiKey) > 0;
  } else if (current.apiKey.isEmpty()) {
    prefs.remove("key");
  } else {
    next.apiKey = current.apiKey;
  }
  if (next.siteId.isEmpty()) {
    prefs.remove("site");
  } else {
    ok &= prefs.putString("site", next.siteId) > 0;
  }
  if (!next.siteManagerApiKey.isEmpty()) {
    ok &= prefs.putString("cloudkey", next.siteManagerApiKey) > 0;
  } else if (current.siteManagerApiKey.isEmpty()) {
    prefs.remove("cloudkey");
  } else {
    next.siteManagerApiKey = current.siteManagerApiKey;
  }
  if (!next.enhancedToken.isEmpty()) {
    ok &= prefs.putString("enhanced", next.enhancedToken) > 0;
  } else if (current.enhancedToken.isEmpty()) {
    prefs.remove("enhanced");
  } else {
    next.enhancedToken = current.enhancedToken;
  }
  ok &= prefs.putUShort("poll", next.pollSeconds) > 0;
  ok &= prefs.putUChar("bright", next.brightness) > 0;
  ok &= prefs.putUShort("warn", next.latencyWarnMs) > 0;
  prefs.end();
  if (ok) current = next;
  return ok;
}

void settingsClear() {
  Preferences prefs;
  if (prefs.begin(kNamespace, false)) {
    prefs.clear();
    prefs.end();
  }
  settingsInit();
}

bool settingsHasApiKey() { return !current.apiKey.isEmpty(); }

}  // namespace services
