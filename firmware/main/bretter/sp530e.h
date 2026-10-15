// BTF-Lighting SP530E (ESP32-C3), 5 × PWM mit MOSFETs, 5–24 V, bis 12 A.
// Kein Herstellerdatenblatt; Belegung aus patrick3399/SP530E-WLED-Custom und
// johnvoipguy/wled-custom-builds (gegengelesen 12.09.2026). UNGEPRÜFT am Gerät — vor dem ersten Flash nachmessen.
// Erster Flash nur per UART (ab Werk fremde Firmware).
#pragma once
#define BRETT_NAME       "BTF SP530E"
#define BRETT_PIN_R      10
#define BRETT_PIN_G      7
#define BRETT_PIN_B      6
#define BRETT_PIN_CW     4
#define BRETT_PIN_WW     5
#define BRETT_DECKEL     1.0f
#define BRETT_SPERRE     0       // fünf unabhängige MOSFET-Kanäle: alle dürfen zugleich
#define BRETT_PWM_HZ     16000   // wie die WLED-Portierung auf diesem Brett
#define BRETT_PWM_BITS   10
#define BRETT_TASTER     8       // zugleich Strapping-Pin; nur lesen, nie treiben
#define BRETT_STATUS_LED 0       // blaue Bord-LED, invertiert
