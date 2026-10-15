#!/bin/bash
# Baut die Firmware und spielt sie optional per WLAN auf eine Lampe.
#   tools/bauen.sh              nur bauen
#   tools/bauen.sh 192.168.1.42    bauen + aufspielen (/api/ota) + auf Neustart warten
set -euo pipefail
cd "$(dirname "$0")/../firmware"
PY312="${ETHERBULB_PY312:-}"; if [ -z "$PY312" ]; then P=$(command -v python3.12 || echo "$HOME/.local/bin/python3.12"); PY312=$(mktemp -d); ln -s "$P" "$PY312/python3"; ln -s "$P" "$PY312/python"; fi; export PATH="$PY312:$PATH"   # ESP-IDF braucht Python 3.12
export IDF_PATH="${IDF_PATH_SDR:-$HOME/esp/esp-idf-sdr}"   # ESP-IDF auf dem von ESP-SDR festgelegten Stand
. "$IDF_PATH/export.sh" >/dev/null 2>&1
python3 ../tools/seite_bauen.py >/dev/null
touch main/web.c                                             # Bauzeit in der Statusseite aktuell halten
idf.py build 2>&1 | grep -E "error:|warning:|undefined reference|binary size" | grep -v "error codes" || true
test -f build/etherbulb.bin
[ $# -ge 1 ] || exit 0
IP=$1
vorher=$(curl -s -m 3 "http://$IP/api/status" | grep -o '"gebaut":"[^"]*"' || true)
echo "Lampe $IP: $vorher → lade hoch …"
curl -s -m 180 -X POST --data-binary @build/etherbulb.bin "http://$IP/api/ota${2:+?$2}"; echo
for i in $(seq 1 40); do
  sleep 2
  jetzt=$(curl -s -m 2 "http://$IP/api/status" | grep -o '"gebaut":"[^"]*"' || true)
  if [ -n "$jetzt" ] && [ "$jetzt" != "$vorher" ]; then echo "läuft: $jetzt"; exit 0; fi
done
echo "WARNUNG: Lampe meldet nach 80 s keinen neuen Stand"; exit 1
