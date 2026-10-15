// WLAN: Einrichten (Heimnetz, notfalls eigenes Netz), Lauschen (Funkteil
// gehört dem SDR, kein WLAN), Rettung (nur eigenes Netz, Update-Seite).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "konfig.h"

#define NETZ_AP_PASS "etherbulb"       // Passwort des eigenen Netzes (Einrichten und Rettung)

void netz_init(const char *name);
// Vom WLAN-Treiber gespeicherte Zugangsdaten (NVS „nvs.net80211“, z. B. von
// ESPHome/Tasmota hinterlassen). Nur direkt nach netz_init aufrufen.
bool netz_gespeichertes_wlan(char *ssid, size_t ssid_cap, char *pass, size_t pass_cap);
// Heimnetz verbinden; klappt es nicht binnen 20 s, zusätzlich eigenes Netz.
void netz_einrichten(const konfig_t *k);
// Nur eigenes Netz „Etherbulb-Rescue-XXXX“ (nach 7× Schalten).
void netz_rettung(void);
// Funkteil an das SDR übergeben (WLAN aus, NULL-Modus wie ESP-SDR).
void netz_lauschen(void);

bool        netz_verbunden(void);       // Heimnetz mit IP
bool        netz_ap_an(void);           // eigenes Netz aktiv
const char *netz_ap_name(void);
void        netz_ip(char *aus, size_t cap);
int         netz_rssi(void);
unsigned    netz_kanal_mhz(void);       // Kanal des Heimnetzes (für den Mischbetrieb)
int         netz_scan_json(char *aus, size_t cap);
const char *netz_modus_name(void);
// Uhrzeit (UTC), true wenn per NTP gestellt; quelle = Server.
#include <time.h>
bool        netz_zeit(time_t *t, const char **quelle);      // "aus" | "einrichten" | "lauschen" | "rettung"
// Prüft im Einrichten periodisch, ob das eigene Netz zugeschaltet werden muss.
void        netz_pflege(void);
