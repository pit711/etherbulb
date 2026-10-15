#include "analyse.h"
#include <math.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#include "esp_attr.h"
#define AN_SCHNELL IRAM_ATTR
static int64_t jetzt_us(void) { return esp_timer_get_time(); }
#else
#include <time.h>
#define AN_SCHNELL
static int64_t jetzt_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }
#endif

const char *const ART_NAME[ART_ANZ] = { "sonst", "bt", "wlan", "zigbee", "analog" };

static int16_t s_tw_re[AN_N / 2], s_tw_im[AN_N / 2];   // exp(-2πik/N), Q15
static int16_t s_fenster[AN_N];                          // Hann, Q15
static uint8_t s_umkehr[AN_N];
static an_einstellung_t s_e = { .schritt = 2, .schwelle_db = 10.0f, .spiegeln = true, .bild_db = 18.0f };
static uint32_t s_dauer_us, s_fft_us;

// Rauschboden je Mitte, über Schnappschüsse geglättet (0,5-dB-Einheiten).
#define BODEN_PLAETZE 8
static struct { unsigned mhz; float boden2; bool gueltig; } s_boden[BODEN_PLAETZE];

// **Störtöne lernen.** Der C3 hat feste Eigenstörungen, am 14.10.2026 an
// einer Testbirne gemessen: Quarz-Oberwellen bei k·40 MHz (2400, 2440, 2480 —
// 2480 ist ausgerechnet BLE-Werbekanal 39), dort im Median 9 dB über dem
// Rauschen. Eine feste Sperrliste würde diese Frequenzen blind machen.
// Stattdessen lernt die Analyse je Mitte und Bin den mittleren Pegel über
// alle Abschnitte (unabhängig von der Erkennung). Störton = Mittel ≥ 4 dB,
// während die Bins 3..5 daneben im Rauschen liegen (≤ 1 dB) — breite
// Dauersender (LTE-Downlink, FPV) heben auch die Nachbarn und bleiben
// deshalb sichtbar. Ein echtes Signal muss den Störton um 2 dB + Kernschwelle überragen.
static int8_t  s_mittel[BODEN_PLAETZE][AN_N];   // geglätteter Mittelpegel (0,5 dB, relativ zum Boden)
static uint8_t s_stoer_maske[AN_N];              // für den laufenden Schnappschuss: abzuziehende 0,5-dB-Stufen
static int32_t s_summe[AN_N];                    // Summe der Rohpegel im laufenden Schnappschuss

static void stoer_maske_bauen(int platz)
{
    memset(s_stoer_maske, 0, sizeof s_stoer_maske);
    const int8_t *m = s_mittel[platz];
    for (int i = AN_RAND + 5; i < AN_N - AN_RAND - 5; i++) {
        if (m[i] < 8) continue;
        bool frei = true;
        for (int k = 3; k <= 5 && frei; k++) if (m[i - k] > 2 || m[i + k] > 2) frei = false;
        if (!frei) continue;
        int maske = m[i] + 4;      // Mittel + 2 dB; die Kernschwelle (10 dB) deckt die Schwankung ab
        for (int k = -2; k <= 2; k++) if (maske > s_stoer_maske[i + k]) s_stoer_maske[i + k] = maske > 255 ? 255 : (uint8_t)maske;
    }
}

static void stoer_lernen(int platz, unsigned abschnitte)
{
    if (!abschnitte) return;
    for (int i = AN_RAND; i < AN_N - AN_RAND; i++) {
        int mittel = s_summe[i] / (int)abschnitte;
        if (mittel > 127) mittel = 127;
        if (mittel < -128) mittel = -128;
        int8_t *p = &s_mittel[platz][i];
        *p = (int8_t)(*p + (mittel - *p) / 4);
    }
}

void an_init(void)
{
    for (int k = 0; k < AN_N / 2; k++) {
        double w = -2.0 * M_PI * k / AN_N;
        s_tw_re[k] = (int16_t)lrint(32767.0 * cos(w));
        s_tw_im[k] = (int16_t)lrint(32767.0 * sin(w));
    }
    for (int k = 0; k < AN_N; k++) {
        s_fenster[k] = (int16_t)lrint(32767.0 * 0.5 * (1.0 - cos(2.0 * M_PI * k / AN_N)));
        unsigned r = 0;
        for (int b = 0; b < 8; b++) if (k & (1 << b)) r |= 1u << (7 - b);
        s_umkehr[k] = (uint8_t)r;
    }
    memset(s_boden, 0, sizeof s_boden);
}

void an_einstellen(const an_einstellung_t *e)
{
    s_e = *e;
    if (!s_e.schritt) s_e.schritt = 1;
    memset(s_boden, 0, sizeof s_boden);
    memset(s_mittel, 0, sizeof s_mittel);
}
uint32_t an_letzte_dauer_us(void) { return s_dauer_us; }
uint32_t an_letzte_fft_us(void) { return s_fft_us; }
unsigned an_stoertoene(float *mhz, float *db, unsigned max)
{
    unsigned n = 0;
    for (int p = 0; p < BODEN_PLAETZE; p++) {
        if (!s_boden[p].gueltig) continue;
        const int8_t *m = s_mittel[p];
        for (int i = AN_RAND + 5; i < AN_N - AN_RAND - 5 && n < max; i++) {
            if (m[i] < 8 || m[i] < m[i - 1] || m[i] < m[i + 1]) continue;   // nur Spitzen
            bool frei = true;
            for (int k = 3; k <= 5 && frei; k++) if (m[i - k] > 2 || m[i + k] > 2) frei = false;
            if (!frei) continue;
            mhz[n] = an_bin_mhz(s_boden[p].mhz, i);
            db[n] = m[i] * 0.5f;
            n++;
        }
    }
    return n;
}

unsigned an_stoer_bins(void) { unsigned n = 0; for (int i = 0; i < AN_N; i++) if (s_stoer_maske[i]) n++; return n; }

// Leistung → 0,5-dB-Code (20·log10, ganzzahlig, aus ESP-SDR spectrum_math.h).
static inline uint8_t AN_SCHNELL code2(uint32_t p)
{
    static const uint16_t log2_q12[17] = {0,358,696,1016,1319,1607,1882,2144,2396,2637,2869,3092,3307,3515,3715,3908,4096};
    if (!p) return 0;
    unsigned ex = 31u - (unsigned)__builtin_clz(p);
    uint32_t norm = (p << (31u - ex)) >> 23;
    unsigned slot = (norm - 256u) >> 4, frac = norm & 15u;
    uint32_t lg = (ex << 12) + log2_q12[slot] + ((log2_q12[slot + 1] - log2_q12[slot]) * frac + 8) / 16;
    unsigned c = (lg * 1541u + (1u << 19)) >> 20;
    return c > 255 ? 255 : (uint8_t)c;
}

// Radix-2-FFT in Q15, Skalierung 1/2 je Stufe (gesamt 1/256), Eingabe in Bit-Umkehr-Reihenfolge.
static void AN_SCHNELL fft256(int16_t *re, int16_t *im)
{
    for (unsigned len = 2; len <= AN_N; len <<= 1) {
        unsigned half = len >> 1, step = AN_N / len;
        for (unsigned i = 0; i < AN_N; i += len) {
            for (unsigned j = 0; j < half; j++) {
                int32_t wr = s_tw_re[j * step], wi = s_tw_im[j * step];
                unsigned a = i + j, b = a + half;
                int32_t tr = (wr * re[b] - wi * im[b]) >> 15;
                int32_t ti = (wr * im[b] + wi * re[b]) >> 15;
                int32_t ar = re[a], ai = im[a];
                re[b] = (int16_t)((ar - tr) >> 1); im[b] = (int16_t)((ai - ti) >> 1);
                re[a] = (int16_t)((ar + tr) >> 1); im[a] = (int16_t)((ai + ti) >> 1);
            }
        }
    }
}

static float naechstes_raster(float f, float basis, float schritt, int n_max)
{
    int n = (int)lrintf((f - basis) / schritt);
    if (n < 0) n = 0;
    if (n > n_max) n = n_max;
    return basis + n * schritt;
}

static uint8_t einordnen(float mhz, float breite)
{
    if (breite >= 8.0f) {
        float k = naechstes_raster(mhz, 2412.0f, 5.0f, 12);
        if (fabsf(mhz - k) <= 4.0f || fabsf(mhz - 2484.0f) <= 4.0f) return ART_WLAN;
        return ART_SONST;
    }
    float z = naechstes_raster(mhz, 2405.0f, 5.0f, 15);
    if (breite >= 1.5f && breite <= 3.8f && fabsf(mhz - z) <= 0.5f) return ART_ZIGBEE;
    if (breite <= 2.6f && mhz >= 2401.5f && mhz <= 2480.5f) {
        float b = naechstes_raster(mhz, 2402.0f, 1.0f, 78);
        if (fabsf(mhz - b) <= 0.45f) return ART_BT;
    }
    return ART_SONST;
}

typedef struct { int von, bis; uint8_t spitze2; float schwer; } lauf_t;
#define LAEUFE_MAX 24

static void fund_eintragen(an_ergebnis_t *e, float mhz, float breite, float snr, uint8_t art)
{
    float toleranz = art == ART_WLAN ? 3.0f : (art == ART_SONST ? 1.5f : 0.5f);
    for (unsigned j = 0; j < e->n_funde; j++) {
        an_fund_t *f = &e->funde[j];
        if (f->art == art && fabsf(f->mhz - mhz) <= toleranz) {
            // Mitte und Breite über alle Abschnitte mitteln (ein einzelner
            // Abschnitt ist durch Schwund und Leckeffekte verzerrt).
            if (f->abschnitte < 255) f->abschnitte++;
            f->mhz += (mhz - f->mhz) / f->abschnitte;
            f->breite += (breite - f->breite) / f->abschnitte;
            if (snr > f->snr) f->snr = snr;
            return;
        }
    }
    if (e->n_funde < AN_FUNDE_MAX) {
        e->funde[e->n_funde++] = (an_fund_t){ mhz, breite, snr, art, 1 };
        return;
    }
    unsigned schwach = 0;
    for (unsigned j = 1; j < e->n_funde; j++) if (e->funde[j].snr < e->funde[schwach].snr) schwach = j;
    if (snr > e->funde[schwach].snr) e->funde[schwach] = (an_fund_t){ mhz, breite, snr, art, 1 };
}

void AN_SCHNELL an_schnappschuss(const uint32_t *w, unsigned n, unsigned mitte_mhz,
                                 const an_fenster_t *fenster, unsigned n_fenster, an_ergebnis_t *e)
{
    int64_t t0 = jetzt_us();
    memset(e, 0, sizeof *e);
    e->mitte_mhz = mitte_mhz;
    if (n_fenster > AN_FENSTER_MAX) n_fenster = AN_FENSTER_MAX;
    e->n_fenster = n_fenster;

    // Boden dieser Mitte
    int platz = -1;
    for (int j = 0; j < BODEN_PLAETZE; j++) if (s_boden[j].gueltig && s_boden[j].mhz == mitte_mhz) platz = j;
    if (platz < 0) {
        for (int j = 0; j < BODEN_PLAETZE && platz < 0; j++) if (!s_boden[j].gueltig) platz = j;
        if (platz < 0) platz = 0;
        s_boden[platz].mhz = mitte_mhz; s_boden[platz].gueltig = false;
        memset(s_mittel[platz], 0, sizeof s_mittel[platz]);
    }
    stoer_maske_bauen(platz);
    memset(s_summe, 0, sizeof s_summe);
    bool boden_da = s_boden[platz].gueltig;
    float boden2 = s_boden[platz].boden2;
    e->boden_neu = !boden_da;

    // Gleichanteil des ganzen Schnappschusses
    int64_t si = 0, sq = 0;
    for (unsigned j = 0; j < n; j++) { si += (int32_t)(w[j] << 22) >> 22; sq += (int32_t)(w[j] << 12) >> 22; }
    int32_t mi = n ? (int32_t)(si / (int64_t)n) : 0, mq = n ? (int32_t)(sq / (int64_t)n) : 0;

    // Fensterbins
    int fv[AN_FENSTER_MAX], fb[AN_FENSTER_MAX];
    for (unsigned f = 0; f < n_fenster; f++) {
        fv[f] = (int)floorf((fenster[f].von - mitte_mhz) / AN_BIN_MHZ) + AN_N / 2;
        fb[f] = (int)ceilf((fenster[f].bis - mitte_mhz) / AN_BIN_MHZ) + AN_N / 2;
        if (fv[f] < AN_RAND) fv[f] = AN_RAND;
        if (fb[f] > AN_N - 1 - AN_RAND) fb[f] = AN_N - 1 - AN_RAND;
    }

    static int16_t re[AN_N], im[AN_N];
    static uint8_t c2[AN_N];
    static uint16_t hist[256];
    memset(hist, 0, sizeof hist);
    unsigned hist_n = 0;
    const int lo = AN_RAND, hi = AN_N - 1 - AN_RAND, dc0 = AN_N / 2 - AN_DC, dc1 = AN_N / 2 + AN_DC;
    const uint8_t kern2 = (uint8_t)lrintf(2.0f * s_e.schwelle_db);
    const uint8_t rand2 = kern2 > 8 ? kern2 - 8 : 0;      // Ausdehnung bis 4 dB unter der Kernschwelle
    const int bild2 = (int)lrintf(2.0f * s_e.bild_db);

    unsigned abschnitte = 0;
    int64_t fft_us = 0;
    for (unsigned s = 0; s < n / AN_N; s += s_e.schritt) {
        abschnitte++;
        const uint32_t *x = w + s * AN_N;
        for (int k = 0; k < AN_N; k++) {
            int32_t i = ((int32_t)(x[k] << 22) >> 22) - mi;
            int32_t q = ((int32_t)(x[k] << 12) >> 22) - mq;
            if (s_e.spiegeln) { int32_t t = i; i = q; q = t; }
            int32_t g = s_fenster[k];
            unsigned r = s_umkehr[k];
            re[r] = (int16_t)((i * 32 * g) >> 15);
            im[r] = (int16_t)((q * 32 * g) >> 15);
        }
        int64_t tf = jetzt_us();
        fft256(re, im);
        fft_us += jetzt_us() - tf;
        // frequenzsortiert: Index idx ↔ FFT-Bin (idx + 128) mod 256
        for (int idx = lo; idx <= hi; idx++) {
            int k = (idx + AN_N / 2) & (AN_N - 1);
            uint32_t p = (uint32_t)((int32_t)re[k] * re[k]) + (uint32_t)((int32_t)im[k] * im[k]);
            c2[idx] = code2(p);
            if (idx < dc0 || idx > dc1) { hist[c2[idx]]++; hist_n++; }
        }
        if (!boden_da) continue;

        // SNR je Bin (0,5 dB), Gleichanteil-Bins auf 0. kern[] trägt die
        // Störtonmaske und entscheidet nur, ob ein Fund beginnt; Ausdehnung,
        // Breite und Mitte misst snr[] ungeschnitten (sonst wirkt ein Signal
        // auf einem Störton breiter und zerfällt in zwei Hälften).
        uint8_t snr[AN_N], kern[AN_N];
        int b2 = (int)lrintf(boden2);
        for (int idx = lo; idx <= hi; idx++) {
            int roh = (int)c2[idx] - b2;
            s_summe[idx] += roh;
            int v = (idx >= dc0 && idx <= dc1) ? 0 : roh;
            int vk = v - s_stoer_maske[idx];
            snr[idx] = v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
            kern[idx] = vk < 0 ? 0 : vk > 255 ? 255 : (uint8_t)vk;
        }
        // Läufe: Kern über kern2, Ausdehnung über rand2, Lücken bis 2 Bins (und über DC) überbrückt
        lauf_t lauf[LAEUFE_MAX];
        int nl = 0;
        int idx = lo;
        while (idx <= hi && nl < LAEUFE_MAX) {
            if (kern[idx] < kern2) { idx++; continue; }
            int a = idx, b = idx;
            while (a - 1 >= lo && (snr[a - 1] >= rand2 || (a - 1 >= dc0 && a - 1 <= dc1))) a--;
            int luecke = 0, j = idx;
            while (j + 1 <= hi) {
                bool dc = (j + 1 >= dc0 && j + 1 <= dc1);
                if (snr[j + 1] >= rand2 || dc) { j++; if (!dc) { b = j; luecke = 0; } continue; }
                if (++luecke > 2) break;
                j++;
            }
            while (a <= dc1 && a >= dc0) a++;      // Rand nicht im DC-Loch
            uint8_t sp = 0, spk = 0; float sw = 0, sum = 0;
            for (int t = a; t <= b; t++) {
                if (snr[t] > sp) sp = snr[t];
                if (kern[t] > spk) spk = kern[t];
                float lin = (float)snr[t];
                sw += lin * t; sum += lin;
            }
            if (b - a + 1 >= 2 && spk >= kern2)
                lauf[nl++] = (lauf_t){ a, b, sp, sum > 0 ? sw / sum : (a + b) * 0.5f };
            idx = b + 3;
        }
        bool irgendwas = false;
        bool fenster_hier[AN_FENSTER_MAX] = {0};
        for (int l = 0; l < nl; l++) {
            // Spiegelbild? (I/Q-Ungleichgewicht erzeugt ein Echo bei 2·Mitte − f)
            int spiegel = AN_N - (int)lrintf(lauf[l].schwer);
            bool echo = false;
            for (int m = 0; m < nl && !echo; m++)
                if (m != l && lauf[m].von - 2 <= spiegel && spiegel <= lauf[m].bis + 2 &&
                    (int)lauf[m].spitze2 - (int)lauf[l].spitze2 >= bild2) echo = true;
            if (echo) continue;
            irgendwas = true;
            float mhz = an_bin_mhz(mitte_mhz, 0) + lauf[l].schwer * AN_BIN_MHZ;
            // Breite 12 dB unter der Spitze (nicht an der absoluten Schwelle)
            int grenze = (int)lauf[l].spitze2 - 24;
            if (grenze < rand2) grenze = rand2;
            int ra = lauf[l].bis, rb = lauf[l].von;
            for (int t = lauf[l].von; t <= lauf[l].bis; t++)
                if (snr[t] >= grenze) { if (t < ra) ra = t; if (t > rb) rb = t; }
            float breite = (rb >= ra ? rb - ra + 1 : 1) * AN_BIN_MHZ;
            // Mitte ebenfalls nur aus dem Kern: Bei breiten Signalen die Mitte
            // der 12-dB-Spanne (Schwerpunkt würde von Schultern und Spiegel
            // verzogen), bei schmalen der Schwerpunkt im Kern.
            if (breite >= 8.0f) mhz = an_bin_mhz(mitte_mhz, 0) + (ra + rb) * 0.5f * AN_BIN_MHZ;
            else {
                float sw = 0, sum = 0;
                for (int t = ra; t <= rb; t++) { float g = snr[t] >= grenze ? (float)(snr[t] - grenze + 1) : 0; sw += g * t; sum += g; }
                if (sum > 0) mhz = an_bin_mhz(mitte_mhz, 0) + sw / sum * AN_BIN_MHZ;
            }
            float snr_db = lauf[l].spitze2 * 0.5f;
            fund_eintragen(e, mhz, breite, snr_db, einordnen(mhz, breite));
            for (int t = lauf[l].von; t <= lauf[l].bis; t++) {
                if (snr[t] > e->max_snr2[t]) e->max_snr2[t] = snr[t];
                if (snr[t] >= rand2 && e->belegt[t] < 255) e->belegt[t]++;
            }
            for (unsigned f = 0; f < n_fenster; f++) {
                if (lauf[l].bis < fv[f] || lauf[l].von > fb[f]) continue;
                fenster_hier[f] = true;
                for (int t = lauf[l].von > fv[f] ? lauf[l].von : fv[f]; t <= (lauf[l].bis < fb[f] ? lauf[l].bis : fb[f]); t++)
                    if (snr[t] * 0.5f > e->fenster_snr[f]) e->fenster_snr[f] = snr[t] * 0.5f;
            }
        }
        for (unsigned f = 0; f < n_fenster; f++) if (fenster_hier[f]) e->fenster_abschnitte[f]++;
        if (irgendwas) e->aktiv++;
    }
    e->abschnitte = abschnitte;
    s_fft_us = (uint32_t)fft_us;
    if (boden_da) stoer_lernen(platz, abschnitte);

    // **Einzelgänger verwerfen.** Rauschen erzeugt pro Schnappschuss etwa
    // zehn Spitzen knapp über der Schwelle, jede in genau einem 3,2-µs-
    // Abschnitt. Echte Pakete dauern ≥ 80 µs (BLE) bzw. ≥ 20 µs (WLAN) und
    // füllen viele Abschnitte. Ein einzelner Abschnitt zählt nur, wenn er
    // deutlich (10 dB) über der Kernschwelle liegt.
    unsigned behalten = 0;
    for (unsigned j = 0; j < e->n_funde; j++) {
        const an_fund_t *f = &e->funde[j];
        if (f->abschnitte >= 3 || f->snr >= s_e.schwelle_db + 10.0f) e->funde[behalten++] = *f;
    }
    e->n_funde = behalten;

    // **Analoges FM-Video** (FPV, Funkkamera): Im 3,2-µs-Abschnitt ist FM ein
    // einzelner Ton, der von Abschnitt zu Abschnitt über ±6 MHz wandert. Das
    // ergibt viele schmale Funde dicht beieinander. Bluetooth springt dagegen
    // höchstens alle 625 µs (klassisch) bzw. zwischen 2402/2426/2480 (BLE).
    // Vier oder mehr schmale Funde innerhalb von 12 MHz → alle „analog“.
    // Die Nachbarn müssen sich dabei über ≥ 3 MHz verteilen — ein einzelner
    // Zigbee- oder BT-Sender streut nur um ±0,5 MHz.
    uint8_t analog[AN_FUNDE_MAX] = {0};
    for (unsigned j = 0; j < e->n_funde; j++) {
        if (e->funde[j].breite >= 8.0f) continue;
        unsigned nachbarn = 0;
        float lo_f = e->funde[j].mhz, hi_f = e->funde[j].mhz;
        for (unsigned k = 0; k < e->n_funde; k++)
            if (e->funde[k].breite < 8.0f && fabsf(e->funde[k].mhz - e->funde[j].mhz) <= 6.0f) {
                nachbarn++;
                if (e->funde[k].mhz < lo_f) lo_f = e->funde[k].mhz;
                if (e->funde[k].mhz > hi_f) hi_f = e->funde[k].mhz;
            }
        if (nachbarn >= 4 && hi_f - lo_f >= 3.0f) analog[j] = 1;
    }
    for (unsigned j = 0; j < e->n_funde; j++) if (analog[j]) e->funde[j].art = ART_ANALOG;

    // **WLAN-Bruchstücke.** Ein schwaches OFDM-Paket zerfällt in einzelnen
    // Abschnitten (Schwund einzelner Unterträger) in schmale Stücke, die wie
    // Zigbee/BT/analog aussehen. Liegt ein WLAN-Fund mit ≥ 3 Abschnitten vor,
    // gehören schmale Funde in seiner Breite, die nicht deutlich stärker
    // sind, zu ihm.
    for (unsigned j = 0; j < e->n_funde; j++) {
        const an_fund_t *wl = &e->funde[j];
        if (wl->art != ART_WLAN || wl->abschnitte < 3) continue;
        float halb = wl->breite * 0.5f + 1.0f;
        for (unsigned k = 0; k < e->n_funde; k++) {
            an_fund_t *u = &e->funde[k];
            if (u->art == ART_WLAN || u->abschnitte == 0) continue;
            if (fabsf(u->mhz - wl->mhz) <= halb && u->snr <= wl->snr + 3.0f) u->abschnitte = 0;
        }
    }
    behalten = 0;
    for (unsigned j = 0; j < e->n_funde; j++) if (e->funde[j].abschnitte) e->funde[behalten++] = e->funde[j];
    e->n_funde = behalten;

    // Zigbee (2405 + 5·k) liegt zugleich auf dem 1-MHz-Raster von Bluetooth,
    // und je nach Abschnitt wirkt dasselbe Signal mal schmal, mal breit.
    // Liegen BT- und Zigbee-Funde dicht beieinander, entscheidet die Mehrheit
    // der Abschnitte; der kleinere wird in den größeren übernommen.
    for (unsigned j = 0; j < e->n_funde; j++) {
        an_fund_t *a = &e->funde[j];
        if (a->art != ART_ZIGBEE && a->art != ART_BT) continue;
        for (unsigned k = j + 1; k < e->n_funde; k++) {
            an_fund_t *b = &e->funde[k];
            if (b->art == a->art || (b->art != ART_ZIGBEE && b->art != ART_BT)) continue;
            if (fabsf(a->mhz - b->mhz) > 0.8f) continue;
            an_fund_t *gross = a->abschnitte >= b->abschnitte ? a : b, *klein = gross == a ? b : a;
            unsigned summe = gross->abschnitte + klein->abschnitte;
            gross->abschnitte = summe > 255 ? 255 : (uint8_t)summe;
            if (klein->snr > gross->snr) gross->snr = klein->snr;
            klein->abschnitte = 0;            // markiert zum Entfernen
        }
    }
    behalten = 0;
    for (unsigned j = 0; j < e->n_funde; j++) if (e->funde[j].abschnitte) e->funde[behalten++] = e->funde[j];
    e->n_funde = behalten;

    // Rauschboden nachführen: 30-%-Perzentil der Bin-Leistungen. Für reines
    // Rauschen (exponentialverteilt) liegt der Mittelwert 4,5 dB darüber.
    if (hist_n) {
        unsigned ziel = hist_n * 3 / 10, summe = 0;
        int p30 = 0;
        for (int c = 0; c < 256; c++) { summe += hist[c]; if (summe >= ziel) { p30 = c; break; } }
        float neu = p30 + 9.0f;
        if (!boden_da) s_boden[platz].boden2 = neu;
        else s_boden[platz].boden2 += 0.2f * (neu - s_boden[platz].boden2);
        s_boden[platz].gueltig = true;
        e->boden2 = s_boden[platz].boden2;
    }
    s_dauer_us = (uint32_t)(jetzt_us() - t0);
}
