'use strict';
// Mobile network bands (Spectrum → chip "Mobile"): the public operator assignments in Europe (data/mobile_bands_eu.json:
// regulator / auction data per country, operator, band, uplink + downlink block) as a picker – country, uplink / downlink,
// every band with "whole band" and one row per operator block (operator badge in its brand colour + initials, no logos).
// Tapping a row shows exactly that block (app.js specShowRange: rate, LO beside the block, biggest FFT, zoom; uplink with
// max hold – phones send in bursts). Blocks the ESP32-C5 cannot receive are listed folded, with the reason.
// Pure helpers at the top (node-testable); the DOM part only runs in the browser.

const MB_STR_EN = {
  title: 'Mobile networks', chip: 'Mobile', country: 'Country', ul: 'Uplink (phones)', dl: 'Downlink (towers)',
  whole: 'whole band', all: 'all operators', notRx: n => `Not receivable with the ESP32-C5 (${n})`, loading: 'Loading…',
  failed: 'Band data not available.', tdd: 'TDD (up + down)', src: 'Source: public regulator / auction data, as of', none: 'No data for this country yet.',
};
const mbStrings = () => ({ ...MB_STR_EN, ...(typeof i18nRaw === 'function' ? i18nRaw('mob') || {} : {}) });
const MB_COUNTRY_NAMES = { AT: 'Österreich', BE: 'Belgique', BG: 'България', CH: 'Schweiz', CY: 'Κύπρος', CZ: 'Česko', DE: 'Deutschland', DK: 'Danmark', EE: 'Eesti', ES: 'España',
  FI: 'Suomi', FR: 'France', GB: 'United Kingdom', GR: 'Ελλάδα', HR: 'Hrvatska', HU: 'Magyarország', IE: 'Ireland', IS: 'Ísland', IT: 'Italia', LT: 'Lietuva', LU: 'Luxembourg',
  LV: 'Latvija', MT: 'Malta', NL: 'Nederland', NO: 'Norge', PL: 'Polska', PT: 'Portugal', RO: 'România', SE: 'Sverige', SI: 'Slovenija', SK: 'Slovensko', UA: 'Україна',
  RS: 'Srbija', BA: 'Bosna i Hercegovina', ME: 'Crna Gora', MK: 'Северна Македонија', AL: 'Shqipëria', XK: 'Kosovo', MD: 'Moldova', LI: 'Liechtenstein', UK: 'United Kingdom' };

// readable text colour on a brand colour
function mbInk(hex) {
  const m = /^#?([0-9a-f]{6})$/i.exec(hex || ''); if (!m) return '#fff';
  const v = parseInt(m[1], 16), l = (0.299 * (v >> 16) + 0.587 * ((v >> 8) & 255) + 0.114 * (v & 255)) / 255;
  return l > 0.6 ? '#111' : '#fff';
}
// badge letters: "Telekom" → "T", "1&1" → "1&1", "WindTre" → "WT", "Vodafone" → "V"
function mbInitials(name) {
  const s = String(name || '?').trim(); if (s.length <= 3) return s;
  const caps = s.replace(/[^A-Z0-9&]/g, ''); if (caps.length >= 2 && caps.length <= 3) return caps;
  return s[0].toUpperCase();
}
// default country: saved choice, else the browser's region (de-AT → AT, plain "de" → DE), else DE
function mbDefaultCountry(saved, langs, have) {
  const ok = c => c && (!have || have.has(c));
  if (ok(saved)) return saved;
  for (const l of langs || []) { const m = /^[a-z]{2,3}-([A-Z]{2})$/i.exec(l); if (m && ok(m[1].toUpperCase())) return m[1].toUpperCase(); }
  for (const l of langs || []) { const c = String(l).slice(0, 2).toUpperCase(), map = { EN: 'GB', DA: 'DK', SV: 'SE', EL: 'GR', CS: 'CZ', UK: 'UA', SL: 'SI', ET: 'EE', NB: 'NO', NN: 'NO' }; if (ok(map[c] || c)) return map[c] || c; }
  return ok('DE') ? 'DE' : have ? [...have][0] : 'DE';
}
// the rows for one country and direction: bands sorted by frequency, each {band, name, duplex, range, items: [{op, name, color, range, bw, tech, conf}]}
function mbRows(data, cc, dir) {
  const out = new Map();
  for (const a of data?.assignments || []) {
    const op = data.operators?.[a.op]; if (!op || op.country !== cc) continue;
    const b = data.bands?.[a.band]; if (!b) continue;
    const tdd = b.duplex === 'TDD', r = tdd ? (a.dl || a.ul) : dir === 'ul' ? a.ul : a.dl; if (!r || !(r[1] > r[0])) continue;
    const br = tdd ? (b.dl || b.ul) : dir === 'ul' ? b.ul : b.dl; if (!br) continue;
    if (!out.has(a.band)) out.set(a.band, { band: a.band, name: b.name || 'Band ' + a.band, duplex: b.duplex, range: br, items: [] });
    out.get(a.band).items.push({ op: a.op, name: op.name, color: op.color, range: r, bw: a.bwMHz ?? +(r[1] - r[0]).toFixed(1), tech: a.tech || '', conf: a.conf || '' });
  }
  const rows = [...out.values()].sort((x, y) => x.range[0] - y.range[0]);
  for (const r of rows) r.items.sort((x, y) => x.range[0] - y.range[0]);
  return rows;
}

let mbDataP = null;
function mbLoad() {
  if (!mbDataP) mbDataP = fetch('data/mobile_bands_eu.json').then(r => { if (!r.ok) throw Error('HTTP ' + r.status); return r.json(); }).catch(e => { mbDataP = null; throw e; });
  return mbDataP;
}

// ---------- UI ----------
// host: an element (sheet body); o: {receivable(lo, hi) → bool, show(lo, hi, {hold, label}) → bool, done()}
function mbMount(host, o = {}) {
  const S = mbStrings(), h = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt != null) e.textContent = txt; return e; };
  const kv = (k, v) => { try { if (v === undefined) return localStorage.getItem('espsoup.mob.' + k); localStorage.setItem('espsoup.mob.' + k, v); } catch {} return null; };
  const root = h('div', 'mob'), top = h('div', 'mob-top'), sel = h('select'), seg = h('div', 'seg mob-dir'), list = h('div', 'mob-list'), foot = h('p', 'note mob-src');
  sel.setAttribute('aria-label', S.country);
  const bUl = h('button', null, S.ul), bDl = h('button', null, S.dl); bUl.type = bDl.type = 'button'; seg.append(bUl, bDl);
  top.append(sel, seg); root.append(top, list, foot); host.append(root);
  list.textContent = S.loading;
  let data = null, dir = kv('dir') === 'dl' ? 'dl' : 'ul';
  const badge = it => { const b = h('span', 'mob-badge', mbInitials(it.name)); b.style.background = it.color || '#667'; b.style.color = mbInk(it.color); b.setAttribute('aria-hidden', 'true'); return b; };
  const fmt = r => `${+r[0].toFixed(1)}–${+r[1].toFixed(1)} MHz`;
  function row(label, sub, range, items, ok, hold) {
    const b = h('button', 'mob-row' + (ok ? '' : ' off')); b.type = 'button'; b.disabled = !ok;
    const ic = h('span', 'mob-ic'); for (const it of items.slice(0, 4)) ic.append(badge(it));
    const tx = h('span', 'mob-tx'); tx.append(h('b', null, label), h('span', null, sub));
    b.append(ic, tx, h('span', 'mob-f mono', fmt(range)));
    b.onclick = () => { if (o.show?.(range[0], range[1], { hold, label: `${label} · ${sub}` }) !== false) o.done?.(); };
    return b;
  }
  function render() {
    bUl.classList.toggle('on', dir === 'ul'); bDl.classList.toggle('on', dir === 'dl');
    bUl.setAttribute('aria-pressed', String(dir === 'ul')); bDl.setAttribute('aria-pressed', String(dir === 'dl'));
    if (!data) return;
    const cc = sel.value, rows = mbRows(data, cc, dir), rx = [], no = [];
    for (const r of rows) {
      const ok = r.items.some(it => o.receivable ? o.receivable(it.range[0], it.range[1]) : true);
      const grp = h('section', 'mob-band');
      grp.append(h('h4', null, `${r.name}${r.duplex === 'TDD' ? ' · ' + S.tdd : ''}`));
      if (r.items.length > 1) grp.append(row(S.whole, S.all, [Math.min(...r.items.map(i => i.range[0])), Math.max(...r.items.map(i => i.range[1]))], r.items, o.receivable ? o.receivable(...r.range) || ok : true, dir === 'ul' && r.duplex !== 'TDD'));
      for (const it of r.items) grp.append(row(it.name, [`${it.bw} MHz`, it.tech].filter(Boolean).join(' · '), it.range, [it], o.receivable ? o.receivable(it.range[0], it.range[1]) : true, dir === 'ul' && r.duplex !== 'TDD'));
      (ok ? rx : no).push(grp);
    }
    list.replaceChildren(...rx);
    if (!rows.length) list.append(h('p', 'note', S.none));
    if (no.length) { const d = h('details', 'mob-no'), s = h('summary', null, S.notRx(no.length)); d.append(s, ...no); list.append(d); }
  }
  sel.onchange = () => { kv('cc', sel.value); render(); };
  bUl.onclick = () => { dir = 'ul'; kv('dir', dir); render(); };
  bDl.onclick = () => { dir = 'dl'; kv('dir', dir); render(); };
  mbLoad().then(d => {
    data = d;
    const have = new Set(Object.values(d.operators || {}).map(x => x.country));
    for (const c of [...have].sort((a, b) => (MB_COUNTRY_NAMES[a] || a).localeCompare(MB_COUNTRY_NAMES[b] || b))) sel.append(new Option(`${MB_COUNTRY_NAMES[c] || c} (${c})`, c));
    sel.value = mbDefaultCountry(kv('cc'), typeof navigator !== 'undefined' ? navigator.languages || [navigator.language] : [], have);
    foot.textContent = `${S.src} ${d.generated || ''}`;
    render();
  }).catch(() => { list.textContent = S.failed; });
  render();
  return { el: root };
}

if (typeof module !== 'undefined') module.exports = { mbRows, mbInk, mbInitials, mbDefaultCountry, MB_STR_EN };
