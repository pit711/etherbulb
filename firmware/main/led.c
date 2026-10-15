#include "led.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>
#include "driver/ledc.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// 12 Bit bei 19,5 kHz (80 MHz / 4096): ruhig fürs Auge und für Kameras,
// fein genug fürs Abdimmen. Weit über jeder IEEE-1789-Grenze.
#define PWM_HZ    BRETT_PWM_HZ
#define PWM_BITS  ((ledc_timer_bit_t)BRETT_PWM_BITS)
#define PWM_MAX   ((1u << BRETT_PWM_BITS) - 1u)

enum { K_R, K_G, K_B, K_CW, K_WW, K_ANZ };
static const int s_pin[K_ANZ] = { LED_PIN_R, LED_PIN_G, LED_PIN_B, LED_PIN_CW, LED_PIN_WW };

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static float s_ziel[K_ANZ];     // gewünscht (linear, 0..1, vor Helligkeit)
static float s_ist[K_ANZ];      // aktuell (linear, nach Helligkeit)
static float s_hell = 1.0f;
static unsigned s_blende_ms = 120;
static bool s_bereit;
static volatile uint32_t s_sperr_treffer;   // wie oft die Hardware-Sperre eingreifen musste (sollte 0 bleiben)

// **Letzte Sperre direkt an der Hardware.** Bevor ein Kanal hochgeht, liest
// der Treiber die tatsächlichen Tastgrade der anderen Gruppe aus dem LEDC.
// Steht dort auch nur ein Schritt > 0, bleibt dieser Kanal aus — egal, was
// die Logik darüber wollte. RGB und Weiß sind damit nie gleichzeitig an.
#if BRETT_SPERRE
static bool gruppe_hw_an(int von, int bis)
{
    for (int k = von; k <= bis; k++)
        if (ledc_get_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)k) > 0) return true;
    return false;
}
#endif

static void pwm_schreiben(int k, float v)
{
    if (v < 0) v = 0;
    if (v > LED_DECKEL) v = LED_DECKEL;
#if BRETT_SPERRE
    if (v > 0) {
        bool ist_farbe = k <= K_B;
        if (ist_farbe ? gruppe_hw_an(K_CW, K_WW) : gruppe_hw_an(K_R, K_B)) {
            s_sperr_treffer++;
            v = 0;
        }
    }
#endif
    // Wahrnehmung: Gamma 2,2 — kleine Pegel sollen wirklich dunkel sein.
    float g = powf(v, 2.2f);
    uint32_t d = (uint32_t)lrintf(g * PWM_MAX);
    if (v > 0 && d == 0) d = 1;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)k, d);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)k);
}

static bool gruppe_an(const float *v, int von, int bis)
{
    for (int k = von; k <= bis; k++) if (v[k] > 0.0005f) return true;
    return false;
}

// **Die Verriegelung.** Wird nur aus dem LED-Task (und beim Sofort-Setzen
// unter derselben Sperre) gerufen. Bevor eine Gruppe hochgeht, muss die
// andere in der Hardware auf 0 stehen — inklusive Totzeit.
static void ausgeben(const float *soll)
{
    float neu[K_ANZ];
    memcpy(neu, soll, sizeof neu);
#if BRETT_SPERRE
    bool farbe = gruppe_an(neu, K_R, K_B);
    bool weiss = gruppe_an(neu, K_CW, K_WW);
    if (farbe && weiss) {   // darf nie vorkommen — Farbe gewinnt
        neu[K_CW] = neu[K_WW] = 0;
        weiss = false;
    }
    bool war_farbe = gruppe_an(s_ist, K_R, K_B);
    bool war_weiss = gruppe_an(s_ist, K_CW, K_WW);
    if (farbe && war_weiss) {
        pwm_schreiben(K_CW, 0); pwm_schreiben(K_WW, 0);
        s_ist[K_CW] = s_ist[K_WW] = 0;
        esp_rom_delay_us(2000);
    }
    if (weiss && war_farbe) {
        pwm_schreiben(K_R, 0); pwm_schreiben(K_G, 0); pwm_schreiben(K_B, 0);
        s_ist[K_R] = s_ist[K_G] = s_ist[K_B] = 0;
        esp_rom_delay_us(2000);
    }
#endif
    // Erst ausschalten, dann einschalten — innerhalb der Gruppen egal.
    for (int k = 0; k < K_ANZ; k++) if (neu[k] < s_ist[k]) { pwm_schreiben(k, neu[k]); s_ist[k] = neu[k]; }
    for (int k = 0; k < K_ANZ; k++) if (neu[k] > s_ist[k]) { pwm_schreiben(k, neu[k]); s_ist[k] = neu[k]; }
}

static void led_task(void *arg)
{
    TickType_t takt = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&takt, pdMS_TO_TICKS(10));
        float ziel[K_ANZ], soll[K_ANZ];
        unsigned blende;
        float hell;
        portENTER_CRITICAL(&s_mux);
        memcpy(ziel, s_ziel, sizeof ziel);
        blende = s_blende_ms; hell = s_hell;
        portEXIT_CRITICAL(&s_mux);
        // Schrittweite je 10 ms, linear im Pegel.
        float schritt = blende ? 10.0f / blende : 1.0f;
        bool ziel_farbe = BRETT_SPERRE && gruppe_an(ziel, K_R, K_B);
        bool ziel_weiss = BRETT_SPERRE && gruppe_an(ziel, K_CW, K_WW);
        for (int k = 0; k < K_ANZ; k++) {
            float z = ziel[k] * hell;
            // Gruppenwechsel: die alte Gruppe fährt zuerst ganz herunter.
            bool k_farbe = k <= K_B;
            if (k_farbe && ziel_weiss) z = 0;
            if (!k_farbe && ziel_farbe) z = 0;
            float d = z - s_ist[k];
            if (fabsf(d) <= schritt) soll[k] = z;
            else soll[k] = s_ist[k] + (d > 0 ? schritt : -schritt);
        }
        // Die neue Gruppe wartet, bis die alte bei 0 ist.
        if (ziel_farbe && gruppe_an(s_ist, K_CW, K_WW)) soll[K_R] = soll[K_G] = soll[K_B] = 0;
        if (ziel_weiss && gruppe_an(s_ist, K_R, K_B)) soll[K_CW] = soll[K_WW] = 0;
        ausgeben(soll);
    }
}

void led_init(void)
{
    // Pins zuerst fest auf LOW, damit beim Umkonfigurieren nichts aufblitzt.
    for (int k = 0; k < K_ANZ; k++) {
        gpio_reset_pin(s_pin[k]);
        gpio_set_direction(s_pin[k], GPIO_MODE_OUTPUT);
        gpio_set_level(s_pin[k], 0);
    }
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = PWM_BITS,
        .timer_num = LEDC_TIMER_0, .freq_hz = PWM_HZ, .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    for (int k = 0; k < K_ANZ; k++) {
        ledc_channel_config_t c = {
            .gpio_num = s_pin[k], .speed_mode = LEDC_LOW_SPEED_MODE,
            .channel = (ledc_channel_t)k, .timer_sel = LEDC_TIMER_0, .duty = 0, .hpoint = 0,
        };
        ESP_ERROR_CHECK(ledc_channel_config(&c));
    }
    s_bereit = true;
    xTaskCreate(led_task, "led", 3072, NULL, 6, NULL);
}

static void ziel_setzen(float r, float g, float b, float ww)
{
    portENTER_CRITICAL(&s_mux);
    s_ziel[K_R] = r; s_ziel[K_G] = g; s_ziel[K_B] = b;
    s_ziel[K_CW] = 0; s_ziel[K_WW] = ww;
    portEXIT_CRITICAL(&s_mux);
}

static float klemmen(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

void led_farbe(float r, float g, float b) { ziel_setzen(klemmen(r), klemmen(g), klemmen(b), 0); }
void led_weiss(float warm) { ziel_setzen(0, 0, 0, klemmen(warm)); }
void led_aus(void) { ziel_setzen(0, 0, 0, 0); }

static void sofort(float r, float g, float b, float ww)
{
    ziel_setzen(r, g, b, ww);
    if (!s_bereit) return;
    float soll[K_ANZ] = { r * s_hell, g * s_hell, b * s_hell, 0, ww * s_hell };
    // Zwei Schritte über die Verriegelung: erst alles aus, dann Ziel.
    float aus[K_ANZ] = {0};
    vTaskSuspendAll();
    ausgeben(aus);
    ausgeben(soll);
    xTaskResumeAll();
}
void led_sofort_farbe(float r, float g, float b) { sofort(klemmen(r), klemmen(g), klemmen(b), 0); }
void led_sofort_weiss(float warm) { sofort(0, 0, 0, klemmen(warm)); }

#if !BRETT_SPERRE
// Fünf Kanäle direkt (ein Streifen je Signal). Gibt es nur auf Geräten ohne Sperre.
void led_kanaele(const float v[5])
{
    portENTER_CRITICAL(&s_mux);
    s_ziel[K_R] = klemmen(v[0]); s_ziel[K_G] = klemmen(v[1]); s_ziel[K_B] = klemmen(v[2]);
    s_ziel[K_CW] = klemmen(v[3]); s_ziel[K_WW] = klemmen(v[4]);
    portEXIT_CRITICAL(&s_mux);
}
#endif

void led_helligkeit(float h) { portENTER_CRITICAL(&s_mux); s_hell = klemmen(h); portEXIT_CRITICAL(&s_mux); }
void led_blende_ms(unsigned ms) { portENTER_CRITICAL(&s_mux); s_blende_ms = ms; portEXIT_CRITICAL(&s_mux); }

uint32_t led_sperr_treffer(void) { return s_sperr_treffer; }

void led_ist(float *r, float *g, float *b, float *ww)
{
    *r = s_ist[K_R]; *g = s_ist[K_G]; *b = s_ist[K_B]; *ww = s_ist[K_WW];
}
