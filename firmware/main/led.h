// LED-Ausgabe der Athom-E27-Birne (ESP32-C3, fünf PWM-Kanäle direkt an GPIO).
//
// **Sicherheitsregel (Athom): RGB und Weiß NIE gleichzeitig.**
// Gilt fest für die Birne (BRETT_SPERRE 1 in bretter/athom-e27.h), nicht per
// Einstellung abschaltbar. Der SP530E hat fünf unabhängige MOSFET-Kanäle ohne
// gemeinsame LED und darf alle zugleich (BRETT_SPERRE 0).
// Das ist hier nicht Sache des Aufrufers, sondern im Treiber verriegelt:
// Wer Farbe setzt, schaltet Weiß zuerst hart ab (und umgekehrt), mit einer
// Totzeit dazwischen. Es gibt keinen Weg, beide Gruppen zugleich anzusteuern.
#pragma once
#include <stdint.h>

// Belegung je Gerät: bretter/<name>.h, ausgewählt beim Bauen (-D BRETT=…).
#include "brett.h"
#define LED_PIN_R   BRETT_PIN_R
#define LED_PIN_G   BRETT_PIN_G
#define LED_PIN_B   BRETT_PIN_B
#define LED_PIN_CW  BRETT_PIN_CW
#define LED_PIN_WW  BRETT_PIN_WW
#define LED_DECKEL  BRETT_DECKEL

void led_init(void);

// Ziel setzen (0..1, linear im Lichtstrom; die Gammakurve macht der Treiber).
// Der Treiber blendet mit ~100 Hz weich dorthin. Farbe und Weiß schließen
// sich aus: led_farbe() mit irgendeinem Anteil > 0 löscht das Weißziel.
void led_farbe(float r, float g, float b);
void led_weiss(float warm);    // nur Warmweiß; Kaltweiß bleibt aus
void led_aus(void);

// Sofort setzen ohne Überblendung (Blinkzeichen).
void led_sofort_farbe(float r, float g, float b);
void led_sofort_weiss(float warm);

// Gesamthelligkeit 0..1 (Einstellung „max. Helligkeit“).
void led_helligkeit(float h);
// Überblendzeit in ms (0 = sofort).
void led_blende_ms(unsigned ms);

#if !BRETT_SPERRE
void led_kanaele(const float v[5]);   // fünf Kanäle direkt, 0..1
#endif
// Wie oft die Hardware-Sperre (RGB gegen Weiß) eingreifen musste — sollte 0 sein.
uint32_t led_sperr_treffer(void);

// Was gerade wirklich ausgegeben wird (0..1 je Kanal, nach Deckel).
void led_ist(float *r, float *g, float *b, float *ww);
