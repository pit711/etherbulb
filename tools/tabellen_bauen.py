"""Baut die Vorlagen der Weboberfläche aus den ESPsoup-Daten (tools/espsoup-daten/).
   python3 tools/tabellen_bauen.py  → firmware/main/www/tabellen.json
Nur was der C3 empfangen kann (1842–2730 MHz; unter 2130 MHz ungeprüft)."""
import json, subprocess, pathlib
hier = pathlib.Path(__file__).parent
daten = hier / "espsoup-daten"
LO, HI, SICHER = 1842, 2730, 2130

sig = json.loads(subprocess.check_output(["node", str(hier / "sigcat_export.mjs")]))
# ESPsoup-Signaltyp → Regelart der Lampe
ART = {"ble": "bt", "airtag": "bt", "rid": "bt", "btclassic": "bt",
       "wifi24": "wlan", "espnow": "wlan", "zigbee": "zigbee", "thread": "zigbee",
       "camera": "analog"}
FARBE = {"bt": "#1e5bff", "wlan": "#00e070", "zigbee": "#ffb000", "analog": "#ff2bd6", "bereich": "#ff5a1f"}
GRUPPE = {"bluetooth": "Bluetooth", "wifi": "Wi-Fi", "smarthome": "Smart home", "rc": "Remote control",
          "video": "Video", "drones": "Drones", "cameras": "Cameras", "kitchen": "Kitchen", "radar": "Radar",
          "solar": "Solar & radio modules", "fitness": "Fitness", "mobile": "Mobile", "phones": "Mobile"}
EMOJI_ERSATZ = {}
vorlagen = []
for x in sig:
    if x.get("rx") is False: continue
    for lo, hi in x.get("r") or []:
        if hi < LO or lo > HI: continue
        if x["id"] in ("lte", "nr", "phone_ul"): continue      # kommt aus der Mobilfunkliste
        art = ART.get(x["id"], "bereich")
        lo2, hi2 = max(lo, LO), min(hi, HI)
        if lo2 == hi2: lo2, hi2 = lo2 - 1, hi2 + 1
        vorlagen.append({"id": x["id"], "e": x.get("e", ""), "name": x["n"]["en"],
                         "gruppe": GRUPPE.get(x.get("ing"), "Other"), "art": art, "von": lo2, "bis": hi2,
                         "farbe": FARBE[art], "wie": (x.get("how") or {}).get("en", "")})
        break
# BLE-Werbekanäle einzeln
for k, f in ((37, 2402), (38, 2426), (39, 2480)):
    vorlagen.append({"id": f"ble{k}", "e": "📡", "name": f"BLE advertising channel {k} ({f} MHz)", "gruppe": "Bluetooth",
                     "art": "bt", "von": f - 1, "bis": f + 1, "farbe": FARBE["bt"], "wie": "Bluetooth LE advertising on exactly one channel"})
# WLAN-Kanäle 1–13
wlan = [{"kanal": c, "mhz": 2407 + 5 * c} for c in range(1, 14)]
# FPV / analoge Videosender aus tv.js (nur 2,4 GHz empfangbar)
fpv = [{"band": "2.4 GHz AV", "kanal": f"AV{i+1}", "mhz": m} for i, m in enumerate([2414, 2432, 2450, 2468])]
nicht = [{"name": "Raceband / Fatshark / Boscam (5.8 GHz)", "grund": "only the ESP32-C5 has a 5 GHz radio"},
         {"name": "1.2/1.3 GHz FPV", "grund": "below the tuning range"}]

mob = json.load(open(daten / "mobile_bands_eu.json"))
baender = {}
for k, b in mob["bands"].items():
    for seite in ("ul", "dl"):
        r = b.get(seite)
        if r and r[1] >= LO and r[0] <= HI:
            baender[k] = {"name": b["name"], "duplex": b["duplex"], "ul": b.get("ul"), "dl": b.get("dl")}
betreiber, zut = {}, []
for a in mob["assignments"]:
    if a["band"] not in baender: continue
    op = mob["operators"][a["op"]]
    def teil(r):
        if not r: return None
        if r[1] < LO or r[0] > HI: return None
        return [r[0], r[1]]
    ul, dl = teil(a.get("ul")), teil(a.get("dl"))
    if not ul and not dl: continue
    betreiber[a["op"]] = [op["name"], op.get("color") or "#667", op["country"]]
    zut.append([a["op"], a["band"], ul, dl, a.get("tech") or ""])
laender = sorted({v[2] for v in betreiber.values()})
aus = {"empfang": {"lo": LO, "hi": HI, "sicher": SICHER}, "vorlagen": vorlagen, "wlan": wlan, "fpv": fpv,
       "nicht": nicht, "mobil": {"stand": mob.get("generated"), "baender": baender, "betreiber": betreiber,
                                 "zuteilungen": zut, "laender": laender}}
ziel = hier.parent / "firmware/main/www/tabellen.json"
ziel.write_text(json.dumps(aus, ensure_ascii=False, separators=(",", ":")))
print(f"{len(vorlagen)} Vorlagen, {len(zut)} Mobilfunkblöcke in {len(laender)} Ländern, {len(baender)} Bänder → {ziel} ({ziel.stat().st_size} B)")
