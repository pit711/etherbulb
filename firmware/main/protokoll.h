// Ringpuffer fürs Protokoll (die Lampe hat kein Kabel): GET /api/log.
// Fängt auch alle ESP_LOG-Ausgaben ab.
#pragma once
#include <stddef.h>
void prot_init(void);
void prot(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// Kopiert den Puffer (älteste Zeile zuerst); liefert die Länge.
size_t prot_lesen(char *aus, size_t cap);
