#include "regeln.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static int64_t jetzt_ms(void) { return esp_timer_get_time() / 1000; }
#else
#include <time.h>
static int64_t jetzt_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
#endif

static float s_roh[REGELN_MAX];     // höchster Pegel seit dem letzten Takt
static float s_huell[REGELN_MAX];   // geglättet (Hüllkurve)
static uint32_t s_ruhig_ms;

// ---------- Plan ----------

static bool regel_relevant(const regel_t *r) { return r->an; }

void regeln_plan(const konfig_t *k, plan_t *p)
{
    // Intervalle sammeln, auf den Empfangsbereich begrenzen, sortieren
    float lo[REGELN_MAX], hi[REGELN_MAX];
    unsigned n = 0;
    bool alles = false;
    for (unsigned j = 0; j < k->n_regeln; j++) {
        const regel_t *r = &k->regel[j];
        if (!regel_relevant(r)) continue;
        float a = r->von, b = r->bis;
        if (r->art == R_ALLES) { alles = true; continue; }
        if (a < EMPFANG_MIN_MHZ) a = EMPFANG_MIN_MHZ;
        if (b > EMPFANG_MAX_MHZ) b = EMPFANG_MAX_MHZ;
        if (b < a) continue;
        lo[n] = a; hi[n] = b; n++;
    }
    if (alles || n == 0) { lo[n] = 2400; hi[n] = 2484; n++; }
    for (unsigned i = 0; i < n; i++)
        for (unsigned j = i + 1; j < n; j++)
            if (lo[j] < lo[i]) { float t = lo[i]; lo[i] = lo[j]; lo[j] = t; t = hi[i]; hi[i] = hi[j]; hi[j] = t; }
    // Gierig überdecken: jede Mitte deckt ±(27,5 − 1) MHz (Rand + DC-Loch)
    const float halb = AN_NUTZ_MHZ - 1.0f;
    p->n = 0;
    float abgedeckt = 0;
    for (unsigned i = 0; i < n && p->n < PLAN_MAX; i++) {
        float a = lo[i] > abgedeckt ? lo[i] : abgedeckt;
        while (a <= hi[i] && p->n < PLAN_MAX) {
            float rest = hi[i] - a;
            float m = rest < 2 * halb ? a + rest / 2 : a + halb;
            // Die Mitte hat ein DC-Loch (±0,6 MHz). Bei schmalen Bereichen
            // (FPV-Kanal, Mobilfunkblock) liegt das Gesuchte oft genau in der
            // Bereichsmitte — deshalb um 8 MHz versetzen, solange der ganze
            // Bereich noch hineinpasst.
            if (rest <= 2 * (halb - 8)) m = a + rest / 2 + 8;
            unsigned mi = (unsigned)lrintf(m);
            // Nie mit dem DC-Loch auf einem BLE-Werbekanal (2402/2426/2480) sitzen.
            static const unsigned WERBUNG[] = { 2402, 2426, 2480 };
            for (unsigned w = 0; w < 3; w++) if (mi + 2 >= WERBUNG[w] && mi <= WERBUNG[w] + 2) mi = WERBUNG[w] + 3;
            if (mi < EMPFANG_MIN_MHZ) mi = EMPFANG_MIN_MHZ;
            if (mi > EMPFANG_MAX_MHZ) mi = EMPFANG_MAX_MHZ;
            p->mitte[p->n++] = mi;
            abgedeckt = mi + halb;
            a = abgedeckt;
            // Folgeintervalle, die schon abgedeckt sind, überspringen
        }
    }
}

unsigned regeln_fenster(const konfig_t *k, unsigned mitte, an_fenster_t *f, uint8_t *idx)
{
    unsigned n = 0;
    float lo = mitte - AN_NUTZ_MHZ, hi = mitte + AN_NUTZ_MHZ;
    for (unsigned j = 0; j < k->n_regeln && n < AN_FENSTER_MAX; j++) {
        const regel_t *r = &k->regel[j];
        if (!r->an) continue;
        float a = r->art == R_ALLES ? lo : r->von, b = r->art == R_ALLES ? hi : r->bis;
        if (b < lo || a > hi) continue;
        f[n].von = a; f[n].bis = b; idx[n] = (uint8_t)j; n++;
    }
    return n;
}

static float pegel_aus_snr(const regel_t *r, float snr)
{
    if (snr < r->schwelle) return 0;
    float x = (snr - r->schwelle) / (r->spanne > 1 ? r->spanne : 1);
    if (x > 1) x = 1;
    return 0.15f + 0.85f * x;     // jede Erkennung sichtbar, Stärke darüber
}

static const uint8_t ART_FUER_REGEL[R_ANZ] = { ART_BT, ART_WLAN, ART_ZIGBEE, ART_ANALOG, 255, 255 };

void regeln_auswerten(const konfig_t *k, const an_ergebnis_t *e, const uint8_t *idx, unsigned n_fenster)
{
    if (e->boden_neu || !e->abschnitte) return;
    for (unsigned f = 0; f < n_fenster; f++) {
        unsigned j = idx[f];
        const regel_t *r = &k->regel[j];
        float snr = 0;
        if (r->art == R_BEREICH || r->art == R_ALLES) {
            float anteil = (float)e->fenster_abschnitte[f] / e->abschnitte;
            bool genug = r->dauer > 0 ? anteil >= r->dauer : e->fenster_abschnitte[f] >= 3;
            if (genug) snr = e->fenster_snr[f];
        } else {
            uint8_t art = ART_FUER_REGEL[r->art];
            for (unsigned i = 0; i < e->n_funde; i++) {
                const an_fund_t *u = &e->funde[i];
                if (u->art != art || u->mhz < r->von || u->mhz > r->bis) continue;
                if (r->dauer > 0 && (float)u->abschnitte / e->abschnitte < r->dauer) continue;
                if (u->snr > snr) snr = u->snr;
            }
        }
        float p = pegel_aus_snr(r, snr);
        if (p > s_roh[j]) s_roh[j] = p;
    }
}

void regeln_takt(const konfig_t *k, float dt, float *r, float *g, float *b, uint32_t *ruhig_ms)
{
    float tau = k->abkling_ms > 0 ? k->abkling_ms / 1000.0f : 0.001f;
    float abfall = expf(-dt / tau);
    float sr = 0, sg = 0, sb = 0, best = 0;
    int beste = -1;
    bool irgendwas = false;
    for (unsigned j = 0; j < REGELN_MAX; j++) {
        if (j >= k->n_regeln || !k->regel[j].an) { s_huell[j] = 0; s_roh[j] = 0; continue; }
        float h = s_huell[j] * abfall;
        if (s_roh[j] > h) h = s_roh[j];
        s_huell[j] = h;
        s_roh[j] = 0;
        if (h > 0.02f) irgendwas = true;
        const regel_t *x = &k->regel[j];
        float hh = h * x->hell / 100.0f;      // Leuchtkraft der Regel
        sr += hh * x->r / 255.0f; sg += hh * x->g / 255.0f; sb += hh * x->b / 255.0f;
        if (h > best) { best = h; beste = (int)j; }
    }
    if (k->mischen == 1 && beste >= 0) {
        const regel_t *x = &k->regel[beste];
        float hh = best * x->hell / 100.0f;
        sr = hh * x->r / 255.0f; sg = hh * x->g / 255.0f; sb = hh * x->b / 255.0f;
    }
    float m = sr > sg ? sr : sg; if (sb > m) m = sb;
    if (m > 1) { sr /= m; sg /= m; sb /= m; }
    *r = sr; *g = sg; *b = sb;
    if (irgendwas) s_ruhig_ms = 0;
    else s_ruhig_ms += (uint32_t)(dt * 1000);
    *ruhig_ms = s_ruhig_ms;
}

void regeln_kanalpegel(const konfig_t *k, float out[5])
{
    for (int c = 0; c < 5; c++) out[c] = 0;
    for (unsigned j = 0; j < k->n_regeln && j < REGELN_MAX; j++) {
        const regel_t *r = &k->regel[j];
        if (!r->an || r->kanal < 1 || r->kanal > 5) continue;
        float v = s_huell[j] * r->hell / 100.0f;
        if (v > out[r->kanal - 1]) out[r->kanal - 1] = v;
    }
}

void regeln_zuruecksetzen(void) { memset(s_roh, 0, sizeof s_roh); memset(s_huell, 0, sizeof s_huell); s_ruhig_ms = 0; }
float regeln_pegel(unsigned i) { return i < REGELN_MAX ? s_huell[i] : 0; }

// ---------- Lauschbild ----------

#define LB_LO 1840
#define LB_HI 2740
#define LB_N  (LB_HI - LB_LO + 1)
#define LB_FUNDE 32
static uint8_t  s_lb_snr2[LB_N];      // höchster SNR je MHz (0,5 dB)
static uint32_t s_lb_belegt[LB_N];    // Summe belegter Abschnitt-Bins je MHz
static uint32_t s_lb_gesehen[LB_N];   // Summe ausgewerteter Abschnitte je MHz (× Bins/MHz)
static uint32_t s_lb_aufnahmen;
static int64_t  s_lb_seit;
static struct { uint8_t art; float mhz, breite, snr; uint32_t anzahl; int64_t zuletzt; } s_lb_f[LB_FUNDE];
static unsigned s_lb_nf;
#ifdef ESP_PLATFORM
static SemaphoreHandle_t s_lb_sperre;
#define LB_SPERREN()  do { if (!s_lb_sperre) s_lb_sperre = xSemaphoreCreateMutex(); xSemaphoreTake(s_lb_sperre, portMAX_DELAY); } while (0)
#define LB_FREIGEBEN() xSemaphoreGive(s_lb_sperre)
#else
#define LB_SPERREN()
#define LB_FREIGEBEN()
#endif

void lauschbild_leeren(void)
{
    LB_SPERREN();
    memset(s_lb_snr2, 0, sizeof s_lb_snr2);
    memset(s_lb_belegt, 0, sizeof s_lb_belegt);
    memset(s_lb_gesehen, 0, sizeof s_lb_gesehen);
    s_lb_aufnahmen = 0; s_lb_nf = 0; s_lb_seit = jetzt_ms();
    LB_FREIGEBEN();
}

void lauschbild_eintragen(const an_ergebnis_t *e)
{
    if (e->boden_neu) return;
    LB_SPERREN();
    s_lb_aufnahmen++;
    for (int idx = AN_RAND; idx < AN_N - AN_RAND; idx++) {
        if (idx >= AN_N / 2 - AN_DC && idx <= AN_N / 2 + AN_DC) continue;
        int mhz = (int)lrintf(an_bin_mhz(e->mitte_mhz, idx));
        if (mhz < LB_LO || mhz > LB_HI) continue;
        int i = mhz - LB_LO;
        if (e->max_snr2[idx] > s_lb_snr2[i]) s_lb_snr2[i] = e->max_snr2[idx];
        s_lb_belegt[i] += e->belegt[idx];
        s_lb_gesehen[i] += e->abschnitte;
    }
    int64_t t = jetzt_ms();
    for (unsigned j = 0; j < e->n_funde; j++) {
        const an_fund_t *u = &e->funde[j];
        float tol = u->art == ART_WLAN ? 3.0f : 1.0f;
        unsigned i;
        for (i = 0; i < s_lb_nf; i++)
            if (s_lb_f[i].art == u->art && fabsf(s_lb_f[i].mhz - u->mhz) <= tol) break;
        if (i == s_lb_nf) {
            if (s_lb_nf < LB_FUNDE) s_lb_nf++;
            else {   // ältesten ersetzen
                i = 0;
                for (unsigned q = 1; q < LB_FUNDE; q++) if (s_lb_f[q].zuletzt < s_lb_f[i].zuletzt) i = q;
            }
            s_lb_f[i].art = u->art; s_lb_f[i].mhz = u->mhz; s_lb_f[i].breite = u->breite;
            s_lb_f[i].snr = u->snr; s_lb_f[i].anzahl = 0;
        }
        s_lb_f[i].anzahl++;
        s_lb_f[i].mhz += (u->mhz - s_lb_f[i].mhz) / s_lb_f[i].anzahl;
        s_lb_f[i].breite += (u->breite - s_lb_f[i].breite) / s_lb_f[i].anzahl;
        if (u->snr > s_lb_f[i].snr) s_lb_f[i].snr = u->snr;
        s_lb_f[i].zuletzt = t;
    }
    LB_FREIGEBEN();
}

char *lauschbild_json(const konfig_t *k)
{
    size_t cap = 20000;
    char *s = malloc(cap);
    if (!s) return NULL;
    size_t n = 0;
#define DAZU(...) do { int w = snprintf(s + n, cap - n, __VA_ARGS__); if (w > 0) n += (size_t)w < cap - n ? (size_t)w : cap - n - 1; } while (0)
    LB_SPERREN();
    int64_t t = jetzt_ms();
    DAZU("{\"dauer_ms\":%lld,\"aufnahmen\":%lu,\"lo\":%d,\"zeit\":%lld,\"spektrum\":[", (long long)(t - s_lb_seit), (unsigned long)s_lb_aufnahmen, LB_LO, (long long)time(NULL));
    // nur abgedeckte MHz: [mhz, snr_db, belegt_promille]
    bool erst = true;
    for (int i = 0; i < LB_N && n < cap - 200; i++) {
        if (!s_lb_gesehen[i]) continue;
        // belegt zählt Bins (3,2 je MHz) pro Abschnitt → auf Anteil normieren
        unsigned promille = (unsigned)(1000.0f * s_lb_belegt[i] / (s_lb_gesehen[i] * (1.0f / AN_BIN_MHZ)));
        if (promille > 1000) promille = 1000;
        DAZU("%s[%d,%.1f,%u]", erst ? "" : ",", LB_LO + i, s_lb_snr2[i] * 0.5f, promille);
        erst = false;
    }
    DAZU("],\"funde\":[");
    // stärkste zuerst
    unsigned reihe[LB_FUNDE];
    for (unsigned i = 0; i < s_lb_nf; i++) reihe[i] = i;
    for (unsigned i = 0; i < s_lb_nf; i++)
        for (unsigned j = i + 1; j < s_lb_nf; j++)
            if (s_lb_f[reihe[j]].anzahl > s_lb_f[reihe[i]].anzahl) { unsigned q = reihe[i]; reihe[i] = reihe[j]; reihe[j] = q; }
    for (unsigned q = 0; q < s_lb_nf && n < cap - 200; q++) {
        unsigned i = reihe[q];
        DAZU("%s{\"art\":\"%s\",\"mhz\":%.2f,\"breite\":%.2f,\"snr\":%.1f,\"anzahl\":%lu,\"vor_ms\":%lld}", q ? "," : "",
             ART_NAME[s_lb_f[i].art], s_lb_f[i].mhz, s_lb_f[i].breite, s_lb_f[i].snr,
             (unsigned long)s_lb_f[i].anzahl, (long long)(t - s_lb_f[i].zuletzt));
    }
    LB_FREIGEBEN();
    DAZU("],\"stoertoene\":[");
    {
        float sm[24], sd[24];
        unsigned ns = an_stoertoene(sm, sd, 24);
        for (unsigned j = 0; j < ns; j++) DAZU("%s[%.2f,%.1f]", j ? "," : "", sm[j], sd[j]);
    }
    DAZU("],\"regeln\":[");
    for (unsigned j = 0; j < k->n_regeln; j++) DAZU("%s%.3f", j ? "," : "", s_huell[j]);
    DAZU("]}");
#undef DAZU
    return s;
}
