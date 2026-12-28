// The cabinets, speakers and partners, as common/cabinets/.../catalog.h has
// them (ADR-0417); sizes only set the drawing's proportions.
const SPEAKERS = [
  { name: "broad 75", data: "12 in  /  75 W  /  ceramic  /  16 ohm", cone: "#2b2826", filters: [["hp", 85, 1.1, 0], ["pk", 120, 1.3, 2.5], ["pk", 480, 0.9, -4.5], ["pk", 2900, 1.5, 4], ["pk", 4300, 3, 2], ["lp", 5200, 1, 0], ["lp", 7200, 0.7, 0]] },
  { name: "warm 25", data: "12 in  /  25 W  /  ceramic  /  16 ohm", cone: "#352c24", filters: [["hp", 75, 1.1, 0], ["pk", 125, 1.4, 2.5], ["pk", 420, 0.9, -2], ["pk", 2200, 1.4, 5], ["pk", 3600, 3, 1.5], ["lp", 5000, 1, 0], ["lp", 6500, 0.7, 0]] },
  { name: "forward 60", data: "12 in  /  60 W  /  ceramic  /  16 ohm", cone: "#242426", filters: [["hp", 72, 1.2, 0], ["pk", 110, 1.3, 3.2], ["pk", 460, 0.8, -3], ["pk", 2400, 1.3, 5.5], ["pk", 4100, 3, 2], ["lp", 5100, 1.1, 0], ["lp", 7000, 0.7, 0]] },
  { name: "tight 20", data: "12 in  /  20 W  /  ceramic  /  15 ohm", cone: "#222120", filters: [["hp", 92, 1.0, 0], ["pk", 140, 1.3, 2], ["pk", 550, 1, -3], ["pk", 2000, 1.6, 2.5], ["pk", 3300, 2, 4], ["lp", 5000, 1, 0], ["lp", 7000, 0.7, 0]] },
  { name: "bell 15", data: "12 in  /  15 W  /  alnico  /  15 ohm", cone: "#3a2f26", filters: [["hp", 95, 0.8, 0], ["pk", 190, 1, 1.5], ["pk", 500, 1, -2.5], ["pk", 2600, 1.2, 5], ["pk", 4600, 2.5, 3], ["lp", 6000, 1, 0], ["lp", 8500, 0.7, 0]] },
  { name: "solid 100", data: "12 in  /  100 W  /  ceramic  /  8 ohm", cone: "#1f2022", filters: [["hp", 85, 1.0, 0], ["pk", 130, 1.2, 2], ["pk", 500, 1, -2.5], ["pk", 2800, 1.4, 4], ["pk", 4500, 2.5, 2.5], ["lp", 5500, 1, 0], ["lp", 7500, 0.7, 0]] }
];
const CABS = {
  slant: { name: "4x12 slant", w: 770, h: 755, n: 4, slant: true, open: false, speaker: 0, trim: "#e8e1cc" },
  straight: { name: "4x12 straight", w: 770, h: 755, n: 4, slant: false, open: false, speaker: 1, trim: "#cdb066" },
  oversize: { name: "4x12 oversize", w: 835, h: 765, n: 4, slant: false, open: false, speaker: 2, trim: "#8f949a" },
  combo: { name: "2x12 combo", w: 702, h: 556, n: 2, slant: false, open: true, speaker: 4, trim: "#c9a96a" },
  closed: { name: "2x12 closed", w: 780, h: 520, n: 2, slant: false, open: false, speaker: 2, trim: "#8f949a" }
};
// Head: cabinet, "speaker" choice (0 is matched), microphone.
const PARTNERS = { razor: ["slant", 1, 0], brass: ["straight", 2, 0], crown: ["slant", 1, 0], anvil: ["oversize", 3, 0],
  chime: ["combo", 5, 1], bulwark: ["straight", 3, 0], forge: ["slant", 6, 0], ember: ["closed", 3, 0], apex: ["straight", 4, 0] };
