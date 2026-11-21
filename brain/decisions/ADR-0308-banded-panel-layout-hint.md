# ADR-0308: ui: banded-plug-in panel layout hint

- Status: Accepted (contract). The plug-in slice (P1, the native multiband
  declares it) and the interface slice (U1, `BandPanel.qml`) amend the
  Status when they land.
- Date: 2026-11-20
- Plan: `planning/plans/ui.multiband_design.md` (slice C1)
- Builds on: ADR-0057 (descriptor hints, meters and curves in the catalog),
  ADR-0012 (plug-in catalog). Protocol 107. (ADR-0307 had noted this number
  as unused; the coordinator reassigned it here.)

## Summary

- `PluginInfo` gains `layout`, a `PluginBandLayout`
  (`contracts/api/include/sonora/api/plugin_band_layout.h`): `kind` (None,
  Bands; append-only), the band-count choice parameter and the band count
  at its first step, the crossover parameter keys, the per-band parameter
  prefix and gain-reduction meter id, the band names per band count, and
  the curve drawn behind the strip.
- Data, not code, decides the panel: the interface never tests a plug-in
  id. Any plug-in that declares Bands gets the banded panel (a later
  multiband limiter reuses it); kind None is the generic panel, what every
  entry was before and what every third-party plug-in stays.
- One rule set, `band_layout_problem()`: the wire decoder refuses an
  inconsistent layout with its words; the descriptor parser
  (`engine/control/src/descriptor_layout.cpp`) drops it, so a wrong hint
  costs the banded view, never the plug-in or its other hints.
- Native plug-ins declare it as `UiHints::bands` (`BandLayoutDecl`,
  `plugins/native/sdk/include/sonora/native/ui_hints.h`); the SDK writes it
  into `descriptor.json` as `"layout"`. A processor that declares nothing
  writes what it wrote before.
- Protocol 107: the catalog entry carries the layout as serialised fields,
  so the version moves. No state layout, session or window format change;
  parameter ids and ranges stay.
- Fake: `api::testing::fake_band_plugin()`, a four-band processor with the
  layout, kept out of `fake_catalog()` so the catalogs interfaces were
  tested against do not change.

## Context

The multiband's panel showed "Band 1" .. "Band 4" sections with nothing to
tell which range each one is, nor which crossover bounds it, and it showed
the fourth band with three active. The plan wants a crossover strip with
coloured regions and columns named by range (LOW / MID / HIGH). The
interface knows parameters, sections, meters and curves; it does not know
which parameters are crossovers, which prefix belongs to which band, or how
many bands are active.

## Decision

### 1. A generic hint, not a plug-in-specific panel

The alternative was a QML file selected by the multiband's id. It couples
the interface to one bundle and does nothing for a second banded processor
or for a third-party one that could be described. The hint is a handful of
strings; the cost is a decoder rule set.

### 2. The descriptor JSON

```
"layout": {"kind": "bands", "count_param": "bands", "count_base": 3,
           "crossovers": ["x1", "x2", "x3"], "prefix": ["b1", "b2", "b3", "b4"],
           "gr_meters": ["b1_gr", "b2_gr", "b3_gr", "b4_gr"],
           "names": {"3": ["LOW", "MID", "HIGH"],
                     "4": ["LOW", "LOW-MID", "HIGH-MID", "HIGH"]},
           "curve": "response"}
```

`count_param`, `gr_meters`, `names` and `curve` are optional. An unknown
`kind` is kind None (an older engine reading a newer bundle shows the
generic panel).

### 3. Consistency rules (both the decoder and the parser)

- Bands: 2 to 8 prefixes, distinct, non-empty; crossovers one fewer, each a
  parameter key of the entry; `gr_meters` empty or one per band, each a
  published meter id; `curve` empty or a published curve id.
- `count_param`, when set, is a choice (steps >= 2) and
  `count_base .. count_base + steps - 1` lies within 1 .. bands.
- `names`: each count within 1 .. bands, exactly that many names, each
  non-empty and at most 64 bytes, one entry per count.
- None: every other field empty.

### 4. Protocol

The layout is appended to each catalog entry, after the curves, always
(kind None writes empty fields). A 106 decoder would run short on a 107
catalog, so 107 is a new protocol version, refused at Hello across versions
like every other.

## Consequences

- P1 declares the layout in the multiband's `kUi` and clamps the crossover
  order where the parameters are read; U1 loads the banded view when
  `layout.kind == Bands`.
- A third-party plug-in never carries a layout today (its scan writes
  none). Describing one by a user-side file is possible later without a
  wire change.
- Interop: none; the layout is Sonora's own catalog data.
