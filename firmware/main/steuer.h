// Verbindung Weboberfläche ↔ Ablaufsteuerung (main.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *zustand;      // "einrichten" | "lauschen" | "fenster" | "probe" | "rettung" | "misch"
    uint32_t    lauschen_in_s;// Einrichten: so viele Sekunden bis zum Lauschen (0 = nie)
    uint32_t    probe_rest_s;
    uint32_t    aufnahmen_s;  // Schnappschüsse je Sekunde (gemessen)
    uint32_t    analyse_us;
    uint32_t    fft_us;
    uint32_t    aufnahme_us;
    uint32_t    plan_n;
    uint32_t    plan[6];
    bool        misch_ok;     // Mischbetrieb lief schon mindestens 2 min stabil
    uint32_t    neustarts_schnell;   // Schaltzähler beim Start
} steuer_zustand_t;

void steuer_zugriff(void);                 // jeder Seitenaufruf: Leerlaufzeit neu
void steuer_pause(bool an);                // SDR anhalten (Update im Mischbetrieb)
void steuer_lauschen(void);                // „Jetzt lauschen“
void steuer_probe(unsigned sekunden, unsigned mhz, unsigned fang);  // Probelauf, danach zurück ins WLAN
// mhz: feste Mitte (0 = Plan); fang: anhalten, sobald eine Aufnahme so viele aktive Abschnitte hat (0 = nie)
void steuer_vorschau(float r, float g, float b, float weiss, unsigned ms);
void steuer_konfig_neu(void);              // Einstellungen geändert
void steuer_zustand(steuer_zustand_t *z);
