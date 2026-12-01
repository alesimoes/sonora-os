(function () {
  "use strict";
  var dlg, current = null, lang = "en", cache = {};
  function $(id) { return document.getElementById(id); }
  function el(tag, text, cls) { var e = document.createElement(tag); if (text) e.textContent = text; if (cls) e.className = cls; return e; }
  function clear(n) { while (n.firstChild) n.removeChild(n.firstChild); }
  function curLang() { return document.documentElement.lang === "pt-BR" ? "pt" : "en"; }
  var LABELS = { en: ["Control", "Range", "Default", "What it does"], pt: ["Controle", "Faixa", "Padrão", "O que faz"] };

  function fill(list, items) { clear(list); items.forEach(function (t) { list.appendChild(el("li", t)); }); }

  function render() {
    if (!current) return;
    lang = curLang();
    var d = current[lang] || current.en, en = current.en;
    $("help-fam").textContent = d.family || en.family;
    $("help-title").textContent = d.title;
    $("h-tagline").textContent = d.tagline;
    $("h-what").textContent = d.what;
    fill($("h-when"), d.when);
    fill($("h-how"), d.how_to);
    var tb = $("h-controls"); clear(tb);
    var heads = LABELS[lang];
    d.controls.forEach(function (c) {
      var tr = el("tr");
      var a = el("td", c.label); a.setAttribute("data-label", heads[0]);
      var r = el("td", c.range); r.setAttribute("data-label", heads[1]);
      var f = el("td", c["default"]); f.setAttribute("data-label", heads[2]);
      var w = el("td", c.what); w.setAttribute("data-label", heads[3]);
      if (c.tips) w.appendChild(el("span", c.tips, "tip"));
      [a, r, f, w].forEach(function (td) { tr.appendChild(td); });
      tb.appendChild(tr);
    });
    var dl = $("h-tech"); clear(dl);
    d.technical.forEach(function (t) { dl.appendChild(el("dt", t.topic)); dl.appendChild(el("dd", t.text)); });
    var img = $("h-circuit");
    if (img.getAttribute("src") !== current.circuit) img.setAttribute("src", current.circuit);
    img.setAttribute("alt", d.circuit_caption);
    $("h-circuit-cap").textContent = d.circuit_caption;
  }

  function show(native, opener) {
    var err = $("h-error"); err.hidden = true;
    var go = function (data) {
      current = data; render();
      if (!dlg.open) dlg.showModal();
      $("help-body").scrollTop = 0;
      $("help-close").focus();
    };
    if (cache[native]) return go(cache[native]);
    fetch("assets/help/" + native + ".json").then(function (r) {
      if (!r.ok) throw new Error(r.status);
      return r.json();
    }).then(function (d) { cache[native] = d; go(d); }).catch(function () {
      var msg = curLang() === "pt" ? "Não foi possível carregar a ajuda deste plugin." : "Could not load the help for this plug-in.";
      err.textContent = msg; err.hidden = false; $("help-title").textContent = ""; if (!dlg.open) dlg.showModal();
    });
  }

  document.addEventListener("DOMContentLoaded", function () {
    dlg = $("helpdlg");
    if (!dlg || !dlg.showModal) return;
    Array.prototype.forEach.call(document.querySelectorAll(".help-btn"), function (b) {
      b.addEventListener("click", function (e) { e.stopPropagation(); show(b.dataset.help, b); });
    });
    $("help-close").addEventListener("click", function () { dlg.close(); });
    // A click on the backdrop lands on the dialog element itself.
    dlg.addEventListener("click", function (e) { if (e.target === dlg) dlg.close(); });
    // showModal() makes the page inert (focus stays inside) and closes on Esc and
    // returns focus to the button that opened it; Tab is also wrapped here for
    // browsers that let focus reach the browser chrome.
    dlg.addEventListener("keydown", function (e) {
      if (e.key !== "Tab") return;
      var f = dlg.querySelectorAll("button, [tabindex='0'], #help-body");
      if (!f.length) return;
      var first = f[0], last = f[f.length - 1];
      if (e.shiftKey && document.activeElement === first) { e.preventDefault(); last.focus(); }
      else if (!e.shiftKey && document.activeElement === last) { e.preventDefault(); first.focus(); }
    });
    document.addEventListener("sonora-lang", render);
  });
})();
