#!/bin/bash
# Compila il firmware kb40h in Docker. Output: build/kb40h/zephyr/zmk.uf2
set -e
REPO="$(cd "$(dirname "$0")/.." && pwd)"
WS="${ZMK_WS:-$HOME/zmk-ws}"

# Se cambiano le opzioni extra, ricomincia da zero (la cache di CMake le ricorda)
if [ "$(cat "$REPO/build/.extra" 2>/dev/null)" != "${EXTRA_CMAKE:-}" ]; then rm -rf "$REPO/build/kb40h"; fi
mkdir -p "$REPO/build"; printf '%s' "${EXTRA_CMAKE:-}" > "$REPO/build/.extra"

docker info >/dev/null 2>&1 || { open -a OrbStack; for i in $(seq 1 30); do docker info >/dev/null 2>&1 && break; sleep 2; done; }

docker run --rm -e EXTRA_CMAKE="${EXTRA_CMAKE:-}" -v "$WS":/ws -v "$REPO":/repo -w /ws zmkfirmware/zmk-build-arm:3.5 \
  bash -c 'west zephyr-export >/dev/null 2>&1; exec west build -s zmk/app -d /repo/build/kb40h -b nice_nano_v2 -p auto \
    -S zmk-usb-logging -S studio-rpc-usb-uart -- \
    -DSHIELD=kb40h -DZMK_CONFIG=/repo/config -DZMK_EXTRA_MODULES=/repo $EXTRA_CMAKE'

test -f "$REPO/build/kb40h/zephyr/zmk.uf2" && echo "OK: $REPO/build/kb40h/zephyr/zmk.uf2"
