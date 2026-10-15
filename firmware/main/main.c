// Etherbulb (Arbeitsname Ätherlicht) — eine Lampe, die Funk sichtbar macht.
//
// ESP32-C3 in der Athom-E27-Birne: Das WLAN-Funkteil arbeitet als SDR
// (ESPARGOS ESP-SDR), die Analyse ordnet Signale ein, Regeln machen daraus
// Farbe. Zustände:
//   EINRICHTEN  WLAN + Weboberfläche. Nach dem Einschalten für wlan_warte_s,
//               jeder Seitenaufruf verlängert um leerlauf_s. Danach LAUSCHEN.
//   LAUSCHEN    Funkteil gehört dem SDR, kein WLAN. Alle fenster_min Minuten
//               kurz ins WLAN (FENSTER); wer dann die Seite öffnet, bleibt.
//   PROBE       Probelauf aus der Weboberfläche, danach zurück ins WLAN.
//   MISCH       experimentell: WLAN bleibt verbunden, das SDR nimmt
//               zwischendurch auf und gibt das Funkteil jedes Mal zurück.
//   RETTUNG     nach 7× schnellem Schalten: nur eigenes Netz + Update-Seite.
// Schalten: 3× schnell → 30 min Einrichten; 7× → Rettung.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "analyse.h"
#include "konfig.h"
#include "led.h"
#include "netz.h"
#include "protokoll.h"
#include "regeln.h"
#include "sdr.h"
#include "steuer.h"
#include "web.h"
#include "umzug.h"
#include "brett.h"
#include "driver/gpio.h"

#define PROBEN 16128u                 // 63 Abschnitte à 256 = 201,6 µs
#define SCHALT_FENSTER_MS 3000        // so kurz muss ein „Ein“ sein, damit es zählt
#define SCHALT_EINRICHTEN 3
#define SCHALT_RETTUNG 7

typedef enum { Z_EINRICHTEN, Z_LAUSCHEN, Z_FENSTER, Z_PROBE, Z_MISCH, Z_RETTUNG } zustand_t;
static const char *const Z_NAME[] = { "einrichten", "lauschen", "fenster", "probe", "misch", "rettung" };

static volatile zustand_t s_z = Z_EINRICHTEN;
static volatile int64_t s_einrichten_bis_ms;    // EINRICHTEN → LAUSCHEN
static volatile int64_t s_fenster_bis_ms, s_naechstes_fenster_ms;
static volatile int64_t s_probe_bis_ms;
static volatile bool s_will_lauschen, s_will_einrichten, s_will_einrichten_lang;
static volatile unsigned s_will_probe_s, s_probe_mhz, s_probe_fang;
static volatile int64_t s_vorschau_bis_ms;
static float s_vorschau[4];
static volatile bool s_konfig_neu = true;
static uint32_t s_schalten;
static bool s_misch_ok;
static steuer_zustand_t s_info;

static int64_t jetzt_ms(void) { return esp_timer_get_time() / 1000; }

// ---------- Absturz-Rückfall (der ESPHome-Bootloader hat kein Rollback) ----------
#define SIEGEL 0xA37E11C7u
static RTC_NOINIT_ATTR uint32_t s_abst, s_abst_siegel;
static void abst_loeschen(void *a) { s_abst = 0; }

static void notrueckkehr_pruefen(esp_reset_reason_t r)
{
    if (s_abst_siegel != SIEGEL || r == ESP_RST_POWERON || r == ESP_RST_BROWNOUT) { s_abst = 0; s_abst_siegel = SIEGEL; }
    bool absturz = r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
    if (absturz && ++s_abst >= 3) {
        s_abst = 0;
        const esp_partition_t *andere = esp_ota_get_next_update_partition(NULL);
        if (andere && andere != esp_ota_get_running_partition() && esp_ota_set_boot_partition(andere) == ESP_OK) {
            ESP_LOGE("main", "Third crash in a row — falling back to %s", andere->label);
            esp_restart();
        }
        // Nur ein Slot, aber ein Werks-Abbild (Tasmota-Safeboot): gelöschte
        // otadata lassen den Bootloader das Werks-Abbild starten.
        const esp_partition_t *werk = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
        const esp_partition_t *od = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, NULL);
        if (werk && od && esp_partition_erase_range(od, 0, od->size) == ESP_OK) {
            ESP_LOGE("main", "Third crash in a row — falling back to factory image %s", werk->label);
            esp_restart();
        }
    }
    const esp_timer_create_args_t ta = { .callback = abst_loeschen, .name = "abst0" };
    esp_timer_handle_t t;
    if (esp_timer_create(&ta, &t) == ESP_OK) esp_timer_start_once(t, 120ULL * 1000000ULL);
}

// ---------- Schaltzähler (Strom aus/ein in schneller Folge) ----------
static void schalt_nullen(void *a)
{
    nvs_handle_t h;
    if (nvs_open("aether", NVS_READWRITE, &h) == ESP_OK) { nvs_set_u8(h, "schalt", 0); nvs_commit(h); nvs_close(h); }
}

static uint32_t schalt_zaehlen(esp_reset_reason_t r)
{
    nvs_handle_t h;
    uint8_t n = 0;
    if (nvs_open("aether", NVS_READWRITE, &h) != ESP_OK) return 0;
    nvs_get_u8(h, "schalt", &n);
    // Nur echtes Einschalten zählt; Neustarts aus Software/Update nullen.
    if (r == ESP_RST_POWERON || r == ESP_RST_BROWNOUT) n = n < 250 ? n + 1 : n;
    else n = 0;
    nvs_set_u8(h, "schalt", n);
    nvs_commit(h);
    nvs_close(h);
    const esp_timer_create_args_t ta = { .callback = schalt_nullen, .name = "schalt0" };
    esp_timer_handle_t t;
    if (esp_timer_create(&ta, &t) == ESP_OK) esp_timer_start_once(t, SCHALT_FENSTER_MS * 1000ULL);
    return n;
}

// ---------- Taster (nur Geräte mit Taster, z. B. SP530E) ----------
// kurz drücken → 30 min Einrichten; 5 s halten → Rettung (wie 3×/7× Schalten).
static bool rettung_vorgemerkt(void)
{
    nvs_handle_t h;
    uint8_t r = 0;
    if (nvs_open("aether", NVS_READWRITE, &h) != ESP_OK) return false;
    nvs_get_u8(h, "rettung", &r);
    if (r) { nvs_set_u8(h, "rettung", 0); nvs_commit(h); }
    nvs_close(h);
    return r != 0;
}

#if BRETT_TASTER >= 0
static void taster_task(void *arg)
{
    gpio_config_t c = { .pin_bit_mask = 1ULL << BRETT_TASTER, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&c);
    int gedrueckt_ms = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        if (gpio_get_level(BRETT_TASTER) == 0) {
            gedrueckt_ms += 20;
            if (gedrueckt_ms == 5000) {
                prot("Button held 5 s → rescue mode");
                nvs_handle_t h;
                if (nvs_open("aether", NVS_READWRITE, &h) == ESP_OK) { nvs_set_u8(h, "rettung", 1); nvs_commit(h); nvs_close(h); }
                vTaskDelay(pdMS_TO_TICKS(200));
                esp_restart();
            }
        } else {
            if (gedrueckt_ms >= 60 && gedrueckt_ms < 1500) {
                prot("Button pressed → setup for 30 min");
                s_will_einrichten_lang = true;
            }
            gedrueckt_ms = 0;
        }
    }
}
#endif

static void blinken(float r, float g, float b, int mal)
{
    for (int j = 0; j < mal; j++) {
        led_sofort_farbe(r, g, b); vTaskDelay(pdMS_TO_TICKS(180));
        led_sofort_farbe(0, 0, 0); vTaskDelay(pdMS_TO_TICKS(180));
    }
}

// ---------- Steuerung aus der Weboberfläche ----------
void steuer_zugriff(void)
{
    int64_t t = jetzt_ms();
    konfig_t k;
    konfig_holen(&k);
    int64_t bis = t + (int64_t)k.leerlauf_s * 1000;
    if (s_z == Z_EINRICHTEN && bis > s_einrichten_bis_ms) s_einrichten_bis_ms = bis;
    if (s_z == Z_FENSTER) s_will_einrichten = true;
}
void steuer_lauschen(void) { s_will_lauschen = true; }
static volatile bool s_pause;
void steuer_pause(bool an) { s_pause = an; }
void steuer_probe(unsigned s, unsigned mhz, unsigned fang) { s_probe_mhz = mhz; s_probe_fang = fang; s_will_probe_s = s; }
void steuer_konfig_neu(void) { s_konfig_neu = true; }
void steuer_vorschau(float r, float g, float b, float weiss, unsigned ms)
{
    s_vorschau[0] = r; s_vorschau[1] = g; s_vorschau[2] = b; s_vorschau[3] = weiss;
    s_vorschau_bis_ms = jetzt_ms() + ms;
}
void steuer_zustand(steuer_zustand_t *z)
{
    *z = s_info;
    z->zustand = Z_NAME[s_z];
    int64_t t = jetzt_ms();
    z->lauschen_in_s = s_z == Z_EINRICHTEN && s_einrichten_bis_ms > t ? (uint32_t)((s_einrichten_bis_ms - t) / 1000) : 0;
    z->probe_rest_s = s_z == Z_PROBE && s_probe_bis_ms > t ? (uint32_t)((s_probe_bis_ms - t) / 1000) : 0;
    z->misch_ok = s_misch_ok;
    z->neustarts_schnell = s_schalten;
}

// ---------- Zustandswechsel ----------
static void zu_einrichten(const konfig_t *k, int64_t dauer_ms)
{
    s_z = Z_EINRICHTEN;
    s_einrichten_bis_ms = jetzt_ms() + dauer_ms;
    netz_einrichten(k);
    sdr_neu_vorbereiten();
    prot("→ SETUP (%lld s)", (long long)(dauer_ms / 1000));
}

static void zu_lauschen(const konfig_t *k)
{
    s_z = Z_LAUSCHEN;
    netz_lauschen();
    sdr_neu_vorbereiten();
    s_naechstes_fenster_ms = k->fenster_min ? jetzt_ms() + (int64_t)k->fenster_min * 60000 : INT64_MAX;
    prot("→ LISTENING%s", k->fenster_min ? "" : " (no Wi-Fi windows)");
}

// ---------- Lauschen: ein Schritt ----------
static an_ergebnis_t s_erg;
static plan_t s_plan;
static unsigned s_plan_i, s_verweilen = 1;
static int64_t s_takt_ms, s_rate_ms;
static uint32_t s_rate_n;

static void plan_neu(const konfig_t *k)
{
    regeln_plan(k, &s_plan);
    s_plan_i = 0;
    s_verweilen = 1;
    for (unsigned j = 1; j < s_plan.n; j++)
        if (s_plan.mitte[j] > s_plan.mitte[0] + 40 || s_plan.mitte[j] + 40 < s_plan.mitte[0]) s_verweilen = 8;
    s_info.plan_n = s_plan.n;
    for (unsigned j = 0; j < s_plan.n && j < 6; j++) s_info.plan[j] = s_plan.mitte[j];
    an_einstellung_t e = { .schritt = 2, .schwelle_db = k->erkennung_db, .spiegeln = k->spiegeln, .bild_db = 18.0f };
    an_einstellen(&e);
    sdr_verstaerkung(k->verst);
    sdr_bandbreite(0);
    led_helligkeit(k->hell / 100.0f);
    led_blende_ms(60);
    char p[64] = ""; size_t q = 0;
    for (unsigned j = 0; j < s_plan.n; j++) q += snprintf(p + q, sizeof p - q, " %u", s_plan.mitte[j]);
    prot("Scan plan:%s MHz, %u rules, gain %d", p, k->n_regeln, k->verst);
}

static bool lausch_schritt(const konfig_t *k)
{
    if (!s_plan.n) return false;
    // Liegen die Mitten weit auseinander, kostet jeder Wechsel eine
    // Kalibrierung — dann je Mitte mehrere Aufnahmen hintereinander.
    unsigned mitte = s_plan.mitte[(s_plan_i++ / s_verweilen) % s_plan.n];
    if (s_z == Z_PROBE && s_probe_mhz >= EMPFANG_MIN_MHZ && s_probe_mhz <= EMPFANG_MAX_MHZ) mitte = s_probe_mhz;
    an_fenster_t f[AN_FENSTER_MAX];
    uint8_t idx[AN_FENSTER_MAX];
    unsigned nf = regeln_fenster(k, mitte, f, idx);
    const uint32_t *w;
    uint32_t us;
    if (!sdr_aufnehmen(mitte, PROBEN, &w, &us)) return false;
    s_info.aufnahme_us = us;
    an_schnappschuss(w, PROBEN, mitte, f, nf, &s_erg);
    s_info.analyse_us = an_letzte_dauer_us();
    s_info.fft_us = an_letzte_fft_us();
    regeln_auswerten(k, &s_erg, idx, nf);
    lauschbild_eintragen(&s_erg);
    s_rate_n++;
    return true;
}

static void licht_takt(const konfig_t *k, bool atmen_einrichten)
{
    int64_t t = jetzt_ms();
    float dt = s_takt_ms ? (t - s_takt_ms) / 1000.0f : 0.02f;
    if (dt < 0.015f) return;
    s_takt_ms = t;
    float r, g, b;
    uint32_t ruhig;
    regeln_takt(k, dt, &r, &g, &b, &ruhig);
    if (t < s_vorschau_bis_ms) {
        if (s_vorschau[3] > 0) led_weiss(s_vorschau[3]);
        else led_farbe(s_vorschau[0], s_vorschau[1], s_vorschau[2]);
        return;
    }
    if (atmen_einrichten) {
        // Einrichten: ruhiges Atmen in Violett (Farbe, kein Weiß)
        float a = 0.08f + 0.10f * (0.5f + 0.5f * sinf(t / 1000.0f * 2.0f * (float)M_PI / 4.0f));
        led_farbe(a * 0.55f, a * 0.25f, a);
        return;
    }
#if !BRETT_SPERRE
    if (k->ausgabe == 1) {              // ein Streifen je Regel (SP530E)
        float v[5];
        regeln_kanalpegel(k, v);
        bool was = false;
        for (int c = 0; c < 5; c++) if (v[c] > 0.003f) was = true;
        if (!was && k->grundlicht && ruhig >= k->grund_nach_ms) for (int c = 0; c < 5; c++) v[c] = k->grundlicht / 100.0f;
        led_kanaele(v);
        return;
    }
#endif
    if (r + g + b > 0.003f) led_farbe(r, g, b);
    else if (k->grundlicht && ruhig >= k->grund_nach_ms) led_weiss(k->grundlicht / 100.0f);
    else led_farbe(0, 0, 0);
}

static void rate_messen(void)
{
    int64_t t = jetzt_ms();
    if (!s_rate_ms) s_rate_ms = t;
    if (t - s_rate_ms >= 2000) {
        s_info.aufnahmen_s = (uint32_t)(s_rate_n * 1000 / (t - s_rate_ms));
        s_rate_n = 0; s_rate_ms = t;
    }
}

// ---------- Mischbetrieb (experimentell) ----------
static int64_t s_misch_ohne_netz_seit, s_misch_mit_netz_seit;

static void misch_pruefen(konfig_t *k)
{
    int64_t t = jetzt_ms();
    if (netz_verbunden()) {
        s_misch_ohne_netz_seit = 0;
        if (!s_misch_mit_netz_seit) s_misch_mit_netz_seit = t;
        if (!s_misch_ok && t - s_misch_mit_netz_seit > 120000) {
            s_misch_ok = true;
            prot("Mixed mode: Wi-Fi stable for 2 min next to the SDR (method %u)", k->misch_methode);
        }
        return;
    }
    s_misch_mit_netz_seit = 0;
    if (!s_misch_ohne_netz_seit) s_misch_ohne_netz_seit = t;
    if (t - s_misch_ohne_netz_seit > 60000) {
        // Rückfall: 60 s ohne Netz → Wechselbetrieb speichern und neu starten
        prot("Mixed mode: 60 s without Wi-Fi — back to alternating mode, restarting");
        k->betrieb = BETRIEB_WECHSEL;
        konfig_setzen(k);
        konfig_speichern(k);
        vTaskDelay(pdMS_TO_TICKS(300));
        esp_restart();
    }
}

// ---------- Hauptschleife ----------
static void ablauf_task(void *arg)
{
    konfig_t k;
    konfig_holen(&k);
    bool rettung = s_schalten >= SCHALT_RETTUNG || rettung_vorgemerkt();
    if (rettung) {
        s_z = Z_RETTUNG;
        netz_rettung();
    } else if (k.betrieb == BETRIEB_MISCH) {
        s_z = Z_MISCH;
        netz_einrichten(&k);
        prot("→ MIXED MODE (Wi-Fi + listening, method %u)", k.misch_methode);
    } else if (s_schalten >= SCHALT_EINRICHTEN) {
        zu_einrichten(&k, 30 * 60000);
    } else if (k.betrieb == BETRIEB_NUR_LAUSCHEN || k.wlan_warte_s == 0) {
        zu_lauschen(&k);
    } else {
        zu_einrichten(&k, (int64_t)k.wlan_warte_s * 1000);
    }

    for (;;) {
        if (s_konfig_neu) {
            s_konfig_neu = false;
            konfig_holen(&k);
            plan_neu(&k);
        }
        int64_t t = jetzt_ms();
        rate_messen();
        if (s_will_einrichten_lang) {
            s_will_einrichten_lang = false;
            if (s_z == Z_MISCH) s_einrichten_bis_ms = t + 30 * 60000;     // im Mischbetrieb ist die Seite ohnehin da
            else if (s_z != Z_RETTUNG) zu_einrichten(&k, 30 * 60000);
        }
        switch (s_z) {
        case Z_RETTUNG: {
            float a = 0.10f + 0.15f * (0.5f + 0.5f * sinf(t / 1000.0f * 2.0f * (float)M_PI / 1.5f));
            if (t < s_vorschau_bis_ms) licht_takt(&k, false);
            else led_farbe(a, a * 0.45f, 0);    // Orange pulsierend
            vTaskDelay(pdMS_TO_TICKS(30));
            break;
        }
        case Z_EINRICHTEN:
            netz_pflege();
            licht_takt(&k, true);
            if (s_will_probe_s) {
                unsigned s = s_will_probe_s; s_will_probe_s = 0;
                vTaskDelay(pdMS_TO_TICKS(400));        // Antwort an den Browser rausgehen lassen
                lauschbild_leeren();
                regeln_zuruecksetzen();
                netz_lauschen();
                sdr_neu_vorbereiten();
                s_z = Z_PROBE;
                s_probe_bis_ms = jetzt_ms() + s * 1000;
                prot("→ TEST RUN (%u s)", s);
            } else if (s_will_lauschen || (k.n_regeln && t >= s_einrichten_bis_ms && k.wlan_warte_s)) {
                s_will_lauschen = false;
                vTaskDelay(pdMS_TO_TICKS(400));
                lauschbild_leeren();
                zu_lauschen(&k);
            } else vTaskDelay(pdMS_TO_TICKS(30));
            break;
        case Z_PROBE:
        case Z_LAUSCHEN:
            lausch_schritt(&k);
            licht_takt(&k, false);
            if (s_z == Z_PROBE && s_probe_fang && s_erg.aktiv >= s_probe_fang) {
                prot("Test run: kept capture at %u MHz with %u/%u active segments", s_erg.mitte_mhz, s_erg.aktiv, s_erg.abschnitte);
                zu_einrichten(&k, (int64_t)k.leerlauf_s * 1000);
            } else if (s_z == Z_PROBE && t >= s_probe_bis_ms) {
                zu_einrichten(&k, (int64_t)k.leerlauf_s * 1000);
            } else if (s_z == Z_LAUSCHEN && t >= s_naechstes_fenster_ms) {
                s_z = Z_FENSTER;
                s_fenster_bis_ms = t + (int64_t)k.fenster_s * 1000;
                s_will_einrichten = false;
                netz_einrichten(&k);
                prot("→ WI-FI WINDOW (%u s)", k.fenster_s);
            }
            vTaskDelay(1);
            break;
        case Z_FENSTER:
            netz_pflege();
            licht_takt(&k, false);
            if (s_will_einrichten) {
                s_will_einrichten = false;
                s_z = Z_EINRICHTEN;
                s_einrichten_bis_ms = t + (int64_t)k.leerlauf_s * 1000;
                prot("Window used → SETUP");
            } else if (t >= s_fenster_bis_ms) {
                zu_lauschen(&k);
            }
            vTaskDelay(pdMS_TO_TICKS(30));
            break;
        case Z_MISCH:
            misch_pruefen(&k);
            netz_pflege();
            if (netz_verbunden() && !s_pause) {
                lausch_schritt(&k);
                sdr_zurueckgeben(k.misch_methode, netz_kanal_mhz());
            }
            licht_takt(&k, false);
            vTaskDelay(pdMS_TO_TICKS(15));     // WLAN zwischen zwei Aufnahmen atmen lassen
            break;
        }
    }
}

void app_main(void)
{
    esp_reset_reason_t grund = esp_reset_reason();
    notrueckkehr_pruefen(grund);
    prot_init();
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    umzug_pruefen();          // Tasmota-Layout? Dann Tabelle umziehen und neu starten.
    s_schalten = schalt_zaehlen(grund);
    const esp_app_desc_t *d = esp_app_get_description();
    prot("Etherbulb %s (%s %s) on %s, boot reason %d, quick power cycles %lu", d->version, d->date, d->time, BRETT_NAME, (int)grund, (unsigned long)s_schalten);

    led_init();
    konfig_t k;
    bool geladen = konfig_laden(&k);
    konfig_setzen(&k);
    prot("Settings %s, %u rules, mode %u", geladen ? "loaded" : "at defaults", k.n_regeln, k.betrieb);
    an_init();
    lauschbild_leeren();

    // Schaltzeichen: 3× → drei violette Blitze, 7× → sieben orange
    if (s_schalten >= SCHALT_RETTUNG) blinken(1.0f, 0.45f, 0, 7);
    else if (s_schalten >= SCHALT_EINRICHTEN) blinken(0.6f, 0.25f, 1.0f, 3);

    netz_init(k.name);
    // Frisch geflasht und kein WLAN eingetragen? Dann die Zugangsdaten der
    // Vorgänger-Firmware übernehmen, falls der WLAN-Treiber sie gespeichert hat.
    if (!k.ssid[0] && netz_gespeichertes_wlan(k.ssid, sizeof k.ssid, k.pass, sizeof k.pass)) {
        prot("Wi-Fi \"%s\" taken over from the previous firmware", k.ssid);
        konfig_setzen(&k);
        konfig_speichern(&k);
    }
    web_start();
    xTaskCreate(ablauf_task, "ablauf", 8192, NULL, 4, NULL);
#if BRETT_TASTER >= 0
    xTaskCreate(taster_task, "taster", 2560, NULL, 3, NULL);
#endif

    // Nach 60 s ohne Absturz als gültig stempeln (für Bootloader mit Rollback)
    vTaskDelay(pdMS_TO_TICKS(60000));
    const esp_partition_t *lauf = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(lauf, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) esp_ota_mark_app_valid_cancel_rollback();
}
