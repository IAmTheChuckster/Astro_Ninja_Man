// node convert.mjs GAME.nes OUT: writes the 8 MB YMZ770 sound ROM. Used by patch.py.
import fs from "node:fs";
const [nes, out] = process.argv.slice(2);
const wasm = fs.readFileSync(new URL("sound.wasm", import.meta.url));
const { exports: x } = (await WebAssembly.instantiate(wasm, {})).instance;
new Uint8Array(x.memory.buffer).set(fs.readFileSync(nes), x.rom_in());
x.begin();
for (let n = 0; n < x.sound_count(); n++)
  if (!x.convert(n)) { console.error(`sound ${n} could not be converted`); process.exit(1); }
fs.writeFileSync(out, new Uint8Array(x.memory.buffer, x.rom_out(), 0x800000));
console.log(`sound ROM: ${x.rom_used()} of ${0x800000} bytes used`);
