#include "services/github_updater.h"
#include "config.h"

#include <iostream>
#include <stdexcept>

using fake::io;
using services::githubUpdaterCheckAndInstall;

namespace {
constexpr char kDigest[] = "842cce2772d878ac324e45e2e688740de4c32661dc847f8848b37a81acc79ef5";
constexpr char kNew[] = "99.10.1";

String url(const String& version) {
  return "https://github.com/" + String(config::kGithubOwner) + "/" +
         config::kGithubRepo + "/releases/download/v" + version +
         "/unifi-sentinel-v" + version + "-app.bin";
}

String manifest(String version = kNew, String size = "2051", String hash = kDigest,
                String asset = "") {
  if (asset.empty()) asset = url(version);
  return "{\"version\":\"" + version + "\",\"url\":\"" + asset +
         "\",\"size\":" + size + ",\"sha256\":\"" + hash + "\"}";
}

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

void rejected(const String& body, const String& error = "failed validation") {
  io.manifest = body;
  auto result = githubUpdaterCheckAndInstall();
  CHECK(result.checked && !result.manifestValidated && !result.updateFound);
  CHECK(result.message.find(error) != String::npos);
  CHECK(io.requests == 1 && io.begins == 0 && io.ends == 0 && io.restarts == 0);
}

void stopped(const String& error, int begins = 1, int ends = 0) {
  auto result = githubUpdaterCheckAndInstall();
  CHECK(result.checked && result.message.find(error) != String::npos);
  CHECK(result.manifestValidated && result.updateFound);
  CHECK(io.requests == 2 && io.begins == begins && io.ends == ends);
  CHECK(io.restarts == 0);
  if (begins && io.beginOk) CHECK(io.aborts == 1);
}

int count = 0, failures = 0;
template <typename Test>
void test(const char* name, Test run) {
  ++count;
  io = {};
  io.manifest = manifest();
  io.firmware = String(2051, 'x');
  try {
    run();
  } catch (const std::exception& error) {
    ++failures;
    std::cerr << "FAIL " << name << ": " << error.what() << '\n';
  }
}
}  // namespace

int main() {
  test("offline", [] {
    io.offline = true;
    CHECK(!githubUpdaterCheckAndInstall().checked && io.requests == 0);
  });
  test("manifest unavailable", [] {
    io.manifestStatus = 503;
    CHECK(!githubUpdaterCheckAndInstall().checked && io.requests == 1);
  });
  test("malformed JSON", [] { rejected("{", "invalid"); });
  test("trailing data", [] { rejected(manifest() + "{}", "invalid"); });
  test("embedded NUL", [] { rejected(manifest("99.10.1\\u0000tail")); });
  test("missing fields", [] { rejected("{}"); });
  test("oversized header", [] { io.manifestLength = 4097; rejected("{}", "too large"); });
  test("oversized body", [] { rejected(String(4097, ' '), "too large"); });
  test("truncated manifest", [] { io.manifestLength = 500; rejected(manifest(), "incomplete"); });
  test("foreign asset", [] { rejected(manifest(kNew, "2051", kDigest, "https://example.invalid/app.bin")); });
  test("wrong release", [] { rejected(manifest(kNew, "2051", kDigest, url("1.0.0"))); });
  test("malformed version", [] { rejected(manifest("99.10.1oops")); });
  test("overflowing version", [] { rejected(manifest("4294967296.0.0")); });
  test("zero length", [] { rejected(manifest(kNew, "0")); });
  test("negative length", [] { rejected(manifest(kNew, "-1")); });
  test("fractional length", [] { rejected(manifest(kNew, "2.5")); });
  test("larger than OTA slot", [] { rejected(manifest(kNew, "2031617")); });
  test("short hash", [] { rejected(manifest(kNew, "2051", "abcd")); });
  test("non-hex hash", [] { rejected(manifest(kNew, "2051", String(64, 'g'))); });
  test("current", [] {
    io.manifest = manifest(config::kFirmwareVersion) + "\r\n";
    auto result = githubUpdaterCheckAndInstall();
    CHECK(result.checked && result.manifestValidated && !result.updateFound);
    CHECK(result.message.startsWith("Firmware is current"));
    CHECK(io.requests == 1 && io.begins == 0 && io.restarts == 0);
  });
  test("older", [] {
    io.manifest = manifest("0.0.0");
    CHECK(!githubUpdaterCheckAndInstall().updateFound && io.requests == 1);
  });
  test("download unavailable", [] { io.firmwareStatus = 404; stopped("HTTP 404", 0); });
  test("size mismatch", [] { io.firmwareLength = 2052; stopped("size", 0); });
  test("empty response", [] { io.firmwareLength = 0; stopped("size", 0); });
  test("missing stream", [] { io.noStream = true; stopped("stream unavailable", 0); });
  test("hashing failure", [] { io.hashError = true; stopped("SHA-256"); });
  test("OTA start failure", [] { io.beginOk = false; stopped("could not start"); });
  test("interrupted stream", [] {
    io.firmware.resize(1025);
    stopped("1025/2051");
    CHECK(io.now >= 60000);
  });
  test("read failure", [] { io.readError = true; stopped("stopped"); });
  test("partial flash write", [] { io.shortWrite = true; stopped("stopped"); });
  test("corrupt byte", [] { io.firmware[1024] ^= 1; stopped("checksum"); });
  test("finalization failure", [] { io.endOk = false; stopped("validation failed", 1, 1); });
  test("complete multi-block update", [] {
    io.firmwareLength = 2051;
    io.manifestLength = io.manifest.length();
    auto result = githubUpdaterCheckAndInstall();
    CHECK(result.checked && result.manifestValidated && result.updateFound);
    CHECK(result.message.startsWith("Installed"));
    CHECK(io.requests == 2 && io.requestedUrl == url(kNew));
    CHECK(io.expected == io.firmware.size() && io.written == io.firmware);
    CHECK(io.begins == 1 && io.ends == 1 && io.aborts == 0 && io.restarts == 1);
  });
  test("delayed TLS data and uppercase digest", [] {
    io.pauseUntil = 3500;
    String digest = kDigest;
    for (char& c : digest) c = std::toupper(c);
    io.manifest = manifest(kNew, "2051", digest);
    CHECK(githubUpdaterCheckAndInstall().updateFound && io.restarts == 1);
  });
  std::cout << count - failures << "/" << count << " OTA tests passed\n";
  return failures ? 1 : 0;
}
