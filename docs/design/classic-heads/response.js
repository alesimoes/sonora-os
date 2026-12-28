// An illustrative cabinet response for the mockup: a biquad cascade in the
// shape AS Cab computes (cab_voices.cpp). The figures for the new cabinets are
// placeholders anchored to the speakers' stated resonance and range; they are
// not measurements and not traced from any published graph.
const FS = 48000;

function biquad(type, f, q, db) {
  const w = 2 * Math.PI * f / FS, c = Math.cos(w), al = Math.sin(w) / (2 * q), A = Math.pow(10, db / 40);
  const s = 2 * Math.sqrt(A) * al;
  switch (type) {
    case "hp": return [(1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al];
    case "lp": return [(1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al];
    case "pk": return [1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A];
    case "ls": return [A * ((A + 1) - (A - 1) * c + s), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - s),
                       (A + 1) + (A - 1) * c + s, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - s];
    default: return [A * ((A + 1) + (A - 1) * c + s), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - s),
                     (A + 1) - (A - 1) * c + s, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - s];
  }
}

function gainDb(k, f) {
  const w = 2 * Math.PI * f / FS;
  const re = (b0, b1, b2) => b0 + b1 * Math.cos(w) + b2 * Math.cos(2 * w);
  const im = (b1, b2) => -(b1 * Math.sin(w) + b2 * Math.sin(2 * w));
  const n = Math.hypot(re(k[0], k[1], k[2]), im(k[1], k[2]));
  const d = Math.hypot(re(k[3], k[4], k[5]), im(k[4], k[5]));
  return 20 * Math.log10(n / d);
}

const MIC_FILTERS = [
  [["ls", 160, 0.7, 1.5], ["pk", 5200, 1.1, 4.5], ["lp", 14000, 0.7, 0]],
  [["ls", 220, 0.7, 4], ["hs", 4200, 0.7, -4.5], ["lp", 13000, 0.7, 0]],
  [["ls", 110, 0.7, 3], ["pk", 480, 0.8, -3.5], ["pk", 4200, 1.2, 3]],
  [["ls", 90, 0.7, 1], ["pk", 9000, 0.9, 2], ["lp", 18000, 0.7, 0]]
];

// Order of the "position" choices: cap, cap edge, cone, mid-cone, surround.
const POSITION_FILTERS = [
  [["hs", 2400, 0.7, 3.5], ["ls", 250, 0.7, -1]],
  [],
  [["hs", 1900, 0.7, -5], ["ls", 250, 0.7, 1.5]],
  [["hs", 2100, 0.7, -2.5], ["ls", 250, 0.7, 0.8]],
  [["hs", 1700, 0.7, -8], ["ls", 250, 0.7, 2]]
];

function cabinetCurve(box, state) {
  const list = box.filters.concat(MIC_FILTERS[state.mic], POSITION_FILTERS[state.position]);
  // Distance: the proximity lows go away; 0 is today's sound.
  if (state.distance > 0) list.push(["ls", 220, 0.7, -6 * state.distance / 30], ["hs", 5000, 0.7, -2 * state.distance / 30]);
  if (state.lowCut > 20) list.push(["hp", state.lowCut, 0.707, 0]);
  if (state.highCut < 20000) list.push(["lp", state.highCut, 0.707, 0]);
  const k = list.map((a) => biquad(a[0], a[1], a[2], a[3]));
  const at = (f) => k.reduce((sum, c) => sum + gainDb(c, f), 0);
  // 0 dB is the power average 100 Hz - 5 kHz, as the engine levels it.
  let p = 0, n = 0;
  for (let f = 100; f <= 5000; f *= Math.pow(2, 1 / 12)) { p += Math.pow(10, at(f) / 10); ++n; }
  const level = 10 * Math.log10(p / n);
  return (f) => at(f) - level;
}
