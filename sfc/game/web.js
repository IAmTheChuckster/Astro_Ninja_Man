// Builds the Super Famicom ROM from the .nes file. build.py --release copies this into
// index.html with the parts it needs (SFC), which hold no data of the original game.
// It must give the same ROM, byte for byte, as build.py; the page checks the CRC32.
function makeSfc(nes, SFC) {
  const bytes = (b64) => Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));
  const patched = (data, list) => { for (const [at, hex] of list) for (let i = 0; i < hex.length; i += 2) data[at + i / 2] = parseInt(hex.substr(i, 2), 16); return data; };
  const original = nes.subarray(16, 16 + 0x80000), rom = new Uint8Array(0x400000);

  // code: each bank holds PRG bank 62, its own, the port's routines and PRG bank 63
  const prg = patched(original.slice(), SFC.prg), shim = bytes(SFC.shim);
  for (let k = 0; k < 64; k++)
    [prg.subarray(62 * 0x2000, 63 * 0x2000), prg.subarray(k * 0x2000, (k + 1) * 0x2000), shim, prg.subarray(63 * 0x2000)].forEach((p, i) => rom.set(p, k * 0x8000 + i * 0x2000));

  // graphics: the two bit planes alternate by rows; then again with two empty planes for sprites
  const chr = patched(nes.slice(16 + 0x80000, 16 + 0xC0000), SFC.chr);
  for (let t = 0; t < chr.length; t += 16)
    for (let k = 0; k < 16; k++) rom[0x200000 + t + k] = rom[0x240000 + 2 * t + k] = chr[t + (k >> 1) + (k & 1) * 8];

  // drums: played like the NES does, faded out over 2 ms, packed for the sound chip
  let bank = SFC.drumBank;
  for (const { from, keys, backwards } of SFC.drums) {
    const parts = keys.map(([start, length]) => packBrr(drum(original, from, start, length, SFC.tail)));
    const order = parts.map((_, i) => i), offs = [];
    if (backwards) order.reverse();
    let size = 0;
    for (const i of order) { offs[i] = size; size += parts[i].length; }
    const end = size + 31 & ~31, o = (bank & 127) * 0x8000, dv = new DataView(rom.buffer);
    [SFC.low, 0xFFC0 - end].forEach((base, h) => offs.forEach((off, i) => { dv.setUint16(o + h * 96 + i * 4, base + off, true); dv.setUint16(o + h * 96 + i * 4 + 2, base + off, true); }));
    parts.forEach((p, i) => rom.set(p, o + 192 + offs[i]));
    bank += 2;
  }

  // the songs' copy of the sound driver, then everything else the port adds
  rom.set(original.subarray(62 * 0x2000, 63 * 0x2000), SFC.driverAt);
  patched(rom, SFC.driver);
  for (const [at, data] of SFC.blocks) rom.set(bytes(data), at);
  return rom;

  function drum(prg, from, start, length, tail) {
    const mix = (v) => v ? 163.67 / (24329 / v + 100) : 0, n = length * 16 + 1, out = [];
    let level = 64;
    for (let i = 0; i < n; i++) {
      const at = start * 64 + i, byte = prg[at < 0x2000 ? from * 0x2000 + at : 63 * 0x2000 + at - 0x2000];
      for (let b = 0; b < 8; b++) {
        if (byte >> b & 1) { if (level <= 125) level += 2; } else if (level >= 2) level -= 2;
        out.push(mix(level) - mix(64));
      }
    }
    const last = out[out.length - 1];
    for (const f of tail) out.push(last * f);
    const x = new Int32Array(Math.ceil(out.length / 16) * 16 + 16);
    out.forEach((v, i) => {
      const s = Math.min(1, Math.max(-1, v * 1.7)) * 32700, r = Math.floor(s), d = s - r;
      x[i] = d > .5 || d === .5 && r & 1 ? r + 1 : r;
    });
    return x;
  }

  // the same choices as sfc/sound/brr.c
  function packBrr(x) {
    const out = new Uint8Array(x.length / 16 * 9), nib = new Int32Array(16), best = new Int32Array(16);
    const decode = (n, shift, filter, p1, p2) => {
      let s = (n * (1 << shift)) >> 1;
      p2 >>= 1;
      if (filter === 1) s += (p1 >> 1) + (-p1 >> 5);
      else if (filter === 2) s += p1 - p2 + (p2 >> 4) + ((p1 * -3) >> 6);
      else if (filter === 3) s += p1 - p2 + ((p1 * -13) >> 7) + ((p2 * 3) >> 4);
      s = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
      return (s * 2) << 16 >> 16;
    };
    let p1 = 0, p2 = 0;
    for (let i = 0, o = 0; i < x.length; i += 16, o += 9) {
      let low = Infinity, bf = 0, bs = 0, b1 = 0, b2 = 0;
      for (let f = 0; f < (i ? 4 : 1); f++)
        for (let s = 0; s <= 12; s++) {
          let a = p1, b = p2, sum = 0;
          const step = 1 << s, half = step >> 1;
          for (let j = 0; j < 16; j++) {
            const want = x[i + j], rest = want - decode(0, s, f, a, b), n = ((rest + (rest < 0 ? -half : half)) / step) | 0;
            let least = Infinity, c0 = 0, got = 0;
            for (let k = n - 1; k <= n + 1; k++) {
              const c = k < -8 ? -8 : k > 7 ? 7 : k, v = decode(c, s, f, a, b), e = (v - want) * (v - want);
              if (e < least) { least = e; c0 = c; got = v; }
            }
            sum += least; nib[j] = c0 & 15; b = a; a = got;
          }
          if (sum < low) { low = sum; bf = f; bs = s; b1 = a; b2 = b; best.set(nib); }
        }
      p1 = b1; p2 = b2;
      out[o] = bs << 4 | bf << 2 | (i + 16 === x.length ? 1 : 0);
      for (let j = 0; j < 8; j++) out[o + 1 + j] = best[2 * j] << 4 | best[2 * j + 1];
    }
    return out;
  }
}
