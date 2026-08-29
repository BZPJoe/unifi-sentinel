/**
 * UniFi Sentinel — ESP32-C3 Super Mini + 240x240 GC9A01.
 */

#include <Arduino.h>
#include <WiFi.h>

#include "config.h"
#include "hardware/display.h"
#include "services/github_updater.h"
#include "services/settings.h"
#include "services/unifi_client.h"
#include "services/wifi_portal.h"
#include "ui/sentinel_display.h"

namespace {

services::SentinelSettings activeSettings;
services::SentinelSettings workerSettings;
services::UnifiSnapshot currentSnapshot;
services::UnifiSnapshot workerSnapshot;

SemaphoreHandle_t workerMutex = nullptr;
TaskHandle_t workerTaskHandle = nullptr;
volatile bool workerRunning = false;
volatile bool workerDone = false;
bool forceRefresh = false;
bool forceUpdateCheck = false;
bool initialUpdateChecked = false;
unsigned long lastFetchStartedMs = 0;
unsigned long lastUpdateCheckMs = 0;
unsigned long updateScheduleStartedMs = 0;
unsigned long lastReconnectMs = 0;

// TLS and ArduinoJson allocate their working buffers from the heap, so the
// worker only needs enough stack for the call chain itself. The display uses a
// small reusable live-data tile rather than a full-screen frame buffer.
constexpr uint32_t kTelemetryTaskStackBytes = 8192;

bool buttonDown = false;
bool buttonLongHandled = false;
unsigned long buttonDownMs = 0;

void applySettings() {
  activeSettings = services::settingsGet();
  displaySetBrightness(activeSettings.brightness);
  ui::sentinelDisplaySetLatencyWarning(activeSettings.latencyWarnMs);
  ui::sentinelDisplaySetConnectivity(WiFi.status() == WL_CONNECTED,
                                     !activeSettings.apiKey.isEmpty());
}

void telemetryTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const services::UnifiSnapshot result = services::unifiFetch(workerSettings);
    if (workerMutex && xSemaphoreTake(workerMutex, portMAX_DELAY) == pdTRUE) {
      workerSnapshot = result;
      workerDone = true;
      xSemaphoreGive(workerMutex);
    }
  }
}

bool startTelemetryFetch() {
  if (workerRunning || WiFi.status() != WL_CONNECTED ||
      activeSettings.apiKey.isEmpty()) {
    return false;
  }
  workerDone = false;
  workerRunning = true;
  workerSettings = activeSettings;
  // Auto-discovery is only needed once per boot. Reuse the resolved site ID on
  // later polls while keeping the saved setting blank/automatic.
  if (workerSettings.siteId.isEmpty() && !currentSnapshot.siteId.isEmpty()) {
    workerSettings.siteId = currentSnapshot.siteId;
  }
  lastFetchStartedMs = millis();
  if (!workerTaskHandle) {
    workerRunning = false;
    currentSnapshot = services::UnifiSnapshot{};
    currentSnapshot.error = "UniFi API worker is unavailable";
    ui::sentinelDisplaySetSnapshot(currentSnapshot);
    services::portalUpdateTelemetry(currentSnapshot);
    Serial.println("UniFi API worker is unavailable");
    return false;
  }
  xTaskNotifyGive(workerTaskHandle);
  return true;
}

void processTelemetryResult() {
  if (!workerDone || !workerMutex) return;
  services::UnifiSnapshot result;
  if (xSemaphoreTake(workerMutex, 0) != pdTRUE) return;
  result = workerSnapshot;
  workerDone = false;
  workerRunning = false;
  xSemaphoreGive(workerMutex);

  if (result.valid) {
    currentSnapshot = result;
    Serial.printf(
        "UniFi: %u/%u devices, AP %u/%u, SW %u/%u, GW %u/%u, %u clients\n",
        currentSnapshot.deviceOnline, currentSnapshot.deviceTotal,
        currentSnapshot.apOnline, currentSnapshot.apTotal,
        currentSnapshot.switchOnline, currentSnapshot.switchTotal,
        currentSnapshot.gatewayOnline, currentSnapshot.gatewayTotal,
        currentSnapshot.clientTotal);
  } else if (currentSnapshot.valid) {
    // Keep the last useful counts on screen, but mark them degraded/stale.
    currentSnapshot.apiReachable = false;
    currentSnapshot.httpStatus = result.httpStatus;
    currentSnapshot.error = result.error;
    Serial.printf("UniFi API: %s\n", result.error.c_str());
  } else {
    currentSnapshot = result;
    Serial.printf("UniFi API: %s\n", currentSnapshot.error.c_str());
  }
  ui::sentinelDisplaySetSnapshot(currentSnapshot);
  services::portalUpdateTelemetry(currentSnapshot);
}

void handleButton() {
  const bool down = digitalRead(config::kBootPin) == LOW;
  const unsigned long now = millis();
  if (down && !buttonDown) {
    buttonDown = true;
    buttonLongHandled = false;
    buttonDownMs = now;
    return;
  }
  if (down && !buttonLongHandled &&
      now - buttonDownMs >= config::kBootResetHoldMs) {
    buttonLongHandled = true;
    Serial.println("BOOT held: clearing Wi-Fi and Sentinel settings");
    services::portalResetAndReboot();
    return;
  }
  if (!down && buttonDown) {
    const unsigned long held = now - buttonDownMs;
    buttonDown = false;
    if (!buttonLongHandled && held >= config::kBootTapMinMs) {
      forceRefresh = true;
      Serial.println("BOOT tap: refreshing UniFi telemetry");
    }
  }
}

void maintainWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (millis() - lastReconnectMs < config::kReconnectIntervalMs) return;
  lastReconnectMs = millis();
  WiFi.reconnect();
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(350);
  Serial.println();
  Serial.printf("%s %s\n", config::kProductName, config::kFirmwareVersion);

  services::settingsInit();
  activeSettings = services::settingsGet();

  // Allocate the worker once, before Wi-Fi and display buffers can fragment
  // the C3's heap. The task sleeps between polls instead of being recreated.
  workerMutex = xSemaphoreCreateMutex();
  if (workerMutex &&
      xTaskCreate(telemetryTask, "unifi-api", kTelemetryTaskStackBytes, nullptr,
                  1, &workerTaskHandle) != pdPASS) {
    workerTaskHandle = nullptr;
  }

  displayInit(activeSettings.brightness);
  ui::sentinelDisplayBegin();
  ui::sentinelDisplaySetLatencyWarning(activeSettings.latencyWarnMs);
  ui::sentinelDisplaySetConnectivity(false,
                                     !activeSettings.apiKey.isEmpty());

  pinMode(config::kBootPin, INPUT_PULLUP);
  if (services::portalConnect()) {
    Serial.printf("Wi-Fi connected: %s, IP %s\n", WiFi.SSID().c_str(),
                  WiFi.localIP().toString().c_str());
  } else {
    Serial.println("Wi-Fi setup did not complete");
  }
  applySettings();
  forceRefresh = true;
  updateScheduleStartedMs = millis();
}

void loop() {
  handleButton();
  maintainWifi();
  services::portalLoop();
  processTelemetryResult();

  if (services::portalConsumeSettingsChanged()) {
    applySettings();
    currentSnapshot = services::UnifiSnapshot{};
    ui::sentinelDisplaySetSnapshot(currentSnapshot);
    services::portalUpdateTelemetry(currentSnapshot);
    forceRefresh = true;
  }
  if (services::portalConsumeRefreshRequest()) forceRefresh = true;
  if (services::portalConsumeUpdateRequest()) forceUpdateCheck = true;

  const bool connected = WiFi.status() == WL_CONNECTED;
  ui::sentinelDisplaySetConnectivity(connected,
                                     !activeSettings.apiKey.isEmpty());

  const bool scheduledUpdateCheck =
      (!initialUpdateChecked &&
       millis() - updateScheduleStartedMs >=
           config::kInitialUpdateCheckDelayMs) ||
      (initialUpdateChecked &&
       millis() - lastUpdateCheckMs >= config::kUpdateCheckIntervalMs);
  if (!workerRunning && connected &&
      (forceUpdateCheck || scheduledUpdateCheck)) {
    forceUpdateCheck = false;
    initialUpdateChecked = true;
    lastUpdateCheckMs = millis();
    const services::GithubUpdateResult update =
        services::githubUpdaterCheckAndInstall();
    services::portalSetUpdaterStatus(update.message);
    Serial.printf("GitHub updater: %s\n", update.message.c_str());
  }

  const unsigned long intervalMs =
      static_cast<unsigned long>(activeSettings.pollSeconds) * 1000UL;
  if (!workerRunning && connected && !activeSettings.apiKey.isEmpty() &&
      (forceRefresh || millis() - lastFetchStartedMs >= intervalMs)) {
    if (startTelemetryFetch()) forceRefresh = false;
  }

  ui::sentinelDisplayAnimate();
  delay(8);
}
