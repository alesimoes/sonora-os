# Plan: loudness-reference-curve - AS Loudness: reference curves, live difference, which bus is responsible

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-31
ADR: `brain/decisions/ADR-0419-reference-curve-and-bus-shares.md` (binds every
slice; the number and protocol 135 are to be confirmed by the coordinator).
Binds: ADR-0354 (amends it), ADR-0272 (spectrum on a control-side thread),
ADR-0007, CLAUDE.md real-time rules.
Owner, 2026-12-31: load reference music in the loudness tool to adjust the
mix, the average curve updating as it plays; "this chart is what we need, it
can say which buses are in excess". Chart:
`uofend-oficial/Bounced Files/frequencias_instrumentos_2026-12-31.png`.

Base: `origin/main`. The architect's checkout was 506 commits behind it;
every slice starts from a fresh branch of `origin/main`.

## 0. Already exists

| Piece | Where | Used how |
|---|---|---|
| AS Loudness window, one-strip loudness tap, scope ring | `ui/qt/qml/loudness/`, `ui/qt/src/loudness/`, `engine/core/monitor_tap.*` | hosts the new view; tap pattern copied. Its scope ring is unfiltered 12 kHz picking, unusable for spectra |
| One reference file, 27 bands 40 Hz-16 kHz, offline, no buses | `MasterDiagnosis.qml`, `MasterTargetBlock.qml`, `sonora-analyze master` | stays as is; not reused for the chart (offline bounce, fixed bands) |
| Reference path field, drop, Browse dialog, WAV/MP3 reading | `MixBalanceTarget.qml`, `MixBalanceWindow.qml`, `AudioFileReader`, `ui_tone_match::probe_reference` | same interaction and reader |
| Pre-fader per-track bounce | `ui/mix_balance` renderer | not used: offline and per track |
| Engine spectrum on a control thread | `engine/control/plugin_graphs.h` (ADR-0272) | precedent; mono and per insert, so not reused |
| Real FFT, matching-filter maths | `common/dsp/fft.h`, `common/spectral_match` | the new curve maths lives beside the latter |
| Master auto-correction toward a reference | AS Tonal Trim | unrelated to this view; not touched |

## 1. Goal and user experience  (architect)

In AS Loudness a header switch picks **Meters | Reference**. In Reference:

1. Add up to 8 references: typed path, drop, or Browse (WAV/BWF/MP3). Each row
   shows name, length, on/off, remove. A refused file says why.
2. Press play. Three plots on one log axis, 30 Hz-15 kHz:
   - **Curves**: average of the enabled references and the mix, level matched,
     with "matched by +x.x dB".
   - **Difference** (mix minus references): excess red, deficit blue, strong
     from 1.5 dB; up to 8 regions labelled `526 Hz +3.4 dB  Guitars 62%`.
   - **Who occupies each frequency** (slice 2): stacked % per source.
3. The mix curve is the **average since Reset**; a toggle shows **Last 10 s**.
   Updates about 4 times a second while the transport rolls.

Definitions (all in `common/spectral_match`, so tests and UI cannot differ):
- Grid: 109 points, `30 * 2^(i/12)` Hz. Each point is the power in a 1/3-octave
  window around it. FFT 16384, Hann, 50 % overlap.
- Power is `|L|^2 + |R|^2`, never a mono sum (owner's hard-panned guitars).
- Frames where the reference file (or, live, the pre-master sum) is below
  -70 dBFS RMS are skipped. Live: the same frames for every source.
- Level match: median of (mix - reference) over 150 Hz-5 kHz is removed.
  References: each normalised by its own median there, then the dB values are
  averaged, each song with equal weight.
- **Mix curve** = the Master tap (after Master inserts and fader: what you
  hear, against finished records). **Shares** = before the Master chain.
- **Source** = anything that feeds the Master sum directly: a bus, an aux
  return (reverb is its own source) or a track routed straight to Master.
  Post-fader, post-pan, after mute. Nested buses count inside their top bus.
- Region: contiguous points with |difference| >= 1.5 dB, at least 2 points.
  Named by the source with the most power in it; if it holds under 40 %, the
  two largest. The label means "occupies most of this band", not proven cause.
- Chart shows the 5 largest sources; the rest are "Other".

States said in words, never drawn as data: no reference; nothing played yet;
paused (stopped / a bus or track is soloed / recording); engine offline; more
than 31 sources (curves still shown, shares refused: "route tracks into
buses"); blocks dropped (count).

Out of scope: listening to / A-B of references, auto EQ from this view, click
to open an EQ, region of a reference, export, phone client, mid/side curves,
the Master Assistant.

Acceptance: section 8.

## 2. Design  (visual-designer, inside slice 1C)
Extend `docs/design/loudness-monitor.md` with the Reference view: layout at
760x520 minimum and 920x620 default, colours (Theme tokens; per source the
track/bus colour), labels that do not overlap (the offline chart's do at
31 Hz), all states of section 1. N/A for a separate agent: the owner's chart
is the layout reference.
Acceptance: review against `.claude/rules/design-faceplates.md`.

## 3. Contracts and integrations  (PR 0, merged first)
- `contracts/api/include/sonora/api/balance_analysis.h` (new):
  `SetBalanceAnalysis{enabled}`, `ResetBalanceAnalysis{}`, event
  `BalanceSpectra{generation, frames, state, dropped_blocks, master[109],
  sources[<=31]{kind, strip_id, power[109]}}`. Values are cumulative mean
  power since reset; `frames` lets a reader difference two events ("Last
  10 s"). `state`: Running, Stopped, PausedSolo, PausedRecording,
  TooManySources. `generation` changes on every reset. Sent at about 4 Hz,
  only while enabled.
- `messages.h` / wire: protocol 135. Decode refuses wrong lengths and
  non-finite or negative power.
- `common/spectral_match/{include/.../band_curve.h, src/band_curve.cpp}`
  (new, neutral, no I/O): grid, stereo power accumulator, reference average,
  level match, difference, regions, shares and naming.
- `tools/module-deps.allow`: `engine/control -> common/spectral_match`,
  `ui/qt -> common/spectral_match`.
- Fake: scripted `BalanceSpectra` source for UI tests.
- State block layout and session format: unchanged.
Reserved numbers: ADR-0419, protocol 135 (main is at 134).
Acceptance: wire round-trip and refusal tests; `band_curve` tests of section 7.

## 4. DAW core  (rt-engineer)
**1A, engine tap (slice 1, built for all 32 slots at once).**
- `engine/core/{include/sonora/balance_tap.h, src/balance_tap.cpp}` (new).
  Slot 0 Master, 1-31 sources. All memory at session creation: a staging
  buffer `32 x 2 x max_block` and one `RingBuffer` of 500 ms.
- Audio thread: `begin_block()` takes a pending slot table (flag handshake;
  control writes only when the flag is clear) and zeroes active staging;
  `feed(kind, index, lr, offset, n)` copies into the strip's slot;
  `end_block()` pushes one chunk of all active slots, whole or not at all,
  counting drops. Off = one relaxed load. No alloc, lock, FFT or log.
  All slots in one chunk keeps them sample aligned and keeps one producer
  even with graph workers.
- `session.cpp`: replace each `monitor_tap_.feed(...)` with one helper that
  feeds both taps, so the file does not grow.
- `engine/control/{balance_analyser,balance_commands}.{h,cpp}` (new): own
  normal-priority thread drains the ring, accumulates with `band_curve`,
  builds the event. Never the audio or command thread. Off while a take is
  open (no copy, state PausedRecording); accumulation frozen while stopped or
  soloed. Slice 1 activates only slot 0.
RT test first: `engine_balance_tap_rt` (RTSan): off writes nothing; table
change mid-run; full ring drops a whole chunk and counts; output samples
identical with tap on and off; 1 and N graph workers.

**2A, contributors (slice 2).**
`engine/control/balance_sources.{h,cpp}` (new): pure function document
routing -> ordered (kind, index, strip id) list of direct Master feeders;
over 31 -> TooManySources. Any change to the list resets accumulation and
posts a new table (same follow-up points as `monitor_tap_follower`; a removed
strip is dropped from the table before its index is reused).
Acceptance: `ctest -L engine -R 'balance_'` green; RTSan clean.

## 5. Plugins, DSP, host
N/A - no processor. The curve maths (dsp-engineer) is in PR 0, section 3.

## 6. UI  (ui-engineer)
**1B, model** `ui/qt/src/loudness/`:
`reference_library.{h,cpp}` (list, analysis on a worker thread, injected
reader; refused while recording), `reference_store.{h,cpp}` (sidecar),
`balance_model.{h,cpp}` (events -> curves, difference, Last 10 s).
**Storage:** `<session folder>/reference_curves.json`, schema
`sonora.refcurves/1`: per reference name, path, enabled, sample rate, length,
the 109 dB values; plus the view mode. The stored curve keeps working if the
file or USB stick is gone (row says "file not found"). The audio is never
copied. Written tmp+rename on each change. On session Load, read it (absent =
empty); on Save As, write it into the new folder. Unknown schema or bad
numbers: say so, leave the file untouched. Live mix sums are not stored.
**1C, view** `ui/qt/qml/loudness/`: `ReferenceView.qml`,
`ReferenceList.qml`, `CurvePlot.qml`, `DifferencePlot.qml`; header switch in
`LoudnessMonitorWindow.qml`. Analysis is enabled only while the view is
visible.
**2B, shares:** `ShareStackPlot.qml`, region source labels, source names and
colours in `balance_model`.
Acceptance: views render every state of section 1 from the fake.

## 7. Tests  (tester)
- PR 0 `band_curve`: pink noise flat per 1/3 octave; a tone lands at its
  grid point at 31 Hz and 10 kHz; hard-panned L-only and R-only equal power
  (guard against mono summing); out-of-phase does not cancel; 44.1k and 48k
  give the same curve within 0.3 dB; level match ignores a gain offset;
  region and 40 % naming rules; gating shares the same frames.
- PR 0 contracts: wire round-trip and refusals.
- 1A: `engine_balance_tap_rt` written first; analyser thread with a fed ring.
- 1B: `ui_reference_library`, `ui_reference_store` (Load, Save As, missing
  file, bad schema), `ui_balance_model` (Last 10 s from differenced events).
- 1C/2B: `tst_reference_view` (QML, fake).
- 2A: `engine_balance_sources` (bus, nested bus, direct track, aux return,
  delete, reorder, 32+ sources).
Every target carries its module label. Run `tools/local-ci.sh --dry-run` and
paste it in the PR.

## 8. QA  (tester)
Use a scratch session, never the owner's live one.
- Load a bounce of the session as its own reference, play it all: difference
  within +-0.5 dB (Master tap vs file).
- +6 dB EQ bell at 500 Hz on a bus: excess appears there under Last 10 s and
  is named after that bus.
- Solo, stop, record, delete a bus, Save As, reopen.
- Owner check (his machine, his time): same song and references as the chart,
  regions agree within 1 dB at the labelled frequencies.

## 9. Quality checks
rt-safety-auditor on 1A (opus); RTSan and TSan on tap/analyser. Code review:
the handshake and strip removal. Performance (researcher): analyser CPU with
2, 8 and 32 slots at 48 and 96 kHz, and xrun count with the view open on a
64-frame session; target under 5 % of one core at 8 slots. If missed: drop
overlap to 0 above 12 slots. Files under ~500 lines. Docs:
`docs/user/loudness-monitor.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; CLAUDE.md RT rules.

## 11. Dependencies and order
PR 0 (contract) -> PR 1 (useful alone: references, live curve, difference) ->
PR 2 (which bus). PR 2 starts after PR 1 is merged.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| 0A contract | rt-engineer | M | high | opus | sub/refcurve/contract | origin/main | contracts/api/**, module-deps.allow, fake |
| 0B curve maths | dsp-engineer | M | med | sonnet | sub/refcurve/maths | 0A branch | common/spectral_match/** |
| 1A tap + analyser | rt-engineer | L | high | opus | sub/refcurve/tap | origin/main after PR 0 | engine/core/balance_tap.*, session.cpp, engine/control/balance_{analyser,commands}.* |
| 1B references + model | ui-engineer | M | med | sonnet | sub/refcurve/model | after PR 0 | ui/qt/src/loudness/{reference_*,balance_model.*}, ui CMake, client adapter |
| 1C view | ui-engineer | M | med | sonnet | sub/refcurve/view | after PR 0 | ui/qt/qml/loudness/**, docs/design, docs/user |
| 2A contributors | rt-engineer | M | med | sonnet | sub/refcurve/sources | after PR 1 | engine/control/balance_sources.*, balance_commands.* |
| 2B shares + labels | ui-engineer | M | med | sonnet | sub/refcurve/shares | after PR 1 | ShareStackPlot.qml, DifferencePlot.qml, ReferenceView.qml, balance_model.* |

Integrator: rt-engineer for PR 0, ui-engineer (sonnet) for PR 1 and PR 2.
PR titles:
- "Reference curve contract: BalanceSpectra and band-curve maths (ADR-0419, protocol 135)"
- "AS Loudness: reference curves and live difference (ADR-0419)"
- "AS Loudness: which bus is in excess or missing (ADR-0419)"

1C binds to 1B's properties through the names 1B publishes in its first
commit (stubbed until merge). 1B owns ui CMake edits.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Which tool | the AS Loudness window, not Master Assistant, not a plugin |
| Reference Sonora curve also selectable | no, files only |
| Average vs recent | average since Reset by default; Last 10 s toggle |
| Does a fader/EQ move reset | no; only a source-list change, session load or Reset |
| Solo | pause accumulation, say so |
| While recording | tap and reference analysis off |
| Shares vs what is heard | shares are pre-master and ignore phase interaction between sources; say so in the view's help |
| Save As copies sidecars? | unverified; UI writes it into the new folder itself |
| Unused-media cleanup touches the sidecar? | unverified; 1B tests it |
| Analyser CPU | unverified; section 9 |
| Mix differs from the offline chart | offline gating and smoothing details may differ; owner check in section 8 decides |

## 13. Done =
- [ ] PR 0 merged
- [ ] PR 1 merged: references, live curves, difference
- [ ] PR 2 merged: shares and responsible bus
- [ ] tests of section 7 pass (commands and output in the PRs)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
