#include "konfig.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#if __has_include("geheim.h") && !defined(AUSLIEFERUNG)
#include "geheim.h"          // nicht im Git, nur Entwicklerbauten: #define GEHEIM_SSID "…" / GEHEIM_PASS "…"
#endif
#ifndef GEHEIM_SSID
#define GEHEIM_SSID ""
#define GEHEIM_PASS ""
#endif

const char *const REGEL_ART_NAME[R_ANZ] = { "bt", "wlan", "zigbee", "analog", "bereich", "alles" };

#define NVS_RAUM "aether"
#define NVS_KEY  "konfig"

static konfig_t s_k;
static SemaphoreHandle_t s_sperre;
static uint32_t s_stand;

static void regel(regel_t *r, bool an, const char *name, uint8_t art, float von, float bis,
                  uint8_t cr, uint8_t cg, uint8_t cb, float schwelle, const char *quelle)
{
    memset(r, 0, sizeof *r);
    r->an = an; r->art = art; r->von = von; r->bis = bis;
    r->r = cr; r->g = cg; r->b = cb;
    r->schwelle = schwelle; r->spanne = 30; r->dauer = 0; r->hell = 100; r->kanal = 0;
    snprintf(r->name, sizeof r->name, "%s", name);
    snprintf(r->quelle, sizeof r->quelle, "%s", quelle);
}

void konfig_vorgabe(konfig_t *k)
{
    memset(k, 0, sizeof *k);
    snprintf(k->ssid, sizeof k->ssid, "%s", GEHEIM_SSID);
    snprintf(k->pass, sizeof k->pass, "%s", GEHEIM_PASS);
    snprintf(k->name, sizeof k->name, "etherbulb");
    k->betrieb = BETRIEB_MISCH;   // seit 15.10.2026: WLAN läuft neben dem SDR (PHY-Bus-Rückgabe), Rückfall auf Wechsel automatisch
    k->wlan_warte_s = 120;
    k->leerlauf_s = 180;
    k->fenster_min = 10;
    k->fenster_s = 45;
    k->misch_methode = 1;
    k->hell = 80;
    k->abkling_ms = 800;
    k->grundlicht = 0;
    k->grund_nach_ms = 3000;
    k->mischen = 0;
    k->verst = 45;
    k->spiegeln = true;      // am 14.10.2026 gemessen: I/Q sind beim C3 vertauscht (WLAN Kanal 4 lag gespiegelt)
    k->erkennung_db = 10;
    k->n_regeln = 3;
    regel(&k->regel[0], true,  "Bluetooth", R_BT,     2400, 2484, 0x1e, 0x5b, 0xff, 12, "ble");
    regel(&k->regel[1], true,  "Wi-Fi",     R_WLAN,   2400, 2484, 0x00, 0xe0, 0x70, 12, "wifi24");
    regel(&k->regel[2], false, "Zigbee / Thread", R_ZIGBEE, 2400, 2484, 0xff, 0x7a, 0x00, 12, "zigbee");
}

// ---------- JSON ----------

static void farbe_hex(char *out, uint8_t r, uint8_t g, uint8_t b) { snprintf(out, 8, "#%02x%02x%02x", r, g, b); }
static bool hex_farbe(const char *s, uint8_t *r, uint8_t *g, uint8_t *b)
{
    unsigned v;
    if (!s || s[0] != '#' || strlen(s) != 7 || sscanf(s + 1, "%6x", &v) != 1) return false;
    *r = v >> 16; *g = (v >> 8) & 255; *b = v & 255;
    return true;
}

char *konfig_als_json(const konfig_t *k, bool mit_geheim)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "ssid", k->ssid);
    cJSON_AddStringToObject(o, "pass", mit_geheim ? k->pass : (k->pass[0] ? "********" : ""));
    cJSON_AddStringToObject(o, "name", k->name);
    cJSON_AddNumberToObject(o, "betrieb", k->betrieb);
    cJSON_AddNumberToObject(o, "wlan_warte_s", k->wlan_warte_s);
    cJSON_AddNumberToObject(o, "leerlauf_s", k->leerlauf_s);
    cJSON_AddNumberToObject(o, "fenster_min", k->fenster_min);
    cJSON_AddNumberToObject(o, "fenster_s", k->fenster_s);
    cJSON_AddNumberToObject(o, "misch_methode", k->misch_methode);
    cJSON_AddNumberToObject(o, "hell", k->hell);
    cJSON_AddNumberToObject(o, "abkling_ms", k->abkling_ms);
    cJSON_AddNumberToObject(o, "grundlicht", k->grundlicht);
    cJSON_AddNumberToObject(o, "grund_nach_ms", k->grund_nach_ms);
    cJSON_AddNumberToObject(o, "mischen", k->mischen);
    cJSON_AddNumberToObject(o, "ausgabe", k->ausgabe);
    cJSON_AddNumberToObject(o, "verst", k->verst);
    cJSON_AddBoolToObject(o, "spiegeln", k->spiegeln);
    cJSON_AddNumberToObject(o, "erkennung_db", k->erkennung_db);
    cJSON *a = cJSON_AddArrayToObject(o, "regeln");
    for (unsigned j = 0; j < k->n_regeln; j++) {
        const regel_t *r = &k->regel[j];
        cJSON *x = cJSON_CreateObject();
        char f[8]; farbe_hex(f, r->r, r->g, r->b);
        cJSON_AddBoolToObject(x, "an", r->an);
        cJSON_AddStringToObject(x, "name", r->name);
        cJSON_AddStringToObject(x, "art", REGEL_ART_NAME[r->art < R_ANZ ? r->art : R_BEREICH]);
        cJSON_AddNumberToObject(x, "von", r->von);
        cJSON_AddNumberToObject(x, "bis", r->bis);
        cJSON_AddStringToObject(x, "farbe", f);
        cJSON_AddNumberToObject(x, "schwelle", r->schwelle);
        cJSON_AddNumberToObject(x, "spanne", r->spanne);
        cJSON_AddNumberToObject(x, "dauer", r->dauer);
        cJSON_AddNumberToObject(x, "hell", r->hell);
        cJSON_AddNumberToObject(x, "kanal", r->kanal);
        cJSON_AddStringToObject(x, "quelle", r->quelle);
        cJSON_AddItemToArray(a, x);
    }
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}

static bool zahl(const cJSON *o, const char *n, double lo, double hi, double *v, char *fehler, size_t cap)
{
    const cJSON *x = cJSON_GetObjectItemCaseSensitive(o, n);
    if (!x) return false;
    if (!cJSON_IsNumber(x) || x->valuedouble < lo || x->valuedouble > hi) {
        snprintf(fehler, cap, "%s must be between %g and %g", n, lo, hi);
        return false;
    }
    *v = x->valuedouble;
    return true;
}

static void text(const cJSON *o, const char *n, char *ziel, size_t cap)
{
    const cJSON *x = cJSON_GetObjectItemCaseSensitive(o, n);
    if (cJSON_IsString(x) && x->valuestring) snprintf(ziel, cap, "%s", x->valuestring);
}

bool konfig_aus_json(konfig_t *k, const char *json, char *fehler, size_t cap)
{
    fehler[0] = 0;
    cJSON *o = cJSON_Parse(json);
    if (!o) { snprintf(fehler, cap, "not valid JSON"); return false; }
    konfig_t n = *k;
    double v;
    text(o, "ssid", n.ssid, sizeof n.ssid);
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(o, "pass");
    if (cJSON_IsString(p) && p->valuestring && strcmp(p->valuestring, "********") != 0)
        snprintf(n.pass, sizeof n.pass, "%s", p->valuestring);
    text(o, "name", n.name, sizeof n.name);
    if (zahl(o, "betrieb", 0, 2, &v, fehler, cap)) n.betrieb = (uint8_t)v;
    if (zahl(o, "wlan_warte_s", 0, 3600, &v, fehler, cap)) n.wlan_warte_s = (uint16_t)v;
    if (zahl(o, "leerlauf_s", 30, 7200, &v, fehler, cap)) n.leerlauf_s = (uint16_t)v;
    if (zahl(o, "fenster_min", 0, 1440, &v, fehler, cap)) n.fenster_min = (uint16_t)v;
    if (zahl(o, "fenster_s", 15, 600, &v, fehler, cap)) n.fenster_s = (uint16_t)v;
    if (zahl(o, "misch_methode", 1, 2, &v, fehler, cap)) n.misch_methode = (uint8_t)v;
    if (zahl(o, "hell", 1, 100, &v, fehler, cap)) n.hell = (uint8_t)v;
    if (zahl(o, "abkling_ms", 0, 20000, &v, fehler, cap)) n.abkling_ms = (uint16_t)v;
    if (zahl(o, "grundlicht", 0, 100, &v, fehler, cap)) n.grundlicht = (uint8_t)v;
    if (zahl(o, "grund_nach_ms", 0, 60000, &v, fehler, cap)) n.grund_nach_ms = (uint16_t)v;
    if (zahl(o, "mischen", 0, 1, &v, fehler, cap)) n.mischen = (uint8_t)v;
    if (zahl(o, "ausgabe", 0, 1, &v, fehler, cap)) n.ausgabe = (uint8_t)v;
    if (zahl(o, "verst", -1, 79, &v, fehler, cap)) n.verst = (int8_t)v;
    if (zahl(o, "erkennung_db", 6, 30, &v, fehler, cap)) n.erkennung_db = (float)v;
    const cJSON *sp = cJSON_GetObjectItemCaseSensitive(o, "spiegeln");
    if (cJSON_IsBool(sp)) n.spiegeln = cJSON_IsTrue(sp);
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, "regeln");
    if (cJSON_IsArray(a)) {
        int cnt = cJSON_GetArraySize(a);
        if (cnt > REGELN_MAX) { snprintf(fehler, cap, "at most %d rules", REGELN_MAX); cJSON_Delete(o); return false; }
        n.n_regeln = 0;
        const cJSON *x;
        cJSON_ArrayForEach(x, a) {
            regel_t r; memset(&r, 0, sizeof r);
            r.spanne = 30; r.schwelle = 12; r.hell = 100; r.kanal = 0;
            const cJSON *an = cJSON_GetObjectItemCaseSensitive(x, "an");
            r.an = cJSON_IsTrue(an);
            text(x, "name", r.name, sizeof r.name);
            text(x, "quelle", r.quelle, sizeof r.quelle);
            char art[16] = "bereich"; text(x, "art", art, sizeof art);
            r.art = R_BEREICH;
            for (int j = 0; j < R_ANZ; j++) if (!strcmp(art, REGEL_ART_NAME[j])) r.art = j;
            if (zahl(x, "von", 1800, 2800, &v, fehler, cap)) r.von = (float)v;
            if (zahl(x, "bis", 1800, 2800, &v, fehler, cap)) r.bis = (float)v;
            if (zahl(x, "schwelle", 3, 60, &v, fehler, cap)) r.schwelle = (float)v;
            if (zahl(x, "spanne", 3, 80, &v, fehler, cap)) r.spanne = (float)v;
            if (zahl(x, "dauer", 0, 1, &v, fehler, cap)) r.dauer = (float)v;
            if (zahl(x, "hell", 0, 100, &v, fehler, cap)) r.hell = (uint8_t)v;
            if (zahl(x, "kanal", 0, 5, &v, fehler, cap)) r.kanal = (uint8_t)v;
            char f[16] = "#ffffff"; text(x, "farbe", f, sizeof f);
            if (!hex_farbe(f, &r.r, &r.g, &r.b)) { snprintf(fehler, cap, "colour \"%s\" is not #rrggbb", f); }
            if (!r.von && !r.bis) { r.von = 2400; r.bis = 2484; }
            if (r.bis < r.von) { float t = r.von; r.von = r.bis; r.bis = t; }
            if (fehler[0]) break;
            n.regel[n.n_regeln++] = r;
        }
    }
    cJSON_Delete(o);
    if (fehler[0]) return false;
    *k = n;
    return true;
}

// ---------- NVS ----------

bool konfig_laden(konfig_t *k)
{
    konfig_vorgabe(k);
    nvs_handle_t h;
    if (nvs_open(NVS_RAUM, NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = 0;
    bool ok = false;
    if (nvs_get_blob(h, NVS_KEY, NULL, &len) == ESP_OK && len > 1 && len < 8192) {
        char *s = malloc(len + 1);
        if (s && nvs_get_blob(h, NVS_KEY, s, &len) == ESP_OK) {
            s[len] = 0;
            char fehler[96];
            ok = konfig_aus_json(k, s, fehler, sizeof fehler);
        }
        free(s);
    }
    nvs_close(h);
    return ok;
}

bool konfig_speichern(const konfig_t *k)
{
    char *s = konfig_als_json(k, true);
    if (!s) return false;
    nvs_handle_t h;
    bool ok = nvs_open(NVS_RAUM, NVS_READWRITE, &h) == ESP_OK;
    if (ok) {
        ok = nvs_set_blob(h, NVS_KEY, s, strlen(s)) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    free(s);
    return ok;
}

// ---------- geteilt ----------

static void sperre_anlegen(void) { if (!s_sperre) s_sperre = xSemaphoreCreateMutex(); }
void konfig_holen(konfig_t *aus)
{
    sperre_anlegen();
    xSemaphoreTake(s_sperre, portMAX_DELAY);
    *aus = s_k;
    xSemaphoreGive(s_sperre);
}
void konfig_setzen(const konfig_t *ein)
{
    sperre_anlegen();
    xSemaphoreTake(s_sperre, portMAX_DELAY);
    s_k = *ein;
    s_stand++;
    xSemaphoreGive(s_sperre);
}
uint32_t konfig_stand(void) { return s_stand; }
