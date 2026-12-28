// The cabinets. w and h are mm (front); sources and doubts are in cabinets.md.
// Names of the last two are placeholders.
const CABS = {
  slant: { name: "4x12 Slant", w: 770, h: 755, n: 4, slant: true, open: false, speaker: "Broad 75",
    data: "12 in  /  75 W  /  ceramic  /  16 ohm each", trim: "#e8e1cc", cone: "#2b2826",
    filters: [["hp", 85, 1.1, 0], ["pk", 120, 1.3, 2.5], ["pk", 480, 0.9, -4.5], ["pk", 2900, 1.5, 4], ["pk", 4300, 3, 2], ["lp", 5200, 1, 0], ["lp", 7200, 0.7, 0]] },
  warm: { name: "4x12 Warm", w: 770, h: 755, n: 4, slant: false, open: false, speaker: "Warm 25",
    data: "12 in  /  25 W  /  ceramic  /  16 ohm each", trim: "#cdb066", cone: "#352c24",
    filters: [["hp", 75, 1.1, 0], ["pk", 125, 1.4, 2.5], ["pk", 420, 0.9, -2], ["pk", 2200, 1.4, 5], ["pk", 3600, 3, 1.5], ["lp", 5000, 1, 0], ["lp", 6500, 0.7, 0]] },
  bigbox: { name: "4x12 Big Box", w: 835, h: 765, n: 4, slant: false, open: false, speaker: "Forward 60",
    data: "12 in  /  60 W  /  ceramic  /  16 ohm each", trim: "#8f949a", cone: "#242426",
    filters: [["hp", 70, 1.25, 0], ["pk", 105, 1.3, 3.5], ["pk", 450, 0.8, -3], ["pk", 2400, 1.3, 5.5], ["pk", 4200, 3, 2], ["lp", 5100, 1.1, 0], ["lp", 7000, 0.7, 0]] },
  tight: { name: "4x12 Tight", w: 760, h: 760, n: 4, slant: false, open: false, speaker: "Tight 20",
    data: "12 in  /  20 W  /  16 ohm each", trim: "#6d6f74", cone: "#222120",
    filters: [["hp", 92, 1.0, 0], ["pk", 140, 1.3, 2], ["pk", 550, 1, -3], ["pk", 2000, 1.6, 2.5], ["pk", 3300, 2, 4], ["lp", 5000, 1, 0], ["lp", 7000, 0.7, 0]] },
  bell: { name: "2x12 Bell", w: 700, h: 560, n: 2, slant: false, open: true, speaker: "Bell 15",
    data: "12 in  /  15 W  /  alnico  /  16 ohm each", trim: "#c9a96a", cone: "#3a2f26",
    filters: [["hp", 95, 0.8, 0], ["pk", 190, 1, 1.5], ["pk", 500, 1, -2.5], ["pk", 2600, 1.2, 5], ["pk", 4600, 2.5, 3], ["lp", 6000, 1, 0], ["lp", 8500, 0.7, 0]] },
  thick: { name: "4x12 Thick", w: 740, h: 760, n: 4, slant: false, open: false, speaker: "Focus 60",
    data: "12 in  /  60 W  /  ceramic  /  16 ohm each", trim: "#141312", cone: "#2a2521", tolex: "#c4661f", grille: "#b59a70",
    filters: [["hp", 75, 1.15, 0], ["pk", 130, 1.2, 3], ["pk", 520, 0.9, -2], ["pk", 2300, 1.4, 5.5], ["pk", 4000, 3, 2], ["lp", 5000, 1, 0], ["lp", 6800, 0.7, 0]] },
  block: { name: "1x12 Block", w: 540, h: 460, n: 1, slant: false, open: false, speaker: "Focus 60",
    data: "12 in  /  60 W  /  ceramic  /  16 ohm", trim: "#141312", cone: "#2a2521", tolex: "#c4661f", grille: "#b59a70",
    filters: [["hp", 100, 1.1, 0], ["pk", 180, 1.1, 2], ["pk", 550, 1, -2.5], ["pk", 2300, 1.4, 5], ["pk", 4000, 3, 2], ["lp", 5200, 1, 0], ["lp", 7000, 0.7, 0]] }
};
const HEAD_CAB = { razor: "slant", brass: "warm", crown: "slant", anvil: "bigbox", chime: "bell",
  spike: "bigbox", anchor: "slant", ember: "block", vector: "tight" };
