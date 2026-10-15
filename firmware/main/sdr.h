// I/Q-Schnappschüsse mit dem WLAN-Funkteil des ESP32-C3.
// Abgeleitet aus ESPARGOS ESP-SDR (main/targets/esp32c3/receiver.c),
// GPL-3.0-or-later. Siehe NOTICE.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SDR_RATE_HZ     80000000u   // C3: nur 80 MS/s
#define SDR_MAX_WORTE   16380u      // 204,75 µs am Stück
#define SDR_CAL_MHZ     2442u       // DC-Kalibrierung in Bandmitte

// Ein Wort: Bit 0..9 = I, Bit 10..19 = Q (je 10 Bit Zweierkomplement),
// Bit 20..26 = Verstärkungsstufe der AGC zum Zeitpunkt der Probe.
static inline int sdr_i(uint32_t w) { return (int32_t)(w << 22) >> 22; }
static inline int sdr_q(uint32_t w) { return (int32_t)(w << 12) >> 22; }

// Verstärkung: -1 = Hardware-AGC, sonst feste Stufe 0..sdr_verst_max().
void     sdr_verstaerkung(int stufe);
unsigned sdr_verst_max(void);
// Analoges Tiefpass-Filter in MHz (14..62), 0 = weit offen.
void     sdr_bandbreite(unsigned mhz);

// Nimmt n Proben bei der Mittenfrequenz mhz auf. Die Daten liegen im
// reservierten RF-Speicher und gelten bis zur nächsten Aufnahme.
// Liefert false bei Zeitüberschreitung/unvollständiger Aufnahme.
bool sdr_aufnehmen(unsigned mhz, unsigned n, const uint32_t **worte, uint32_t *dauer_us);

// Nach einer Reihe von Aufnahmen das Funkteil wieder dem WLAN überlassen
// (nur im Mischbetrieb). methode: 1 = PHY-Bus zurückschreiben + Kanal,
// 2 = PHY aus/ein (wie Modem-Schlaf), 0 = nichts.
void sdr_zurueckgeben(int methode, unsigned wlan_mhz);
// Erzwingt bei der nächsten Aufnahme eine volle Vorbereitung.
void sdr_neu_vorbereiten(void);

typedef struct {
    uint32_t aufnahmen, fehler, vorbereitungen, kalibrierungen;
    uint32_t letzte_us;
    uint32_t kalibrier_us;     // Dauer der letzten DC-Kalibrierung
} sdr_statistik_t;
void sdr_statistik(sdr_statistik_t *s);

// Letzte Aufnahme (für /api/roh; gültig, solange nicht neu aufgenommen wird).
const uint32_t *sdr_letzte(unsigned *n, unsigned *mhz);
