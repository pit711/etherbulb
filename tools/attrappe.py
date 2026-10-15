"""Attrappe der Lampen-API zum Testen der Weboberfläche am Mac.
   python3 tools/attrappe.py [port]  → http://localhost:8790/"""
import json, math, random, sys, time, pathlib, os
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
www = pathlib.Path(__file__).parent.parent / "firmware/main/www"
K = {"ssid": "HomeNetwork", "pass": "********", "name": "etherbulb", "betrieb": 1, "wlan_warte_s": 120, "leerlauf_s": 180,
     "fenster_min": 10, "fenster_s": 45, "misch_methode": 1, "hell": 80, "abkling_ms": 800, "grundlicht": 0,
     "grund_nach_ms": 3000, "mischen": 0, "ausgabe": 0, "verst": 45, "spiegeln": True, "erkennung_db": 10,
     "regeln": [
        {"an": True, "name": "Bluetooth", "art": "bt", "von": 2400, "bis": 2484, "farbe": "#1e5bff", "schwelle": 12, "spanne": 30, "dauer": 0, "hell": 100, "quelle": "ble"},
        {"an": True, "name": "Wi-Fi", "art": "wlan", "von": 2400, "bis": 2484, "farbe": "#00e070", "schwelle": 12, "spanne": 30, "dauer": 0, "hell": 100, "quelle": "wifi24"},
        {"an": False, "name": "Zigbee / Thread", "art": "zigbee", "von": 2400, "bis": 2484, "farbe": "#ffb000", "schwelle": 12, "spanne": 30, "dauer": 0, "hell": 100, "quelle": "zigbee"}]}
t0 = time.time()
class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def senden(self, code, body, typ="application/json"):
        b = body.encode() if isinstance(body, str) else body
        self.send_response(code); self.send_header("Content-Type", typ); self.send_header("Content-Length", len(b)); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        p = self.path.split("?")[0]
        if p == "/":
            b = (www / "index.html").read_bytes()
            if "pruef" in self.path:   # Überlauf messen (für Tests)
                b = b.replace(b"</body>", b"""<script>setTimeout(()=>{const W=document.documentElement.clientWidth,r=[];for(const e of document.querySelectorAll('body *')){const b=e.getBoundingClientRect();if(b.right>W+1&&b.width>0)r.push([Math.round(b.right),e.tagName+'.'+e.className+'#'+e.id])}r.sort((a,b)=>b[0]-a[0]);const p=document.createElement('pre');p.id='pruef';p.textContent='W='+W+' scroll='+document.documentElement.scrollWidth+'\\n'+r.slice(0,25).map(x=>x.join(' ')).join('\\n');document.body.prepend(p)},2500)</script></body>""")
            return self.senden(200, b, "text/html; charset=utf-8")
        if p == "/handy":
            q = self.path.split("?",1)[1] if "?" in self.path else ""
            return self.senden(200, f'<body style="margin:0;background:#fbf6ee"><iframe src="/?{q}" style="width:390px;height:2400px;border:0"></iframe>', "text/html")
        if p == "/api/konfig": return self.senden(200, json.dumps(K))
        if p == "/api/status":
            t = time.time() - t0
            return self.senden(200, json.dumps({"zustand": "misch", "netz": "einrichten", "ip": "192.168.1.42", "rssi": -51, "ap": False, "ap_name": "Etherbulb-F164",
                "lauschen_in_s": 0, "probe_rest_s": 0, "misch_ok": True, "aufnahmen_s": 25, "analyse_us": 17000, "fft_us": 8300, "aufnahme_us": 204,
                "aufnahmen": int(t * 25), "fehler": 0, "kalibrierungen": 1, "verst_max": 79, "plan": [2429, 2483],
                "led": [0, .35 + .3 * math.sin(t), .5, 0], "fw": "1", "gebaut": "Oct 15 2026 00:10:00", "slot": "app0", "lock": os.environ.get("LOCK","1") != "0", "board": "BTF SP530E" if os.environ.get("LOCK")=="0" else "Athom E27 12W", "heap": 48000, "heap_min": 39000, "laufzeit_s": int(t), "schalten": 0}))
        if p == "/api/lauschbild":
            sp = []
            for m in range(2402, 2511):
                s = random.random() * 4
                if 2418 <= m <= 2436 and random.random() < .5: s = 25 + random.random() * 15
                if m in (2402, 2426, 2480) and random.random() < .3: s = 20 + random.random() * 14
                if 2404 <= m <= 2407 and random.random() < .4: s = 15 + random.random() * 5
                sp.append([m, round(s, 1), int(s * 10)])
            funde = [{"art": "wlan", "mhz": 2427.1, "breite": 14.3, "snr": 43.5, "anzahl": 7, "vor_ms": 100},
                     {"art": "bt", "mhz": 2426.0, "breite": 1.0, "snr": 33.5, "anzahl": 3, "vor_ms": 300},
                     {"art": "bt", "mhz": 2402.0, "breite": 0.9, "snr": 29.0, "anzahl": 2, "vor_ms": 900},
                     {"art": "sonst", "mhz": 2406.3, "breite": 3.2, "snr": 19.0, "anzahl": 4, "vor_ms": 200}]
            return self.senden(200, json.dumps({"dauer_ms": 1200, "aufnahmen": 30, "lo": 1840, "spektrum": sp, "funde": funde,
                "stoertoene": [[2448.06, 6.5], [2479.88, 8.0]], "regeln": [random.random() * .8, random.random() * .5, 0][:len(K["regeln"])] + [0] * max(0, len(K["regeln"]) - 3)}))
        if p == "/api/wlans": return self.senden(200, json.dumps([{"ssid": "HomeNetwork", "rssi": -51, "kanal": 4}, {"ssid": "Neighbour", "rssi": -80, "kanal": 11}]))
        if p == "/api/log": return self.senden(200, "0.120 Etherbulb (mock)\n", "text/plain; charset=utf-8")
        self.senden(404, "{}")
    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0); b = self.rfile.read(n) if n else b""
        p = self.path.split("?")[0]
        if p == "/api/konfig":
            neu = json.loads(b); 
            for k, v in neu.items():
                if k == "pass" and v == "********": continue
                K[k] = v
            return self.senden(200, '{"ok":true}')
        self.senden(200, '{"ok":true}')
port = int(sys.argv[1]) if len(sys.argv) > 1 else 8790
print(f"Attrappe: http://localhost:{port}/"); ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()
