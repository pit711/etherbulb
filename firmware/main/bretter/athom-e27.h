// Athom / IoTorero LB01-12W-E27 (ESP32-C3), Belegung v3.1.x = Tasmota-Template,
// am 16.09.2026 an einer Birne einzeln nachgemessen (Rot 1,4 W, Grün 2,2 W,
// Blau 2,0 W, Weiß je 11 W).
#pragma once
#define BRETT_NAME       "Athom E27 12W"
#define BRETT_PIN_R      6
#define BRETT_PIN_G      7
#define BRETT_PIN_B      5
#define BRETT_PIN_CW     3
#define BRETT_PIN_WW     4
#define BRETT_DECKEL     0.95f   // wie ESPHome max_power 0.95
#define BRETT_SPERRE     1       // RGB und Weiß NIE gleichzeitig (Athom: Beschädigung) — fest, nicht abschaltbar
#define BRETT_PWM_HZ     19531   // 80 MHz / 4096
#define BRETT_PWM_BITS   12
#define BRETT_TASTER     -1      // kein Taster → Notausgang über schnelles Schalten
