// Prüft die Signalanalyse am Mac mit künstlichen Signalen im C3-Wortformat.
//   cc -O2 -I../firmware/main -o /tmp/analyse_test analyse_test.c ../firmware/main/analyse.c -lm && /tmp/analyse_test
#include "analyse.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N 16128          // 63 Abschnitte
#define FS 80e6

static double rausch_sigma = 6.0;   // LSB
static double gi[N], gq[N];

static double gauss(void)
{
    double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = (rand() + 1.0) / (RAND_MAX + 2.0);
    return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}

static void leeren(void)
{
    for (int j = 0; j < N; j++) { gi[j] = rausch_sigma * gauss() + 3; gq[j] = rausch_sigma * gauss() - 2; }
}

// GFSK-ähnlich: Ton mit ±dev Hub nach Zufallsbits, Bitrate br, von t0..t1 (Proben)
static void gfsk(double f_off, double amp, double br, double dev, int t0, int t1)
{
    double ph = 0; int bit = 1; double spb = FS / br; double next = t0 + spb;
    for (int j = t0; j < t1 && j < N; j++) {
        if (j >= next) { bit = rand() & 1; next += spb; }
        ph += 2 * M_PI * (f_off + (bit ? dev : -dev)) / FS;
        gi[j] += amp * cos(ph); gq[j] += amp * sin(ph);
    }
}

// OFDM-ähnlich: 52 Unterträger, 312,5 kHz Abstand, Zufallsphasen je 4-µs-Symbol
static void ofdm(double f_off, double amp, int t0, int t1)
{
    double ph[64];
    for (int j = t0; j < t1 && j < N; j++) {
        if ((j - t0) % 320 == 0) for (int k = 0; k < 64; k++) ph[k] = 2 * M_PI * rand() / RAND_MAX;
        double si = 0, sq = 0;
        for (int k = -26; k <= 26; k++) {
            if (!k) continue;
            double a = 2 * M_PI * (f_off + k * 312500.0) * j / FS + ph[k + 32];
            si += cos(a); sq += sin(a);
        }
        gi[j] += amp * si / 7.2; gq[j] += amp * sq / 7.2;
    }
}

// O-QPSK-ähnlich (Zigbee): Zufallschips 2 Mchip/s, Halbsinus-Formung → ~2 MHz breit
static void oqpsk(double f_off, double amp, int t0, int t1)
{
    double spc = FS / 1e6;   // I und Q je 1 Mchip/s, versetzt
    for (int j = t0; j < t1 && j < N; j++) {
        static int ci = 1, cq = 1;
        double t = (j - t0) / spc;
        if (fmod(t, 1.0) < 1.0 / spc) ci = (rand() & 1) ? 1 : -1;
        if (fmod(t + 0.5, 1.0) < 1.0 / spc) cq = (rand() & 1) ? 1 : -1;
        double si = ci * fabs(sin(M_PI * t)), sq = cq * fabs(sin(M_PI * (t + 0.5)));
        double a = 2 * M_PI * f_off * j / FS;
        gi[j] += amp * (si * cos(a) - sq * sin(a)); gq[j] += amp * (si * sin(a) + sq * cos(a));
    }
}

// Analoges FPV: FM mit Videosignal (Zeilen 64 µs, Sägezahn + Sync), Hub ±6 MHz, dauerhaft
static void fpv(double f_off, double amp)
{
    double ph = 0;
    for (int j = 0; j < N; j++) {
        double t = fmod(j / FS, 64e-6);
        double video = t < 4.7e-6 ? -0.3 : (t - 4.7e-6) / 59e-6;   // Sync + Rampe
        ph += 2 * M_PI * (f_off + video * 6e6) / FS;
        gi[j] += amp * cos(ph); gq[j] += amp * sin(ph);
    }
}

static uint32_t worte[N];
static void packen(void)
{
    for (int j = 0; j < N; j++) {
        int i = (int)lrint(gi[j]), q = (int)lrint(gq[j]);
        if (i > 511) i = 511; if (i < -512) i = -512;
        if (q > 511) q = 511; if (q < -512) q = -512;
        worte[j] = ((uint32_t)i & 1023u) | (((uint32_t)q & 1023u) << 10) | (40u << 20);
    }
}

static int fehler;
static void zeigen(const char *titel, const an_ergebnis_t *e)
{
    printf("== %s  (Mitte %u, Boden %.1f, aktiv %u/%u)\n", titel, e->mitte_mhz, e->boden2 / 2, e->aktiv, e->abschnitte);
    for (unsigned j = 0; j < e->n_funde; j++)
        printf("   %-6s %8.2f MHz  breit %5.2f  SNR %5.1f dB  in %u Abschnitten\n", ART_NAME[e->funde[j].art],
               e->funde[j].mhz, e->funde[j].breite, e->funde[j].snr, e->funde[j].abschnitte);
    for (unsigned f = 0; f < e->n_fenster; f++)
        printf("   Fenster %u: %u Abschnitte, SNR %.1f\n", f, e->fenster_abschnitte[f], e->fenster_snr[f]);
}

static const an_fund_t *finde(const an_ergebnis_t *e, int art, double mhz, double tol)
{
    const an_fund_t *best = NULL;
    for (unsigned j = 0; j < e->n_funde; j++)
        if (e->funde[j].art == art && fabs(e->funde[j].mhz - mhz) <= tol && (!best || e->funde[j].snr > best->snr)) best = &e->funde[j];
    return best;
}

static void erwarte(const an_ergebnis_t *e, int art, double mhz, double tol, const char *was)
{
    const an_fund_t *f = finde(e, art, mhz, tol);
    printf("   %s %s\n", f ? "OK  " : "FEHL", was);
    if (!f) fehler++;
}

static void erwarte_nicht(const an_ergebnis_t *e, int art, const char *was)
{
    bool da = false;
    for (unsigned j = 0; j < e->n_funde; j++) if (e->funde[j].art == art && e->funde[j].abschnitte > 1) da = true;
    printf("   %s %s\n", !da ? "OK  " : "FEHL", was);
    if (da) fehler++;
}

int main(void)
{
    srand(getenv("SEED") ? (unsigned)atoi(getenv("SEED")) : 7u);
    an_init();
    an_einstellung_t ein = { .schritt = 1, .schwelle_db = 10, .spiegeln = false, .bild_db = 18 };
    if (getenv("SCHRITT")) ein.schritt = (unsigned)atoi(getenv("SCHRITT"));
    an_einstellen(&ein);
    an_ergebnis_t e;
    const int M = 2422;   // Mitte 2422 MHz: deckt 2394,5..2449,5 ab

    // Boden lernen (zwei leere Schnappschüsse)
    for (int r = 0; r < 2; r++) { leeren(); packen(); an_schnappschuss(worte, N, M, NULL, 0, &e); }
    printf("Boden gelernt: %.1f dB (Skala), Dauer %u µs am Mac\n", e.boden2 / 2, an_letzte_dauer_us());

    leeren(); packen(); an_schnappschuss(worte, N, M, NULL, 0, &e);
    zeigen("nur Rauschen", &e);
    printf("   %s keine Funde im Rauschen\n", e.n_funde == 0 ? "OK  " : "FEHL"); if (e.n_funde) fehler++;

    // BLE-Werbepaket auf Kanal 37 (2402 MHz) — 1 Mbit/s, ±250 kHz, 100 µs; schwach (~15 dB)
    leeren(); gfsk((2402 - M) * 1e6, 20, 1e6, 250e3, 2000, 10000); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("BLE 2402 MHz", &e);
    erwarte(&e, ART_BT, 2402, 0.5, "Bluetooth bei 2402");
    erwarte_nicht(&e, ART_WLAN, "kein WLAN");

    // BLE schwach (~15 dB über Rauschen) auf 2442 MHz (nicht auf dem Zigbee-Raster)
    leeren(); gfsk((2442 - M) * 1e6, 3.6, 1e6, 250e3, 1000, 9000); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("BLE 2442 schwach", &e);
    erwarte(&e, ART_BT, 2442, 0.5, "schwaches Bluetooth bei 2442");

    // BLE sehr stark (Handy daneben, ~45 dB) auf 2426 MHz
    leeren(); gfsk((2426 - M) * 1e6, 250, 1e6, 250e3, 1000, 12000); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("BLE 2426 sehr stark", &e);
    erwarte(&e, ART_BT, 2426, 0.5, "Bluetooth bei 2426 trotz Stärke");

    // WLAN Kanal 1 (2412) — OFDM, 120 µs
    leeren(); ofdm((2412 - M) * 1e6, 60, 3000, 12600); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("WLAN Kanal 1", &e);
    erwarte(&e, ART_WLAN, 2412, 2.0, "WLAN bei 2412");
    erwarte_nicht(&e, ART_BT, "kein Bluetooth");

    // WLAN Kanal 6 (2437) stark + Bluetooth 2426 (Kanal 38) gleichzeitig
    leeren(); ofdm((2437 - M) * 1e6, 150, 0, 16000); gfsk((2426 - M) * 1e6, 25, 1e6, 250e3, 4000, 12000); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("WLAN 6 + BLE 2426", &e);
    erwarte(&e, ART_WLAN, 2437, 2.0, "WLAN bei 2437");
    erwarte(&e, ART_BT, 2426, 0.5, "Bluetooth bei 2426");

    // Zigbee Kanal 15 (2425 MHz)
    leeren(); oqpsk((2425 - M) * 1e6, 30, 1000, 15000); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("Zigbee 2425", &e);
    erwarte(&e, ART_ZIGBEE, 2425, 0.6, "Zigbee bei 2425");

    // FPV 2,4 GHz Kanal (2432 MHz), dauerhaft, mit Fenster ±10 MHz
    an_fenster_t fen[1] = { { 2422, 2442 } };
    leeren(); fpv((2432 - M) * 1e6, 40); packen();
    an_schnappschuss(worte, N, M, fen, 1, &e); zeigen("FPV 2432 (Fenster 2422–2442)", &e);
    erwarte(&e, ART_ANALOG, 2433, 6.0, "als analog eingeordnet");
    erwarte_nicht(&e, ART_BT, "nicht als Bluetooth");
    bool dauer = e.fenster_abschnitte[0] >= e.abschnitte * 6 / 10;
    printf("   %s FPV-Fenster in ≥60 %% der Abschnitte belegt (%u/%u)\n", dauer ? "OK  " : "FEHL", e.fenster_abschnitte[0], e.abschnitte);
    if (!dauer) fehler++;

    // Spiegelbild: sehr starkes WLAN bei 2412 + künstliches Echo bei 2432 (−25 dB)
    leeren(); ofdm((2412 - M) * 1e6, 300, 0, 16000); ofdm((2432 - M) * 1e6, 300 * 0.056, 0, 16000); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("WLAN 2412 mit Spiegel bei 2432", &e);
    erwarte(&e, ART_WLAN, 2412, 2.0, "WLAN bei 2412");
    printf("   %s Spiegel bei 2432 unterdrückt\n", !finde(&e, ART_WLAN, 2432, 2.0) ? "OK  " : "FEHL");
    if (finde(&e, ART_WLAN, 2432, 2.0)) fehler++;

    // Störton (Quarz-Oberwelle) fest bei 2440 MHz, ~25 dB: nach 40 Schnappschüssen gelernt
    for (int r = 0; r < 40; r++) {
        leeren();
        for (int j = 0; j < N; j++) { double a = 2 * M_PI * (2440 - M) * 1e6 * j / FS; gi[j] += 12 * cos(a); gq[j] += 12 * sin(a); }
        packen(); an_schnappschuss(worte, N, M, NULL, 0, &e);
    }
    zeigen("Störton 2440 gelernt", &e);
    erwarte_nicht(&e, ART_BT, "Störton nicht mehr als Bluetooth");
    // dazu ein BLE-Paket auf 2440, 15 dB stärker als der Störton
    leeren();
    for (int j = 0; j < N; j++) { double a = 2 * M_PI * (2440 - M) * 1e6 * j / FS; gi[j] += 12 * cos(a); gq[j] += 12 * sin(a); }
    gfsk((2440 - M) * 1e6, 70, 1e6, 250e3, 2000, 11000); packen();
    an_schnappschuss(worte, N, M, NULL, 0, &e); zeigen("BLE 2440 über dem Störton", &e);
    erwarte(&e, ART_BT, 2440, 0.6, "Bluetooth trotz Störton erkannt");
    // FPV dauerhaft darf nicht als Störton gelernt werden
    an_fenster_t fen2[1] = { { 2400, 2420 } };
    for (int r = 0; r < 40; r++) { leeren(); fpv((2410 - M) * 1e6, 40); packen(); an_schnappschuss(worte, N, M, fen2, 1, &e); }
    zeigen("FPV 2410 nach 40 Schnappschüssen", &e);
    { extern unsigned an_stoer_bins(void); printf("   maskierte Bins: %u, Boden %.1f\n", an_stoer_bins(), e.boden2 / 2); }
    printf("   %s FPV bleibt sichtbar (%u/%u)\n", e.fenster_abschnitte[0] >= e.abschnitte / 2 ? "OK  " : "FEHL", e.fenster_abschnitte[0], e.abschnitte);
    if (e.fenster_abschnitte[0] < e.abschnitte / 2) fehler++;

    // Laufzeit über 50 Durchgänge
    leeren(); ofdm((2437 - M) * 1e6, 150, 0, 16000); packen();
    unsigned summe = 0;
    for (int r = 0; r < 50; r++) { an_schnappschuss(worte, N, M, NULL, 0, &e); summe += an_letzte_dauer_us(); }
    printf("Laufzeit am Mac: %.0f µs je Schnappschuss\n", summe / 50.0);

    printf("\n%s: %d Fehler\n", fehler ? "NICHT BESTANDEN" : "BESTANDEN", fehler);
    return fehler ? 1 : 0;
}
