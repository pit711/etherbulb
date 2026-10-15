// Einstellungen der Lampe (NVS, als JSON gespeichert — dasselbe JSON liefert
// und nimmt die Weboberfläche: GET/POST /api/konfig).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define REGELN_MAX 8

// Sorte einer Regel: worauf reagiert sie?
enum {
    R_BT = 0,       // Bluetooth (schmal, 1-MHz-Raster)
    R_WLAN,         // WLAN (breit, Kanalraster)
    R_ZIGBEE,       // Zigbee / Thread / Matter
    R_ANALOG,       // analoges FM-Video (FPV 2,4 GHz, Funkkamera)
    R_BEREICH,      // irgendein Signal im Bereich von..bis (Mobilfunk, Fernsteuerung, Mikrowelle …)
    R_ALLES,        // jedes Signal, egal wo
    R_ANZ
};
extern const char *const REGEL_ART_NAME[R_ANZ];

typedef struct {
    bool    an;
    char    name[40];
    uint8_t art;
    float   von, bis;        // MHz
    uint8_t r, g, b;         // Farbe
    float   schwelle;        // dB über Rauschen, ab dem die Regel anspricht
    float   spanne;          // dB von „gerade erkannt“ bis „volle Helligkeit“
    float   dauer;           // 0..1: Anteil der Zeit, den das Signal mindestens da sein muss (0 = auch kurze Pakete)
    uint8_t hell;            // Leuchtkraft dieser Regel in % (Matrix-Regler)
    uint8_t kanal;           // Kanalmodus (SP530E): Ausgang 1..5, 0 = keiner
    char    quelle[48];      // aus welcher Vorlage (nur für die Oberfläche)
} regel_t;

enum { BETRIEB_WECHSEL = 0, BETRIEB_MISCH = 1, BETRIEB_NUR_LAUSCHEN = 2 };

typedef struct {
    // WLAN
    char     ssid[33];
    char     pass[65];
    char     name[24];          // Gerätename (mDNS: <name>.local)
    // Ablauf
    uint8_t  betrieb;           // wechsel / misch (experimentell) / nur lauschen
    uint16_t wlan_warte_s;      // nach dem Einschalten so lange im WLAN, bevor gelauscht wird (0 = gar nicht ins WLAN)
    uint16_t leerlauf_s;        // im WLAN ohne Seitenzugriff so lange → lauschen
    uint16_t fenster_min;       // beim Lauschen alle n Minuten kurz ins WLAN (0 = nie)
    uint16_t fenster_s;         // so lange bleibt das Fenster offen
    uint8_t  misch_methode;     // 1 = PHY-Bus zurückschreiben, 2 = PHY neu wecken
    // Licht
    uint8_t  hell;              // max. Helligkeit in %
    uint16_t abkling_ms;        // wie schnell die Farbe nach einem Signal abklingt
    uint8_t  grundlicht;        // Warmweiß in %, wenn länger nichts erkannt wird (0 = aus)
    uint16_t grund_nach_ms;     // so lange ruhig, dann Grundlicht
    uint8_t  mischen;           // 0 = Farben mischen, 1 = stärkste Regel gewinnt
    uint8_t  ausgabe;           // 0 = Farbe mischen (RGB), 1 = ein Streifen je Regel (nur Geräte ohne Sperre)
    // Empfänger
    int8_t   verst;             // -1 = Automatik (AGC), sonst feste Stufe
    bool     spiegeln;          // I/Q vertauschen
    float    erkennung_db;      // Kernschwelle der Analyse
    // Regeln
    uint8_t  n_regeln;
    regel_t  regel[REGELN_MAX];
} konfig_t;

void        konfig_vorgabe(konfig_t *k);
bool        konfig_laden(konfig_t *k);           // false → Vorgaben
bool        konfig_speichern(const konfig_t *k);
// JSON ↔ Struktur. konfig_aus_json übernimmt nur vorhandene Felder in *k.
// mit_geheim: Passwort mit ausgeben (nur zum Speichern, nie an die Seite).
char       *konfig_als_json(const konfig_t *k, bool mit_geheim);   // free() nach Gebrauch
bool        konfig_aus_json(konfig_t *k, const char *json, char *fehler, size_t fehler_cap);

// Laufende Einstellungen (gesperrt geteilt zwischen Web und Lauschschleife).
void        konfig_holen(konfig_t *aus);
void        konfig_setzen(const konfig_t *ein);   // speichert nicht
uint32_t    konfig_stand(void);                   // zählt bei jeder Änderung hoch
