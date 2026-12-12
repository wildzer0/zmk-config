#!/bin/bash
# Compila, mette la scheda in bootloader (tocco 1200 baud), copia l'UF2, legge il registro.
set -e
REPO="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO"

"$REPO/scripts/build.sh"

if [ ! -d /Volumes/NICENANO ]; then
  for p in /dev/cu.usbmodem*; do
    [ -e "$p" ] && stty -f "$p" 1200 2>/dev/null || true
  done
fi

echo "Aspetto /Volumes/NICENANO (max 60 s)..."
for i in $(seq 1 60); do
  [ -d /Volumes/NICENANO ] && break
  sleep 1
done
if [ ! -d /Volumes/NICENANO ]; then
  echo "Premi i due tasti d'angolo in alto, oppure doppio tocco su RST"
  for i in $(seq 1 120); do [ -d /Volumes/NICENANO ] && break; sleep 1; done
  [ -d /Volumes/NICENANO ] || { echo "NICENANO non compare."; exit 1; }
fi

cp -X build/kb40h/zephyr/zmk.uf2 /Volumes/NICENANO/ 2>/dev/null || true
echo "Flash inviato."
sleep 2
exec "$REPO/scripts/log.sh" "${1:-20}"
