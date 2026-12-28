// The first five control panels. Coordinates are px at 1x on a 900 px wide face.

const PANELS = {
  // Two channel blocks, shared EQ, two post gains, power section.
  razor(g, t) {
    const ink = t["panel-ink"], y = 221;
    jack(g, t, 56, 204); jack(g, t, 56, 244);
    label(g, 56, 188, "IN HIGH", 8, ink); label(g, 56, 265, "IN LOW", 8, ink);
    label(g, 101, 195, "CHANNEL", 8, ink);
    toggle(g, t, 101, 218, true, "button", "Channel");
    lamp(g, 101, 246, 4, t["lamp"]);
    label(g, 101, 265, "LEAD", 8, ink);
    header(g, t, 154, 180, 62, "RHYTHM");
    dial(g, t, 154, y, "PRE", 0.4, { aria: "Rhythm pre gain" });
    toggle(g, t, 204, 205, false, "button", "Bright");
    label(g, 204, 224, "BRIGHT", 8, ink);
    toggle(g, t, 204, 244, false, "button", "Crunch");
    label(g, 204, 265, "CRUNCH", 8, ink);
    header(g, t, 260, 180, 62, "LEAD");
    dial(g, t, 260, y, "PRE", 0.65, { aria: "Lead pre gain" });
    header(g, t, 384, 180, 170, "EQUALISER");
    dial(g, t, 325, y, "LOW", 0.6, {});
    dial(g, t, 384, y, "MID", 0.35, {});
    dial(g, t, 443, y, "HIGH", 0.55, {});
    header(g, t, 541, 180, 116, "POST");
    dial(g, t, 512, y, "RHYTHM", 0.5, { aria: "Rhythm post gain" });
    dial(g, t, 571, y, "LEAD", 0.4, { aria: "Lead post gain" });
    header(g, t, 672, 180, 118, "POWER AMP");
    dial(g, t, 643, y, "RESONANCE", 0.5, { size: 9 });
    dial(g, t, 705, y, "PRESENCE", 0.5, { size: 9 });
    toggle(g, t, 771, 221, true, "rocker", "Standby (decorative)");
    label(g, 771, 259, "STANDBY", 8, ink);
    toggle(g, t, 815, 221, true, "rocker", "Power (bypass)");
    label(g, 815, 259, "POWER", 8, ink);
    lamp(g, 847, 221, 5, t["lamp"]);
  },

  // Switches left, six knobs, cascade, four inputs right.
  brass(g, t) {
    const ink = t["panel-ink"], y = 221;
    toggle(g, t, 68, 221, true, "bat", "Power (bypass)");
    label(g, 68, 190, "MAINS", 8, ink); label(g, 68, 259, "ON", 8, ink);
    toggle(g, t, 112, 221, true, "bat", "Standby (decorative)");
    label(g, 112, 190, "STANDBY", 8, ink); label(g, 112, 259, "ON", 8, ink);
    lamp(g, 154, 221, 8, t["lamp"]);
    dial(g, t, 214, y, "PRESENCE", 0.5, { drop: 40 });
    dial(g, t, 284, y, "BASS", 0.4, { drop: 40 });
    dial(g, t, 354, y, "MIDDLE", 0.6, { drop: 40 });
    dial(g, t, 424, y, "TREBLE", 0.65, { drop: 40 });
    header(g, t, 532, 178, 136, "VOLUME");
    dial(g, t, 497, y, "I  BRIGHT", 0.8, { drop: 40, aria: "Volume I" });
    dial(g, t, 567, y, "II  NORMAL", 0.6, { drop: 40, aria: "Volume II" });
    toggle(g, t, 640, 221, true, "bat", "Cascade");
    label(g, 640, 190, "CASCADE", 9, ink, { "font-weight": 700 });
    label(g, 640, 261, "IN", 8, ink);
    label(g, 739, 190, "INPUTS", 10, ink, { "font-weight": 700 });
    [[714, 207], [764, 207], [714, 245], [764, 245]].forEach(([x, yy]) => jack(g, t, x, yy));
    label(g, 692, 211, "1", 9, ink); label(g, 692, 249, "1", 9, ink);
    label(g, 786, 211, "2", 9, ink); label(g, 786, 249, "2", 9, ink);
  },

  // Master-volume row: rockers left, name strip, master before preamp, inputs right.
  crown(g, t) {
    const ink = t["panel-ink"], y = 221;
    toggle(g, t, 66, 219, true, "rocker", "Power (bypass)");
    label(g, 66, 259, "POWER", 8, ink);
    toggle(g, t, 108, 219, true, "rocker", "Standby (decorative)");
    label(g, 108, 259, "STANDBY", 8, ink);
    label(g, 188, 218, "AS Crown", 17, ink, { "font-style": "italic", "font-weight": 700 });
    label(g, 188, 236, "MASTER LEAD 100", 8, ink, { "letter-spacing": 1 });
    const o = { style: "metal", drop: 40 };
    dial(g, t, 290, y, "PRESENCE", 0.5, o);
    dial(g, t, 362, y, "BASS", 0.5, o);
    dial(g, t, 434, y, "MIDDLE", 0.5, o);
    dial(g, t, 506, y, "TREBLE", 0.6, o);
    dial(g, t, 594, y, "MASTER", 0.35, { style: "metal", drop: 40, aria: "Master volume" });
    dial(g, t, 674, y, "PRE-AMP", 0.7, { style: "metal", drop: 40, aria: "Preamp volume" });
    jack(g, t, 748, 221); jack(g, t, 806, 221);
    label(g, 748, 198, "LOW", 9, ink); label(g, 806, 198, "HIGH", 9, ink);
    label(g, 777, 259, "INPUT", 9, ink, { "font-weight": 700 });
  },

  // Two channel rows of six knobs; the lower row is the lead channel.
  anvil(g, t) {
    const ink = t["panel-ink"];
    toggle(g, t, 62, 221, true, "bat", "Power (bypass)");
    label(g, 62, 259, "ON", 8, ink);
    toggle(g, t, 108, 221, true, "bat", "Standby (decorative)");
    label(g, 108, 259, "STANDBY", 8, ink);
    lamp(g, 150, 221, 8, t["lamp"]);
    label(g, 228, 218, "AS Anvil", 18, ink, { "font-weight": 700, "letter-spacing": 1 });
    label(g, 228, 236, "DUAL CHANNEL 100", 8, ink, { "letter-spacing": 1 });
    label(g, 314, 182, "CHANNEL", 8, ink);
    toggle(g, t, 314, 221, true, "bat", "Channel");
    lamp(g, 348, 198, 4, t["lamp-amber"]);
    lamp(g, 348, 256, 4, t["lamp"]);
    label(g, 314, 259, "1 / 2", 8, ink);
    const names = ["MASTER", "PRESENCE", "BASS", "MID", "TREBLE", "GAIN"];
    const top = [0.45, 0.4, 0.5, 0.55, 0.5, 0.35], low = [0.35, 0.55, 0.65, 0.3, 0.6, 0.75];
    names.forEach((n, i) => {
      const x = 395 + i * 66;
      knob(g, t, x, 190, 32, top[i], "cap", "Channel 1 " + n);
      label(g, x, 221, n, 9, ink, { "font-weight": 700 });
      knob(g, t, x, 248, 32, low[i], "cap", "Channel 2 " + n);
    });
    jack(g, t, 786, 221); jack(g, t, 832, 221);
    label(g, 786, 259, "FOOT", 8, ink); label(g, 832, 259, "INPUT", 8, ink);
  },

  // Inputs left, pointer knobs, cut and master at the right.
  chime(g, t) {
    const ink = t["panel-ink"], y = 120;
    jack(g, t, 70, 103); jack(g, t, 70, 143);
    label(g, 70, 87, "INPUT 1", 8, ink); label(g, 70, 164, "INPUT 2", 8, ink);
    const o = { style: "pointer", drop: 42 };
    header(g, t, 275, 80, 260, "BRILLIANT CHANNEL");
    dial(g, t, 170, y, "VOLUME", 0.55, o);
    dial(g, t, 275, y, "TREBLE", 0.65, o);
    dial(g, t, 380, y, "BASS", 0.45, o);
    header(g, t, 549, 80, 180, "OUTPUT");
    dial(g, t, 497, y, "CUT", 0.4, o);
    dial(g, t, 601, y, "MASTER", 0.6, o);
    lamp(g, 695, 120, 9, t["lamp"]);
    toggle(g, t, 752, 120, true, "bat", "Standby (decorative)");
    label(g, 752, 162, "STANDBY", 8, ink);
    toggle(g, t, 816, 120, true, "bat", "Power (bypass)");
    label(g, 816, 162, "MAINS", 8, ink);
  }
};
