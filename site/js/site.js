(function () {
  "use strict";
  var pt = window.SONORA_PT || {};
  var orig = new Map();
  function each(sel, fn) { Array.prototype.forEach.call(document.querySelectorAll(sel), fn); }
  function remember() {
    each("[data-i18n]", function (e) { orig.set(e, e.textContent); });
    each("[data-i18n-html]", function (e) { orig.set(e, e.innerHTML); });
    each("[data-i18n-alt]", function (e) { orig.set(e, e.getAttribute("alt")); });
    each("[data-i18n-aria]", function (e) { orig.set(e, e.getAttribute("aria-label")); });
  }
  function apply(lang) {
    var p = lang === "pt";
    each("[data-i18n]", function (e) { e.textContent = p ? pt[e.dataset.i18n] : orig.get(e); });
    each("[data-i18n-html]", function (e) { e.innerHTML = p ? pt[e.dataset.i18nHtml] : orig.get(e); });
    each("[data-i18n-alt]", function (e) { e.setAttribute("alt", p ? pt[e.dataset.i18nAlt] : orig.get(e)); });
    each("[data-i18n-aria]", function (e) { e.setAttribute("aria-label", p ? pt[e.dataset.i18nAria] : orig.get(e)); });
    document.documentElement.lang = p ? "pt-BR" : "en";
    each(".lang button", function (b) { b.setAttribute("aria-pressed", String(b.dataset.lang === lang)); });
    try { localStorage.setItem("sonora-lang", lang); } catch (e) {}
    document.dispatchEvent(new CustomEvent("sonora-lang", { detail: lang }));
  }
  function initial() {
    var q = /[?&]lang=(en|pt)/.exec(location.search);
    if (q) return q[1];
    try { var s = localStorage.getItem("sonora-lang"); if (s === "en" || s === "pt") return s; } catch (e) {}
    return (navigator.language || "en").toLowerCase().indexOf("pt") === 0 ? "pt" : "en";
  }
  document.addEventListener("DOMContentLoaded", function () {
    remember();
    each(".lang button", function (b) { b.addEventListener("click", function () { apply(b.dataset.lang); }); });
    var l = initial(); if (l === "pt") apply("pt");
    var mb = document.querySelector(".menu-btn"), nav = document.getElementById("mainnav");
    if (mb) mb.addEventListener("click", function () {
      var o = nav.classList.toggle("open"); mb.setAttribute("aria-expanded", String(o));
    });
    each('[aria-disabled="true"]', function (a) { a.addEventListener("click", function (e) { e.preventDefault(); }); });
    var dlg = document.getElementById("lightbox");
    if (dlg && dlg.showModal) {
      each(".gallery figure, .pgrid figure", function (f) {
        f.addEventListener("click", function (ev) {
          if (ev.target.closest && ev.target.closest(".help-btn")) return;
          var i = f.querySelector("img"); var big = dlg.querySelector("img");
          big.src = i.src; big.alt = i.alt; dlg.showModal();
        });
      });
      document.getElementById("lb-close").addEventListener("click", function () { dlg.close(); });
      dlg.addEventListener("click", function (e) { if (e.target === dlg) dlg.close(); });
    }
  });
})();
