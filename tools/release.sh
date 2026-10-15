#!/bin/bash
# Auslieferungsbau: OHNE geheim.h (keine WLAN-Zugangsdaten), je Gerät ein Abbild.
# Prüft danach jedes Abbild auf die Zeichenketten aus geheim.h und bricht bei
# einem Fund ab. Ausgabe: release/<version>/etherbulb-<brett>.bin + manifest.json
#   tools/release.sh 0.1.0
set -euo pipefail
cd "$(dirname "$0")/../firmware"
VERSION="${1:?Version angeben, z. B. 0.1.0}"
PY312="${ETHERBULB_PY312:-}"; if [ -z "$PY312" ]; then P=$(command -v python3.12 || echo "$HOME/.local/bin/python3.12"); PY312=$(mktemp -d); ln -s "$P" "$PY312/python3"; ln -s "$P" "$PY312/python"; fi; export PATH="$PY312:$PATH"   # ESP-IDF braucht Python 3.12
export IDF_PATH="${IDF_PATH_SDR:-$HOME/esp/esp-idf-sdr}"
. "$IDF_PATH/export.sh" >/dev/null 2>&1
python3 ../tools/seite_bauen.py >/dev/null
AUS="../release/$VERSION"; mkdir -p "$AUS"
# Geheimnisse, die NICHT im Abbild sein dürfen (aus geheim.h, falls vorhanden)
GEHEIM=()
if [ -f main/geheim.h ]; then
  while IFS= read -r w; do [ -n "$w" ] && GEHEIM+=("$w"); done < <(grep -oE '"[^"]+"' main/geheim.h | tr -d '"')
fi
MANI="["
for BRETT in athom-e27 sp530e; do
  B="build-rel-$BRETT"
  DEF="sdkconfig.defaults"; [ -f "sdkconfig.$BRETT.defaults" ] && DEF="sdkconfig.defaults;sdkconfig.$BRETT.defaults"
  rm -f "sdkconfig.rel-$BRETT"
  idf.py -B "$B" -D BRETT="$BRETT" -D AUSLIEFERUNG=1 -D SDKCONFIG="sdkconfig.rel-$BRETT" -D SDKCONFIG_DEFAULTS="$DEF" set-target esp32c3 >/dev/null 2>&1 || true
  idf.py -B "$B" -D BRETT="$BRETT" -D AUSLIEFERUNG=1 -D SDKCONFIG="sdkconfig.rel-$BRETT" -D SDKCONFIG_DEFAULTS="$DEF" \
    -D PROJECT_VER="$VERSION" build 2>&1 | grep -E "error:|binary size" | grep -v "error codes" || true
  test -f "$B/etherbulb.bin"
  for w in "${GEHEIM[@]}"; do
    if grep -qaF -- "$w" "$B/etherbulb.bin"; then echo "ABBRUCH: Geheimnis aus geheim.h im Abbild $BRETT gefunden"; exit 1; fi
  done
  cp "$B/etherbulb.bin" "$AUS/etherbulb-$BRETT.bin"
  # USB-Weg (Web-Flasher): Bootloader, Tabelle, otadata + ein zusammengefügtes Abbild ab 0x0
  mkdir -p "$AUS/usb-$BRETT"
  cp "$B/bootloader/bootloader.bin" "$B/partition_table/partition-table.bin" "$B/ota_data_initial.bin" "$AUS/usb-$BRETT/"
  python -m esptool --chip esp32c3 merge-bin -o "$AUS/etherbulb-$BRETT-usb.bin" --flash-mode dio --flash-freq 80m --flash-size 4MB \
    0x0 "$B/bootloader/bootloader.bin" 0x8000 "$B/partition_table/partition-table.bin" 0xe000 "$B/ota_data_initial.bin" 0x10000 "$B/etherbulb.bin" >/dev/null
  for w in "${GEHEIM[@]}"; do grep -qaF -- "$w" "$AUS/etherbulb-$BRETT-usb.bin" && { echo "ABBRUCH: Geheimnis im USB-Abbild $BRETT"; exit 1; }; done
  SHA=$(shasum -a 256 "$AUS/etherbulb-$BRETT.bin" | cut -d' ' -f1); GR=$(stat -f %z "$AUS/etherbulb-$BRETT.bin")
  SHAU=$(shasum -a 256 "$AUS/etherbulb-$BRETT-usb.bin" | cut -d' ' -f1); GRU=$(stat -f %z "$AUS/etherbulb-$BRETT-usb.bin")
  MANI="$MANI{\"version\":\"$VERSION\",\"board\":\"$BRETT\",\"file\":\"etherbulb-$BRETT.bin\",\"sha256\":\"$SHA\",\"size\":$GR,\"chip\":\"esp32c3\",\"project\":\"etherbulb\",\"usb\":{\"file\":\"etherbulb-$BRETT-usb.bin\",\"sha256\":\"$SHAU\",\"size\":$GRU,\"offset\":0,\"flash_size\":\"4MB\",\"parts\":[[0,\"usb-$BRETT/bootloader.bin\"],[32768,\"usb-$BRETT/partition-table.bin\"],[57344,\"usb-$BRETT/ota_data_initial.bin\"],[65536,\"etherbulb-$BRETT.bin\"]]}},"
  echo "$BRETT: $GR Byte, sha256 $SHA, keine Geheimnisse"
done
echo "${MANI%,}]" > "$AUS/manifest.json"
echo "Fertig: $AUS"
