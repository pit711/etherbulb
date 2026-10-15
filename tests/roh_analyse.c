// Analyse über echte Rohaufnahmen der Lampe:  roh_analyse <datei.bin> <mitte> [spiegeln 0/1]
#include "analyse.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    static uint32_t w[16384];
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    size_t n = fread(w, 4, 16384, f);
    fclose(f);
    an_init();
    an_einstellung_t e = { .schritt = 2, .schwelle_db = 10, .spiegeln = argc > 3 && atoi(argv[3]), .bild_db = 18 };
    an_einstellen(&e);
    an_ergebnis_t r;
    an_schnappschuss(w, n, atoi(argv[2]), NULL, 0, &r);   // Boden lernen
    an_schnappschuss(w, n, atoi(argv[2]), NULL, 0, &r);
    printf("Boden %.1f, aktiv %u/%u\n", r.boden2 / 2, r.aktiv, r.abschnitte);
    for (unsigned j = 0; j < r.n_funde; j++)
        printf("  %-7s %8.2f MHz breit %5.2f SNR %5.1f in %u\n", ART_NAME[r.funde[j].art], r.funde[j].mhz, r.funde[j].breite, r.funde[j].snr, r.funde[j].abschnitte);
    return 0;
}
