// The head as a picture (cabinet shell, front, panel) and the strips under it
// that carry the controls no real head has. 900 px wide.

// Names live here only. The last four are placeholders.
const HEADS = {
  razor: { name: "Razor", sub: "High-gain 120", panel: [172, 100], strip: ["gate", "tight", "sag"] },
  brass: { name: "Brass", sub: "Cascade 100", panel: [170, 100], strip: ["gate", "tight", "sag", "depth", "bright"] },
  crown: { name: "Crown", sub: "Master 100", panel: [170, 100], strip: ["gate", "tight", "sag", "depth", "bright"] },
  anvil: { name: "Anvil", sub: "Dual Channel 100", panel: [164, 108], strip: ["gate", "tight", "sag", "depth", "bright"] },
  chime: { name: "Chime", sub: "Top Boost 30", panel: [66, 108], strip: ["gate", "tight", "sag", "bright"] },
  spike: { name: "Spike", sub: "Ultra lead 100", panel: [164, 108], strip: ["gate", "tight", "sag", "bright"] },
  anchor: { name: "Anchor", sub: "Two channel 100", panel: [164, 110], strip: ["gate", "tight", "sag"] },
  ember: { name: "Ember", sub: "Compact 15", panel: [164, 122], box: [180, 80, 540, 218], strip: ["gate", "tight", "sag", "depth", "bright"] },
  vector: { name: "Vector", sub: "Three channel 100", panel: [164, 110], strip: ["gate", "tight", "sag", "bright"] }
};

function defs(svg, t) {
  const d = el(svg, "defs", {});
  const grain = el(d, "pattern", { id: "grain", width: 6, height: 6, patternUnits: "userSpaceOnUse" });
  rect(grain, 0, 0, 6, 6, t["tolex"]);
  el(grain, "circle", { cx: 1.5, cy: 1.5, r: 0.9, fill: t["tolex-grain"] });
  el(grain, "circle", { cx: 4.5, cy: 4.2, r: 0.7, fill: t["tolex-grain"] });
  const mesh = el(d, "pattern", { id: "mesh", width: 8, height: 8, patternUnits: "userSpaceOnUse" });
  rect(mesh, 0, 0, 8, 8, "#0c0c0d");
  el(mesh, "circle", { cx: 2, cy: 2, r: 1.7, fill: t["mesh"] });
  el(mesh, "circle", { cx: 6, cy: 6, r: 1.7, fill: t["mesh"] });
  // Expanded metal: open lozenges.
  const lattice = el(d, "pattern", { id: "lattice", width: 26, height: 18, patternUnits: "userSpaceOnUse" });
  rect(lattice, 0, 0, 26, 18, t["front"]);
  el(lattice, "path", { d: "M0 9 L13 0 L26 9 L13 18 Z", fill: "none", stroke: t["mesh"], "stroke-width": 3 });
  const weave = el(d, "pattern", { id: "weave", width: 10, height: 10, patternUnits: "userSpaceOnUse" });
  rect(weave, 0, 0, 10, 10, t["mesh"]);
  el(weave, "path", { d: "M0 2.5H5 M5 7.5H10 M7.5 0V5 M2.5 5V10", stroke: "#1a100b", "stroke-width": 2 });
  // Tread plate: short raised bars turned alternately, our own spacing.
  const tread = el(d, "pattern", { id: "tread", width: 36, height: 36, patternUnits: "userSpaceOnUse" });
  rect(tread, 0, 0, 36, 36, t["front"]);
  [[9, 9, 45], [27, 9, -45], [9, 27, -45], [27, 27, 45]].forEach(([x, y, a]) => {
    rect(tread, x - 8, y - 2, 16, 4, t["mesh"], { rx: 2, transform: `rotate(${a} ${x} ${y})` });
  });
}

// The maker's place on the front carries our name, in a plain face.
function plate(g, t, x, y, head) {
  rect(g, x - 120, y - 30, 240, 56, "#101010", { rx: 4, stroke: t["trim"], "stroke-width": 1.5 });
  label(g, x, y - 4, "AS " + head.name, 24, "#ece9e2", { "font-weight": 700, "letter-spacing": 2 });
  label(g, x, y + 16, head.sub.toUpperCase(), 9, "#a9a69e", { "letter-spacing": 3 });
}

function shell(g, t, theme, box) {
  const [x, y, w, h] = box, mid = x + w / 2;
  rect(g, mid - 90, y - 18, 180, 20, "none", { stroke: "#0b0b0b", "stroke-width": 10, rx: 9 });
  rect(g, mid - 104, y - 6, 30, 10, "#a98d4c"); rect(g, mid + 74, y - 6, 30, 10, "#a98d4c");
  rect(g, x, y, w, h, "url(#grain)", { rx: 12, stroke: "#000", "stroke-width": 2 });
  if (theme !== "modern") {
    [[x + 2, y + 2], [x + w - 30, y + 2], [x + 2, y + h - 30], [x + w - 30, y + h - 30]].forEach(([a, b]) =>
      rect(g, a, b, 28, 28, "#0b0b0b", { rx: 8, stroke: "#6b6e73" }));
  }
  [x + 52, x + w - 82].forEach((a) => rect(g, a, y + h, 30, 8, "#0b0b0b", { rx: 3 }));
}

function grille(g, t, fill, stroke) {
  rect(g, 34, 36, 832, 122, fill, { stroke: stroke, "stroke-width": 3, rx: 6 });
}

const FRONTS = {
  razor(g, t, h) { grille(g, t, "url(#mesh)", t["trim"]); plate(g, t, 450, 100, h); },
  brass(g, t, h) {
    rect(g, 30, 34, 840, 250, "none", { stroke: t["trim"], "stroke-width": 2, rx: 4 });
    el(g, "line", { x1: 30, y1: 134, x2: 870, y2: 134, stroke: t["trim"], "stroke-width": 2 });
    plate(g, t, 450, 88, h);
  },
  crown(g, t, h) { grille(g, t, "url(#mesh)", t["piping"]); plate(g, t, 450, 100, h); },
  anvil(g, t) {
    rect(g, 34, 36, 832, 120, "url(#tread)", { stroke: t["trim"], "stroke-width": 3 });
    [[46, 48], [854, 48], [46, 144], [854, 144]].forEach(([x, y]) => el(g, "circle", { cx: x, cy: y, r: 4, fill: "#d7dade", stroke: "#4a4d52" }));
  },
  chime(g, t, h) {
    rect(g, 34, 182, 832, 102, "url(#weave)", { stroke: t["piping"], "stroke-width": 2 });
    rect(g, 34, 176, 832, 5, t["trim"]);
    rect(g, 34, 34, 832, 26, "#171616");
    label(g, 450, 52, "AS " + h.name + "  /  " + h.sub.toUpperCase(), 14, "#ece9e2", { "letter-spacing": 3, "font-weight": 700 });
  },
  spike(g, t, h) { grille(g, t, "url(#mesh)", t["trim"]); plate(g, t, 450, 100, h); },
  anchor(g, t, h) { grille(g, t, "url(#lattice)", t["trim"]); plate(g, t, 450, 98, h); },
  ember(g, t, h) {
    rect(g, 196, 94, 508, 68, "none", { stroke: t["trim"], "stroke-width": 2 });
    label(g, 450, 132, "AS " + h.name, 30, t["legend"], { "font-weight": 700, "letter-spacing": 2 });
    label(g, 450, 152, h.sub.toUpperCase(), 10, t["legend-dim"], { "letter-spacing": 3 });
  },
  vector(g, t, h) { grille(g, t, "url(#mesh)", t["trim"]); plate(g, t, 450, 100, h); }
};

const STRIP = {
  input: ["INPUT", "0.0 dB", 0.5], output: ["OUTPUT", "0.0 dB", 0.67], mix: ["MIX", "100 %", 1],
  gate: ["GATE", "-80 dB", 0], tight: ["TIGHT", "20 Hz", 0], sag: ["SAG", "30 %", 0.3],
  depth: ["DEPTH", "5.0", 0.5], bright: ["BRIGHT", "off", false], normalise: ["NORMALISE", "on", true]
};

function choice(g, t, x, y, w, caption, value) {
  label(g, x + w / 2, y + 13, caption, 9, "#a9a69e");
  const c = el(g, "g", { class: "ctl", tabindex: 0, role: "listbox", "aria-label": caption });
  rect(c, x, y + 22, w, 26, "#141519", { rx: 4, stroke: "#4a4d55" });
  label(c, x + 10, y + 39, value, 11, t["strip-ink"], { "text-anchor": "start" });
  el(c, "path", { d: `M ${x + w - 17} ${y + 33} l 5 5 l 5 -5`, stroke: t["strip-accent"], fill: "none", "stroke-width": 1.5 });
}

function studioStrip(g, t, y, head) {
  rect(g, 18, y, 864, 74, t["strip"], { rx: 6 });
  choice(g, t, 30, y + 4, 132, "VOICE", head.name);
  const ids = ["input"].concat(head.strip, ["mix", "output", "normalise"]);
  const pitch = 690 / ids.length;
  ids.forEach((id, i) => {
    const x = 180 + pitch * (i + 0.5);
    const [name, value, v] = STRIP[id];
    label(g, x, y + 13, name, 9, "#a9a69e");
    if (typeof v === "boolean") toggle(g, t, x, y + 38, v, "button", name);
    else knob(g, t, x, y + 36, 30, v, "cap", name);
    label(g, x, y + 66, value, 10, t["strip-ink"]);
  });
}

function rearStrip(g, t, y) {
  rect(g, 18, y, 864, 56, "#17181b", { rx: 6, stroke: "#3c3f45" });
  label(g, 72, y + 32, "REAR PANEL", 10, "#a9a69e", { "font-weight": 700 });
  const sw = (x, caption, off, on, value) => {
    label(g, x, y + 13, caption, 9, "#a9a69e");
    label(g, x - 22, y + 39, off, 10, t["strip-ink"], { "text-anchor": "end" });
    toggle(g, t, x, y + 35, value, "button", caption);
    label(g, x + 22, y + 39, on, 10, t["strip-ink"], { "text-anchor": "start" });
  };
  sw(250, "RECTIFIER", "Silicon", "Tube", false);
  sw(450, "POWER TUBES", "6L6", "EL34", false);
  sw(660, "MODE", "Vintage", "Modern", true);
}

// Returns the drawn height.
function drawHead(svg, id, theme) {
  const t = tokens(id, theme), head = HEADS[id];
  svg.textContent = "";
  defs(svg, t);
  const g = el(svg, "g", {});
  shell(g, t, theme, head.box || [18, 20, 864, 278]);
  FRONTS[id](g, t, head);
  const [py, ph] = head.panel;
  if (id !== "ember") rect(g, 34, py, 832, ph, t["panel"], { stroke: t["panel-line"], "stroke-width": 1.5 });
  PANELS[id](g, t);
  let y = 314;
  if (id === "anvil") { rearStrip(g, t, y); y += 62; }
  studioStrip(g, t, y, head);
  let height = y + 80;
  if (id === "crown") {
    label(g, 30, height + 10, "Circuit:  First (sessions from before this version)  |  Revised", 11, "#d7d9de", { "text-anchor": "start" });
    height += 18;
  }
  svg.setAttribute("viewBox", `0 0 900 ${height}`);
  svg.setAttribute("height", height);
  return height;
}
