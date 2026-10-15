'use strict';
// Signal-type catalogue for the classification search (Scan page): every kind of signal the app can tell apart – plus popular
// ones it cannot receive, with the reason – and which ingredient (ingredients.js) finds it. Pure data + search + the mapping
// of a found item (monitor.js) to its signal type (type filter chips). Entries in English, German and Ukrainian ({en, de, uk}); tested by
// tools/test_sigcatalog.mjs.
//   id, e (emoji), n {en,de,uk} name, a: search aliases (lower case, all languages), ing: ingredient id, r: [[loMHz, hiMHz]…],
//   tune: a typical frequency to look at, how {en,de,uk}: how the app recognises it; rx:false + why {en,de,uk} for unreceivable ones.
const SIGCAT = [
  { id: 'elrs', e: '🎮', n: { en: 'ExpressLRS (ELRS 2.4 GHz)', de: 'ExpressLRS (ELRS 2,4 GHz)', uk: 'ExpressLRS (ELRS 2,4 ГГц)' }, a: 'elrs expresslrs lora flrc rc remote control fernsteuerung пульт керування апаратура', ing: 'rc', r: [[2400, 2480]], tune: 2440,
    how: { en: 'Classifier: LoRa chirps (SF/BW) or FLRC bursts, frequency hopping', de: 'Klassifizierer: LoRa-Chirps (SF/BW) bzw. FLRC-Bursts mit Frequenzsprung', uk: 'Класифікатор: LoRa-чирпи (SF/BW) або FLRC-сплески зі стрибками частоти' } },
  { id: 'frsky', e: '🎮', n: { en: 'FrSky ACCST / ACCESS', de: 'FrSky ACCST / ACCESS', uk: 'FrSky ACCST / ACCESS' }, a: 'frsky accst access d16 taranis rc fernsteuerung пульт керування', ing: 'rc', r: [[2400, 2480]], tune: 2440,
    how: { en: 'Classifier: GFSK bursts, 47 channels', de: 'Klassifizierer: GFSK-Bursts, 47 Kanäle', uk: 'Класифікатор: GFSK-сплески, 47 каналів' } },
  { id: 'flysky', e: '🎮', n: { en: 'FlySky AFHDS 2A', de: 'FlySky AFHDS 2A', uk: 'FlySky AFHDS 2A' }, a: 'flysky afhds rc fernsteuerung пульт керування', ing: 'rc', r: [[2400, 2480]], tune: 2440,
    how: { en: 'Classifier: GFSK bursts', de: 'Klassifizierer: GFSK-Bursts', uk: 'Класифікатор: GFSK-сплески' } },
  { id: 'dsmx', e: '🎮', n: { en: 'Spektrum DSM2 / DSMX', de: 'Spektrum DSM2 / DSMX', uk: 'Spektrum DSM2 / DSMX' }, a: 'spektrum dsm dsmx dsm2 rc fernsteuerung пульт керування', ing: 'rc', r: [[2400, 2480]], tune: 2440,
    how: { en: 'Classifier: DSSS chips', de: 'Klassifizierer: DSSS-Chips', uk: 'Класифікатор: DSSS-чипи' } },
  { id: 'ghost', e: '🎮', n: { en: 'ImmersionRC Ghost', de: 'ImmersionRC Ghost', uk: 'ImmersionRC Ghost' }, a: 'ghost immersionrc lora rc пульт', ing: 'rc', r: [[2400, 2480]], tune: 2440,
    how: { en: 'Classifier: LoRa 1625 kHz', de: 'Klassifizierer: LoRa 1625 kHz', uk: 'Класифікатор: LoRa 1625 кГц' } },
  { id: 'lora24', e: '📻', n: { en: 'LoRa 2.4 GHz · Meshtastic 2.4 · TBS Tracer', de: 'LoRa 2,4 GHz · Meshtastic 2,4 · TBS Tracer', uk: 'LoRa 2,4 ГГц · Meshtastic 2.4 · TBS Tracer' }, a: 'lora meshtastic sx1280 sx128x tracer tbs телеметрія', ing: 'rc', r: [[2400, 2483]], tune: 2440,
    how: { en: 'Classifier: chirp rate → SF / bandwidth', de: 'Klassifizierer: Chirp-Rate → SF / Bandbreite', uk: 'Класифікатор: швидкість чирпа → SF / смуга' } },
  { id: 'btclassic', e: '🎧', n: { en: 'Bluetooth Classic (BR/EDR)', de: 'Bluetooth Classic (BR/EDR)', uk: 'Bluetooth Classic (BR/EDR)' }, a: 'bluetooth classic br edr audio headphones kopfhörer блютуз навушники аудіо', ing: 'rc', r: [[2402, 2480]], tune: 2440,
    how: { en: 'Classifier: 1 Mbit/s GFSK with the general access code', de: 'Klassifizierer: GFSK 1 Mbit/s mit Zugangscode', uk: 'Класифікатор: GFSK 1 Мбіт/с із загальним кодом доступу' } },
  { id: 'ocusync', e: '🛰️', n: { en: 'DJI OcuSync / O3 / O4', de: 'DJI OcuSync / O3 / O4', uk: 'DJI OcuSync / O3 / O4' }, a: 'dji ocusync o3 o4 lightbridge drone drohne video дрон відео', ing: 'video', r: [[2400, 2483], [5725, 5850]], tune: 5745,
    how: { en: 'Classifier: LTE-like OFDM (15 kHz) – detect only, encrypted', de: 'Klassifizierer: LTE-artiges OFDM (15 kHz) – nur erkennen, verschlüsselt', uk: 'Класифікатор: LTE-подібний OFDM (15 кГц) – лише виявлення, зашифровано' } },
  { id: 'droneid', e: '🛸', n: { en: 'DJI DroneID', de: 'DJI DroneID', uk: 'DJI DroneID' }, a: 'dji droneid aeroscope drone drohne дрон', ing: 'drones', r: [[2400, 2483], [5725, 5850]], tune: 2437,
    how: { en: 'Classifier: 0.64 ms OFDM burst with Zadoff-Chu symbols', de: 'Klassifizierer: 0,64-ms-OFDM-Burst mit Zadoff-Chu', uk: 'Класифікатор: OFDM-сплеск 0,64 мс із символами Задова–Чу' } },
  { id: 'rid', e: '🛸', n: { en: 'Remote ID (EU / ASTM)', de: 'Remote ID (EU / ASTM)', uk: 'Remote ID (ЄС / ASTM)' }, a: 'remote id rid opendroneid drone drohne pilot дрон пілот', ing: 'drones', r: [[2402, 2480], [5745, 5745]], tune: 2402,
    how: { en: 'Decoder: BLE advertising, Wi-Fi beacon, NAN – with position', de: 'Decoder: BLE-Werbung, WLAN-Beacon, NAN – mit Position', uk: 'Декодер: оголошення BLE, маяк Wi-Fi, NAN – з позицією' } },
  { id: 'analogfpv', e: '🎥', n: { en: 'Analog FPV (PAL/NTSC)', de: 'Analog-FPV (PAL/NTSC)', uk: 'Аналогове FPV (PAL/NTSC)' }, a: 'fpv analog raceband video camera kamera 5.8 5,8 відео камера аналогове', ing: 'video', r: [[5645, 5945]], tune: 5806,
    how: { en: 'Decoder: line sync + live picture', de: 'Decoder: Zeilensync + Live-Bild', uk: 'Декодер: рядкова синхронізація + живе зображення' } },
  { id: 'hdzero', e: '🎥', n: { en: 'HDZero', de: 'HDZero', uk: 'HDZero' }, a: 'hdzero divimath digital fpv video цифрове відео', ing: 'video', r: [[5650, 5920]], tune: 5843,
    how: { en: 'Classifier: ~27 MHz COFDM – detect only', de: 'Klassifizierer: ~27 MHz COFDM – nur erkennen', uk: 'Класифікатор: COFDM ~27 МГц – лише виявлення' } },
  { id: 'walksnail', e: '🎥', n: { en: 'Walksnail / Avatar', de: 'Walksnail / Avatar', uk: 'Walksnail / Avatar' }, a: 'walksnail avatar caddx artosyn digital fpv video цифрове відео', ing: 'video', r: [[5650, 5920]], tune: 5800,
    how: { en: 'Classifier: OFDM 5/10/20 MHz – detect only', de: 'Klassifizierer: OFDM 5/10/20 MHz – nur erkennen', uk: 'Класифікатор: OFDM 5/10/20 МГц – лише виявлення' } },
  { id: 'cofdm', e: '📺', n: { en: 'COFDM / DVB-T video link', de: 'COFDM- / DVB-T-Videofunk', uk: 'Відеолінк COFDM / DVB-T' }, a: 'dvb-t dvbt cofdm video link videofunk 2k відеолінк', ing: 'video', r: [[2300, 2500], [4790, 5990]], tune: 2450,
    how: { en: 'Classifier: DVB-T 2K numerology (DVB-T broadcast at 470–694 MHz is NOT receivable)', de: 'Klassifizierer: DVB-T-2K-Numerologie (DVB-T-Rundfunk 470–694 MHz ist NICHT empfangbar)', uk: 'Класифікатор: нумерологія DVB-T 2K (мовлення DVB-T на 470–694 МГц НЕ приймається)' } },
  { id: 'radar', e: '📍', n: { en: 'Pulsed / weather radar', de: 'Puls- / Wetterradar', uk: 'Імпульсний / метеорадар' }, a: 'radar weather wetterradar pulse puls dfs радар метеорадар імпульс', ing: 'radar', r: [[5250, 5850]], tune: 5600,
    how: { en: 'Classifier: short pulses, low duty cycle', de: 'Klassifizierer: kurze Pulse, geringe Einschaltdauer', uk: 'Класифікатор: короткі імпульси, малий коефіцієнт заповнення' } },
  { id: 'fmcw', e: '📍', n: { en: 'FMCW radar', de: 'FMCW-Radar', uk: 'FMCW-радар' }, a: 'fmcw chirp level radar füllstand abstand радар рівнемір відстань', ing: 'radar', r: [[2400, 2483], [5725, 5875]], tune: 5800,
    how: { en: 'Classifier: linear frequency sweep', de: 'Klassifizierer: linearer Frequenz-Sweep', uk: 'Класифікатор: лінійна розгортка частоти' } },
  { id: 'wifi24', e: '📡', n: { en: 'Wi-Fi 2.4 GHz', de: 'WLAN 2,4 GHz', uk: 'Wi-Fi 2,4 ГГц' }, a: 'wifi wi-fi wlan 802.11 b g n router hotspot вайфай роутер мережа', ing: 'wifi', r: [[2401, 2495]], tune: 2437,
    how: { en: 'Decoder: SSID, BSSID, channel, security', de: 'Decoder: SSID, BSSID, Kanal, Verschlüsselung', uk: 'Декодер: SSID, BSSID, канал, захист' } },
  { id: 'wifi5', e: '📡', n: { en: 'Wi-Fi 5 GHz', de: 'WLAN 5 GHz', uk: 'Wi-Fi 5 ГГц' }, a: 'wifi wi-fi wlan 5ghz 802.11a ac ax wifi6 вайфай роутер мережа', ing: 'wifi', r: [[5150, 5895]], tune: 5180,
    how: { en: 'Decoder: OFDM beacons (802.11a/g)', de: 'Decoder: OFDM-Beacons (802.11a/g)', uk: 'Декодер: OFDM-маяки (802.11a/g)' } },
  { id: 'espnow', e: '📡', n: { en: 'ESP-NOW', de: 'ESP-NOW', uk: 'ESP-NOW' }, a: 'esp-now espnow espressif еспнау', ing: 'wifi', r: [[2401, 2495]], tune: 2412,
    how: { en: 'Decoder: sender MAC', de: 'Decoder: Absender-MAC', uk: 'Декодер: MAC відправника' } },
  { id: 'ble', e: '🔵', n: { en: 'Bluetooth LE', de: 'Bluetooth LE', uk: 'Bluetooth LE' }, a: 'ble bluetooth le sensor beacon ibeacon eddystone thermometer блютуз датчик маячок термометр', ing: 'bluetooth', r: [[2402, 2480]], tune: 2426,
    how: { en: 'Decoder: name, maker, sensor values (BTHome, Xiaomi, Govee …)', de: 'Decoder: Name, Hersteller, Sensorwerte (BTHome, Xiaomi, Govee …)', uk: 'Декодер: назва, виробник, показники датчиків (BTHome, Xiaomi, Govee …)' } },
  { id: 'airtag', e: '🏷️', n: { en: 'Trackers (AirTag, SmartTag, Tile)', de: 'Tracker (AirTag, SmartTag, Tile)', uk: 'Трекери (AirTag, SmartTag, Tile)' }, a: 'airtag tracker tile smarttag find my following stalker verfolgt трекер мітка стеження стежить', ing: 'bluetooth', r: [[2402, 2480]], tune: 2402,
    how: { en: 'Decoder + “following you” warning (local only)', de: 'Decoder + Warnung „folgt dir“ (nur lokal)', uk: 'Декодер + попередження «стежить за вами» (лише локально)' } },
  { id: 'zigbee', e: '🏠', n: { en: 'Zigbee', de: 'Zigbee', uk: 'Zigbee' }, a: 'zigbee hue ikea tradfri 802.15.4 smart home розумний дім зігбі', ing: 'smarthome', r: [[2405, 2480]], tune: 2425,
    how: { en: 'Decoder: PAN, addresses, frame type', de: 'Decoder: PAN, Adressen, Frametyp', uk: 'Декодер: PAN, адреси, тип кадру' } },
  { id: 'thread', e: '🏠', n: { en: 'Thread / Matter', de: 'Thread / Matter', uk: 'Thread / Matter' }, a: 'thread matter openthread smart home розумний дім', ing: 'smarthome', r: [[2405, 2480]], tune: 2475,
    how: { en: 'Decoder: network name, MLE', de: 'Decoder: Netzname, MLE', uk: 'Декодер: назва мережі, MLE' } },
  { id: 'hoymiles', e: '⚡', n: { en: 'Hoymiles inverter', de: 'Hoymiles-Wechselrichter', uk: 'Інвертор Hoymiles' }, a: 'hoymiles solar balcony balkonkraftwerk inverter wechselrichter dtu opendtu інвертор сонячна панель балконна електростанція', ing: 'solar', r: [[2403, 2475]], tune: 2440,
    how: { en: 'Decoder: power, voltage, yield (targeted with the serial number)', de: 'Decoder: Leistung, Spannung, Ertrag (gezielt mit Seriennummer)', uk: 'Декодер: потужність, напруга, вироблення (цілеспрямовано з серійним номером)' } },
  { id: 'nrf24', e: '⚡', n: { en: 'nRF24 / Nordic ESB', de: 'nRF24 / Nordic ESB', uk: 'nRF24 / Nordic ESB' }, a: 'nrf24 nordic esb keyboard mouse tastatur maus клавіатура миша', ing: 'solar', r: [[2400, 2525]], tune: 2440,
    how: { en: 'Decoder: address, payload', de: 'Decoder: Adresse, Nutzdaten', uk: 'Декодер: адреса, корисні дані' } },
  { id: 'ant', e: '❤️', n: { en: 'ANT+', de: 'ANT+', uk: 'ANT+' }, a: 'ant ant+ heart rate puls herzfrequenz fitness garmin пульс серцевий ритм фітнес', ing: 'fitness', r: [[2457, 2457]], tune: 2457,
    how: { en: 'Decoder (experimental)', de: 'Decoder (experimentell)', uk: 'Декодер (експериментально)' } },
  { id: 'lte', e: '📶', n: { en: 'LTE (4G)', de: 'LTE (4G)', uk: 'LTE (4G)' }, a: 'lte 4g mobile mobilfunk telekom vodafone o2 band 1 band 7 handy cell zelle мобільний зв’язок київстар lifecell сота телефон', ing: 'mobile', r: [[2110, 2170], [2620, 2690]], tune: 2630,
    how: { en: 'Decoder: cell ID, operator, MIB', de: 'Decoder: Zell-ID, Betreiber, MIB', uk: 'Декодер: ID соти, оператор, MIB' } },
  { id: 'phone_ul', e: '📱', n: { en: 'Phone transmitting (LTE / 5G uplink)', de: 'Sendendes Handy (LTE-/5G-Uplink)', uk: 'Телефон, що передає (uplink LTE / 5G)' }, a: 'phone handy smartphone uplink endgerät endgeraet telefon mobile phone transmitting pusch band 7 телефон смартфон', ing: 'phones', r: [[2500, 2570]], tune: 2535,
    how: { en: 'Detector: SC-FDMA uplink bursts (PUSCH / PUCCH / SRS), bandwidth, duty', de: 'Detektor: SC-FDMA-Uplink-Bursts (PUSCH / PUCCH / SRS), Bandbreite, Aktivität', uk: 'Детектор: сплески uplink SC-FDMA (PUSCH / PUCCH / SRS), смуга, активність' } },
  { id: 'nr', e: '📶', n: { en: '5G NR', de: '5G NR', uk: '5G NR' }, a: '5g nr mobile mobilfunk ssb cell zelle мобільний зв’язок сота', ing: 'mobile', r: [[2110, 2170]], tune: 2155,
    how: { en: 'Decoder: SSB, PCI, MIB', de: 'Decoder: SSB, PCI, MIB', uk: 'Декодер: SSB, PCI, MIB' } },
  { id: 'microwave', e: '🍲', n: { en: 'Microwave oven', de: 'Mikrowelle', uk: 'Мікрохвильова піч' }, a: 'microwave mikrowelle oven herd 2450 kitchen küche мікрохвильовка піч кухня', ing: 'kitchen', r: [[2400, 2500]], tune: 2450,
    how: { en: 'Detector: wandering carrier, mains rhythm', de: 'Erkennung: wandernder Träger, Netztakt', uk: 'Виявлення: блукаюча несуча, ритм електромережі' } },
  { id: 'camera', e: '📹', n: { en: 'Wireless camera / bug', de: 'Funkkamera / Wanze', uk: 'Бездротова камера / жучок' }, a: 'camera kamera bug wanze spy babyphone av sender hidden versteckt камера жучок прихована радіоняня', ing: 'cameras', r: [[2400, 2483], [5725, 5875]], tune: 2432,
    how: { en: 'Camera finder: transmitters that never pause', de: 'Kamerafinder: Sender, die nie pausieren', uk: 'Пошук камер: передавачі, що ніколи не замовкають' } },
  { id: 'itsg5', e: '🚗', n: { en: 'ITS-G5 / car-to-car (802.11p)', de: 'ITS-G5 / Car2X (802.11p)', uk: 'ITS-G5 / зв’язок між авто (802.11p)' }, a: 'its-g5 itsg5 c2x v2x car2car 802.11p auto car авто автомобіль', ing: 'its', r: [[5855, 5925]], tune: 5900,
    how: { en: 'Decoder: 802.11p frames', de: 'Decoder: 802.11p-Rahmen', uk: 'Декодер: кадри 802.11p' } },
  // popular, but outside what the ESP32 hears
  { id: 'adsb', e: '✈️', n: { en: 'ADS-B (aircraft, 1090 MHz)', de: 'ADS-B (Flugzeuge, 1090 MHz)', uk: 'ADS-B (літаки, 1090 МГц)' }, a: 'adsb ads-b aircraft flugzeug 1090 mode s flightradar літак', rx: false, r: [[1090, 1090]],
    why: { en: '1090 MHz is below 2.13 GHz – the receiver does not lock there.', de: '1090 MHz liegt unter 2,13 GHz – dort rastet der Empfänger nicht ein.', uk: '1090 МГц – нижче 2,13 ГГц, там приймач не захоплюється.' } },
  { id: 'gps', e: '🛰️', n: { en: 'GPS / GNSS (1575 MHz)', de: 'GPS / GNSS (1575 MHz)', uk: 'GPS / GNSS (1575 МГц)' }, a: 'gps gnss galileo glonass 1575 навігація супутник', rx: false, r: [[1575, 1575]],
    why: { en: 'below 2.13 GHz – not receivable.', de: 'unter 2,13 GHz – nicht empfangbar.', uk: 'нижче 2,13 ГГц – не приймається.' } },
  { id: 'lora868', e: '📻', n: { en: 'LoRa 868 MHz · TTN · Meshtastic EU · Crossfire', de: 'LoRa 868 MHz · TTN · Meshtastic EU · Crossfire', uk: 'LoRa 868 МГц · TTN · Meshtastic EU · Crossfire' }, a: 'lora 868 915 ttn lorawan meshtastic crossfire лора', rx: false, r: [[868, 868]],
    why: { en: 'below 2.13 GHz – only LoRa 2.4 GHz is receivable.', de: 'unter 2,13 GHz – nur LoRa 2,4 GHz ist empfangbar.', uk: 'нижче 2,13 ГГц – приймається лише LoRa 2,4 ГГц.' } },
  { id: 'ism433', e: '🔌', n: { en: '433 MHz (sockets, weather stations)', de: '433 MHz (Funksteckdose, Wetterstation)', uk: '433 МГц (розетки, метеостанції)' }, a: '433 socket funksteckdose weather wetterstation garage garagentor розетка метеостанція ворота шлагбаум', rx: false, r: [[433, 433]],
    why: { en: 'below 2.13 GHz – not receivable.', de: 'unter 2,13 GHz – nicht empfangbar.', uk: 'нижче 2,13 ГГц – не приймається.' } },
  { id: 'broadcast', e: '📺', n: { en: 'DVB-T2 / DAB+ / FM radio', de: 'DVB-T2 / DAB+ / UKW', uk: 'DVB-T2 / DAB+ / FM-радіо' }, a: 'dvb-t2 dvbt tv fernsehen dab radio ukw fm телебачення радіо фм', rx: false, r: [[87, 694]],
    why: { en: 'broadcasting is far below 2.13 GHz.', de: 'Rundfunk liegt weit unter 2,13 GHz.', uk: 'мовлення лежить значно нижче 2,13 ГГц.' } },
  { id: 'lowcell', e: '📶', n: { en: 'Mobile 700–1800 MHz (B3, B8, B20, GSM)', de: 'Mobilfunk 700–1800 MHz (B3, B8, B20, GSM)', uk: 'Мобільний зв’язок 700–1800 МГц (B3, B8, B20, GSM)' }, a: 'gsm 2g 900 1800 band 3 band 8 band 20 мобільний', rx: false, r: [[700, 1880]],
    why: { en: 'below 2.13 GHz – only bands 1 and 7 are receivable.', de: 'unter 2,13 GHz – nur Band 1 und Band 7 sind empfangbar.', uk: 'нижче 2,13 ГГц – приймаються лише діапазони 1 і 7.' } },
];
const SIGCAT_BY = Object.fromEntries(SIGCAT.map(s => [s.id, s]));
const sigLang = () => { try { return typeof i18nLang === 'function' ? i18nLang() : 'en'; } catch { return 'en'; } };
// Languages beyond en/de/uk bring their texts in the language file: I18N_EXTRA[lang].sigcat[id] = { n, how?, why?, a? }
// (a = extra search words in that language).
const SIGCAT_FIELD = new Map(SIGCAT.flatMap(s => ['n', 'how', 'why'].filter(f => s[f] && typeof s[f] === 'object').map(f => [s[f], [s.id, f]])));
const sigX = (id, lang) => globalThis.I18N_EXTRA?.[lang]?.sigcat?.[id];
const sigTxt = (o, lang = sigLang()) => { if (!o) return ''; if (typeof o === 'string') return o; if (o[lang]) return o[lang]; const f = SIGCAT_FIELD.get(o); return (f && sigX(f[0], lang)?.[f[1]]) || o.en; };
const sigName = (id, lang) => sigTxt(SIGCAT_BY[id]?.n, lang).replace(/ \(.*\)$/, '') || id;
const sigNorm = s => String(s || '').toLowerCase().normalize('NFD').replace(/[̀-ͯ]/g, '').replace(/ß/g, 'ss').replace(/[’ʼ']/g, '').replace(/[^\p{L}\p{M}\p{N}+ ]+/gu, ' ').replace(/\s+/g, ' ').trim();
// Every query token must hit the name (prefix 100 / word prefix 85), an alias (80 / 65), anywhere in name or aliases (40) or
// the description (15); the sum ranks.
function sigScore(q, name, alias = '', extra = '') {
  const n = sigNorm(name), a = sigNorm(alias), x = sigNorm(extra), toks = sigNorm(q).split(' ').filter(Boolean); if (!toks.length) return 0;
  let s = 0;
  for (const t of toks) {
    let b = 0;
    if (n.startsWith(t)) b = 100; else if (n.split(' ').some(w => w.startsWith(t))) b = 85;
    else if (a.split(' ').includes(t)) b = 80; else if (a.split(' ').some(w => w.startsWith(t))) b = 65;
    else if (n.includes(t) || a.includes(t)) b = 40; else if (x.includes(t)) b = 15;
    if (!b) return 0; s += b;
  }
  return s;
}
function sigSearch(q, lang = sigLang()) {
  if (!sigNorm(q)) return [];
  return SIGCAT.map(s => ({ s, sc: sigScore(q, sigTxt(s.n, 'en') + ' ' + sigTxt(s.n, 'de') + ' ' + sigTxt(s.n, 'uk') + (['en', 'de', 'uk'].includes(lang) ? '' : ' ' + sigTxt(s.n, lang)), s.a + (sigX(s.id, lang)?.a ? ' ' + sigX(s.id, lang).a : ''), sigTxt(s.how, lang) + ' ' + sigTxt(s.why, lang)) })).filter(x => x.sc).map(x => ({ ...x, sc: x.sc + (x.s.rx === false ? 0 : 20) })).sort((a, b) => b.sc - a.sc).map(x => x.s);
}
// receivable with these LO ranges? → {ok} | {ok:false, why}
function sigRx(s, ranges = [[2130, 2730], [4790, 5745]], lang = sigLang()) {
  if (s.rx === false) return { ok: false, why: sigTxt(s.why, lang) };
  const part = (s.r || []).some(([a, b]) => ranges.some(([x, y]) => a <= y && b >= x));
  return part ? { ok: true } : { ok: false, why: { de: 'außerhalb der Empfangsbereiche dieses Boards', uk: 'поза діапазонами приймання цієї плати' }[lang] || 'outside the receivable ranges of this board' };
}
// Signal type of a monitor item (category, key, title, kind) and its decoder result (raw, optional) → catalogue id, or the
// category id itself when nothing more specific is known (type chips fall back to the ingredient name).
function sigTypeOf(it, raw = null) {
  const c = it?.category, key = String(it?.key || ''), t = String(it?.title || ''), lk = raw?.labelKey, rk = raw?.kind || key.split(':')[1];
  if (c === 'bluetooth') return key.startsWith('trk:') || /airtag|smarttag|\btile\b|find my|chipolo|tracker/i.test(t) ? 'airtag' : 'ble';
  if (c === 'wifi') return key.startsWith('its:') ? 'itsg5' : key.startsWith('espnow') || raw?.frameType === 'esp-now' ? 'espnow' : (it.mhz ?? 0) >= 4000 ? 'wifi5' : 'wifi24';
  if (c === 'mobile') return key.startsWith('nr:') ? 'nr' : 'lte';
  if (c === 'smarthome') return /thread/i.test(t) || raw?.thread ? 'thread' : 'zigbee';
  if (c === 'solar') return raw?.fields || /hoymiles|\bHM-|inverter|wechselrichter/i.test(t) ? 'hoymiles' : 'nrf24';
  if (c === 'drones') return /droneid/i.test(t) || rk === 'droneid' ? 'droneid' : 'rid';
  if (c === 'video') return it.kind === 'fpv' || rk === 'analog_fpv' ? 'analogfpv' : rk === 'hdzero' ? 'hdzero' : rk === 'walksnail' ? 'walksnail' : rk === 'dji' ? 'ocusync' : rk === 'dvbt' || rk === 'cofdm' ? 'cofdm' : 'video';
  if (c === 'radar') return rk === 'chirp' ? 'fmcw' : 'radar';
  if (c === 'kitchen') return 'microwave';
  if (c === 'cameras') return 'camera';
  if (c === 'fitness') return 'ant';
  if (c === 'rc') {
    const L = { elrs_lora: 'elrs', elrs_flrc: 'elrs', frsky: 'frsky', flysky: 'flysky', dsmx: 'dsmx', ghost: 'ghost', lora: 'lora24', lora_lr: 'lora24', bt_br: 'btclassic', ble1m: 'ble', ble2m: 'ble', nrf: 'nrf24', nrf250: 'nrf24', droneid: 'droneid', dji: 'ocusync' };
    if (L[lk]) return L[lk];
    if (/elrs|expresslrs/i.test(t)) return 'elrs'; if (/frsky/i.test(t)) return 'frsky'; if (/flysky/i.test(t)) return 'flysky'; if (/dsm/i.test(t)) return 'dsmx'; if (/ghost/i.test(t)) return 'ghost';
    if (rk === 'lora' || /lora/i.test(t)) return 'lora24';
    return 'rc';
  }
  return c || null;
}
if (typeof module !== 'undefined') module.exports = { SIGCAT, SIGCAT_BY, sigTxt, sigName, sigNorm, sigScore, sigSearch, sigRx, sigTypeOf };
