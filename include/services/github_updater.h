#pragma once

#include <Arduino.h>

namespace services {

struct GithubUpdateResult {
  // A completed check can still contain an invalid manifest.
  bool checked = false;
  bool manifestValidated = false;
  bool updateFound = false;
  String message;
};

// Checks the repository manifest and installs a newer verified application
// image when one is available. A successful install restarts the ESP32.
GithubUpdateResult githubUpdaterCheckAndInstall();

}  // namespace services
