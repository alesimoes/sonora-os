// Small SVG helpers shared by the head and cabinet mockups.
const NS = "http://www.w3.org/2000/svg";

function el(parent, name, attrs, text) {
  const e = document.createElementNS(NS, name);
  for (const k in attrs) e.setAttribute(k, attrs[k]);
  if (text !== undefined) e.textContent = text;
  if (parent) parent.appendChild(e);
  return e;
}

function label(g, x, y, text, size, fill, extra) {
  return el(g, "text", Object.assign({ x: x, y: y, "text-anchor": "middle",
    "font-size": size, fill: fill }, extra || {}), text);
}

function rect(g, x, y, w, h, fill, extra) {
  return el(g, "rect", Object.assign({ x: x, y: y, width: w, height: h, fill: fill }, extra || {}));
}

function polar(x, y, r, deg) {
  const a = (deg - 90) * Math.PI / 180;
  return [x + r * Math.cos(a), y + r * Math.sin(a)];
}

// A knob at position v (0..1), 270 degrees of travel. style: cap | metal | pointer.
// Drag vertically, or focus and use the arrow keys.
function knob(g, t, x, y, d, v, style, name) {
  const k = el(g, "g", { class: "ctl", tabindex: 0, role: "slider", "aria-label": name,
    "aria-valuemin": 0, "aria-valuemax": 10 });
  const r = d / 2;
  el(k, "circle", { cx: x, cy: y + 1.5, r: r, fill: "#000", opacity: 0.45 });
  el(k, "circle", { cx: x, cy: y, r: r, fill: t["knob"], stroke: t["knob-edge"], "stroke-width": 1.5 });
  const turn = el(k, "g", {});
  if (style === "pointer") {
    el(turn, "path", { d: `M ${x - r * 0.3} ${y + r * 0.55} L ${x - r * 0.12} ${y - r * 1.02} L ${x + r * 0.12} ${y - r * 1.02} L ${x + r * 0.3} ${y + r * 0.55} Z`,
      fill: t["knob"], stroke: t["knob-edge"] });
    el(turn, "line", { x1: x, y1: y - r * 0.95, x2: x, y2: y - r * 0.3, stroke: t["pointer"], "stroke-width": 2 });
  } else {
    el(turn, "circle", { cx: x, cy: y, r: r * 0.6, fill: t["knob-cap"] });
    el(turn, "line", { x1: x, y1: y - r * 0.92, x2: x, y2: y - r * 0.2,
      stroke: style === "metal" ? "#1a1a1a" : t["pointer"], "stroke-width": 2.5 });
  }
  let value = v;
  const set = (n) => {
    value = Math.max(0, Math.min(1, n));
    turn.setAttribute("transform", `rotate(${-135 + 270 * value} ${x} ${y})`);
    k.setAttribute("aria-valuenow", (value * 10).toFixed(1));
  };
  set(value);
  k.addEventListener("pointerdown", (e) => {
    const y0 = e.clientY, v0 = value;
    k.setPointerCapture(e.pointerId);
    k.onpointermove = (m) => set(v0 + (y0 - m.clientY) / 150);
    k.onpointerup = () => { k.onpointermove = null; };
  });
  k.addEventListener("keydown", (e) => {
    if (e.key === "ArrowUp" || e.key === "ArrowRight") set(value + 0.05);
    else if (e.key === "ArrowDown" || e.key === "ArrowLeft") set(value - 0.05);
    else return;
    e.preventDefault();
  });
  return k;
}

// The printed 0..10 ring: ticks, with numbers at 0, 5 and 10.
function scale(g, x, y, r, ink) {
  for (let i = 0; i <= 10; ++i) {
    const a = -135 + 27 * i;
    const p = polar(x, y, r, a), q = polar(x, y, r + 3, a);
    el(g, "line", { x1: p[0], y1: p[1], x2: q[0], y2: q[1], stroke: ink, "stroke-width": 1 });
  }
  [[0, -135], [5, 0], [10, 135]].forEach(([n, a]) => {
    const p = polar(x, y, r + 8, a);
    label(g, p[0], p[1] + 2.5, String(n), 7, ink);
  });
}

// A switch with a 24 x 36 hit box. kind: bat | rocker | button.
function toggle(g, t, x, y, on, kind, name) {
  const s = el(g, "g", { class: "ctl", tabindex: 0, role: "switch", "aria-label": name });
  rect(s, x - 12, y - 18, 24, 36, "transparent");
  let value = on;
  const art = el(s, "g", {});
  const draw = () => {
    art.textContent = "";
    if (kind === "bat") {
      el(art, "circle", { cx: x, cy: y, r: 9, fill: "#b9bcc0", stroke: "#55585c" });
      el(art, "line", { x1: x, y1: y, x2: x, y2: y + (value ? -15 : 15), stroke: "#9b9ea3", "stroke-width": 6, "stroke-linecap": "round" });
    } else if (kind === "rocker") {
      rect(art, x - 10, y - 16, 20, 32, "#0c0c0c", { rx: 2, stroke: "#6c6c6c" });
      rect(art, x - 8, value ? y - 14 : y, 16, 14, value ? "#8e2a22" : "#33302d");
    } else {
      rect(art, x - 9, y - 7, 18, 14, value ? "#8d9096" : "#eceef1", { rx: 1, stroke: "#3a3c40" });
      if (value) rect(art, x - 6, y - 4, 12, 8, "#5d6066");
    }
    s.setAttribute("aria-checked", value ? "true" : "false");
  };
  draw();
  const flip = () => { value = !value; draw(); };
  s.addEventListener("click", flip);
  s.addEventListener("keydown", (e) => { if (e.key === " " || e.key === "Enter") { e.preventDefault(); flip(); } });
  return s;
}

function lamp(g, x, y, r, colour) {
  el(g, "circle", { cx: x, cy: y, r: r + 3, fill: "#9b9da1" });
  el(g, "circle", { cx: x, cy: y, r: r, fill: colour });
  el(g, "circle", { cx: x - r * 0.3, cy: y - r * 0.3, r: r * 0.3, fill: "#fff", opacity: 0.55 });
}

function jack(g, t, x, y) {
  el(g, "circle", { cx: x, cy: y, r: 10, fill: t["jack"], stroke: "#4b4b4b" });
  el(g, "circle", { cx: x, cy: y, r: 4.5, fill: "#0a0a0a" });
}

function dial(g, t, x, y, name, v, o) {
  const ink = t["panel-ink"];
  const d = o.d || 40;
  scale(g, x, y, d / 2 + 3, ink);
  knob(g, t, x, y, d, v, o.style || "cap", o.aria || name);
  label(g, x, y + (o.drop || d / 2 + 18), name, o.size || 10, ink, { "font-weight": 700 });
}

function header(g, t, x, y, w, text) {
  el(g, "line", { x1: x - w / 2, y1: y + 4, x2: x + w / 2, y2: y + 4, stroke: t["panel-line"] });
  label(g, x, y, text, 10, t["panel-ink"], { "font-weight": 700, "letter-spacing": 1 });
}

// A knob with only its name under it, for panels with two rows.
function small(g, t, x, y, name, v, aria, d) {
  knob(g, t, x, y, d || 30, v, "cap", aria);
  label(g, x, y + (d || 30) / 2 + 12, name, 9, t["panel-ink"], { "font-weight": 700 });
}
