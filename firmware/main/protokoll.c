#include "protokoll.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include <time.h>

#define RING 6144
static char s_ring[RING];
static size_t s_kopf;        // nächste Schreibstelle
static bool s_voll;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_alt;

static void ablegen(const char *t, size_t n)
{
    portENTER_CRITICAL(&s_mux);
    for (size_t j = 0; j < n; j++) {
        s_ring[s_kopf++] = t[j];
        if (s_kopf == RING) { s_kopf = 0; s_voll = true; }
    }
    portEXIT_CRITICAL(&s_mux);
}

static int abfangen(const char *fmt, va_list ap)
{
    char z[192];
    va_list kopie;
    va_copy(kopie, ap);
    int n = vsnprintf(z, sizeof z, fmt, kopie);
    va_end(kopie);
    if (n > 0) ablegen(z, (size_t)n < sizeof z ? (size_t)n : sizeof z - 1);
    return s_alt ? s_alt(fmt, ap) : n;
}

void prot_init(void) { s_alt = esp_log_set_vprintf(abfangen); }

void prot(const char *fmt, ...)
{
    char z[192];
    int64_t t = esp_timer_get_time() / 1000;
    time_t j = time(NULL);
    int k;
    if (j > 1700000000) {           // Uhr gestellt: UTC-Zeitstempel, die Seite rechnet in Ortszeit um
        struct tm tm; gmtime_r(&j, &tm);
        k = (int)strftime(z, sizeof z, "%Y-%m-%dT%H:%M:%SZ ", &tm);
    } else {
        k = snprintf(z, sizeof z, "+%lld.%03llds ", (long long)(t / 1000), (long long)(t % 1000));
    }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(z + k, sizeof z - k - 1, fmt, ap);
    va_end(ap);
    size_t len = (size_t)k + (n > 0 ? ((size_t)n < sizeof z - k - 1 ? (size_t)n : sizeof z - k - 2) : 0);
    z[len++] = '\n';
    ablegen(z, len);
    if (s_alt) { z[len] = 0; printf("%s", z); }
}

size_t prot_lesen(char *aus, size_t cap)
{
    portENTER_CRITICAL(&s_mux);
    size_t n = 0;
    size_t start = s_voll ? s_kopf : 0, menge = s_voll ? RING : s_kopf;
    for (size_t j = 0; j < menge && n + 1 < cap; j++) aus[n++] = s_ring[(start + j) % RING];
    portEXIT_CRITICAL(&s_mux);
    aus[n] = 0;
    return n;
}
