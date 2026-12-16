#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <type_traits>

#define PROGMEM
class String : public std::string {
 public:
  using std::string::string;
  String(const std::string& s) : std::string(s) {}
  template <typename T, typename = std::enable_if_t<std::is_integral_v<T>>>
  explicit String(T n) : std::string(std::to_string(n)) {}
  bool isEmpty() const { return empty(); }
  bool startsWith(const String& s) const { return find(s) == 0; }
  void toLowerCase() {
    for (char& c : *this) c = std::tolower(static_cast<unsigned char>(c));
  }
  bool equalsIgnoreCase(String other) const {
    String copy(*this);
    copy.toLowerCase();
    other.toLowerCase();
    return copy == other;
  }
};

namespace fake {
struct Scenario {
  String manifest, firmware, requestedUrl, written;
  int manifestStatus = 200, firmwareStatus = 200;
  int manifestLength = -1, firmwareLength = -1;
  bool hashError = false, offline = false, noStream = false, shortWrite = false;
  bool beginOk = true, endOk = true, readError = false;
  unsigned long now = 0, pauseUntil = 0;
  size_t offset = 0, expected = 0;
  int requests = 0, begins = 0, aborts = 0, ends = 0, restarts = 0;
};
inline Scenario io;
}  // namespace fake

inline unsigned long millis() { return fake::io.now; }
inline void delay(unsigned long ms) { fake::io.now += ms; }
inline void configTime(long, int, const char*, const char*) {}
inline struct {
  void println(const String&) {}
  void printf(const char*, ...) {}
} Serial;
inline struct {
  void restart() { ++fake::io.restarts; }
  uint32_t getFreeSketchSpace() { return 0x1f0000; }
} ESP;
