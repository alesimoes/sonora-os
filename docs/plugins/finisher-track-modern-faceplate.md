# AS Track Finisher - Classic / Modern faceplate spec (addendum)

Slice S4 of `planning/plans/finisher.role_rack.md` (section 2, Design). It adds the
Modern controls to the existing AS Track Finisher editor. No new plug-in: plug-in id
`org.sonora.finisher_track` and every existing param id stay as they are. Master
(AS Finisher) is out of scope here; its Glue stage (S8) has its own spec.

Source of truth for ids and ranges: `plugins/native/finisher/src/param_tables.cpp`
(`kTrackParams`, `kTrackHints`). Items marked **PROPOSED** are not in that file yet;
they come from the plan and must be decided by the contract slice (S0) before S5 binds them.
Plain-language help for the existing controls: `docs/plugins/help/finisher_track.json`.

Original design. The layout is a redraw of a rack channel strip: one row of
knobs and switches per function, meters under the controls they belong to. No
maker's name, logo, artwork or panel image is used; the printed text is the legends below.
Assets: none (vector shapes and system fonts only, project licence GPL-3.0-or-later).
No screenshots are committed.

## 1. Look

- Panel: dark slate with cream legends, a teal accent for active state, an amber warning
  colour only for "gated off" and over-budget notices.
- Size at 1x: **960 x 520 px** (proposed; the editor is generated from the descriptor's
  UiHints, so ui-engineer confirms the size against the framework). Scales uniformly.
- Minimum hit target 24 px. Knobs 48 px (macros 56 px). Switches 32 px high.
- Fonts: system sans, name 16 px bold, legends 11 px, readouts 11 px tabular figures.
  (Unverified: font availability on the image and HiDPI rendering; see section 9.)

### Colour tokens (from the existing faceplate, `docs/plugins/circuits/finisher_track.svg`)

| token | hex | use |
|---|---|---|
| `ft.panel` | #27313b | panel body, group frames |
| `ft.accent` | #1b6f8a | active switch, engine selected, meter fill, Learn lit |
| `ft.legend` | #e6e0d2 | legends, values, name |
| `ft.dim` | #5d6772 | secondary legends, tick marks, disabled state (use at 50 % opacity) |
| `ft.paper` | #f6f3ec | text on `ft.accent`, knob pointer |
| `ft.warn` | #b5541a | "gated off: over CPU class", held notices, over-budget lamp |

Disabled controls: `ft.dim` at 50 % opacity. Theme switches by token only; geometry is identical.

## 2. Layout (1x, origin top-left, 960 x 520)

| zone | x | y | content |
|---|---|---|---|
| title strip | 0-960 | 0-40 | name "AS Track Finisher" 16 px bold at x 16; engine badge at right (x 800-944) |
| row A: engine, role, learn | 16-944 | 48-88 | Engine segmented switch 200 wide; Profile drop-down 240 wide; Learn button 112 wide; Learn progress bar fills the rest |
| status line | 16-944 | 92-112 | latency readout, ECO lamp, gated-off or held notice (one line, text left to right) |
| row B: balance and limits | 16-944 | 124-240 | Amount, Range, Speed, Open (knobs, group frame "BALANCE"); Low limit, High limit (group "LIMITS"); Dynamics; A/B match, Level match, Low cut switches; Low cut frequency knob (group "TARGET") |
| row C: macros and bias | 16-944 | 252-372 | four macro knobs at left (group "PATHS"); six bias readouts at right (group "LEARN") |
| collapsed row | 16-944 | 380-404 | disclosure bar "Medium and cosmetic paths (5)", closed by default |
| row D: essential paths | 16-944 | 412-504 | five path strips, 176 px each, gap 4 px |
| footer | 0-960 | 504-520 | hint line (ASCII, one sentence), no text input |

Group frames: 1 px `ft.dim` border, 11 px legend at top-left inside the frame.

## 3. Controls, ranges and ids

Existing controls keep their ids, ranges and defaults (from `kTrackParams`). Modern and planned
controls are marked.

| control (label) | param id | range | unit | taper | size 1x | colour token | state notes |
|---|---|---|---|---|---|---|---|
| Amount | `depth` | 0 to 100 | % | linear | knob 48 | `ft.legend` | default 60 |
| Range | `range` | 0.5 to 6.0 | dB | linear | knob 48 | `ft.legend` | default 4.0 |
| Speed | `speed` | 0.5 to 4.0 | x | log | knob 48 | `ft.legend` | default 1.00x, shown "%.2fx" |
| Open | `open` | 0 to 100 | % | linear | knob 48 | `ft.legend` | default 50 |
| Low limit | `low` | 30 to 16000 | Hz | log | knob 48 | `ft.legend` | default 30 Hz |
| High limit | `high` | 30 to 16000 | Hz | log | knob 48 | `ft.legend` | default 16000 Hz |
| Dynamics | `dynamics` | 0 to 100 | % | linear | knob 48 | `ft.legend` | default 30 |
| A/B match | `match` | off / on | toggle | stepped | switch 32 | `ft.accent` when on | default off |
| Level match | `level_match` | off / on | toggle | stepped | switch 32 | `ft.accent` when on | default on; absent in old state = off |
| Low cut | `low_cut` | off / on | toggle | stepped | switch 32 | `ft.accent` when on | default on |
| Low cut frequency | `low_cut_hz` | 20 to 120 | Hz | log | knob 36 | `ft.legend` | default 30 Hz |
| Target | `target` | Profile / File | choice | stepped | segmented 2 | `ft.accent` | default Profile |
| Profile (role) | `profile` | choice list, see 4.2 | choice | stepped | drop-down 240 x 32 | `ft.legend` | index stored; ids never reordered |
| **Engine** (Modern) | `engine` | Classic (0) / Modern (1) | choice | stepped | segmented 200 x 32 | `ft.accent` on selected | port default Classic; new insert sets Modern (S1); not automatable |
| **Body** (Modern) | `body` | 0 to 200 | % | linear | knob 56 | `ft.legend` | new instance 100; absent in old state = 0 |
| **Bite** (Modern) | `bite` | 0 to 200 | % | linear | knob 56 | `ft.legend` | same as Body |
| **Smash** (Modern) | `smash` | 0 to 200 | % | linear | knob 56 | `ft.legend` | same as Body |
| **Space** (Modern) | `space` | 0 to 200 | % | linear | knob 56 | `ft.legend` | same as Body |
| **Learn** (Modern) | none (action) | - | - | - | button 112 x 32 | `ft.accent` | one undo step; see 5 |
| **Bias 1-6** (Modern, PROPOSED) | `learn_bias_0` to `learn_bias_5` | -6.0 to +6.0 | dB | linear | readout bar 64 x 96 | `ft.accent` above 0, `ft.warn` at the limit | read-only in v1; written only by Learn |
| **Path on** (Modern, PROPOSED) | `paths_on` | bit per path kind | toggle | stepped | switch 32 | `ft.accent` | default on for a new Modern instance; absent = off (v2 sound) |
| **Path level** (Modern, PROPOSED) | `path_<kind>_level` | -12.0 to +6.0 | dB | linear | fader 120 x 16 | `ft.legend` | default 0 dB; disabled until the contract adds it (section 9) |

Read-only values (not params): latency (samples and ms), path meters (dB), gain
reduction, ECO lamp, gated-off flag. Sources in section 7.

Macro note: the merged code (`macros.h`, `FIN_MACRO_PARAM`) gives the macros a 0 to 200 %
range with 100 % as the new-instance default. The request for this spec asked for 0 to 100 %;
the code is the contract, so the spec follows it. A 100 % ceiling would take away the boost
the macro exists for. Owner decision needed only if the 0 to 100 % wording was intended.

## 4. Modern controls in detail

### 4.1 Engine selector (`engine`)

- A two-segment switch, labels **Classic** and **Modern**, the lit segment in `ft.accent`.
- Always visible in the title strip area, row A. The engine badge (title strip, right) repeats
  the running engine in text ("Classic" in `ft.dim`, "Modern" in `ft.accent`), so the
  running engine is never only a colour.
- Switching is explicit: a click on the other segment; one undo step; no drag, no lane.
- Default: a session state without the key opens as **Classic** (port default); a new insert
  is created **Modern** with the key set explicitly (S1). The editor never changes the engine
  by itself.
- Classic: the Modern-only controls (4.3 to 4.6, Learn, Profile entries marked Modern) stay
  visible but greyed to 50 % and are not focusable. They are not removed.

### 4.2 Role / profile selector (`profile`)

- Drop-down, 240 x 32, grouped in the list by the groups Drums, Bass, Guitars, Vocals, Keys,
  Bus (plan section 2). Existing track profiles keep their index: Vocal 0, Electric guitar 1,
  Acoustic guitar 2, Bass 3, Drums 4, Keys 5, Strings and pads 6.
- New role profiles are appended to the list; the index is stored, so no entry moves.
- PROPOSED default for the choice space: one list. On Classic only the seven classic entries
  are selectable; Modern role entries show greyed. On Modern all entries are selectable. The
  contract (S0) confirms this, because the descriptor choice list is shared by both engines.
- A profile gated off (4.7) shows with a `ft.warn` tag "gated off" and cannot be chosen.

### 4.3 Macros (`body`, `bite`, `smash`, `space`)

- Four knobs 56 px, centred in group "PATHS" at x centres 80, 216, 352, 488 (y centre 300).
- Legend under each: name, then the value "100 %" in `ft.dim`.
- Each macro scales the paths that answer to it: Body the body and sub paths, Bite the punch
  and presence paths, Smash the smash paths, Space the cosmetic room and body paths.
  The mapping comes from the profile data; the knob only sets the macro.
- Range 0 to 200 %, default 100 %, double-click resets to 100 %. Shift-drag fine step.

### 4.4 Learn button and bias readouts

- **Learn** button, 112 x 32, `ft.accent` label `ft.paper`. Runs layer-1 measurement on the
  selected region, then writes the visible params as one undo step.
- While running: the button reads "Learning" and the progress bar in row A fills; a Cancel
  action replaces Learn. Cancel writes nothing.
- When done: the six bias readouts update and a "what Learn moved" line lists the changed
  params by their labels, at most three lines, the rest as "and N more".
- Undo after Learn restores the previous params exactly (plan section 6 acceptance).
- Six readouts (group "LEARN", x 560 to 944), each 64 px wide, a centre-zero bar from -6 to
  +6 dB, value text under it, band name under that. Band names PROPOSED: Low, Low mid, Mid,
  High mid, Presence, Air (the S3 learn report decides the final bands; the ids
  `learn_bias_0`-`learn_bias_5` keep their order).
- Range -6.0 to +6.0 dB, step 0.1 dB. The bar turns `ft.warn` at the limit, when Learn hit the
  clamp.

### 4.5 Path meters and amount

- Row D: five essential paths, each a strip 176 x 92 px, in this order: Voice smash
  (`voice_smash`), Bass sub (`bass_sub`), Guitar sub (`guitar_sub`), Guitar punch
  (`guitar_punch`), Bass grit (`bass_grit`).
- Each strip: name (11 px, `ft.legend`), on-switch (32 px, `paths_on` bit), level meter
  (dB, 0 to -36 dB scale, `ft.accent` fill, read-only), level fader (PROPOSED, 120 x 16).
- A path the profile does not contain shows "not in this profile" in `ft.dim`; its switch
  and fader are disabled.
- Collapsed row (y 380-404): "Medium and cosmetic paths (5)", disclosure on click. Expanded,
  it shows the same strip shape for Snare punch (`snare_punch`), Drum smash (`drum_smash`),
  Guitar presence (`guitar_presence`) in one row, and Snare verb (`snare_verb`), Guitar body
  (`guitar_body`) in a second row, at the same strip size. Expanding pushes row D down; the
  editor scrolls, it does not resize the panel.
- Path names come from the profile data, not from the editor. The ids above are the ids
  of `path_kind_id()` in `plugins/native/finisher/src/modern/path_kinds.cpp`.

### 4.6 Eco indicator

- A lamp, 16 px, label "ECO", in the status line. Lit `ft.accent` when the running profile
  uses its eco variant (no oversampling, Saturator in place of Neural Tube; plan A.6).
- Unlit `ft.dim` when the full variant runs. Not a param; read-only status (section 7).
- Tooltip, one line: "Eco variant: lower CPU, same role, small colour change."

### 4.7 Gated-off state

- A profile over CPU class C with no eco variant that meets the class is gated off (plan A.6,
  ADR-0011 section 3.5). It is listed in the Profile drop-down with the `ft.warn` tag
  "gated off: over CPU class", not selectable.
- A session that already holds a gated-off profile shows the status-line notice in `ft.warn`:
  "gated off: over CPU class C". Default behaviour (DSP decision, dsp-engineer confirms in S1
  bench): the instance passes its input through, latency kept, and says so. The editor
  never hides the notice.

## 5. States and behaviour

| state | engine | visible | greyed | notes |
|---|---|---|---|---|
| Classic (old session, default) | Classic | title, row A (Profile classic entries), row B, footer | Modern controls (Engine stays selectable), Learn, macros, bias, paths | the frozen sound; nothing moves |
| Modern (new insert) | Modern | everything | none | Learn and paths live |
| Modern, Learn running | Modern | progress bar, Cancel | Profile, Engine, macros | no param writes until done |
| Modern, gated profile | Modern | notice `ft.warn` | gated entry | pass-through per 4.7 |
| Eco lit | either | ECO lamp `ft.accent` | none | status only |

Hidden is not used for Modern-only controls on Classic (greyed, not removed). Engine switch is
always enabled.

## 6. Accessibility labels

Every control has a text label that a screen reader reads; the colour is never the only
signal. Labels (ASCII, as shown):

- Engine: "AS Track Finisher engine, Classic or Modern, currently {Classic|Modern}".
- Profile: "Role profile, {name}, {n} of {total}; gated off entries marked".
- Amount / Range / Speed / Open / Low limit / High limit / Dynamics: "{legend}, {value}".
- Macros: "Body macro, {value} percent, 0 to 200".
- Learn: "Learn, measure the selected region and move the bias" / while running "Learning, {n} percent, cancel".
- Bias readout: "{band} bias, {value} dB, limit -6 to +6".
- Path strip: "{name} path, {on|off}, level {value} dB, {in profile | not in this profile}".
- ECO lamp: "Eco variant running" or "Full variant running".
- Gated notice: "Gated off: this profile is over its CPU class".
- Disclosure: "Medium and cosmetic paths, {collapsed|expanded}, {n} paths".

Keyboard: Tab order follows the rows top to bottom, left to right; Enter on Learn starts
it; Escape cancels a Learn run; arrow keys step a knob by 1 % (shift 0.1 %).

## 7. Sources of the read-only values (must exist before S5)

| value | source | status |
|---|---|---|
| running engine | `engine` param | exists (merged) |
| macro values | `body`, `bite`, `smash`, `space` | exist (merged) |
| bias readouts | `learn_bias_0`-`_5` | PROPOSED; S0 contract, S3 writes |
| path meters | per-path meter ids in the descriptor | PROPOSED; S1 path runner |
| ECO lamp | eco flag of the running profile | PROPOSED; a read-only status field |
| latency | the path latency alignment result | PROPOSED; read-only status field |
| gated-off flag | the profile data (`quality.json` class per profile) | PROPOSED; S1 bench |

## 8. Build notes for the engineers

- `ui-engineer` (S5): bind the existing ids as listed in section 3; add the Modern ids only
  after S0 has merged them. A control whose id is PROPOSED is drawn disabled and marked.
- Editor test: drive every new control and assert its param; Learn then undo restores the
  previous params exactly (plan section 6).
- `dsp-engineer`: the gated-off behaviour (4.7) and the path level range (-12 to +6 dB) are
  defaults to confirm in the S1 bench; the path level param needs a contract amendment.
- `visual-designer` (this spec) has no code. No file under `ui/` or `plugins/` is written
  by this spec.

## 9. Unverified

- Font metrics and the 960 x 520 fit for the Modern controls (not rendered; layout is a plan).
- HiDPI and scaling at 1.5x and 2x (not checked).
- GPU cost of any texture: none planned (vector shapes only).
- The per-path level fader and the learn/path/eco/latency params are not in
  `param_tables.cpp` yet; their ids and ranges are PROPOSED until S0 merges.
- The `help/finisher_track.json` text for the Engine control says Modern "still sounds
  exactly like Classic"; that is stale once Modern profiles ship and is not changed here.
