// The four heads added when the five-head limit was lifted. Their names are
// placeholders until the architect's plan names them.

// A pull switch of the real unit, drawn as a small latching button under its knob.
function pull(g, t, x, on, name, aria) {
  toggle(g, t, x, 257, on, "button", aria);
  label(g, x, 272, name, 8, t["panel-ink"]);
}

Object.assign(PANELS, {
  // Two gain/volume pairs, one equaliser, presence and depth.
  spike(g, t) {
    const ink = t["panel-ink"], y = 221, o = { style: "metal", drop: 40 };
    toggle(g, t, 64, 221, true, "rocker", "Power (bypass)");
    label(g, 64, 259, "POWER", 8, ink);
    toggle(g, t, 108, 221, true, "rocker", "Standby (decorative)");
    label(g, 108, 259, "STANDBY", 8, ink);
    header(g, t, 612, 178, 120, "RHYTHM");
    header(g, t, 732, 178, 108, "LEAD");
    dial(g, t, 170, y, "DEPTH", 0.55, o);
    dial(g, t, 234, y, "PRESENCE", 0.5, { style: "metal", drop: 40, size: 9 });
    header(g, t, 378, 178, 160, "EQUALISER");
    dial(g, t, 314, y, "BASS", 0.55, o);
    dial(g, t, 378, y, "MIDDLE", 0.45, o);
    dial(g, t, 442, y, "TREBLE", 0.55, o);
    label(g, 513, 192, "CHANNEL", 8, ink);
    toggle(g, t, 513, 221, true, "bat", "Channel");
    lamp(g, 513, 254, 4, t["lamp"]);
    dial(g, t, 582, y, "GAIN", 0.35, { style: "metal", drop: 40, aria: "Rhythm gain" });
    dial(g, t, 642, y, "VOLUME", 0.5, { style: "metal", drop: 40, aria: "Rhythm volume" });
    dial(g, t, 708, y, "GAIN", 0.7, { style: "metal", drop: 40, aria: "Lead gain" });
    dial(g, t, 768, y, "VOLUME", 0.4, { style: "metal", drop: 40, aria: "Lead volume" });
    jack(g, t, 832, 221);
    label(g, 832, 259, "INPUT", 8, ink);
  },

  // Rockers left, presence and foundation, rhythm block, lead block, inputs right.
  anchor(g, t) {
    const ink = t["panel-ink"], y = 214;
    toggle(g, t, 56, 219, true, "rocker", "Power (bypass)");
    label(g, 56, 259, "POWER", 8, ink);
    toggle(g, t, 94, 219, true, "rocker", "Standby (decorative)");
    label(g, 94, 259, "STANDBY", 8, ink);
    label(g, 152, 216, "AS Anchor", 13, ink, { "font-weight": 700, "font-style": "italic" });
    label(g, 152, 232, "TWO CHANNEL", 7, ink, { "letter-spacing": 1 });
    const o = { d: 32, drop: 31, size: 9 };
    dial(g, t, 222, y, "PRESENCE", 0.5, o);
    dial(g, t, 284, y, "FOUNDATION", 0.5, { d: 32, drop: 31, size: 8, aria: "Foundation (resonance)" });
    header(g, t, 414, 178, 186, "CLEAN / RHYTHM");
    [["BASS", 0.5], ["MIDDLE", 0.55], ["TREBLE", 0.6], ["GAIN 2", 0.35]].forEach(([n, v], i) =>
      dial(g, t, 342 + i * 48, y, n, v, { d: 28, drop: 31, size: 8, aria: "Rhythm " + n }));
    header(g, t, 644, 178, 236, "LEAD / CRUNCH");
    [["MASTER", 0.4], ["TREBLE", 0.55], ["MIDDLE", 0.45], ["BASS", 0.6], ["GAIN 1", 0.7]].forEach(([n, v], i) =>
      dial(g, t, 548 + i * 48, y, n, v, { d: 28, drop: 31, size: 8, aria: "Lead " + n }));
    pull(g, t, 390, false, "NOTCH", "Notch");
    pull(g, t, 438, false, "BRIGHT", "Bright");
    pull(g, t, 548, false, "BOOST", "Boost");
    pull(g, t, 740, true, "SELECT", "Channel select");
    jack(g, t, 800, 221); jack(g, t, 840, 221);
    label(g, 800, 248, "LOW", 8, ink); label(g, 840, 248, "HIGH", 8, ink);
    label(g, 820, 198, "INPUTS", 8, ink);
  },

  // Three knobs, two toggles, a lamp and one input, on a compact head.
  ember(g, t) {
    const ink = t["panel-ink"], y = 244;
    rect(g, 196, 170, 508, 30, t["mesh"], { stroke: ink, "stroke-width": 3 });
    [["POWER", 246], ["OUTPUT", 308], ["VOLUME", 436], ["TONE", 516], ["GAIN", 596], ["GUITAR", 666]].forEach(([n, x]) =>
      label(g, x, 189, n, 10, ink, { "font-weight": 700 }));
    toggle(g, t, 246, y, true, "bat", "Power (bypass)");
    label(g, 246, 220, "OFF", 8, ink); label(g, 246, 273, "ON", 8, ink);
    toggle(g, t, 308, y, true, "bat", "Output power");
    label(g, 308, 220, "15 W", 8, ink); label(g, 308, 273, "7 W", 8, ink);
    lamp(g, 362, y, 9, t["lamp-amber"]);
    knob(g, t, 436, y, 46, 0.5, "pointer", "Volume");
    knob(g, t, 516, y, 38, 0.55, "pointer", "Tone");
    knob(g, t, 596, y, 46, 0.65, "pointer", "Gain");
    jack(g, t, 666, y);
    label(g, 666, 273, "INPUT", 8, ink);
  },

  // Upper row: channels 1 and 2 with their shared tone. Lower row: channel 3 and the power section.
  vector(g, t) {
    const ink = t["panel-ink"];
    jack(g, t, 58, 221);
    label(g, 58, 248, "INPUT", 8, ink);
    label(g, 116, 180, "CHANNEL", 8, ink);
    [["1", t["lamp-green"], 196], ["2", t["lamp-blue"], 221], ["3", t["lamp"], 246]].forEach(([n, c, y]) => {
      const b = el(g, "g", { class: "ctl", tabindex: 0, role: "radio", "aria-label": "Channel " + n, "aria-checked": n === "3" });
      rect(b, 98, y - 12, 36, 24, n === "3" ? "#8d9096" : "#eceef1", { rx: 3, stroke: "#3a3c40" });
      label(b, 109, y + 4, n, 11, "#111", { "font-weight": 700 });
      el(b, "circle", { cx: 123, cy: y, r: 4, fill: c, stroke: "#222" });
    });
    const xs = [186, 248, 326, 388, 466, 528, 590];
    [["CH1 GAIN", 0.3], ["CH1 VOL", 0.5], ["CH2 GAIN", 0.55], ["CH2 VOL", 0.45], ["LOW", 0.55], ["MID", 0.45], ["HIGH", 0.55]]
      .forEach(([n, v], i) => small(g, t, xs[i], 188, n, v, "Channels 1-2 " + n));
    [["CH3 GAIN", 0.7], ["CH3 LOW", 0.6], ["CH3 MID", 0.35], ["CH3 HIGH", 0.55], ["CH3 VOL", 0.4], ["RESONANCE", 0.5], ["PRESENCE", 0.5]]
      .forEach(([n, v], i) => small(g, t, xs[i], 240, n, v, n));
    label(g, 686, 216, "AS Vector", 16, ink, { "font-weight": 700, "letter-spacing": 1 });
    label(g, 686, 234, "THREE CHANNEL 100", 8, ink, { "letter-spacing": 1 });
    toggle(g, t, 776, 221, true, "bat", "Standby (decorative)");
    label(g, 776, 259, "STANDBY", 8, ink);
    toggle(g, t, 826, 221, true, "bat", "Power (bypass)");
    label(g, 826, 259, "POWER", 8, ink);
  }
});
