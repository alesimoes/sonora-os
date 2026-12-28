// Colour tokens of the nine heads. "classic" is the hardware mood; "modern" is
// the same layout flattened (no texture, softer contrast). Original values.
const BASE = {
  "tolex": "#1b1a19", "tolex-grain": "#2b2a28", "piping": "#e8e1cc",
  "legend": "#ece9e2", "legend-dim": "#a9a69e", "lamp": "#e0342a",
  "lamp-green": "#4fc06a", "lamp-blue": "#4aa3e0", "lamp-amber": "#e8a13a", "knob": "#161514",
  "knob-edge": "#4a4845", "pointer": "#f4f1ea", "jack": "#d6d4cf",
  "strip": "#202226", "strip-ink": "#d7d9de", "strip-accent": "#5aa9e6"
};

const HEAD_TOKENS = {
  razor: { "panel": "#c9cbce", "panel-ink": "#101113", "panel-line": "#6c6f74",
           "front": "#121213", "mesh": "#3a3b3e", "knob-cap": "#161514", "trim": "#9fa2a8" },
  brass: { "panel": "#c7a75c", "panel-ink": "#17120a", "panel-line": "#7d672f",
           "front": "#1b1a19", "mesh": "#2b2a28", "knob-cap": "#cdb066", "trim": "#b9964a" },
  crown: { "panel": "#b99c55", "panel-ink": "#15110a", "panel-line": "#776130",
           "front": "#1f1e1d", "mesh": "#34322f", "knob-cap": "#d3d5d8", "trim": "#e8e1cc" },
  anvil: { "panel": "#121213", "panel-ink": "#e4e4e0", "panel-line": "#77777a",
           "front": "#8f949a", "mesh": "#c3c8ce", "knob-cap": "#161514", "trim": "#5d6167" },
  chime: { "panel": "#3a1716", "panel-ink": "#efe3c4", "panel-line": "#a98a55",
           "front": "#171616", "mesh": "#5a3a2a", "knob-cap": "#161514", "trim": "#c9a96a" },
  spike: { "panel": "#17181a", "panel-ink": "#e6e7ea", "panel-line": "#8c9096",
           "front": "#101011", "mesh": "#55585e", "knob-cap": "#c5c8cd", "trim": "#c5c8cd" },
  anchor: { "panel": "#0e0e0f", "panel-ink": "#eeeeea", "panel-line": "#8d8d89",
            "front": "#0b0b0c", "mesh": "#2c2d30", "knob-cap": "#161514", "trim": "#c5c8cd" },
  ember: { "tolex": "#e7e2d4", "tolex-grain": "#ded8c8", "panel": "#f1ede1", "panel-ink": "#141312",
           "panel-line": "#141312", "front": "#f1ede1", "mesh": "#e8892b", "knob-cap": "#161514",
           "trim": "#141312", "legend": "#141312", "legend-dim": "#55524b" },
  vector: { "panel": "#d9d5c8", "panel-ink": "#131210", "panel-line": "#6f6b60",
            "front": "#141415", "mesh": "#404145", "knob-cap": "#161514", "trim": "#d9d5c8" }
};

function tokens(head, theme) {
  const t = Object.assign({}, BASE, HEAD_TOKENS[head]);
  if (theme === "modern") {
    if (head !== "ember") { t["tolex"] = "#24262a"; t["front"] = head === "anvil" ? "#777d85" : "#2b2d32"; }
    t["tolex-grain"] = t["tolex"];
  }
  return t;
}
