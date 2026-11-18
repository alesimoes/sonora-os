# Plan: plugins.response-graphs - live response graphs in every native plugin editor

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-16

Builds on ADR-0057 (telemetry region, meters, curves) and its native.editors
amendment. That region already carries 8 meters and 2 curves of 128 points per
insert in a seqlock block. This plan adds three things it does not have yet: an
analytic response API computed off the audio thread, a pre/post spectrum tap,
and the shared graph views.

## 1. Goal and user experience  (architect)
When the user opens any native plugin editor, it shows a live graph of what
the plugin does:
- EQ (eq, passiveeq, the mastering EQ): the frequency response curve (the sum
  and each band), one draggable node per band (drag = freq/gain, wheel = Q,
  double-click = bypass the band), and the pre and post spectrum behind the
  curve.
- Dynamics (compressor, fet, opto, varimu, mixbus, gate, deesser, limiter,
  transient): the static transfer curve (in dB -> out dB) with a dot at the
  current input/output level, a GR meter and a 4 s scrolling GR history.
- Multiband: crossover curves per band and per-band GR (slice D).
- Saturation (saturator, tape, tube, transformer, amp): the transfer curve and
  a bar chart of harmonics 2..8 from the analytic model (slice D).
- Modulation (chorus, phaser, tremolo): the LFO shape with a live phase dot
  (slice D).
- Delay/reverb: the decay envelope (echo taps, RT60 against frequency) (slice D).
A curve follows a parameter change within one UI frame. Meters update at 30 Hz.
Out of scope: third-party (LV2/VST3) plugins get no graphs. Transfer curves
cannot be edited by dragging the curve itself (knee and threshold stay knobs;
only the threshold line can be dragged). No sidechain spectrum.
Acceptance: screenshots of the EQ and compressor editors (slice C) and of every
slice D editor show the graph; a UI test checks that dragging an EQ node moves
the band's params.

## 2. Design  (visual-designer)
Original look per `.claude/rules/design-faceplates.md`. Each graph sits in the
faceplate's display window and uses the faceplate's colour mood (warm phosphor
for vintage units, flat modern for the channel EQ). No brand, no traced
screenshot. Grid: log frequency 20 Hz-20 kHz at +/-18 dB (EQ), -60..0 dB on
both axes (dynamics). Pre spectrum = dim fill, post spectrum = outline.
Deliverables / paths: `docs/design/response-graphs.md` (palette tokens per
faceplate family, axis/label rules, 12 px node hit size), screenshots under
`docs/images/plugins/`.
Acceptance: the spec is merged into slice C's branch before the ui-engineer
starts drawing.

## 3. Contracts and integrations  (architect + dsp-engineer)
Reserved numbers: ADR-0272 (checked against main and the files of every open
PR on 2026-11-16; the highest taken is 0271). Telemetry layout version goes
from 1 to 2. API protocol: the next free version when the coordinator launches
slice A (93 if still free; main is at 92).

Decisions (ADR-0272 records them; it is written in slice A):
1. **Analytic response, off the audio thread.** A new optional SDK interface,
   `plugins/native/sdk/include/sonora/native/response.h`:
   ```
   class ResponseModel {   // const; a pure function of a param snapshot
     virtual ResponseKind kind() const noexcept = 0;  // None, Frequency, Transfer, Harmonics, Shape, Decay
     virtual void frequency(const ParamSnapshot&, double sr, const float* hz, float* db,
                            uint32_t n, int band /* -1 = sum */) const noexcept;
     virtual void transfer(const ParamSnapshot&, const float* in_db, float* out_db, uint32_t n) const noexcept;
     virtual uint32_t nodes(const ParamSnapshot&, GraphNode* out, uint32_t max) const noexcept; // drag handles -> param indices
     // harmonics/shape/decay added by slice D as further virtuals with empty defaults
   };
   virtual const ResponseModel* Processor::response() const noexcept { return nullptr; }
   ```
   The model reads a `ParamSnapshot` (a copy of the param values). It never
   reads live DSP state, so any thread can call it without touching what
   process() owns. It does not allocate (the caller owns the arrays), so it
   stays safe even if a host calls it on a hot path.
2. **Who computes the curve.** The host's control thread computes it;
   process() does not. Whenever the param generation changes, the host
   evaluates the model on the 128 fixed log points and writes the result into
   curve slot 0 (the sum) and slot 1 (the selected band) through the existing
   `Telemetry::curve()` path. Out-of-process, this is the `sonora-plugin-host`
   control loop (`plugins/host/src/control.cpp`). For in-process natives, it
   is the engine control thread. Slice B removes the old pattern, where
   processors computed curves inside process(), from every processor it
   touches.
3. **Meter taps.** The ADR-0057 meters stay as they are (wait-free seqlock).
   The descriptor gains a fixed slot meaning: 0 = GR dB, 1 = in dB,
   2 = out dB, 3-7 = per-band GR (multiband). The reader builds the GR
   history, not the plugin: the engine samples at kTelemetryMaxHz into a
   120-entry history that it owns.
4. **Spectrum tap.** Telemetry block v2 adds two SPSC sample rings per insert
   (pre and post; mono sum; 2048 floats each, a power of two; relaxed index
   with a release store). process() writes them only when the descriptor
   declares `spectrum` and the reader has set a `wanted` flag (editor open).
   The audio thread pays one copy per block and no FFT. A full ring
   overwrites the oldest samples, counts the overrun and never blocks. The
   engine control thread reads the rings, runs a 2048-point Hann FFT, folds
   the result into 96 log bins with 1/3-octave smoothing and ballistics, and
   sends them in the telemetry message. Region growth: 16 instances x 2 x
   8 KB = 256 KB per host process.
5. **Transport to the UI.** The existing telemetry message (ADR-0057 §3)
   gains an optional spectrum section and a GR-history section. This is a
   wire change, so the protocol version goes up. The UI pulls at 30 Hz while
   an editor is open and not at all otherwise; the engine caps the rate at
   kTelemetryMaxHz.
Deliverables / paths: `contracts/plugin/include/sonora/plugin/telemetry.h`
(v2), `plugins/native/sdk/include/sonora/native/response.h`, the SDK spectrum
tap in `sonora/native/telemetry.h`, the new `contracts/api` message fields, a
`FakeResponseModel` (one peaking band and a 4:1 compressor) in
`plugins/native/sdk/tests/`, `brain/decisions/ADR-0272-plugin-response-graphs.md`
and its `brain/INDEX.md` line.
Acceptance: the sdk and contracts ctest labels pass. A test fills the
spectrum ring from one thread and reads it from another under TSan. A test
checks that a v1 reader rejects a v2 block.

## 4. DAW core  (rt-engineer)
The engine side of decisions 2, 4 and 5: curve evaluation for in-process
natives, the spectrum FFT and the GR history on the control thread, and the
wire section. It ships in slice A with the contract, because it is small and
shares the contract tests. Nothing new runs on the audio thread except the
ring copy (in the SDK).
Acceptance: RTSan is clean on the fake's process() with the spectrum wanted.

## 5. Plugins, DSP, host  (dsp-engineer)
Slice B: a `ResponseModel` for eq, passiveeq, compressor, fet, opto, varimu,
mixbus, gate, deesser and limiter, with meter slots as in decision 3. Only the
EQs declare a spectrum. Harness match: for each processor, the analytic curve
must agree with the curve `plugins/native/measure` measures (sine sweep or
level steps) within 0.5 dB. The range is 20 Hz-20 kHz for EQs and -60..0 dB
for dynamics (static, after a long attack has settled). The CPU class does
not change (ADR-0011); the spectrum copy costs less than 1 %.
Slice D: multiband; saturator, tape, tube, transformer and amp (transfer and
harmonics); chorus, phaser and tremolo (shape); delay and reverb (decay).

## 6. UI  (ui-engineer)
Slice C: shared views in the UI plugin-editor module, one per file:
- `FrequencyResponseView` (curve, nodes, spectrum)
- `TransferCurveView` (curve, level dot, threshold drag)
- `GainReductionMeter`
- `GainReductionHistory`
- `SpectrumAnalyzer` (draws the bins it is given; it runs no FFT)
They are bound to the telemetry message of section 3. A node drag goes
through the normal param edit path, so it is undoable and automation-aware.
Wire the views into the EQ and compressor editors. Take screenshots of every
touched scene with an isolated XDG_RUNTIME_DIR (never against the owner's
running engine).

## 7. Tests  (tester)
- sdk: the fake's response model; spectrum ring wrap and overrun (counted,
  never blocking); the v2 layout.
- dsp_*: analytic against measured, per processor (slices B and D), run with
  `SONORA_DSP_QUICK=1`, under 60 s.
- api: wire round-trip of the spectrum and history sections.
- ui: a node drag changes the param; a view renders with empty and with stale
  telemetry.
Labels: the existing sdk, contracts, dsp and ui labels. Each PR pastes the
output of `tools/local-ci.sh --dry-run`.

## 8. QA  (tester)
- Open the EQ, play pink noise and boost 1 kHz: the post spectrum rises and
  the curve shows the bump.
- Drag a node: the knob follows, and undo restores it.
- Compressor on drums: the dot rides the curve; the GR meter and the history
  move.
- Close the editor: the spectrum ring is no longer written (wanted flag off).
- Ten editors open: the UI stays at 30 Hz and there are no xruns.

## 9. Quality checks
RTSan on every touched process(); TSan on the ring test; rt-safety-auditor on
slices A and B. No file past ~500 lines. Docs: `docs/design/response-graphs.md`;
ADR-0272 cross-links ADR-0057.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
Grouped by context so each PR pays one gate: A (contract PR) merges first.
B and C then start in parallel from A's branch; the integrator merges B and C
into one feature PR. D is a second feature PR after that lands, with one
sub-branch per family and one integrator.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract | dsp-engineer (rt-safety-auditor reviews) | M | high | opus | feat/response-graphs-contract | origin/main | contracts/plugin, contracts/api, plugins/native/sdk, engine telemetry reader, ADR-0272 |
| B processors | dsp-engineer | L | med | sonnet | feat/response-graphs/dsp | A | plugins/native/{eq,passiveeq,compressor,fet,opto,varimu,mixbus,gate,deesser,limiter} |
| C UI | visual-designer, then ui-engineer | L | med | sonnet | feat/response-graphs/ui | A | UI editor views, EQ/compressor editors, docs/design, docs/images |
| D follow-up | dsp-engineer + ui-engineer | L | med | sonnet | feat/response-graphs-more/{dsp,ui} | main after B+C | multiband, saturation family, modulation, delay/reverb |
Integrator: `integrator` (sonnet) merges B and C, and later D's sub-branches.
PR titles: "plugins: response graphs contract (ADR-0272)" (A);
"plugins: live response graphs for EQ and dynamics editors" (B+C);
"plugins: response graphs for multiband, saturation, modulation, delay/reverb" (D).

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does the curve come from an analytic model or a measured impulse? | Analytic. Measured curves are used only in tests, as the reference. |
| Where does the spectrum FFT run? | On the engine control thread. Never on the audio thread, never in the UI. |
| Bins and rate | 96 log bins, 30 Hz, Hann 2048, 1/3-octave smoothing. |
| GR history length | 4 s at 30 Hz (120 points), kept by the engine. |
| Graphs for third-party plugins | None; the graph area is hidden. |
| Spectrum while the editor is closed | Not written (wanted flag off); the only cost is one load. |
| Multiband with more than 5 bands | Slots 3-7 cover 5 bands; more bands need a v3 layout. |
| Unverified: the region growth (256 KB per host) does not slow host start | An assumption. The researcher measures host start time with the v1 and v2 regions. |
| Unverified: the ring copy costs < 1 % CPU at 64-frame blocks on the slowest target | An assumption. The researcher measures with `plugins/native/measure` at 48 kHz / 64 frames. |
| Another PR takes protocol 93 before A starts | The coordinator reserves the next free version at launch. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
