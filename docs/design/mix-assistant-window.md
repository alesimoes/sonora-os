# Mix Assistant window - visual spec (claude.assistant, slice D1)

> Amended by ADR-0332 (R1, 2026-11-21): the API key row, its Replace/Remove
> controls and the key texts below, and the TLS text, no longer exist. Sonora
> holds no key and has no network code; this page is kept as written for the
> rest of the layout.

Plan: `planning/plans/claude.assistant.md` (sections 1, 2, 6, 8). Decisions:
`brain/decisions/ADR-0307-mix-assistant-wire.md` (wire, protocol 106, TLS
policy), `brain/decisions/ADR-0155-claude-assistant-contract.md` (opt-in, what
is sent, the reasons). Insert panel: `brain/decisions/ADR-0304-generic-insert-panel-layout.md`.
Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`.

The plan's section 2 names `docs/design/mix-assistant.md`. This file is the
window and Settings spec under the name the slice was given; the plan's name
is not used anywhere else.

Text only: no image is committed (owner, 2026-11-13). Everything here is an
original drawing: no photo, screenshot, icon or font file is added, so there is
no new licence to note. Fonts are the theme's own (`Theme.fontFamily`, see
`ui/qt/src/theme.h`). Sizes are px at 1x; 1 dp = 1 px at 1x. The badges and the
status line are drawn with rectangles and text: no logo, no mark, no bitmap.

This is not a faceplate: the window is a list and a form. The look follows the
Insert panel (ADR-0304) and the Preferences window, so it sits beside them as
one family.

The unit is the **Mix Assistant**. The source names are `Native` and `Claude`.
`Claude` is the name ADR-0155 and ADR-0011 already decided for the optional
layer (see section 13, open question 12). No brand, model, artist or song name
appears in any string, tooltip or example.

## 0. What the window promises (help text, shown on Help)

> The Mix Assistant proposes changes to gain, pan, sends and buses. Native
> planners run on this machine and always answer. Claude is optional: it runs
> only when you turn it on in Settings and store a key, and it sees track and
> insert names, measurements and the session's structure, never audio. Every
> step is a diff you check; Apply makes one undo step; nothing changes until you
> press Apply. A missing Claude answer says why.

## 1. Layout

Window: default 456 x 640 (the insert panel's default width, `kPanelDefaultWidth`);
width clamped to 360..720 (`kInsertPanelMinWidth`, `kInsertPanelMaxWidth`); height
minimum 480. The intent block and the footer are fixed; the step list scrolls.

```
+------------------------------------------------------+
| Mix Assistant                                 [x]    |  header 36
+------------------------------------------------------+
| WHAT DO YOU WANT?                                    |  overline 16
| [vocal forward, drums wider, less mud___] [Suggest]  |  field 28, button 88 x 28
| Scope [ All        v]  Style [ Auto       v]         |  drop-downs 120 x 24 and 140 x 24
| Native planners run on this machine.                 |  status 20
+------------------------------------------------------+
| NATIVE                                    3 steps    |  overline 16
| [Native]  Lower the reverb send on Vox          [x]  |  step header 24
|   Reverb takes 2 dB of the vocal's mud.              |  reason 16 per line
|   Track Vox     send      -6.0 dB -> -9.0 dB         |  diff row 20
|   Bus Reverb    gain      -2.0 dB -> -4.0 dB         |  diff row 20
| [Native]  Pan the guitars 30 % left and right   [x]  |
|   ...                                                |
| ! Claude is off (Settings)                           |  line 20, caution
|                                                      |
| CLAUDE                                    asking...  |  overline 16, spinner 16
| [Claude]  Lift the vocal 1.5 dB             [ ]      |  step header 24
|   Track Vox     gain      -1.5 dB -> 0.0 dB          |  diff row 20
+------------------------------------------------------+
| 1 of 4 steps checked         [Cancel]  [Apply (1)]   |  footer 40
+------------------------------------------------------+
```

The Claude group is drawn only when a Claude request was made. The unavailable
line sits directly under the native group, whenever Claude cannot answer
(section 5), and is absent when Claude has answered. Native steps are never
hidden by a Claude problem.

## 2. Parts and sizes

| Part | Size px at 1x | Content and rule | Colour tokens |
|---|---|---|---|
| Window | 456 x 640 default; 360..720 x 480 min | `Theme.window` behind; panel-width grid of ADR-0304 | `window`, border `borderStrong` 1 px, radius `kRadius` 4 |
| Header | full x 36 (`kBarHeight`) | title `Mix Assistant` at `kTextTitle` 15; close button 24 x 24 | fill `panel`, title `text`, close `textSecondary` |
| Intent block | full x 80 | overline, field row 28, scope row 24, status row 20 (gaps `space1` 4) | block `panel` |
| Intent overline | full x 16 | `WHAT DO YOU WANT?` at `kTextOverline` 9, upper case | `textTertiary` on `panel` |
| Intent field | fill x 28 (about 336 at 456) | one line; `Enter` runs Suggest; 1 px `borderSubtle`, focus ring 1 px `accent` outside | well `sunken`, text `text` 13, placeholder `textTertiary` |
| Suggest | 88 x 28 | label `Suggest` at `kTextSmall` 11; primary (lit when idle) | fill `accent`, label `textOnAccent` (8.3:1), disabled fill `raised`, label `textTertiary` |
| Scope drop-down | 120 x 24 | five choices, section 4 row 3; a list over the window | fill `raised`, text `text`, border `borderSubtle` |
| Status row | full x 20 | one sentence, `kTextSmall` 11, see section 6 | `textSecondary`; warnings `caution` |
| Group overline | full x 16 | `NATIVE` / `CLAUDE` at `kTextOverline` 9; count or `asking...` right-aligned | `textTertiary` |
| Step card | full x 24 header + reason + diff rows, padding `space2` 8 | separated by a 1 px `borderSubtle` line; no card fill | fill `panel` |
| Source badge | 56 x 16, radius `kRadiusSmall` 2 | label at `kTextCaption` 10; section 3 | per section 3 |
| Step checkbox | 16 x 16 drawn, hit 24 x 24 | checked: fill `accent`, tick `textOnAccent`; unchecked: 1 px `borderStrong` | as stated |
| Step title | fill x 16 | `kTextBody` 13, one line, elided with tooltip | `text` |
| Step reason | fill x 16 per line, max 2 lines | `kTextSmall` 11; then elided with tooltip (the ADR-0304 name rule) | `textSecondary` |
| Diff row | full x 20 | section 4 row 5; `Theme.space1` gap between columns | subject `text`; field, before `textSecondary`; arrow `textTertiary`; after `text` |
| Spinner | 16 x 16 | vector arc, 1 turn per 1.2 s, drawn by the item (no texture) | arc `accent` on `panel` |
| Unavailable line | full x 20 (wraps to 32) | a 2 px left rule, then the reason text `kTextSmall` 11 | rule `caution`, text `caution` (8.6:1 on `panel`) |
| Footer | full x 40 | left count `2 of 8 steps checked`; right Cancel 88 x 28, Apply 88 x 28 | fill `panel`, count `textSecondary`, Cancel fill `raised` label `text` |
| Cancel (in a group) | 88 x 24 | ghost; only while a request is in flight | fill `raised`, label `text` |

Minimum hit target 24 px everywhere (the checkbox is drawn at 16, hit at 24).
Vertical rhythm: `Theme.space2` (8) between blocks, `Theme.space1` (4) inside.

## 3. Source badges

Every step carries exactly one badge: the step's source, not its planner.

| Badge | Fill | Border | Label | Meaning |
|---|---|---|---|---|
| Native | `raised` | 1 px `borderStrong` | `Native` at `kTextCaption` 10, `textSecondary` (6.3:1 on `raised`) | a native planner (ADR-0045) produced it |
| Claude | `assistantClaudeFill` `#234646` (new, section 10) | 1 px `accent` | `Claude` at `kTextCaption` 10, `text` (8.6:1 on the fill) | the Claude reply produced it, after the reply parser accepted it |

The badges use no logo, no icon and no colour meaning beyond the source. The
Claude badge does not use `accent` as a fill, because `accent` means selection
and focus across the app.

## 4. Controls

Parameter id is the wire field or the setting key. A step's member is one
`model::Operation` shown as one diff row, so ranges are the model's
(`common/model/include/sonora/model/model.h`, `kMinGainDb`, `kMaxGainDb`) and
the reply parser's (`assistant/src/core/reply_parser.cpp`).

| # | Control | Parameter id | Range | Unit | Taper | px at 1x | Colour tokens |
|---|---|---|---|---|---|---|---|
| 1 | Intent field | none sent as a parameter; text goes in `FeatureBundle.intent` (Claude request only) | 0 to 300 characters (proposed, open question 5); valid UTF-8 | text | n/a | fill x 28 | well `sunken`, text `text`, placeholder `textTertiary` |
| 2 | Scope drop-down | `which` in `mix.plan.propose`: `gain`, `buses`, `parallel`, `space`, `all` | five choices; default `all` | label: All, Gain, Buses, Parallel, Space | n/a | 120 x 24 | fill `raised`, text `text` |
| 2b | Style drop-down | `style` after `which` in `mix.plan.propose` (ADR-0336); sent only when Scope is All or Space | Auto, Tight Room, Warm Plate, Wide Hall, Dark Chamber, Slap and Echo; default Auto (id empty) | label | n/a | 140 x 24, dimmed to 40 % for other scopes | fill `raised`, text `text` |
| 3 | Suggest | commands `mix.plan.propose` and, for Claude, `mix.features` | one press = one native request + at most one Claude request | n/a | n/a | 88 x 28 | fill `accent`, label `textOnAccent` |
| 4 | Step checkbox | the step id, e.g. `gain.3` (stable within one reply) | checked 1, unchecked 0; default: Native checked, Claude unchecked (open question 2) | n/a | n/a | 16 x 16 in 24 x 24 | checked `accent`, tick `textOnAccent`; border `borderStrong` |
| 5a | Diff row: track gain | `set_track_gain` `gain_db` | -144.0 to +24.0 | dB, one decimal; at or below -144.0 shows `-inf` | linear in dB | row 20 | subject `text`, before `textSecondary`, after `text` |
| 5b | Diff row: track pan | `set_track_pan` `pan` | -1.00 to +1.00 | % of travel: `L 30`, `C`, `R 30` | linear | row 20 | as 5a |
| 5c | Diff row: send | `set_send_level` `level_db` | -144.0 to +24.0 | dB, one decimal | linear in dB | row 20 | as 5a |
| 5d | Diff row: bus gain | `set_bus_gain` `gain_db` | -144.0 to +24.0 | dB, one decimal | linear in dB | row 20 | as 5a |
| 6 | Apply | command `mix.plan.apply`: `base_revision` + checked members | 1 to 256 members; disabled at 0 | label `Apply (n)` | n/a | 88 x 28 | fill `accent`, label `textOnAccent` (8.3:1); disabled fill `raised` |
| 7 | Cancel (footer) | none; drops the result of a request in flight | n/a | n/a | n/a | 88 x 28 | fill `raised`, label `text` |
| 8 | Cancel (Claude group) | none; drops the Claude result only | n/a | n/a | n/a | 88 x 24 | fill `raised`, label `text` |
| 9 | Unavailable line | `Unavailable` enum, section 5 | one reason | text | n/a | line 20 | rule and text `caution` |
| 10 | Settings: Use Claude | `AssistantSettings::enabled` | off (false) by default | on / off | n/a | switch 40 x 22, knob 16 | on fill `accent`, off fill `raised`, border `borderStrong`, knob `text` |
| 11 | Settings: API key | `KeyStore` (`$XDG_CONFIG_HOME/sonora/assistant.key`, mode 0600) | any non-empty text, trimmed; no format check here (the API decides) | masked text | n/a | field 260 x 24 | well `sunken`, text `textSecondary` |
| 12 | Settings: Replace / Remove | key store write / delete | n/a | n/a | n/a | 72 x 24 each | fill `raised`, label `text` |
| 13 | Settings: Model | setting key `assistant.model` (proposed, named by ui-engineer in U1) | 1 to 64 characters | text | n/a | field 260 x 24 | well `sunken`, text `text` |
| 14 | Settings: What is sent | none; opens the sheet of section 8 | n/a | n/a | n/a | 120 x 24 | fill `raised`, label `text` |
| 15 | Request size (sheet) | byte count of `build_request` | 0 to 65 536 bytes (`kDefaultMaxRequestBytes`) | KiB, one decimal, `of 64 KiB` | n/a | text line 16 | `textSecondary`; over the cap `caution` |
| 16 | Timeout | fixed, not a control | 30 s | seconds | n/a | n/a | n/a |

Controls 5a to 5d are read only: a diff row shows the change, never edits it.
The operator edits in the normal mixer after Apply, as one more undo step.

Clamp at the reply: a Claude value outside the range is refused with the whole
reply (ADR-0155 §4), so the window never draws an out-of-range value. A
Native value is in range by the planner's own rules.

## 5. Source badges and the unavailable line

The line under the native steps (or in the Claude group when a Claude request
was made) carries the `Unavailable` value. Every reason has its own text; a
missing Claude plan never reads as "Claude had nothing to say".

| `Unavailable` (ADR-0155) | Shown text (static, from `unavailable_text`, English) | When |
|---|---|---|
| `SwitchedOff` | `Claude is off (Settings)` | the switch is off (default); shown on every Suggest |
| `NoKey` | `Claude: no API key stored` | on, but no key in the store |
| `Offline` | `Claude: offline, native suggestions only` | no route to the API |
| `BadKey` | `Claude: the API refused the key` | 401 or 403 |
| `ApiError` | `Claude: API error, native suggestions only` | any other HTTP or transport failure; also the 30 s timeout |
| `TooLarge` | `Claude: session too large to describe` | the bundle does not fit 64 KiB even after the drops in ADR-0155 §3 |
| `BadReply` | `Claude: reply refused, native suggestions only` | the reply did not parse into an accepted plan |
| no TLS (not in the enum yet) | `Claude: this build has no TLS` (ADR-0307 §6 wording) | an https endpoint in a build without OpenSSL (open question 8) |

The unavailable line is `caution`, not `alarm`: it is information, and native
steps stay usable. `alarm` is for a hard Apply error (section 6, state S9).

## 6. States

Every state the window can show. Each row lists what the operator sees.

| State | Native group | Claude group | Status row (section 2) | Footer | Suggest |
|---|---|---|---|---|---|
| S1 Idle | none | none | `Native planners run on this machine.` | `0 of 0 steps checked`, Apply disabled | enabled |
| S2 Planning | spinner in status: `Planning...` | none | `Planning...` | Cancel enabled | disabled |
| S3 Claude pending | shown as soon as it arrives | `asking...` and a Cancel (88 x 24) | `Native ready. Waiting for Claude.` | Apply enabled for checked native steps | disabled until both return |
| S4 Both answered | shown | shown, badged `Claude` | none | Apply enabled for checked steps | enabled |
| S5 Claude unavailable | shown | none; the line of section 5 under the native group | none | as S4 | enabled |
| S6 Analysing | shown, partial | none | `Analysing 3 tracks, suggest again when done.` (`textSecondary`, not caution) | as S4 | enabled |
| S7 Nothing to change | `Native planners found nothing to change for this scope.` | as S4 | none | Apply disabled | enabled |
| S8 Stale on Apply | kept; checkboxes disabled | kept; disabled | `session changed, suggest again` (`caution`; the engine's `kMixPlanStale` text) | Apply disabled | enabled |
| S9 Apply refused (other) | kept | kept | engine message in `alarm` (5.5:1 on `panel`) | Apply enabled again | enabled |
| S10 Applied | cleared | cleared | `Applied 3 steps. Undo: Edit > Undo Mix Assistant` | `0 of 0 steps checked` | enabled |
| S11 Claude cancelled | shown | removed; no line (the operator chose it) | none | as S4 | enabled |
| S12 Engine without `mix.assist` | none | none | `The engine does not offer the Mix Assistant.` | none | hidden |

Notes on S2 and S3: a native request is local and fast; the spinner exists for
Claude's wait (up to 30 s, ADR-0307 §5). Claude's group keeps its own spinner;
the native group never waits for it.

Notes on S8: after a stale refusal the list is kept so the operator can see
what was refused; a new Suggest replaces it. A stale refusal is not an error
state: the session changed, so the plan is no longer true.

Notes on S10: after Apply the revision has moved, so the list is cleared rather
than kept. Keeping it would invite a second Apply against a stale base.

## 7. Behaviour

1. Suggest sends `mix.plan.propose` with the scope; the native list is drawn
   when it returns.
2. If Claude is on and a key is stored, the same press also calls
   `mix.features` and sends the request from a worker thread (ADR-0307 §5).
   The Claude group appears in S3 and fills when the reply is parsed.
3. Checkboxes change the Apply count only. Nothing is applied by a check.
4. Apply sends `mix.plan.apply` with `base_revision` and the checked member
   bytes. One press, one undo step labelled `Mix Assistant`.
5. Claude steps are converted by the interface into the same member bytes
   before Apply; the operator sees the diff rows, not the bytes.
6. A Claude step never shows an insert or plug-in change: only the four
   `kReplyOps` (track gain, track pan, send level, bus gain) can appear.
7. Cancel drops a result when it arrives; it does not abort a socket call the
   UI has already made. No background call: a request is one press.
8. Closing the window with a request in flight drops it the same way.

## 8. Settings > Assistant

Tab in Preferences (`PreferencesWindow.qml`, 440 px wide). The existing four
tabs are 96 px each; a fifth at 96 px would need 496 px, and the inner width is
416 (440 minus 2 x 12 padding). So all five tabs are 80 px: 5 x 80 + 4 x 4 gaps
= 416. The window keeps 440 wide (open question 6).

```
+----------------------------------------------------------+
| Preferences                                        [x]   |
| [Audio ][Session][Display][Editing][Assistant]           |  tabs 80 x 26
+----------------------------------------------------------+
| USE CLAUDE                                    [  off ]   |  switch 40 x 22
| Sends track and insert names and measurements, never     |  caption, 2 lines
| audio, plug-in parameters or file paths.                 |
|                                                          |
| API KEY                                                  |
| [sk-...x9Qa_______________________] [Replace] [Remove]    |  field 260 x 24
| Stored on this machine. Shown masked; never logged.      |
|                                                          |
| MODEL                                                    |
| [default model name_______________]                      |  field 260 x 24
|                                                          |
| [What is sent]                                           |  button 120 x 24
+----------------------------------------------------------+
```

Rules for the page:

- The switch is off on a fresh profile. While it is off no key is read and no
  transport is built (ADR-0155 §1). The page shows the line `Claude is off (Settings)`
  under the switch as the reason, not as a warning.
- With the switch on and no key, the page shows `Claude: no API key stored`
  under the key field.
- The key field shows `mask_key()` only: the first three characters, `...`,
  and the last four; a key of eight characters or fewer shows `****`. The field
  is read-only. The text colour is `textSecondary`, not `text`, so it reads as a
  stored value, not an input.
- Replace opens an input below the field: placeholder `Paste API key`, echo
  off, Enter saves, Escape cancels. Save clears the input at once and redraws
  the masked value. The key is never shown after save.
- Remove deletes the stored key at once, with no confirmation (one click
  reverses by pasting again; a key is cheap to replace). The field then shows
  `no key stored` in `textTertiary`.
- The key controls stay enabled with the switch off, so a key can be set
  before turning Claude on. The switch is the only thing that makes a request.
- The endpoint is fixed (ADR-0307 §6) and is not shown as a field. The sheet of
  this section says `HTTPS, certificate checked, fixed endpoint`.
- Switch label: `Use Claude (sends track and insert names and measurements, never audio)`.
  The plan's wording omitted insert names; the bundle sends them (open question 7).

### 8.1 What is sent (sheet, 416 x up to 320 px, over the page)

Opens from `What is sent`. It shows the exact body `build_request` builds from
the last Suggest's bundle, or from a dry run on the open session when no
Suggest has run. The key is never in the body and never on this sheet.

```
+--------------------------------------------------------+
| WHAT IS SENT                                  [x]      |
| Size 9.2 KiB of 64 KiB   HTTPS, certificate checked    |
| Key: never included                                    |
|  +--------------------------------------------------+  |
|  | {                                                |  |  well 416 x 200,
|  |   "intent": "vocal forward, ...",                |  |  scroll, kTextSmall 11
|  |   "sample_rate": 48000, "base_revision": 412,    |  |
|  |   "tracks": [ { "id": 3, "name": "Vox", ... } ]  |  |
|  |   ...                                            |  |
|  +--------------------------------------------------+  |
| Not sent: audio, plug-in parameter values, file paths. |
| [Close]                                                |
+--------------------------------------------------------+
```

- The well is a read-only scrolling view of the body text, at `kTextSmall` 11,
  with no wrap (a horizontal scroll), fill `sunken`, text `textSecondary`.
- A dry run builds the bundle without a Claude request. It never calls the
  network, so opening the sheet is always free.
- Over 64 KiB the size line turns `caution` and reads `Too large: Claude would
  not be asked`; the body shown is the reduced one, as ADR-0155 §3 says.
- The footer line `Not sent:` is fixed text, always present, in `textSecondary`.

The sheet must list the same things the bundle holds. The categories, for the
help text and for review:

- Sent: the intent typed in the Mix Assistant field; the sample rate and the
  session revision; for each track its id, name, channel count, gain, pan, mute
  state, insert display names, sends (id, bus, level, pre or post fader) and its
  measurements (integrated loudness, true peak, loudness range, crest,
  correlation, ten band levels, `measured` flag); the same for each bus (id,
  name, gain, insert display names).
- Not sent: audio of any kind; plug-in parameter values; file or media paths;
  the key; the output of any engine process other than the analysis cache.

## 9. Keyboard and focus order

| Key | In the window | Reason |
|---|---|---|
| Enter (in the intent field) | runs Suggest | the field is the first thing focused |
| Ctrl+Return | Apply, when enabled | `return` alone is transport return-to-zero in both keymaps; Ctrl+Return is free in `protools.json` and `logic.json` |
| Escape | cancels a request in flight; otherwise closes the window | the first press cancels, so a stray Escape never discards a finished plan |
| Tab | moves through the focus order below | |
| Up, Down | move between step headers | |
| Space (on a step) | toggles its checkbox | the window takes the key; the transport does not play |
| Space (in the field) | types a space | the field takes the key first |
| Ctrl+Z (in the field) | undoes the text | |
| Ctrl+Z (elsewhere) | session undo (`edit.undo`) | the window does not consume it; the session's undo may run while the window is open. Noted, not changed |

Focus order: intent field, scope, Suggest, the Native steps in order, the Claude
group's Cancel (when shown), each Claude step, Cancel, Apply.

Settings page: switch, Replace, Remove, model field, What is sent. Enter in the
replace input saves; Escape cancels it.

Focus ring: 1 px `accent` outside the control. No global shortcut is added for
the window; `Window > Mix Assistant` has no key in the keymaps (open question 11).

## 10. Colour tokens and themes

The window reuses the existing tokens. One token is new (for `ui/qt/src/theme.h`,
exposed through `theme_object.h`, named by the ui-engineer as `assistantClaudeFill`):

| Token | Meaning | Modern (dark) | Classic (dark) | Text on fill |
|---|---|---|---|---|
| `assistantClaudeFill` | fill of the Claude badge: `accent` at 25 % over `panel` | `#234646` | pending the theme switch (section 11) | `text` `#e8ebef`, 8.6:1 |

Reused tokens (no new value): `window`, `panel`, `raised`, `sunken`,
`borderSubtle`, `borderStrong`, `text`, `textSecondary`, `textTertiary`,
`textOnAccent`, `accent`, `caution`, `alarm`.

Contrast, as computed (WCAG ratio, from the table of `theme.h` values):

| Pair | Ratio | Use |
|---|---|---|
| `text` on `panel` | 14.1:1 | step titles, header |
| `textSecondary` on `panel` | 7.3:1 | reasons, field labels |
| `textSecondary` on `raised` | 6.3:1 | Native badge label |
| `textTertiary` on `panel` | 4.5:1 | diff arrow, placeholder, overlines; never on `raised` |
| `text` on `assistantClaudeFill` | 8.6:1 | Claude badge label |
| `caution` on `panel` | 8.6:1 | unavailable line, stale line |
| `alarm` on `panel` | 5.5:1 | hard Apply error only |
| `accent` on `panel` | 7.6:1 | focus ring, spinner |
| `textOnAccent` on `accent` | 8.3:1 | Apply, Suggest, checked box |

The modern column is the only one with values. The classic column is computed
when the theme switch lands; no classic palette exists in code yet (the same
gap `tone-match.md` section 7 records). Until then both themes use the modern
values, and the window must not be shipped as classic before the palette is
drawn.

## 11. Widths and breakpoints

| Window width | Layout |
|---|---|
| 360 (min) | scope drops to its own row under the intent; diff subject column takes the rest, min 120; reasons wrap to 3 lines before elide |
| 456 (default) | as the drawing in section 1 |
| 720 (max) | scope and status share one row; diff field column 96, before and after 96 each |

Diff row columns, right to left: after (readout, never elided: the column grows
up to 96 px for the widest readout shown, then the text shrinks to 10 px, as
ADR-0304's `insertCellMax` rule), arrow 16, before (same rule), field 72,
subject (the rest, min 120; elided with tooltip). The field column names the
member in words: `gain`, `pan`, `send`, `bus gain`. The wire name is never shown.

Step order: by the session's track order (the order of the mixer), not by the
planner's order. The operator scans the session top to bottom.

## 12. Integration with the insert panel (ADR-0304)

- The window's panel-width grid is the insert panel's: default 456, 360..720,
  set by the same kind of drag and remembered per the `PanelSettings` pattern.
  Its width is an interface preference, not session state; it does not reset
  when a session opens.
- The overline and the folding heading follow `InsertParamSection`'s look: a
  heading row with the count on the right; the Claude group can fold, its
  state remembered per window (not per session).
- The readout rule for diff rows is ADR-0304's (section 11).
- Token names follow the insert panel's: `insertCellMin` 88 (the Suggest and
  Apply width), `insertCellMax` 132 (the widest readout cell), and the 24 px
  minimum hit target of the cells.

## 13. Open questions (each with the recommended default)

| # | Question | Recommended default |
|---|---|---|
| 1 | Claude badge colour | `assistantClaudeFill` `#234646` with a 1 px `accent` border; `accent` is not the fill (it means selection). |
| 2 | Are steps checked by default? | Native steps checked; Claude steps unchecked. Nothing from Claude is pre-applied. |
| 3 | Scope drop-down: keep it? | Keep, default `All`. ADR-0307's `which` argument exists, and the plan's list has no scope. |
| 4 | Does the native planner read the intent? | No. Only the Claude request carries it. The help text (section 0) says so. |
| 5 | Intent length | 300 characters, a UI limit (no cap in code yet; `kMaxText` is the reply label's cap). The 64 KiB request cap still applies. |
| 6 | Preferences width with five tabs | Keep 440; tabs 80 px. Widening to 520 is the alternative if the tab labels crowd. |
| 7 | Switch label | Add insert names to the label (as written in section 8). The plan's wording omitted them, though the bundle sends them. |
| 8 | No-TLS reason is not in `Unavailable` | Add a value (for example `NoTls`) through the architect as a contract amendment (ADR-0307 §6 says "returns `Unavailable`"). Until then the line maps to `Offline` and the wording is not shown. |
| 9 | Default model name | Named by ui-engineer in U1 (the plan leaves it open). The field takes up to 64 characters. |
| 10 | Window after Apply | Stays open; list cleared (S10). Closing is the operator's choice. |
| 11 | Shortcut for the window | None added. Keymaps are not touched by this slice. |
| 12 | The source label `Claude` names a third-party provider | Keep it: ADR-0155 and ADR-0011 decided the name, and the badge needs a source. Owner ruling asked, because the rule forbids brands in strings (`.claude/rules/design-faceplates.md`). |
| 13 | Endpoint shown by name? | No. The UI says `fixed endpoint`; the name stays in the code, per ADR-0307 §6. |

## 14. Handoff

- **ui-engineer, U2 (`ui/qt/mix_assistant/`)**: sections 1 to 7, 9, 11, 12. The
  states in section 6 are the test list: each state is a fixture on the
  `FakeTransport`, the fake engine, or both.
- **ui-engineer, U3 (`ui/qt/settings/assistant_page.*`)**: section 8 and the
  sheet of section 8.1. The sheet calls `build_request` on the bundle; it never
  calls the transport.
- **ui-engineer, U1 (`ui/qt/assistant/`)**: the reasons of section 5 come from
  `unavailable_text()` verbatim; the line never invents text. The 30 s timeout
  maps to `ApiError`.
- **ui-engineer**: the new token `assistantClaudeFill` (section 10) in
  `theme.h` and `theme_object.h`.
- **architect**: open question 8 (`NoTls`) and question 7 (switch label) are
  decisions for the contract and the plan; the spec follows whichever is taken.
- **tester (T1)**: the list in section 6 and the key rules of section 8
  (key never in a body, a log, or the sheet; the mask shape) are the QA set.

## 15. Unverified

- Font metrics: the widths above assume Inter, with DejaVu Sans as the fallback.
  Neither is measured on the appliance; a wider fallback can wrap a reason to a
  third line at 360 px.
- Contrast values are computed from the `theme.h` hex values, not read off a
  render. The classic column is not computed (section 10).
- DPI scaling: all sizes are at 1x; the layout is not checked at 1.5x or 2x.
- Render cost: no texture is added. The spinner and badges are vector items;
  their cost in the UI process is not measured.
- Wrap and elide of a long track name in the diff subject: the rule is
  ADR-0304's and is not re-tested for this window.
- Real Claude reply size and latency: the plan's FINAL-ACCEPTANCE run.
