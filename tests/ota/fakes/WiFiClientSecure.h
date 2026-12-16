#pragma once
#include <Arduino.h>
#include <cstring>

struct WiFiClient {
  int available() {
    auto& io = fake::io;
    if (io.now < io.pauseUntil) return 0;
    return static_cast<int>(io.firmware.size() - io.offset);
  }
  size_t readBytes(uint8_t* dst, size_t n) {
    auto& io = fake::io;
    if (io.readError) return 0;
    n = std::min(n, io.firmware.size() - io.offset);
    std::memcpy(dst, io.firmware.data() + io.offset, n);
    io.offset += n;
    return n;
  }
};

struct WiFiClientSecure : WiFiClient {
  void setTimeout(int) {}
  void setCACert(const char* pem) {
    trusted = std::strstr(pem, "BEGIN CERTIFICATE") != nullptr;
  }
  bool trusted = false;
};
