// Von Funden zu Farbe: welche Regel spricht wie stark an, und was zeigt die Lampe.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "analyse.h"
#include "konfig.h"

#define PLAN_MAX 6
#define EMPFANG_MIN_MHZ 1842u      // darunter stimmt das LO des C3 nicht (ESP-SDR rx_lo.h)
#define EMPFANG_MAX_MHZ 2730u      // ESPsoup bands.js: LOCK_STOCK 2130–2730
#define EMPFANG_SICHER_MHZ 2130u   // unterhalb: nur über den 6/5-LO-Pfad, ungeprüft

typedef struct { unsigned n; unsigned mitte[PLAN_MAX]; } plan_t;

// Welche Mittenfrequenzen nötig sind, um alle aktiven Regeln abzudecken.
void regeln_plan(const konfig_t *k, plan_t *p);

// Fenster der Regeln, die bei dieser Mitte sichtbar sind (für an_schnappschuss).
unsigned regeln_fenster(const konfig_t *k, unsigned mitte, an_fenster_t *f, uint8_t *regel_idx);

// Einen ausgewerteten Schnappschuss den Regeln zeigen.
void regeln_auswerten(const konfig_t *k, const an_ergebnis_t *e, const uint8_t *regel_idx, unsigned n_fenster);

// Hüllkurven nachführen und Ausgabefarbe berechnen (0..1). ruhig_ms: seit
// wann keine Regel mehr anspricht.
void regeln_takt(const konfig_t *k, float dt_s, float *r, float *g, float *b, uint32_t *ruhig_ms);
void regeln_zuruecksetzen(void);
// Kanalmodus: Pegel je Ausgang 1..5 (0..1) aus den Hüllkurven der zugeordneten Regeln.
void regeln_kanalpegel(const konfig_t *k, float out[5]);
float regeln_pegel(unsigned i);

// ---- Lauschbild: was die Lampe zuletzt gehört hat (für die Weboberfläche) ----
void lauschbild_leeren(void);
void lauschbild_eintragen(const an_ergebnis_t *e);
char *lauschbild_json(const konfig_t *k);   // free() nach Gebrauch
