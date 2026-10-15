// Ätherlicht — ESP32-C3-Empfänger.
// Abgeleitet aus ESPARGOS ESP-SDR, main/targets/esp32c3/receiver.c
// (https://github.com/ESPARGOS/esp-sdr, GPL-3.0-or-later). Die Register-
// folge der Aufnahme ist unverändert übernommen; neu sind die feste
// Kalibrierfrequenz, die Rückgabe ans WLAN (Mischbetrieb) und die API.
#include "sdr.h"
#include <string.h>
#include "esp_attr.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_private/phy.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "heap_memory_layout.h"
#include "soc/soc.h"
#include "rx_recalibration.h"
#include "rx_lo.h"
#include "rx_bandwidth.h"

/* Pinned C3 librftest adctrig: 64 KiB at 0x3fcb0000. Reserve the FULL
 * 128 KiB bank and its IRAM alias (ESP-SDR): heap/DMA traffic in the
 * lower half leaves holes in RF dumps. */
SOC_RESERVE_MEMORY_REGION(0x3fca0000, 0x3fcc0000, c3_rf_dump);
#define IQ_BUFFER ((uint32_t *)0x3fcb0000)
#define SRAM_OWNER_REG 0x600c1020u
#define GAIN_REG 0x6001c02cu

extern void stop_tx_tone(unsigned);
extern void rom_pbus_workmode(void);
extern void rom_pbus_xpd_rx_on(unsigned);
extern void rom_pbus_xpd_tx_off(void);
extern void rom_set_rxclk_en(unsigned);
extern void set_chanfreq(unsigned, unsigned);
extern void phy_set_freq(unsigned, int);
extern void force_rx_gain(unsigned, unsigned, unsigned);
extern unsigned rom1_chip_i2c_readReg(unsigned, unsigned, unsigned);
extern void rom1_chip_i2c_writeReg(unsigned, unsigned, unsigned, unsigned);
extern unsigned rom_pbus_rd(unsigned, unsigned);

static unsigned s_mhz;          // worauf vorbereitet
static bool s_bereit;
static int s_verst = 40;        // feste Stufe; -1 = AGC
static int s_filter = 0;        // BBTOP-Kondensatorcode, -1 = PHY-Vorgabe
static bool s_kalibriert;
static unsigned s_kal_mhz = SDR_CAL_MHZ;
static sdr_statistik_t s_stat;
static unsigned s_letzte_n, s_letzte_mhz;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// **PHY-Bus-Sicherung für den Mischbetrieb.** rom_pbus_xpd_tx_off und
// rom_pbus_xpd_rx_on schreiben über phyFuns[115] (pbus_wr) feste Werte in
// die Einträge (0,1) (1,1) (1,2) (4,1) (5,1) — am ROM-Code vom 14.10.2026
// nachgelesen. Der Sendezweig bleibt danach aus. Für WLAN neben dem SDR
// lesen wir die Einträge vorher und schreiben sie danach zurück.
typedef void (*pbus_wr_fn)(unsigned, unsigned, unsigned);
// phy_get_romfuncs() liefert den Tabellenzeiger rom_phyFuns (ROM rev0 und rev3
// geprüft: Eintrag 460/4 = pbus_wr in beiden).
extern void **phy_get_romfuncs(void);
static const uint8_t PBUS_EINTRAG[][2] = { {0,1}, {1,1}, {1,2}, {4,1}, {5,1} };
#define PBUS_N (sizeof PBUS_EINTRAG / sizeof PBUS_EINTRAG[0])
static unsigned s_pbus_sicher[PBUS_N];
static bool s_pbus_gesichert;

static void pbus_sichern(void)
{
    for (unsigned j = 0; j < PBUS_N; j++)
        s_pbus_sicher[j] = rom_pbus_rd(PBUS_EINTRAG[j][0], PBUS_EINTRAG[j][1]);
    s_pbus_gesichert = true;
}

static void pbus_zurueck(void)
{
    if (!s_pbus_gesichert) return;
    void **tab = phy_get_romfuncs();
    pbus_wr_fn wr = (pbus_wr_fn)tab[460 / 4];
    for (unsigned j = 0; j < PBUS_N; j++)
        wr(PBUS_EINTRAG[j][0], PBUS_EINTRAG[j][1], s_pbus_sicher[j]);
}

unsigned sdr_verst_max(void)
{
    unsigned m = (REG_READ(GAIN_REG) >> 8) & 127u;
    return m < 80u ? m : 0u;     // nie unkalibrierte Stufen
}

static void verst_anwenden(void)
{
    if (s_verst < 0) { force_rx_gain(0, 0, 0); return; }
    unsigned max = sdr_verst_max();
    unsigned c = (unsigned)s_verst > max ? max : (unsigned)s_verst;
    force_rx_gain(1, c, 0);
}

void sdr_verstaerkung(int stufe) { s_verst = stufe; s_bereit = false; }
void sdr_bandbreite(unsigned mhz)
{
    s_filter = (!mhz) ? 0 : (mhz < RX_BANDWIDTH_MIN || mhz > RX_BANDWIDTH_MAX) ? -1 : rx_bandwidth_dcap(mhz);
}

static unsigned s_filter_alt[2];
static void filter_an(void)
{
    for (unsigned j = 0; j < 2; j++) {
        s_filter_alt[j] = rom1_chip_i2c_readReg(0x67, 1, 4 + j);
        if (s_filter >= 0)
            rom1_chip_i2c_writeReg(0x67, 1, 4 + j, (s_filter_alt[j] & ~63u) | (unsigned)s_filter);
    }
}
static void filter_aus(void)
{
    if (s_filter >= 0) for (unsigned j = 0; j < 2; j++) rom1_chip_i2c_writeReg(0x67, 1, 4 + j, s_filter_alt[j]);
}

static void abstimmen(unsigned mhz)
{
    // Kalibriert wird einmal in Bandmitte (und wieder, wenn das PHY seine
    // DC-Tabellen selbst erneuert hat). Pro Mitte neu zu kalibrieren kostet
    // jedes Mal einige ms; den Rest-Gleichanteil blendet die Analyse aus.
    // Am 15.10.2026 gemessen: Weit weg von der Kalibrierfrequenz (2,1 und
    // 2,6 GHz bei Kalibrierung auf 2442) steht um die Mitte ein 15–25 dB
    // hoher Höcker, der mit der Mitte wandert. Deshalb neu kalibrieren,
    // sobald die Mitte mehr als 40 MHz von der letzten Kalibrierung abliegt.
    unsigned abstand = mhz > s_kal_mhz ? mhz - s_kal_mhz : s_kal_mhz - mhz;
    if (!s_kalibriert || rx_recalibration_stale() || abstand > 40) {
        unsigned ziel = abstand > 40 || !s_kalibriert ? mhz : s_kal_mhz;
        if (!s_kalibriert && mhz >= 2400 && mhz <= 2484) ziel = SDR_CAL_MHZ;
        int64_t t = esp_timer_get_time();
        rx_recalibrate(ziel);
        s_stat.kalibrier_us = (uint32_t)(esp_timer_get_time() - t);
        s_kal_mhz = ziel;
        s_kalibriert = true;
        s_stat.kalibrierungen++;
    }
    rx_lo_plan_t plan = rx_lo_plan(mhz);
    bool kanal = (mhz >= 2412 && mhz <= 2472 && (mhz - 2412) % 5 == 0) || mhz == 2484;
    rx_lo_select(false);
    set_chanfreq(kanal ? mhz : 2412, 0);
    if (!kanal) phy_set_freq(plan.mhz, plan.offset_khz);
}

static void vorbereiten(unsigned mhz)
{
    if (!s_pbus_gesichert) pbus_sichern();
    abstimmen(mhz);
    stop_tx_tone(1);
    rom_pbus_workmode();
    rom_pbus_xpd_tx_off();
    rom_pbus_xpd_rx_on(1);
    rom_set_rxclk_en(1);
    verst_anwenden();
    rx_lo_select(rx_lo_plan(mhz).alternate);
    esp_rom_delay_us(3000);
    s_mhz = mhz;
    s_bereit = true;
    s_stat.vorbereitungen++;
}

void sdr_neu_vorbereiten(void) { s_bereit = false; }

bool sdr_aufnehmen(unsigned mhz, unsigned n, const uint32_t **worte, uint32_t *dauer_us)
{
    if (n > SDR_MAX_WORTE) n = SDR_MAX_WORTE;
    if (!s_bereit || s_mhz != mhz || rx_recalibration_stale()) vorbereiten(mhz);

    for (unsigned j = 0; j < n; j++) IQ_BUFFER[j] = 0xa5a0055au;
    filter_an();
    taskENTER_CRITICAL(&s_mux);
    uint32_t owner = REG_READ(SRAM_OWNER_REG);
    int64_t start = esp_timer_get_time();
    REG_WRITE(0x60033d5c, 0);
    REG_WRITE(0x60033d90, (1u << 6) | (2u << 12) | (3u << 18));
    REG_WRITE(SRAM_OWNER_REG, (owner & ~7u) | 2u | 8u);
    __asm__ volatile("fence rw,rw" ::: "memory");
    uint32_t ctrl = 0x80000000u | n;
    REG_WRITE(0x60033d5c, ctrl);
    REG_WRITE(0x60033d5c, ctrl | (1u << 19));
    REG_WRITE(0x60033d5c, ctrl);
    while (!(REG_READ(0x60033d5c) & (1u << 18)) && esp_timer_get_time() - start < 20000) {}
    bool fertig = (REG_READ(0x60033d5c) & (1u << 18)) != 0;
    uint32_t dauer = (uint32_t)(esp_timer_get_time() - start);
    REG_WRITE(0x60033d5c, 0);
    REG_WRITE(SRAM_OWNER_REG, owner);
    __asm__ volatile("fence rw,rw" ::: "memory");
    taskEXIT_CRITICAL(&s_mux);
    filter_aus();

    s_stat.letzte_us = dauer;
    if (!fertig) { s_stat.fehler++; s_bereit = false; return false; }
    // Unvollständige Aufnahme: Wächterwort am Ende noch da?
    if (IQ_BUFFER[n - 1] == 0xa5a0055au || IQ_BUFFER[0] == 0xa5a0055au) { s_stat.fehler++; return false; }
    s_stat.aufnahmen++;
    s_letzte_n = n; s_letzte_mhz = mhz;
    *worte = IQ_BUFFER;
    if (dauer_us) *dauer_us = dauer;
    return true;
}

void sdr_zurueckgeben(int methode, unsigned wlan_mhz)
{
    if (methode <= 0) return;
    force_rx_gain(0, 0, 0);
    rx_lo_select(false);
    if (methode == 1) {
        pbus_zurueck();
        set_chanfreq(wlan_mhz, 0);
    } else if (methode == 2) {
        // Wie beim Modem-Schlaf: Funkteil schließen und neu aufwecken. Das
        // spielt die PHY-Sicherung zurück (phy_wakeup_init).
        esp_phy_disable(PHY_MODEM_WIFI);
        esp_phy_enable(PHY_MODEM_WIFI);
    }
    s_bereit = false;
}

void sdr_statistik(sdr_statistik_t *s) { *s = s_stat; }

const uint32_t *sdr_letzte(unsigned *n, unsigned *mhz)
{
    *n = s_letzte_n; *mhz = s_letzte_mhz;
    return s_letzte_n ? IQ_BUFFER : NULL;
}
