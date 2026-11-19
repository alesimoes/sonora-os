# Plan: fix-mono-track-plugin - a probe answer the engine cannot read is not a plug-in fault

Grade: M, risk med (the scan worker, off the audio thread; no RT path, no
contract) -> pleno; run by a senior because the first diagnosis suspected
the engine plan.

## 1. Goal and user experience  (architect)

Owner, 2026-11-19: "Sonora Tube Drive (mono)" on mono track BaixoM, slot A,
showed NOT RUNNING: "was refused: its probe exited with code 0 without an
answer". He read it as a mono-track / stereo-Main mismatch. It is not: the
engine had 1024 of 1024 descriptors open (970 session .wav files), so the
scan worker could not open the probe's answer file. `read_file` returned an
empty string on that failure, `finish_probe` called it "no answer", and the
plug-in was blocked and cached as if it had crashed. After the fix the
refusal says the answer could not be read and why ("Too many open files"),
and stands for this run only: the next start probes it again.

## 2. Design  (visual-designer)

N/A: no new UI; the existing refusal text carries the new reason.

## 3. Contracts and integrations  (architect + owner engineer)

N/A: no wire, header or record change.

## 4. DAW core  (rt-engineer)

N/A: the mono chain is already right. A mono track's chain runs at the
track's channel count (1), probed `--channels 1`, replicas 1 (measured with
the built host); the output bus never enters it (ADR-0012 §7.1, no
amendment needed).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

`engine/control/src/plugin_scanner.cpp`: read the answer with an error;
an unreadable answer is a run-only refusal naming the cause, not cached.

## 6. UI  (ui-engineer)

N/A.

## 7. Tests  (tester)

`test_plugin_scanner` `unreadable_answer`, with the fake host's new
`unreadable` behaviour (answers, then removes its answer file). Red on the
old code, green after.

## 8. QA  (tester)

Owner: with the descriptor fix (separate task) or a fresh start, add the
mono Tube Drive on a mono track.

## 9. Quality checks

`tools/micro-build.sh`, `tools/pre-pr.sh`.

## 10. Code standards

Small change, one file plus tests.

## 11. Dependencies and order

Independent of the descriptor-exhaustion fix (another agent).
