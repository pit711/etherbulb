// Liest den ESPsoup-Signalkatalog (sigcatalog.js) in einer leeren VM und gibt ihn als JSON aus.
import fs from 'node:fs'; import vm from 'node:vm';
const src = fs.readFileSync(new URL('./espsoup-daten/sigcatalog.js', import.meta.url), 'utf8');
const ctx = vm.createContext({});
vm.runInContext(src + '\n;globalThis.__out = SIGCAT;', ctx, { timeout: 2000 });
process.stdout.write(JSON.stringify(ctx.__out));
