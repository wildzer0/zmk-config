#!/bin/bash
# Salva il registro USB in logs/last.log per N secondi (default 20).
# Con due porte (registro + Studio) prende quella che emette testo.
SECS="${1:-20}"
REPO="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$REPO/logs"
OUT="$REPO/logs/last.log"

echo "Aspetto la porta USB..."
for i in $(seq 1 60); do
  ports=(/dev/cu.usbmodem*)
  [ -e "${ports[0]}" ] && break
  sleep 1
done
[ -e "${ports[0]}" ] || { echo "Nessuna porta /dev/cu.usbmodem*"; exit 1; }
sleep 1
ports=(/dev/cu.usbmodem*)

: > "$OUT"
pids=()
for p in "${ports[@]}"; do
  stty -f "$p" 115200 raw -echo 2>/dev/null   # MAI 1200: riavvia nel bootloader
  ( cat "$p" 2>/dev/null | tee -a "$OUT" ) &
  pids+=($!)
done
echo "Registro da ${ports[*]} per $SECS s -> $OUT"
sleep "$SECS"
for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done
pkill -f "cat /dev/cu.usbmodem" 2>/dev/null
wait 2>/dev/null

echo "--- righe utili ---"
grep -aiE "err|wrn|ssd|i2c|display|lv" "$OUT" | tail -40
echo "--- ($(wc -l < "$OUT") righe totali in $OUT) ---"
