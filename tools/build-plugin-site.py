#!/usr/bin/env python3
"""Builds the static plug-in help site (docs/site) from the same JSON the
interface shows behind the "?" on an insert panel (docs/plugins/help/*.json)
and the circuit drawings beside it (docs/plugins/circuits/*.svg).

    tools/build-plugin-site.py            write docs/site
    tools/build-plugin-site.py --check    fail if docs/site is not what the
                                          sources produce (CI and the Pages job)

No dependency beyond the Python standard library, no network, no timestamps:
the same sources give the same bytes, so the committed output is diffable.
"""
import argparse
import html
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HELP = ROOT / "docs" / "plugins" / "help"
CIRCUITS = ROOT / "docs" / "plugins" / "circuits"
SITE = ROOT / "docs" / "site"

# The families as the index lists them, in order, with the name shown.
FAMILIES = [
    ("Dynamics", "Dynamics"),
    ("EQ", "Equalisers"),
    ("Distortion", "Saturation and colour"),
    ("Time and space", "Time and space"),
    ("Modulation", "Modulation"),
    ("Stereo and utility", "Stereo and utility"),
    ("Guitar and amp", "Guitar, amp and tone match"),
    ("Pitch and vocal", "Pitch and vocal"),
    ("Mastering", "Mastering"),
]
REQUIRED = ["native", "name", "product", "family", "title", "tagline", "what", "when", "how_to",
            "controls", "technical", "circuit", "circuit_caption"]


def esc(text):
    return html.escape(str(text), quote=True)


def load_pages():
    pages = []
    for path in sorted(HELP.glob("*.json")):
        page = json.loads(path.read_text(encoding="utf-8"))
        for key in REQUIRED:
            if not page.get(key):
                sys.exit(f"{path.name}: missing '{key}'")
        if page["native"] != path.stem:
            sys.exit(f"{path.name}: native is '{page['native']}'")
        if page["family"] not in dict(FAMILIES):
            sys.exit(f"{path.name}: unknown family '{page['family']}'")
        svg = HELP.parent / page["circuit"]
        if not svg.is_file():
            sys.exit(f"{path.name}: circuit '{page['circuit']}' is not a file")
        page["_svg"] = inline_svg(svg.read_text(encoding="utf-8"))
        pages.append(page)
    if not pages:
        sys.exit("no help pages found")
    return pages


def inline_svg(text):
    # Drop the size attributes so the drawing scales to its column; the viewBox stays.
    text = re.sub(r'\s(width|height)="[\d.]+"', "", text, count=2)
    return text.strip()


CSS = """\
:root{color-scheme:light dark;--bg:#f7f5f0;--panel:#fff;--ink:#1f2933;--muted:#5d6772;--line:#ddd7c8;--accent:#a8481a;--accent-ink:#fff;--chip:#efe9dc;--code:#efe9dc}
@media (prefers-color-scheme:dark){:root:not([data-theme=light]){--bg:#15191d;--panel:#1d2227;--ink:#e6e8ea;--muted:#9aa5b1;--line:#333b43;--accent:#e08a56;--accent-ink:#15191d;--chip:#262d34;--code:#262d34}}
:root[data-theme=dark]{--bg:#15191d;--panel:#1d2227;--ink:#e6e8ea;--muted:#9aa5b1;--line:#333b43;--accent:#e08a56;--accent-ink:#15191d;--chip:#262d34;--code:#262d34}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.55 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
a{color:var(--accent)}
header.top{display:flex;gap:1rem;align-items:center;justify-content:space-between;padding:.7rem 1.2rem;border-bottom:1px solid var(--line);background:var(--panel);position:sticky;top:0;z-index:5}
header.top a.brand{font-weight:700;color:var(--ink);text-decoration:none}
button.theme{background:var(--chip);color:var(--ink);border:1px solid var(--line);border-radius:6px;padding:.3rem .7rem;cursor:pointer;font:inherit}
main{max-width:62rem;margin:0 auto;padding:1.2rem}
h1{font-size:1.9rem;margin:.2rem 0}
h2{font-size:1.3rem;margin:2rem 0 .6rem;padding-top:.4rem;border-top:1px solid var(--line)}
.tagline{color:var(--muted);font-size:1.1rem;margin:.2rem 0 1rem}
.chips{display:flex;flex-wrap:wrap;gap:.4rem;margin:.4rem 0 1rem}
.chip{background:var(--chip);border:1px solid var(--line);border-radius:999px;padding:.1rem .7rem;font-size:.85rem;color:var(--muted)}
nav.toc{display:flex;flex-wrap:wrap;gap:.3rem .9rem;margin:.6rem 0 1rem;font-size:.95rem}
input[type=search]{width:100%;padding:.7rem .9rem;font:inherit;border:1px solid var(--line);border-radius:8px;background:var(--panel);color:var(--ink)}
.family h2{border-top:0}
.cards{display:grid;grid-template-columns:repeat(auto-fill,minmax(15rem,1fr));gap:.8rem}
.card{display:block;background:var(--panel);border:1px solid var(--line);border-radius:10px;padding:.8rem 1rem;color:var(--ink);text-decoration:none}
.card:hover,.card:focus{border-color:var(--accent)}
.card b{display:block;font-size:1.05rem}
.card span{color:var(--muted);font-size:.9rem}
.hidden{display:none!important}
ol.steps li,ul.when li{margin:.3rem 0}
.tablewrap{overflow-x:auto;border:1px solid var(--line);border-radius:10px;background:var(--panel)}
table{border-collapse:collapse;width:100%;min-width:40rem}
th,td{text-align:left;vertical-align:top;padding:.55rem .7rem;border-bottom:1px solid var(--line)}
th{font-size:.85rem;text-transform:uppercase;letter-spacing:.04em;color:var(--muted)}
tr:last-child td{border-bottom:0}
code{background:var(--code);border-radius:4px;padding:.05rem .35rem;font-size:.85em}
.tip{color:var(--accent);font-style:italic;display:block;margin-top:.25rem}
dl.tech dt{font-weight:700;margin-top:.8rem}
dl.tech dd{margin:.1rem 0 0}
figure.circuit{margin:0;background:var(--panel);border:1px solid var(--line);border-radius:10px;padding:.6rem}
figure.circuit svg{width:100%;height:auto;display:block;border-radius:6px}
figcaption{color:var(--muted);font-size:.9rem;margin-top:.5rem}
footer{max-width:62rem;margin:2rem auto;padding:0 1.2rem;color:var(--muted);font-size:.85rem}
.pager{display:flex;justify-content:space-between;gap:1rem;margin-top:2rem}
@media (max-width:40rem){h1{font-size:1.5rem}main{padding:.8rem}}
"""

JS = """\
(function(){
  var root=document.documentElement,key='sonora-help-theme',b=document.getElementById('theme');
  try{var t=localStorage.getItem(key);if(t)root.setAttribute('data-theme',t)}catch(e){}
  if(b)b.addEventListener('click',function(){
    var dark=root.getAttribute('data-theme')==='dark'||(!root.getAttribute('data-theme')&&matchMedia('(prefers-color-scheme: dark)').matches);
    var next=dark?'light':'dark';root.setAttribute('data-theme',next);try{localStorage.setItem(key,next)}catch(e){}
  });
  var q=document.getElementById('q');
  if(q){
    var cards=[].slice.call(document.querySelectorAll('[data-search]')),fams=[].slice.call(document.querySelectorAll('.family')),none=document.getElementById('none');
    var run=function(){
      var terms=q.value.toLowerCase().split(/\\s+/).filter(Boolean),shown=0;
      cards.forEach(function(c){var hay=c.getAttribute('data-search'),ok=terms.every(function(t){return hay.indexOf(t)>=0});c.classList.toggle('hidden',!ok);if(ok)shown++});
      fams.forEach(function(f){f.classList.toggle('hidden',!f.querySelector('.card:not(.hidden)'))});
      none.classList.toggle('hidden',shown>0);
    };
    q.addEventListener('input',run);run();
  }
})();
"""


def layout(title, body, depth, description):
    base = "../" * depth
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>{esc(title)}</title>
<meta name="description" content="{esc(description)}">
<link rel="stylesheet" href="{base}assets/site.css">
</head>
<body>
<header class="top"><a class="brand" href="{base}index.html">Sonora plug-in help</a><button class="theme" id="theme" type="button" aria-label="Switch between the light and the dark theme">Theme</button></header>
<main>
{body}</main>
<footer>Generated from <code>docs/plugins/help</code> by <code>tools/build-plugin-site.py</code>; the same pages open from the <b>?</b> on a plug-in panel in the application.</footer>
<script src="{base}assets/site.js"></script>
</body>
</html>
"""


def index_page(pages):
    out = ['<h1>Sonora plug-ins</h1>',
           '<p class="tagline">What each plug-in is, when to use it, how to use it, every control and the circuit behind it.</p>',
           '<p><input id="q" type="search" placeholder="Search plug-ins, controls, techniques" aria-label="Search the plug-ins" autocomplete="off"></p>',
           '<p id="none" class="hidden">Nothing matches.</p>']
    for fam, shown in FAMILIES:
        members = [p for p in pages if p["family"] == fam]
        if not members:
            continue
        out.append(f'<section class="family"><h2>{esc(shown)}</h2><div class="cards">')
        for p in members:
            hay = " ".join([p["product"], p["name"], p["title"], p["tagline"], shown, p["native"]]
                           + [c["label"] + " " + c["key"] for c in p["controls"]]).lower()
            out.append(f'<a class="card" href="plugins/{esc(p["native"])}.html" data-search="{esc(hay)}">'
                       f'<b>{esc(p["product"])}</b><span>{esc(p["tagline"])}</span></a>')
        out.append("</div></section>")
    return layout("Sonora plug-in help", "\n".join(out) + "\n", 0,
                  "Help for every native Sonora plug-in: use, controls, technical details and circuits.")


def controls_table(controls):
    rows = []
    for c in controls:
        tip = f'<span class="tip">Tip: {esc(c["tips"])}</span>' if c.get("tips") else ""
        rows.append(f'<tr id="c-{esc(c["key"])}"><td><b>{esc(c["label"])}</b><br><code>{esc(c["key"])}</code></td>'
                    f'<td>{esc(c["range"])}</td><td>{esc(c["default"])}</td><td>{esc(c["what"])}{tip}</td></tr>')
    return ('<div class="tablewrap"><table><thead><tr><th>Control</th><th>Range</th><th>Default</th><th>What it does</th></tr></thead>'
            "<tbody>" + "".join(rows) + "</tbody></table></div>")


def plugin_page(p, prev, nxt):
    when = "".join(f"<li>{esc(w)}</li>" for w in p["when"])
    how = "".join(f"<li>{esc(s)}</li>" for s in p["how_to"])
    tech = "".join(f"<dt>{esc(t['topic'])}</dt><dd>{esc(t['text'])}</dd>" for t in p["technical"])
    fam = dict(FAMILIES)[p["family"]]
    pager = ('<div class="pager">' + (f'<a href="{esc(prev["native"])}.html">&larr; {esc(prev["product"])}</a>' if prev else "<span></span>")
             + (f'<a href="{esc(nxt["native"])}.html">{esc(nxt["product"])} &rarr;</a>' if nxt else "<span></span>") + "</div>")
    body = f"""<p><a href="../index.html">All plug-ins</a> / {esc(fam)}</p>
<h1>{esc(p['title'])}</h1>
<p class="tagline">{esc(p['tagline'])}</p>
<div class="chips"><span class="chip">{esc(fam)}</span><span class="chip">catalog name: {esc(p['name'])}</span><span class="chip">id: {esc(p['native'])}</span></div>
<nav class="toc" aria-label="On this page"><a href="#overview">Overview</a><a href="#how">How to use it</a><a href="#controls">Controls</a><a href="#technical">Technical details</a><a href="#circuit">Circuit</a></nav>
<h2 id="overview">Overview</h2>
<p>{esc(p['what'])}</p>
<h3>When to use it</h3>
<ul class="when">{when}</ul>
<h2 id="how">How to use it</h2>
<ol class="steps">{how}</ol>
<h2 id="controls">Controls</h2>
{controls_table(p['controls'])}
<h2 id="technical">Technical details</h2>
<dl class="tech">{tech}</dl>
<h2 id="circuit">Circuit</h2>
<figure class="circuit">{p['_svg']}<figcaption>{esc(p['circuit_caption'])}</figcaption></figure>
{pager}
"""
    return layout(p["title"] + " - Sonora plug-in help", body, 1, p["tagline"])


def build(pages):
    files = {"assets/site.css": CSS, "assets/site.js": JS, "index.html": index_page(pages), ".nojekyll": ""}
    order = [p for fam, _ in FAMILIES for p in pages if p["family"] == fam]
    for i, p in enumerate(order):
        files[f"plugins/{p['native']}.html"] = plugin_page(p, order[i - 1] if i else None,
                                                           order[i + 1] if i + 1 < len(order) else None)
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="fail if docs/site differs from the sources")
    args = ap.parse_args()
    files = build(load_pages())
    if args.check:
        stale = [n for n, t in files.items() if not (SITE / n).is_file() or (SITE / n).read_text(encoding="utf-8") != t]
        extra = sorted(str(p.relative_to(SITE)) for p in SITE.rglob("*") if p.is_file() and str(p.relative_to(SITE)) not in files)
        if stale or extra:
            sys.exit("docs/site is out of date; run tools/build-plugin-site.py\n  " + "\n  ".join(stale + extra))
        print(f"docs/site is current ({len(files)} files)")
        return
    for name, text in files.items():
        path = SITE / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
    print(f"wrote {len(files)} files to {SITE.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
