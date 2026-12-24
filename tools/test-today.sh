#!/usr/bin/env bash
# Tests the feed reader (firmware/duet-reader/src/today) on this computer.
set -euo pipefail
cd "$(dirname "$0")/.."
out="$(mktemp -d)"
g++ -std=gnu++17 -Wall -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -Ifirmware/duet-reader/src/today tools/test/today_test.cpp firmware/duet-reader/src/today/today_feed.cpp -o "$out/today_test"
"$out/today_test"
