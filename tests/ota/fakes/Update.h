#pragma once
#include <Arduino.h>

constexpr int U_FLASH = 0;
inline struct {
  bool begin(size_t n, int target) {
    ++fake::io.begins;
    fake::io.expected = n;
    return target == U_FLASH && fake::io.beginOk;
  }
  size_t write(uint8_t* data, size_t n) {
    if (fake::io.shortWrite) --n;
    fake::io.written.append(reinterpret_cast<const char*>(data), n);
    return n;
  }
  void abort() { ++fake::io.aborts; }
  bool end() { ++fake::io.ends; return fake::io.endOk; }
  const char* errorString() { return "simulated OTA failure"; }
} Update;
