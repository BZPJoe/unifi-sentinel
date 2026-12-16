#pragma once

#include <cstdint>
#include <driver/gpio.h>

namespace config {

constexpr char kFirmwareVersion[] = "0.3.4";
constexpr char kProductName[] = "UniFi Sentinel";

constexpr char kGithubOwner[] = "BZPJoe";
constexpr char kGithubRepo[] = "unifi-sentinel";
constexpr char kGithubManifestUrl[] =
    "https://raw.githubusercontent.com/BZPJoe/unifi-sentinel/main/release/manifest.json";
constexpr unsigned long kInitialUpdateCheckDelayMs = 60000UL;
constexpr unsigned long kUpdateCheckIntervalMs = 6UL * 60UL * 60UL * 1000UL;

constexpr char kPortalApName[] = "UniFi-Sentinel-Setup";
constexpr char kPortalIp[] = "192.168.4.1";
constexpr char kPortalHostname[] = "unifi-sentinel";
constexpr unsigned long kWifiPortalTimeoutSec = 0;

// ESP32-C3 Super Mini BOOT button (active LOW).
constexpr gpio_num_t kBootPin = GPIO_NUM_9;
constexpr unsigned long kBootResetHoldMs = 3000UL;
constexpr unsigned long kBootTapMinMs = 40UL;

// Locked UniFi Sentinel wiring for the seven-pin 1.28-inch GC9A01 display.
constexpr gpio_num_t kDisplayPinRst = GPIO_NUM_1;
constexpr gpio_num_t kDisplayPinCs = GPIO_NUM_7;
constexpr gpio_num_t kDisplayPinDc = GPIO_NUM_5;
constexpr gpio_num_t kDisplayPinMosi = GPIO_NUM_6;  // display SDA / DIN
constexpr gpio_num_t kDisplayPinSclk = GPIO_NUM_4;  // display SCL / CLK

constexpr int kDisplayWidth = 240;
constexpr int kDisplayHeight = 240;
constexpr uint32_t kDisplaySpiWriteHz = 40000000;
constexpr bool kDisplayInvert = true;
// This specific GC9A01 module is native RGB. BGR mode turns cyan HUD elements
// yellow, which is immediately obvious on the Sentinel reference palette.
constexpr bool kDisplayRgbOrder = false;

constexpr char kDefaultConsoleHost[] = "";
constexpr uint16_t kDefaultPollSeconds = 5;
constexpr uint8_t kDefaultBrightness = 255;
constexpr uint16_t kDefaultLatencyWarnMs = 80;
constexpr unsigned long kDisplayFrameMs = 50;
constexpr unsigned long kReconnectIntervalMs = 15000;

}  // namespace config
