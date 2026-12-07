# Design and plugin faceplates

- Plugin editors look like the original hardware they take after (layout,
  control types, ranges, colour mood), redrawn from scratch. Why: owner,
  2026-11-06.
- Our own names for every product, plugin and preset. No brand, logo, model
  number or artist name in code, assets, strings or docs (ADR-0011).
- Nothing copied or traced from proprietary screenshots or assets; assets are
  original or freely licensed, with the licence noted.
- UI direction: Pro Tools workflow improved, Logic-level modern and classic
  polish.
- Generated screenshots are not committed (owner, 2026-11-13): they conflicted
  between PRs and outran the command cap; `docs/images/sonora-ui-*.png` is ignored.
- Specs flow `visual-designer` -> `ui-engineer` / `dsp-engineer`
  (skill `faceplate-design`).
- Owner, 2026-12-07 (restores the 2026-12-01 `AS-` series; the 2026-12-04 `Sonora <Name>` rule is retired): plugin and faceplate names are `AS <Name>` in Title Case, never all caps, on panels too (AS Echo, AS Tape, AS Varimu, AS Bus Compressor, AS Passive EQ, AS Neural Tube, AS Loudness...); EQ stays caps. Classic unit numbers keep the hyphen: AS-2A, AS-1176. The name is the classic unit the plugin is based on or a descriptive one, exactly as the public site lists them. Plugin ids, URIs, UIDs and param ids never change with a name. Never the original maker's name, logo or artwork on a panel; the layout, control types and colour mood are what we take.
