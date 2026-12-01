# Etherbulb

**The lamp that shows you the air.** Open-source firmware that turns a cheap ESP32-C3 smart bulb into a receive-only radio: it listens to the 2.4 GHz neighbourhood and the mobile bands around it, classifies what it hears, and lights the room in a colour per signal type. Blue for Bluetooth, green for Wi-Fi, any colour you like for anything you pick. Stronger signal, brighter light.

Website, videos and web flasher: **https://etherbulb.com**

Real-time spectrum → LED. No app, no cloud, no account. The bulb never decodes content and never transmits on the bands it watches.

## What it does

- Uses the ESP32-C3's Wi-Fi radio as a software-defined receiver (the ESP-SDR path found by [ESPARGOS](https://github.com/ESPARGOS/esp-sdr)): raw I/Q at 80 MS/s, about 25 snapshots a second, a 256-point FFT per 3.2 µs segment, all on the chip.
- Tunes 2.13–2.73 GHz: every 2.4 GHz Wi-Fi channel, Bluetooth, Zigbee/Thread, analog FPV video, LTE/5G Band 1, 7 and 38. (1.84–2.13 GHz is reachable through a trick in the local oscillator and still untested.)
- Classifies signals by shape and position: width, channel grid, duration. Learns the chip's own spurs and hides them.
- Colour matrix: one row per signal, click a colour, set brightness and sensitivity. Drag a range on the live waterfall to make a rule of your own.
- 26 presets from ExpressLRS to microwave ovens, plus 412 mobile-network blocks for 39 European countries (uplink and downlink), taken from the [ESPsoup](https://espsoup.com) app.
- Web dashboard served by the bulb itself: live waterfall and spectrum, log with router time (SNTP), light and dark theme, phone-friendly. Affiliate links to the hardware are in the dashboard's "Buy more" card.
- Wi-Fi and listening at the same time: the radio's analog state is saved before each snapshot and restored right after, so the bulb stays on your network.
- Idle light: a faint glow until a signal shows up. Afterglow and maximum brightness are adjustable.
- Switch it off and on 3× for 30 minutes of Wi-Fi, 7× for a rescue network (`Etherbulb-Rescue-XXXX`, password `etherbulb`) with the update page. After three crashes in a row it boots the previous firmware by itself.
- LED strips: the same firmware runs on the BTF-Lighting SP530E controller (ESP32-C3, five MOSFET outputs). Five strips, one per signal type, all on at once.

## Hardware

| Board | Chip | First flash | Notes |
|---|---|---|---|
| Athom / IoTorero LB01-12W-E27 (RGBCW E27 bulb) | ESP32-C3 | over Wi-Fi, no screwdriver | the ESPHome, Tasmota and WLED versions all work; the LB03 and the 7 W / 15 W bulbs have an ESP8285 and cannot do this |
| BTF-Lighting SP530E (5–24 V strip controller) | ESP32-C3 | UART pads on the back, `esptool --encrypt` (factory flash is encrypted) | every later update over Wi-Fi |

**Safety.** On the bulb, RGB and the white channels never run at the same time. This is locked in the firmware (`BRETT_SPERRE`) with a hardware check of the PWM duty cycles; no setting can change it. The SP530E has no such limit. Never open a bulb that is screwed in or plugged in: the electronics sit at mains voltage.

## Flashing

- **Bulb:** join the factory bulb's own hotspot, enter your Wi-Fi there, then upload `etherbulb-athom-e27.bin` on the bulb's update page. The guide at https://etherbulb.com/flash/ walks you through it. The website never asks for your Wi-Fi password.
- **SP530E:** back up the factory flash first, then write `etherbulb-sp530e-usb.bin` over UART with `tools/sp530e_uart.sh`, or by hand with esptool 5 or newer:
  ```
  esptool --chip esp32c3 --port PORT read-flash 0 0x400000 sp530e-factory.bin
  esptool --chip esp32c3 --port PORT --baud 460800 write-flash --encrypt 0x0 etherbulb-sp530e-usb.bin
  ```
  esptool 4 only knows the spelling with an underscore (`read_flash`, `write_flash`). The factory flash is encrypted, so the first write needs `--encrypt`; the web flasher cannot do that and stops when it finds an encrypted chip.
- **Already on Etherbulb:** Operation → Update in the dashboard, or `curl -F file=@etherbulb-athom-e27.bin http://<bulb>/api/ota`.

Release images: https://etherbulb.com/firmware/ (see `manifest.json`).

## Building from source

Etherbulb needs the ESP-IDF commit that ESP-SDR is pinned to (v6.2-dev, `25fe69f946311abdaf9ad56591f25fedbc20ac98`) and Python 3.12.

```sh
git clone https://github.com/espressif/esp-idf ~/esp/esp-idf-sdr
git -C ~/esp/esp-idf-sdr checkout 25fe69f946311abdaf9ad56591f25fedbc20ac98
~/esp/esp-idf-sdr/install.sh esp32c3
. ~/esp/esp-idf-sdr/export.sh

cd firmware
python3 ../tools/seite_bauen.py            # builds the embedded dashboard (www/index.html.gz)
idf.py -D BRETT=athom-e27 -D AUSLIEFERUNG=1 set-target esp32c3 build
idf.py -D BRETT=sp530e -D AUSLIEFERUNG=1 -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.sp530e.defaults" build
```

`tools/release.sh <version>` builds both boards without any Wi-Fi credentials, greps the images for the strings in a local `geheim.h` (which is git-ignored and only used for development builds) and writes merged USB images plus `manifest.json` to `release/<version>/`.

Development helpers: `tools/bauen.sh <ip>` builds and uploads over the air, `tools/attrappe.py` serves the dashboard with sample data for UI work. The website and web flasher at etherbulb.com are not part of this repository.

## Repository layout

```
firmware/main/      ESP-IDF application
  sdr.c             snapshot capture, recalibration, PHY state save/restore
  analyse.c         FFT, noise floor, run detection, classification, spur learning
  regeln.c          rules → colour mix or per-strip levels, "what the bulb hears" JSON
  led.c             LEDC driver, gamma, RGB/white interlock
  konfig.c netz.c web.c main.c protokoll.c umzug.c
  bretter/          board definitions (athom-e27.h, sp530e.h)
  espsdr/           files taken from ESPARGOS ESP-SDR (see NOTICE)
  www/seite.html    the dashboard (single page, English)
tools/              build, release, UART, dashboard mock, table generators
tests/              synthetic tests for the classifier
```

## Dashboard API

`GET /api/status`, `GET|POST /api/konfig`, `GET /api/lauschbild[?leeren=1]` (what the bulb hears), `GET /api/probe?s=…&mhz=…`, `GET /api/wlans`, `GET /api/log`, `GET /api/roh` (one raw snapshot), `POST /api/ota[?wechsel=1]`, `POST /api/neustart`. All JSON, all served by the bulb.

## Where to buy

The hardware links below are affiliate links on etherbulb.com (Amazon, eBay, AliExpress). They cost you nothing extra and help pay for the test lamps.

- Bulb: [Athom / IoTorero 12 W RGBCW, ESPHome version](https://etherbulb.com/go/bulb-ali) · [Tasmota version](https://etherbulb.com/go/bulb-ali-tasmota) (AliExpress currently hides this listing from EU addresses)
- Strip controller: [SP530E on Amazon](https://etherbulb.com/go/sp530e-amazon) · [AliExpress](https://etherbulb.com/go/sp530e-ali) · [eBay](https://etherbulb.com/go/sp530e-ebay)
- For the SP530E's first flash: [USB-to-serial adapter, 3.3 V](https://etherbulb.com/go/usbttl-amazon) · [jumper wires](https://etherbulb.com/go/jumper-amazon)
- Strips and power: [RGB+CCT strip, 24 V](https://etherbulb.com/go/rgbcw-amazon) · [WS2812B strip, 5 V](https://etherbulb.com/go/ws2812-amazon) · [24 V / 5 A power supply](https://etherbulb.com/go/psu-amazon)

## License and credits

GPL-3.0-or-later, Copyright (C) 2026 Peter Holzhauser. See `LICENSE` and `NOTICE`.

The receiver path is the work of the ESPARGOS project ([esp-sdr](https://github.com/ESPARGOS/esp-sdr), GPL-3.0-or-later, Florian Euchner, Zoltan Doczi and contributors); several files are used unchanged, `sdr.c` is derived from their ESP32-C3 receiver. Signal and mobile-band tables come from the ESPsoup app. Web flasher built on [esptool-js](https://github.com/espressif/esptool-js).
