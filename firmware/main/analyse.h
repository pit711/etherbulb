// Signalanalyse eines I/Q-Schnappschusses (reines C, läuft auch am Mac:
// tests/analyse_test.c).
//
// Ein Schnappschuss sind bis zu 16380 Proben bei 80 MS/s (205 µs). Er wird
// in Abschnitte zu 256 Proben (3,2 µs) zerlegt; jeder Abschnitt bekommt ein
// Spektrum mit 312,5 kHz Auflösung. In jedem Spektrum werden zusammen-
// hängende Bereiche über dem Rauschboden gesucht und nach Breite und Lage
// eingeordnet:
//   WLAN    breit (≥ 8 MHz), Mitte auf dem WLAN-Kanalraster (2412 + 5·n)
//   Zigbee  1,5–3,8 MHz breit, Mitte auf 2405 + 5·k (auch Thread/Matter)
//   BT      schmal (≤ 2,6 MHz), Mitte auf dem 1-MHz-Raster 2402..2480
//   analog  viele schmale Spitzen, die innerhalb ±6 MHz wandern (FM-Video:
//           FPV, Funkkameras, Babyfone) — im 3,2-µs-Abschnitt ist FM ein Ton
//   sonst   alles andere (Mikrowelle, Fernsteuerungen, Unbekanntes)
// Die Breite wird 12 dB unter der Spitze gemessen, damit starke Signale
// nicht durch Leckeffekte breiter wirken.
// Das ist eine Schätzung aus der Form, keine Dekodierung.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define AN_N        256           // Punkte je Abschnitt
#define AN_BIN_MHZ  0.3125f       // 80 MHz / 256
#define AN_RAND     40            // Randbins (Filterflanke) werden ignoriert: nutzbar ±27,5 MHz
#define AN_NUTZ_MHZ 27.5f
#define AN_DC       2             // ±2 Bins um die Mitte (Rest-Gleichanteil)
#define AN_FUNDE_MAX 24
#define AN_FENSTER_MAX 8

enum { ART_SONST = 0, ART_BT = 1, ART_WLAN = 2, ART_ZIGBEE = 3, ART_ANALOG = 4, ART_ANZ };
extern const char *const ART_NAME[ART_ANZ];

typedef struct {
    float   mhz;        // Mitte (leistungsgewichtet)
    float   breite;     // MHz
    float   snr;        // dB über Rauschboden (Spitze)
    uint8_t art;
    uint8_t abschnitte; // in wie vielen 3,2-µs-Abschnitten gesehen
} an_fund_t;

typedef struct { float von, bis; } an_fenster_t;   // MHz

typedef struct {
    unsigned mitte_mhz;
    unsigned abschnitte;           // ausgewertet
    unsigned aktiv;                // Abschnitte mit irgendeinem Fund
    float    boden2;               // Rauschboden (0,5-dB-Einheiten, willkürliche Skala)
    bool     boden_neu;            // erster Schnappschuss bei dieser Mitte: nur Boden gelernt
    // je Bin, frequenzsortiert (Index 128 = Mitte): höchster SNR in 0,5 dB,
    // und in wie vielen Abschnitten das Bin zu einem Fund gehörte
    uint8_t  max_snr2[AN_N];
    uint8_t  belegt[AN_N];
    unsigned n_funde;
    an_fund_t funde[AN_FUNDE_MAX];
    // Fenster (vom Aufrufer): in wie vielen Abschnitten lag dort ein Fund,
    // und der höchste SNR darin
    unsigned n_fenster;
    uint16_t fenster_abschnitte[AN_FENSTER_MAX];
    float    fenster_snr[AN_FENSTER_MAX];
} an_ergebnis_t;

typedef struct {
    unsigned schritt;    // nur jeden n-ten Abschnitt auswerten (1 = alle, 2 = Standard)
    float schwelle_db;   // Kernschwelle für einen Fund (Standard 10 dB)
    bool  spiegeln;      // I/Q vertauscht (Frequenzachse gespiegelt)
    float bild_db;       // Spiegelbild-Unterdrückung: Funde, deren Spiegel um so viel stärker ist, fallen weg
} an_einstellung_t;

void an_init(void);
void an_einstellen(const an_einstellung_t *e);

// Wertet n Worte (Format siehe sdr.h) bei der Mitte mitte_mhz aus.
// fenster: optionale Frequenzfenster, deren Belegung gezählt wird.
void an_schnappschuss(const uint32_t *worte, unsigned n, unsigned mitte_mhz,
                      const an_fenster_t *fenster, unsigned n_fenster,
                      an_ergebnis_t *e);

static inline float an_bin_mhz(unsigned mitte, int idx) { return (float)mitte + (idx - AN_N / 2) * AN_BIN_MHZ; }

// Laufzeitmessung für die Statusseite
uint32_t an_letzte_dauer_us(void);
uint32_t an_letzte_fft_us(void);     // davon FFT
// Gelernte Störtöne (für die Oberfläche): schreibt bis zu max Einträge
// (Frequenz in MHz, Pegel in dB) über alle Mitten; liefert die Anzahl.
unsigned an_stoertoene(float *mhz, float *db, unsigned max);
