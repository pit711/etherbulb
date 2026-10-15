#include "web.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "konfig.h"
#include "led.h"
#include "netz.h"
#include "protokoll.h"
#include "regeln.h"
#include "sdr.h"
#include "steuer.h"
#include "brett.h"

extern const uint8_t seite_start[] asm("_binary_index_html_gz_start");
extern const uint8_t seite_ende[]  asm("_binary_index_html_gz_end");

static esp_err_t json_senden(httpd_req_t *req, const char *s)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s);
}

static char *rumpf_lesen(httpd_req_t *req, size_t max)
{
    if (req->content_len <= 0 || (size_t)req->content_len > max) return NULL;
    char *b = malloc(req->content_len + 1);
    if (!b) return NULL;
    int hat = 0;
    while (hat < req->content_len) {
        int n = httpd_req_recv(req, b + hat, req->content_len - hat);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) { free(b); return NULL; }
        hat += n;
    }
    b[hat] = 0;
    return b;
}

static esp_err_t h_seite(httpd_req_t *req)
{
    steuer_zugriff();
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)seite_start, seite_ende - seite_start);
}

// Englische Zustandsnamen für Apps (die deutschen bleiben für Protokoll/Seite).
static const char *zustand_en(const char *z)
{
    static const char *const T[][2] = { {"einrichten","setup"}, {"lauschen","listening"}, {"fenster","wifi-window"},
                                        {"probe","test-run"}, {"misch","mixed"}, {"rettung","rescue"} };
    for (unsigned j = 0; j < sizeof T / sizeof T[0]; j++) if (!strcmp(z, T[j][0])) return T[j][1];
    return z;
}

static esp_err_t h_status(httpd_req_t *req)
{
    steuer_zugriff();
    steuer_zustand_t z;
    steuer_zustand(&z);
    sdr_statistik_t st;
    sdr_statistik(&st);
    char ip[20];
    netz_ip(ip, sizeof ip);
    float r, g, b, w;
    led_ist(&r, &g, &b, &w);
    const esp_app_desc_t *d = esp_app_get_description();
    const esp_partition_t *lauf = esp_ota_get_running_partition();
    char plan[64] = "";
    size_t k = 0;
    time_t jetzt = 0; const char *zq = NULL;
    for (unsigned j = 0; j < z.plan_n; j++) k += snprintf(plan + k, sizeof plan - k, "%s%lu", j ? "," : "", (unsigned long)z.plan[j]);
    char s[1100];
    snprintf(s, sizeof s,
             "{\"zustand\":\"%s\",\"netz\":\"%s\",\"ip\":\"%s\",\"rssi\":%d,\"ap\":%s,\"ap_name\":\"%s\","
             "\"lauschen_in_s\":%lu,\"probe_rest_s\":%lu,\"misch_ok\":%s,"
             "\"aufnahmen_s\":%lu,\"analyse_us\":%lu,\"fft_us\":%lu,\"aufnahme_us\":%lu,\"aufnahmen\":%lu,\"fehler\":%lu,"
             "\"kalibrierungen\":%lu,\"kalibrier_us\":%lu,\"verst_max\":%u,\"plan\":[%s],"
             "\"led\":[%.3f,%.3f,%.3f,%.3f],\"sperre\":%lu,"
             "\"fw\":\"%s\",\"gebaut\":\"%s %s\",\"slot\":\"%s\",\"heap\":%lu,\"heap_min\":%lu,\"laufzeit_s\":%lld,"
             "\"schalten\":%lu,\"zeit\":%lld,\"zeit_quelle\":\"%s\",\"slots\":%u,\"state\":\"%s\",\"board\":\"%s\",\"lock\":%s,\"kanaele\":5}",
             z.zustand, netz_modus_name(), ip, netz_rssi(), netz_ap_an() ? "true" : "false", netz_ap_name(),
             (unsigned long)z.lauschen_in_s, (unsigned long)z.probe_rest_s, z.misch_ok ? "true" : "false",
             (unsigned long)z.aufnahmen_s, (unsigned long)z.analyse_us, (unsigned long)z.fft_us, (unsigned long)z.aufnahme_us,
             (unsigned long)st.aufnahmen, (unsigned long)st.fehler, (unsigned long)st.kalibrierungen, (unsigned long)st.kalibrier_us, sdr_verst_max(), plan,
             r, g, b, w, (unsigned long)led_sperr_treffer(), d->version, __DATE__, __TIME__, lauf ? lauf->label : "?",
             (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size(),
             (long long)(esp_timer_get_time() / 1000000), (unsigned long)z.neustarts_schnell,
             (long long)(netz_zeit(&jetzt, &zq) ? jetzt : 0), zq ? zq : "",
             (unsigned)esp_ota_get_app_partition_count(), zustand_en(z.zustand), BRETT_NAME, BRETT_SPERRE ? "true" : "false");
    return json_senden(req, s);
}

static esp_err_t h_konfig_get(httpd_req_t *req)
{
    steuer_zugriff();
    konfig_t k;
    konfig_holen(&k);
    char *s = konfig_als_json(&k, false);
    esp_err_t e = json_senden(req, s ? s : "{}");
    free(s);
    return e;
}

static esp_err_t h_konfig_post(httpd_req_t *req)
{
    steuer_zugriff();
    char *b = rumpf_lesen(req, 8192);
    if (!b) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body missing or too large");
    konfig_t k;
    konfig_holen(&k);
    char fehler[96];
    bool ok = konfig_aus_json(&k, b, fehler, sizeof fehler);
    free(b);
    if (!ok) {
        char s[160];
        snprintf(s, sizeof s, "{\"ok\":false,\"fehler\":\"%s\"}", fehler);
        httpd_resp_set_status(req, "400 Bad Request");
        return json_senden(req, s);
    }
    konfig_setzen(&k);
    bool gesp = konfig_speichern(&k);
    steuer_konfig_neu();
    prot("Settings applied (%u rules)%s", k.n_regeln, gesp ? "" : " — SAVING FAILED");
    return json_senden(req, gesp ? "{\"ok\":true}" : "{\"ok\":false,\"fehler\":\"saving to flash failed\"}");
}

static unsigned frage_zahl(httpd_req_t *req, const char *name, unsigned vorgabe)
{
    char q[64], v[16];
    if (httpd_req_get_url_query_str(req, q, sizeof q) == ESP_OK && httpd_query_key_value(q, name, v, sizeof v) == ESP_OK)
        return (unsigned)strtoul(v, NULL, 10);
    return vorgabe;
}

static esp_err_t h_lauschbild(httpd_req_t *req)
{
    steuer_zugriff();
    konfig_t k;
    konfig_holen(&k);
    char *s = lauschbild_json(&k);
    esp_err_t e = json_senden(req, s ? s : "{}");
    free(s);
    if (frage_zahl(req, "leeren", 0)) lauschbild_leeren();   // Live-Ansicht: jedes Mal frisch
    return e;
}


static esp_err_t h_lauschen(httpd_req_t *req)
{
    json_senden(req, "{\"ok\":true}");
    steuer_lauschen();
    return ESP_OK;
}

static esp_err_t h_probe(httpd_req_t *req)
{
    unsigned s = frage_zahl(req, "s", 10);
    if (s < 3) s = 3;
    if (s > 120) s = 120;
    char a[64];
    snprintf(a, sizeof a, "{\"ok\":true,\"sekunden\":%u}", s);
    json_senden(req, a);
    steuer_probe(s, frage_zahl(req, "mhz", 0), frage_zahl(req, "fang", 0));
    return ESP_OK;
}

static esp_err_t h_vorschau(httpd_req_t *req)
{
    steuer_zugriff();
    char *b = rumpf_lesen(req, 256);
    if (!b) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body missing");
    unsigned rr = 0, gg = 0, bb = 0, ms = 2500;
    float weiss = 0;
    const char *f = strstr(b, "\"farbe\":\"#");
    if (f) { unsigned v; if (sscanf(f + 10, "%6x", &v) == 1) { rr = v >> 16; gg = (v >> 8) & 255; bb = v & 255; } }
    const char *w = strstr(b, "\"weiss\":");
    if (w) weiss = strtof(w + 8, NULL);
    const char *m = strstr(b, "\"ms\":");
    if (m) ms = (unsigned)strtoul(m + 5, NULL, 10);
    free(b);
    if (ms > 30000) ms = 30000;
    steuer_vorschau(rr / 255.0f, gg / 255.0f, bb / 255.0f, weiss, ms);
    return json_senden(req, "{\"ok\":true}");
}

static esp_err_t h_wlans(httpd_req_t *req)
{
    steuer_zugriff();
    char *s = malloc(2400);
    if (!s) return httpd_resp_send_500(req);
    netz_scan_json(s, 2400);
    esp_err_t e = json_senden(req, s);
    free(s);
    return e;
}

static esp_err_t h_log(httpd_req_t *req)
{
    char *s = malloc(6400);
    if (!s) return httpd_resp_send_500(req);
    prot_lesen(s, 6400);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    esp_err_t e = httpd_resp_sendstr(req, s);
    free(s);
    return e;
}

// Rohdaten der letzten Aufnahme (32-Bit-Worte, little endian), nur außerhalb
// des Lauschens sinnvoll. Kopf: X-Mitte-MHz, X-Worte.
static esp_err_t h_roh(httpd_req_t *req)
{
    steuer_zugriff();
    unsigned n, mhz;
    const uint32_t *w = sdr_letzte(&n, &mhz);
    if (!w) return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no capture yet");
    char a[16];
    snprintf(a, sizeof a, "%u", mhz);
    httpd_resp_set_hdr(req, "X-Mitte-MHz", a);
    char b[16];
    snprintf(b, sizeof b, "%u", n);
    httpd_resp_set_hdr(req, "X-Worte", b);
    httpd_resp_set_type(req, "application/octet-stream");
    return httpd_resp_send(req, (const char *)w, n * 4);
}

static void neustart_task(void *arg) { vTaskDelay(pdMS_TO_TICKS(700)); esp_restart(); }

static esp_err_t h_neustart(httpd_req_t *req)
{
    json_senden(req, "{\"ok\":true}");
    prot("Restart requested");
    xTaskCreate(neustart_task, "neustart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

// Update: Projektname im Abbild muss passen; ?wechsel=1 erlaubt fremde
// Abbilder (z. B. zurück zu einer anderen Firmware).
static esp_err_t ota_ausfuehren(httpd_req_t *req);
static bool s_ota_ok;
static esp_err_t h_ota(httpd_req_t *req)
{
    s_ota_ok = false;
    esp_err_t e = ota_ausfuehren(req);
    if (!s_ota_ok) steuer_pause(false);       // bei Erfolg folgt ohnehin der Neustart
    return e;
}

static esp_err_t ota_ausfuehren(httpd_req_t *req)
{
    steuer_zugriff();
    const esp_partition_t *ziel = esp_ota_get_next_update_partition(NULL);
    if (!ziel || ziel == esp_ota_get_running_partition())
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no free slot");
    char frage[48] = {0};
    bool wechsel = httpd_req_get_url_query_str(req, frage, sizeof frage) == ESP_OK && strstr(frage, "wechsel=1");
    prot("Update: %d bytes into %s%s", req->content_len, ziel->label, wechsel ? " (project change allowed)" : "");
    // Im Mischbetrieb würde das SDR die lange Übertragung stören.
    steuer_pause(true);
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_ota_handle_t h = 0;
    esp_err_t err = esp_ota_begin(ziel, OTA_WITH_SEQUENTIAL_WRITES, &h);
    if (err != ESP_OK) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
    const char *eigen = esp_app_get_description()->project_name;
    char kopf[sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t)];
    size_t kopf_hat = 0;
    bool geprueft = false;
    char *buf = malloc(4096);
    if (!buf) { esp_ota_abort(h); return httpd_resp_send_500(req); }
    int rest = req->content_len, gesamt = 0;
    while (rest > 0) {
        int n = httpd_req_recv(req, buf, rest < 4096 ? rest : 4096);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) { esp_ota_abort(h); free(buf); return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "aborted"); }
        if (!geprueft) {
            size_t nimm = sizeof kopf - kopf_hat;
            if (nimm > (size_t)n) nimm = (size_t)n;
            memcpy(kopf + kopf_hat, buf, nimm);
            kopf_hat += nimm;
            if (kopf_hat == sizeof kopf) {
                geprueft = true;
                const esp_app_desc_t *neu = (const esp_app_desc_t *)(kopf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t));
                if (!wechsel && (neu->magic_word != ESP_APP_DESC_MAGIC_WORD ||
                                 strncmp(neu->project_name, eigen, sizeof neu->project_name) != 0)) {
                    char m[160];
                    snprintf(m, sizeof m, "image is \"%.*s\", this lamp runs \"%s\" — force with ?wechsel=1",
                             (int)sizeof neu->project_name, neu->project_name, eigen);
                    prot("%s", m);
                    esp_ota_abort(h); free(buf);
                    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, m);
                }
            }
        }
        if ((err = esp_ota_write(h, buf, n)) != ESP_OK) {
            esp_ota_abort(h); free(buf);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
        }
        rest -= n; gesamt += n;
    }
    free(buf);
    if ((err = esp_ota_end(h)) != ESP_OK) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, esp_err_to_name(err));
    if ((err = esp_ota_set_boot_partition(ziel)) != ESP_OK) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
    char a[96];
    snprintf(a, sizeof a, "{\"ok\":true,\"bytes\":%d,\"slot\":\"%s\"}", gesamt, ziel->label);
    json_senden(req, a);
    prot("Update done (%d bytes), restarting from %s", gesamt, ziel->label);
    s_ota_ok = true;
    xTaskCreate(neustart_task, "neustart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

void web_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 16;
    cfg.lru_purge_enable = true;
    cfg.recv_wait_timeout = 15;
    httpd_handle_t s = NULL;
    if (httpd_start(&s, &cfg) != ESP_OK) { prot("Web server failed to start"); return; }
    const httpd_uri_t wege[] = {
        { .uri = "/",               .method = HTTP_GET,  .handler = h_seite },
        { .uri = "/api/status",     .method = HTTP_GET,  .handler = h_status },
        { .uri = "/api/konfig",     .method = HTTP_GET,  .handler = h_konfig_get },
        { .uri = "/api/konfig",     .method = HTTP_POST, .handler = h_konfig_post },
        { .uri = "/api/lauschbild", .method = HTTP_GET,  .handler = h_lauschbild },
        { .uri = "/api/lauschen",   .method = HTTP_POST, .handler = h_lauschen },
        { .uri = "/api/probe",      .method = HTTP_POST, .handler = h_probe },
        { .uri = "/api/vorschau",   .method = HTTP_POST, .handler = h_vorschau },
        { .uri = "/api/wlans",      .method = HTTP_GET,  .handler = h_wlans },
        { .uri = "/api/log",        .method = HTTP_GET,  .handler = h_log },
        { .uri = "/api/roh",        .method = HTTP_GET,  .handler = h_roh },
        { .uri = "/api/neustart",   .method = HTTP_POST, .handler = h_neustart },
        { .uri = "/api/ota",        .method = HTTP_POST, .handler = h_ota },
    };
    for (size_t j = 0; j < sizeof wege / sizeof wege[0]; j++) httpd_register_uri_handler(s, &wege[j]);
    prot("Web server running");
}
