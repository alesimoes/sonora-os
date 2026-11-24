# ADR-0330: Presets of the AI tone/mix family - `sonora.preset/1`, validation, library tiers

Status: Accepted (contract; slice C1 of the approved plan
`planning/plans/ai.presets_agent.md`, architect sign-off 2026-11-21).

Builds on: ADR-0004/0011 (no brand, artist, band or product name), ADR-0008
§1 (neutral module), ADR-0009 §5 (strict JSON), ADR-0069/0321/0323 (card
validation: unknown keys refused, every refusal listed, NC label),
ADR-0309/0312/0313/0315/0318 (the five searches whose proposals a preset
freezes). Research: `brain/research/2026-11-21-presets-and-local-agent.md`.
Amended by: none. Later slices: ADR-0329 and ADR-0331 (agent, C2).

## Summary

A preset is a small strict JSON document, format tag `sonora.preset/1`, in a
new neutral module `common/presets` (links `common/json`, `common/base`'s
SHA-256 and, for the disk seam only, `common/platform`). It stores a family,
a name, closed-vocabulary style descriptors with optional measured numbers,
the visible native chain with parameters, an optional neural asset by
sha256, the family's targets and tolerances, provenance (source, created,
generator tool/version/seed/recipe) and a licence with an NC flag. The file
carries the SHA-256 of its own canonical form. Parsing is structural and
strict; validation adds the policy (catalog of native plugins and their
ranges, caps, no paths, NC label) and lists every refusal. A refused file is
never loaded in part. Presets live in two tiers, factory
(`<share>/sonora/presets/<family>/`, read-only) and user
(`<config>/sonora/presets/<family>/`, POSIX `~/.config/sonora/presets`),
behind a `PresetFiles` seam with an atomic disk implementation and an
in-memory fake. No protocol change, no session format change.

## Context

The owner wants the Tone Match, Vocal Glue, Mix Balance and Master windows
to offer ready presets, and a local agent to make more from his own
references. Both need one format that the windows, the agent's tool server
and a factory script share, and that a damaged or hostile file cannot slip
through.

## Decision

### 1. Module
`common/presets` (`sonora_presets`, `sonora_presets_disk`), standard C++17.
Headers: `preset.h` (data), `preset_codec.h` (parse, write, hash),
`preset_validate.h` (`PluginCatalog` seam, `validate`, `load_preset`),
`preset_files.h` (`PresetFiles` seam), `preset_library.h` (`PresetDirs`,
`PresetLibrary`), `disk_preset_files.h`, `fake_presets.h`.
`to_plan()` (preset -> ADR-0038 plan) is not in this module: it needs
`common/model` and lands with the first window that applies a preset (F1).

### 2. Document
Keys in this order (the canonical order; changing it is a version bump):
`format`, `sha256`, `family` (guitar|drums|vocal_seat|vocal_harmony|mix|
master), `name`, `notes`, `style` {`tags`[], optional `tilt_db_oct`,
`low_db`, `mid_db`, `high_db`, `crest_db`, `lufs`, `gain_class`
(clean|edge|crunch|high_gain)}, `chain` [{`plugin_id`, `slot`, `params`
{id: number}}], optional `neural` {`sha256`, `role`
(amp|cabinet|amp_cabinet), optional `eco_sha256`}, `targets` {`curve`
[[hz, db]...], `curve_tolerance_db`, `metrics` {name: {`value`,
`tolerance`}}}, `provenance` {`source` (factory|user|agent), `created`
(`YYYY-MM-DDTHH:MM:SSZ`), `generator` {`tool`, `version`, `seed`,
`recipe`}}, `licence` {`spdx`, `attribution`, `non_commercial`}.
- Canonical form: `common/json`'s writer; tags, params and metrics sorted;
  chain sorted by slot; floats in shortest round-trip form. The same preset
  gives the same bytes.
- `sha256` = SHA-256 of the canonical bytes written without the `sha256`
  member. The reader recomputes it over the canonical form of what it read,
  so spacing does not matter and any edit to a value does.
- Targets are one neutral shape (curve + named metrics) for every family; F1
  maps each search's typed report onto it, so a new family needs no version.

### 3. Validation
- Structure (`parse_preset`): over 256 KB, malformed JSON, bad UTF-8, a
  missing or unknown key at any level, a wrong type, an unknown enum word, a
  hash mismatch: refused with the field and the reason. A `format` of
  `sonora.preset/N` other than 1 is refused alone as "newer or unknown
  version", before key checks, so a newer file does not read as a list of
  typos.
- Policy (`validate`, every refusal listed): plugin ids must be in the
  injected native catalog and each parameter within its declared range
  (inclusive); slots unique in 0..31, at most 32; empty chain only with a
  neural asset; tags from the closed vocabulary (sound words only, so no
  name can enter as a tag), unique, at most 16; style numbers in range;
  `gain_class` and `neural` only for guitar; sha256 fields 64 lower-case
  hex, eco differs from full; curve hz strictly ascending in 10..24000, db
  in -60..60, at most 512 points; metric names identifiers, tolerances >= 0;
  name 1-64 bytes, UTF-8, no control character, no `/`, `\`, leading `.` or
  surrounding spaces; notes and recipe at most 2 KB; nothing that reads as a
  local path (`~/`, `\`, `/home/`, `/mnt/`, `/media/`, `/Users/`, `/tmp/`,
  `file:`, `../`, a drive `X:/`) in any free text; tool an identifier;
  `created` a UTC stamp; seed >= 0.
- Licence: SPDX-shaped id; a `-NC` licence must set `non_commercial`; a
  factory preset may not be NC (NC never ships, ADR-0321); a `CC-BY*`
  licence needs an attribution.

### 4. Library
- `PresetDirs {factory, user}` is injected; `system_preset_dirs(data_root)`
  gives `<data_root>/presets` and `platform::user_config_dir()/presets`
  (empty user root when unknown: factory only, `put` refused).
- File name `<slug>-<hash8>.preset.json`: slug is `[a-z0-9-]`, at most 40,
  from the name; hash8 is the first 8 hex digits of SHA-256(family, "\n",
  name). The label never reaches a path.
- Ids are `factory|user/<family>/<file>`; an id is accepted only if its file
  part is exactly a name this code can generate, so no id leaves its folder.
- Precedence: a user preset with a factory preset's family and name has the
  same file name and shadows it in `list()`; the factory file is never
  written or removed. Order: factory entries, then user entries, each by
  name (bytewise) then file name.
- `list()` shows every generated-looking file; one that fails to load is
  listed with `valid=false` and its reason (greyed in the UI), never loaded.
  A file in the wrong family folder, or a non-factory preset in the factory
  folder, is invalid. Foreign files and temp files are skipped.
- `put()` validates, refuses `source=factory`, writes the user tier.
- Atomic write (`DiskPresetFiles`): exclusive temp file beside the target,
  fdatasync, rename over the target, sync of the folder, through
  `common/platform`.

## Rationale
Card-style strict validation catches typos and hostile edits; the content
hash catches hand edits that would otherwise pass range checks; a closed tag
vocabulary and the path checks keep names and the owner's folders out of
shareable data; the injected catalog and file seam keep the module neutral
and testable without plugins or disk.

## Consequences
- Every reader goes through `load_preset`; a preset edited by hand must be
  re-saved through the codec.
- New tags, families or keys are an amendment of this ADR; a new key is
  format `/2`.
- The native plugin registry must provide a `PluginCatalog` (F1).

## Alternatives rejected
- Ignoring unknown keys: a misspelt field would silently read as absent.
- Using the label as the file name: path traversal and characters some file
  systems refuse.
- Per-family target schemas in the format: every new search would be a
  version bump.

## Amendment 2026-11-22: to_plan, the strip model and the factory set (F1/F2)
- `to_plan()` lives in `ui/presets` (`sonora_ui_presets`, Qt-free), not in
  `common/presets`: it needs `common/model`. It writes one `Compound`
  ("Preset: <name>") of `AddInsert`, the shape Tone Match's Apply writes, so a
  preset and a search result are one undo step each. It refuses whole (missing
  plugin, unknown parameter, too few free slots). A neural asset that is not
  installed gives a warning and the native chain, never a substitute.
- `PresetStrip` (same module) is the model of the widget the five AI windows
  mount: list both tiers, select, apply, Save as (user tier only, a factory
  source becomes `user`), Delete (user tier only). A refusal stays in
  `status()` until the next action: a held notice, not a toast.
- The factory set is defined in code (`factory_presets()`) and written by
  `sonora_make_factory_presets OUT_DIR`, because a file's `sha256` can only be
  computed by the codec; same build, same bytes. The three guitar entries are
  hand-set starting points (`generator.tool` = `hand-authored`, no measured
  targets, licence GPL-3.0-or-later, no third-party data) until the ADR-0309
  search can render them from a licensed reference set; that replacement is a
  deliberate regeneration with its reason in the commit.
