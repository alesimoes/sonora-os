# Reverb and delay aux inserts: listening check run sheet

Status: **not yet run.** Every box below is blank on purpose. A tick is added
only by the person who ran the step, on the commit they ran it on (ADR-0183).

Scope: the Space plan of `ReverbDelayPlanner` (ADR-0128, item
`mixassist.reverb_delay.rest`). Its aux inserts (`AddInsert`, slot 0, one per
aux) and its RT60 and pre-delay measurement were delivered in code. What is
left open is the check on real material: do the measured numbers match what
the reference really does, and do the proposed sends and inserts sound like
the reference? The scripted tests prove the arithmetic. This run proves the
sound and the numbers on a real file.

## 0. Provenance of the reference (ADR-0011 §4.6)

- [ ] The reference is a recording made by us: a sweep or a click played
  through a reverb we own or a space we recorded, captured on a card we keep.
- [ ] No impulse response, preset or capture from a commercial plugin, and
  no file from anyone else's product. A commercial plugin's output is not an
  input here (ADR-0004; ADR-0011 §5). If the only available reference is one
  of those, stop and use a room recorded by us instead.
- [ ] Record the file name, sample rate, channels, length and the recording
  date in the notes column of the run.

Format the file as WAV or BWF (the engine reads these; FLAC must be converted
with `flac -d` first). Length at least 1 s, at most 15 minutes. Use a
mono or stereo file at 44.1 or 48 kHz.

## 1. Build the tools at the commit under test

- [ ] `git rev-parse HEAD` is the commit recorded in the run.
- [ ] Build the narrowest targets the check uses, through the build slot
  (one heavy job at a time on the machine):
  `tools/build-slot.sh cmake --build <build> --target sonora-mixplan sonora-analyze test_analyze_reverb_measure test_mix_planner -j`
  (`sonora-mixplan` is `engine/control`'s executable; the two tests are
  `plugins/analyze` and `engine/control` targets).
- [ ] Run the synthetic check of the RT60 and pre-delay measurement:
  `ctest --test-dir <build> -R analyze_reverb_measure --output-on-failure`.
  Expected: `ok`, and the printed lines show RT60 within 5 % and pre-delay within
  1 ms of the synthetic values (0.40, 1.20, 2.50 s; 0, 30, 80 ms; 44.1 and 48 kHz).
  The test prints `rate 44100 rt60 1.20 -> 1.2xx, pre 30.0 -> 30.xx`
  style lines; record them.
- [ ] Run the planner's own test: `ctest --test-dir <build> -R mix_planner`.
  Expected: pass.

## 2. Measure the reference (the command the operator uses)

Use a session that has a tempo and at least one audible vocal track, so the
Space plan has both an aux reverb and an aux delay.

    sonora-mixplan SESSION.sonora space --reference REF.wav

- [ ] The output begins with `Reference REF.wav` and then one line per
  estimate, each with `found` or the reason it was not found. Record that
  output verbatim in the run notes.
- [ ] A line `decay: RT60 x s (T20)...` is printed, not `no free decay of 30 dB found`. The latter is a fail for this run: the reference has no
  clean decay, so the RT60 is the planner's default (1.8 s), not a measurement.
- [ ] The `decay:` RT60 (T20 x 3, median of the decays) is within **10 %** of the RT60
  that an independent tool gives for the same file. The independent tool is
  REW or a Schroeder integration in another program; use the T20 value times 3.
  Record both numbers. The 10 % tolerance is the recommended default: real
  noise floors are not as clean as the synthetic 5 % test.
- [ ] The `pre-delay: x ms` value: the time from the start of the file to the first sample
  within 20 dB of the response's peak. Measure it by hand on the same file
  (zoom in an editor on the first onset, find the first sample within -20 dB
  of the peak). The planner's value must be within **2 ms** of the hand value.
- [ ] The `pre-delay:` line also gives `direct-to-reverberant y dB`; the planned reverb wet level equals
  minus that value, clamped to -40..0 dB. Record them.
- [ ] Echo: note whether the output reports one. If yes, its delay must match the echo
  heard in the file within 5 ms.

## 3. Read the proposed plan

The same command prints the plan after the measurement lines. The planner
does not write the session; it prints the plan for the operator to read and
apply (`propose_mix_plan`, `format_plan`).

- [ ] The plan has a "Vocal Reverb" aux and a "Vocal Delay" aux, each with
  a Sonora Reverb or Sonora Delay `AddInsert` in slot 0 (ADR-0128 status note).
- [ ] The reverb's `predelay` parameter equals the nearest of the note values
  the planner uses: 1/64, 1/32, 1/16, 1/8 note (quarter-note beats 1/16, 1/8,
  1/4, 1/2). Worked check at 120 bpm (beat 500 ms): a reference pre-delay of
  25 ms snaps to 31.25 ms (1/64), because |25 - 31.25| = 6.25 is less than
  |25 - 62.5|.
- [ ] The reverb's `decay` is a whole number of half beats, at least one,
  clamped to 0.2..20 s. Worked check at 120 bpm (half beat 250 ms): a
  reference RT60 of 1.8 s gives 7 half beats = 1.750 s.
- [ ] The echo time is the note nearest the reference's `echo_ms` (or the
  default 375 ms when no echo was found). Check against the table in
  `plugins/native/delay/src/delay.cpp` (`kNotes`).
- [ ] The reverb send and the echo send sit together under the dry track
  (power sum) at or below `max_wet_db` (-10 dB). If the planner lowered both,
  the note `Vocals` says so. Record the sends.
- [ ] A session with no audible vocal track gets no vocal reverb or echo, and
  the note says "no audible vocal track". Check this on one run.

Pass for section 3: every line above matches what the plan prints, and no
send is above -10 dB combined.

## 4. Apply and listen

The plan is applied by the operator, as undoable session operations, after
reading it (ADR-0011 §4.1, §4.4). There is no hidden processing. Apply the
plan through the mix assistant if the window offers an apply step for the
Space plan; if it does not, set the aux inserts by hand to the plan's values
and note in the run that the apply step is missing (that is a finding, not
a pass).

- [ ] Reference listening: play the dry vocal through the aux reverb with the
  reference recording next to it, at matched loudness (BS.1770 integrated,
  -23 LUFS, or the same peak level). The tail length by ear matches the
  reference's RT60 within what the ear can judge (roughly 10 %).
- [ ] The pre-delay is heard as a gap between the dry onset and the tail, and
  it sits on the note the plan named, not a random one.
- [ ] The echo repeats on the note the plan named, and its feedback is not
  building up (no run-away repeats in 10 s at the session's tempo).
- [ ] Bypass the aux insert: the dry track returns at the same level, with no
  click and no gap in the dry signal (latency-compensated bypass, the
  processor's own bar).
- [ ] Turn the reverb send up in steps: the level rises smoothly, no zipper
  (no stepped zipper noise on the send).
- [ ] No output is clipping, no NaN or silence after a stop and restart of
  transport.

## 5. Record the run

Fill in this table in the run notes (not in this file):

| Item | Expected | Measured | Pass |
|---|---|---|---|
| Reference RT60 (sonora-mixplan) | within 10 % of the independent T20 x 3 | | |
| Reference pre-delay | within 2 ms of the hand onset | | |
| Reverb predelay parameter | nearest note, worked example rule | | |
| Reverb decay parameter | whole half beats, 0.2..20 s | | |
| Echo time | nearest note to echo_ms | | |
| Combined wet | at or below -10 dB | | |
| Aux inserts | AddInsert slot 0 per aux | | |
| Listening, tail and gap | matches the reference by ear | | |
| Bypass | no click, no dry gap | | |

A run passes only when every line passes. A failed line is a finding: write
the file name, the commit and the numbers, and send it to the DSP owner
(`dsp-engineer`) as a bug with the file attached.

## Notes for the runner

- `sonora-mixplan` prints the plan to stdout and writes nothing.
- `measure_reverb` (`plugins/analyze/src/reverb_measure.cpp`) has no command
  line of its own yet; it is reached through its test. A real-file run of that
  function would need a small harness, which is not in the tree. The planner's
  numbers come from `measure_space` in `engine/control`, which is what the
  command in section 2 runs.
- The independent RT60 and pre-delay numbers are the check. Do not accept a
  number because the planner printed it.

## Unverified until this run

- Real-material RT60 and pre-delay against an independent measurement.
- The snapping tables on real sessions (ADR-0128 follow-up 3).
- The apply step for the Space plan in the mix assistant window, if present.
