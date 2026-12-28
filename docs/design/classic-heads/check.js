// Layout check: every head in both themes and every cabinet with every mic and
// position. Reports texts that overlap another text or leave the 900 px panel,
// and panel texts covered by a control.
function boxesOf(svg, selector) {
  return Array.from(svg.querySelectorAll(selector)).map((n) => ({ n: n, s: n.textContent, b: n.getBBox() }));
}

function cross(a, c) {
  return [Math.min(a.x + a.width, c.x + c.width) - Math.max(a.x, c.x),
          Math.min(a.y + a.height, c.y + c.height) - Math.max(a.y, c.y)];
}

function textProblems(svg, height) {
  const texts = boxesOf(svg, "text"), found = [];
  // Knob and switch art: circles and switch rectangles inside a control.
  const art = boxesOf(svg, '.ctl[role="slider"] > circle, .ctl[role="switch"] > g > *');
  for (let i = 0; i < texts.length; ++i) {
    const a = texts[i].b;
    if (a.x < 0 || a.y < 0 || a.x + a.width > 900 || a.y + a.height > height) found.push("outside: " + texts[i].s);
    for (let j = i + 1; j < texts.length; ++j) {
      // Glyph boxes carry about 2 px of leading above and below.
      const [w, h] = cross(a, texts[j].b);
      if (w > 0.5 && h > 2.5) found.push("overlap: " + texts[i].s + " / " + texts[j].s);
    }
    for (const k of art) {
      const [w, h] = cross(a, k.b);
      if (w > 2 && h > 3 && !k.n.parentNode.contains(texts[i].n)) {
        found.push("covered: " + texts[i].s + " by " + k.n.closest(".ctl").getAttribute("aria-label"));
      }
    }
  }
  return found;
}

function checkAll(state) {
  const head = document.getElementById("head"), cab = document.getElementById("cab");
  const out = [];
  head.style.display = "";
  cab.style.display = "";
  let tallest = 0, views = 0;
  for (const id in HEADS) {
    for (const theme of ["classic", "modern"]) {
      const h = drawHead(head, id, theme);
      tallest = Math.max(tallest, h);
      ++views;
      textProblems(head, h).forEach((p) => out.push(id + " " + p));
    }
  }
  const before = Object.assign({}, cabState);
  for (const id in CABS) {
    for (let mic = 0; mic < 4; ++mic) {
      for (let position = 0; position < 5; ++position) {
        Object.assign(cabState, { cab: id, mic: mic, position: position });
        drawCab();
        ++views;
        textProblems(cab, 560).forEach((p) => out.push(id + " " + p));
      }
    }
  }
  Object.assign(cabState, before);
  head.style.display = state.view === "head" ? "" : "none";
  cab.style.display = state.view === "cab" ? "" : "none";
  if (state.view === "head") drawHead(head, state.head, state.theme);
  else drawCab();
  return "CHECK views=" + views + " tallestHead=" + tallest + " problems=" + out.length + "\n" + Array.from(new Set(out)).join("\n");
}
