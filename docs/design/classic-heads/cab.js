// The AS Cab view: cabinet drawing with the grille lifted, microphone on one
// speaker, speaker plate and the response of what is heard. 900 x 560.
const MIC_NAMES = ["dynamic", "ribbon", "large dynamic", "condenser"];
const POS_NAMES = ["cap", "cap edge", "cone", "mid cone", "surround"];
const POS_RADIUS = [0, 0.28, 0.65, 0.45, 0.92];   // of the speaker's radius
const ORDER = [0, 1, 3, 2, 4];                     // centre outwards
const cabState = { cab: "slant", mic: 0, position: 1, distance: 2.5, speaker: 0, lowCut: 20, highCut: 20000, grille: false };

const MM = 0.47;          // px per mm
const CAB_CX = 222, CAB_TOP = 62;

function playing(box) { return SPEAKERS[cabState.speaker ? cabState.speaker - 1 : box.speaker]; }

function speaker(g, x, y, r, box) {
  el(g, "circle", { cx: x, cy: y, r: r, fill: "#6d7075", stroke: "#2a2b2e", "stroke-width": 1.5 });
  for (let i = 0; i < 4; ++i) {
    const p = polar(x, y, r * 0.95, 45 + 90 * i);
    el(g, "circle", { cx: p[0], cy: p[1], r: 2.5, fill: "#1a1a1a" });
  }
  el(g, "circle", { cx: x, cy: y, r: r * 0.89, fill: "#18171a" });
  el(g, "circle", { cx: x, cy: y, r: r * 0.82, fill: playing(box).cone });
  [0.72, 0.6, 0.5].forEach((k) => el(g, "circle", { cx: x, cy: y, r: r * k, fill: "none", stroke: "#ffffff", opacity: 0.07 }));
  el(g, "circle", { cx: x, cy: y, r: r * 0.29, fill: "#141316", stroke: "#4a474d" });
  el(g, "circle", { cx: x - r * 0.09, cy: y - r * 0.09, r: r * 0.08, fill: "#ffffff", opacity: 0.12 });
}

function speakerCentres(box, h) {
  const d = 305 * MM, mid = CAB_TOP + h / 2;
  if (box.n === 1) return [[CAB_CX, mid]];
  if (box.n === 2) return [[CAB_CX - d * 0.53, mid + 8], [CAB_CX + d * 0.53, mid + 8]];
  const o = d * 0.54;
  return [[CAB_CX - o, mid - o], [CAB_CX + o, mid - o], [CAB_CX - o, mid + o], [CAB_CX + o, mid + o]];
}

function drawBox(g, box) {
  const w = box.w * MM, h = box.h * MM, x = CAB_CX - w / 2, y = CAB_TOP;
  rect(g, x, y, w, h, "url(#cabgrain)", { rx: 10, stroke: "#000", "stroke-width": 2 });
  rect(g, x + 12, y + 12, w - 24, h - 24, "#0e0d0c", { stroke: box.trim, "stroke-width": 2.5, rx: 4 });
  if (box.slant) el(g, "line", { x1: x + 14, y1: y + h * 0.5, x2: x + w - 14, y2: y + h * 0.5, stroke: "#4d4a46", "stroke-width": 2 });
  const r = 305 * MM / 2;
  speakerCentres(box, h).forEach(([cx, cy]) => speaker(g, cx, cy, r - 1, box));
  if (cabState.grille) rect(g, x + 14, y + 14, w - 28, h - 28, "url(#cloth)", { opacity: 0.86 });
  [[x, y], [x + w - 22, y], [x, y + h - 22], [x + w - 22, y + h - 22]].forEach(([a, b]) => rect(g, a, b, 22, 22, "#0a0a0a", { rx: 7, stroke: "#444" }));
  [x + 30, x + w - 60].forEach((a) => rect(g, a, y + h, 30, 7, "#0a0a0a", { rx: 3 }));
}

// The microphone seen from the front, over the first speaker.
function drawMic(g, x, y, mic) {
  const body = el(g, "g", {});
  el(body, "line", { x1: x, y1: y, x2: x - 46, y2: y + 62, stroke: "#c9ccd1", "stroke-width": 3 });
  if (mic === 0) {
    el(body, "circle", { cx: x, cy: y, r: 12, fill: "#3b3d42", stroke: "#c9ccd1", "stroke-width": 2 });
    el(body, "circle", { cx: x, cy: y, r: 6, fill: "#7b7e85" });
  } else if (mic === 1) {
    rect(body, x - 9, y - 22, 18, 40, "#8c8f96", { rx: 8, stroke: "#e2e4e8", "stroke-width": 1.5 });
    [-12, -4, 4].forEach((d) => el(body, "line", { x1: x - 7, y1: y + d, x2: x + 7, y2: y + d, stroke: "#3b3d42" }));
  } else if (mic === 2) {
    rect(body, x - 13, y - 17, 26, 32, "#2f3136", { rx: 6, stroke: "#c9ccd1", "stroke-width": 1.5 });
    rect(body, x - 9, y - 13, 18, 14, "#80838a");
  } else {
    el(body, "circle", { cx: x, cy: y - 6, r: 16, fill: "#9a9da4", stroke: "#e2e4e8", "stroke-width": 2 });
    rect(body, x - 11, y + 8, 22, 22, "#63666d");
  }
}

function buttons(g, x, y, w, names, order, current, set, caption) {
  label(g, x, y - 7, caption, 10, "#a9a69e", { "text-anchor": "start" });
  order.forEach((i, at) => {
    const b = el(g, "g", { class: "ctl", tabindex: 0, role: "radio", "aria-checked": i === current, "aria-label": names[i] });
    const bx = x + at * (w + 4);
    rect(b, bx, y, w, 28, i === current ? "#2f6fa8" : "#202226", { rx: 4, stroke: "#4a4d55" });
    label(b, bx + w / 2, y + 18, names[i], 11, "#eef0f4");
    b.addEventListener("click", () => set(i));
    b.addEventListener("keydown", (e) => { if (e.key === " " || e.key === "Enter") { e.preventDefault(); set(i); } });
  });
}

function slider(g, x, y, w, v, caption, text, set) {
  label(g, x, y - 9, caption, 10, "#a9a69e", { "text-anchor": "start" });
  label(g, x + w, y - 9, text, 10, "#eef0f4", { "text-anchor": "end" });
  const s = el(g, "g", { class: "ctl", tabindex: 0, role: "slider", "aria-label": caption, "data-id": caption });
  rect(s, x - 6, y - 4, w + 12, 24, "transparent");
  rect(s, x, y + 6, w, 4, "#44474f", { rx: 2 });
  el(s, "circle", { cx: x + v * w, cy: y + 8, r: 8, fill: "#d7d9de", stroke: "#1c1d21" });
  const svg = document.getElementById("cab");
  const from = (e) => {
    const b = svg.getBoundingClientRect();
    set(Math.max(0, Math.min(1, ((e.clientX - b.left) * 900 / b.width - x) / w)));
  };
  s.addEventListener("pointerdown", (e) => {
    from(e);
    const move = (m) => from(m);
    addEventListener("pointermove", move);
    addEventListener("pointerup", () => removeEventListener("pointermove", move), { once: true });
  });
  s.addEventListener("keydown", (e) => {
    if (e.key === "ArrowRight" || e.key === "ArrowUp") set(Math.min(1, v + 1 / 30));
    else if (e.key === "ArrowLeft" || e.key === "ArrowDown") set(Math.max(0, v - 1 / 30));
    else return;
    e.preventDefault();
  });
}

function drawGraph(g, box) {
  const x = 472, y = 112, w = 408, h = 226, top = 12, bottom = -36;
  const fx = (f) => x + w * Math.log10(f / 20) / 3;
  const dy = (d) => y + h * (top - d) / (top - bottom);
  rect(g, x, y, w, h, "#0f1114", { stroke: "#3c3f45" });
  [12, 0, -12, -24, -36].forEach((d) => {
    el(g, "line", { x1: x, y1: dy(d), x2: x + w, y2: dy(d), stroke: d === 0 ? "#565a63" : "#2a2d33" });
    label(g, x - 6, dy(d) + 3.5, (d > 0 ? "+" : "") + d, 9, "#a9a69e", { "text-anchor": "end" });
  });
  [[20, "20"], [100, "100"], [500, "500"], [1000, "1k"], [5000, "5k"], [20000, "20k"]].forEach(([f, s]) => {
    el(g, "line", { x1: fx(f), y1: y, x2: fx(f), y2: y + h, stroke: "#2a2d33" });
    label(g, fx(f), y + h + 14, s, 9, "#a9a69e");
  });
  const curve = cabinetCurve(playing(box), cabState);
  let d = "";
  for (let i = 0; i <= 204; ++i) {
    const f = 20 * Math.pow(1000, i / 204);
    d += (i ? " L " : "M ") + fx(f).toFixed(1) + " " + Math.min(y + h, Math.max(y, dy(curve(f)))).toFixed(1);
  }
  el(g, "path", { d: d, fill: "none", stroke: "#e8a13a", "stroke-width": 2 });
  label(g, x + w - 8, y + 16, "model response, dB", 9, "#a9a69e", { "text-anchor": "end" });
}

// Side view: how far the microphone stands from the grille.
function drawSide(g) {
  const y = 508;
  label(g, 24, y - 40, "SIDE VIEW", 10, "#a9a69e", { "text-anchor": "start" });
  rect(g, 24, y - 30, 16, 60, "#2b2a28", { stroke: "#6d7075" });
  el(g, "path", { d: `M 40 ${y - 24} L 58 ${y - 8} L 58 ${y + 8} L 40 ${y + 24} Z`, fill: "#55585e" });
  const mx = 70 + cabState.distance * 2.4;
  rect(g, mx, y - 6, 34, 12, "#c9ccd1", { rx: 5 });
  slider(g, 190, 500, 232, cabState.distance / 30, "DISTANCE", cabState.distance.toFixed(1) + " cm",
    (v) => { cabState.distance = Math.round(v * 60) / 2; drawCab(); });
}

function drawMicOverSpeaker(g, svg, box) {
  const [sx, sy] = speakerCentres(box, box.h * MM)[0];
  const r = 305 * MM / 2, u = Math.SQRT1_2;
  // Snap points along one radius, centre outwards.
  ORDER.forEach((i) => el(g, "circle", { cx: sx + r * POS_RADIUS[i] * u, cy: sy + r * POS_RADIUS[i] * u,
    r: 3, fill: i === cabState.position ? "#e8a13a" : "#ffffff", opacity: 0.8 }));
  const mx = sx + r * POS_RADIUS[cabState.position] * u, my = sy + r * POS_RADIUS[cabState.position] * u;
  drawMic(g, mx, my, cabState.mic);
  const grab = el(g, "circle", { cx: mx, cy: my, r: 18, fill: "transparent", class: "ctl", "aria-label": "Microphone position" });
  grab.addEventListener("pointerdown", () => {
    const move = (e) => {
      const b = svg.getBoundingClientRect();
      const px = (e.clientX - b.left) * 900 / b.width, py = (e.clientY - b.top) * 560 / b.height;
      const q = Math.hypot(px - sx, py - sy) / r;
      const best = ORDER.reduce((a, i) => Math.abs(POS_RADIUS[i] - q) < Math.abs(POS_RADIUS[a] - q) ? i : a, 0);
      if (best !== cabState.position) { cabState.position = best; drawCab(); }
    };
    addEventListener("pointermove", move);
    addEventListener("pointerup", () => removeEventListener("pointermove", move), { once: true });
  });
}

function cabDefs(svg, box) {
  const d = el(svg, "defs", {});
  const grain = el(d, "pattern", { id: "cabgrain", width: 6, height: 6, patternUnits: "userSpaceOnUse" });
  rect(grain, 0, 0, 6, 6, "#1b1a19");
  el(grain, "circle", { cx: 2, cy: 2, r: 0.9, fill: "#2e2d2a" });
  const cloth = el(d, "pattern", { id: "cloth", width: 5, height: 5, patternUnits: "userSpaceOnUse" });
  rect(cloth, 0, 0, 5, 5, "#1d1b19");
  el(cloth, "path", { d: "M0 1H5 M1 0V5", stroke: "#000", opacity: 0.45 });
}

function drawCab() {
  const svg = document.getElementById("cab"), box = CABS[cabState.cab];
  const focused = document.activeElement && document.activeElement.getAttribute("data-id");
  svg.textContent = "";
  cabDefs(svg, box);
  const g = el(svg, "g", {});
  rect(g, 0, 0, 900, 560, "#16171a", { rx: 8 });

  label(g, 24, 28, "AS Cab   " + box.name, 16, "#eef0f4", { "text-anchor": "start", "font-weight": 700 });
  label(g, 24, 46, (box.open ? "open back" : "closed back") + "  /  " + (box.slant ? "angled" : "straight") + "  /  " +
    box.n + (box.n === 1 ? " speaker" : " speakers"), 11, "#a9a69e", { "text-anchor": "start" });
  const lift = el(g, "g", { class: "ctl", tabindex: 0, role: "switch", "aria-checked": cabState.grille, "aria-label": "Show grille" });
  rect(lift, 330, 22, 92, 26, "#202226", { rx: 4, stroke: "#4a4d55" });
  label(lift, 376, 39, cabState.grille ? "Grille on" : "Grille off", 11, "#eef0f4");
  lift.addEventListener("click", () => { cabState.grille = !cabState.grille; drawCab(); });
  drawBox(g, box);
  drawMicOverSpeaker(g, svg, box);
  drawSide(g);

  // Speaker plate.
  rect(g, 446, 14, 434, 68, "#c9ccd1", { rx: 4 });
  label(g, 462, 42, playing(box).name, 20, "#141518", { "text-anchor": "start", "font-weight": 700 });
  label(g, 864, 40, box.n + " x", 14, "#141518", { "text-anchor": "end", "font-weight": 700 });
  label(g, 462, 66, playing(box).data, 12, "#2b2d32", { "text-anchor": "start" });
  const pick = el(g, "g", { class: "ctl", tabindex: 0, role: "button", "aria-label": "Speaker" });
  rect(pick, 724, 48, 146, 26, "#202226", { rx: 4 });
  label(pick, 797, 65, cabState.speaker ? "speaker: " + playing(box).name : "speaker: matched", 11, "#eef0f4");
  const next = () => { cabState.speaker = (cabState.speaker + 1) % (SPEAKERS.length + 1); drawCab(); };
  pick.addEventListener("click", next);
  pick.addEventListener("keydown", (e) => { if (e.key === " " || e.key === "Enter") { e.preventDefault(); next(); } });
  drawGraph(g, box);

  buttons(g, 446, 376, 105, MIC_NAMES, [0, 1, 2, 3], cabState.mic, (i) => { cabState.mic = i; drawCab(); }, "MICROPHONE");
  buttons(g, 446, 434, 83.6, POS_NAMES, ORDER, cabState.position, (i) => { cabState.position = i; drawCab(); }, "POSITION");
  const log = (v, lo, hi) => lo * Math.pow(hi / lo, v), unlog = (f, lo, hi) => Math.log(f / lo) / Math.log(hi / lo);
  slider(g, 446, 500, 204, unlog(cabState.lowCut, 20, 500), "LOW CUT", Math.round(cabState.lowCut) + " Hz",
    (v) => { cabState.lowCut = log(v, 20, 500); drawCab(); });
  slider(g, 674, 500, 204, unlog(cabState.highCut, 2000, 20000), "HIGH CUT", Math.round(cabState.highCut) + " Hz",
    (v) => { cabState.highCut = log(v, 2000, 20000); drawCab(); });
  label(g, 446, 544, "OUTPUT 0.0 dB     MIX 100 %     TRIM off     NORMALISE off     (existing controls)",
    10, "#a9a69e", { "text-anchor": "start" });
  if (focused) { const f = svg.querySelector(`[data-id="${focused}"]`); if (f) f.focus(); }
}
