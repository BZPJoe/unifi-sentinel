#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
json=.pio/libdeps/supermini/ArduinoJson/src
if [[ ! -f "$json/ArduinoJson.h" ]]; then
  echo 'Run pio run first to install ArduinoJson.' >&2
  exit 1
fi
flags=()
if [[ $(uname) == Darwin ]]; then
  prefix=${OPENSSL_PREFIX:-$(brew --prefix openssl@3)}
  flags+=("-I$prefix/include" "-L$prefix/lib")
fi
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test-ota"; rmdir "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Itests/ota/fakes -Iinclude -isystem "$json" \
  src/services/github_updater.cpp tests/ota/test.cpp "${flags[@]}" -lcrypto -o "$tmp/test-ota"
"$tmp/test-ota"
