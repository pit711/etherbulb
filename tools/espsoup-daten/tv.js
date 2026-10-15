'use strict';
// TV: manual analog video receiver (Tools → TV). Pick a channel from the FPV tables (Raceband, Fatshark, Boscam A/B/E,
// Lowband), a 2.4 GHz AV-sender channel or type any frequency (freqctl.js parser) — the picture starts at once, with or
// without a signal: no signal = snow, like a real analog receiver (the firmware sends no lines without sync, so the snow is
// drawn here; a weak signal shows the real noisy lines). Live lines come from the on-device FM-video demodulator (CAPS
// DEMODFM, fpvview.js fpvVideo.stream: LO 2 MHz below the video centre, level probe, polarity fallbacks); firmware
// without it gets the snapshot path (fpvAnalyze + FpvFrame, slow). Controls like a receiver: channel ◀ ▶, band, seek,
// PAL / NTSC / Auto (also for typed frequencies), gain auto / manual, brightness / contrast / invert, fullscreen.
// Two boards: Dual (two channels, two pictures) or Diversity (same channel, the better line of the two per frame line).
// The ▶ Live video of an FPV / camera find opens this tool on that frequency (spTools.watch) — no second video view.
//
// Pure part (node-tested, tools/test_tv.mjs): TV_BANDS, tvChannels, tvAt, tvWhy, tvStep, tvBandStep, tvSeekList,
// tvLineQuality, tvLut, tvSnowRow, tvDualPlan. UI: window.spTv (open from spTools.open('tv', {mhz, label})).

const TV_BANDS = [
  { id: 'R', name: 'Raceband', mhz: [5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917] },
  { id: 'F', name: 'Fatshark', mhz: [5740, 5760, 5780, 5800, 5820, 5840, 5860, 5880] },
  { id: 'A', name: 'Boscam A', mhz: [5865, 5845, 5825, 5805, 5785, 5765, 5745, 5725] },
  { id: 'B', name: 'Boscam B', mhz: [5733, 5752, 5771, 5790, 5809, 5828, 5847, 5866] },
  { id: 'E', name: 'Boscam E', mhz: [5705, 5685, 5665, 5645, 5885, 5905, 5925, 5945] },
  { id: 'L', name: 'Lowband', mhz: [5362, 5399, 5436, 5473, 5510, 5547, 5584, 5621] },
  // wireless AV senders / analog cameras (4-channel 2.4 GHz modules)
  { id: 'AV', name: '2.4 GHz AV', mhz: [2414, 2432, 2450, 2468] },
  // 1.2/1.3 GHz analog FPV: listed so the reason is visible (the ESP32-C5 LO does not tune below 2.1 GHz)
  { id: '1G', name: '1.2/1.3 GHz', mhz: [1080, 1120, 1160, 1200, 1240, 1280, 1320, 1360] },
];
function tvChannels() {
  const out = [];
  for (const b of TV_BANDS) b.mhz.forEach((mhz, i) => out.push({ id: b.id + (i + 1), band: b.id, bandName: b.name, idx: i, mhz }));
  return out;
}
// channel at a frequency (±0.6 MHz; R7 = F8 = 5880: the first band in table order wins unless prefer names one)
function tvAt(mhz, prefer) {
  if (!Number.isFinite(mhz)) return null;
  const all = tvChannels().filter(c => Math.abs(c.mhz - mhz) <= 0.6);
  return (prefer && all.find(c => c.band === prefer || c.id === prefer)) || all[0] || null;
}
// why a frequency cannot be received with this radio ('' = receivable): bands.js tuneWhy (connected firmware's ranges)
function tvWhy(r, mhz) {
  try { if (typeof tuneWhy === 'function') return tuneWhy(r, mhz); } catch {}
  return mhz >= 2130 && mhz <= 2730 || mhz >= 4790 && mhz <= 5745 ? '' : 'range';
}
// Next / previous receivable channel inside the band of cur ({band, idx} or a free frequency: then the next table channel
// above / below in frequency). ok(mhz) → receivable. Returns a channel or null.
function tvStep(cur, dir, ok = () => true) {
  const all = tvChannels();
  if (cur && cur.band) {
    const b = all.filter(c => c.band === cur.band);
    for (let k = 1; k <= b.length; k++) { const c = b[(cur.idx + dir * k + b.length * 8) % b.length]; if (ok(c.mhz)) return c; }
    return null;
  }
  const f = cur?.mhz ?? 0, list = all.filter(c => ok(c.mhz)).sort((a, b) => a.mhz - b.mhz || a.id.localeCompare(b.id));
  if (!list.length) return null;
  return dir > 0 ? list.find(c => c.mhz > f + 0.5) || list[0] : [...list].reverse().find(c => c.mhz < f - 0.5) || list[list.length - 1];
}
// Next / previous band with at least one receivable channel; keeps the channel index when it is receivable there.
function tvBandStep(bandId, idx, dir, ok = () => true) {
  const n = TV_BANDS.length, i0 = Math.max(0, TV_BANDS.findIndex(b => b.id === bandId));
  for (let k = 1; k <= n; k++) {
    const b = TV_BANDS[(i0 + dir * k + n * 8) % n], chans = b.mhz.map((mhz, i) => ({ id: b.id + (i + 1), band: b.id, bandName: b.name, idx: i, mhz }));
    if (!chans.some(c => ok(c.mhz))) continue;
    return ok(chans[idx]?.mhz) ? chans[idx] : chans.find(c => ok(c.mhz));
  }
  return null;
}
// Seek order: every receivable table frequency once (duplicates like R7/F8 merged), ascending from above curMHz, wrapping.
function tvSeekList(curMHz, ok = () => true) {
  const seen = new Set(), list = [];
  for (const c of tvChannels().sort((a, b) => a.mhz - b.mhz)) if (ok(c.mhz) && !seen.has(c.mhz)) { seen.add(c.mhz); list.push(c); }
  const k = list.findIndex(c => c.mhz > (curMHz ?? 0) + 0.5);
  return k < 0 ? list : list.slice(k).concat(list.slice(0, k));
}
// Quality of one streamed line (diversity): sync measured (flag 1) and little pixel-to-pixel noise. px: composite bytes
// (0 tip, 64 blanking, 213 white). 0..1.
function tvLineQuality(flags, px) {
  let d = 0; for (let i = 1; i < px.length; i++) d += Math.abs(px[i] - px[i - 1]);
  const noise = px.length > 1 ? d / (px.length - 1) / 149 : 1;
  return ((flags & 1) ? 0.5 : 0) + 0.5 * Math.max(0, 1 - 3 * noise);
}
// 256-entry grey ramp for luminance 0..1 (index = lum·255): brightness −0.5..0.5, contrast 0.3..3, invert.
function tvLut(bright = 0, contrast = 1, invert = false) {
  const lut = new Uint8Array(256);
  for (let i = 0; i < 256; i++) {
    let v = ((i / 255 - 0.5) * contrast + 0.5 + bright) * 255;
    v = v < 0 ? 0 : v > 255 ? 255 : v;
    lut[i] = invert ? 255 - v : v;
  }
  return lut;
}
// One row of snow (0..255, a little horizontal correlation like a real receiver's limited video bandwidth). rnd() → 0..1.
function tvSnowRow(out, rnd) { let p = rnd() * 255; for (let x = 0; x < out.length; x++) { const v = rnd() * 255; p = (v * 3 + p) / 4; out[x] = p; } return out; }
// Pixels per line / USB budget for N VFM streams. Full-speed boards behind one hub share ≈ 12 Mbit/s when the hub has a
// single transaction translator (each board alone reaches ≈ 930 kB/s; two VFM streams behind one hub ran clean at 2 × 440,
// ≈ 1.1 MB/s raw). Lines/s ≈ kBps·1000 / (8 + px). Several boards: the per-board budget starts at the shared-hub share
// (n · kBps ≤ TV_HUB_KBPS) and moves along TV_LEVELS with `step` (+1 = less, −1 = more: boards on separate ports / root
// hubs get more); the pixels per line follow the budget so every picture keeps ≈ 6 000 lines/s (≈ 40 % of all lines,
// a frame line is refreshed every ~2.5 frames).
const TV_HUB_KBPS = 1000;
const TV_LEVELS = [850, 640, 520, 440, 360, 300, 250, 200, 160, 125, 100];
function tvPlan(boards, step = 0, res = 'balanced') {
  // one board: sharp 128 px ≈ 6 000 lines/s (USB-limited: a frame line is refreshed every ~2.5 frames), balanced 96 px
  // ≈ 8 000, smooth 64 px ≈ 11 200 lines/s (PARLIO firmware, phone bench test 2026-10-02; 48 px: all 14 100 active lines)
  if (boards < 2) return { px: res === 'sharp' ? 128 : res === 'smooth' ? 64 : 96, kBps: 850, level: -1 };
  const start = Math.max(0, TV_LEVELS.findIndex(k => k * boards <= TV_HUB_KBPS));
  const level = Math.max(0, Math.min(TV_LEVELS.length - 1, start + (step | 0))), kBps = TV_LEVELS[level];
  const target = res === 'sharp' ? 4500 : res === 'smooth' ? 8000 : 6000;   // lines/s per picture
  const px = Math.max(32, Math.min(96, Math.floor((kBps * 1000 / target - 8) / 8) * 8));
  return { px, kBps, level, start };
}
const tvDualPlan = tvPlan;   // old name (two boards)
// Expected lines/s of one stream (the firmware sends ≤ kBps; a PAL source has ≈ 14 400 active lines/s).
function tvExpLines(px, kBps) { return Math.min(14400, Math.round(kBps * 1000 / (8 + px))); }
// USB budget control for several pictures (pure, called every few seconds with the live stream statistics):
// st = [{locked, syncPct, linesPerSec, px, kBps, newGaps (device frames lost since the last call), kBpsIn (measured)}],
// h = {step, fail (lowest step known to overflow … i.e. the most generous budget that failed, null = none), good}.
// → 'down' (less per board: frames lost on the device = USB too slow, or a clean picture far below its line budget),
// 'up' (try more: ≥ 4 calls in a row everything clean and the next level never failed) or ''. Mutates h.
function tvHubStep(st, h, boards, maxStep = TV_LEVELS.length) {
  const gaps = st.reduce((a, s) => a + (s.newGaps || 0), 0);
  const clean = st.filter(s => s.locked && (s.syncPct ?? 0) >= 80 && s.linesPerSec > 0);
  const slow = gaps > 20 || clean.some(s => s.linesPerSec < 0.55 * tvExpLines(s.px, s.kBps));
  const p = tvPlan(boards, h.step);
  if (slow) {
    h.good = 0;
    if (p.level >= TV_LEVELS.length - 1) return '';
    h.fail = h.fail == null ? h.step : Math.max(h.fail, h.step);
    // jump straight to the budget the bus delivered (sum of the measured rates shared by all boards), at least one level
    const tot = st.reduce((a, s) => a + (s.kBpsIn || 0), 0);
    let to = h.step + 1;
    if (tot > 50) while (tvPlan(boards, to).level < TV_LEVELS.length - 1 && tvPlan(boards, to).kBps * boards > 0.95 * tot) to++;
    h.step = Math.min(to, maxStep);
    return 'down';
  }
  if (!gaps && clean.length && clean.every(s => s.linesPerSec >= 0.85 * tvExpLines(s.px, s.kBps))) {
    if (++h.good >= 4 && p.level > 0 && (h.fail == null || h.step - 1 > h.fail)) { h.step--; h.good = 0; return 'up'; }
  } else h.good = 0;
  return '';
}
// Colour (VFMCOLOR): chroma of every display row from the per-frame-line colour store C {nseg, U, V, at} (fpvview.js):
// rows with colour younger than maxAge keep it, rows without get it interpolated from the nearest coloured rows above /
// below, then a vertical box low-pass over k rows (the per-line hue noise of the coarse colour, ≈ 30° rms on the C5
// PARLIO data, averages down; like a PAL delay line). map: display row → frame line (FpvFrame._rowMap). → {U, V} | null.
function tvChromaRows(C, map, R, t, maxAge = 4000, k = 6) {
  if (!C || !C.n) return null;
  const n = C.nseg, U = new Float32Array(R * n), V = new Float32Array(R * n), have = new Int32Array(R).fill(-1);
  let cnt = 0;
  for (let r = 0; r < R; r++) { const b = map[r]; if (b >= 0 && C.at[b] && t - C.at[b] <= maxAge) { have[r] = b; cnt++; } }
  if (cnt < 2) return null;
  let prev = -1;
  for (let r = 0; r <= R; r++) {
    if (r < R && have[r] < 0) continue;
    // rows prev+1 .. r-1 have no colour: interpolate between prev and r (or hold at the ends)
    for (let q = prev + 1; q < r; q++) {
      const a = prev >= 0 ? have[prev] : have[r], c = r < R ? have[r] : have[prev], w = prev >= 0 && r < R ? (q - prev) / (r - prev) : 0;
      for (let j = 0; j < n; j++) { U[q * n + j] = C.U[a * n + j] + (C.U[c * n + j] - C.U[a * n + j]) * w; V[q * n + j] = C.V[a * n + j] + (C.V[c * n + j] - C.V[a * n + j]) * w; }
    }
    if (r < R) { const b = have[r]; for (let j = 0; j < n; j++) { U[r * n + j] = C.U[b * n + j]; V[r * n + j] = C.V[b * n + j]; } prev = r; }
  }
  if (k > 1) {   // vertical box filter (running sum per column)
    const U2 = new Float32Array(R * n), V2 = new Float32Array(R * n), h0 = k >> 1;
    for (let j = 0; j < n; j++) {
      let su = 0, sv = 0, m = 0;
      for (let r = -h0; r < R; r++) {
        const add = r + k - h0 - 1; if (add < R && add >= 0) { su += U[add * n + j]; sv += V[add * n + j]; m++; }
        const rem = r - h0 - 1; if (rem >= 0) { su -= U[rem * n + j]; sv -= V[rem * n + j]; m--; }
        if (r >= 0) { U2[r * n + j] = su / m; V2[r * n + j] = sv / m; }
      }
    }
    return { U: U2, V: V2, n };
  }
  return { U, V, n };
}
// Y'UV (luma 0..1, U/V in the same units) → R'G'B' 0..1 (B = Y + U/0.493, R = Y + V/0.877, G = (Y − 0.299 R − 0.114 B)/0.587).
// Red night mode (theme.js): 256 packed RGBA pixels (little-endian ABGR) for a grey value 0..255 after the brightness LUT.
// Picture: luminance → red only through the tone curve (espRedTone, peak ≈ 0.68). snow = true: the "no signal" snow,
// red only and capped at ESP_RED_SNOW (8 %) so leafing through empty channels / the auto cycle never dazzles.
function tvRedPix(snow = false) {
  const tone = typeof espRedTone === 'function' ? espRedTone : l => 0.68 * l, cap = typeof ESP_RED_SNOW === 'number' ? ESP_RED_SNOW : 0.08;
  const out = new Uint32Array(256);
  for (let i = 0; i < 256; i++) out[i] = (0xff000000 | Math.round(snow ? i * cap : 255 * tone(i / 255))) >>> 0;
  return out;
}
function tvYuvRgb(Y, U, V) { const B = Y + U / 0.493, R = Y + V / 0.877, G = (Y - 0.299 * R - 0.114 * B) / 0.587; return [R, G, B]; }
// Cycle "share the list": the pictures (ids in order) take the next channels after the last picture's one, staggered,
// so N pictures cover the list N times faster. list = channels, cur(id) → {mhz, ch}. → [[id, channel], …]
function tvSplitNext(list, ids, cur) {
  if (!list.length || !ids.length) return [];
  const last = cur(ids[ids.length - 1]), k = list.findIndex(x => Math.abs(x.mhz - last.mhz) < 0.01 && (!last.ch || x.id === last.ch));
  return ids.slice(0, list.length).map((id, i) => [id, list[(k + 1 + i + list.length) % list.length]]);
}
if (typeof module !== 'undefined') module.exports = { TV_BANDS, TV_LEVELS, tvChannels, tvAt, tvWhy, tvStep, tvBandStep, tvSeekList, tvLineQuality, tvLut, tvSnowRow, tvRedPix, tvPlan, tvDualPlan, tvExpLines, tvHubStep, tvSplitNext, tvChromaRows, tvYuvRgb };

// ======================================================================== UI
(function () {
  if (typeof document === 'undefined') return;
  const g = f => { try { return f(); } catch { return undefined; } };
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const now = () => performance.now();
  const h = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt != null) e.textContent = txt; return e; };
  const FB = {
    title: 'TV', sub: 'Analog video receiver · FPV channels and any frequency',
    noSignal: 'NO SIGNAL', searching: 'SYNC…', live: 'LIVE', snaps: 'SNAPSHOTS', offline: 'Connect an ESP32 first.',
    notRx: why => `Not receivable here: ${why}`, band: 'Band', channel: 'Channel', prev: 'Previous channel', next: 'Next channel',
    prevBand: 'Previous band', nextBand: 'Next band', seek: 'Seek', seekStop: 'Stop seek', seeking: (c, f) => `Seeking… ${c} ${f} MHz`,
    seekNone: 'Seek: no channel with a picture found.', seekFound: (c, f) => `Found: ${c} ${f} MHz`, full: 'Fullscreen', exitFull: 'Exit fullscreen',
    res: 'Picture', res_sharp: 'Sharp', res_balanced: 'Balanced', res_smooth: 'Smooth',
    color: 'Colour', sat: 'Saturation', acc: 'Auto (burst)', colorOnSt: n => `colour ${n} lines/s`, colorWait: 'colour: waiting', colorFix: 'colour: fixing norm',
    colorNote: 'Coarse colour: 16 values per line, colour on every 16th–29th line, filled in over about one second.', colorNeedFw: 'Colour needs the ESPsoup firmware ≥ 0.7.1 (VFMCOLOR).', colorSingle: 'Colour only with one picture (USB budget).',
    std: 'Norm', auto: 'Auto', gain: 'Gain', gainAuto: 'Auto gain', bright: 'Brightness', contrast: 'Contrast', invert: 'Invert',
    view: 'Boards', single: 'One picture', dual: 'Dual', div: 'Diversity', screen: n => `Picture ${n}`, free: 'Any frequency',
    chans: 'Channels', snr: v => `SNR ${v} dB`, sync: p => `sync ${p} %`, lines: n => `${n} lines/s`, fps: n => `${n} fps`,
    noLive: 'This firmware has no live video demodulator (DEMODFM): slow snapshot picture. The ESPsoup firmware streams 25 pictures/s.',
    stockFw: 'Stock firmware: snapshots without timestamps — only line strips, no full picture.',
    secondOff: 'Several pictures / Diversity need a second (third, fourth) ESP32 with the ESPsoup firmware (board sheet → connect another ESP32).',
    divNote: 'All boards on the same channel; every frame line is taken from the board that received it best.',
    multi: n => n <= 2 ? 'Dual' : n === 3 ? 'Triple' : n === 4 ? 'Quad' : `${n} pictures`,
    hubNote: (n, px, kBps, lines) => `${n} boards share USB: ${px} px/line · ${kBps} kB/s each · ${[].concat(lines).join(' + ')} lines/s`,
    dualEach: 'Each picture on its own', dualSplit: 'The pictures share the list',
    more: 'More channels at once? One ESP32 per channel – 8 cover a whole band.', moreLink: 'How it works', moreOff: 'Hide this hint',
    why: { low: 'the ESP32-C5 does not tune below 2.13 GHz', gap: 'no reception 2.73–4.79 GHz', high: 'above the receiver range', fw: 'this firmware tunes only to 5.745 GHz (ESPsoup firmware: 5.99 GHz)', c5: '5 GHz needs an ESP32-C5', range: 'outside the receivable range' },
    hint: 'Tap the picture for fullscreen · ←/→ channel · ↑/↓ band · F fullscreen · R record',
    rec: 'Record', recStop: 'Stop', recOn: (t, mb) => `REC ${t} · ${mb}`, recPaused: t => `REC ${t} · paused (no picture)`,
    replay: n => `Last ${n} s`, replayT: 'Save the last 30 seconds from memory (also after the fact)', recSaved: n => `Saved: ${n}`, recFail: e => `Recording failed: ${e}`,
    recHdr: 'Recording', recOsd: 'Burn in channel, frequency and time', recReplay: 'Keep the last 30 s in memory (replay)', recSig: 'Record only while there is a picture',
    recAll: 'All pictures in one video', recNone: 'This browser cannot record video.', recMr: 'This browser records without the 30 s replay.',
    recNote: 'WebM video (VLC, browsers, most players); long recordings are split into 10-minute files. The recording shows the original picture, also in red mode.',
  };
  const MHZ = () => (typeof i18nUnit === 'function' ? i18nUnit('MHz') : 'MHz');   // МГц in Ukrainian
  const T = (k, ...a) => {
    try { if (typeof i18nHas === 'function' && i18nHas('tv.' + k)) return i18nT('tv.' + k, ...a); } catch {}
    const v = k.split('.').reduce((o, p) => o?.[p], FB); return typeof v === 'function' ? v(...a) : v ?? k;
  };
  const LS = 'espsdr.tv';
  const load = () => { try { return JSON.parse(localStorage.getItem(LS) || '{}') || {}; } catch { return {}; } };
  const save = () => { try { localStorage.setItem(LS, JSON.stringify(P)); } catch {} };
  // P: persisted settings
  // per picture: A = mhz/ch, B = mhzB/chB … H = mhzH/chH
  const P = Object.assign({ mhz: 5806, ch: 'R5', mhzB: 5740, chB: 'F1', mhzC: 5658, chC: 'R1', mhzD: 5880, chD: 'R7', mhzE: 5695, chE: 'R2', mhzF: 5732, chF: 'R3', mhzG: 5769, chG: 'R4', mhzH: 5843, chH: 'R6', std: 'auto', gain: 'auto', bright: 0, contrast: 1, invert: false, view: 'single', sel: 'A',
    cycSec: 3, cycScope: 'band', cycStop: true, cycDual: 'each', fav: [], res: 'balanced', color: true, sat: 1, acc: true,
    recOsd: true, recReplay: true, recSig: false, recAll: false }, load());
  if (!Array.isArray(P.fav)) P.fav = [];

  const prim = () => g(() => (S.connected ? radio : null));
  const has = (r, c) => !!r?.caps?.has?.(c);
  // Pictures A … H (up to 8 boards: one per channel covers a whole FPV band): A = the app's board, further boards from the monitor's radio pool (board sheet → connect another
  // ESP32) that stream video (DEMODFM). A board keeps its letter while it stays connected (one that drops out frees its
  // letter; the others keep their pictures and channels); a new board takes the first free letter.
  const IDS = ['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'];
  const slot = Object.fromEntries(IDS.slice(1).map(id => [id, null]));
  let slotT = -1e9;
  function extras() {
    const m = window.spMonitor, out = []; if (!m?.pool) return out;
    for (const s of g(() => m.pool()) || []) {
      if (s.id === 'A' || !s.connected) continue;
      const r = g(() => m.radioOf(s.id));
      if (r?.connected && !r.failed && r !== radio && has(r, 'DEMODFM') && !out.includes(r)) out.push(r);
    }
    return out;
  }
  function syncSlots(force) {
    const t = now(); if (!force && t - slotT < 250) return; slotT = t;
    const ex = extras(), ids = IDS.slice(1);
    for (const id of ids) if (slot[id] && !ex.includes(slot[id])) slot[id] = null;
    for (const r of ex) if (!ids.some(id => slot[id] === r)) { const free = ids.find(id => !slot[id]); if (free) slot[free] = r; }
  }
  const radioOf = id => { if (id === 'A') return prim(); syncSlots(); return slot[id] || null; };
  // letters with a board (A first; only when A is connected)
  const boardIds = () => prim() ? IDS.filter(id => radioOf(id)) : [];
  const okFor = r => mhz => !tvWhy(r, mhz);
  const colorOk = r => has(r, 'VFMCOLOR') && has(r, 'PARLIO');
  const colorOn = r => !!P.color && colorOk(r);

  // ---------------------------------------------------------------- receiver engine (one per picture)
  class Engine {
    constructor(id, getRadio) { this.id = id; this.kind = 'tv:' + id; this.getRadio = getRadio; this.target = null; this.tok = 0; this.running = false; this.stat = null; this.level = null; this.mode = 'idle'; this.err = ''; this.task = null; this.wake = null; }
    // quick: same channel, only the USB budget changed → no new level / gain probe (the picture is back within ~0.3 s)
    tune(t, quick = false) { const same = quick && this.target && this.target.mhz === t.mhz; this.target = { ...t, quick: same }; this.tok++; this.stat = null; if (!same) { this.level = null; g(() => window.fpvVideo.drop(this.kind)); } this.wake?.(); }
    start() { if (this.running) return; this.running = true; this.task = this.loop().finally(() => { this.task = null; }); }
    // the stream is stopped on the board it runs on (a board can move to another letter / drop out meanwhile)
    async stop() { this.running = false; this.tok++; this.wake?.(); const r = this.cur || this.getRadio(); if (r && this.mode === 'live') g(() => r.stopStream()); try { await this.task; } catch {} this.mode = 'idle'; this.cur = null; }
    idle(ms) { return new Promise(res => { const tm = setTimeout(() => { this.wake = null; res(); }, ms); this.wake = () => { clearTimeout(tm); this.wake = null; res(); }; }); }
    async loop() {
      while (this.running) {
        const r = this.getRadio(), tok = this.tok, tg = this.target;
        if (!r || !r.connected || r.failed || !tg) { this.mode = 'offline'; await this.idle(400); continue; }
        if (tvWhy(r, tg.mhz)) { this.mode = 'notrx'; await this.idle(1000); continue; }
        try {
          if (window.spTv?.seeking) { await this.idle(200); continue; }
          if (has(r, 'DEMODFM') && window.fpvVideo?.stream) await this.live(r, tg, tok);
          else await this.snaps(r, tg, tok);
        } catch (e) { this.err = e?.message || String(e); this.mode = 'error'; await this.idle(800); }
      }
    }
    gainFor(r) { const v = this.target?.gain; return v === 'auto' || v == null ? null : Math.max(r.gainMin ?? 0, Math.min(r.gainMax || 80, Number(v))); }
    // one snapshot at the stream's LO: level (M2M4 SNR, dBFS) + picture analysis (polarity / centre for the stream)
    async probe(r, tg, gain) {
      const lo = window.fpvVideo.loFor(r, tg.mhz - 2), bw = r.bandwidthRange ? 20 : 0, lpf = has(r, 'LPF') ? 'AUTO' : 0;
      // 40 MS/s: the C5's 20 MS/s snapshot drops samples without an anti-alias filter, the folded noise hid the sync
      // (phone bench test R5, 0.7.0: 20 MS/s "sync structure too weak", sync quality 0.00–0.25; 40 MS/s detected, 0.84)
      const cap = await r.capture({ freq: lo, rate: 40e6, bits: 8, samples: Math.min(32704, r.bigSamples || 16380), gainMode: 'MANUAL', gain: gain ?? 60, bw, lpf });
      const res = typeof fpvAnalyze === 'function' ? fpvAnalyze(cap.iq, 40e6, lo) : { detected: false };
      this.level = { snr: res.snr, dbfs: res.powerDbfs, detected: !!res.detected, sq: res.syncQuality || 0, std: res.standard, at: now() };
      return res;
    }
    async live(r, tg, tok) {
      this.mode = 'live'; this.cur = r;
      // level / picture probe first (40 MS/s), then the gain probe at the stream's 20 MS/s: the last snapshot before VFM must
      // be a 20 MS/s one (after a 40 MS/s snapshot the PARLIO video stream delivered 0 lines on the phone, 0.7.0)
      let gain = this.gainFor(r), res;
      if (tg.quick && this.lastRes && this.lastGain != null && this.lastR === r) { res = this.lastRes; gain ??= this.lastGain; }
      else {
        res = await this.probe(r, tg, gain ?? this.lastGain ?? 60);
        if (!this.running || tok !== this.tok) return;
        const lo20 = window.fpvVideo.loFor(r, tg.mhz - 2), bw = r.bandwidthRange ? 20 : 0, lpf = has(r, 'LPF') ? 'AUTO' : 0;
        if (gain == null) gain = (await fwStreamGain(r, { freq: lo20, rate: 20e6, gain: this.lastGain ?? 60, bw, lpf, probes: 4, shots: 2 })).gain;
        else await r.capture({ freq: lo20, rate: 20e6, bits: 8, samples: 1024, gainMode: 'MANUAL', gain, bw, lpf });
      }
      this.lastGain = gain; this.lastRes = res; this.lastR = r;
      if (!this.running || tok !== this.tok) return;
      const near = res.detected && Math.abs(res.carrierMHz - tg.mhz) < 4;
      const out = await window.fpvVideo.stream(r, {
        kind: this.kind, mhz: tg.mhz, res: near ? res : { carrierMHz: tg.mhz }, label: tg.label, gain, std: tg.std === 'auto' ? null : tg.std,
        px: tg.px, kBps: tg.kBps, lockMs: 2500, pols: near ? undefined : [0, 1, 2], lpf: has(r, 'LPF') ? 'AUTO' : 0, color: tg.color || null,
        keep: () => this.running && tok === this.tok && !window.spTv?.seeking, onStat: st => { if (tok === this.tok) this.stat = st; }, onLines: tg.onLines,
      });
      if (tok === this.tok) this.stat = out.stat;   // (a retuned engine keeps the new stream's statistics)
      if (out.reason === 'error') throw out.error;
    }
    // firmware without the live demodulator: timestamped (CAPT) or plain snapshots → fpvAnalyze → FpvFrame (fpvVideo.feed)
    async snaps(r, tg, tok) {
      this.mode = has(r, 'CAPT') ? 'snaps' : 'strips';
      const gain = this.gainFor(r) ?? 60, lo = window.fpvVideo.loFor(r, tg.mhz - 2), bw = r.bandwidthRange ? 20 : 0, lpf = has(r, 'LPF') ? 'AUTO' : 0;
      let n = 0, t0 = now();
      while (this.running && tok === this.tok && !window.spTv?.seeking) {
        const c = { freq: lo, rate: 40e6, bits: 8, samples: Math.min(32704, r.bigSamples || 16380), gainMode: 'MANUAL', gain, bw, lpf };
        const cap = has(r, 'CAPT') ? await r.captureStamped(c) : await r.capture(c);
        const res = fpvAnalyze(cap.iq, 40e6, lo);
        this.level = { snr: res.snr, dbfs: res.powerDbfs, detected: !!res.detected, sq: res.syncQuality || 0, std: res.standard, at: now() };
        if (res.detected && Math.abs(res.carrierMHz - tg.mhz) < 4) window.fpvVideo.feed(this.kind, res, { t0Us: cap.t0Us, rate: 40e6 }, { label: tg.label });
        n++;
        if (now() - t0 > 1000) { this.stat = { snapsPerSec: n / ((now() - t0) / 1000), locked: res.detected, ntsc: res.standard === 'NTSC', linesPerSec: null, syncPct: res.detected ? Math.round(res.syncQuality * 100) : null, gain }; n = 0; t0 = now(); }
      }
    }
  }

  // ---------------------------------------------------------------- diversity: one picture from two to four streams
  // All boards receive the same transmitter, so their frame-line numbers (ITU numbering, fpvview LineGrid) agree. Per frame
  // line the best line (tvLineQuality) wins: inside one frame period only a better one replaces it; in the next frame a
  // line must be at least 80 % as good as the row's last one (so a worse board does not flash its line in before the
  // better board's copy arrives); after 80 ms any line replaces it. n[k] = lines taken from board k (A, B, C, D).
  function DivFrame() {
    this.frame = null; this.q = null; this.t = null; this.src = null; this.n = new Array(8).fill(0); this.stale = 80;
    this.reset = std => { this.frame = new FpvFrame(std || 'PAL', { width: 96 }); this.frame.fromStream = true; const L = this.frame.L; this.q = new Float32Array(L); this.t = new Float64Array(L); this.src = new Uint8Array(L); this.n = new Array(8).fill(0); };
    this.add = (k, items, t, std) => {
      if (!this.frame || (std && this.frame.std !== std) || this.frame.W !== items[0]?.lum.length) { this.reset(std); this.frame.W = items[0]?.lum.length || 96; this.frame.buf = new Float32Array(this.frame.L * this.frame.W); }
      const L = this.frame.L, ls = [], fl = [];
      for (const it of items) {
        const b = ((it.f % L) + L) % L, q = tvLineQuality(it.flags, it.px);
        // better than what the row holds, or a new frame (> 25 ms) that is not clearly worse, or the row is stale (> stale ms)
        const age = t - this.t[b];
        if (q > this.q[b] || age > this.stale || (age > 25 && q >= 0.8 * this.q[b])) { this.q[b] = q; this.t[b] = t; this.src[b] = k; ls.push(it.lum); fl.push(b); this.n[k]++; }
      }
      if (ls.length) this.frame.addLines(ls, null, { frameLines: fl, now: t });
      return true;
    };
  }
  const div = new DivFrame();

  // ---------------------------------------------------------------- state
  const E = Object.fromEntries(IDS.map(id => [id, new Engine(id, () => radioOf(id))]));
  let root = null, built = false, open = false, fsScr = null, seekTok = 0, msgText = '', ctl = null;
  // USB budget of several pictures (tvHubStep): reset when the number of pictures or the view changes
  const hub = { step: 0, fail: null, good: 0, n: 0, v: '', t: 0, prev: {}, mem: {} };
  const tv = { seeking: false };
  const SCR = {};
  const curTarget = id => id === 'A' ? { mhz: P.mhz, ch: P.ch } : { mhz: P['mhz' + id] ?? P.mhz, ch: P['ch' + id] ?? '' };
  const views = () => (P.view !== 'single' && boardIds().length >= 2) ? P.view : 'single';
  // the pictures on screen (diversity: one picture "A" made from all boards)
  const activeScreens = () => views() === 'dual' ? boardIds() : ['A'];
  // the boards receiving (diversity: all of them)
  const activeBoards = () => views() === 'single' ? ['A'] : boardIds();
  const selId = () => views() === 'dual' && boardIds().includes(P.sel) ? P.sel : 'A';
  function label(mhz, chId) { const c = chId && tvChannels().find(x => x.id === chId && Math.abs(x.mhz - mhz) < 0.01) || tvAt(mhz); return c ? c.id : ''; }

  function plan() {
    const v = views(), ids = activeBoards(), n = ids.length;
    // per number of streams the session remembers the budget found (Multi and Diversity load the bus alike): switching the
    // view does not probe a level again that already overflowed
    if (hub.n !== n || hub.v !== v) { const mem = hub.mem[n] || { step: 0, fail: null }; Object.assign(hub, { step: mem.step, fail: mem.fail, good: 0, n, v, prev: {} }); }
    const p = tvPlan(n, hub.step, P.res);
    const base = { std: P.std, gain: P.gain, px: p.px, kBps: p.kBps };
    // colour (VFMCOLOR, one picture): px 40, 900 kB/s, 16 U/V pairs per line, automatic line rate, phase lag 2 (colour agent)
    if (v === 'single' && colorOn(prim())) Object.assign(base, { px: 40, kBps: 900, color: { cseg: 16, every: 0, step: 2 } });
    const out = Object.fromEntries(IDS.map(id => [id, null]));
    if (v === 'div') {
      const t = { ...base, mhz: P.mhz, label: label(P.mhz, P.ch) };
      // with the USB budget every board sends only part of the lines (each frame line every ~2.5 frames): a row's best line
      // stays longer before any newer line may replace it (≈ 2 refresh periods of one board, 80…250 ms)
      div.stale = Math.max(80, Math.min(250, 2 * 40 * 15625 / tvExpLines(base.px, base.kBps)));
      ids.forEach((id, k) => { out[id] = { ...t, onLines: (items, s, tm) => div.add(k, items, tm, s.std) }; });
      return out;
    }
    for (const id of ids) { const c = curTarget(id); out[id] = { ...base, mhz: c.mhz, label: label(c.mhz, c.ch) }; }
    return out;
  }
  // apply the current settings to the engines (restarts their streams); quick: only the USB budget changed
  function retune(ids = IDS, quick = false) {
    if (!open) return;
    const p = plan();
    if (views() === 'div') { ids = IDS; if (!quick) div.reset(P.std === 'NTSC' ? 'NTSC' : 'PAL'); }
    for (const id of IDS) {
      const e = E[id], t = p[id];
      if (!t) { if (e.running) e.stop(); continue; }
      if (!ids.includes(id) && e.running) continue;
      e.tune(t, quick); e.start(); if (!quick) cyc.at[id] = now();
    }
    save(); render();
  }

  // ---------------------------------------------------------------- picture drawing
  let rngS = 0x2545f491;
  let RED_PIX = null, RED_SNOW = null;   // tvRedPix tables (built on first use in red mode)
  const rnd = () => { rngS ^= rngS << 13; rngS ^= rngS >>> 17; rngS ^= rngS << 5; return (rngS >>> 0) / 4294967296; };
  function makeScreen(id) {
    const box = h('div', 'tv-scr'); box.dataset.scr = id;
    const cv = h('canvas', 'tv-cv'), top = h('div', 'tv-top'), name = h('b', 'tv-name'), badge = h('span', 'tv-badge'), bot = h('div', 'tv-bot'), bars = h('span', 'tv-bars');
    for (let i = 0; i < 5; i++) bars.append(h('i'));
    const recMark = h('span', 'tv-recmark', '● REC'); recMark.hidden = true;
    top.append(name, recMark, bars, badge); box.append(cv, top, bot);
    const fsRec = h('button', 'tv-fsrec', '●'); fsRec.type = 'button'; fsRec.setAttribute('aria-label', T('rec')); fsRec.title = T('rec');
    fsRec.onclick = e => { e.stopPropagation(); recToggle(); };
    const xBtn = h('button', 'tv-fsx', '✕'); xBtn.type = 'button'; xBtn.setAttribute('aria-label', T('exitFull')); xBtn.title = T('exitFull');
    const prev = h('button', 'tv-fsp', '◀'), next = h('button', 'tv-fsn', '▶');
    for (const [b, d] of [[prev, -1], [next, 1]]) { b.type = 'button'; b.setAttribute('aria-label', T(d < 0 ? 'prev' : 'next')); b.onclick = e => { e.stopPropagation(); chanStep(d, id); }; }
    xBtn.onclick = e => { e.stopPropagation(); fullscreen(null); };
    box.append(xBtn, fsRec, prev, next);
    box.addEventListener('click', () => { if (fsScr) return; if (views() === 'dual') { P.sel = id; save(); render(); } fullscreen(id); });
    const off = document.createElement('canvas');
    return { id, box, cv, name, badge, bot, bars, off, img: null, lastVer: -1, drawn: [], lut: null, lutKey: '', row: new Float32Array(256), recMark, fsRec,
      roff: document.createElement('canvas'), rimg: null };
  }
  const divEngines = () => activeBoards().map(id => E[id]);
  // diversity: the engine whose stream delivered the last line
  const divLast = () => divEngines().reduce((a, e) => ((e.stat?.lastLineMs || 0) > (a?.stat?.lastLineMs || 0) ? e : a), E.A);
  function frameOf(id) {
    if (views() === 'div') return { frame: div.frame, live: divLast().stat, src: null };
    const s = g(() => window.fpvVideo.byKind('tv:' + id));
    return { frame: s?.frame || null, live: s?.live || s?.liveStat || null, src: s };
  }
  function drawScreen(sc, t) {
    const { frame: fr, src } = frameOf(sc.id), eng = views() === 'div' ? divLast() : E[sc.id];
    const W = fr?.W || 128, R = fr ? 2 * fr.g.rows : 576;
    if (!sc.img || sc.img.width !== W || sc.img.height !== R) { sc.img = new ImageData(W, R); sc.off.width = W; sc.off.height = R; }
    const key = `${P.bright}|${P.contrast}|${P.invert}`;
    if (sc.lutKey !== key) { sc.lut = tvLut(+P.bright, +P.contrast, !!P.invert); sc.lutKey = key; }
    const lut = sc.lut, u = new Uint32Array(sc.img.data.buffer), row = sc.row.length >= W ? sc.row : (sc.row = new Float32Array(W));
    const lastLine = views() === 'div' ? (eng?.stat?.lastLineMs || 0) : eng?.stat?.lastLineMs ?? src?.last ?? 0;
    const liveMode = eng?.mode === 'live', fresh = fr && lastLine && t - lastLine < (liveMode ? 300 : 2500);
    // red night mode: picture red only (tone curve, colour reduced to its luminance), snow very dark red (tvRedPix)
    const red = !!window.espTheme?.red;
    if (red && !RED_PIX) { RED_PIX = tvRedPix(false); RED_SNOW = tvRedPix(true); }
    const pix = red ? v => RED_PIX[v] : v => 0xff000000 | (v << 16) | (v << 8) | v, spix = red ? v => RED_SNOW[v] : pix;
    // the recording keeps the original picture: in red mode a grey copy (sc.rimg → sc.roff) is written alongside
    const recCopy = red && !!rec?.wants();
    if (recCopy && (!sc.rimg || sc.rimg.width !== W || sc.rimg.height !== R)) { sc.rimg = new ImageData(W, R); sc.roff.width = W; sc.roff.height = R; }
    const ur = recCopy ? new Uint32Array(sc.rimg.data.buffer) : null, gry = v => 0xff000000 | (v << 16) | (v << 8) | v;
    sc.recCopy = recCopy;
    let shown = 0;
    const C = !red && views() === 'single' && colorOn(eng?.getRadio?.()) ? src?.color : null;
    if (fresh && fr.stamped !== false && C && C.n) {
      // colour picture: luma rows as below, chroma per display row (tvChromaRows), upsampled across the line
      const map = fr._rowMap(), stale = liveMode ? 900 : 4000, ch = tvChromaRows(C, map, R, t);
      const med = s => { const a = s.slice(-200).sort((x, y) => x - y); return a.length ? a[a.length >> 1] : 32; };
      const gsat = (+P.sat || 0) * (P.acc ? Math.min(4, 32 / Math.max(4, med(C.burst))) : 1);
      const n = ch?.n || 0, xs = new Float32Array(W);
      for (let x = 0; x < W; x++) xs[x] = Math.max(0, Math.min(n - 1, (x + 0.5) / W * n - 0.5));
      const L8 = v => lut[v <= 0 ? 0 : v >= 1 ? 255 : (v * 255) | 0];
      for (let r = 0; r < R; r++) {
        let b = map[r];
        if (b < 0 || t - fr.at[b] > stale) { b = -1; for (let d = 1; d <= 3 && b < 0; d++) { const a = map[r - d], c = map[r + d]; if (r - d >= 0 && a >= 0 && t - fr.at[a] <= stale) b = a; else if (r + d < R && c >= 0 && t - fr.at[c] <= stale) b = c; } }
        const o = r * W;
        if (b < 0) { tvSnowRow(row.subarray(0, W), rnd); for (let x = 0; x < W; x++) u[o + x] = spix(lut[row[x] | 0]); continue; }
        shown++;
        const s = b * fr.W, co = r * n;
        for (let x = 0; x < W; x++) {
          const Y = fr.buf[s + x];
          let Uc = 0, Vc = 0;
          if (ch) { const xi = xs[x], i0 = xi | 0, i1 = Math.min(n - 1, i0 + 1), w = xi - i0; Uc = (ch.U[co + i0] + (ch.U[co + i1] - ch.U[co + i0]) * w) * gsat; Vc = (ch.V[co + i0] + (ch.V[co + i1] - ch.V[co + i0]) * w) * gsat; }
          const [Rr, Gg, Bb] = tvYuvRgb(Y, Uc, Vc);
          u[o + x] = 0xff000000 | (L8(Bb) << 16) | (L8(Gg) << 8) | L8(Rr);
        }
      }
      sc.colour = !!ch;
    } else if (fresh && fr.stamped !== false) {
      sc.colour = false;
      const map = fr._rowMap(), stale = liveMode ? 900 : 4000;
      for (let r = 0; r < R; r++) {
        let b = map[r];
        if (b < 0 || t - fr.at[b] > stale) { b = -1; for (let d = 1; d <= 3 && b < 0; d++) { const a = map[r - d], c = map[r + d]; if (r - d >= 0 && a >= 0 && t - fr.at[a] <= stale) b = a; else if (r + d < R && c >= 0 && t - fr.at[c] <= stale) b = c; } }
        const o = r * W;
        if (b < 0) { tvSnowRow(row.subarray(0, W), rnd); for (let x = 0; x < W; x++) { const L = lut[row[x] | 0]; u[o + x] = spix(L); if (ur) ur[o + x] = gry(L); } continue; }
        shown++;
        const s = b * fr.W;
        for (let x = 0; x < W; x++) { let v = fr.buf[s + x]; v = v < 0 ? 0 : v > 1 ? 1 : v; const L = lut[(v * 255) | 0]; u[o + x] = pix(L); if (ur) ur[o + x] = gry(L); }
      }
    } else if (fresh && fr.stamped === false) {
      const im = fr.image(W);
      for (let i = 0, n = W * R; i < n; i++) { const L = lut[im.data[4 * i]]; u[i] = pix(L); if (ur) ur[i] = gry(L); }
      shown = R;
    }
    if (!shown) for (let r = 0; r < R; r++) { tvSnowRow(row.subarray(0, W), rnd); const o = r * W; for (let x = 0; x < W; x++) { const L = lut[row[x] | 0]; u[o + x] = spix(L); if (ur) ur[o + x] = gry(L); } }
    sc.off.getContext('2d').putImageData(sc.img, 0, 0);
    if (ur) sc.roff.getContext('2d').putImageData(sc.rimg, 0, 0);
    const dpr = Math.min(2, window.devicePixelRatio || 1), cw = sc.cv.clientWidth || 320, chh = sc.cv.clientHeight || 240, pw = Math.round(cw * dpr), ph = Math.round(chh * dpr);
    if (sc.cv.width !== pw || sc.cv.height !== ph) { sc.cv.width = pw; sc.cv.height = ph; }
    const x = sc.cv.getContext('2d'); x.imageSmoothingEnabled = true; x.imageSmoothingQuality = 'medium';
    x.drawImage(sc.off, 0, 0, pw, ph);
    // fps: pictures with new lines drawn in the last second
    const ver = fr ? fr.ver : -1;
    if (shown && ver !== sc.lastVer) { sc.drawn.push(t); sc.lastVer = ver; }
    while (sc.drawn.length && t - sc.drawn[0] > 1000) sc.drawn.shift();
    sc.locked = shown > R * 0.3;
    return sc;
  }
  function statusOf(sc) {
    const id = sc.id, dv = views() === 'div', e = dv ? E.A : E[id], tg = curTarget(dv ? 'A' : id), r = e.getRadio();
    const st = dv ? (divLast().stat || divEngines().find(x => x.stat)?.stat) : e.stat, lv = dv ? (divEngines().map(x => x.level).filter(Boolean).sort((a, b) => (b.snr ?? -99) - (a.snr ?? -99))[0] || null) : e.level;
    const lab = label(tg.mhz, tg.ch), f = g(() => freqShort(tg.mhz)) || String(tg.mhz);
    // channel · frequency [picture]; small pictures (3+ on a phone) hide the frequency when there is a channel name (CSS)
    const tag = views() !== 'single' ? `  [${dv ? activeBoards().join('+') : id}]` : '', nm = `${lab ? lab + ' · ' : ''}${f} ${MHZ()}` + tag;
    if (sc.name.textContent !== nm) {
      sc.name.replaceChildren(...(lab ? [h('span', null, lab), h('span', 'tv-nm-f', ` · ${f} ${MHZ()}`)] : [h('span', null, `${f} ${MHZ()}`)]), ...(tag ? [h('span', 'tv-nm-id', tag)] : []));
    }
    let badge, cls;
    if (!r) { badge = T('offline'); cls = 'off'; }
    else if (e.mode === 'notrx' || tvWhy(r, tg.mhz)) { badge = T('noSignal'); cls = 'off'; }
    // lines arrive but rarely with a measured sync (e.g. PAL transmitter, NTSC chosen by hand): torn picture → SYNC…
    else if (sc.locked && e.mode === 'live' && st?.syncPct != null && st.syncPct < 50) { badge = T('searching'); cls = 'mid'; }
    else if (sc.locked) { badge = e.mode === 'live' ? T('live') : T('snaps'); cls = 'on'; }
    else if (e.mode === 'live' && st && st.lines > 0) { badge = T('searching'); cls = 'mid'; }
    else { badge = T('noSignal'); cls = 'off'; }
    if (sc.badge.textContent !== badge) sc.badge.textContent = badge;
    sc.badge.className = 'tv-badge ' + cls;
    // signal bars from the SNR of the last level probe
    // M2M4 SNR (fpvAnalyze) degenerates to −60 dB on a strong, slightly clipped carrier (phone bench test at 2.4 GHz):
    // then unknown, and the bars follow the picture (locked = 3 of 5)
    const snr = lv?.snr != null && lv.snr > -50 ? lv.snr : null;
    const lvl = snr == null ? (sc.locked ? 3 : 0) : Math.max(sc.locked ? 1 : 0, snr < 3 ? 0 : snr < 8 ? 1 : snr < 13 ? 2 : snr < 18 ? 3 : snr < 25 ? 4 : 5);
    [...sc.bars.children].forEach((b, i) => b.classList.toggle('on', i < lvl));
    const parts = [];
    if (!r) parts.push(T('offline'));
    else if (tvWhy(r, tg.mhz)) parts.push(T('notRx', T('why.' + tvWhy(r, tg.mhz))));
    else {
      const known = st && (st.ntsc || st.locked || sc.locked) ? (st.ntsc ? 'NTSC' : 'PAL') : null;
      parts.push(P.std !== 'auto' ? P.std : known ? `${known} (${T('auto')})` : T('auto'));
      parts.push(T('fps', sc.locked ? sc.drawn.length : 0));
      if (st?.linesPerSec != null) parts.push(T('lines', st.linesPerSec));
      else if (st?.snapsPerSec != null) parts.push(`${st.snapsPerSec.toFixed(1)}/s`);
      if (snr != null) parts.push(T('snr', Math.round(snr)));
      if (st?.syncPct != null && st.lines !== 0) parts.push(T('sync', st.syncPct));
      if (st?.gain != null) parts.push(`G ${st.gain}`);
      if (st?.color) parts.push(sc.colour ? T('colorOnSt', st.colorLinesPerSec ?? 0) : st.colorArmed ? T('colorWait') : T('colorFix'));
      if (e.mode === 'snaps') parts.push(T('snaps'));
    }
    const txt = parts.join(' · ');
    if (sc.bot.textContent !== txt) sc.bot.textContent = txt;
  }
  let raf = 0, lastDraw = 0;
  function frameLoop() {
    raf = 0; if (!open) return;
    const t = now();
    if (t - lastDraw >= 33) {          // ≈ 30 pictures/s on the screen (the stream changes ~1300×/s)
      lastDraw = t;
      for (const id of activeScreens()) { const sc = SCR[id]; drawScreen(sc, t); statusOf(sc); }
      if (rec) { try { rec.tick(t); } catch (e) { console.warn('tv rec', e); } }
      adapt();
    }
    raf = requestAnimationFrame(frameLoop);
  }

  // ---------------------------------------------------------------- controls
  function setChan(c, id = selId(), fromCycle = false) {
    if (!c) return;
    if (id === 'A') { P.mhz = c.mhz; P.ch = c.id || ''; } else { P['mhz' + id] = c.mhz; P['ch' + id] = c.id || ''; }
    if (!fromCycle && cyc.held) cyc.held = null;
    ctl?.sync(); retune(views() === 'dual' ? [id] : undefined);
  }

  // ---------------------------------------------------------------- auto cycle (Rundlauf): next channel every N s
  // Scope: this band / all bands / favourites (long-press a channel); channels this board cannot receive are skipped.
  // "Stop on a picture": a channel whose probe found sync (or whose picture locked) holds the cycle until ▶ is tapped.
  // Several pictures: each picture cycles on its own, or the pictures share the list (staggered: N times the speed).
  const cyc = { on: false, held: null, next: 0, at: Object.fromEntries(IDS.map(id => [id, 0])) };
  function cycList(id) {
    const r = radioOf(id), ok = okFor(r), c = curChan(id);
    if (P.cycScope === 'fav') return tvChannels().filter(x => P.fav.includes(x.id) && ok(x.mhz)).sort((a, b) => a.mhz - b.mhz);
    if (P.cycScope === 'band') return tvChannels().filter(x => x.band === (c.band || 'R') && ok(x.mhz));
    return tvSeekList(0, ok);
  }
  function cycAdvance() {
    const v = views(), ids = activeScreens();
    if (v === 'dual' && P.cycDual === 'split') {
      const steps = tvSplitNext(cycList('A'), ids, curTarget); if (!steps.length) return false;
      for (const [id, c] of steps) setChan(c, id, true);
      return true;
    }
    let any = false;
    for (const id of ids) {
      const list = cycList(id); if (!list.length) continue;
      const t = curTarget(id), k = list.findIndex(x => Math.abs(x.mhz - t.mhz) < 0.01 && (!t.ch || x.id === t.ch));
      setChan(list[(k + 1) % list.length], id, true); any = true;
    }
    return any;
  }
  function cycSignal(id) {
    const es = views() === 'div' ? divEngines() : [E[id]], sc = SCR[id];
    if (sc?.locked) return true;
    return es.some(e => { const lv = e.level; return !!(lv && lv.at > cyc.at[id] && lv.detected && lv.sq >= 0.4 && Math.abs((e.stat?.lo ?? curTarget(id).mhz - 2) + 2 - curTarget(id).mhz) < 4); });
  }
  function cycTick() {
    if (!open || !cyc.on || tv.seeking) return;
    const t = now(), ids = activeScreens();
    if (cyc.held) { cycShow(); return; }
    if (P.cycStop) for (const id of ids) if (t - cyc.at[id] > 400 && cycSignal(id)) { cyc.held = id; cycShow(); render(); return; }
    if (t >= cyc.next) {
      if (!cycAdvance()) { cyc.on = false; msg(T('noFav')); render(); return; }
      cyc.next = t + Math.max(0.5, +P.cycSec || 3) * 1000;
    }
    cycShow();
  }
  function cycShow() {
    const el = tv.el; if (!el) return;
    const c = curChan(selId()), s = Math.max(0, Math.ceil((cyc.next - now()) / 1000));
    el.cycInfo.textContent = !cyc.on ? '' : cyc.held ? T('held', label(curTarget(cyc.held).mhz, curTarget(cyc.held).ch) || curTarget(cyc.held).mhz + ' ' + MHZ()) : T('nextIn', c.id || `${curTarget(selId()).mhz} ${MHZ()}`, s);
    el.cycBtn.textContent = !cyc.on ? T('cycStart') : cyc.held ? T('cycResume') : T('cycStop');
    el.cycBtn.classList.toggle('on', cyc.on && !cyc.held);
  }
  function cycToggle() {
    if (cyc.on && cyc.held) { cyc.held = null; cycAdvance(); cyc.next = now() + Math.max(0.5, +P.cycSec || 3) * 1000; cycShow(); render(); return; }   // continue after a hold: next channel now
    cyc.on = !cyc.on; cyc.held = null; cyc.next = now() + Math.max(0.5, +P.cycSec || 3) * 1000;
    if (cyc.on && P.cycScope === 'fav' && !cycList('A').length) { cyc.on = false; msg(T('noFav')); }
    cycShow(); render();
  }
  setInterval(cycTick, 200);
  function favToggle(id) { const i = P.fav.indexOf(id); if (i >= 0) P.fav.splice(i, 1); else P.fav.push(id); save(); listKey = ''; render(); }
  function curChan(id = selId()) { const t = curTarget(id); return tvChannels().find(c => c.id === t.ch && Math.abs(c.mhz - t.mhz) < 0.01) || { mhz: t.mhz }; }
  function chanStep(d, id = selId()) { const r = radioOf(id); setChan(tvStep(curChan(id), d, okFor(r)), id); }
  function bandStep(d, id = selId()) { const r = radioOf(id), c = curChan(id); setChan(tvBandStep(c.band || 'R', c.idx ?? 0, d, okFor(r)), id); }
  async function seek() {
    if (tv.seeking) { tv.seeking = false; seekTok++; render(); return; }
    const id = selId(), r = radioOf(id); if (!r) return;
    const my = ++seekTok; tv.seeking = true; render();
    // stop the stream of this picture, then probe every table channel with one snapshot
    const e = E[id]; g(() => r.stopStream());
    const list = tvSeekList(curTarget(id).mhz, okFor(r));
    let hit = null;
    try {
      for (const c of list) {
        if (seekTok !== my || !open) break;
        msg(T('seeking', c.id, c.mhz));
        const res = await e.probe(r, { mhz: c.mhz }, e.gainFor(r) ?? 70);
        if (res.detected && res.syncQuality >= 0.4 && Math.abs(res.carrierMHz - c.mhz) < 4) { hit = c; break; }
      }
    } catch (er) { msg(er?.message || String(er)); }
    if (seekTok !== my) return;
    tv.seeking = false;
    msg(hit ? T('seekFound', hit.id, hit.mhz) : T('seekNone'));
    if (hit) setChan(hit, id); else retune();
  }
  function msg(s) { msgText = s || ''; const m = root?.querySelector('.tv-msg'); if (m) m.textContent = msgText; }

  // ---------------------------------------------------------------- recording (tvrec.js)
  // what is recorded: the selected picture, or all pictures of the multi view in one grid video (P.recAll)
  function recSources() {
    const red = !!window.espTheme?.red, ids = views() === 'dual' && P.recAll ? activeScreens() : [views() === 'div' ? 'A' : selId()];
    return ids.map(id => {
      const sc = SCR[id], tg = curTarget(views() === 'div' ? 'A' : id), e = views() === 'div' ? divLast() : E[id], st = e?.stat;
      const lab = label(tg.mhz, tg.ch), f = g(() => freqShort(tg.mhz)) || String(tg.mhz), snr = e?.level?.snr;
      const std = P.std !== 'auto' ? P.std : st?.ntsc ? 'NTSC' : st?.locked || sc.locked ? 'PAL' : '';
      return { canvas: red && sc.recCopy && sc.roff.width ? sc.roff : sc.off, label: `${lab ? lab + ' · ' : ''}${f} ${MHZ()}`, sub: [std, snr != null && snr > -50 ? T('snr', Math.round(snr)) : ''].filter(Boolean).join(' · '), locked: !!sc.locked };
    });
  }
  let recSt = { mode: 'none', rec: false }, recMsgT = 0;
  const rec = typeof TvRec === 'function' ? new TvRec({
    sources: recSources, meta: () => { const tg = curTarget(views() === 'div' ? 'A' : selId()); return { ch: views() === 'dual' && P.recAll ? 'multi' : label(tg.mhz, tg.ch), mhz: views() === 'dual' && P.recAll ? null : tg.mhz }; },
    osd: () => !!P.recOsd, onlySig: () => !!P.recSig, replay: () => !!P.recReplay && open,
    save: (name, blob) => (typeof tvRecSave === 'function' ? tvRecSave(name, blob) : Promise.reject(Error('no save'))),
    onSaved: n => { msg(T('recSaved', n)); recMsgT = now(); }, onError: e => msg(T('recFail', e)),
    onState: st => { recSt = st; recShow(); },
  }) : null;
  function recToggle() {
    if (!rec || rec.mode === 'none') { msg(T('recNone')); return; }
    if (rec.recording) rec.stop(); else rec.start();
    recShow();
  }
  function replaySave() { if (rec && !rec.saveReplay(30)) msg(T('recNone')); }
  function recShow() {
    const el = tv.el; if (!el?.recBtn) return;
    const on = !!recSt.rec, dec = typeof i18nDecimal === 'function' ? i18nDecimal() : '.';
    const txt = !on ? '● ' + T('rec') : recSt.paused ? T('recPaused', tvRecClock(recSt.ms)) : T('recOn', tvRecClock(recSt.ms), tvRecSize(recSt.bytes, dec));
    if (el.recBtn.textContent !== txt) el.recBtn.textContent = txt;
    el.recBtn.classList.toggle('on', on); el.recBtn.title = on ? T('recStop') : T('rec');
    const span = Math.floor((recSt.replayMs || 0) / 1000), n = Math.min(30, span), rt = '⟲ ' + T('replay', Math.max(n, 1));
    el.replayBtn.hidden = !rec || rec.mode !== 'wc' || !P.recReplay;
    if (el.replayBtn.textContent !== rt) el.replayBtn.textContent = rt;
    el.replayBtn.disabled = span < 2;
    for (const id of IDS) { const sc = SCR[id]; if (!sc) continue; sc.recMark.hidden = !on; sc.recMark.classList.toggle('paused', !!recSt.paused); sc.fsRec.classList.toggle('on', on); }
    if (el.recNote) el.recNote.textContent = !rec || rec.mode === 'none' ? T('recNone') : rec.mode === 'mr' ? T('recMr') + ' ' + T('recNote') : T('recNote');
  }

  // fullscreen: one picture fills the screen (Android: immersive + landscape like the old video view)
  let prevBack = null, myBack = null;
  function fullscreen(id) {
    fsScr = id;
    for (const k of Object.keys(SCR)) SCR[k].box.classList.toggle('fs', k === id);
    document.body.classList.toggle('tv-fs-on', !!id);
    const bridge = window.EspSdrUsb;
    if (id) {
      if (bridge?.setFullscreen) g(() => bridge.setFullscreen(true));
      else { const p = g(() => SCR[id].box.requestFullscreen?.({ navigationUI: 'hide' })); Promise.resolve(p).then(() => screen.orientation?.lock?.('landscape')).catch(() => {}); }
      if (window.onAndroidBack !== myBack) { prevBack = window.onAndroidBack; myBack = () => { fullscreen(null); return true; }; window.onAndroidBack = myBack; }
    } else {
      if (bridge?.setFullscreen) g(() => bridge.setFullscreen(false));
      else { g(() => screen.orientation?.unlock?.()); if (document.fullscreenElement) g(() => document.exitFullscreen().catch(() => {})); }
      if (window.onAndroidBack === myBack) window.onAndroidBack = prevBack;
      myBack = null;
    }
  }
  document.addEventListener('fullscreenchange', () => { if (fsScr && !document.fullscreenElement && !window.EspSdrUsb) fullscreen(null); });

  // ---------------------------------------------------------------- page
  function build() {
    built = true;
    root = h('div', 'tp tv'); root.id = 'tp-tv';
    const screens = h('div', 'tv-screens');
    for (const id of IDS) { SCR[id] = makeScreen(id); screens.append(SCR[id].box); }
    // tuner bar: picture select (several pictures) · channel ◀ name ▶ · band ◀ name ▶
    const bar = h('div', 'tv-tuner card');
    const pick = h('div', 'seg tv-pick'); for (const id of IDS) { const b = h('button', null, T('screen', id)); b.type = 'button'; b.dataset.pick = id; pick.append(b); }
    const chRow = h('div', 'tv-chrow');
    const cPrev = h('button', 'tv-big', '◀'), cNext = h('button', 'tv-big', '▶'), cName = h('div', 'tv-chname');
    cPrev.type = cNext.type = 'button'; cPrev.setAttribute('aria-label', T('prev')); cNext.setAttribute('aria-label', T('next'));
    cPrev.onclick = () => chanStep(-1); cNext.onclick = () => chanStep(1);
    chRow.append(cPrev, cName, cNext);
    const bRow = h('div', 'tv-bandrow');
    const bPrev = h('button', null, '‹'), bNext = h('button', null, '›'), bName = h('div', 'tv-bandname');
    bPrev.type = bNext.type = 'button'; bPrev.setAttribute('aria-label', T('prevBand')); bNext.setAttribute('aria-label', T('nextBand'));
    bPrev.onclick = () => bandStep(-1); bNext.onclick = () => bandStep(1);
    bRow.append(bPrev, bName, bNext);
    const acts = h('div', 'tv-acts');
    const bSeek = h('button', 'tv-seek', T('seek')), bFull = h('button', null, '⛶ ' + T('full'));
    bSeek.type = bFull.type = 'button'; bSeek.onclick = seek; bFull.onclick = () => fullscreen(selId());
    const recBtn = h('button', 'tv-recbtn', '● ' + T('rec')), replayBtn = h('button', 'tv-replay', '⟲ ' + T('replay', 30));
    recBtn.type = replayBtn.type = 'button'; recBtn.onclick = recToggle; replayBtn.onclick = replaySave; replayBtn.title = T('replayT');
    acts.append(bSeek, bFull, recBtn, replayBtn);
    const m = h('p', 'note tv-msg');
    const cycBox = h('div', 'tv-cyc');
    const cycBtn = h('button', 'tv-cycbtn', T('cycStart')); cycBtn.type = 'button'; cycBtn.onclick = cycToggle;
    const every = h('label', 'tv-every'), secIn = h('input'); secIn.type = 'number'; secIn.min = 0.5; secIn.max = 600; secIn.step = 0.5; secIn.setAttribute('inputmode', 'decimal'); secIn.setAttribute('list', 'tvSecList');
    const dl = h('datalist'); dl.id = 'tvSecList'; for (const v of [1, 2, 3, 5, 10, 30]) { const o = document.createElement('option'); o.value = v; dl.append(o); }
    every.append(h('span', null, T('every')), secIn, h('span', null, T('sec')), dl);
    const scope = h('select', 'tv-scope'); for (const [v, k] of [['band', 'scopeBand'], ['all', 'scopeAll'], ['fav', 'scopeFav']]) scope.append(new Option(T(k), v));
    const stopSig = h('label', 'check tv-stopsig'), stopC = h('input'); stopC.type = 'checkbox'; stopSig.append(stopC, h('span', null, T('stopOnSig')));
    const dualSel = h('select', 'tv-cycdual'); for (const [v, k] of [['each', 'dualEach'], ['split', 'dualSplit']]) dualSel.append(new Option(T(k), v));
    const cycInfo = h('p', 'note tv-cycinfo');
    cycBox.append(h('span', 'tv-lbl', T('cyc')), cycBtn, every, scope, stopSig, dualSel, cycInfo);
    secIn.onchange = () => { const v = Number(secIn.value); if (v >= 0.5) { P.cycSec = v; save(); cyc.next = Math.min(cyc.next, now() + v * 1000); } };
    scope.onchange = () => { P.cycScope = scope.value; save(); };
    stopC.onchange = () => { P.cycStop = stopC.checked; if (!stopC.checked) cyc.held = null; save(); };
    dualSel.onchange = () => { P.cycDual = dualSel.value; save(); };
    bar.append(pick, chRow, bRow, acts, cycBox, m);
    // free frequency (same VFO / parser as everywhere)
    const fcBox = h('div', 'tv-free'); const fcHost = h('div', 'find-vfo tv-vfo'); fcBox.append(h('h3', 'tp-h', T('free')), fcHost);
    // picture settings
    const opts = h('div', 'card tv-opts');
    const segStd = h('div', 'seg tv-std'); for (const v of ['auto', 'PAL', 'NTSC']) { const b = h('button', null, v === 'auto' ? T('auto') : v); b.type = 'button'; b.dataset.std = v; segStd.append(b); }
    const segRes = h('div', 'seg tv-res'); for (const v of ['sharp', 'balanced', 'smooth']) { const b = h('button', null, T('res_' + v)); b.type = 'button'; b.dataset.res = v; segRes.append(b); }
    const viewSeg = h('div', 'seg tv-view'); for (const v of ['single', 'dual', 'div']) { const b = h('button', null, T(v)); b.type = 'button'; b.dataset.view = v; viewSeg.append(b); }
    const gainRow = h('label', 'tv-gain'), gAuto = h('input'), gRange = h('input'), gOut = h('output');
    gAuto.type = 'checkbox'; gRange.type = 'range'; gRange.min = 0; gRange.max = 80; gRange.step = 1;
    const gl = h('span', null, T('gain')); const ga = h('label', 'check'); ga.append(gAuto, h('span', null, T('auto')));
    gainRow.append(gl, ga, gRange, gOut);
    const sl = (k, min, max, step) => { const l = h('label', 'tv-sl'), i = h('input'); i.type = 'range'; i.min = min; i.max = max; i.step = step; i.dataset.k = k; l.append(h('span', null, T(k)), i); return l; };
    const inv = h('label', 'check tv-inv'), invC = h('input'); invC.type = 'checkbox'; inv.append(invC, h('span', null, T('invert')));
    const colBox = h('div', 'tv-colbox'), colL = h('label', 'check'), colC = h('input'); colC.type = 'checkbox'; colL.append(colC, h('span', null, T('color')));
    const satL = h('label', 'tv-sl'), satI = h('input'); satI.type = 'range'; satI.min = 0; satI.max = 3; satI.step = 0.05; satL.append(h('span', null, T('sat')), satI);
    const accL = h('label', 'check'), accC = h('input'); accC.type = 'checkbox'; accL.append(accC, h('span', null, T('acc')));
    const colNote = h('p', 'note tv-colnote');
    colBox.append(colL, satL, accL, colNote);
    const viewBox = h('div', 'tv-viewbox'); viewBox.append(h('span', 'tv-lbl', T('view')), viewSeg, h('p', 'note tv-viewnote'));
    const recBox = h('div', 'tv-recbox'), ck = (k, txt) => { const l = h('label', 'check'), i = h('input'); i.type = 'checkbox'; i.dataset.rk = k; l.append(i, h('span', null, txt)); return l; };
    const recAllL = ck('recAll', T('recAll'));
    recBox.append(h('span', 'tv-lbl', T('recHdr')), ck('recOsd', T('recOsd')), ck('recReplay', T('recReplay')), ck('recSig', T('recSig')), recAllL, h('p', 'note tv-recnote'));
    recBox.onchange = e => { const i = e.target.closest('[data-rk]'); if (!i) return; P[i.dataset.rk] = i.checked; save(); recShow(); };
    opts.append(h('span', 'tv-lbl', T('std')), segStd, colBox, h('span', 'tv-lbl', T('res')), segRes, gainRow, sl('bright', -0.5, 0.5, 0.02), sl('contrast', 0.3, 3, 0.05), inv, viewBox, recBox);
    // channel table
    const list = h('div', 'tv-list'); const listBox = h('div', 'tv-listbox'); listBox.append(h('h3', 'tp-h', T('chans')), list);
    const note = h('p', 'note tv-fwnote');
    // one board connected: more boards = more pictures at once (link to the website's calculator; dismissable)
    const more = h('p', 'tv-more'), moreA = h('a', null, T('moreLink')), moreX = h('button', null, '✕');
    moreA.href = 'https://espsoup.com/#multi-tv'; moreA.target = '_blank'; moreA.rel = 'noopener';
    moreX.type = 'button'; moreX.title = T('moreOff'); moreX.setAttribute('aria-label', T('moreOff'));
    moreX.onclick = () => { try { localStorage.setItem('espsdr.tvMoreOff', '1'); } catch {} more.hidden = true; };
    more.append(h('span', null, T('more')), moreA, moreX); more.hidden = true;
    root.append(screens, more, bar, note, listBox, fcBox, opts, h('p', 'note', T('hint')));
    document.getElementById('pageStore')?.append(root);
    // wiring
    pick.onclick = e => { const b = e.target.closest('[data-pick]'); if (!b) return; P.sel = b.dataset.pick; save(); ctl?.sync(); render(); };
    segStd.onclick = e => { const b = e.target.closest('[data-std]'); if (!b) return; P.std = b.dataset.std; retune(); };
    segRes.onclick = e => { const b = e.target.closest('[data-res]'); if (!b) return; P.res = b.dataset.res; retune(); };
    viewSeg.onclick = e => { const b = e.target.closest('[data-view]'); if (!b || b.disabled) return; P.view = b.dataset.view; if (P.view !== 'dual') P.sel = 'A'; hub.n = -1; retune(); };
    gAuto.onchange = () => { P.gain = gAuto.checked ? 'auto' : Number(gRange.value) || 60; retune(); };
    gRange.oninput = () => { gOut.textContent = gRange.value; };
    gRange.onchange = () => { P.gain = Number(gRange.value); gAuto.checked = false; retune(); };
    for (const i of opts.querySelectorAll('.tv-sl input')) i.oninput = () => { P[i.dataset.k] = Number(i.value); save(); };
    invC.onchange = () => { P.invert = invC.checked; save(); };
    colC.onchange = () => { P.color = colC.checked; retune(); };
    satI.oninput = () => { P.sat = Number(satI.value); save(); };
    accC.onchange = () => { P.acc = accC.checked; save(); };
    let lp = null;   // long-press (or right click) on a channel: favourite
    list.addEventListener('contextmenu', e => { const b = e.target.closest('[data-ch]'); if (!b) return; e.preventDefault(); lp = { id: b.dataset.ch, t: now(), used: true }; favToggle(b.dataset.ch); });
    list.addEventListener('pointerdown', e => { const b = e.target.closest('[data-ch]'); if (!b) return; const id = b.dataset.ch; lp = { id, t: now(), used: false, tm: setTimeout(() => { if (lp?.id === id && !lp.used) { lp.used = true; favToggle(id); } }, 600) }; });
    for (const ev of ['pointerup', 'pointercancel', 'pointerleave']) list.addEventListener(ev, () => { if (lp?.tm) clearTimeout(lp.tm); });
    list.onclick = e => { const b = e.target.closest('[data-ch]'); if (!b || b.disabled) return; if (lp?.used && lp.id === b.dataset.ch && now() - lp.t < 1500) { lp = null; return; } const c = tvChannels().find(x => x.id === b.dataset.ch); setChan(c); };
    if (typeof FreqCtl === 'function') ctl = new FreqCtl(fcHost, { get: () => curTarget(selId()).mhz, set: f => setChan({ mhz: f, id: tvAt(f)?.id || '' }), ranges: () => g(() => tunableRanges(radioOf(selId()))) || [[2130, 2730], [4790, 5745]], family: () => (prim()?.family || 'C5'), band: f => { const c = tvAt(f); return c ? `${c.id} · ${c.bandName}` : ''; } });
    Object.assign(tv, { el: { more, pick, cName, bName, bSeek, segStd, segRes, viewSeg, gAuto, gRange, gOut, invC, list, note, opts, viewNote: viewBox.querySelector('.tv-viewnote'), colC, satI, accC, colNote, cycBtn, secIn, scope, stopC, dualSel, cycInfo, recBtn, replayBtn, recBox, recAllL, recNote: recBox.querySelector('.tv-recnote') } });
    root.addEventListener('keydown', onKey);
  }
  function onKey(e) {
    if (e.target.closest('input,select,textarea,.fc-disp')) return;
    if (e.key === 'ArrowLeft') chanStep(-1); else if (e.key === 'ArrowRight') chanStep(1);
    else if (e.key === 'ArrowUp') bandStep(1); else if (e.key === 'ArrowDown') bandStep(-1);
    else if (e.key === 'f' || e.key === 'F') fullscreen(fsScr ? null : selId());
    else if ((e.key === 'r' || e.key === 'R') && !e.ctrlKey && !e.metaKey) recToggle();
    else return;
    e.preventDefault();
  }
  document.addEventListener('keydown', e => { if (!open) return; if (e.key === 'Escape' && fsScr) { e.preventDefault(); e.stopPropagation(); fullscreen(null); return; } if (document.activeElement === document.body || fsScr) onKey(e); }, true);

  // static parts: labels, channel table, settings (on open and when something changes)
  let listKey = '';
  function render() {
    if (!built) return;
    syncSlots(true);
    const el = tv.el, v = views(), id = selId(), r = radioOf(id), tg = curTarget(id), c = curChan(id), bids = boardIds(), two = bids.length >= 2, act = activeScreens();
    // the number of pictures changed (a board joined / left): restart with the new plan (USB budget per board)
    if (open && hub.n !== activeBoards().length) queueMicrotask(() => retune());
    root.classList.toggle('dual', v === 'dual'); root.classList.toggle('div', v === 'div');
    for (let k = 2; k <= 8; k++) root.classList.toggle('n' + k, v === 'dual' && act.length === k);
    root.classList.toggle('many', v === 'dual' && act.length >= 3);
    for (const sid of IDS) SCR[sid].box.hidden = !act.includes(sid);
    el.pick.hidden = v !== 'dual';
    let moreOff = false; try { moreOff = localStorage.getItem('espsdr.tvMoreOff') === '1'; } catch {}
    el.more.hidden = moreOff || bids.length !== 1;
    for (const b of el.pick.children) { b.classList.toggle('on', b.dataset.pick === id); b.hidden = !act.includes(b.dataset.pick); }
    for (const sid of IDS) SCR[sid].box.classList.toggle('sel', v === 'dual' && sid === id);
    el.cName.innerHTML = '';
    el.cName.append(h('b', null, c.id || '—'), h('span', null, `${g(() => freqShort(tg.mhz)) || tg.mhz} ${MHZ()}`));
    el.bName.textContent = c.band ? TV_BANDS.find(b => b.id === c.band).name : T('free');
    el.bSeek.textContent = tv.seeking ? T('seekStop') : T('seek'); el.bSeek.classList.toggle('on', tv.seeking);
    for (const b of el.segStd.children) b.classList.toggle('on', b.dataset.std === P.std);
    for (const b of el.segRes.children) { b.classList.toggle('on', b.dataset.res === P.res); b.disabled = v !== 'single' || colorOn(r); }
    const cok = colorOk(prim());
    el.colC.checked = !!P.color && cok; el.colC.disabled = !cok || v !== 'single'; el.satI.value = P.sat; el.accC.checked = !!P.acc; el.satI.disabled = el.accC.disabled = !(cok && P.color && v === 'single');
    el.colNote.textContent = !prim() ? '' : !cok ? T('colorNeedFw') : v !== 'single' ? T('colorSingle') : P.color ? T('colorNote') : '';
    for (const b of el.viewSeg.children) {
      b.classList.toggle('on', b.dataset.view === v); b.disabled = b.dataset.view !== 'single' && !two;
      if (b.dataset.view === 'dual') { const s = T('multi', Math.max(2, bids.length)); if (b.textContent !== s) b.textContent = s; }
    }
    el.viewNote.textContent = !two ? T('secondOff') : v === 'div' ? T('divNote') : '';
    el.gAuto.checked = P.gain === 'auto'; el.gRange.value = P.gain === 'auto' ? (E[id].stat?.gain ?? E.A.stat?.gain ?? 60) : P.gain; el.gOut.textContent = el.gRange.value;
    for (const i of el.opts.querySelectorAll('.tv-sl input')) i.value = P[i.dataset.k];
    el.invC.checked = !!P.invert;
    if (document.activeElement !== el.secIn) el.secIn.value = P.cycSec; el.scope.value = P.cycScope; el.stopC.checked = !!P.cycStop; el.dualSel.value = P.cycDual; el.dualSel.hidden = v !== 'dual';
    cycShow();
    for (const i of el.recBox.querySelectorAll('[data-rk]')) i.checked = !!P[i.dataset.rk];
    el.recAllL.hidden = v !== 'dual';
    recShow();
    el.note.textContent = !r ? T('offline') : !has(r, 'DEMODFM') ? (has(r, 'CAPT') ? T('noLive') : T('stockFw')) : '';
    // channel table, receivable per this board's firmware
    const ok = okFor(r), lk = `${tg.mhz}|${c.id}|${g(() => tunableText(r))}|${P.fav.join()}`;
    if (lk !== listKey) {
      listKey = lk;
      el.list.innerHTML = '';
      for (const b of TV_BANDS) {
        const row = h('div', 'tv-band'); row.append(h('span', 'tv-bl', b.name));
        const chips = h('div', 'tv-chips');
        b.mhz.forEach((mhz, i) => {
          const cid = b.id + (i + 1), why = r ? tvWhy(r, mhz) : tvWhy(null, mhz), btn = h('button', 'tv-ch' + (cid === c.id ? ' on' : '') + (why ? ' no' : '') + (P.fav.includes(cid) ? ' fav' : ''));
          btn.type = 'button'; btn.dataset.ch = cid; btn.disabled = !!why && !!r;
          btn.append(h('b', null, cid), h('small', null, String(mhz)));
          btn.title = why ? T('notRx', T('why.' + why)) : `${cid} · ${mhz} ${MHZ()}`;
          chips.append(btn);
        });
        row.append(chips); el.list.append(row);
      }
    }
    ctl?.sync();
  }
  // several pictures: the boards share the USB (one hub = one full-speed bus) → per-board budget from tvHubStep: frames
  // lost on a board or clean pictures far below their line budget → less per board; everything clean for 12 s → try more
  // (boards on separate ports), never again a level that overflowed. Every change is logged in hub.log (diagnostics).
  hub.log = [];
  function adapt() {
    const t = now(); if (t - hub.t < 3000) return; hub.t = t;
    if (views() === 'single' || tv.seeking) return;
    const all = activeBoards(), ids = all.filter(id => E[id].mode === 'live'), es = ids.map(id => E[id]);
    if (!es.length || es.some(e => !e.stat || t - (e.stat.startedMs || t) < 4000)) { hub.good = 0; return; }   // still starting
    const st = es.map((e, k) => {
      const s = e.stat, p = hub.prev[ids[k]], gaps = s.seqGaps || 0;
      const newGaps = p && p.stat === s && gaps >= p.gaps ? gaps - p.gaps : 0;
      hub.prev[ids[k]] = { stat: s, gaps };
      return { locked: s.locked, syncPct: s.syncPct, linesPerSec: s.linesPerSec, px: s.px, kBps: s.kBps, newGaps, kBpsIn: s.kBpsIn || 0 };
    });
    const before = tvPlan(all.length, hub.step, P.res), d = tvHubStep(st, hub, all.length);
    if (d) {
      const after = tvPlan(all.length, hub.step, P.res);
      hub.log.push({ t: Math.round(t), dir: d, from: before.kBps, to: after.kBps, px: after.px, st: st.map(s => ({ l: s.linesPerSec, g: s.newGaps, in: s.kBpsIn, sync: s.syncPct })) });
      if (hub.log.length > 40) hub.log.shift();
      hub.mem[all.length] = { step: hub.step, fail: hub.fail };
      retune(IDS, true);
      return;
    }
    msg(T('hubNote', all.length, st[0].px, st[0].kBps, st.map(s => s.linesPerSec)));
  }

  // ---------------------------------------------------------------- open / close (spTools page)
  let radioOwned = false;
  async function start(opt = {}) {
    if (!built) build();
    open = true;
    if (opt.mhz != null) {
      const c = tvAt(opt.mhz, opt.ch);
      const f = Math.round(opt.mhz * 1000) / 1000, cid = c && Math.abs(c.mhz - opt.mhz) < 0.6 ? c.id : '';
      if (P.view === 'dual' && P.sel !== 'A' && IDS.includes(P.sel)) { P['mhz' + P.sel] = f; P['ch' + P.sel] = cid; }
      else { P.mhz = f; P.ch = cid; }
    }
    if (opt.std) P.std = opt.std;
    render(); msg('');
    g(() => window.EspSdrUsb?.keepScreenOn?.(true));
    if (!raf) raf = requestAnimationFrame(frameLoop);
    try { if (prim()) { await window.spTools.acquire('tv'); radioOwned = true; } } catch (e) { msg(e.message); }
    retune();
  }
  async function stop() {
    open = false; tv.seeking = false; seekTok++; cyc.on = false; cyc.held = null;
    try { rec?.close(); } catch (e) { console.warn('tv rec', e); }
    if (fsScr) fullscreen(null);
    if (raf) { cancelAnimationFrame(raf); raf = 0; }
    await Promise.all(IDS.map(id => E[id].stop()));
    g(() => window.EspSdrUsb?.keepScreenOn?.(!!S.connected));
    if (radioOwned) { radioOwned = false; g(() => window.spTools.release('tv')); }
  }
  // the board was connected after opening: start receiving
  setInterval(() => { if (open && prim() && !radioOwned && !g(() => window.spMonitor?.running)) { window.spTools.acquire('tv').then(() => { radioOwned = true; retune(); }).catch(() => {}); } if (open) render(); }, 1500);

  Object.defineProperties(tv, Object.getOwnPropertyDescriptors({   // keeps the getters (Object.assign would copy their values once)
    page: () => { if (!built) build(); return root; }, start, stop, seek, fullscreen, setChan, chanStep, bandStep, render,
    get running() { return IDS.some(id => E[id].running); }, get settings() { return { ...P }; }, set: o => { Object.assign(P, o); retune(); },
    get engines() { return E; }, get div() { return div; }, get open() { return open; }, views, cycToggle, get cycle() { return { ...cyc }; },
    get rec() { return rec; }, recToggle, replaySave,
    boards: () => boardIds(), get hub() { return { step: hub.step, fail: hub.fail, n: hub.n, plan: tvPlan(Math.max(1, hub.n), hub.step, P.res), log: hub.log.slice() }; },
    // test / measurement helper: what the picture shows now
    metrics() {
      const out = {}, one = e => { const st = e.stat || {};
        return { mode: e.mode, linesPerSec: st.linesPerSec ?? null, syncPct: st.syncPct ?? null, std: st.ntsc ? 'NTSC' : st.locked ? 'PAL' : null, gain: st.gain ?? null, px: st.px ?? null, kBps: st.kBps ?? null,
          kBpsIn: st.kBpsIn ?? null, seqGaps: st.seqGaps ?? null, duty: st.duty ?? null, lines: st.lines ?? null, snr: e.level?.snr ?? null, dbfs: e.level?.dbfs ?? null, detected: e.level?.detected ?? null, lo: st.lo ?? null, pol: st.pol ?? null,
          board: g(() => e.getRadio()?.usbSerial || e.getRadio()?.name) || null }; };
      for (const id of activeScreens()) {
        const sc = SCR[id], e = views() === 'div' ? E.A : E[id];
        out[id] = { mhz: curTarget(id).mhz, ch: curTarget(id).ch, locked: !!sc.locked, badge: sc.badge.textContent, status: sc.bot.textContent, fps: sc.locked ? sc.drawn.length : 0, ...one(e) };
      }
      if (views() === 'div') {
        out.div = { boards: activeBoards() };
        activeBoards().forEach((id, k) => { out.div['from' + id] = div.n[k]; out.div[id] = one(E[id]); });
      }
      return out;
    },
  }));

  window.spTv = tv;
})();
