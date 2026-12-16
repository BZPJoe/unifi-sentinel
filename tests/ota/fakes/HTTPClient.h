#pragma once
#include <WiFiClientSecure.h>
#include "config.h"

constexpr int HTTP_CODE_OK = 200;
constexpr int HTTPC_STRICT_FOLLOW_REDIRECTS = 1;
struct HTTPClient {
  void setConnectTimeout(int) {}
  void setTimeout(int) {}
  void setFollowRedirects(int) {}
  void setRedirectLimit(int) {}
  void setUserAgent(const String&) {}
  bool begin(WiFiClientSecure& client, const String& url) {
    ++fake::io.requests;
    manifest = url == config::kGithubManifestUrl;
    if (!manifest) fake::io.requestedUrl = url;
    return client.trusted;
  }
  int GET() { return manifest ? fake::io.manifestStatus : fake::io.firmwareStatus; }
  int getSize() { return manifest ? fake::io.manifestLength : fake::io.firmwareLength; }
  String getString() { return fake::io.manifest; }
  WiFiClient* getStreamPtr() { return fake::io.noStream ? nullptr : &stream; }
  void end() {}
  bool manifest = false;
  WiFiClient stream;
};
