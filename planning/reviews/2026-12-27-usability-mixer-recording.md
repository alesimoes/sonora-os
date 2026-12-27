# Usability review: Mix window, routing, automation, delay compensation, recording, 2026-12-27

Study only: no source change, no build. Yardstick: each track works like a console channel strip, Pro Tools-like.

## How it was checked

- **Measured**: the installed package (`g6482701d4`, 2026-12-24, **older than today's work**), headless on the
  fake backend at 48 kHz / 128 frames, in a throwaway home, driven through `sonora-agent-tools`. Single-sample
  impulses on 6 tracks; positions read from the bounced files. The machine was also compiling (load 8 to 16) and
  the fake backend is not JACK, so the **frequency** of late blocks below does not carry over to the owner's machine.
- **Source**: read at `integration/2026-12-27` (`91e4056e0`). Paths are relative to the repository.
- **Not checked**: anything on screen or by mouse, real hardware, the integration build running, take placement
  against a real round trip, loop record, freeze/commit running.

## Are tracks and buses aligned? (the owner's suspicion)

**The compensation is right. What breaks it is a plug-in block that arrives late, and nothing tells him.**

Measured, same session: dry track; AS Finisher on a track; track into bus A (AS Tape); track with EQ + Tape into A;
track into bus B (EQ) into bus A; track dry plus a send to bus C (AS Finisher); AS Limiter on the Master.
Compensation 992 samples.

| Render | Result |
|---|---|
| Offline bounce | every route lands on the same sample (error 0) |
| Real-time bounce, normal pass | the same, error 0 |
| Real-time bounce, some passes | the send return came out **128 samples (one block) late** against its own dry track (dry at 0, return at +128); in another pass the impulse of a track with AS Finisher **was missing** |

- Bad passes: 1 of 1 and 1 of 4 on the full routing, 1 of 4 with only the send, 0 of 4 with AS Utility. Over 3 x 20 s
  with an impulse every 100 ms and AS Finisher on the return: 3 of about 600 hits were off, by 128 or 256.
- Cause (source, consistent with the numbers): when a host misses its deadline, that block plays as silence and the
  next input block is not submitted (`engine/plugin_client/src/rt.cpp`, step 1 and step 2, `busy_skips`). What was
  already inside a plug-in with latency then comes out a block late, until its delay has flushed. It is a momentary
  slip and hole, not a permanent offset.
- Every one of those bounces was reported as **"0 dropout(s)"**. See finding 2.

## Findings, by severity

### Blocks use

| # | Finding | Evidence | Fix | Size |
|---|---|---|---|---|
| 1 | **Recording on a stereo track loses the take.** The file on disk has one channel (the first input), and the take is not placed on the timeline. The second input is never written. | Measured: New stereo track (inputs 1-2) and a mono track, both armed, 3 s take. Mono: 1 region. Stereo: **0 regions**, `Audio 1_01.wav` is 1 channel. Arming is accepted with no warning. Source: every engine track has `channels_per_track = 1` (`engine/core/include/sonora/session.h:252`, never set by the application); `engine/control/src/closed_take.cpp:43` then refuses "1 channels for a 2-channel track". Monitoring is also one input (`session.cpp:2304`). Not fixed in the integration branch. | Now: refuse to arm a stereo track, with a held notice. Then: two-channel capture, monitoring and pre-allocated rings, with a regression test. | S to refuse, L to record |
| 2 | **A late plug-in block is invisible.** Bounce says 0 dropouts and "stop on dropout" does not stop; no strip shows it. | Measured (above). Source: the bounce's plug-in counter sums `work_refused` only (`engine_control_strip_inserts.cpp:69`), not the hosts' `misses`. The state block has a `misses` field per track (`state_block.h:153`); no code in `ui/qt` shows it. | Count `misses` in the bounce report and the stop; a counter on the strip and in the top bar, naming the track. | M |
| 3 | **The performer hears himself through the whole mix's compensation.** Live input goes through the track's inserts and is then delayed to match the slowest path. There is no low-latency monitoring. | Source: `compensate()` treats an armed track like any other (`plan_graph.cpp:415`); `test_pdc_null.cpp` feeds its tracks through input monitoring and expects the delay. No low-latency option found in engine, UI or manual. Measured compensation: 1376 samples (28.7 ms) with a track insert, three nested buses and AS Finisher on the Master, before the interface's own delay. | A Low Latency Monitoring switch: armed tracks go to the output without the mix's compensation and skip inserts that add delay. Needs an ADR. | L |

### Hurts daily work

| # | Finding | Evidence | Fix | Size |
|---|---|---|---|---|
| 4 | **Each strip with any insert adds one audio block**, even with a zero-latency plug-in; nested buses add up. | Measured at 128: one AS Utility = 128; track + 3 nested buses + Master = 640. By the same rule a 1024 buffer would give 5120 (107 ms). By design (out-of-process hosts, ADR-0012). | Show it: "1 block host + N plug-in" in the strip's delay tip. Lower cost needs an ADR (in-process for our own plug-ins). | S to show, XL to remove |
| 5 | **Per-insert latency always reads 0.** The strip total is right, but he cannot find which plug-in causes it. | Measured: `latency_report` gives 0 for AS Finisher (736 by the plug-in audit). Source: no writer in `engine/control` fills `InsertSnapshot::latency_frames`, so the panel's "latency N samples" (`insert_model_panel.cpp:83`) does not appear. | Publish the value the host already reports. | S |
| 6 | **Buses and the Master have no automation control.** The model and engine have it (`BusMix::automation`, `MonitorBus::automation`); the strips do not. A fade-out on the Master or a ride on a drum bus cannot be written there. | Source: `ChannelStrip.qml:358` hides the selector on the Master; `AuxStrip.qml` has only an empty space where it goes. No bus lane found in the Edit window. | Mode selector on both strips, then their lanes in Edit. | M + L |
| 7 | **Soloing a reverb return also plays the dry tracks that feed it.** The effect cannot be heard alone. | Measured: solo on return C gives exactly the same level as solo on the track that sends to it (0.594). Source: `Session::feeds_solo()` follows sends as well as outputs. By design in ADR-0024 section 4. | Follow a **send** only as far as the send, keeping the track's own output muted. Amendment to ADR-0024. | M (audio path) |
| 8 | **Bus strips behave unlike track strips.** Wheel over a bus, VCA or send fader does not move it (it does on a track); no solo safe, no Alt/Ctrl clicks on S and M; pan cannot be typed. | Source: no `onWheel` in `AuxStrip.qml`, `VcaStrip.qml`, `SendWindow.qml`; `auxMute`/`auxSolo` ignore modifiers; the bus pan value is plain text. | Reuse the track strip's fader, pan and button parts. | M |
| 9 | **Takes are named "Audio 2_01", not after the track** ("Vox"). After a session with 12 inputs, files and clips do not say what they are. | Measured. Source: `track_name()` in `engine/core/src/session.cpp:48`. | Name file and clip from the track name, made safe for a file name. Check recovery, which parses the names. | M |

### Missing against Pro Tools

| # | Missing | Note | Size |
|---|---|---|---|
| 10 | Per-track time offset (+/- samples) and per-track compensation bypass | None found in model or UI. Useful for mic distance and re-amped guitars. | M |
| 11 | Master mute, dim, mono check | The Master's button row is hidden (`ChannelStrip.qml:296`). AS Utility does mono, as an insert. | M |
| 12 | Peak level in numbers per strip | The meter has a clip light that holds until cleared; no maximum in dB. | S |
| 13 | Solo modes: exclusive (X-OR), momentary | Open in the BACKLOG. Today solo always adds. | S-M |
| 14 | Send level on the strip | A slot shows the level; changing it always needs the send window. A drag or the wheel on the slot would do. | S |
| 15 | Independent left/right pan on stereo tracks | One balance only. | M |
| 16 | Freeze/Commit several tracks at once, or a bus | The menu says "one track at a time". | M |
| 17 | Pan law in the interface | -3 dB, stored in the session; changed only by the mix agent. | S |
| 18 | Reordering buses in the Mix window | No model operation for it. | M |

## What works (measured or read)

- Bus mute, track solo through a bus, nested buses, dry + send summing: correct in the bounce (measured).
- Recording while already playing works in the installed build: the take lands where Record was pressed (measured).
- The take is placed earlier by the interface round trip **plus** the mix's compensation (`session.cpp:766-785`,
  covered by `test_take_pdc.cpp`; not measured here).
- Compensation has room: 65536 samples per path, a line for every track and bus (`pdc_limits.h`).
- Input picker on the strip, pre/post meter switch, solo safe, record safe, VCA, folders, groups with a one-track
  override, inserts copied by Alt-drag, clear/inactive states: present in source.

## Already covered by today's work (in the integration branch, not measured)

- #1394 buses in mix groups, bus colour; plus "By bus" ordering and wide strips.
- #1397 Commit and Freeze print offline, so a late block no longer discards the print; a mono track widened by a
  plug-in can be committed to stereo.
- #1398 trim, phase, HP and LP on every track strip, same order in Mix and Edit.
- #1395 settings read at activation apply live, with a bridge while the host is replaced.
- #1393 output device choice and reopening a lost stream.

None of these touches findings 1 to 9.

## Suggested order

1. Refuse to arm a stereo track (S), today; then real stereo capture (L).
2. Count and show late plug-in blocks (2) and per-insert latency (5): this answers "is it aligned?" on screen.
3. Low-latency monitoring (3), ADR first.
4. Bus strip equal to a track strip (8), with Master and bus automation (6).
5. Return solo (7), take names (9), then the missing list.

## Unverified

- How often blocks arrive late on the owner's machine under JACK, with his buffer and session.
- The integration build: every measurement is from the 2026-12-24 package.
- Whether the recovered-takes offer lets a stereo track's mono file be placed by hand.
