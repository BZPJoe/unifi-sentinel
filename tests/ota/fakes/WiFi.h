#pragma once
#include <Arduino.h>
constexpr int WL_CONNECTED = 3;
inline struct {
  int status() { return fake::io.offline ? 0 : WL_CONNECTED; }
} WiFi;
