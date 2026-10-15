// **Umzug auf zwei Slots — für Birnen, die mit Tasmota ausgeliefert wurden.**
// Auf einer Tasmota-Birne erfolgreich getestet.
//
// Tasmotas Safeboot-Layout hat EINEN App-Slot (app0, 2880 KB) und ein
// Werks-Abbild (safeboot, 832 KB). Etherbulb kommt über Tasmotas eigenes
// Upgrade in app0 an — danach gäbe es keinen zweiten Slot, und OTA meldete
// „kein freier Steckplatz“. Dieser Umzug schreibt beim ersten Start eine neue
// Tabelle: Safeboot bleibt Werks-Abbild, app0 wird auf 1600 KB gekürzt (das
// laufende Abbild bleibt an Ort und Stelle gültig), aus dem Rest entsteht ein
// zweiter Slot mit 1600 KB. otadata bleibt unangetastet.
//
// Der gefährliche Augenblick ist das Löschen/Schreiben des Sektors 0x8000
// (< 100 ms). Deshalb nur, wenn das Layout haargenau das bekannte ist und das
// laufende Abbild in den neuen Slot passt.
#include "sdkconfig.h"
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_flash.h"
#include "esp_image_format.h"
#include "esp_system.h"
#include "protokoll.h"
#include "umzug.h"

static const char *TAG = "umzug";

#if CONFIG_SPI_FLASH_DANGEROUS_WRITE_ALLOWED
extern const uint8_t umzug_tabelle_start[] asm("_binary_partitions_tasmota_umzug_bin_start");
extern const uint8_t umzug_tabelle_end[]   asm("_binary_partitions_tasmota_umzug_bin_end");

#define TAS_SAFEBOOT_ADR  0x10000
#define TAS_SAFEBOOT_GR   0xD0000
#define TAS_APP0_ADR      0xE0000
#define TAS_APP0_GR       0x2D0000
#define NEU_SLOT_GR       0x190000

static bool layout_ist_tasmota(void)
{
    const esp_partition_t *werk = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    const esp_partition_t *o0   = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    const esp_partition_t *o1   = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    const esp_partition_t *lauf = esp_ota_get_running_partition();
    return werk && o0 && !o1 && lauf == o0
        && werk->address == TAS_SAFEBOOT_ADR && werk->size == TAS_SAFEBOOT_GR
        && o0->address == TAS_APP0_ADR && o0->size == TAS_APP0_GR;
}
#endif

void umzug_pruefen(void)
{
#if CONFIG_SPI_FLASH_DANGEROUS_WRITE_ALLOWED
    if (!layout_ist_tasmota()) return;
    const esp_partition_t *lauf = esp_ota_get_running_partition();
    esp_image_metadata_t md = { 0 };
    const esp_partition_pos_t pos = { .offset = lauf->address, .size = lauf->size };
    if (esp_image_get_metadata(&pos, &md) != ESP_OK || md.image_len == 0 || md.image_len > NEU_SLOT_GR) {
        prot("Partition move aborted: image of %lu bytes does not fit into %d", (unsigned long)md.image_len, NEU_SLOT_GR);
        return;
    }
    size_t n = umzug_tabelle_end - umzug_tabelle_start;
    if (n == 0 || n > 0x1000) { prot("Move partition table missing"); return; }
    prot("Tasmota layout detected, image %lu bytes — moving to two slots", (unsigned long)md.image_len);
    static uint8_t tab[0x1000], probe[0x1000];
    memcpy(tab, umzug_tabelle_start, n);
    esp_err_t e = esp_flash_erase_region(NULL, 0x8000, 0x1000);
    if (e == ESP_OK) e = esp_flash_write(NULL, tab, 0x8000, n);
    if (e != ESP_OK) { ESP_LOGE(TAG, "Schreiben fehlgeschlagen: %s", esp_err_to_name(e)); return; }
    if (esp_flash_read(NULL, probe, 0x8000, n) != ESP_OK || memcmp(probe, tab, n) != 0) {
        ESP_LOGE(TAG, "Rücklesen stimmt nicht überein");
        return;
    }
    prot("Partition move: table written and verified — restarting");
    esp_restart();
#endif
}
