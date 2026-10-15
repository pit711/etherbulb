#include "netz.h"
#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "protokoll.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include <time.h>

typedef enum { M_AUS, M_EINRICHTEN, M_LAUSCHEN, M_RETTUNG } modus_t;
static volatile modus_t s_modus = M_AUS;
static volatile bool s_ip;
static volatile bool s_ap;
static esp_netif_t *s_sta, *s_ap_netif;
static char s_ap_name[33];
static char s_hostname[24];
static int64_t s_seit_us;
static konfig_t s_k;     // Zugangsdaten fürs Wiederverbinden
static bool s_zeit_laeuft;
static char s_zeit_quelle[48];

// **Uhrzeit vom nächsten Router.** Reihenfolge: NTP-Server aus der DHCP-
// Antwort (Option 42, viele Router wie die FRITZ!Box bieten sich dort an),
// sonst das Gateway selbst, sonst pool.ntp.org. Die Zeit landet im
// Protokoll und im Wasserfall.
static void zeit_sync_cb(struct timeval *tv)
{
    const char *n = NULL;
    for (int i = 0; i < 3 && !n; i++) if (esp_sntp_getreachability(i)) n = esp_sntp_getservername(i);
    if (!n) { const ip_addr_t *a = esp_sntp_getserver(0); if (a) n = ipaddr_ntoa(a); }
    snprintf(s_zeit_quelle, sizeof s_zeit_quelle, "%s", n ? n : "?");
    time_t t = tv ? tv->tv_sec : time(NULL);
    struct tm tm; gmtime_r(&t, &tm);
    char z[32]; strftime(z, sizeof z, "%Y-%m-%d %H:%M:%SZ", &tm);
    prot("Clock set to %s from %s", z, s_zeit_quelle);
}

static void zeit_starten(const esp_netif_ip_info_t *ip)
{
    static char gw[16];
    snprintf(gw, sizeof gw, IPSTR, IP2STR(&ip->gw));
    if (s_zeit_laeuft) { esp_sntp_setservername(1, gw); return; }
    esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2, ESP_SNTP_SERVER_LIST(gw, "pool.ntp.org"));
    c.server_from_dhcp = true;            // Platz 0: Server aus der DHCP-Antwort des Routers
    c.index_of_first_server = 1;
    c.renew_servers_after_new_IP = true;
    c.ip_event_to_renew = IP_EVENT_STA_GOT_IP;
    c.start = true;
    c.sync_cb = zeit_sync_cb;
    if (esp_netif_sntp_init(&c) == ESP_OK) s_zeit_laeuft = true;
}
static char s_alt_ssid[33], s_alt_pass[65];   // vom Treiber gespeichert (Vorgänger-Firmware)

static void ereignis(void *arg, esp_event_base_t base, int32_t id, void *daten)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_modus == M_EINRICHTEN && s_k.ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_ip = false;
        if (s_modus == M_EINRICHTEN && s_k.ssid[0]) esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = daten;
        s_ip = true;
        prot("Wi-Fi connected, IP " IPSTR, IP2STR(&e->ip_info.ip));
        zeit_starten(&e->ip_info);
    }
}

void netz_init(const char *name)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta = esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_hostname, sizeof s_hostname, "%s", name && name[0] ? name : "etherbulb");
    esp_netif_set_hostname(s_sta, s_hostname);
    snprintf(s_ap_name, sizeof s_ap_name, "Etherbulb-%02X%02X", mac[4], mac[5]);
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    // esp_wifi_init lädt eine im NVS gespeicherte STA-Konfiguration — die
    // merken wir uns, bevor wir auf RAM umstellen (netz_gespeichertes_wlan).
    wifi_config_t alt = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &alt) == ESP_OK && alt.sta.ssid[0]) {
        memcpy(s_alt_ssid, alt.sta.ssid, sizeof alt.sta.ssid);
        memcpy(s_alt_pass, alt.sta.password, sizeof alt.sta.password);
    }
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, ereignis, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, ereignis, NULL));
    if (mdns_init() == ESP_OK) {
        mdns_hostname_set(s_hostname);
        mdns_instance_name_set("Etherbulb");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    }
}

static void stoppen(void)
{
    esp_wifi_set_promiscuous(false);
    if (s_modus == M_EINRICHTEN) esp_wifi_disconnect();
    esp_wifi_stop();
    s_ip = false;
    s_ap = false;
}

static void ap_konfig(wifi_config_t *a, const char *name)
{
    memset(a, 0, sizeof *a);
    strlcpy((char *)a->ap.ssid, name, sizeof a->ap.ssid);
    a->ap.ssid_len = strlen(name);
    strlcpy((char *)a->ap.password, NETZ_AP_PASS, sizeof a->ap.password);
    a->ap.authmode = WIFI_AUTH_WPA2_PSK;
    a->ap.max_connection = 3;
    a->ap.channel = 6;
}

void netz_einrichten(const konfig_t *k)
{
    stoppen();
    s_k = *k;
    s_modus = M_EINRICHTEN;
    s_seit_us = esp_timer_get_time();
    if (k->ssid[0]) {
        wifi_config_t c = {0};
        strlcpy((char *)c.sta.ssid, k->ssid, sizeof c.sta.ssid);
        strlcpy((char *)c.sta.password, k->pass, sizeof c.sta.password);
        c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
        c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &c));
        prot("Setup: connecting to \"%s\"", k->ssid);
    } else {
        wifi_config_t a;
        ap_konfig(&a, s_ap_name);
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &a));
        s_ap = true;
        prot("Setup: no home network configured, own network \"%s\"", s_ap_name);
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);
}

void netz_pflege(void)
{
    // 20 s ohne Heimnetz → eigenes Netz zusätzlich (APSTA), Heimnetz wird weiter versucht.
    if (s_modus != M_EINRICHTEN || s_ip || s_ap) return;
    if (esp_timer_get_time() - s_seit_us < 20 * 1000000LL) return;
    wifi_config_t a;
    ap_konfig(&a, s_ap_name);
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &a);
    s_ap = true;
    prot("Home network not reachable — own network \"%s\" added", s_ap_name);
}

void netz_rettung(void)
{
    stoppen();
    s_modus = M_RETTUNG;
    char name[33];
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(name, sizeof name, "Etherbulb-Rescue-%02X%02X", mac[4], mac[5]);
    wifi_config_t a;
    ap_konfig(&a, name);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &a));
    ESP_ERROR_CHECK(esp_wifi_start());
    s_ap = true;
    snprintf(s_ap_name, sizeof s_ap_name, "%s", name);
    prot("RESCUE: own network \"%s\", password %s, page http://192.168.4.1/", name, NETZ_AP_PASS);
}

void netz_lauschen(void)
{
    stoppen();
    s_modus = M_LAUSCHEN;
    // Wie ESP-SDR: NULL-Modus, kein Stromsparen, promiskuitiv auf Kanal 1.
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_NULL));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
    ESP_ERROR_CHECK(esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE));
}

bool netz_gespeichertes_wlan(char *ssid, size_t ssid_cap, char *pass, size_t pass_cap)
{
    if (!s_alt_ssid[0]) return false;
    strlcpy(ssid, s_alt_ssid, ssid_cap);
    strlcpy(pass, s_alt_pass, pass_cap);
    return true;
}

bool netz_verbunden(void) { return s_ip; }
bool netz_ap_an(void) { return s_ap; }
const char *netz_ap_name(void) { return s_ap_name; }

void netz_ip(char *aus, size_t cap)
{
    esp_netif_ip_info_t i;
    if (s_ip && esp_netif_get_ip_info(s_sta, &i) == ESP_OK) snprintf(aus, cap, IPSTR, IP2STR(&i.ip));
    else if (s_ap) snprintf(aus, cap, "192.168.4.1");
    else snprintf(aus, cap, "-");
}

int netz_rssi(void)
{
    wifi_ap_record_t r;
    return (s_ip && esp_wifi_sta_get_ap_info(&r) == ESP_OK) ? r.rssi : 0;
}

unsigned netz_kanal_mhz(void)
{
    wifi_ap_record_t r;
    if (s_ip && esp_wifi_sta_get_ap_info(&r) == ESP_OK && r.primary >= 1 && r.primary <= 14)
        return r.primary == 14 ? 2484 : 2407 + 5 * r.primary;
    return 2412;
}

int netz_scan_json(char *aus, size_t cap)
{
    if (s_modus != M_EINRICHTEN && s_modus != M_RETTUNG) return snprintf(aus, cap, "[]");
    wifi_scan_config_t sc = { .show_hidden = false };
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) return snprintf(aus, cap, "[]");
    uint16_t n = 20;
    wifi_ap_record_t r[20];
    esp_wifi_scan_get_ap_records(&n, r);
    size_t k = 0;
    k += snprintf(aus + k, cap - k, "[");
    for (int j = 0; j < n && k + 96 < cap; j++) {
        char ssid[70]; size_t q = 0;
        for (const char *p = (const char *)r[j].ssid; *p && q < sizeof ssid - 2; p++) {
            if (*p == '"' || *p == '\\') ssid[q++] = '\\';
            ssid[q++] = *p;
        }
        ssid[q] = 0;
        k += snprintf(aus + k, cap - k, "%s{\"ssid\":\"%s\",\"rssi\":%d,\"kanal\":%d}", j ? "," : "", ssid, r[j].rssi, r[j].primary);
    }
    k += snprintf(aus + k, cap - k, "]");
    return (int)k;
}

bool netz_zeit(time_t *t, const char **quelle)
{
    time_t j = time(NULL);
    if (quelle) *quelle = s_zeit_quelle;
    if (t) *t = j;
    return j > 1700000000;     // vor 2023 = nie gestellt
}

const char *netz_modus_name(void)
{
    switch (s_modus) {
    case M_EINRICHTEN: return "einrichten";
    case M_LAUSCHEN: return "lauschen";
    case M_RETTUNG: return "rettung";
    default: return "aus";
    }
}
