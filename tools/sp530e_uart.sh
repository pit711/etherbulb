#!/bin/bash
# SP530E per UART: Werksfirmware sichern, Etherbulb flashen, Startlog mithören.
#   tools/sp530e_uart.sh sichern            → _sicherung/sp530e-werk-<datum>.bin (4 MB, roh)
#   tools/sp530e_uart.sh flashen <version>  → release/<version>/etherbulb-sp530e-usb.bin ab 0x0
#   tools/sp530e_uart.sh log                → UART-Konsole 115200 mithören (Strg-C beendet)
# Voraussetzung: USB-Seriell-Adapter (3,3 V) an GND/TX/RX, für sichern/flashen GPIO 9 beim
# Einschalten auf GND (Download-Modus). PORT per Umgebungsvariable überschreibbar.
set -euo pipefail
cd "$(dirname "$0")/.."
PY312="${ETHERBULB_PY312:-}"; if [ -z "$PY312" ]; then P=$(command -v python3.12 || echo "$HOME/.local/bin/python3.12"); PY312=$(mktemp -d); ln -s "$P" "$PY312/python3"; ln -s "$P" "$PY312/python"; fi; export PATH="$PY312:$PATH"   # ESP-IDF braucht Python 3.12; export IDF_PATH="${IDF_PATH_SDR:-$HOME/esp/esp-idf-sdr}"; . "$IDF_PATH/export.sh" >/dev/null 2>&1
PORT="${PORT:-$(ls /dev/cu.usbserial-* /dev/ttyUSB* 2>/dev/null | head -1)}"; [ -n "$PORT" ] || { echo "Kein USB-Seriell-Adapter gefunden (PORT=… setzen)"; exit 2; }
ET="python -m esptool --chip esp32c3 --port $PORT --before default-reset --connect-attempts 5"
case "${1:-}" in
  sichern)
    $ET --baud 115200 --after no-reset chip-id | grep -E "Chip is|Flash|MAC|Crystal" || true
    python -m espefuse --chip esp32c3 --port $PORT summary 2>/dev/null | grep -E "SPI_BOOT_CRYPT_CNT|DIS_DOWNLOAD_MANUAL_ENCRYPT|SECURE_BOOT_EN|FLASH_CAP" || true
    mkdir -p _sicherung; AUS="_sicherung/sp530e-werk-$(date +%Y%m%d-%H%M).bin"
    $ET --baud 460800 --after no-reset read-flash 0 0x400000 "$AUS"
    echo "gesichert: $AUS ($(stat -f %z "$AUS") Byte, sha256 $(shasum -a 256 "$AUS" | cut -c1-16)…)";;
  flashen)
    V="${2:?Version}"; IMG="release/$V/etherbulb-sp530e-usb.bin"; test -f "$IMG"
    CNT=$(python -m espefuse --chip esp32c3 --port $PORT summary 2>/dev/null | grep -oE "SPI_BOOT_CRYPT_CNT[^\n]*= *[0-9a-fx]+" | grep -oE "[0-9a-fx]+$" || echo "?")
    echo "SPI_BOOT_CRYPT_CNT = $CNT"
    ENC=""; case "$CNT" in 0|0x0|"") ENC="";; "?") echo "Verschlüsselung unklar — Abbruch"; exit 1;; *) ENC="--encrypt";; esac
    echo "flashe $IMG ab 0x0 ${ENC:+(verschlüsselt)}"
    $ET --baud 460800 --after hard-reset write-flash $ENC --flash-mode dio --flash-freq 80m --flash-size 4MB 0x0 "$IMG";;
  log)
    python - "$PORT" <<'PY'
import serial, sys, time
s = serial.Serial(sys.argv[1], 115200, timeout=0.3)
try:
    while True:
        d = s.read(4096)
        if d: sys.stdout.write(d.decode("utf-8", "replace")); sys.stdout.flush()
except KeyboardInterrupt: pass
PY
    ;;
  *) echo "sichern | flashen <version> | log"; exit 2;;
esac
