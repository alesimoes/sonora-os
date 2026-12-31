# Backlog

Ordered within each phase. An item is ready when someone could start it
without asking a question.

## Complete DAW (owner, 2026-10-13): critical path and parallel tracks

The product first, the OS after (`planning/ROADMAP.md`). Stages are DAW 1 to
DAW 11; the full feature list, with the Avid or Apple document each item's
behaviour comes from, is the "Complete DAW" front of `planning/progress.json`.
This section is the order. The older sections below keep their detail and
are cross-referenced, not repeated.

**Critical path:** M2 (`contract/backend`) → M3 fake backend → playback
through the monitor bus → record while rolling with in-band take boundaries
→ M4 control API with the §3 state block → Qt UI wired to M4 (DAW 2) →
parallel graph and full mixer (DAW 4) → `engine/plugin_client` with PDC
(DAW 5). The model (`common/json`, `common/model`) must land before
playback can follow edits; it is in flight.

### Track 1: engine (rt-engineer; driver-engineer for M3; auditor gates)

- [x] `transport.locate` command to a frame, so marker recall moves the playhead (done in #123).
1. [ ] M2 backend contract, `contract/backend` (in review).
2. [x] M3 `drivers/fake` and the conformance suite, with the two port-order
       injections ("ADR-0007 follow-ups"). `feature/fake-backend`.
3. [ ] Playback: disk reader, chunk pool, residency-gated plan swap, output
       through the fixed 2-channel monitor bus (DAW 1 detail, below).
4. [ ] Record while rolling with in-band take boundaries; punch, loop,
       locate, pre-roll; input monitoring. In-band boundaries, record
       while rolling and punch in/out on the fly at block boundaries:
       `feature/record-while-rolling`. Punch points inside a block, engine
       side: PR #81. Their caller and placement (PR #91):
       record with the session's punch range set punches over
       [A − H, B + H), and the take goes in over [A, B) with a crossfade at
       each punch point that has the handle, one undo step.
       - [x] `transport.punch`, punch in and out on the fly: during a
         take, it punches out with the transport rolling on; otherwise it
         records as `transport.record` does. With no punch range that is at
         the playhead; with one (PUNCH lit, Logic's Autopunch) the take
         stays inside it: before A it punches in at A, inside [A, B) at the
         playhead, out at B either way, and at or past B it is refused by
         name (ui-engineer review on #97). In the start-a-take group of
         `KeyMap::essential_commands()`, not the stop group. In the catalogue, `install_session_commands()` and
         `FakeEngine`; Logic's Record/Record Toggle (keypad `*`) bound to it.
         Pro Tools has no key for it outside QuickPunch mode, which is
         `transport.toggle_quickpunch`, not in the catalogue. A failed take
         no longer follows into the next one punched in (`failed_files_`
         keyed by take). Needs the ui-engineer's review in the PR thread
         (ADR-0007 §6, additive).
       - [x] Punch follow-ups (`feature/punch-followups`): past B + H the
         take ends and the transport drops to Rolling, as Pro Tools' record
         button does at the punch-out, for `transport.record` with a range
         and `transport.punch` (`Session::follow_punch_out()`, no contract
         change: the state block's Rolling says it). A punch whose range is
         already behind its first block (the #91 race past B + H) closes
         its files at once, empty, and any punch that ends with nothing
         captured posts a Notice saying why. The engine spells positions in
         refusals and notices one way, "frame N" (`sonora/frame_text.h`,
         FakeEngine included). Showing them in the operator's counter
         format waits for structured positions (protocol 8, after #100);
         a free-text rewrite in the UI was dropped in review, since it would
         corrupt paths and plugin text.
       - [x] The take's bext Description (`feature/punch-bext-description`):
         `sonora take=<n> track=<id> punch=<A>-<B> session=<name>`, the
         punch only for a punch, written when each file opens, so a take
         killed mid-punch still says where it goes. The name is last and
         the rest of the field (it may hold spaces and `=`). Track id and
         name are the document's, set by `PlaybackController::show()`; the
         id is left out when the engine has none. Reading it back at
         recovery is `engine.record.orphan_offer`.
       Loop record (ADR-0016): with the document's loop range set, a take
         records from A less the pre-roll through every wrap into one file
         per track, each wrap marked in band and kept in `<file>.wraps`;
         its passes go in as one `RecordLoopTake` per track, on playlists
         of their own, the last complete one on the active playlist.
       Loop playback (`t1-loop-playback`): with the loop range set, a roll
         wraps from B to A at the sample; a new range goes to the audio
         thread once its start is resident, the old one held until then
         (ADR-0016, update "loop playback when not recording").
       Loop on/off (`t1-toggle-loop`): `transport.toggle_loop` (Ctrl+Shift+L,
         keypad 4, Logic's C) flips `transport.loop_playback` (session
         format 9, off by default, saved, not undoable; protocol 17), which
         gates the roll's loop and loop record; turned on with the Edit
         selection, the selection becomes the range (ADR-0016, update "the
         loop on switch"). The Transport window's Loop button lights from it.
       Loop record mode (`t1-toggle-loop-record`): `transport.toggle_loop_record`
         (Pro Tools' Option+L) flips `transport.loop_record` (session format
         10, v9 opens it as loop playback was; protocol 23), the only gate
         for a loop take; loop playback gates the roll alone. Logic's C is
         `transport.toggle_cycle`, both modes together over the kept range,
         the selection becoming it when none is set (refused with neither);
         Cmd+U is `transport.cycle_selection` (ADR-0016, update "Logic's
         cycle area"). A loop take refuses any change to the range
         or either mode, from a command or a SetSettings. Transport window:
         Loop and Loop Rec, or one Cycle button (ADR-0016, update "loop
         record as a record mode").
       - [ ] engine.transport.loop: with loop playback on, a new Edit
         selection (PT profile) becomes the loop range, as Pro Tools' loop
         follows the selection. Today the range moves only when a mode turns
         on, and play A-B over a different kept range locates to A less the
         pre-roll, stops at B plus the post-roll and wraps at the kept range's
         B in between: the selection's play and the kept loop disagree. Needs
         a choice of which wins, per profile (Logic plays the cycle area).
       Remain: pre-roll for a plain take. Input monitoring
         with latency compensation: ADR-0019, `t1-input-monitor`.
       - [x] Loop record: a track that opens late and loses every later
         wrap still numbers its passes from P1; the Open record needs the
         take's wrap count. The Open record carries it; the disk thread
         holds those wraps' places as WrapSidecar::kBeforeFile (wrap list
         version 2, version 1 reads as 2), never placed by loop length
         (`t1-late-open-wraps`).
       - [ ] Loop record: a late open past `loop_pass_cap` labels its tail
         pass P(cap+1); drop passes past the cap using `wraps_past_cap`
         (`disk_thread.cpp:204` with `closed_take.cpp:389`); practically
         unreachable.
       - [ ] `session-format.md`: note that engines before wrap list v2
         refuse it, and place a loop take's passes by loop length.
       - [x] Loop stall test: hold the drain for the full
         `disk_stall_seconds` (0.5 s), not 300 ms.
       - [ ] Loop stall test (#196 review): hold the disk-thread drain through
         a test hook for `disk_stall_seconds` instead of relying on blocks
         outrunning the 10 ms wakeup; also assert the boundary ring capacity
         is >= tracks*ceil(disk_stall_seconds*sample_rate/max_block_frames)
         so power-of-two rounding cannot hide an undersized formula.
       - [ ] Optional: reserve the extra reader window only during loop
         takes (the pool is doubled now).
       For the Transport window (Track 3 item 3, `feature/ui-transport`),
       which draws these unavailable and says why until they exist:
       - handlers for `transport.rewind`, `transport.fast_forward` and
         `transport.go_to_end` (`transport.toggle_loop`: `t1-toggle-loop`);
       - a locate command taking a frame (`transport.locate`, argument),
         for counter entry and memory locations;
       - [x] pre/post-roll from the session's `transport.pre_roll`/`post_roll`
         (`t1-preroll`, timeline-model.md "Pre-roll and post-roll"): a
         punch started stopped locates to A − pre-roll; `transport.play` and
         `transport.toggle_play` take an optional `A-B` range; the audio
         thread stops the roll at B + post-roll, at the sample, unless a
         playback loop wraps first (`t1-postroll-loop`); the Qt UI sends its
         selection as that argument to an engine announcing
         `transport.play.range` in Hello. Remains: pre-roll for a plain take;
       - [x] the click and count-off from the tempo map (`engine.core.click`,
         `t1-click`, ADR-0020): beats from the plan's click segments on the
         map's frames, accented on beat 1, after the bus gain on the
         monitor outputs, never in a take; `transport.count_off_bars`
         (session format 8, default 2) of count-off before a take started
         stopped, the playhead and the take held; `transport.toggle_click`
         and `transport.toggle_count_off`, `transport_flags` in the state
         block (layout 4), protocol 15; the Transport window's two buttons.
         Remains: the switches saved with the session, a click level and an
         output of its own, Pro Tools' "only during record".
5. [x] M4: control API, wire codec, state block and `StateView` per
       ADR-0007 §3, `InProcessEngine`, `FakeEngine`; removes the illegal
       edges (`contract/api`; `engine/app` → `ui/tui` stays as the
       composition root until M7, ADR-0007 M4 update item 7).
5b. [ ] M5, M6.
6. [x] Take safety in DAW 1: 4 GB limit refused and bext date (PR #16);
       periodic checkpoint (header patched, `fdatasync`, folder `fsync`)
       and a take that survives `kill -9`, repaired at the next startup
       (`feature/take-safety`). Still open: offering recovered and orphan
       takes for placement at session open (`engine.record.orphan_offer`);
       the `fdatasync` cost on a stick (ADR-0009 Unverified 8, OS 1);
       measure `find_orphan_takes()`, which opens every `.wav` in the shared
       engine folder on the control thread at start and at each Load, on a
       large folder, and move it off that thread if it delays heartbeats
       (PR #132 review, non-blocking 4).
       Also open: placing left takes (the "Leave" answer of the orphan
       offer) later, from Audio Files / Clip List (PR #132 review).
7. [x] M7 process split: socket and memfd behind `common/platform`,
       headless `sonora-engine`, `SocketEngine`, `sonora-tui`, `sonora-ctl`,
       the Qt UI on the engine's document (`feature/process-split`; ADR-0007
       M7 update). Still open: the edit controller's `resolve_*` into
       `engine/control`.
8. [ ] Parallel processing graph, buses, sends, VCA, automation in the plan
       (DAW 4).
9. [ ] For the Mix window (Track 3 item 2, `feature/ui-mixer-monitor`):
       - [ ] state block layout 3 with each track's post-fader peak (L/R,
         after pan and mute) and the monitor bus's L/R peak. `Session`
         already has `bus_peak_`; it is not published. Until then the
         strips' meters are labelled IN and the bus's NO DATA, and
         pre/post-fader metering cannot be offered. Proposed in ADR-0013
         (layout 3), which needs its contract reviews before code;
       - [ ] a `ParamId` for the monitor bus gain (and track pan), so those
         ride through ParameterChange too instead of a SetMonitorBus /
         SetMix per step. ADR-0013 §3 (protocol 4: an older engine's
         decoder refuses an unknown `ParamId` and drops the client);
       - [x] FakeEngine publishes the document's gain and mute when an
         update changes them, on a Resync and when it starts, as the real
         engine does; conformance check "the mix follows the document"
         holds both (PR #71);
       - [x] a Resync applies the document's mix (ADR-0009 §4 item 3), and
         a client that leaves mid-ride has the gain of each track it was
         the last to ride put back, so a ride a lost link stranded does
         not stay in the gain atomics. A client attaching mid-ride leaves
         the ride alone (PR #71, review decision). Track 3 removed
         `MixModel::resendGains` (PR #61), which sent every gain on each
         new document and so overrode that ride; the interface now sends
         only a dropped ride's own index, for the one case the engine
         cannot see (a step crossing another interface's reorder or Open,
         `mix_model.h`);
       - [x] `PlaybackController::apply_mix` clears the solo of an engine
         track the document does not have, so an undone AddTrack of a
         soloed track no longer silences the rest. Its fader and mute stay:
         the old plan renders it until the swap (PR #71,
         `playback_control`, rolling and stopped);
       - [ ] A UI's single-index gain restore (`MixModel::dropRide`)
         can be stale if another UI makes two mix-changing edits within one
         round trip. Fix engine-side: each ParameterChange carries the
         document version it was computed against, and the engine drops
         changes older than its last apply_mix. Not a regression; the
         removed resendGains had the same race (#76 review,
         #issuecomment-6249488192 item 1).
       - [ ] FakeEngine bus peaks from its track signal, so the conformance
         suite can check the bus meter's values.
10. [ ] Engine commands the shipped key maps bind and no engine runs yet
        (Track 3 item 4; the window says "not implemented" for each):
        `transport.go_to_end`, `transport.rewind`, `transport.fast_forward`,
        `transport.play_half_speed`. Wired in
        the interface against `FakeEngine::Config::planned_commands`
        (test_ui_keymaps); each needs its handler in
        `install_session_commands()` and in `FakeEngine::engine_commands()`
        together, and then leaves `planned_commands`. `edit.cut`/`copy`/
        `paste`/`duplicate` run in the interface as compounds (Track 3 item
        1, PR #86), and `edit.repeat` and `edit.select_all` too
        (`t3f-repeat`, `t3-multitrack-clipboard`);
        `heal_separation`/`consolidate` are still to build.
        - [x] `track.toggle_input_monitor` (Pro Tools' TrackInput) runs in
          the interface, as `track.toggle_mute` does: Input mode is the
          document's `TrackMix::monitor`, already saved with the session
          (no format or protocol change), and the engine follows it through
          `apply_monitoring`. Both engines publish `kTrackInputMonitor`;
          conformance "input monitor mode". "I" buttons in the Edit
          window's headers and the Mix window's strips
          (`t1-track-input-monitor`).
11. [ ] Session-folder follow-ups (ADR-0018 step 4; #150 review items 1-4
        done in #151, `t1-folder-followups`):
        - [x] ActiveFolder::enter() releases the old folder's flock before
          remove_unreferenced(); delete while still holding it, and unlink
          only the *.state(.tmp) entries holds_no_data() checked (#151
          review N1; `t1-folder-lock-order`)
        - [ ] ADR-0018 §1 step 6 still says the cleanup "can never delete a
          file"; update it for the states-only removal of #151 (#151 review
          N2)
        - [ ] A Save into a subfolder of the untitled folder writes a session
          file whose relative take paths do not resolve; refuse it or route
          it to Save As (§5) (#151 review N3)
        - [ ] main.cpp exit message and the new-session reuse check still use
          ActiveFolder::fresh(); align them with the states-only disposal so
          the journal is right and a New does not become "Untitled 2" (#151
          review N4)
        - [ ] FakeEngine::Config::sessions_root is never set by a rig; cover
          its folder-Load sessions-root branch in a test (#151 review N5)
- [ ] Automation write slice (ADR-0027 §3; read playback of volume and pan
      landed on `t4-automation`, session format 13, protocol 32):
  - [x] Touch, Latch and Write (protocol 33: `ParameterChange` gesture
        and pan; one "Automation Write" step per pass, Write to Latch after
        it; Trim split out below). Per-track live override atomics
        (value, touched) set by the control thread from `ParameterChange`
        with touch and release, played instead of the lane, ramped; a fixed
        `RingBuffer` of `{track, param, frame, value}` written by the audio
        thread for each block a written parameter is live (full: counted,
        never waited on); the control thread drains it into a buffer
        reserved at pass start and applies one thinned `EditAutomation` per
        lane in a `Compound` "Automation Write" at the pass's end. Touch
        returns at the glide time; Write falls back to Latch after a pass.
        `SetMix` then accepts the four modes.
  - [ ] Trim: a relative dB lane summed with Volume in dB; `SetMix` still
        refuses it.
  - [x] The interface: an automation mode selector per track, and the fader
        and pan knob sending `Gesture::Touch` at press and `Release` at
        release (#187; found done by #245).
  - [x] (#282) Touch's return to the static value (also with no lane) and the engine preference
        `--automatch-ms` (not a session setting, ADR-0027 §8; default 250 ms). ADR-0027 §8 slice 4.
        - [ ] (#282) UI: the fader cap snaps back to the static at a written release while the audio
          glides; follow the engine's played gain (post-fader gain in the state block, or a local
          glide over the AutoMatch time).
        - [ ] (#282) UI: `panDrag` saves pan to the document per step even in a written ride; pan
          keeps its static the way gain does.
        - [ ] (#282) Pro Tools-style Latch/Write that keep the static, as Touch now does: `apply_mix`
          leaves live or latched parameters alone while rolling and the engine restores the static at
          the pass's end (B1 alternative not taken; today `MixModel::writes()` is Touch only).
        - [ ] (#282) Engine: a new plan in the middle of a return (any edit) cancels the return and the
          audio snaps to the target over one callback.
        - [ ] (#282 review) `test_touch_with_no_lane_returns_to_the_static_value` compares the audio to
          the test's `expected_return()` model within 1e-4, not to the lane `automation_pass_edits()`
          writes; add an end-to-end check of the played gain against the written lane at the same frames.
        - [ ] (#282 review) A Touch ride begun while rolling and released after a stop is neither saved
          by `MixModel` (`ride_wrote_` sticks) nor restored by `touch()` (Stopped): restore or save on that path.
          Related edge: a Touch moved while STOPPED and released after the transport started saves no
          static (`endRide`: `ride_wrote_` should count only moves made while rolling).
        - [ ] (#282 review) A released Touch on a track with no region in the plan (an empty,
          input-monitored track) gets no glide (the return loop covers only `plan.tracks`).
        - [x] (#313) (#282 review) `PlaybackController::touch()` clears `touched` before it stores the static,
          so the audio thread can aim one callback at the ride; store the static first, or make
          `return_to_` latch the static at the release (one-callback audio/writer difference).
  - [ ] AutoMatch time in the UI Preferences (a protocol message).
  - [x] (#290, #297) Latch/Trim and Write/Trim (mode pair, session format bump), slice 5 of
        ADR-0027 §8. The engine half (Trim lane, session format 16, window 13, protocol 39) is #290.
    - [x] (#297) Slice 5 UI half, after #290: Trim in `EditController::set_automation_mode`; Write and Trim in
      `AutomationModeButton`; `VolumeTrim` touch and release from the fader; the trim offset shown; a
      Volume Trim lane in the lane menu and in `automation_edit`; screenshots of every scene touched.
  - [ ] Automation write slice, ADR-0027 §8 order: (1) writer hardening (done, #252), (2) plan-move and
        Load state (done, #262), (3) per-frame sends and PDC-aligned lanes (done, #271, #279),
        (4) Touch's return and AutoMatch (done, #282), (5) Trim (done, #290 engine, #297 UI); slices 4 and 5 touch `session.cpp`,
        so one after another. Slice 5 must take session format 16, window 13, protocol 39: #277
        (names and colours) took 15, 12 and 38.
  - [x] (#262) `finish_pass` returns before Write->Latch when every lane of the pass is dropped
        (#252 review).
  - [x] (#267, #262 review) `follow_track_owners()` has a fast path when the owners are unchanged;
        `AutomationWrite` has the `is_trivially_copyable` and `sizeof <= 48` static_asserts; each write
        carries its plan row's document track id (`track_id`), so a reorder never files a ride in another
        track's lane.
        - [ ] Bound `follow_track_owners()` for Load and full reorders (still n*n) if engine track counts
          go past ~128 (#262 review N3).
        - [ ] The touch or release in the ~2 blocks between publish and `adopt_track_mix()` reaches the
          audio thread late; make it live if adopt can move the atomics without the race.
  - [x] (#267, #262 review N2) `adopt_track_mix` ran against the residency gate; fixed in
        `PlaybackController::show()` (a plan built in the adopt window now carries its own mix serial),
        with tests that fail on main.
  - [x] (#271, #279) Sends follow automated volume and pan per frame (ADR-0027 §2), and share the
        fader's per-grid lane evaluation (memo per mix call; ctest `sends`
        `test_shared_lanes_are_bit_identical`, `test_worst_block_cost` at 128 tracks x 10 sends).
  - [x] (#271) A track behind an insert chain reads its lanes `L` frames late, aligned across the loop
        wrap (`lane_frame`); only the rows whose owner moved snap their mix (`snap_row_`), the others ramp.
  - [x] (#271) The `AutomationWrite` ring comment says 12 MiB at 128 tracks after the power-of-two
        round-up; `follow_automation` looks ids up in a per-drain sorted id list.
  - [x] (#295) JACK backend: `callback_ns` never decreases (`drivers::MonotonicStamp` clamps to the previous stamp).
    - [ ] (#295 review N1) Count `MonotonicStamp` clamps and the largest one (relaxed atomic, audio-thread
          writer) and have `callback_ns_is_the_monotonic_clock` print them, so a jackd2 DLL step backwards or a
          provisional offset replaced shows up instead of being absorbed.
    - [ ] (#295 review N2) `test_clock_offset`: a case where `cycle_ns` steps back with the offset unchanged
          (jackd2 DLL resync), and correct the test comment: the offset step is not the only cause and the
          rig's period is 2.67 ms, not <= 1 ms. Unverified: the jack conformance run and the RTSan repeat.
  - [ ] (#271 review) `Session`: mark `auto_wrapped_` from the playhead (not `auto_start_`) so a wrap
        during an invalid-plan callback still counts for lagged lanes (at most `L` frames wrong).
  - [ ] (#267 audit) `orphan_writes_` does not count writes with `track_id == 0` (a roll on the initial
        empty plan); count them or say why not.
  - [ ] (#279) A forward cursor for `auto_lane_value()` in the fader's lane path (same result as the
        binary search, reset on seek and wrap, own identity test), and `apply_track_fader()`'s frame
        loop as stretches, as `sum_send()` now does.
  - [ ] (#279 review) `engine.core`: `test_shared_lanes_are_bit_identical` also covers a Touch release
        mid-roll (the `return_at_` return ramp) and a plan republished mid-roll with different lanes,
        both while the lane memo is warm.
  - [ ] (#279 review) `engine.core`: `test_worst_block_cost` (3 x 128-track rigs, 65,536-point lanes,
        320 blocks each) is timed under the sanitizer jobs; cut its block count when sanitized if it
        adds more than a few seconds there.
  - [x] A Load while rolling must ignore the rest of the open pass: `drop_pass()` resets neither `pass_open_` nor `auto_latched_`, and Load does not stop playback, so writes from the old plan can land on the new session's tracks by engine index. `drop_pass` records the pass to skip and the engine clears `auto_latched_`; test it (on PR #178, #178 review). Done: `pass_dropped_` from `Session::automation_pass()`, `Session::forget_latches()` (`t1-load-drops-pass`).
  - [x] (#262) A roll that begins between `drop_pass()` and the Load's `show_document()` opens a pass on the old plan that is not dropped (play just before a Load, or a count-off ending): its Write tracks' writes land on the new session's tracks by index. Drop by the plan the pass started on, not by the pass number read at `drop_pass()` (`engine_control_server.cpp` ~1372 vs ~2647; narrow window, needs two commands back to back).
  - [x] (#225) Apply a ParameterChange's Release (clear touched) even while tracks are moving: the flag is only set or cleared when `!tracks_moving()`, so a Release during a track move is lost and the track keeps playing its fader and writing until the client disconnects or a Load (on PR #178, #178 review).
  - [x] (#262) Carry each track's touched bits in `PlanTrackMix` so the ~2 blocks between a moving plan's publish and `adopt_track_mix()` do not read the previous occupant's hold (stray `stamp_writes` on the arriving track's lane) (#225 review).
  - [x] (#262) Move `Session::auto_latched_` with its track when a plan moving tracks is adopted: Latch while rolling through a reorder stays on the engine slot, ADR-0027 §3 (#225 review).
  - [ ] Touch on a track with no lane: make a release's audio and its written return agree. Return the live fader to the static value, or write no return; today the writer writes a 250 ms return to the static fader but the audio keeps the ridden value (on PR #178, #178 review).
  - [x] (#252) A pass whose lane overflows `kMaxAutomationPoints` must keep the other lanes: thin harder or drop only that edit. Done: thinned again at twice the tolerance up to 4 times, then the lane alone is dropped and named in a held notice (on PR #178, #178 review).
  - [x] (#252) Tests for automation: a Load or a client leaving clears the touched flags; long-pass growth (on PR #178, #178 review).
  - [x] (#252) A merged line's end value `p.at(end)` can differ from the next span's start by one float ulp, which `thin_automation` keeps as a same-frame step pair: snap a line's end to `to` when the line is not cut (suspected; #178 re-review).
  - [ ] `PassWrites::add` finds the lane by a linear scan per write: index by (track, param) if tracks pass ~64 (#178 re-review).
  - [x] (#252) `follow_automation` clamps NaN pan, since `std::clamp` passes NaN through (#178 re-review).
- [x] (#232) Pro Tools record-ready: Record arms the transport, Play starts the take, Stop
      cancels; engine state published to every client (state block layout 6,
      protocol 37, ADR-0009 update of 2026-11-01). Keypad 3 is `transport.record_ready`;
      Ctrl+Space and F12 stay `transport.record`.
- [ ] Record-ready follow-ups from #232: (N1) the keymap essentials should count
      `record_ready` as a way to start a take only when the profile also binds a working
      Play key (the engine never installs it without Play, so no shipped build is
      affected). (N2) In Qt a playhead move from a marker, the counter or a timeline click
      reaches the engine as `transport.locate`, which clears record-ready; check go to end,
      rewind, fast forward and nudge, and add conformance cases for them. (Review) The
      numpad_3 research row and the lines ~655/705 of the key-bindings note still carry the
      old "ambiguous / keeps transport.record" wording ahead of the update sentence.
      rt-engineer + ui-engineer.

### Track 2: model (rt-engineer, ui-engineer review)

1. [ ] `common/json` and `common/model`, in flight on
       `feature/timeline-model`: snapshots, operations, undo, region
       operations.
2. [ ] ADR-0009 proxies before M8 merges: Unverified 3, 4, 6 as written; 5
       and 7 on the laptop, labelled proxies (ADR-0009 update 2026-10-13).
3. [ ] Session reader and writer; fades and crossfades; track types;
       templates, autosave and backups.
       - [x] Save As, Save Copy In, autosave and rolling backups
             (`daw.model.session_mgmt`, `t2-session-mgmt`, protocol 29,
             ADR-0018 update of 2026-10-27): ModelAction::SaveAs links or
             copies the media into a new folder and moves the session
             there; Save Copy In stays, with or without the audio; the
             engine autosaves every 60 s and after each take
             (`--autosave-seconds`); each save keeps the replaced file, 20
             by default (`--backups`), pruning only this stem's rotated
             backups and never a symlink. File menu, Save As dialog,
             Shift+Ctrl/Cmd+S (unverified).
       - [x] Session templates, model half (`daw.model.session_mgmt`, ADR-0030, #272): the
             on-disk layout, `SessionModel::saveAsTemplate`/`templateList`/`newFromTemplate`
             (regions and sources dropped), no format or protocol bump. Record and the other
             take-starting commands are refused while the engine sits in a template's folder
             (`take_commands()` in `contracts/api/command.h`).
       - [x] (#291) Template menu and browser: File > Save as Template... with a name and a
             "Markers" check box calling `saveAsTemplate`; New from Template, a list beside Open
             with date, track count, rename and delete, `app.save_as_template` /
             `app.new_from_template` (no Pro Tools default key exists, none bound); screenshots.
             - [ ] (#291) Rename a template through the engine once a template action exists, so the name
               inside the file follows the folder's (today the folder and file are renamed, the stored name is not).
             - [ ] (#291 review) `templateIsFree` compares absolute, not canonical, paths; use
               `canonicalFilePath` for the engine folder and the template folder.
             - [ ] (#291 review) Click Rename and Delete in a live window and record it in a PR (only
               model-level tests exist).
             - [ ] (#291 review) Template Delete: clear the read-only attribute before removing a file on
               Windows and stop at the first failure, so a 0444 plugin file (#289) cannot leave a
               half-deleted template; `remove_without_following` re-checks `is_link` on each directory
               before descending (or `openat`/`O_NOFOLLOW`) to close the enumerate-to-recurse swap.
             - [ ] (#291 review) `test_session_templates`: nested-symlink, dangling-link, `.sonora-link`
               and `.WAV` cases in `delete_never_leaves_the_templates_folder`.
       - [ ] `NewFromTemplate` engine action (protocol bump): the engine makes the new folder from the
             template and enters it, never the template's folder (ADR-0030 §3). Until then New from
             Template writes into the template folder on every use (`ActiveFolder::enter` makes
             `Audio Files/`, an engine autosave goes to its `Session File Backups/`) (#272 review).
       - [ ] Template categories (one subfolder each, Pro Tools' template groups); grey out a template
             newer than this build (`file_format_version`) in the browser.
       - [ ] (#272 review) `SessionModel::inTemplateFolder` compares `cleanPath`, not canonical paths; a
             symlinked templates dir (or `$SONORA_TEMPLATES_DIR` == sessions dir) misroutes Save As
             after a failed New from Template.
       - [ ] (#272 review) Template names accept Windows-reserved names (CON, NUL), trailing dots and
             spaces before the extension; refuse them in `session_name_problem` before the ASIO port (ADR-0008).
       - [ ] (#272 re-review) `take_commands()`: `transport.toggle_cycle` (and `cycle_selection`) turn on
             loop record like `toggle_loop_record` but are not in the list, and the catalog test filters
             by id substring so it misses them; add them or match on what a command does, not its name.
       - [ ] (#272 re-review) The engine's `starts_a_take()` and the conformance list name the take-starting
             commands separately from `take_commands()`; derive them from it.
       - [ ] (#272 re-review, suspected) `making_from_template_` may stay set if the engine dies with the
             Save As in flight; make sure the disconnect path calls `openWasLost`.
       - [ ] Save Copy In's session-format option: write an older format
             version for an older build; needs a downgrading writer in
             common/model.
       - [x] (#323) Autosave of an untitled session: today only a session with a
             file is autosaved, so a crash before the first Save keeps the
             takes (orphan offer) but loses the edits; an autosave in the
             untitled folder must not look like data to the empty-folder
             cleanup or block the first Save's rename. Done: `Untitled n/Session File Backups/Untitled n.autosave.sonora`;
             a crash or exit keeps it, a deliberate leave or the first Save removes it (ADR-0018 update of 2026-11-03).
       - [ ] (#323) Interface: "Unsaved recordings" lists a folder that holds only an untitled autosave and offers
             to open it (today only folders with `.wav` takes); a "Discard" quit sends a discard first, because the
             engine cannot tell it from a crash.
       - [ ] (#323 review) test_active_folder: a deliberate leave of an Untitled folder holding a take and the
             untitled autosave removes only the autosave. test_control: a first Save that fails (rename done, write
             refused) leaves the untitled autosave in place.
       - [ ] (#323 review) engine_control_server: a cleanup-only saver Done defaults to Kind::Save and decrements
             `saves_in_flight_`, so an untitled autosave queued behind a non-renaming Save can land after
             `drop_untitled_autosave`; a New session on a folder `fresh()` sees empty while an autosave is in flight
             skips `fence_saver` and leaves it in the reused folder; after a first Save renames and then fails to write
             no autosave runs until a Save succeeds (tell the operator). Sequence files named only by the untitled
             autosave stay until the next clean after the first Save.
       - [ ] Preferences for the autosave interval and the backup count
             (engine settings over the wire; command-line only today).
       - [ ] Recover an autosave in one step: opening it today saves in
             place in "Session File Backups/"; offer "restore over the
             session file" instead (Pro Tools' recovery prompt).
       - [ ] Save As progress for large copies across volumes: one Notice
             at the start today; per-file progress and a cancel.
       - [x] a failed autosave leaves covered_revision_ at the revision it
             tried, so it is not retried until the next edit; restore it on
             failure (#164 review; `t2-session-followups`)
       - [x] sweep_partial_copies deletes every "*.part" in Audio Files/ and
             MIDI Files/ on every folder enter and misses subfolders; match
             only "<media name>.part" and recurse like save_as (#164 review;
             `t2-session-followups`)
       - [x] a Save As copy is not paced while a take may start; refuse
             transport.record during a Save As copy, or pace the copy per
             checkpoint (exFAT, no hard links) (#164 review; refused, with
             toggle_record and punch, in the engine and FakeEngine;
             `t2-session-followups`)
       - [x] a Save As that fails in a pre-existing empty folder leaves its
             links/copies there, so a retry is refused "not empty"; remove
             what this call put in it (#164 review; `t2-session-followups`)
       - [x] finish_save_as fences the saver before it knows the folder can
             be entered; check folder_change_refusal() first (#164 review;
             `t2-session-followups`)
       - [x] a test of autosave_file_of for rotated backup names, C++
             rotated_backup_stem against the Qt regex, so the two cannot
             drift (#164 review; `t2-session-followups`)
       - [x] SessionFolder::enter cleared autosaves_written_ on a folder
             switch, so a returning autosave moved the saver's own autosave
             aside as a crash's; keyed by path, never cleared (#164 review;
             `t2-session-followups`)
       - [x] #157/#158 review follow-ups (`t2-timeline-followups`):
             region_fades test_fade_gains_by_hand pins each shape's gain at
             hand-computed points, independent of `fade_in_gain`;
             playback_control test_duplicated_region_is_heard_twice (a
             second PlaceRegion of one source, both copies through
             process()); a centred crossfade moved to one side at full
             length says "Crossfade moved before/after the cut", not
             "shortened" (ADR-0021 §4; ui_edit test_fades).
4. [ ] MIDI spec and ADR, then MIDI in the model (DAW 6).
       - [x] ADR-0014 and `brain/specs/midi.md` written (`docs/midi-adr`);
             revised with the rt-engineer and plugin-engineer reviews (PR #93);
             **accepted by the owner 2026-10-19**, O1–O8 as recommended (M-0).
       - [x] M-1 timebase (`m1-timebase`): `MusicalMap` in `common/model`,
             frames ↔ ticks ↔ bars|beats at 960,000 per quarter in portable
             128-bit integers, 64-bit fast path, batch API, negative frames
             by floor division, out-of-range refused; tempo bounds (O7) in
             `settings_problem`; session format 4, v3 → v4 clamps bpm and
             rounds meter denominators with a report per change; `ui/qt`
             bars|beats, grid, snap and ruler on `MusicalMap`;
             `measure_musical_map` (GCC; no MSVC toolchain here or in CI).
       - [x] Follow-ups from the #98 review: a load repair is a
             `model::Repair` (key path, old, new, why), shown one held
             notice each in the footer until dismissed, the session opening
             modified so Save writes the current format; the Transport
             window's tempo list reads one map (n log n, was n²); the
             Bars|Beats ruler thins labels by powers of two of bars instead
             of losing them past 4096 bar lines.
       - [x] M-1 model (`m1b-midi-model`): track kinds (audio, MIDI,
             instrument); MIDI playlists of regions that are windows onto
             shared, copy-on-write sequences in ticks, events inline;
             `midi_sources`; `MidiRouting` by port name; the frames/ticks
             timebase tag on `MoveRegion`, `TrimRegion`, `SplitRegion`,
             refused by name on a mismatch (A26); `AddMidiSource`,
             `PlaceMidiRegion`, `EditMidi`, `SetMidiRouting`; session format
             5 (v4 → v5 fills `kind` and `midi_sources`; frozen
             `v5-midi.sonora`), undo window format 5, `kProtocolVersion` 7;
             FakeEngine and the engine leave MIDI tracks silent and say so.
             `SetInstrument`/`RemoveInstrument` and the `instrument` key
             move to M-5. Unverified 6 measured: over the caps (`midi.md`
             §4.6).
       - [x] Unverified 6's decision, before M-4: ADR-0015 (PR #102),
             accepted by the owner 2026-10-20 with O1–O5 as recommended:
             canonical chunks, binary sidecar files, a chunk table in the
             window, a 2^24-entry budget.
       - [x] M-1c PR 1, storage and format (`m1c-midi-storage`):
             `sha256_hex` in `common/base`; the `.msq` codec, canonical,
             bounded, fuzzed (`midi.md` §4.4.1); session format 6, each
             sequence in `MIDI Sequences/<sha256>.msq`, v5 → v6 moving
             #100's inline lists at the first save (O5); a missing or
             damaged file opens its regions silent, not editable, kept
             (O2), its reference in undo window format 6; the interface's
             saver writes sidecars tmp + `fdatasync` + rename before the
             session file with one folder `fsync`, a hash-keyed written
             set and in-memory reference sets, and cleans up per O4,
             never while recording; `ModelAction::Load` carries a session
             bundle, `kProtocolVersion` 8; `midi_max_entries` (engine
             setting, 2^24): undo evicted first, edits over it refused,
             sessions over it refused at open, a Notice from 90 %.
             Measured: ADR-0015 Unverified 2 and 6 (`midi.md` §4.6).
       - [x] M-1c PR 2, chunks and protocol: `MidiSequence` as a spine of
             canonical 4-quarter chunks with cumulative counts, shared by
             undo steps (§1, §2); the window's chunk table and a Snapshot
             in parts of at most 16 MiB, encoded off the document thread
             (§4); the budget counted per chunk; ADR-0015 Unverified 1, 3
             and 7 (rt-engineer, ui-engineer).
       - [x] M-1c PR 2 also carries Load in parts (client to engine), so
             File > Open reaches the 2^24 budget; until then a bundle over
             64 MiB is refused by name (ADR-0015 update of 2026-10-20).
       - [ ] M-1c PR 2 follow-ups: at the 2^24 target the replica's window
             decode spends about 1 s in `History::restore` recounting each
             step's charge, on the UI thread (decode on a worker, or carry
             the charges); ADR-0015 Unverified 3's attach time over the M7
             socket is unmeasured; a single chunk, or a single sequence
             file in a Load, over 16 MiB is refused by name, not split.
       - [x] Sequence-file fsyncs run on the UI thread until the saver thread exists (ui-engineer, #109): gone with M-1c PR 3; the engine's saver thread writes them.
       - [ ] A MIDI region whose sequence file is missing is not drawn differently: the first MIDI region drawing marks it ("MIDI missing") and refuses edits on it by name (ui-engineer, #109).
       - [x] M-1c PR 3 (`m1c3-engine-saver`), **before the first M-4 PR
             that records MIDI** (architect, #109): the engine is the sole
             owner of `MIDI Sequences/`. File > Save is `ModelAction::Save`
             (protocol 11, path and bytes); the engine's saver thread
             (`engine/control` `session_saver.h`) writes sequence files,
             the session file and cleans up through `common/session_files`
             (new, layer 2; the interface's writer and cleanup are gone);
             while a take is open it waits for the disk thread's checkpoint
             counter to move, one save per bump, says "Saving after the
             next checkpoint", and cleans up after the transport stops.
       - [ ] M-1c PR 3 leftovers, with M-4: takes over the budget kept
             unplaced with a Notice; rebuilding a missing sequence from its
             take file (O2, with M-4's SMF reading); ADR-0015 Unverified 5
             (capture overruns with paced sidecar writes during loop
             recording on 8 audio and 4 MIDI tracks) needs M-4's MIDI
             takes and the laptop; the session file's rotated backups and
             autosave are still item 3's.
       - [ ] Save over the 64 MiB message cap (#127 review, suspected, not
             traced): a Save is one `ModelRequest.op`, capped at
             `kMaxModelBytes` (64 MiB), while session files may reach
             256 MiB. Check what `ReplicaDocument::send` does when
             `split_frames` refuses an oversize message; if it drops it
             silently, Save waits out the patience and retries forever.
             Refuse it by name up front instead.
       - [ ] ADR-0014 §9's phases in order: M-2 backend MIDI ports, M-3 playback to ports,
             M-4 recording and SMF take files, M-5 instruments
             (plugin layout 2, exit part 1), M-6 SMF interchange (exit
             part 2), M-7 the UI.
       - [ ] Researcher, before M-2: ADR-0014 Unverified 1–3 (PipeWire
             MIDI timing, port names across replug, UMP devices) and 5
             (vendor behaviour, with the PT-RG pinning).
5. [x] Solo safe in `TrackMix` (`track2-solo-safe`): `TrackMix::solo_safe`,
       session format v3 (v2→v3 fills `false`; frozen `v3-solo-safe.sonora`),
       op codec and undo window format 4, `kProtocolVersion` 6; the engine's
       `Track::solo_safe()` exempts a track from the implicit mute in
       `Session::process()` (its own mute still applies). The Mix window's
       Ctrl-click and implicit-mute outline followed (Track 3 item 2).
6. [ ] Mix and plug-in undo history, separate from the edit undo (owner
       decision 2026-10-14, recorded in ADR-0009's 2026-10-14 update, item
       4): `SetMix` (fader, pan, mute, solo), `SetInsertBypass` and
       `SetInsertParams` each make a step there, and a compound's mix
       members make one step together. Edit Ctrl+Z and the edit undo table
       are unchanged. Needs its own design first: what a step stores and
       restores, its bound, whether it replicates, how a step whose insert
       or track was removed by edit undo is shown or skipped, whether
       `SetMonitorBus` belongs in it, and its key binding. Not part of the
       compound-operation implementation.
7. [x] Compound operations (ADR-0009 update 2026-10-14): PR #75, with an
       interim limit of 64 members (5 to 7.5 ms on 2,000-region playlists).
8. [x] Compound limit raised from 64 to 256 (ADR-0009 note 2026-10-18,
       `kProtocolVersion` 5): local validation of the touched range ±1 and
       its crossfades, range-local `overwrite()` and
       `drop_broken_crossfades()`, audited against the whole-playlist
       versions after every member in Debug and in the model's tests. 256
       is the largest measured limit under 10 ms on 18 × 2,000 regions
       (3.8 ms cut-like); 1,024 costs 11 to 12 ms.
8a. [ ] Toward 4,096: what is left per member is shifting the region
       vector on every split or removal (O(n) element moves). Needs either
       a region storage that splices in O(log n) or batched members
       (`ShiftRegions`, a multi-region remove), with an ADR first, since
       `Playlist::regions` is a public vector.
9. [ ] FakeEngine adds its closed takes to its document, as the control
       server does (`add_closed_take`): a "Record" compound, its notices,
       and a refused take's TakeFailed. Then UI tests see a compound arrive
       from the engine (PR #75 ui-engineer review, item 5). contracts/api.
10. [ ] `daw.model.tracks` follow-ups (ADR-0023). The core ops landed:
       RemoveTrack, DuplicateTrack, reorder and add with the mix moving at
       the plan swap, protocol 28. Left, each its own line:
       - [ ] VCA masters as a track kind: `ui.mixer.vca`.
       - [ ] Folder tracks and track stacks: `ui.mixer.folders`.
       - [x] A master track: the Master is the monitor bus (ADR-0024); aux buses and sends are
             ADR-0022's, and a track's sends go with it (ADR-0023 §3).
       - [ ] New Tracks offers mono audio only: MIDI and instrument kinds
             once MIDI plays (ADR-0014 M-3) and instruments are hosted
             (`midi.instrument_tracks`); stereo once an engine track
             captures two inputs.
       - [ ] The Duplicate Tracks dialog's choices (alternate playlists,
             inserts, number of duplicates): the model has `all_playlists`
             and `inserts`; the UI sends the defaults.
       - [ ] Logic's New Track with Duplicate Settings (Cmd+D): a
             DuplicateTrack option that copies no regions; Cmd+D is
             unbound until then.
       - [ ] Delete, duplicate and move every selected track, as Pro Tools
             acts on the track selection; the UI acts on one.
       - [ ] Reorder by dragging a track header or a mixer strip.
       - [ ] Closed takes are placed by engine position (`closed_take.cpp`,
             `track_at(document, f.track)`): placed by
             `Track::document_id()`, a closing take would no longer pin its
             track's row (ADR-0023 §5).
       - [ ] A fader ride step that lands while tracks are moving is
             dropped (ADR-0023 §4): resend the rider's last value once the
             swap is done.
       - [ ] adopt_track_mix() writes set_input(m.input) for an armed track
             during a take, unlike apply_mix(); skip the input for armed
             tracks while a take runs so a take's file never changes input
             part way (#162 review, ADR-0023 §4)
       - [ ] While tracks are moving every fader ride step is dropped, not
             just one; resend the rider's last value at adoption (#162
             review)
- [ ] Automation in the model, after ADR-0027's first slice:
  - [x] `DuplicateTrack` carries an automation flag (Pro Tools' dialog
        checkbox); today a duplicate always copies its lanes.
  - [x] Conformance (#197 review): DuplicateTrack with automation=false over
        the real and the fake engine: the copy arrives with no lanes and
        its source's mode (ADR-0023 update 2026-10-31).
  - [x] Automation follows edits: moving, cutting, pasting or deleting
        regions moves the automation under them, as Pro Tools' "Automation
        Follows Edit" option, one `Compound` with the region edit.
  - [x] (#254) Automation Follows Edit on a lane at `kMaxAutomationPoints` (65536)
        made apply refuse the whole Move or Clear Compound. Done: the region edit
        goes ahead; flat-run points in the span go first; a lane still over is left
        behind, named in a held notice (ADR-0027 §7, update 2026-11-02).
  - [x] (#263) #254 review: a document-level test that thins a lane through `EditController`
        and undoes it in one step.
  - [x] (#263) #254 review: the doubled `//` line in `automation_edit.h` is removed.
  - [ ] #254 review: sloped collinear points are not dropped, only flat runs; a linear-time
        tolerance thinning would let more full lanes follow. A Range clear on several tracks
        puts every lane left behind in one notice; per-track wording may read better.
  - [x] Owner question, default taken: automation per track (Logic) rather
        than per edit playlist (Pro Tools); revisit if the comping workflow
        wants Pro Tools' behaviour (ADR-0027, alternatives).
  - [x] (#317) Mute, send level and send pan as `AutomationParam` values, and
        lanes on aux returns and the Master (strip-keyed, with ADR-0024's
        strips); a session format bump. Model half: format 18, window 15, protocol 41, ADR-0027 §9.
  - [ ] (#317) Plan builder and audio thread play mute, send level/pan, aux-return and Master lanes (Track 1);
        automation mode on aux returns and the Master (BusMix / MonitorBus), until then strip lanes play as Read;
        send mute as an `AutomationParam`.
  - [ ] (#317) Automation Follows Edit on a mute lane: the vacated span must step, not ramp
        (`ui/qt/src/automation_edit.cpp`); `apply` refuses such a move whole today. UI: `clamp_lane_value` and
        `lane_position` for SendLevel and Mute, and lane menus for mute, send, bus and Master lanes.
- [x] automation (ADR-0027) follow-ups, after #174 merges:
  - [x] `model.cpp` `automation_points_problem` refuses a point at `kMaxInteger`, or lets `EditAutomation`'s range reach it, so the whole-lane `EditAutomation` over `[0, kMaxInteger)` can always remove every point; today a lane loaded with a point at 2^53-1 can never be emptied (#174 review).
  - [x] `plan_builder.cpp` `gain_of_db()` calls core's `auto_gain_of_db()` (exposed in `playback_plan.h`) instead of duplicating it; `session.cpp` hard-codes -144 and 24, so a lane and a fader at one dB cannot drift apart (#174 review).
  - [ ] `brain/specs/session-format.md` automation: the 2^53 - 2 point limit tightens v13 without a version bump, because no writer (`EditAutomation`, the UI clamp) could ever store a point at 2^53 - 1, as the crossfade note does for v2 (#190 review).

### Track 3: UI (ui-engineer)

Against `common/model` and `FakeEngine` now; wired to M4 when it lands.

- [x] Marker added while playing takes the engine-side playhead timestamp, not the last UI tick (it can be off by tens of ms).
      Done: marker.add reads the state block when it runs (`ShellModel::readTransport`); a stale read or a dead engine falls back to the last tick; no protocol change.
- [x] ui.mixer.views: label the insert bank toggle "Ins F-J" so it is not confused with the sends' "F-J" in the Mix header.
- [x] Memory Locations length column uses the main counter format, not always min:sec. (format_length() in time_format; columns narrowed to fit timecode; scene edit-markers-timecode.)
- [x] (#215) `ui.editing.markers` format_length Bars|Beats: borrow the beat count from the meter at the span end, not the start (the `beats < 0` branch uses tempo_at(position)); add tests for a tempo or meter change inside the span and for a marker past the last tempo point (PR #179 review).
- [x] (#215) Regenerate docs/images/sonora-ui-edit-markers.png with the narrowed Memory Locations columns; it still shows the old layout (PR #179 review).
- [x] (#215) Fold the edit-markers and edit-markers-timecode capture scenes into one scene with a counter-format parameter (PR #179 review).
- [ ] Screenshot scenes edit-markers, edit-nudge and edit-repeat fail with "session is still opening" because they send commands before the engine answers Load: give ShotContext a shared wait-for-open helper instead of per-scene retries (PR #179 review).
- [x] Capture scenes edit-markers, edit-nudge, edit-repeat failed with "session is still opening": ShotContext got a shared when_open() (screenshot_scene.h), used by them and by edit-tracks and edit-markers-timecode in place of the per-scene retries; edit-markers picture regenerated.
- [x] (#255) Same "still opening" refusal remains in the edit-undo-history scene (edit.repeat) and mix-solo-safe (solo safe); wrap their apply in when_open().
- [ ] Capture rig `when_open()` (`screenshot_scene.h`) follow-ups (PR #184 review):
  - [x] (#255) Print a stderr line when `when_open()` gives up after 30 tries, so a missing open is not silent.
  - [x] (#255) `when_open()` probes with Undo, which is unsafe with a non-empty history: probe with a read-only is-opening query, or document the empty-history precondition.
  - [ ] A helper that wraps `apply` to remove the awkward nested-lambda form in the scenes.
  - [ ] #255 review: the mix-automation-write scene shows three distinct modes, not four: make the second strip Trim/Off.
  - [x] (#268) #255 review: `docs/images/sonora-ui-mix-automation-selector.png` was missing on main; regenerated and committed.
- [ ] `ui.mixer.sends` follow-ups (ADR-0022):
  - [x] Send and aux fader rides as live parameters (`ParamId` for send level and aux gain): today each step is a SetSendMix or SetBusMix, a revision per step.
        Done (engine side, protocol 34, ADR-0022 update of 2026-10-31): `ParamId::SendLevel` and `AuxGain`, addressed by `ParameterChange::id`.
  - [x] The Mix window's send and aux faders ride with `ParamId::SendLevel` and `AuxGain` (touch, move, release), one SetSendMix or SetBusMix at release; send_model.h still sends one per step.
        Done: press, moves and release around levelDrag and auxFaderDrag; steps are live, the release is one SetSendMix or SetBusMix. Touch/Release gestures are not sent (the track fader sends none either).
  - [ ] Aux return meters, post-fader, in the state block (state layout bump); the aux strip shows none yet.
  - [ ] A send removed by a plan swap stops on the swap's block; fade it out over one block, as a chain's miss is faded.
  - [ ] Pro Tools' expanded send view (a send's fader on the strip) and Alt-click "assign to all selected tracks"; a key binding for the A-E / F-J bank, `"verified": false` until checked.
  - [ ] Two sends of one strip to one bus, which Pro Tools allows (ADR-0022 open question): key the delay-line pair on the send.
  - [ ] Releasing Alt mid-drag falls back to the old per-step SetSendMix path in `levelDrag` and `auxFaderDrag`: keep the ride on the live parameter until release (on PR #194).
  - [ ] The refused-save revert for send and aux rides is untested: it needs a refusal hook on the fake engine or document. The "send being ridden is gone" path can be driven by removing the send through the controller mid-ride (on PR #194).
  - [ ] `test_sends` `ride_ends_are_never_lost`, aux-removed scenario, asserts only `revision() >= rev+1`, so it passes without the save: assert `revision == rev+2` and that no revert is sent for the gone bus (on PR #194).
  - [ ] A send moved to another slot mid-ride is treated as gone, so the engine is not reverted: track the send by identity, not slot (on PR #194).
  - [ ] `sendLive` does not skip a step whose clamped level is unchanged: skip it, as `panDrag` will (on PR #194).
  - [x] Send reassigned in the same slot (Assign Send) kept send_gain_ across the swap, so the new bus started at full level: the session stores each send's destination AuxSum and ramps it in from silence when it changes (#163 review). The old bus's fade-out stays with the removed-send line above.
  - [x] A track's first send (or its last one's removal) changed its bus edge's pair (TrackOut to TrackFader) and reset its PDC delay line, a dropout of the compensation delay on the dry path: a TrackFader split for sends alone keeps the TrackOut's id (#163 review).
  - [x] engine/core test_sends: a send kept across a plan swap (other edits republish) continues its ramp and delay line with no step in the output (#163 review).
  - [x] FakeEngine refuses AddBus past a configurable max_buses (default 32) with the engine's wording; conformance case for it (#163 review).
  - [x] PDC line budget with sends: a return with no input takes no line, and the edges into the bus get lines before the sends. Measured: at 18 tracks, 32 buses and every send slot used, the dry mix lost lines before; 128 lines stay the default, documented in PlaybackConfig (#163 review).
  - Aux inserts, output assignment, solo and I/O-setup bus paths are `ui.mixer.io`.
- [ ] `ui.mixer.io` follow-ups (ADR-0024). Landed: every strip's output (the Master or an aux bus, subgroups, loop-free, PDC-aligned), aux solo with implicit upstream solo, the Master strip (the monitor bus), the output chooser (protocol 30, session format 12). Left, each its own line:
  - [ ] compensate() treats a bus with no send as silent and releases its return's delay line on the swap that removes the last send: keep the line while a removed send fades out, and drop the silent shortcut for a bus with an active insert (aux inserts) (#165 review)
  - [ ] Aux and Master inserts: PluginHosting resolves chains by TrackEdit; key it by strip so an aux return and the Master can host a chain, with the delay line kept while a tail plays (ADR-0024 section 5).
  - [ ] Hardware output paths and the I/O setup page: named paths mapping pairs of the device's channels (the UMC1820's 10 outputs), an output naming a path, a sink per path aligned with the Master; needs the device's channel counts in Hello (ADR-0024 section 5).
  - [ ] Aux and Master meters in the state block (a layout bump), and the Master's output pair chosen in the Mix window (ADR-0024 section 5).
  - [ ] Show implicit solo on the strips, outlined as Pro Tools does (ADR-0024 section 5).
  - [ ] A rerouted strip's edge starts a fresh delay line, a cut at the swap: ramp it (ADR-0024 section 6).
  - [ ] Session::process() loads every aux solo flag once for aux_solo and again in feeds_solo(); a solo cleared between the two loads mutes every unsoloed track for one block. Load the flags once per callback (#168 review)
  - [ ] test_routing: add a PDC case for a latent insert on an intermediate bus (track -> bus A -> bus B -> Master against a dry track) (#168 review)
- [ ] `ui.mixer.views` follow-ups (D2, after #175 merges):
  - [ ] Emit `sessionOpened` also on the "Opened the unsaved recording" recovery path (`session_model.cpp` ~1545), with a test (#175 review).
  - [ ] `test_mix_layout` resets views by emitting `sessionOpened` by hand; add a check that a real `openSessionFile` emits it and a refused Open does not (#175 review).
  - [x] Label the insert bank toggle "Ins F-J": two bare "F-J" buttons sit side by side in the header (#175 review).
  - [ ] `test_mix_layout` asserts only that `sendBankFJ`'s text differs from "Ins F-J"; pin it to "Sends F-J" (PR #182 review).
  - [ ] At 1280 px the grown F-J header buttons sit over the tail of the elided `mixNote`: bound the note's right edge to `viewControls.left` and check at 1280x720 (PR #182 review).

1. [ ] Arrange view: tracks, rulers, waveforms, regions; move, trim, split,
       edit commands, undo/redo; edit modes, Smart Tool, grid and nudge;
       zoom; fades; clip gain; markers.
       - [x] Fades and crossfades (`feature/ui-fades`): keys, Smart Tool
             corners, Clear; the Fades dialog (#913) and batch fades on several tracks (#957) landed later.
       - [x] A crossfade made in the Edit window drops the fades at its
             cut, as Pro Tools does: SetFade 0 for each, then the
             SetCrossfade, as one "Crossfade" `Compound`, one undo step
             (`t3-crossfade-drops-fades`; ui_edit
             test_fades_against_crossfades). Hidden fades in documents made
             elsewhere or by older builds are still counted and named.
       - [x] common/model refuses a crossfade that overlaps the region's
             own fade at its other end, in `playlist_problem`; edge-moving
             edits, crossfade clears and punches shorten the fade instead,
             and the loader repairs older v2 files the same way, reporting
             each shortened fade on Open (PR #69).
       - [x] The take's report names any neighbour's fade the punch
             shortened (`RecordTake` runs `fit_fades_to_crossfades`). Pro
             Tools truncates the fade and never refuses the record; the
             operator still hears what changed (PR #69 review, note 3):
             `TakeAdded::fade_notices`, one engine Notice each, "take 4
             shortened the fade-in of "Gtr" on track 2 from 250.0 ms to
             240.0 ms to make room for its crossfade"; only edges the take
             did not cut are compared (`t3-punch-fade-notices`; ctest
             closed_take test_a_punch_names_the_fades_it_shortened).
       - [x] Cut, Copy, Paste, Duplicate, and Clear and Separate on a range:
             each one `Compound` with a label ("Cut", "Paste"), within
             `model::kMaxCompoundMembers` (`feature/ui-clipboard`, PR #86;
             `edit_clipboard.h`, ui_clipboard). One track's selection, as
             the selection model has; Shuffle refused by name.
       - [x] Repeat (`edit.repeat`, Alt+R, Edit > Repeat…): the key asks
             for the number of repeats in a dialog (offering the last one)
             only when there is something to repeat; the count comes back as
             the command's argument. The copies go end to end after the
             selection, overwriting what they cover, as one "Repeat"
             `Compound` whose size is counted before it is built, so a typed
             2147483647 is refused by its size; Shuffle refused by name
             (`t3f-repeat`; ui_clipboard test_repeat, test_menu).
       - [x] Multi-track selections and their clipboard: a Selector drag
             across lanes, or Select All (`edit.select_all`, Ctrl+A, Edit >
             Select All), leaves a range on several tracks (`Selection::
             tracks`). Cut, Copy, Clear, Duplicate, Repeat and Separate act
             on every track of it as one `Compound`, the member limit counted
             over the whole gesture. The clipboard keeps one lane a track,
             empty ones included; Paste puts lane i on the track i below the
             selected one, as Pro Tools does, and like Pro Tools leaves out
             lanes past the last track: the paste goes ahead and the status
             line names what was left out ("Pasted 2 of the clipboard's 3
             tracks: there is no track below Keys for what was copied from
             Keys."); a paste whose regions would all fall past it is refused.
             Fades and trims to the insertion point refuse several tracks by
             name (`t3-multitrack-clipboard`; ui_clipboard
             test_several_tracks, test_menu).
       - [x] Markers and memory locations (`t3j-markers`; ui_markers):
             `marker.add` (Pro Tools' keypad Enter, Edit > New Marker…, the
             Markers ruler's +) asks for the name while stopped and drops
             "Marker N" at the playhead at once while rolling; a selected
             range makes a selection marker over it. Each add and clear is
             one undo step. The Markers ruler under the time rulers draws
             them; a click recalls one (insertion point or range, never
             snapped, the view paged to it), Alt-click clears it. The Memory
             Locations window (`window.memory_locations`, Ctrl+keypad 5)
             lists them in the main counter's format, a click recalls, × clears.
             Still open:
             - rename a marker: the model has no operation for it
               (`AddMarker`/`MoveMarker`/`RemoveMarker` only), so a
               `SetMarkerName` op is a common/model change first;
             - drag a marker along the ruler (`MoveMarker` exists);
             - Pro Tools' memory location properties (zoom, track show/hide,
               the selected tracks) need fields in `Marker` and a session
               format change;
             - recall by number (keypad `. N .`) needs chord sequences in the
               key map schema (research §4 item 2);
             - recall moves the playhead once `transport.locate` exists
               (Track 1 item 4); a marker line through the lanes;
             - Logic's marker keys, once confirmed against its guide.
       - [ ] Shuffle's ripple for the clipboard once `ShiftRegions` exists
             (ADR-0009 update 2026-10-14, item 5).
       - [x] One clipboard lane pasted into a selection on several tracks
             fills each of them, as Pro Tools does: one "Paste" `Compound`,
             the member limit counted over every track, the selection kept
             across them. A clipboard of several lanes keeps its layout on a
             wider selection; a selected region pastes on its track only
             (`t3k-paste-fill`; ui_clipboard test_several_tracks, test_limit).
       - [ ] A clipboard copied in another session pastes nothing today
             (refused by name: its sources are not in this pool). Pro Tools
             copies the audio across; that needs `AddSource` members and the
             files copied into the session folder first.
       - [x] The compound rule for every sender (PR #75 ui-engineer
             review, item 4), for the Edit window's senders (PR #86):
             - one gesture is one compound and one undo step; the UI never
               splits an operator's edit across compounds;
             - over `model::kMaxCompoundMembers` (the constant, never a
               literal) the UI refuses before sending, changes nothing and
               says so in operator words ("Paste needs 300 changes; at most
               256 in one edit. Nothing was pasted."), not the
               model's "operation 257 of 300";
             - build to the fewest members: Shuffle's ripple waits for
               `ShiftRegions` (one member a playlist), and until then a
               Shuffle edit that would ripple more than fits is refused;
             - a `ui/qt/tests` case per sender at the limit and one past it.
             256 since Track 2 item 8: an 18-track paste of about ten
             regions a track, with its overwrite splits, fits. Still open
             for the Mix window's Alt-click (Track 3 item 2).
       - [x] The undo and redo text: "Undo Paste", "Redo Trim", from the
             history's step labels, as `SessionModel::undoText`/`redoText`
             and the Edit menu's first items (PR #86).
       - [x] ReplicaDocument sends one Resync per loss, not one per failed
             update, and keeps the last good document on screen while it
             waits, refusing edits meanwhile (PR #75 ui-engineer review;
             PR #86, ui_replica_document).
       - [x] The Undo History window (`window.undo_history`, Edit > Undo
             History; no profile key, since neither Pro Tools nor Logic
             documents one): every step undo can reach, oldest first, the
             undone ones in italics below a line. A click on a done step
             undoes it and every later one, on an undone step redoes up to
             it, as Pro Tools does; Undo All and Redo All. Each step is its
             own Undo or Redo request, as the key pressed that many times.
             A refusal in the window (offline, behind the engine) comes
             before anything is sent; one from the engine is reported for
             its step, the steps after it already sent. A
             history that has dropped its oldest steps says undo stops at
             step 1 (`t3i-undo-history`; ui_undo_history,
             ui_replica_document a_history_jump_is_one_request_a_step).
             Still open: Pro Tools' creation times, and Clear Undo Queue,
             which needs an engine request.
2. [ ] Mixer view on the monitor bus: fader, pan, mute, solo, metering.
       - [x] `feature/ui-mixer-monitor`: fader rides heard through
             ParameterChange and saved by one SetMix at release; typed gain
             and pan in the readouts; Ctrl-fine pan; Alt-click solo/mute
             all; strips read the mix by display order (they read
             MixState's id order); meters labelled for what they read.
       - [ ] Post-fader and bus meters, pre/post switch: Track 1 item 9.
       - [x] Interrupted rides (PR #61 review): a ride holds its track id
             and session and is dropped, with the reason, if either goes
             before release (since PR #71 the engine restores the mix; a
             dropped ride resends its own index only);
             live-parameter Ok replies no longer clear the status line.
       - [ ] Alt-click on solo or mute is one SetMix per track: N revisions
             and no undo step, since mix state is not edit-undoable. It
             should be one `Compound` (Track 2 item 7): one update, no
             edit-undo step, and one mix-undo step once that history exists
             (Track 2 item 6).
       - [x] Solo safe (`t3-solo-safe-mix`): Ctrl-click on a solo button,
             in the Mix window or the Edit window's track header, toggles
             `TrackMix::solo_safe` through `SetMix`; the button is recessed
             with a padlock; the implicit-mute outline follows the engine's
             rule (`SessionModel::implicitMutes`), so a solo-safe track is
             never outlined while it is still heard.
       - [ ] Solo modes (latch, X-OR, momentary) and stereo pan wait for
             those and stereo tracks.
3. [ ] Transport window and counters; tempo map and click display.
       - [x] `feature/ui-transport`: bars|beats through the whole tempo map
             (counters, ruler, grid lines, snap); the Transport window
             (`window.transport`) with every format from one reading, tempo,
             meter, next change and the map, pre/post-roll, loop and punch;
             click and rolls dimmed with the reason.
       - [x] Tempo and meter rulers in the Edit window (`t3-transport-window`):
             a mark and the value at each change, the value in force pinned
             at the left edge (ui_transport test_conductor_ruler).
       - [ ] Tempo and meter editing on those rulers (a SetSettings each;
             the conductor).
       - [x] Counter entry (`t3-transport-window`): a click on the bar's or
             the Transport window's counter digits, a position in the main
             counter's format, Enter moves the insertion point and locates
             through `transport.locate`; refused with the reason held beside
             the field for text that is not a position and during a take
             (ui_transport test_counter_parse, test_window).
       - [ ] A key that opens the main counter for entry (Pro Tools'
             keypad `*` is Record Toggle in Transport mode, already
             `transport.punch`; the Classic-mode binding is unchecked).
       - [x] The nudge steps by the first entry's grid value
             (`edit_controller.cpp` `nudge`): step by the value at the
             region instead, after `feature/ui-fades` lands there.
       - [x] A stale engine read no longer makes the bar counter and the
             Transport window disagree (#62 merge gate): `SessionModel`
             keeps the last state on a stale read, as `TransportModel`
             does (ui_transport test_window).
       - [x] ui.transport: the TransportBar LOOP indicator reads loop_playback only; show loop record (e.g. "LOOP REC") so a loop take is never armed invisibly (ADR-0016, update "loop record as a record mode"). `t3-punch-loop-ui`: LOOP (CYCLE in a cycle profile), LOOP REC and PUNCH chips on the bar, each sending its key's command; LOOP REC shown in every profile (ui_transport test_bar_loop_record).
       - [x] ui.record.punch_loop, UI side (`t3-punch-loop-ui`): the punch
             range from the Edit selection and cleared
             (`transport.punch_selection`, `transport.clear_punch`, in the
             catalogue, Engine domain, run by the Qt stand-in through the
             replica as mute is), refused with no selection, with loop
             record on (C3) and during a take; the bar's PUNCH chip and the
             Transport window's Set/Clear; pre/post-roll typed in seconds
             (0-60) in the Transport window, no longer dimmed as unused,
             with the line saying where they apply (ui_transport
             test_punch_from_the_ui, test_punch_refused_with_loop_record).
             No wire change. Still open:
       - [ ] ui.record.punch_loop: Pro Tools' Auto Input / Input Only
             Monitoring switch (Option+K): a session-wide monitor mode
             beside the per-track Auto/Input the engine has (TrackMix::monitor,
             the I button); needs a session setting and the engine following
             it in `PlaybackController::apply_monitoring`.
       - [ ] ui.record.punch_loop: TrackPunch, per-track punch enable (Pro
             Tools Ultimate/Studio; Shift+Ctrl+T): the engine's punch is
             per take over every armed track, so this needs a per-track
             punch flag in the document and `start_punch` honouring it.
       - [ ] ui.record.punch_loop: QuickPunch as a record mode
             (`transport.toggle_quickpunch`, Ctrl+Shift+P), so Pro Tools'
             Record while rolling punches as `transport.punch` does; and
             Pro Tools' record of a timeline selection as a punch over it.
       - [ ] ui.record.punch_loop: pre/post-roll on and off (Pro Tools'
             Ctrl+K) without losing the amounts: a `transport.rolls_on`
             session setting (session format bump); and Option-drag in the
             ruler to set them.
       - [x] ui.record.punch_loop: the loop and punch ranges drawn on the
             ruler (Pro Tools' timeline markers), punch in the record colour. Done: build_ruler_scene draws the bands (#439, 7c794eef), tested in ui/qt/tests/test_edit.cpp.
       - [x] #156 review N1 (`t3-transport-followups`): engine handlers for
             `transport.punch_selection` (the selection attached by the Qt
             router, as for `transport.toggle_cycle`) and
             `transport.clear_punch`, in engine/control and FakeEngine;
             refused with no selection, with loop record on, and, with a
             punch change by `SetSettings` too, while a take is open or
             requested. The Qt stand-in is gone (conformance "punch range
             and rolls at the authority", ui_play_range
             test_punch_selection_goes_to_the_engine). Protocol 25.
       - [x] #156 review N2 (`t3-transport-followups`): the punch range and
             the rolls no longer go as a whole copy of the replica's settings,
             which a stale replica could use to revert a field the engine
             changed: `transport.set_pre_roll`/`set_post_roll` (frames) edit
             one field at the engine (ADR-0016, update "transport settings at
             the authority"; compare-and-set on a base revision rejected
             there). ui_transport test_punch_from_the_ui.
       - [x] #156 review N3 (`t3-transport-followups`): `parse_roll_text`
             names the tab as `'\t'`; the bar's loop and punch chips use
             `Theme.space1`.
       - [x] #159 review (`t3-transport-roll-limit`): `transport.set_pre_roll`
             and `set_post_roll` refuse a roll past `model::kMaxRollSeconds`
             (60 s) at the session's rate, in the engine and in FakeEngine,
             not only in the Qt field, which now takes the constant from
             `common/model`. Conformance "punch range and rolls at the
             authority". No protocol change.
       - [ ] The last interface `SetSettings` built from a whole replica
             copy: the rename after an engine Save (`SessionModel::finishSave`)
             copies name and id into the shown
             settings; the engine's Save handler should apply the rename
             itself (ADR-0016, update "transport settings at the authority",
             the rule for every sender).
       - [ ] ui.record.punch_loop: a Logic key for Set Autopunch Locators by
             Selection once quoted from Apple's guide.
4. [x] Key maps driving M4 commands, profile switch, Commands Keyboard
       Focus; fix the `keymaps/default.json` comment and its embedded copy
       (`feature/ui-keymaps`): routing by `CommandSpec::domain`, the engine
       first for Engine commands it lists; `"focus": "commands"` bindings,
       `focus.commands` on `ctrl+alt+1` and the a-z button; the Keys menu,
       remembered in `~/.config/sonora/keymap`. Still open:
       - [ ] Verify against Avid: Pro Tools' focus state in a new session,
             Command+Option+1 turning focus off, letters with focus off,
             focus in the Mix window; `comma`/`period` (nudge or
             nudge-and-play in the ch. 3 table).
       - [ ] The tty has no a-z indicator, so its focus keys stay live; a
             focus toggle there needs a footer indicator first.
       - [ ] Pro Tools' Clip List and Groups List focuses (`ctrl+alt+2`,
             `ctrl+alt+3`) once those lists exist.
       - [x] On engine reconnect the whole Hello is re-read: sample rate,
             buffer size and track count too. ShellModel resizes its peaks
             and arm list, refreshes the clock and emits
             `engineFormatChanged` (trackCount, formatText); MixModel asks
             for the track count when it uses it (PR #67 review; ui_keymaps
             test_engine_restart_format, ui_mix live_path_follows_the_engine).
             The start-up refusal notice survives a reconnect that changes
             the essentials notices (test_restart_keeps_refusal). Still
             sized from the first Hello: the synthetic waveforms' rate
             (`SyntheticPeakSource`), which only shapes made-up peaks.
5. [ ] Playlists and comping (DAW 3), full mixer and automation UI (DAW 4).
       - [x] `ui.comping.playlists` (ADR-0026, protocol 31, format 11
             unchanged): New, Duplicate, choose, Rename and Delete Unused per
             track, each one undo step; a switch is a plan swap, exact at a
             block edge; no switch while a take starts or closes, nor on a
             recording track; media of inactive or removed playlists stays
             in the pool. Left, each its own line:
       - [ ] Pro Tools' New and Duplicate Playlist dialogs (name the
             playlist first) and the Delete Unused Playlists dialog (pick
             which go); the UI uses the default names and deletes them all.
       - [ ] A refused switch the engine answers (a take starting or
             closing) reaches the status line only; hold it as the local
             recording refusal is held (`trackRefusal`), for track commands
             too.
       - [ ] Playlist selector in the Mix window's strips and a
             previous/next playlist command; Logic's take folders map onto
             `ui.comping.lanes`.
       - [x] (#327) `ui.comping.lanes` model half: take lanes and swipe comping, `comp_range`, `comp_origin`
             (ADR-0031). Open: the lane UI and Quick Swipe, the take-folder view, MIDI comping; consolidate (model half
             is open PR #337).
       - [ ] (#327 review) ui.comping.lanes: test a swipe over a target region that sits in a crossfade (refused
             whole, the message names why).
       - [ ] Pro Tools' playlist keys (`cmd+backslash`,
             `cmd+alt+backslash`) are `"verified": false` until checked
             against Avid's Shortcuts Guide.
       - [ ] A declicked switch (a short crossfade at the swap) would need
             a second voice per track in the plan (ADR-0026 §3).
6. [x] The version refusal reaches the operator (PR #75 ui-engineer review,
       item 3; PR #90). `version_mismatch()`'s text
       went to stderr and exit 1, which on the appliance is a black screen
       restarted for ever:
       - [x] at startup, a full-screen refusal page with the text instead of
         exiting (`RefusalPage.qml`, `refusal_page.h`); other connect
         failures still exit, since the unit's restart is the retry that
         can fix them;
       - [x] on reconnect, `SocketEngine::link_problem()` (its
         `last_error()`) leads the engine-gone banner while the engine is
         not alive (`ShellModel::linkErrorText`), over a gone engine's last
         alert;
       - [x] a version refusal stops the retry loop (`refused_version()`);
         only an explicit `connect()` tries again (client_socket_engine
         a_version_refusal_stops_reconnecting).
       Still open: the tty interface (`sonora-tui`) prints the refusal and
       exits; it has no page.
7. [ ] Design audit 2026-10 (`brain/research/ui-design-audit-2026-10.md`;
       spec `ui-design.md`, "Update, 2026-10-31"). One PR per line, each
       under ~150k context, in this order. Every one carries before-and-after
       screenshots and is reviewed under the spec's "Review of UI PRs".
       Findings are referred to as F1 to F37.
       - [x] D1 `ui.design.strip_layout`: fixed strip widths (Narrow 64,
         Regular 96, Wide 128) with sideways scroll instead of
         `window / count`; the master pinned right; the fader zone takes
         "the rest", with the ≥ 55 % and ≥ 35 % budgets checked by a layout
         test at 1920×1080 for 18 and 48 tracks (F1, F2). Tokens in
         `theme.h`.
       - [x] D2 `ui.mixer.views` (existing item): collapsible views for I/O,
         Inserts A–E and F–J, and Sends A–E and F–J, with A–E shown by
         default, kept with the session; "+N" chip on a collapsed bank in
         use; a section that would break the budget scrolls inside itself
         (F1). The width presets from D1 go in its View menu.
         Done: the banks (MixModel `showIO`, `showInsertsAE`, `showInsertsFJ`,
         `showSends`; the sends' A-E/F-J is SendModel::bank), "+N" chip, the
         fader floor 35 % with an F-J bank expanded, reset when another
         session opens. Left: the width presets and a View menu; the views
         live in the process, not in a file (interface state is outside the
         session format, ADR-0007 5), so they do not survive a restart.
       - [ ] D3 `ui.design.names`: one Qt-free `abbreviate()` with tests (the
         spec's rules 1 to 6), used by name plates, insert and send slots,
         the Edit header and the choosers; full names in tooltips; reasons
         wrap (F7, F14). Empty slots become blank wells (F6).
       - [ ] D4 `ui.design.strip_controls`: `Knob.qml` (spec "Knobs, faders
         and sliders"); pan as a knob, two for a stereo track; R/I/S/M at
         ≥ 24 × 24 px (WCAG 2.2), 2 × 2 at Narrow; `insertSlotHeight` 18 (F3, F9).
       - [ ] D5 `ui.design.strip_kinds`: kind band (input, AUX, MASTER);
         master Wide on `raised` behind a rule, one name everywhere; aux
         remove into a context menu; aux and master meter wells drawing the
         no-data face rather than nothing; selected strip's 2 px `accent`
         name-plate edge (F5, F8, F11, F33 aux part).
       - [ ] D6 `ui.design.strip_meters`: meter widths, an 8 px over
         indicator, scale in `textCaption` left of the slot and never under
         the cap, `meterMark` raised to ≥ 3:1 (F10). The feeds for aux and
         master stay with `ui.mixer.metering` (existing, engine-side state
         layout 3) (F4).
       - [ ] D7 `ui.design.top_bar`: priority layout; the health line never
         dropped (it moves to the banner row); nothing clipped at 1280 px;
         "Open" only in File; tab and menu labels told apart; Transport
         leaves the tab row for a Window menu; status chips drawn flat
         (F15, F17, F18, F19).
       - [ ] D8 `ui.design.type_scale`: the glance set (counter ≥ 40 px,
         names and readouts 13 px) and the UI scale preference (1.0, 1.25,
         1.5, 2.0; default from the screen's physical size) (F16).
       - [ ] D9 `ui.design.capture_rig`: 1920×1080 reference, plus
         2560×1440 for Mix and Edit, plus one 1280×720 minimum-width scene
         per window; capture mode suppresses the software-rendering banner
         (one scene keeps it); a 48-track scene; regenerate every PNG and
         delete the stale ones (F34 to F37). Touches `main.cpp` and the
         entrypoint, so it is its own PR. It has no dependency on D1 to D8
         and can run in parallel with them; it is recommended early, so the
         D-slices' screenshots are taken at the reference size.
       - [ ] D10 `ui.design.plugin_chrome`: shared plugin-window header (spec
         "Plugin window chrome") for the generic editor: parameters in
         their units; Remove and Make inactive into the ▾ menu; pin and
         reuse; placement beside the strip; scenes for the generic editor
         and a native-editor placeholder (F12, F13). The native editor
         inside it is `plugins.host.editors`.
       - [x] D11 `ui.editing.names_colours` (existing item), first slice (#277):
         colour stored per track, never recomputed from the display index
         (F21); track, clip and region names and colours (session format 15, window 12, protocol 38).
         - [ ] (#277) Pro Tools renames the main playlist along with the track; we leave playlist names alone.
         - [ ] (#277) Colour several selected regions (a range across tracks) as one Compound.
         - [ ] (#277) Esc and `x` on the palette and the Name dialog (D14 covers every window).
         - [ ] (#277) MIDI regions are not drawn in the Edit window yet; their stored colour is ready.
         - [ ] (#277) Confirm the three new key bindings against Avid's and Apple's guides and drop `"verified": false`.
         - [ ] (#277 review) ADR-0027 §8 row 5 text still says session format 15, window 12; renumber to 16, 13, 39.
         - [ ] (#277 review) model: codec round-trip tests for SetTrackName/SetRegionName with an empty name,
           a 4 KB name, only spaces, and names with NUL and newline (op_codec, test_tracks).
         - [ ] (#277 review) model: cap track, region and playlist names in bytes and refuse control
           characters in apply and the session reader, with a clear error (a hand-edited file or remote op can store a newline or MBs).
         - [ ] (#277 review) `set_track_colour` truncates a selection of more than 256 tracks to
           `kMaxCompoundMembers` without saying so; split it into several steps or refuse it (`edit_names.cpp`).
         - [ ] (#277 review) `static_assert(theme::kRegionPaletteSize == model::kColours)`, and fix the
           `edit_names_colours` scene comment ("the overheads" is the Hi-Hat, track index 2).
       - [ ] D12 `ui.design.edit_density`: header meter ≥ 6 px; track-height
         presets for 16 to 48 tracks, unless `ui.editing.zoom` already
         carries them (F22, F23).
       - [ ] D13 `ui.design.colour_meaning`: separate solo, marker, caution
         and amber; separate input from meter green; punch in `record`;
         latency OK in `text`; NO DATA moved into the meter wells (F24 to
         F29). Each new value is checked against the contrast targets.
       - [ ] D14 `ui.design.dialogs`: `×` and Esc on every window, a scrim
         behind modals, the primary-button rule, left-aligned menus with
         key equivalents from the active map, destructive actions labelled
         (F30 to F33).
- [x] `automation.lanes` UI, first slice (ADR-0027; the model and read playback
      landed on `t4-automation`): a disclosure triangle on each audio track
      header opens a Volume and a Pan lane under the track in the Edit window
      (lanes per track, Logic's; decided), the curve drawn from
      `TrackEdit::automation` as the engine plays it, a lane with no
      breakpoint drawn dashed at the static fader or pan, and a lane shown
      dimmed when the track's mode is Off. Breakpoints with the Smart Tool and
      the Grabber (click adds, drag moves and stops against its neighbours,
      Clear deletes the picked one), the Pencil (`tool.pencil`, F10) draws
      freely and is thinned at the release, the Selector selects a range of a
      lane and Cut, Copy, Paste and Clear act on it; each gesture is one
      `EditAutomation`, so one undo step. Screenshot `edit-automation`.
- [ ] `automation.lanes` follow-ups (lane height following the vertical zoom is done): a `Compound` of several lanes when a range spans tracks (the Selector is
      one lane on one track for now), Trim mode's relative edit of a range,
      the lane selector for plugin parameters (ADR-0027 §5), a lane height
      that follows the vertical zoom, and key bindings `"verified": false`
      until checked (none were added: `tool.pencil` was already F10;
      `automation.thin` is `ctrl+alt+t`, `origin: sonora`, in both maps).
- [ ] `automation.lanes` UI follow-ups from the #181 review:
  - [ ] ui test (#199 review): `automation.thin` asserts the exact kept points (a collinear 11-point ramp keeps 2 edge points), a step inside the range survives, and a pan lane uses its own tolerance.
  - [ ] keymaps (#199 review): reconsider `ctrl+alt+t` for `automation.thin` if the UI is ever run under a desktop environment (GNOME grabs it for the terminal).
  - [ ] ui (#199 review): decide whether `automation.thin` uses the engine writer's tolerance (0.1 dB) instead of Pencil's 0.25 dB.
  - [ ] review process (#199 review): reviewers of PRs that add a command or key must also run or read the `contracts/` api tests; the `api_wire` `domains()` list is hand-written, so add the id there (#199 failed CI on it).
  - [ ] `EditController::undo` and `redo` leave `sel_.point` stale: an undo or redo resets the selected breakpoint, otherwise Clear deletes whichever point now has that index.
  - [ ] `tool.next` cycles `% 4`, so Pencil is never reached: decide whether Pencil joins the cycle, and document the choice in the keymap notes.
  - [ ] ui CMake: move the `ui_automation` block below `ui_edit`'s `set_tests_properties`.
  - [ ] `test_lane_height_follows_zoom`: replace the literal `2` with `kLaneCount` and wrap the over-long `test_*` call line in `main()` (#192 review).
  - [ ] Vertical zoom keeps `scroll_y` but not the row under the cursor or the selection: anchor `scroll_y` on the selected track when lanes are open, so the focused lane does not drift off screen (#192 review).
- [ ] `ui.mixer.automation` UI: the automation mode selector on each strip
      and track header, sent with `SetMix`; the fader and pan knob follow the
      lane while playing in Read. Done: the selector on each Mix strip (Off,
      Read, Touch, Latch, Write; Trim listed and refused until the engine has
      it), the fader and the pan sending Touch on press, Move per step and
      Release on let go, the lane header's label following the mode.
      Left: the fader and pan following the lane while playing in Read
      (needs the engine to publish the played value). The Edit header
      selector and the step-mode key binding are done (#203); the list closes
      as a menu (#268).
- [ ] `ui.mixer.automation` follow-ups from the #187 reviews:
  - [x] (#268) The `engine_adapter.h` header table names `send_track_param`.
  - [x] (#268) The automation selector list closes on click-away and on Escape (focus-loss too).
  - [x] (#268) `panDrag` skips a Move when the clamped pan equals the current one; `pan_drag()` gives both the Move value and `SessionModel::panDrag`'s formula.
  - [x] (#268) `scenes/mix_automation_selector.cpp` no longer includes `<QCoreApplication>`, `<QEventLoop>` and `<QThread>` twice.
  - [x] (#268) `dropRide` and `dropPan` agree: a Release for an index past the document's tracks carries the hold's last value.
  - [ ] (#268 review) `AutomationModeButton.onOpenChanged(false)` sets `setTextEntry(false)` even when a text field took focus in the same turn; set it only if `list.activeFocus` was the holder.
  - [ ] After a track removal, a dropped hold's Release lands on whichever engine track now has that index and can end another interface's Touch: send it by track id once the protocol carries one (suspected).
  - [ ] No test covers `Component.onDestruction` -> `finish()`: a QQmlComponent test loading `ChannelStrip.qml` with a MixModel is feasible but needs a small QML test rig.
  - [ ] (#268) `test_ui_mix` prints `SendWindow.qml:177: TypeError: Cannot call method 'endLevelRide' of null` (also on main): add a null guard.
- [ ] `session.cpp:1916`: while `from` is less than the chain latency and not
      looping, `t` clamps to 0 and then advances, so a lane changing in the
      first frames saws. Hold at frame 0 until `from + i` reaches the latency.
- [ ] `test_automation.cpp`: add a test that a track behind an insert chain
      reads its lanes `chain.latency_frames` early; the `lag` path has no test.
- [ ] (#274, #287) `test_inserts` (`ui_inserts`): the knob-drag flake (CI run 41518271936) now prints a
      "knob drag:" stderr diagnostic when the check fails; #287 waits until the knob is what a press
      reaches before dragging it (an unproven cure). If the flake recurs, look at the press path
      (QQuickWindow delivery), not geometry; if it stays away, remove the
      diagnostic or turn it into a CHECK message.
- [ ] (#287 review) `test_inserts`: `mouse_target` walks `childItems()` in insertion order, not Qt's
      z/paint order, and ignores clip, opacity and pointer handlers; use the delivery order if a failure
      names an item the test said was reachable.
- [ ] Test hygiene: audit fixed sleeps before SIGKILL/deadline checks in
      engine/app/tests/test_exit_watchdog.cpp and
      engine/control/tests/fake_plugin_host.cpp for the ctest -j + TSan load
      flake class fixed in test_take_kill (#195); replace with condition waits.
- [ ] `test_exit_watchdog` prompt-exit case: arm the watchdog with a ~20 s
      deadline, so the prompt-exit path is tested without load-sensitive
      bounds (#205 dropped those from the other cases).
- [x] (#231) The take in progress grows on each armed track's lane while the transport records
      (`ui/qt/src/live_take.{h,cpp}`, the `record` colour, from `take_peak`; screenshot
      `docs/images/sonora-ui-edit-recording.png`).
- [ ] Live take follow-ups from #231: (a) the live overview ignores the input latency the
      engine shifts the take by (`take_latency_`); use the measured latency from the Latency
      event. (b) Once real peak files exist (`ui.editing.waveform`), the closed take keeps the
      live peaks until its peak file is written. (c) The fake engine places no region when a
      take stops, so on the fake the live region disappears after 2 s: have it place one.
      (d) `documentUpdated()` clears the live region on any update after Stop, not only the
      take's region (an unrelated edit in the 2 s window drops it early), and a region that
      arrives before the Stopped tick leaves the live region drawn over it until the 2 s cap.
      (e) The first tick of a take can carry the pre-record input peak when no meter was
      reading that ring. ui-engineer.
- [x] (#234) Qt Record button arms under Pro Tools (`transport.record_ready`), blinks at 1 Hz,
      held refusal under the bar (`RecordButton.qml`; screenshot
      `docs/images/sonora-ui-transport-record-ready.png`).
- [ ] Record button follow-ups from #234: `protools.json` has no Stop chord (only Space),
      found in #231; a QML tooltip on `RecordButton` (only the accessible description now);
      wire the reduced-motion setting to `RecordButton.steady`; a Play hint while
      record-ready. ui-engineer.
- [ ] Pro Tools parity audit (#229, `brain/research/protools-parity-audit-2026-11.md`); its
      top-15 lines, minus the three that extend open items (`io_setup` is the hardware
      output paths and I/O setup page item, `auto_input` and `preroll_toggle` are
      `ui.record.punch_loop`). Each is ui-engineer unless said, effort in brackets:
  - [x] (#305) Arm modifiers: click on a track's R button arms it; Option-click arms or disarms all
        tracks; Shift-click arms the selected tracks; the same on the I button (S).
  - [ ] (#305 review) Confirm against the Pro Tools Shortcuts Guide that plain Shift-click on R/I is not otherwise
        bound (Option+Shift is the documented chord for the selected tracks); drop plain Shift from `armClick` and
        `inputClick` if so. Edit track headers highlight every track the selection covers, not only `selectedTrack`.
        `armClick` derives its target from the engine reply, not the last published armed list.
        `brain/specs/ui-design.md` lists the R/I click modifiers next to the fader's Alt-click (outside `ui/`).
  - [ ] An armed track meters its input while stopped so the preamp can be set; unarmed tracks
        meter playback. Confirm today's behaviour first (M).
  - [ ] File > New Session dialog: name, location, sample rate (44.1, 48, 88.2, 96 kHz), bit
        depth (16, 24, 32 float); say how the engine handles a rate change, and whether bit
        depth is a session field (M).
  - [ ] New Tracks panel adds mono/stereo, Audio/Aux/Master, and a name (S).
  - [ ] Tab and Ctrl+Tab move the edit cursor to the next/previous clip boundary and, with Tab
        to Transients on, the next transient; detection needs a spec first (M).
  - [ ] Confirm `edit.heal_separation` and `edit.consolidate` act in the Qt UI; wire them or
        take them off the key map (S).
  - [ ] Zoom presets 1-5 stored and recalled, Zoom Toggle on E, R/T live where Pro Tools has
        them (S).
  - [ ] A visible Link Timeline and Edit Selection toggle (Shift+/) with its state in the
        toolbar; folds into `ui.editing.selection` (S).
  - [ ] Recall a memory location by number from the keypad; needs the chord-sequence work in
        the key-bindings note, section 4 (M).
  - [ ] Spot mode opens a dialog for a start time in the chosen format; Relative Grid as a
        second Grid mode (M).
  - [ ] Promote a playlist or lane to the main playlist, ahead of the lane view in
        `ui.comping.lanes` (M).
  - [ ] Setup grows from Latency only to Playback Engine (device, buffer), Click/Countoff and
        Preferences; folds into `ui.workflow.preferences` (M).
  - [ ] Correct the audit note: row 11 says zoom in/out are live only in Commands Focus
        although Ctrl+[ and Ctrl+] are bound in `keymaps/protools.json`; `tool.zoom` (F5) and
        `tool.scrub` (F9) have no handler in `ui/qt/src/session_model.cpp`, so row 9 "works"
        overstates (F9 should refuse loudly rather than lie); give each line an owner role.

### Track 4: plugins (plugin-engineer; rt-engineer for anything in `engine/`)

1. [x] Out-of-process LV2 host: scanning, validation, crash/hang/liar test
       plugins, the host loop, and the shared-memory round-trip measurement
       (PR #26; `brain/research/plugin-host-lv2-container.md`). The runtime
       canary check covers only 64 words past `max_frames`.
2. [ ] Accept `contracts/plugin/include/sonora/plugin/protocol.h`. Merged as
       a DRAFT with PR #26 (trust rule, private `Layout`, depth 1 default,
       no audio-thread wait); stays `kLayoutVersion` 0 until these land (the
       same list is the `TODO(accept)` block at the top of the header):
       - parameters: per-block-tagged changes with a frame offset, and a
         last-value table in the region;
       - crash/restart: never reuse a region a dead host touched; restart =
         new memfd + host + Ready + latency re-read, rejoining through a
         control-thread plan swap with parameters replayed;
       - plan swaps (ADR-0009): bypass atomic + RtEvent; `HostChannel` state
         keyed by stable node id outside the plan; an in-flight depth-1 block
         discarded across a chain swap; PDC across a `latency_generation`
         bump; a "dry" miss is dry delayed by `latency_frames`;
       - versioning: `header_bytes`, static_asserts on sizeof/offsetof, and
         how "incompatible" is reported;
       - the RT auditor's ruling on one `FUTEX_WAKE` per callback (depth 0
         poll-only depends on it too).
3. [ ] Plugin ADR (M9) from that measurement: depth 1 on the audio thread
       (the container saw a 2 ms timed wait return 5.9 ms late), host
       per chain/track/plugin, the wake syscall's auditor ruling, `HostControl`
       over the control socket (scan via one `--probe` per process,
       instantiate, remove, editor with the parent-window token).
4. [ ] `engine/plugin_client` and PDC, once M4 exists: `HostChannel::submit/collect`
       on the contract, hosts forked from the long-lived control thread and
       watched by pidfd (`PR_SET_PDEATHSIG` follows the forking thread),
       removal after N consecutive misses with the plugin seen running during
       the streak named to the operator, the per-plugin NaN/Inf counters
       shown; a
       2048-sample track lands aligned (ctest).
       Carried from the PR #45 reviews (ADR-0012 checklist 4):
       RT half and supervisor stub landed on `feature/plugin-client`
       (engine/plugin_client); the items below marked [x] are in it.
       - [x] RTSan CI job (Unverified 10), `ci/rtsan`: CI job `rtsan`
             (`tools/build-rtsan.sh`, clang-22). The `syscall` in
             `wake_all` IS reported (`plugin_client_rtsan_raw_syscall`
             holds that); `wake_all` runs it in an `__rtsan_disable` scope
             (A1/A3) and `plugin_client_rtsan_wake` is clean under
             `halt_on_error=true`. The reachability test allows that pair
             in wake.cpp's object only.
       - [x] RTSan over `plugin_client_host_*` and `plugins/host`
             (`ci/rtsan-jack`): lilv, the VST3 SDK headers and the Debian
             LV2/VST3 test plugins are in `tools/Dockerfile.rtsan`; the
             host's per-block work is `run_block`, `SONORA_RT`, so
             Chain::process and every plugin's run() are checked. Clean:
             eg-amp, x42-dpl, LSP limiter (LV2 and VST3), AGain, the
             native bundles. The in-tree `#sleep` plugin's sleep is the
             deadline tests' overrun and is exempt; `plugin_host_rtsan_block`
             is the control (unexempted, reported from run_block). The
             deadline tests had passed with the host halted by RTSan, so
             `tools/build-rtsan.sh` now fails any report in a passing test
             not labelled `rtsan-report`.
       - [x] Wire `PluginClient::process_chain` into the InsertChain node:
             `PluginChainRunner` (engine/core, PR #59; in engine/core
             because ADR-0007 draws core -> plugin_client, not the
             reverse). Once per node per callback with the whole block,
             `kNoStore` passed through, a chain wider than stereo silence
             and counted, a mono chain's side 1 set to side 0. "Unbound" is
             the builder's: `layout_track_graph` lays out a binding with no
             slot or no node state as no slot, latency 0 (rt-engineer
             ruling 1), and a node that still reaches the runner at
             `kNoNodeState` is silence, counted, never dry and early. A
             zero-frame callback neither begins nor ends. ctest `plan_pdc`,
             `plugin_chain_runner` (no host) and `session_plugins_*`:
             Session::process with real hosts, LV2 and VST3, Debian's and
             in-tree, mono and stereo, a 2048-frame chain of four Debian
             limiters landing bit for bit on a dry track, a stalled host
             removed while the dry track plays on and no callback waits.
             rt-engineer co-review (ADR-0007 §6): engine/core links
             sonora_plugin_client, which links common/platform PRIVATE.
       - [x] `SupervisedChain` into the control server (checklist 5),
             with the ChainResolver filling ChainBinding from it
             (`PluginHosting`, `feature/plugin-control-server`): chains
             from the document diff, the amendment of 2026-10-14's item 1
             and changes A, B, C, F, H, retiring by epoch, PluginFault from
             the chains, PluginParameterChange by Loaded key, gestures to
             SetInsertParams/SetInsertBypass. ctest
             `plugin_hosting_{open_starts_silent,new_insert_dry,edit_keeps_old,undo_abandons,missing,refused,params,down_keeps_latency,gestures,server}`.
             #80 review round: values changed while a host starts are
             posted once its store is in a plan (B2,
             `values_while_starting`); a session opened, even the same
             one, starts every chain afresh, silent until Ready (B3,
             `reload_starts_afresh`); changes tagged with the playing plan's
             epoch or the first plan with the store (B1); a gesture left
             open by a dying host goes to the document (`gesture_left_open`);
             a failed edit is faulted and not respawned per change
             (`failed_edit`); the old host alive while a plan names it
             (`edit_keeps_old`, residency held); teardown asks every host
             first and waits once (2 s for the set).
       - [x] pidfd instead of polling the host processes:
             `ChildProcess::exit_handle()` (a Linux pidfd, close-on-exec,
             -1 elsewhere) and `HostProcess::exit_handle()`; every bounded
             `wait()` (host stop, replace, scanner) sleeps on it instead of
             a 5 ms waitpid loop. ctest `platform_child_exit`. The control
             server has no poll set yet: putting `exit_handle()` there,
             beside `socket_handle()`, is M3's.
       - [ ] `ChildProcess::wait` and `exit_fd_readable`: treat poll revents
             other than POLLIN (POLLNVAL, POLLERR) as "fall back to polling",
             not as exit (#183 review).
       - [ ] `platform_child_exit`: skip (exit 77) when `exit_handle()` is -1
             (pidfd_open ENOSYS/EPERM) instead of failing (#183 review).
       - [x] Scan worker and catalog cache (ADR-0012 amendment of
             2026-10-19, items 1-7, Q1-Q3; Q4 landed with #87):
             `contracts/plugin`
             probe_record.h (record version 1, one codec, golden line;
             `--version` names `probe 1`); `--list` names each record's
             bundle, `--bundles-only` runs no plugin code, `--only-given`
             enumerates only the changed VST3 bundles; `PluginScanner`, one
             thread owned by the control server, lowered to nice 10 and the
             idle I/O class before its walk and its children, a try_lock
             exchange that never drops a request, the cache in
             `user_cache_dir()` resolved by engine/app (`--plugin-cache`;
             header with the host line and the os-release build id),
             fingerprints that follow symlinks and take max(mtime, ctime),
             crashed and hung probes cached blocked, one slot reserved for
             chain starts, no catalog child during a take, `plugin.rescan`
             refused during a take; PluginHosting's probes through the
             worker; AddInsert/ReplaceInsert resolved against the catalog
             with its name and version stored. ctest plugin_probe_record,
             platform_background, plugin_paths, plugin_scanner (15 rules
             on a fake host), plugin_catalog, plugin_host_list_bundle,
             plugin_host_list_bundles_only, plugin_host_probe_record,
             plugin_host_probe_not_installed.
       - [ ] Scan follow-ups (architect on #95): the image build writes
             BUILD_ID into /etc/os-release, before OS 1 (also under Phase 1
             below; the cache header reads it, empty until then).
             Unverified 11 (warm time to generation 1 on the
             stick, Debian's set plus a yabridge set) and 12 (researcher).
             The PR that hosts editors moves the probe record version or
             the host `--version` line (ADR-0012 item 2 note).
       - [x] Scan follow-ups from #95: a catalog whose record for a key
             changed or lost it drops PluginHosting's cached answer (a
             rescan no longer leaves a stale parameter table; a running
             chain keeps its own until its next start); the worker splits
             the encoded catalog into frames once and every client is
             handed the same immutable frames (`Outbound` takes a shared
             `Frame`); `exchange_frees_nothing` counts destructor calls on
             the control thread instead of timing them. ctest
             `plugin_hosting_rescan_drops_stale`, `plugin_catalog`
             (shared_frames), `plugin_scanner` (exchange_frees_nothing).
       - [x] FlushPluginState through GetState and the saver thread's
             durable write; today it still answers from the document.
       - [x] Play waits for plug-ins at session open (owner, 2026-10-18):
             `transport.play`/`toggle_play` from a stopped transport is
             held while `PluginHosting::loading()` is non-zero, at most
             `Options::plugin_open_wait_ms` (10 s) from the open, with a
             Notice "Loading plug-ins (n of m): play starts when they are
             ready", said once per wait and never kept for a client that
             attaches later; only a second space, a stop or a take
             withdraws it; record is never held; with hosting disabled
             nothing is loading. ctest `plugin_hosting_play_waits`
             (answered after the plug-in's load, before the bound; two
             presses, one notice), `plugin_hosting_play_wait_bounded`
             (answered at the bound, 800 ms in the test, with the plug-in
             still loading), `plugin_hosting_play_no_hosting` (a host of
             another kind: no wait), `plugin_hosting_play_wait_cancel` (a
             return to zero leaves it waiting, a stop cancels it).
             The UI showing the notice as a progress line is the UI's.
       - [ ] A Notice cannot be cleared (contracts/api has no clear for
             it): the "Loading plug-ins" line stays on the screen of a
             client attached during the wait, until the UI drops it.
       - [x] A new chain's start that fails while the old chain still
             runs is shown as a fault on the edit's inserts, and not
             started again until the document wants another chain
             (`plugin_hosting_failed_edit`).
       - [x] No control-thread path waits for a host process: `replace`,
             a start that fails and a protocol fault only signal the kill;
             `retired()` and the destructor let the host go into a list
             reaped from `poll`/`stopped`; a chain destroyed without
             asking first hands its running hosts to
             `HostSupervisor::adopt`, reaped by `reap()` from
             PluginHosting's poll (one bounded grace at teardown only).
             With it the two #183 follow-ups: `ChildProcess::wait` takes
             only POLLIN as an exit (POLLHUP, POLLERR, POLLNVAL fall back
             to polling waitpid for the rest of the bound), and
             `platform_child_exit` skips (77) without a pidfd. ctest
             `plugin_client_host_control_stop_paths`,
             `platform_child_exit` (hangup_is_not_an_exit).
       - [ ] `SupervisedChain::poll_starting` (`engine/plugin_client/src/host_supervisor.cpp` ~1041): a Ready host that `bind()` refuses (no free slot) dies in `~HostProcess::stop()` on the control thread (2 s deaf, unbounded in D state); `let_go(kill)` it instead. `~HostProcess` still calls the blocking `stop()` (`wait(2000)`, then `wait(-1)`): give teardown one bounded SIGKILL+reap and leave a D-state host to init (`~HostSupervisor` adds a second 2.5 s grace on top) (#191 review).
       - [ ] Gestures from an editor still open on a host being retired
             are not taken (#78 note 3 on #80; short-lived).
       Carried from the PR #59 reviews (RT audit, rt-engineer co-review),
       out of that PR's scope and handed to checklist 5:
       - [x] The callback's timestamp (checklist 5 RT PR):
             `contracts/backend` `AudioBlock::callback_ns`, stamped by the
             backend (JACK: `jack_get_cycle_times`' current_usecs; the fake:
             its thread's steady_clock), carried forward by the period when
             0; `Session::process` reads no clock. ctest `plugin_params`
             (`callback_ns_from_the_backend`) and the conformance check
             `callback_ns_is_the_monotonic_clock` (fake in ctest; jackd2
             and PipeWire in `tools/rtsan-jack.sh`). Still open on the
             UMC1820 target: `strace -f -e trace=clock_gettime` on a playing
             `sonora-engine` shows no call from the audio thread.
       - [x] From the #59 re-review (checklist 5 RT PR): the builder's
             `PlanReport::track_latency` is the latency the plan carries,
             not the resolver's figure, so an unbound chain shows 0 (ctest
             `playback_control` `report_shows_the_planned_latency`); and a
             bound chain the session does not run (no runner, a callback the
             runner does not take) plays silence, counted in
             `Session::unrun_chain_blocks()`, never its dry input early
             (ctest `plan_pdc` `bound_chain_without_a_runner_is_silence`,
             `long_callback_bypasses_chains`).
       - [x] One block size, one policy (auditor finding 4, rt-engineer
             item 3): `PluginHosting` is built with `block_frames` = the
             backend's period once known and `max_chain_channels = 2`; a
             period change is fatal to the activation (ADR-0007 §4.2;
             amendment change D), and a reopen builds a new one. Done in the RT PR: Session's
             gate uses `InsertChainRunner::block_frames()`, so another
             period never reaches the client and is counted once, in
             `chain_bypassed_blocks` (ctest `plugin_params`).
       - [x] Parameter events into `run()` (rt-engineer item 1; checklist 5
             RT PR): `Session::post_plugin_param(store, instance, param,
             value)` into a ring of its own (`plugin_param_capacity`, so a
             drag never holds a locate back), drained at block start and
             handed to the InsertChain node naming that store as
             `run(node, in, out, frames, const ParamEvent*, n)`, in posted
             order, offset 0; what no node takes is dropped and counted
             (`plugin_params_dropped`). Gathered per node from one array the
             ring's capacity rather than per-node-state staging: the
             session then needs no `max_nodes` of the client's, and the
             cost is bounded (capacity x InsertChain nodes compares). The
             runner stays stateless. ctest `plugin_params`,
             `plugin_chain_runner`, `session_plugins_params` (eg-amp's gain
             and its bypass, each from the callback after the post).
       Carried from the #68 reviews (RT audit, code review), done in the
       RT follow-ups PR (`feature/plugin-rt-followups`):
       - [x] N1, gather cost: a store-to-node index built when the audio
             thread adopts a plan (`PlaybackConfig::max_param_stores`), and
             one counting pass per callback: O(ring + nodes), posted order
             kept per node. ctest `plugin_params`
             `gather_many_nodes_full_ring` (8 chains, scrambled stores, a
             full ring).
       - [x] N2: `PluginClient::begin_callback(0)` publishes nothing, so an
             unstamped first period never phases the hosts from epoch 0
             (ctest `plugin_client` `an_unstamped_callback_publishes_nothing`).
       - [x] Conformance: `callback_ns` checked per period against
             `steady_clock` read inside `process()` (never ahead, behind by
             under 4 periods + 5 ms), and the contract's occasional 0
             allowed (at most 1 period in 16).
       - [x] A chain not run fades out and ramps back in:
             `InsertChainRunner::skip` / `PluginClient::fade_node` (the §3
             fade of the node's last sample; the next collect ramps in).
             ctest `plugin_client` `a_node_not_run_fades_out_and_ramps_back_in`,
             `plugin_chain_runner` `skip_fades_through_the_client`,
             `plugin_params` `runner_block_size_gates_the_callback`.
       - [x] `kSilentChannelSlot` (ADR-0012 amendment of 2026-10-14, item 1,
             change A): laid out with its latency, never run, faded by
             `skip`, its changes dropped and counted; `silent_chain_blocks`.
             ctest `plugin_params` `silent_slot_keeps_its_latency`.
       - [x] RT re-audit of #60's merge: the parameter ring is drained only
             in a callback whose chains run; a zero-frame callback, one of
             another size, a split one or a plan with no chain leaves the
             changes queued for the next, instead of dropping what nothing
             re-seeds. ctest `plugin_params`
             `zero_frame_callback_keeps_changes`, `unrouted`,
             `runner_block_size_gates_the_callback`.
       - [x] PR #77 RT audit, fixed in the same PR: jackd2 at SCHED_FIFO in
             `tools/rtsan-jack.sh`, and the `callback_ns` check skips, with
             its reason, on a run with xruns or late callbacks (B1);
             `plugin::next_wake_ns` never more than a period ahead (B1,
             contract); parameter changes tagged with their plan's epoch
             (M1, `plan_swap`); the least lag checked too (M2); the first
             clock offset retried and never kept when wide (L1,
             `clock_offset`); `atomic<int64_t>` lock-free asserted (L2);
             `activate()` returns the thread's error (L3); `plan_in_bounds`
             refuses more nodes than scratch buffers (L4); the ramp-in
             starts from the fade's gain (L5).
       - [x] Re-post when `plugin_params_dropped()` moves (every running
             chain's document values, at most every 100 ms), and
             coalesce-and-retry a refused post, the newest value kept per
             (store, instance, parameter): `PluginHosting`. The re-post
             sends the bypass too (`plugin_hosting_repost_bypass_off`: an
             un-bypass dropped by a plan swap). A coalesced GestureEnd is
             handed over before a newer message of its parameter
             (`plugin_client_host_control_coalesce_order`); a touch burst
             after a stalled poll survives
             (`plugin_client_host_control_stalled_touches`).
       - [ ] After a callback the runner did not take, the next collect
             plays the host's block from before the skipped callback (one
             period late, ramped in): the client's callback count does not
             move on a skipped callback. Rare (period mismatch, a cleared
             runner); a listening check decides whether it needs more.
       - [x] `PluginFault` from the client, not the runner (rt-engineer
             item 2): from each SupervisedChain's state (restarting, down,
             culprit), probes (missing, refused) and the hosts' refusals,
             one standing per insert (`PluginHosting::faults`).
       - [x] One owner for teardown (session, hosts, runner, supervisor,
             client): `PluginHosting`, for one backend activation,
             released in `EngineControlServer::after_deactivate`.
       - [ ] `session_plugins_*` moved to engine/control (the resolver now
             drives `plugin_hosting_*` there; the core-level ones stay
             until then).
       - [x] Checklist 5 REQUIREMENT (code-reviewer L6 on PR #49):
             `HostSupervisor::spawn` and `SupervisedChain::begin` return at
             once; `HostProcess::poll_startup` and `SupervisedChain::poll`
             notice Ready (Swapped), the refusal (Down, not retried) or the
             timeout (Down); a restart is `Restarting`, then a later
             `Swapped`, the old slot in the plan meanwhile. The blocking
             `start()` stays for harnesses. `SupervisedChain::idle()` and
             `HostProcess::idle()` (rt-engineer item 5). ctest
             `plugin_client_host_{async_start,ready_timeout,async_refused}`,
             and `miss` checks Restarting before Swapped with no poll over
             150 ms. Still blocking on the control thread: `HostProcess::stop()`
             (shutdown word, then up to 2 s) from `retired()` and the
             destructor; make it asynchronous with the control-server PR.
       - [x] rt-eng M5: fade/ramp state per node, keyed by the chain's
             stable id like the delay lines, not per slot, so make-before-
             break does not cut hard; the silent block a channel switch
             causes does not count toward the 8-miss streak; below quantum
             64 the 64-frame fade spans blocks. One line in ADR-0012 §3/§5.4.
       - [x] A2.2: the caller charges `value_copy_bytes` against
             `kValueCopyBudgetBytes` per callback (first submits wait,
             held-change resyncs submit without the copy and stay set).
       - [x] A2.5: the plan node carries the store's index, not a pointer
             (`PlanNode::param_store`, filled through the builder's
             ChainResolver; PDC PR, ADR-0012 checklist 3).
       - [x] A3: the reachability test (nm); the RTSan test is written, its job is the item above (no `common/platform` symbol but
             `wake_all` reachable from `Session::process`) and the RTSan
             test for `wake_all` (Unverified 10) land BEFORE the first
             `SONORA_RT` caller of `wake_all`.
       - [x] `contracts/plugin/host_control.h` (fd-3 socket messages,
             `kHostWireVersion`, `wire N` appended to `--version`) as its own
             contract PR with both reviews, before plugin_client's host
             supervisor (Hello/Ready, `GetState` for make-before-break). PR #51.
       Carried from the PR #51 rt-engineer review, for the host supervisor and
       the control-server wiring (ADR-0012 checklists 4 and 5); the contract
       text is in `host_control.h`:
       - [x] rt-engineer co-review of #78, fixed: replies matched to the
             requests outstanding, State's identity checked, unsolicited
             messages held under a cap (H1); the state caps checked before
             any copy, a state over 16 MiB that instance's refusal (M1);
             touches by a wall-time bucket that lets a stalled pump's backlog
             through, GestureEnd bursts coalesced and a kill only past ten
             times the human rate (M2); the Ready bound from the Load fully
             sent, `wants_write()`/`socket_handle()` (M3); the refusal text
             kept, one answer to Load (L1); messages of hosts let go handed
             over (L2); duplicate and high descriptor targets refused,
             file-action errors checked (L5). ctest
             `plugin_client_host_control_{rates,unsolicited,breaches,load_cap}`.
       - [x] #72's follow-ups (#issuecomment-6246382528), done in the #78
             round: one time base for the Ready deadline (set from the
             caller's clock at the first poll_startup, not spawn's own);
             `HostProcess::refused()`'s comment says what it covers and who
             reads it; tests for a host that exits before Ready, a
             replacement that never reaches Ready, and a chain destroyed
             while its host starts (ctest `plugin_client_host_control_start_paths`).
       - [x] M3, the control server's side: the control thread sleeps on a
             `common/platform` WaitSet (self-pipe, polled on that thread): its
             clients' notify(), each running host's `exit_handle()` and, only
             while `wants_write()`, its socket for POLLOUT, from a registry
             of every host the supervisor spawned. Only what the next turn
             services is listed, so nothing spins. ctest `platform_wait_set`,
             `plugin_client_host_control_watch`.
       - [ ] Hosts' sockets for POLLIN too (host_control.h asks for it): a
             gesture from an editor reaches the document at the next 50 ms
             turn today; needs a service-every-turn rule for every holder
             that drains, so a dying host's unread datagrams cannot spin.
       - [ ] WaitSet spin (#198 review): a chain in `PluginHosting::retiring_`
             awaiting its epoch is never pumped, yet `HostSupervisor::watch`
             (`engine/plugin_client/src/host_supervisor.cpp` ~736) lists its
             hosts' sockets Writable while `wants_write()`; pump those hosts
             each turn (or list only serviced holders) so POLLOUT cannot wake
             the control thread in a loop (`plugin_hosting.cpp` ~865-870: a
             restart sending a multi-MB Load while the chain retires).
       - [ ] L6 on #78: the Hello pid check assumes no PID namespace; a
             sandboxed host (bwrap, unshare) needs the pid as the engine sees
             it compared another way.
       - [x] HostControl in the supervisor (`feature/plugin-host-control`):
             hosts start with `--control-fd 3 --shm-fd 4 --clock-fd 5`
             (`ChildProcess::Options::handles`), EngineHello and Load
             queued before the spawn, Hello checked (versions, pid),
             Loaded checked (one entry per instance, each table the scan's
             size, latencies plausible) and required with the region's
             Ready before the chain binds; every later message decoded
             and checked (instance, dense parameter) and handed to the
             control server (`take_host_messages`); Shutdown on the socket;
             `--version` must name the wire version too. A refusal names
             its instance (`refused_instance`, for change C). ctest
             `plugin_client_host_control_{loaded,refused_instance,bad_hello,bogus,flood,half}`
             (a scripted fake host for the contract breaches),
             `platform_ipc` `a_handle_is_passed_to_a_child_beside_the_regions`.
       - [x] M2: the engine enforces the touch rates itself: at most
             `kMaxTouchesPerSecondPerParam` ParamTouched per (instance, param)
             and `kMaxGestureEndsPerSecond` GestureEnd per host in any
             one-second window. Past either, the host is a protocol fault
             (kill, crash path); ctest `plugin_client_host_control_flood`.
             The PluginFault naming the insert is the control-server PR.
       - [ ] M4: before Reconfigure, an RtCommand sets the node's slot
             "excused" flag. Misses while it is set are played (fade,
             silence) and counted, but never count toward the 8-miss
             removal. The flag clears when the plan built from Reconfigured's
             `latency_generation` is swapped in, or with the kill on
             timeout. The window after resume plays misaligned, not silent,
             until that swap (ADR-0012 §5.4). Test both edges.
       - [x] M1: kill a host when `Link::stalled(now, kStalledMessageMs)`
             (checked in every poll; ctest `plugin_client_host_control_half`).
             `HostProcess::send` refuses past `kMaxQueuedBytes`; the caller
             (control server) kills on that refusal.
       - [x] Low: a Load that passes `kMaxMessageBytes` is refused at spawn
             with "<chain>: the chain's plugin states exceed the 64 MiB Load
             cap"; the control server turns it into the PluginFault. Not
             tested with a 64 MiB state (unverified).
       - [ ] Use the contract's helpers: `EngineChannel` per slot,
             `collect_output` (count is a miss and a fault), `hold_param`,
             `submit_block`; `parse_version_line` at start-up; `mlock` each
             region and report a failure (auditor L3); refuse plugin
             hosting when `common/platform`'s SharedRegion could not add
             `F_SEAL_FUTURE_WRITE` (needs an accessor there; auditor L2).
       - [x] Start and stop hosts from the document diff (the set of active
         insert ids before and after each change), not from the op kind:
         `PluginHosting::show` after every document change (undo, redo,
         SetInsertActive included); AddInsert/ReplaceInsert are resolved against
         the scan worker's catalog (amendment of 2026-10-19, item 6).
       - Key an instance on (insert id, channel layout) in the plan builder.
       - `InsertChainRunner` over PluginClient is `PluginChainRunner`
         (done, see above). Left for checklist 5:
         the ChainResolver fills latency_frames from
         PluginClient::latency_frames(slot) and the slot, generation,
         store and node state from the supervisor. Match the explicit
         0xFFFFFFFF "none" for param_store and node_state. A callback
         longer than max_block_frames passes every chain through unrun
         (counted); show Session::chain_bypassed_blocks() somewhere.
       - Wire Qt File > Save to send `FlushPluginState` and wait for its
         reply before serialising (ADR-0012 §8), once a host can hold state.
         Done in the UI insert-slots PR (ADR-0012 checklist 6); Alt-drag
         copy flushes the source insert the same way.
       - `active` on `AddInsert` (op codec, session-format and protocol
         change; ui-engineer and rt-engineer co-review under ADR-0007 §6).
         Until then an Alt-drag copy of an inactive insert is AddInsert
         (active) then SetInsertActive(false): two undo steps, so the
         first Undo leaves the copy active and starts its plugin, and the
         engine starts a host only to stop it. test_inserts
         `copy_of_an_inactive_insert` pins the current behaviour; flip it
         when the field lands (review of PR #50, medium).
       - Insert-slot mouse gestures per profile: Ctrl-click bypass,
         Ctrl+Start-click inactive and Alt-drag copy are Pro Tools' and
         apply under every key map, `logic.json` included. Logic's own
         (Option-click bypass on a slot, among others) need a mouse section
         in the key-map format (`keymaps/README.md`), as keys have; they
         clash with no key binding meanwhile (review of PR #50, low).
5. [ ] LV2 state save/restore, `worker:schedule`, presets; plugin manager;
       editors under WSLg (the host opens parentless X11 toplevels). VST3
       hosting is done (this PR, `brain/research/plugin-host-vst3.md`);
       VST3 state (`getState`/`setState`), instruments (event input, no
       audio input) and `hostchecker.vst3` against the host remain.
       - Legacy VST3 bundles without a `moduleinfo.json` (before VST 3.7.5)
         are loaded into the serving host itself to find a class, so their
         static constructors and factories run beside the chain's plugins
         (`brain/research/plugin-host-vst3.md`, Finding 9). Isolate them:
         resolve the class in a child, as `--list` does, and load only the
         bundle that has it.
       - [x] LV2 `worker:schedule` (required or optional): a request and a
         response ring per instance (lock-free, 16 KiB each, a full ring
         answers `LV2_WORKER_ERR_NO_SPACE`), one worker thread per
         processor at the host's normal priority, woken by `signal()` like
         `done_word`; responses and `end_run` inside the processing
         thread's run, bounded by what had arrived when it began; work()
         never beside restore() or re-activation (a lock the processing
         thread never takes). Schedules from restore() are answered in the
         first run. The worker thread has a 512 KiB stack (`start_thread`,
         locked memory), and a plugin whose worker cannot start is refused.
         ctest `plugin_host_worker{,_futex,_control}` (the test plugin
         applies its gain only through work()'s two responses, and goes
         silent if work() runs on the run thread, a response arrives
         anywhere else, or a run() follows one without end_run; fails
         refused without the feature), `plugin_host_worker_restore` (a
         schedule from restore() answered in the first blocks),
         `plugin_host_lv2_worker` (the ring).
       - [x] A work() that hangs no longer holds the host's main thread:
         restore and re-activation take the worker's lock with a deadline
         (the engine's bound for the answer, kLoadTimeoutMs or
         kReconfigureTimeoutMs, less 1 s), and past it are refused with the
         reason (a Reconfigure answered by Fault{Plugin} naming the plugin's
         hung work(), the host exits Faulted). Teardown waits 1 s for the
         worker, then abandons it and `_exit`s Faulted, running no
         destructor that would free what a returning work() touches (its
         instance, the URID map, the library; #111 review). ctest
         `plugin_host_worker_hang` (the test plugin's work() never returns
         at gain 0.25; fails without the change: no answer for 10 s and a
         host that never exits), `plugin_host_worker_slow_exit` (a work()
         that returns and maps a URID 1.5 s after the abandon; the host
         has already exited Faulted, not by a signal).
       - [x] Worker requests and responses refused because a ring was full
         are told to the operator, as ADR-0012 change G treats non-finite
         output: the host sends Fault{WorkRefused} (HostControl wire 2)
         naming the plugin, the first at once and the rest summed at most
         once per second, and the rest after its last run(); the engine
         posts one non-standing Notice per run of the chain naming plugin,
         track and slot, and carries the count in InsertState::work_refused
         (state layout 3, only rises). No fault stands. ctest
         `plugin_host_worker_flood` (the test plugin schedules 1536
         requests a block, 1 ms of work() each, at gain 0.0625),
         `plugin_hosting_work_refused`, `plugin_hosting_server_work_refused`
         (the count in the state block, one Notice at the client, no
         PluginFault); each fails without the change.
       - [x] Touches the engine never got are told to the operator the same
         way (HostControl wire 3): Fault{EventsDropped} now counts only
         touches lost in the host's queue (instance -1, per chain), and
         touches of a parameter with no dense index are
         Fault{ParamUnmapped} naming the plugin. The host throttles all
         three counted faults alike (first at once, then summed at most
         once per second, the rest sent before it stops). The engine counts
         them (`PluginHosting::touches_lost(track)`,
         `param_unmapped(insert)`) and posts one non-standing Notice per run
         of the chain: the track for lost touches, plugin, track and slot
         for unmapped ones. No fault stands. A move whose touches were lost
         is still recorded (#121 review): an end with its begin lost, or at
         a value newer than the one end_all sent, is a gesture of its own,
         and 100 ms after a drop (and before the host stops) every
         parameter and bypass whose plugin value differs from the engine's
         last value, with no gesture open, is sent as one (a lone edit
         lost). ctest `plugin_host_gestures`
         (`an_end_with_its_begin_lost_is_recorded`,
         `a_lost_lone_edit_is_recovered_from_the_plugin`); the counts clear
         on session open (`plugin_hosting_touch_faults`). ctest
         `plugin_hosting_touch_faults`, `plugin_host_vst3_gesture` (the
         read-only touch is ParamUnmapped for instance 0, no
         EventsDropped), `contract_host_control`.
       - [ ] The lost and unmapped touch counts are not in the state block
         (InsertState has `work_refused` only; lost touches are per track):
         a state layout change with the UI's co-review.
       - [x] Plugin state through the session file (`t4-lv2-state`):
         `FlushPluginState` with hosting sends GetState to every running
         instance (`PluginHosting::request_states`; ids unique across
         hosts; a host that stops, restarts or is replaced before it
         answers fails its requests, one silent past kReplyTimeoutMs is
         killed), the saver thread writes `Plugin State/<sha256>.state`
         (`SessionFolder::write_states`, paced behind a checkpoint like a
         save), then `SetInsertState` goes to the document and every
         replica, then the reply; Failed names each insert whose state
         could not be had. A plugin with no state of its own gets none.
         A crashed host restarts from the flushed state
         (`SupervisedChain::set_state`), not the one it started with.
         ctest `plugin_hosting_state_flush` (fails without set_state: 605
         blocks flushed, 4 after the crash), `plugin_hosting_server_state_flush`,
         `session_folder`, `session_saver`. The LV2 host's save/restore
         and `worker:schedule` were already in (`plugin_host_state_lv2`,
         `plugin_host_worker_restore`). No protocol change.
       - [x] (#269) The GetState timeout is tested: ctest
         `plugin_hosting_state_read_timeout` slows the worker plugin's save() past 5 s through
         `SONORA_TEST_SLOW_SAVE_MS`; it fails with the deadline disabled.
         - [ ] (#269 review) It asserts `longest_turn < 100` ms; on the 50-minute sanitizer job a
           loaded runner could stall a turn that long: measure it there or raise the bound to about 500 ms.
       - [x] States go to the engine's session folder, the session file
         wherever the UI saves it: the saver now copies each state the
         file names into its own folder (tmp, fdatasync, rename, one
         `Plugin State/` fsync) before writing it, and refuses the save,
         by name, when one is in neither folder (#131 B1). The folder
         sync is repeated until one has covered every state (N1), and
         `Plugin State/*.state.tmp` is swept when a folder is first seen
         (N2). ctest `session_folder`, `plugin_hosting_server_state_flush`.
       - [ ] Recorded audio has the same root cause (#131 review): takes
         land in the engine's `--dir`, the session file wherever the UI
         saves it, so a session saved elsewhere names audio its folder
         does not hold. Fix at the root: the engine follows the session
         folder (open/save moves `--dir`), which would also retire the
         state copy above.
       - [x] LV2 states that hold files, in the host (ADR-0029 slice 1, #276):
         `makePath`, `mapPath`, `freePath`, HostControl wire 4, ctest `plugins_host_state_files`.
       - [x] (#283, #289) Host side of safe saving: byte caps (1 GiB per file, 4 GiB per save, 512 MiB
         kept free), one State deadline per host at a time, a copy budget against `kStateReplyTimeoutMs`,
         `.incoming-*` sweep, 0444 files re-hashed before use, no write through links.
       - [ ] LV2 states that hold files, in the session (ADR-0029 slice 2): the engine sends
         `scratch_dir`/`session_dir`/`save_dir` and `kGetStateNoCopy` during a take, `StateRef.files`,
         Save As and cleanup. Needs session format 17 and protocol 40 (#290 took 16, 13 and 39);
         shares `plugin_hosting.cpp` with the ADR-0027 lane work, so not in parallel with it.
         - [x] (#298) Slice 2a, the model half: `StateRef.files`, placed and synced by the saver, never
           through a link (format 17, window 14, protocol 40). Slice 2b, the engine half, is #299 (open at this chore).
         - [ ] Engine: wait `kStateReplyTimeoutMs` (60 s) for a `State`, not `kReplyTimeoutMs`.
         - [ ] Engine: show an operator notice for a counted `Fault{Plugin}` (path refusals);
           `plugin_hosting.cpp` ignores it today.
         - [ ] `-Wmissing-field-initializers`: positional brace inits of `GetState`/`State`/`LoadInstance`
           warn (`contracts/plugin/tests/test_host_control.cpp`, `plugin_hosting.cpp:1150`).
       - [ ] plugins.host.state follow-ups from the #276 review:
         - [x] N1 (#283): byte caps per file and per save, free-space check before copying.
         - [x] N2 (#289): sweep `Plugin Files/.incoming-*` left by a host killed mid-copy.
         - [x] N3 (#289): saved plugin files read-only (0444), re-hashed before being named by their sha.
         - [x] N4 (#289): refuse to save through a symlinked `Plugin Files/` or `<sha256>/`.
         - [x] N5 (#289): ADR-0029 §6 amended for `absolute_path`'s passthrough.
         - [x] N6 (#289): makePath through a symlink out of the scratch folder, refused and counted.
         - [x] (#283 review, #289) GetState deadlines of one chain run one at a time; a copy aborts with a
           Failed text near `kStateReplyTimeoutMs`; `plugins_host_state_copy_caps` covers `free_space`
           false, free < size and a source that grows mid-copy.
         - [ ] Measure copy+fdatasync throughput on a real USB 3 stick to justify `kMaxStateCopyBytes` and
           `kStateCopyBudgetMs` (#283 review, #289).
         - [ ] The 512 MiB free-space margin is checked per host and per file; concurrent hosts or a take
           can consume it together; reserve or serialise across hosts in slice 2 (#283 review).
         - [ ] Verify `Plugin Files/` against its directory hashes when a received session is opened
           (engine, slice 2): a file the host never saw is trusted at restore (#289).
         - [ ] "Collect plugin files": an operator action that copies files named by pre-wire-4 absolute
           paths into the session (ADR-0029 §6 amendment, #289).
         - [ ] Open plugin files with `O_NONBLOCK` in `copy_in`/`name_in` so a FIFO swapped in after the
           `is_regular_file`/`lstat` check cannot block the save until the engine kills the host (#289 review N1).
         - [ ] `copy_in` keeps an existing `Plugin Files/<sha>/<name>` that verifies instead of renaming
           over it; the new inode makes other hosts' `seen_` entries stale ("saved after the take") (#289 review N2).
         - [ ] Check whether 0444 plugin files on a FAT/exFAT session disk get the read-only attribute and
           block deleting the session folder on Windows (suspected, #289 review N3).
         - [ ] ADR-0029 §6: limit the "no absolute path from a restored state is copied" guarantee to paths
           passed through `absolute_path`; a path kept in a plugin's opaque state is not covered (#289 re-review N1).
         - [ ] Probe: give `--probe` a scratch folder, so a plugin that requires `state:makePath` can be
           scanned as usable.
         - [ ] Copy plugin files with reflink (`FICLONE`) where the filesystem supports it.
         - [ ] lilv prints three warning lines to the host's stderr for each saved `atom:Path`: filter
           them, or pass a base URI, once host stderr reaches the operator's log.
         - [ ] Slice 5: a `GetState` whose `save_dir` is a preset store also becomes the host's session
           folder (ADR §6 as written); presets should get a flag, or the host should not move its session folder.
       - [ ] `SetInsertParams` for editor values moved mid-gesture at flush
         time: no editors are hosted yet, so nothing is moved outside a
         gesture end; do it with editors under WSLg.
       - [ ] Presets: LV2 `pset:Preset` listing and load (lilv), VST3
         `.vstpreset` (published SDK format), user presets saved as
         StateBlobs beside the catalog cache; a load is a make-before-break
         restart with the preset as the instance's state. ADR-0029 (#270)
         sets the slices: user presets live in `$XDG_DATA_HOME/sonora/presets/`, not the cache.
         - [x] Slice 1 (host files, #276, above) and slice 4 (user preset store,
           `preset_store.{h,cpp}`, `sonora_preset 1`, #275).
         - [ ] Slice 2: plugin files in the session (above).
         - [x] Slice 3: factory preset listing (LV2 `pset:Preset`, VST3 programs, `.vstpreset`) in the
           probe record and `--read-preset` in the host (#278); `FactoryPresetReader`.
         - [ ] (#278) Wire `FactoryPresetReader` into the scan worker and `LoadPreset` (slice 5); call
           `forget_blocked()` on `plugin.rescan`; read the `.vstpreset` `Info` chunk (category, name) for the list.
         - [ ] (#278) A VST3 program-change parameter's value in the document is written at every Load;
           leave `kIsProgramChange` parameters out of the initial values (`plugin_hosting`).
         - [ ] (#278) Unverified on real plugins: Surge XT and a yabridge plugin, on hardware or in an image that has them.
         - [ ] (#278 review N2) LV2 restore: surface the plugin's `restore()` status (call the state
           interface directly, or wrap it) so `--read-preset` and Load refuse a state the plugin rejects
           (`lilv_state_restore` returns void; the session-restore path has the same gap).
         - [ ] (#278 review N3) `FactoryPresetReader`: persist Blocked presets with the catalog cache
           (cleared on rescan or bundle change), as probes are, when slice 5 wires it.
         - [ ] (#278 review N4) LV2 presets: stat-cap a preset's `seeAlso` files before
           `lilv_world_load_resource`, so one oversized pset .ttl cannot time out the plugin's probe.
         - [ ] Slice 5: the `LoadInsertPreset` op through `engine_control_server.cpp`.
         - [ ] Slice 6: the preset menu in the insert panel (ui-engineer).
         - [ ] Slice 7: mix undo for a preset load (Track 2 item 6).
         - [ ] preset_store follow-ups (#275 review): fsync the parent of every folder `save` creates
           (`<key>` in the root, `<sha>` in Plugin Files); refuse to read through a symlinked plugin,
           Plugin State or `Plugin Files/<sha>` folder in `load`, not only in cleanup and `save`; `save`
           returns IoError when only the post-rename directory sync fails although the preset exists
           (report saved-unsynced); reject Windows-reserved basenames (CON, NUL, COM1, trailing dot or
           space) before the Windows port.
         - [ ] (#275 re-review N1) `PresetStore::save` checks `real_dir` on each store folder before
           `make_dir`, so a linked Plugin Files or plugin folder never gets an empty folder created in its target.
         - [ ] (#275 re-review N2) `PresetStore::remove` and `rename` refuse a linked plugin folder
           (`real_dir` check, as `save` does).
       - [x] (#316) Plugin manager, engine half: the operator's block list (`plugin.block`/`unblock`,
         `~/.config/sonora/plugin-blocklist.json`, never probed, refused in the catalog; ADR-0012 amendment of 2026-11-03).
       - [ ] Plugin manager (ui/qt): the catalog with refusals, rescan,
         per-plugin block list, the yabridge bundles; screenshots. Needs `PluginInfo::blocked` (protocol bump) to tell
         "blocked by you" from "refused by its probe"; favourites are an interface-domain setting (ADR-0012).
       - [ ] (#316) An insert refused because its plug-in was blocked does not restart when it is unblocked (needs
         `plugin.retry` or a reopen); decide. Blocked plug-ins whose bundle is gone are listed nowhere, so the UI
         cannot unblock them.
       - [ ] (#316 review) Block list: keep an earlier `.unreadable` aside instead of overwriting it; say once when
         HOME and XDG_CONFIG_HOME are unset and `plugin.block` cannot persist; cap an entry's name (256 bytes) on read
         so a huge hand-edited name cannot exceed the wire frame and clear the catalog.
6. [ ] **Windows VST through yabridge** (in progress, plugin-engineer;
       ADR-0017, Proposed).
       - [x] Discovery, validation and the real bridge measured (PR 1).
         yabridge 5.1.1 pinned, on Debian's Wine 10.0, with both licences
         recorded (ADR-0017 Y1). The host marks `"bridge":"yabridge"` on
         `--list` and `--bundles-only` lines. The rule is the chainloader
         in the Linux binary, not the Windows directory alone (Y2). A
         `moduleinfo.json` class ID now matches in either byte order:
         before, a bridged bundle with a COM-order Resources file was "not
         installed" (Y3). ctest `plugin_host_yabridge_list_bundles`,
         `plugin_host_yabridge_list`, `plugin_host_yabridge_probe_com_order`
         (fixtures, no Wine; the last fails without Y3) and
         `plugin_host_yabridge_wine`. The Wine test is skipped (77) in CI
         and runs under `tools/test-yabridge.sh`: Sonora's test plugin is
         cross-built for Windows, and the test covers scan, probe, a
         3000-block run, a factory crash costing one entry, and the Liar
         refused by the timeout (Y4). Container round trip: p50 161 µs and
         p99 598 µs through yabridge, against 58 µs and 250 µs native.
       - [ ] Follow-ups (ADR-0017 Y2, Y4, Y6; update of 2026-10-25):
         - [x] `bridge` in the probe record (version 2, version 1 still
           read) and in `contracts/api` PluginInfo (protocol 14), so the
           operator sees "Windows (Wine)" in the chooser and the insert
           panel. ctest `plugin_probe_record`, `api_wire`, `ui_inserts`,
           `plugin_host_yabridge_probe_com_order`; the conformance check
           (`api_conformance_fake` and the engine's) holds that only a
           VST3 is bridged.
         - [x] A crash during a running chain under Wine:
           `yabridge_wine.sh` step 7 (`plugin_driver --scenario
           crash_bridged`), in the Wine-only run (`tools/test-yabridge.sh`;
           skipped, 77, in CI). The host dying and the host going silent
           are both accepted, as long as the callback never waits and the
           plugin is named. Which one Wine gives is not yet measured.
         - [x] The Wine prefix created before the first scan, so a cold probe
           is not cached Blocked: the scanner runs `wineboot --init` before
           anything bridged when `<prefix>/system.reg` is missing. A failure
           is said and nothing bridged is cached. ctest
           `plugin_scanner` (`wine_prefix`, fixtures, no Wine; the cold
           probe is cached Blocked without it) and `plugin_paths`.
         - [ ] The deadline sign-off on the appliance with the UMC1820 and a
           real Windows plugin, before it is offered.
       What it needs:
       - Wine and yabridge (GPL-3.0) in the plugins image and, later, the
         appliance. Debian trixie main has Wine 10.0 (`wine`, checked
         2026-10-13) but no yabridge: pin an upstream yabridge release, check
         which Wine versions it supports, and record both licences.
       - `yabridgectl sync` turns Windows `.vst3` bundles into Linux `.vst3`
         bundles under `~/.vst3/yabridge`, which the VST3 host already scans
         and runs. The Windows VST2 path makes `.so` VST2 plugins, which
         this host does not load: VST2 needs Steinberg's VST2 SDK licence
         (no longer offered) or a clean-room header; decide before doing it.
       - A test plugin with a Windows build under a free licence (an LSP or
         DPF Windows VST3), so CI runs one through Wine. Measure the cost:
         yabridge adds its own IPC hop (plugin host -> yabridge -> Wine),
         which lands inside this host's block budget and must be measured
         against the 2.67 ms deadline before it is offered.
       - Crash isolation holds as is: a Wine crash ends this host process.
       - Licence checks and copy protection inside Windows plugins (iLok and
         the like) are not circumvented (ADR-0004); a plugin that needs
         them under Wine either works or is reported unusable.
       - Editors stay out of scope (ADR-0010).
7. [ ] Freeze, bounce in place, offline processing; the curated stock set.
8. [ ] Follow-ups from the PR #80 review (non-blocking):
       - `plugin.retry` is unhandled, so the fault text should name the
         recovery steps (make the insert inactive and then active, remove it,
         or reload the session). Add a test that a later document change
         leaves a down chain down.
       - The forced re-post overwrites a parameter that is being dragged; it
         should use the last touched value.
       - [x] A saved state that cannot be restored (its file over the 16 MiB
         state cap, missing, unreadable, not matching its hash, or refused
         by the host in `Loaded`) loads at defaults plus its params and
         raises a standing `PluginFault` on that insert, cleared once the
         document names another state or none (ctest
         `plugin_hosting_state_not_restored`).
- [x] Plugin parameter automation (ADR-0027 §5): lanes keyed by insert id
      and ParamValue key, carried in the plan beside the mix lanes,
      evaluated once per block at the block's first frame less the chain's
      latency into ADR-0012's block-tagged last-value table; no new IPC.
      After the write slice (Track 1).
  - [x] Slice 1, engine side (#212): lanes are played once per callback into
        the chain. The rest is under "Plugin lanes follow-ups from #212 and #226".
- [x] `insert_chain_runner.h:38-41` comment says events are posted
      changes followed by plan plugin lane values (#243).
- [x] `test_plugin_automation`: Trim mode, a lane on an unbound or
      silent chain, and a period of another size (#243).
- [x] Engine never sends a non-finite plugin lane value, so a NaN lane is no longer
      resent every callback (#243); the model already refused them (#226).
  - [x] (#304) Track 1/2: the plan builder refuses non-finite plugin lane values when it gains
        plugin lanes (with key-to-index resolution).
  - [x] (#304, #320) #243 review: a skipped non-finite lane lets a posted knob win; interpolate in
        double or clamp so an overflowing pair of finite points still yields a value.
- [x] (#226) Plugin lanes in the model: `AutomationParam::Plugin` keyed by insert id and
      ParamValue key, session format 14, window format 11, protocol 36; lanes follow their
      insert (remove, replace, move, duplicate, undo). Saved, undone and replicated.
- [x] (#250) Plugin lanes: builder key-to-index resolution; a lane whose key names no
      parameter of the plugin is skipped (`LaneResolver`, `PluginHosting::resolve_lane`;
      over `max_plugin_lanes` the build is refused).
- [ ] Plugin lanes follow-ups from #212 and #226: restoring knob values on leaving lane
      play (post to the first plan without the lane; shares Touch release with the write
      slice); per-insert latency; touch and write; mute and send automation; UI.
  - [x] (#329) #250 review: a scenario with two inserts automating a parameter of the second
        instance.
  - [x] (#329) #250 review: stepped, integer and enum parameters carried as a flag in `ParamDesc`,
        so a lane holds between points instead of interpolating (host wire 5, ADR-0027 §5).
  - [ ] (#329 review) `vst3_host.cpp:904`: a VST3 parameter with stepCount >= 4096 is not marked stepped; set
        `PortInfo::discrete` for any stepCount > 0, and say so in the ADR-0012 stepped amendment (it still says
        "below 4096"). Stepped for VST3 is untested against a real VST3. `test_plugin_hosting` lanes_second_insert:
        automate a value other than the default before the transport, so the check proves routing to instance 1.
  - [ ] (#320) The writer's thinning at `automation_writer.cpp:223` still subtracts in float; it needs the same fix
        when plugin lanes gain a writer. `test_automation.cpp` main() is over 100 columns after #320; reflow.
- [ ] (#322 review, open PR) `plugins/host` `editor_x11.cpp`: a plugin fd closed while registered returns POLLNVAL at once
      and spins `watch()` at 100% CPU; no `XSetIOErrorHandler`, so an Xwayland restart `exit()`s every host that opened an
      editor (close the display and answer EditorClosed). (#339) `dispatch()` skips `Entry.dead` fds in the main-thread poll.
- [ ] (#315, #332 review, open PRs) N1 meters: resetting many `LoudnessMeter`s in one callback misses the q128 deadline
      (64 stereo meters 3073 us against 2667 us; stagger one per callback, document ~65 us per meter); `ratio_tp >= 1.5` may
      fail on MSVC; `true_peak` after an overflow-guard trip reads FLT_MAX for the whole next block; a +Inf on the bus is
      metered as silence (publish `master_meter().nonfinite_samples()` or show it as clip).
- [ ] (#333 review, open PR) `test_heal_separation`: refusal cases for different gain_db, mute, fade_in and source
      channel; no `docs/images` scene exercises heal; `edit.consolidate` has no handler.
- [ ] (#334, #335, #338 review, open PRs) De-esser: redesign the bell and advance its ramp while in wide or listen mode, so
      switching back to band does not click. Saturator: say in the quality label or docs that eco (2x) folds 4th/5th harmonics
      of 10-19 kHz tones (-53.7 dBc warm). Phaser: tighten `zipper_dbfs` from -60 to the measured margin.
- [ ] (#302 review, open PR) `test_automation`: give row 1 audio and assert the moved track keeps gliding on its new row;
      `take_boundaries` failed once in the full Release ctest (`test_take_boundaries.cpp:335`), passed 10/10 alone: track it.
- [ ] (#313 review) `PlaybackController::apply_gain()` stores the pan without `pan_of()`; clamp as `apply_mix()` does. `track.h`:
      move the trim-fader comment back above `trim()`.

### Track 5: dev environment (distro-engineer, researcher)

1. [ ] Measure WSLg audio from WSL2 Debian trixie (`devenv.wsl_measure`). Done (#292, first real run
       on the laptop, `brain/research/wsl-dev-environment-measurements.md`): playback bridge works,
       quantum 48000/128 stable, engine xruns=0 over about 4 min. Still missing:
   - [ ] the 10-minute xrun run;
   - [ ] round-trip latency (no tool yet);
   - [ ] the microphone (silent at RDPSource: check with a real mic);
   - [ ] WSLg's PulseAudio server stops answering while the mic tunnel is linked (seen 3 times,
         `rdp-source ... q overrun`; `wsl --terminate Debian` cures it): try a newer WSLg
         (`wsl --update`) or open the mic tunnel only while recording (#292).
2. [x] `tools/dev-wsl.sh`: builds engine and UI, starts PipeWire on onboard audio, runs both. (#284, #292:
       first real run, systemd socket released, stalled-tunnel detection, default flow exits 0.)
   - [ ] (#292 review) `tunnel_dead` requires the overrun line to be recent (or a count of at least 3 in
         the last 20 lines) so one recovered overrun cannot restart PipeWire; do not restart PipeWire
         from `selftest` while the engine runs.
   - [ ] (#292 review) `dev-wsl.ps1`: map exit 143 to 0 only when this script ran `stop` (a marker file
         written by `do_stop`), not for any SIGTERM of the UI; the mapping is verified by reading only.
   - [ ] (#292 review) Mark failure 3 (143 to 0) in `wsl-dev-environment-measurements.md` as verified by reading only.
   - [ ] (#284 review) `dev-wsl.sh user`: back up `/etc/wsl.conf` to `wsl.conf.sonora-bak` on the first change;
         warn when uid 1000 is another user (NOPASSWD sudo is granted); `wsl_conf_set_user` must strip CR
         and comments before matching `[user]`; remove the duplicate old `90-NAME` sudoers file.
   - [ ] (#284 review) CI "Shell scripts" step: fold `apt-get install dbus-x11` into the Install step
         (it relies on the earlier `apt-get update`).
3. [x] (#310) CI: the Thread and address sanitizers job ran out of disk (No space left
       on device) in the ASan/UBSan build on a docs-only PR (run 41246994280);
       add a free-disk-space step or prune the build tree between the TSan and
       ASan builds. Follow-up: if the `df` after the removal still shows under ~5 GB free, add a runner
       disk-freeing step, timed in that run.
4. [ ] CI follow-ups from #230 (the missing-set recompute after the head read is done in #311, tested in #326): `tools/merge-checks.sh` takes its missing-set snapshot before
       it reads the head SHA, so a push in that narrow gap with only cheap checks registered
       could pass; recompute the missing set after the head read. Measure the ccache hit rate
       and the new sanitizer duration over two runs after #230 (the first is cold). Trade-offs
       #230 left unapplied: move ASan+UBSan of the dsp_/native_ suites to nightly (largest
       saving, UB in a processor caught a day late); split Thread and address sanitizers into
       two parallel jobs; merge Record, BWF interop and Quantum into one job (both rename
       required checks).
5. [x] `ci.yml` hunks of #242 and #247 (merged).
6. [x] #223 review: `bus_dead` checks the saved bus pid (#284); `sonora-wsl.cmd` has no paren block and
       exits with the script's code (#284). `status`, default flow, `user`, `run`, `shortcut` ran on the
       laptop (#292).
7. [x] (#251) `WavWriter` counts only frames that reached the file; a failed flush never
       leaves a header claiming audio the disk refused (unbuffered stream, `close()` clamps
       to the file).
   - [ ] #246/#251: delete `KNOWN_SHORT`, `MAX_KNOWN_SHORT_BYTES` and their branch in
         `check_take()` from `tools/failed-take-quit.py`, and the `self_test` cases that
         expect `known=True`, now that #251 fixed the miscount. OS 2.
   - [ ] #251 review: build the 654-byte header in memory and write it with one `fwrite`;
         run the refused-take path on MSVC (`setvbuf` and the `SEEK_END` pad seek are untested there).
   - [ ] Waits on the owner's authorization: delete the old git worktrees, 269 safe local branches and 53
         safe remote branches; also the stale remote branch `plugins/state-files-safety` (#289 landed
         the work under another name).
8. [x] (#273) `tools/clean.sh --worktrees-only`: judges every worktree under `.claude/worktrees/` in
       parallel, then removes the merged, clean, idle ones; `--dry-run` lists the candidates.
   - [ ] `tools/clean.sh --worktrees-only` does not cover the old worktrees outside `.claude/worktrees/`
         (`C:/source/sound-*` and `C:/source/wt-*`, about 6 GB; 25 were removed by hand): extend it to them with the same safety
         rules (not locked, clean status, idle for `ACTIVE_MINUTES`, merged into origin/main, never
         the primary checkout, never a branch delete).
   - [ ] (#273 review) Re-check lock, status and the active-minutes mtime right before each worktree
         remove; judging all first widens the check-to-remove gap to minutes.
   - [ ] (#273 review) Refuse `--worktrees-only` combined with `--deep` or `--host-build-cache` (ignored
         silently today, and the dry-run SUMMARY claims a host cache prune).
   - [ ] (#273 review) Count only successful removals in the SUMMARY "from N worktree(s)"; `WT_COUNT`
         goes up before `act`, so a failed removal is counted.
   - [ ] (#273 review) Pass candidates between the judge jobs and the parent with a separator a path
         cannot hold (tab or NUL), not `|` (`w="${c%%|*}"` cuts a path at its first `|`).
   - [ ] (#273 review) Report a judge job that exited non-zero as "keep (could not judge)" and
         trap-remove the temp dir on exit (a bare `wait` reaps a failed job silently; an abort through
         `wait -n` leaves `$JDIR`).
- [x] (#311, #326) merge-when-green decides from one checks snapshot between two equal head reads, on `state` (only SUCCESS
      and SKIPPED are green); `tools/test-merge-checks.sh` runs in the "Shell scripts" job; the smoketest exits 1 on a failing
      verdict and `test-boot-qemu.sh` waits up to 60 s for QEMU to power off.
- [ ] (#326) Reading the checks of the exact head SHA: `gh pr checks` has no such option; the two head reads and
      `--match-head-commit` cover it. (#309 review, open PR) `dev-wsl.sh`: `wsl_conf_set_user` writes `default=` without CR
      into a CRLF file; put the stop marker where `stop` and `run` resolve the same runtime dir.

### Later stages, in order (detail in `progress.json`)

DAW 6 MIDI and instruments, DAW 7 tempo/time/pitch, DAW 8 interchange,
DAW 9 Logic creative tools and content, DAW 10 surfaces/sync/video, DAW 11
surround. Researcher, before DAW 6: pin the Pro Tools Reference Guide
edition (PT-RG) and check every `ref` in `progress.json` against it and
LP-UG 12.3; flag any feature that is content rather than behaviour.

## OS packaging (after the Complete DAW)

Every section from here to "ADR-0010 display stack" that touches the image,
the USB stick, QEMU or hardware is OS packaging (ROADMAP, Milestone 2). Do
not start or extend those items before the Complete DAW closes (owner,
2026-10-13). Engine items inside them (the bext date) are pulled into DAW 1.

## Phase 1 (OS 1, after the Complete DAW)

- [x] The image writes `BUILD_ID` into `/etc/os-release` (#207): the plugin
      catalog cache's header carries it (ADR-0012, amendment of 2026-10-19,
      change B); every cache is discarded once, with one Notice, when it
      first appears.
- [x] (#217) The `0100-sonora-system` hook falls back to `BUILD_ID=unstamped` when
      the sanitised id is empty.
- [x] Compile the engine on Debian trixie and fix what the compiler finds. (#240) GCC
      14.2: one `-Wformat-truncation` in `utc_stamp` fixed.
  - [ ] Model track: add `data_from` (or `{}`) to the `PlaceMidiRegion` brace-inits in
        `test_midi.cpp`, `test_midi_chunks.cpp` and `test_sequence_file.cpp` (27 sites,
        `-Wmissing-field-initializers`).
  - [ ] `tools/build-engine.sh` passes `SONORA_DSP_QUICK` and `-j` through to the
        container ctest, as CI does (the local run took about 22 min). Optional.
- [x] Run `ctest`; make the ring buffer and BWF tests pass. (#240) 276/276 in the
      trixie container.
- [x] `live-build` config: package list, RT kernel, PipeWire from backports. (#238)
      PipeWire 1.6.9 and WirePlumber 0.5.12 pinned from a dated backports snapshot; the
      hook fails the build if the pins are not what got installed.
  - [x] (#285) http vs https for the snapshot decided: http (ADR-0002 amendment).
  - [x] (#303) Put trixie and trixie-security on a snapshot too (`lb config --mirror-*`), so a
        point release cannot change the kernel between two builds of one commit: apply the snapshot
        mirrors in `iso/auto/config` plus `config/apt` Check-Valid-Until, with a timed cold build
        through snapshot.debian.org; have `test-image-config.sh` check the timestamp in auto/config
        matches the backports list. Done: `SONORA_SNAPSHOT`, cold build through the snapshot 2288 s.
  - [ ] (#303) `20261101T000000Z` gives kernel 6.12.113-1, older than the 6.12.115 the live mirror gave; bump the
        timestamp (keep the PipeWire pins) once a build is timed on the newer date. `tools/build-iso.sh` native path
        drops `iso/cache` on a timestamp change. `tools/Dockerfile.runtime` still takes trixie from deb.debian.org.
  - [ ] (#303 review) Hook 0100 also scans `/etc/apt/sources.list.d/*.sources` (deb822); ADR-0002: drop "(designed,
        not built)" from the 2026-11-02 amendment heading and fix the `config/apt/` path; Check-Valid-Until is off for
        the whole chroot, so a replayed older Release is caught only for the pinned packages.
  - [x] (#293) Build the ISO and boot it in QEMU with the pins (`tools/build-iso.sh`,
        `tools/test-boot-qemu.sh`): 978 MB image, BOOT TEST PASS 31 ok, no VT login prompts; stage-only
        engine and UI builds, BUILD_ID stamped on Windows, real linger, QEMU in a container
        (`brain/research/iso-first-build-and-qemu-boot.md`).
    - [ ] (#293) Boot through the bootloader (the test boots `-kernel`/`-initrd`), an unaccelerated TCG boot,
          and CI for these changes are unverified.
    - [ ] (#293) A smoketest check that BUILD_ID is not `unstamped` on a git build (it was only an info line).
    - [ ] (#293 review) `tools/build-iso.sh`: build the staged engine in the trixie container even when the
          host has cmake+JACK (the native path uses the host compiler, e.g. Ubuntu GCC with
          `-march=x86-64-v3`: SIGILL risk on a baseline CPU); stage from the build dir `build-engine.sh`
          just built, not the last existing of `build/` and `build-container/`; add an opt-in
          `SONORA_ISO_TESTS=1` to run the full ctest before staging.
  - [x] (#285) `tools/test-image-config.sh` fails if `getty@tty2..6` is enabled.
  - [ ] (#285 review) `SuccessAction=poweroff-force` (honoured since #285) pre-empts the smoketest script's
        orderly poweroff; use `SuccessAction=poweroff`, or drop the script's own poweroff, and confirm
        `tools/test-write-usb.sh` boot 3 `CLEAN_SHUTDOWN` still passes (no QEMU run has confirmed it).
  - [ ] (#285 review) `tools/test-display-fallback.sh`: `trap EXIT` to `docker rm -f` the boot container and
        label containers `org.sonora=1`.
  - [ ] (#285) Add `sonora-smoketest` to CI's shellcheck list (`-s sh`) after fixing its SC2016/SC2013 infos.
  - [x] (#242) `tools/test-image-config.sh` runs in the CI "Shell scripts" job.
- [x] `sonora-session.service`: autologin on tty1 into the engine, respawn on
      exit, no display manager. (#238) Closes the VT getty gap: `NAutoVTs=0`,
      `ReserveVT=0`.
- [x] PipeWire drop-in pinning quantum to 128 and rate to 48000, and holding
      it against clients: `tools/test-quantum-pin.sh`, in CI.
- [ ] Repeat `tools/test-quantum-pin.sh`'s routes with the UMC1820 as the
      graph driver instead of the dummy driver. A real ALSA node may have
      period-size constraints the container cannot show.
- [x] (#253) Decide whether to ship `default.clock.quantum-limit = 128`: not shipped yet
      (ADR-0028).
- [ ] Run `tools/test-quantum-pin.sh` with and without `quantum-limit = 128` on the UMC1820 and
      on a device that cannot run at 48 kHz; ship it if both are clean (reopens ADR-0028).
      Waits on hardware.
- [x] (#216) `limits.d` granting `rtprio 95` and `memlock unlimited` to the audio
      group. Already shipped; `tools/test-rt-limits.sh` keeps limits.d, the unit and the hook in step.
- [x] (#235) Udev rule naming the first class-compliant USB interface: not needed. Port
      auto-connection uses the node description, not the card index
      (`brain/research/multichannel-usb-interfaces.md`).
- [x] (#253) Two USB devices with the same node description: split into "<desc>", "<desc> (2)",
      recognising both pipewire-jack suffix forms (adapter-node port suffix, renamed client);
      `drivers/fake` injection; container checks in `tools/test-engine-entrypoint.sh`.
- [ ] Verify on two identical USB interfaces: the suffix form on real ALSA nodes, and whether
      they report a usable serial (which would make "(2)" stable across boots). Waits on
      hardware. driver-engineer.
  - [ ] #253 review: reconnect when one of two same-model units is unplugged before connect
        (`jack_backend.cpp:479`); the twin block in `tools/test-engine-entrypoint.sh` greps
        `^twin-$n:capture_` but the client is named "Twin Pro"; log the chosen unit at startup;
        the DeviceGone reason names the raw client part, not "(2)".
- [x] `tools/write-usb.sh`: write the ISO and create the persistence partition.
      Verified against a loop device and booted in QEMU, with persistence
      surviving a reboot: `tools/test-write-usb.sh`. Not yet run on a
      physical stick.
- [ ] (owner step) Write the physical stick with `tools/write-usb.ps1` (#294, open at this chore) using the
      exact command lines in `iso/README.md`. Original item: write a physical USB stick with `tools/write-usb.sh`, boot it on a
      physical machine, BIOS and UEFI, and confirm a session survives a
      reboot. The first time the script's USB/removable check meets real
      hardware.
- [x] (#294) Run `tools/test-write-usb.sh` in CI (nightly workflow; first nightly run not yet seen). The container half
      (`WRITE_USB_BOOT=0`) needs only Docker and the ISO; the boots need QEMU
      with KVM.
- [x] (#294; N7: the privileged container exposes host disks) `tools/write-usb.ps1` and its tests against fake disks in the Windows CI job: a way to write the stick from Windows, where the owner works.
- [ ] A verified way to write the stick from Windows: the owner's physical-stick run of `tools/write-usb.ps1` (the owner step above) has not happened.
- [ ] Confirm the first nightly run of tools/test-write-usb.sh (container half) is green; the QEMU boots with KVM stay owner-run.
- [ ] automation.lanes review follow-ups: tracked as the open lines `automation.lanes` follow-ups and `automation.lanes` UI follow-ups from the #181 review (above); tick them done or fold them into one line when the last closes.
      The first attempt (`write-usb-windows.ps1`, removed 2026-10-12) opened
      `\.\PhysicalDrive` with one leading backslash, which .NET resolves to
      `C:\PhysicalDrive`; it erased the stick and then wrote nothing. Check any
      Windows device path byte for byte: a doubled backslash sent through the
      agent's shell tool can arrive as a single one.
- [ ] Boot test on real hardware; record the xrun count in
      `brain/research/` (the first QEMU boot is recorded: `iso-first-build-and-qemu-boot.md`).
- [x] QEMU boot smoke test. 20 checks, including the live PipeWire quantum
      and rate: a running engine that holds its PID,
      `-rt-` in `uname -r`, no failed units, no serial login prompt, and one
      check per defect found so far. `tools/test-boot-qemu.sh`.
- [x] A way to watch it boot by hand: `tools/run-qemu.sh`, going through the
      real bootloader with the shipped command line.
- [x] (#16, 90742dde) bext OriginationDate/OriginationTime: `WavWriter` leaves both zero
      (`common/audiofile/src/wav_writer.cpp:83-92`). EBU Tech 3285 v2 §2.3:
      10 ASCII characters, year-month-day, and 8 ASCII characters,
      hour-minute-second (separator `-` recommended). Every DAW shows a blank
      creation date. Fill them in `open()`, which runs on the control thread,
      not the audio thread, with a regression test in
      `common/audiofile/tests/test_wav_writer.cpp` first. Then delete the
      `xfail` branch in `tools/bwf-interop.py`, whose format checks already
      run once the fields are non-empty. Found by `tools/test-bwf-interop.sh`;
      see `brain/research/bwf-interop.md`. rt-engineer.
      (#321) Stale: `WavWriter` fills both fields since #16. What remains is deleting the `v.known(...)` branch in
      `tools/bwf-interop.py` (~line 482) and fixing the "Defect: OriginationDate/Time empty" entry in
      `brain/INDEX.md` and `brain/research/bwf-interop.md`.
  - [ ] Delete the `v.known(...)` xfail branch in `tools/bwf-interop.py` and fix the "Defect: OriginationDate/Time empty" entry in `brain/INDEX.md` and `brain/research/bwf-interop.md` (the fields are filled since #16).
- [ ] Run the boot test in CI. Needs the ISO built first, which takes tens of
      minutes, so it belongs in a separate workflow on a schedule or manual
      dispatch rather than on every push.

## Blocked on hardware the project does not have (OS 1; the UMC1820 is connected at the end)

- [ ] Confirm the Pro Audio profile actually exposes every channel on the
      owner's Behringer UMC, and record the model and channel count in
      `brain/research/multichannel-usb-interfaces.md`.
- [ ] First real latency figure: lowest quantum that holds with zero xruns on
      that interface, on the RT kernel.
- [ ] ADR-0007 IPC figures on the RT kernel, bare metal, with the engine
      recording 18 channels at quantum 128: socket round trip, `StateView`
      read, futex versus eventfd wake. Include the cost of the wake syscall
      on the audio thread, and whether any xrun is attributable to a reader.
      Feeds the Phase 4 plugin ADR. See `brain/research/adr-0007-measurements.md`.
- [ ] OS 1, proxy on the laptop before M8 merges (ADR-0009 update
      2026-10-13). ADR-0009 Unverified 5: worst-case `process()` on
      the target machine with the UMC1820, 18 tracks × 2 voices plus 18
      inputs at quantum 128, pool and plans pre-faulted. rt-engineer.
- [ ] OS 1, proxy on the laptop before M8 merges. ADR-0009 Unverified 7:
      undo-to-audible latency,
      p99 and max, on a real stick while 18 tracks record. rt-engineer.

- [ ] OS 1, needs a physical USB stick: the capture writer wins the device
      over the playback reader (ADR-0009 §4.4, last bullet). Today they are
      separate threads and nothing orders their I/O; measure with 18 tracks
      recording while 18 play back (Unverified 1), then give the writer
      priority (I/O priority class, or the reader yielding while a drain is
      behind) only if the measurement shows a capture overrun or a drain
      delayed by a read. rt-engineer.

- [ ] On the owner's laptop, no interface: the engine records from the
      onboard card after the 60 s wait, the notice on tty1, `--tracks auto`
      gives its channel count (expected 2). Then with the UMC1820: it is
      chosen over onboard, and plugged in mid-session it is noticed and not
      switched to (ADR-0007 M2 note, item 8).

## ADR-0007 follow-ups

- [x] (#246, #247) A pty-driven check that a quit during a failed take exits 1 with the
      terminal restored: `tools/failed-take-quit.py`, in the CI `engine` job.

- [x] RTSan CI job: `clang-22` from trixie main, its own build
      (`-fsanitize=realtime`, which cannot be combined with ASan or TSan),
      `-Wfunction-effects` advisory. `SONORA_RT` expands to
      `[[clang::nonblocking]]`. CI job `rtsan`, `tools/build-rtsan.sh`,
      `-DSONORA_RTSAN=ON`; every ctest runs under it.
- [x] libjack inside the callback under RTSan in CI (`ci/rtsan-jack`):
      `tools/rtsan-jack.sh`, in CI job `rtsan`, runs `process_cb` and
      `xrun_cb` against jackd2 (dummy driver) and PipeWire 1.4
      (pipewire-jack, the shipped pin): `sonora-rtsan-jack-canary` (a
      malloc after process_cb's libjack calls, must be reported), the
      backend conformance suite, and a recorded take. No report:
      `jack_port_get_buffer`, `jack_get_sample_rate` and
      `jack_last_frame_time` are clean on both, so no suppression or
      scope. `xrun_cb` ran (2 xruns, jackd2); under PipeWire no xrun
      could be caused (SIGSTOP of the device or of the engine for 0.2 s:
      xruns=0), so on the audio thread it is unexercised.
- [ ] Conformance `fault_xrun` on jackd2: an xrun caused by stopping an
      upstream client is counted by `xruns()`, but the dummy driver never
      skips a cycle, so the check's "frame_time shows a gap" fails
      (measured 2026-10-14, `ci/rtsan-jack`). Decide whether the gap is
      part of the contract for an xrun the backend's own period did not
      cause; until then `tools/rtsan-jack.sh` causes the xrun in a take,
      not through the suite. rt-engineer.
- [ ] Load-sensitive tests under `ctest -j16` (16-core dev host, RTSan
      build, 2026-10-14): `dsp_triode`/`dsp_triode_generic` (worst hot
      block over the quiet median 6.18 to 8.64, bar 6) and
      `playback_fake` (worst residual 0.354, expected < 1e-6) failed in
      two of five full runs, and pass alone (`playback_fake` 10 of 10).
      CI's 4-core runners have not shown it. Measure under load, or mark
      them RUN_SERIAL. rt-engineer with dsp-engineer.
      `playback_fake` is fixed (PR #71). The 0.354 is the tone's peak
      at the -3 dB bus gain against silence, which is a missed chunk. The
      test ran 8 blocks per 1 ms sleep, about 21 times real time, so in one
      5 ms reader tick it could roll 40 blocks, past the 4800-frame window.
      With 32 busy loops on 16 cores it failed 5 of 40 runs on main, with 1
      to 25 misses. It now waits for a whole reader pass every 8 blocks
      (`DiskReader::passes()`): 0 of 60 under the same load, 0 of 40 idle.
      `dsp_triode` is still open.
- [ ] `-Wfunction-effects` to an error, per module, once clean. Today (clang-22,
      `ci/rtsan`) it reports SONORA_RT functions calling unmarked ones that
      RTSan, at run time, finds clean: `ProcessorBase::apply_event`
      (plugins/native/sdk), `LookaheadLimiter::set_release` and
      `TruePeakGuard::set_release` (limiter), `Bridge::descriptor`
      (format), and libjack's C API (clean
      at run time on jackd2 and pipewire-jack, `tools/rtsan-jack.sh`).
      `ProcessorBase::on_reset` is done (auditor, PR #54): no test reached
      process()'s non-finite-output branch, so `native_sdk` now forces a
      NaN from inside a processor and the harness's `check_reset` runs every
      processor's on_reset from a nonblocking function; both clean under
      RTSan, and the hook is `SONORA_RT`. Mark the
      ours `SONORA_RT` (the hooks are an SDK interface change, so with the
      dsp-engineer's review), then promote the module. rt-engineer.
- [x] In that RTSan job, run `test_playback_mix` and `test_disk_reader`'s
      reader stress test (with its deactivate cycles) at least: they drive
      `Session::process()` and the chunk-slot loads through every playback
      path (fades, crossfades, ramps, misses, locates, swaps, delay lines).
      From the PR #31 RT audit. distro-engineer with rt-engineer.
      PR #41's RT audit adds about ten audio-thread functions checked by
      reading only (FrameClock, PlanExchange::acquire, render_segment,
      FlushDenormals): the job should cover `test_playback_fake` and
      `test_frame_clock` too. All of them run in CI job `rtsan`
      (`ci/rtsan`), clean.
- [x] With M4, the state publisher is paced on a fixed timer. `StateView`
      makes a bounded number of retries and reports a stale flag. Add a
      starvation regression test, and a `static_assert` for every
      shared-memory atomic type. rt-engineer.
- [ ] Double-buffered state block (layout version bump, ADR first). Today
      a publisher preempted mid-section makes every read stale until it runs
      again (PR #53); with two copies and an index flipped after each
      write, readers take the finished copy and never wait on a stopped
      writer. Then the timing tests can hold every tick to "not stale"
      under load, not only to "stale only while the writer was stopped".
      rt-engineer with ui-engineer.
- [ ] Virtual-card QEMU test: `snd-dummy model=rme9652` (26 ordered AUX
      ports) through the real ALSA → PipeWire → JACK path, with the engine
      actually recording. The count is per node. driver-engineer with
      distro-engineer.
- [x] With M3, `drivers/fake` gains two injections from the measurements:
      ports named without `AUX` (`capture_1..N`, what `snd-aloop` gives
      without `audio.position`), and registry ids out of channel order. The
      engine must still connect them in channel order. driver-engineer.
- [ ] Plugin editors under the kiosk compositor. ADR-0010 (accepted) picks
      labwc with the UI on native Wayland, which retires the `xcb` and
      anchor-window variants. Remaining: a real Qt 6 UI and a real LV2/VST3
      X11 editor under ADR-0010's labwc config (placement, override-redirect
      popups, focus back to the UI, Xwayland lazy-start latency). Needed
      before the Phase 4 plugin ADR. researcher.

## ADR-0010 display stack (accepted by the owner 2026-10-13; OS 1, after the Complete DAW)

The M4, M5 and doc items at the end of this section are DAW 1 work and are
not deferred.

- [x] Stage 1, shipped boot unchanged (#208): package block (`libpam-systemd labwc
      xwayland qt6-wayland` + Qt runtime), `/usr/share/sonora/labwc/`,
      `/etc/pam.d/sonora-ui`, `sonora-compositor`, `sonora-wait-for-display`,
      compositor/UI/fallback units behind `sonora.gui`. distro-engineer.
- [x] Stage 1, UI side (#208): `app_id` `sonora-ui`, no fullscreen request, a
      first-frame log line, a documented "unfit display" exit code. ui-engineer.
- [ ] Stage 1 UI, later: `sd_notify` watchdog through `common/platform`. ui-engineer.
- [ ] Stage 2, after M7: `sonora-session.service` becomes
      `sonora-engine.service` + `sonora-tui.service` (tty2); compositor
      enabled by default; smoke test kills labwc and the UI mid-take and
      asserts the engine PID and a growing take file. distro-engineer.
- [x] (#306) The rc.xml mouse contexts and the compositor chords against labwc 0.8.3, headless in a container
      (`tools/test-labwc-kiosk.sh`); it found and fixed a `Frame` binding that ate every left click.
  - [x] (#314) Ctrl+Alt+Fn under `srvrkeys:none` (nested `sonora-compositor`), and the title-bar drag and close
        button on an X11 editor window under labwc 0.8.3 (`tools/test-labwc-input.sh`, `tools/labwc-vinput.c`).
- [ ] Stage 1 QEMU checks (the list above): not run yet. distro-engineer.
- [ ] (#306 review) `tools/test-labwc-kiosk.sh`: pin the base image by digest or snapshot date. (#314 review)
      `test-labwc-input.sh` fails when `origin()` returns -1 -1; `labwc-vinput.c` checks the xkb NULLs and
      `wl_display_roundtrip < 0`, rejects a negative wait; `timeout-minutes: 5` on the "labwc input" CI step.
      ADR-0010: the claim that Qt's own dialogs keep server-side decorations is unchecked (labwc 0.8.3 gives a
      native xdg-shell window no title bar unless it asks through xdg-decoration).
- [x] `sonora-display-fallback` ran `chvt 2`, which reaches no terminal UI until stage 2
      adds `sonora-tui.service` on tty2. (#241) The fallback now starts
      `sonora-session.service` on tty1 (flag file `/run/sonora-display-failed`).
  - [x] (#285) #241 review: `-` on the fallback's `systemctl stop`; ADR-0010 and `iso/README.md` describe the hand-back.
  - [ ] A QEMU boot with `sonora.gui sonora.expect_fallback` and a `sonora-ui` that exits 3
        (`tools/test-boot-qemu.sh`), then asserts `sonora-session.service` is active on tty1. The systemd
        half is in CI (#285) and the smoketest branch is ready, but nothing has run it. distro-engineer.
- [x] (#217) `sonora-smoketest` checks `BUILD_ID` and the `sonora.gui` path.
- [x] (#217) `tools/build-iso.sh` stages `sonora-ui` when `SONORA_WITH_UI=1`.
- [x] Qt runtime packages are not in the image package list yet (stage 2). (#241) The
      block (`qt6-wayland libqt6quick6 qml6-module-qtquick`) is derived from what
      `ui/qt` uses and checked by an offscreen run on bare trixie.
- [x] #217 review: `tools/build-iso.sh` sent `build-ui.sh` output to /dev/null so a
      failure was silent. (#241) Engine and UI builds now log to `iso/build-*.log`.
- [ ] #217 review: the smoketest's `sonora-ui.service` "skipped" check passes if
      the unit is missing; the `sonora.gui` branch does not assert `sonora-ui` active.
      distro-engineer.
- [x] (#217) `main.cpp` comments about tty2 and the terminal UI now say it holds only from
      stage 2, and the over-long line is shortened.
- [ ] Bare metal: GPU reset/hang under the compositor vs the audio callback;
      nouveau on NVIDIA; llvmpipe vs GPU xruns (ADR-0006 items 2 and 3).
      researcher.
- [x] M4: fix the key map comment "Matches what engine/src/main.cpp handles
      today" in `keymaps/default.json` **and** in the copy of that profile
      embedded in `ui/keymap/src/keymap.cpp`, in the same commit, once
      commands are handled in `engine/control`. ui-engineer.
- [x] M4 before M5: remove the illegal edges `engine/app` → `ui/keymap`,
      `ui/tui` and `test_keymap` → `engine/control`, `ui/tui`. M5's check
      would flag them (ADR-0007, "lessons from M1", item 1). rt-engineer
      with ui-engineer.
- [ ] M5: add the §7 ctest labels, one per top-level module directory.
- [ ] With or right after the M1 merge, update docs that name pre-M1 paths
      (`engine/src`, `engine/include`, `engine/tests`):
      `brain/specs/plugin-latency-compensation.md`,
      `brain/research/multichannel-usb-interfaces.md`,
      `brain/research/adr-0007-measurements.md`,
      `brain/research/protools-logic-key-bindings.md`, and the agent
      charters in M6. (`keymaps/README.md` is already done on the M1 branch.) ADRs
      and postmortems keep the paths they were written with.

## ADR-0008 portability

None of these may delay a Phase 1 or Phase 2 item (owner, 2026-10-12).
Order and owners are in ADR-0008 §5.

- [ ] P1, after M2 merges and before M5: `engine/core/src/session.cpp` to
      `std::filesystem`, using only the non-throwing overloads. Add a test:
      a session path that is a file makes `start_recording` refuse.
      rt-engineer.
- [ ] P2, with P1: `test_takes` to `std::filesystem`. Move the full-disk
      case of `test_wav_writer` to `common/audiofile/tests/posix/`,
      registered `if(UNIX)`. rt-engineer.
- [ ] P3, after M2: an `engine/app/include/sonora/process_setup.h` seam,
      covering `lock_memory()`, `install_quit_handlers()` and
      `default_session_root()`, with the implementations under
      `engine/app/src/posix/`. rt-engineer.
- [x] P4, inside M4: `test_keymap` loses termios (those checks move to a
      `ui/tui` test). It removes directories with `std::filesystem`.
      ui-engineer.
- [ ] P5, before or right after `feature/qt-shell` merges:
      `ui/qt/src/measure.cpp` uses `std::chrono` and `std::clock`.
      Per-thread CPU goes through a new `common/platform`
      `thread_cpu_times()`, with posix and unsupported implementations.
      ui-engineer and rt-engineer.
- [x] P6, with M5 (#211): `SONORA_PLATFORM` (linux, neutral, and windows, which
      fails at configure for now) and `SONORA_BACKENDS`. Compiler flags go
      under generator expressions. distro-engineer.
- [ ] P6 remainder: add the neutral-module include allowlist, a platform-macro
      check and an OS-path check to M5's script. distro-engineer.
- [ ] P7, right after M5 and before M6: a required `portable` CI job on
      `windows-latest` with MSVC, building `SONORA_PLATFORM=neutral` and
      running `ctest`. Record the first 10 run durations in `brain/research/`.
      distro-engineer.
- [ ] P7 stays open until the portable job is green and required and its
      first 10 run durations are recorded. Widen its ctest filter to
      `dsp_|native_|json|measure_` (`test_dsp_transformer` is in the Build step since
      #222; the filter waits for the job to be proven).
- [x] P8, inside M6: put the ADR-0008 §1 table into OPERATIONS.md and the
      charters, and propose the rule for CLAUDE.md (#843, ADR-0246).
- [ ] P8 follow-up: adopt the CLAUDE.md portability line proposed in
      ADR-0246. The CLAUDE.md edit is the owner's.
- [x] P9, inside M7: socket and shared memory behind `common/platform`
      (`ControlChannel`, `SharedRegion`). No socket or mapping code in
      `engine/control` or `ui/client`. rt-engineer and ui-engineer.
- [x] P10, once `ui/qt` is on main: Qt in the `portable` job, from a cached
      install. distro-engineer (#784, #823).
- [ ] Only when the owner opens a Windows ADR: read the ASIO SDK licence
      from Steinberg's current distribution (it is reported as dual
      proprietary/GPLv3 since 2025-10-15, and that is unverified), and
      record it in `brain/research/` with the GPL-3.0-or-later analysis.
      researcher.

## DAW 1 detail (formerly Phase 2)

- [x] Playback path: read from disk into a ring, mix, feed the output ports.
      Ported onto the M4/M7 control server (ADR-0009 update, 2026-10-13):
      one document, the server's; closed takes replicated as AddSource and
      RecordTake.
- [ ] Plan builds off the control thread. Measured at 18 tracks x 2000
      regions: build_plan() 77 ms p50, 96 ms max (measure_playback, Docker
      on the dev laptop), against the ADR's 10 ms trigger. Every command
      queued behind an edit, transport.stop included, waits that long. Move
      the builder to a worker owned by engine/control, as ADR-0009 §4
      allows, before sessions that size are edited. rt-engineer.
      Left out of the PDC PR (ADR-0012 checklist 3) to keep it reviewable:
      `show()` reports a refused plan synchronously today, and the worker
      changes that contract. The worker takes the PlaybackController's
      PlanContinuity and ChainResolver with it (control-thread state, read
      only by the builder); each build starts from a copy of the playing
      plan's continuity.
- [ ] The stop reply waits on the closed take's plan rebuild:
      `follow_transport()` runs before `reply()` in
      `EngineControlServer::handle()`, so Space's Ok comes after every
      closed WAV header is read, 2xN operations are applied and the plan
      is rebuilt (77-96 ms at 18x2000). Audio is unaffected; the
      acknowledgement is late. Reply first, or fold it into the builder
      worker above. From the PR #41 review (L1). rt-engineer.
- [ ] Prove FrameClock's late-xrun deferral on real servers: under pw-jack
      and jackd2, record `gettid()` in `xrun_cb` and `process_cb`, force
      50 xruns (SIGSTOP the engine for over a period) and check
      `clock_discontinuities()` stays 0. The deferral covers an xrun that
      lands by the next period; one later still would be counted twice.
      From the PR #41 RT audit. rt-engineer.
      Note (`ci/rtsan-jack`, 2026-10-14): on PipeWire 1.4's dummy driver
      in a container, SIGSTOP of the engine for 0.2 s mid-take gave
      xruns=0; jackd2 gave 2 for the same on an upstream client.
- [x] A take on N tracks is one undo step: `add_closed_take()` applies the
      take as one `Compound` labelled "Record" (ADR-0009 update 2026-10-14,
      item 8). A track whose file does not read costs that track, with its
      own notice; a model refusal still puts the audio in the pool and is
      shown as a failed take. PR #75.
- [ ] The end of a fader gesture written into the document as `SetMix`.
      Today a `ParameterChange` moves the Track atomic only, so the session
      file and every replica keep the old gain, and the next mix-changing
      update (another track's `SetMix`, a load) snaps the fader back.
      ui-engineer with rt-engineer.
- [x] `transport.locate` with the frame in `argument` (a click on the ruler)
      (done in #123).
- [x] State block layout 5 (#213): "Locating...", the monitor bus peaks and
      the playback miss count. Contract PRs of their own (ADR-0009 update,
      item 4, "Not in this port").
- [x] (#220) Bus meters back in sonora-ui (Qt, in the Mix window and the Transport
      bar, with screenshots in the PR), from the layout 5 bus peaks.
- [ ] Bus meters in sonora-tui, from the layout 5 bus peaks. ui-engineer with
      rt-engineer.
- [x] Input monitoring with latency compensation measured by a loopback test
      (ADR-0019, `t1-input-monitor`): `LatencyProbe` in the callback, takes
      captured L later on the playhead and labelled P0 − L, drivers/fake's
      loopback cable in `test_latency_probe`.
- [x] Its follow-ups (ADR-0019 update of 2026-10-26, `t1-latency-wire`,
      protocol 22): latency.measure, latency.cancel and latency.set on the
      wire with a standing Latency event; L kept per capture device, rate
      and period in `$XDG_CONFIG_HOME/sonora/latency.conf`; at start
      --input-latency, then --measure-latency, then the kept figure, then
      the backend's reported round trip (JACK port latencies); the Qt
      Latency window under Setup with refusals held in it.
- [x] t1 latency: reset LatencyProbe::pings_heard_ in start() (the audio
      thread is idle then) so a second measurement does not announce the
      last run's "3 of 3 pings" before "0 of 3" (#152 N1)
- [x] t1 latency: refuse transport.record (and toggle_record, punch) while
      a latency measurement runs, so no take starts with the probe
      overwriting an output; FakeEngine and conformance match (#152 N2)
- [x] t1 latency: re-read AudioBackend::reported_latency() on the control
      thread while the source is None, so the backend fallback is not lost
      to connection order at start (#152 N3)
- [x] t1 latency: fix the Options::latency_file comment; an
      --input-latency run still keeps a later latency.set or measurement
      (#152 N4)
- [x] t1 control test flake: `late_greeting()` in test_control could see
      no Latency event (test_control.cpp:1983, once locally and once under
      TSan in CI): the standing events wait behind the new client's
      Snapshot, which another thread encodes, so one round trip did not
      prove them sent. It now waits for the catalog and makes a second
      round trip.
- [ ] t1 latency: skip follow_reported_latency() once audio_->fatal(), so the control thread stops querying JACK ports after the server is gone (#153 review)
- [x] t1 heap counter: every glibc allocator override in playback_test.h is
      noexcept, so a TU that includes <malloc.h> (or <random> on x86-64-v3,
      via <mm_malloc.h>) after it still builds; test_heap_counter builds
      that order and checks each allocator is counted (#154)
- [ ] t1 engine arithmetic: decide whether sonora_core builds with
      -ffp-contract=off like sonora_dsp (ADR-0011 §2.3). Today the mix is
      deterministic run to run, but its bits depend on -march: Ubuntu
      26.04's amd64v3 GCC defaults to x86-64-v3 and fuses a + b * c into
      FMAs that a baseline x86-64 or another arch build does not (#154)
- [ ] t1 heap counter: test_heap_counter asserts exact operator new/delete counts, not just !heap_untouched() (#154 review)
- [ ] Transport locate without dropping a block.
- [x] Flake explained: the loopback PLAYBACK check's swapped blocks were a
      period PipeWire's dummy driver skipped without an xrun, which the
      self-linked input reads as two blocks swapped; the engine's output was
      continuous. The skip is now a clock step, and only then may a block
      null a period early or late. Postmortem
      2026-10-13-loopback-swap-skipped-period.
- [ ] Locate latency as ADR-0009 §4.4 asks: p99 and max per session in
      diagnostics ("Locating…" on screen past 100 ms is done, #220).
      `PlaybackController` keeps only the last and the max today. rt-engineer
      with ui-engineer.
- [ ] Show `PlanReport::over_half_pool` when a plan is built (ADR-0009 §4.3:
      a plan whose peak demand exceeds half the pool is flagged before it
      plays), and the "edit not yet audible: playback cache full" counter
      from `DiskReader::cache_full()`. The builder computes both; nothing
      shows them yet. ui-engineer.
- [x] A short ramp when a track's monitor source changes (input to playback
      and back, Auto at record start and stop). Every change of source now
      ramps over `PlaybackConfig::monitor_ramp_frames` (64) from the frame it
      takes effect (PR #81, ctest `punch_points`). Not
      ramped yet: Off to playback while rolling, which is a mute-like step
      from silence.
- [ ] Timeline data model: regions over sources, with an undo stack.
- [ ] Session file format spec, then the reader and writer. Specs written
      (`brain/specs/session-format.md`, `brain/specs/timeline-model.md`,
      ADR-0009 accepted 2026-10-13); reader and writer not started.
- [ ] `common/json`: strict JSON with integer-exact numbers, line and key
      path in errors, size and depth caps (ADR-0009 §5). `common/model`
      uses it; `ui/keymap` moves onto it in its own PR. rt-engineer, with
      ui-engineer review.
- [ ] Bug: `ui/keymap`'s JSON parser reads numbers with `std::strtod`
      (`ui/keymap/src/keymap.cpp`, `number()`), which honours the C locale.
      Under `de_DE` the decimal separator is `,`, so `0.5` parses as `0`.
      Fix with `std::from_chars`; regression test that sets a comma locale
      first. ui-engineer.
- [x] Close a take while rolling with **in-band boundary records**
      (`brain/specs/timeline-model.md`, "Closing a take while rolling"):
      audio thread → SPSC ring → disk thread splits at exactly the frame;
      the capture ring is never reset; the next take's files opened ahead;
      the disk thread reports "take closed, length" before `RecordTake`.
      Capture start/stop and the auto-monitor switch are sample-accurate
      inside a block, with a ramp at A and B. This **replaces the take-epoch
      handshake** in "Known gaps": with no ring reset there is no race. The
      race's regression test is still written first. rt-engineer, audited
      by rt-safety-auditor.
      Landed on `feature/record-while-rolling` (2026-10-14), except the
      sample-accurate parts: windows open and close on block boundaries, and
      the auto-monitor switch has no ramp yet. Both go with the punch points
      below.
- [ ] Punch points inside a block: capture opens and closes at a frame the
      control thread sets ahead (Pro Tools' punch range, Logic's autopunch),
      sample-accurate, the monitor switched there with a ramp; files opened
      when the punch is armed. Then a `transport.punch` command in the
      `contracts/api` catalogue for punching in and out on the fly
      (`Session::start_recording()` while rolling, `Session::punch_out()`),
      and its vendor bindings in `keymaps/`. rt-engineer, contract owner for
      the catalogue.
      Engine/core half landed (PR #81):
      `Session::start_punch(take, PunchRange)` opens the files when the punch
      is armed; the audio thread opens and closes each capture window at
      `capture_from`/`capture_to` inside a block (offsets 0, 1, nframes - 1
      tested) and closes the file in band with the transport still Recording;
      an armed Auto track crossfades playback to input centred on A and back
      on B with the punch's length and shape (ctest `punch_points`).
      Remaining: (a) the caller. Nothing calls `start_punch` yet; engine/control
      computes `[A - H, B + H)` from the session's punch range and
      `punch_crossfade`. (b) Placement: `add_closed_take` places a closed take
      at its TimeReference for its whole length, so a punch take would cover
      its handles; it must place `[A, B)` with the handles as source offset
      and the two crossfades (timeline-model.md, "Punch in" step 3), on top
      of #75's compounds. (c) `transport.punch` in the catalogue, under
      ui-engineer review (ADR-0007 §6). (d) The `failed_files_` item below.
      (a) and (b) landed in PR #91; (c) and (d) on `feature/transport-punch`:
      failures are kept per take and said for the newest take only, so take
      K's is said when its close is collected and no longer as K + 1's
      (test_playback_control test_failure_does_not_follow_into_the_next_take).
      Before it lands (PR #60, review 4): `Session::failed_files_` lasts
      until `stop()`, so after take K fails, `take_failure()` stays
      non-empty through a clean take K + 1 started while rolling.
      `engine_control_server.cpp` (the `TakeFailed` block in the transport
      follower) would then post "take K + 1 failed" naming K's file, and the
      health flag would never clear, though ADR-0007 says the next clean take
      clears both. Key the failures by take, or clear them when a take's
      close is collected. Unreachable today: `transport.record` during a
      take does nothing.
- [ ] Periodic `fdatasync` of every open take file from the disk thread,
      through `common/platform`, with the loss window stated in the UI and
      in `brain/specs/session-format.md` ("Crash recovery"). Measure its cost
      on a stick at 18 tracks first; it must not cause an overrun.
      rt-engineer.
- [ ] Disk reader thread and source chunk pool with per-plan chunk-slot
      arrays; plans and locates published only once their window is
      resident; one pending plan at most; exhaustion never evicts the
      playing plan (ADR-0009 §4). Comes with the ThreadSanitizer stress test
      of the retirement protocol (§4.1). rt-engineer, gated by
      rt-safety-auditor.
- [ ] Playback to `AudioBlock::outputs` through the monitor bus. The
      exit-criterion ctest needs `drivers/fake` with captured outputs
      (`FakeBackend::read_output()`, from M3). rt-engineer.
- [ ] Measure, before the reader is written: mixed record+playback
      throughput and worst-case read latency on a physical stick's
      persistence partition (18 in, 18 out, 8 k and 16 k frame chunks,
      coalesced reads). researcher; ADR-0009 Unverified 1.
- [ ] Measure before M8, no hardware needed: pool demand of a 2,000-region
      comp at the placeholder chunk size (ADR-0009 Unverified 6); undo
      memory for single and bulk edits on 18 × 2,000 regions against the
      64 MiB budget (Unverified 3). rt-engineer. The hardware ones are under
      "Blocked on hardware".
- [ ] Measure: `rename` plus directory `fsync` durability through the
      persistence overlay, 200 killed QEMU saves. researcher; ADR-0009
      Unverified 2.

## Known gaps, not yet scheduled

- [ ] Four screenshots went stale in earlier PRs and need their own refresh PR (ui-engineer; open each
  and list them): `docs/images/sonora-ui-edit-clipboard.png`, `sonora-ui-edit-fill.png`,
  `sonora-ui-edit-multitrack.png` and `sonora-ui-transport.png`. Also the old
  `sonora-ui-refusal.png` / `sonora-ui-refusal-reconnect.png` pair still shows protocol 32/31.
- RT-path data race, documented in `engine/core/src/session.cpp` above the
  ring reset in `start_recording()`: an audio callback that loaded Recording
  for the previous take and was descheduled across `stop()` and the next
  record command can write to the ring while it is being reset, putting the
  old take's samples at the head of the new file. Needs an RT stall of about
  100 ms to hit. Fix with a take-epoch handshake with the callback; write the
  regression test first. rt-engineer, audited by rt-safety-auditor.
  **Superseded by ADR-0009:** the fix is now the in-band boundary records
  in Phase 2 ("Close a take while rolling"), which remove the ring reset.
  **Fixed on `feature/record-while-rolling`:** the ring is never reset, and
  `test_take_boundaries` reproduces the race on the old code (an insert
  runner's `begin()` stalls a callback after it has loaded the take).

- RF64 for files over 4 GB. The 32-bit RIFF size field overflows at about
  8 hours of 24-bit mono at 48 kHz. See `brain/specs/bwf-broadcast-wave.md`.
  Until then `WavWriter` stops at the limit instead of wrapping: the file
  ends at the last whole frame that fits, and the take is reported failed
  ("take reached the 4 GB WAV limit") when it stops.
- Session origin. Every session's first take has TimeReference 0, because
  the playhead starts at 0. Ardour 8 treats 0 as "no timestamp" and imports
  it at the edit point (`gtk2_ardour/editor_audio_import.cc:989`, tag 8.12).
  A non-zero session start would avoid that, but it is a timeline decision
  (ADR), not a writer fix. `brain/research/bwf-interop.md`, finding 2.
- A `stop()` whose wait for the callback in flight times out (1 s, a hung
  backend) still returns true. The block that callback records late shows
  only on stderr and in `Session::dropped_samples()`, which the UI does not
  surface (PR #60, review 5). Acceptable for a hung backend, but the
  operator should see it: a Notice, or the health flag.
- (#321) Measured, both kept: the 10 ms poll and unbuffered `stdio` (`brain/research/disk-write-path.md`).
  Open: run `measure_disk_write <session folder> 18 60 512` on the appliance, on a USB stick and on the SSD
  (ADR-0009 Unverified 8).
- No RT priority is requested for the audio thread yet; PipeWire sets it for
  its own client thread, which is enough until we own threads.
- `KeyMap::terminal_chords()` assumes xterm's modifier encoding. On the Linux
  console (tty1, where the appliance runs) Alt+Fn and Alt+Left/Right switch
  virtual terminals, Shift+PgUp/PgDn scroll the console, and Ctrl/Shift+arrow
  send no modifier parameter at all, so those chords never reach the engine
  but are counted as sendable by `ensure_essentials()` and listed in the
  footer. No shipped essential depends on one today; a profile that put its
  only arm, record, stop or quit key there would pass the check and not work.
  Fix by deriving the device set from the console's keymap (`dumpkeys`), or
  by a tty1-specific table.

## ADR-0011 native plugin suite (proposed 2026-10-13)

Stages N0–N7 are ADR-0011 §6. Nothing here goes into `engine/` except the
meters (N1), which the rt-engineer writes. Owner rulings that gate items are
ADR-0011 "For the owner".

- [x] N0: `common/dsp` skeleton (neutral, `arch/generic` + `arch/x86_64`
      for flush-to-zero), `plugins/native/sdk` (`Processor`, parameter table,
      descriptor and preset codecs on `common/json`) (#34). dsp-engineer.
- [ ] N0 skeleton remainder: the new edges in M5's check. dsp-engineer.
- [x] N0: `sonora-dsp-measure` harness and golden-file infrastructure:
      response, THD, step timing, aliasing, latency equals reported,
      denormal, non-finite, zipper; RTSan job runs it (#34). dsp-engineer.
- [x] N0: BS.1770 loudness and true-peak in `common/dsp`, checked against
      EBU Tech 3341/3342 cases (#34). dsp-engineer.
- [x] N0: EQ, gate, compressor, limiter, delay, chorus as `Processor`s (#34, #40, #43),
      meeting their `quality.json`. CPU figures on the owner's laptop
      recorded in `brain/research/` (ADR-0011 Unverified 4). dsp-engineer.
- [ ] Still missing after N0 (PR #34 review, 2026-10-13): ~~the RTSan job
      that runs the harness and the golden tests~~ (done in `ci/rtsan`:
      native_* and dsp_* run under RTSan in CI job `rtsan`), and the MSVC `portable` job that runs the
      golden tests under MSVC (ADR-0011 §3.4, ADR-0008 P7 above). Until
      both exist, "RTSan-clean" and "passes under MSVC" are claims nobody
      has checked for `common/dsp` and `plugins/native`. distro-engineer
      with dsp-engineer.
- [x] Research, before N1 (#209, `brain/research/plugin-licences-onnx.md`): licences of DPF (pinned commit), the VST3 SDK
      (MIT since 3.8, reported), ONNX Runtime; ONNX Runtime on trixie and
      its installed size (ADR-0011 Unverified 1, 3). researcher; feeds
      `brain/research/native-plugin-suite.md`.
- [ ] Licence follow-ups from `brain/research/plugin-licences-onnx.md` (#209):
      an LGPL scan of ONNX Runtime's ThirdPartyNotices, its install size with
      its dependencies, MSVC and arm64 builds, where third-party notices ship,
      and EBU Tech 3341/3342 test-signal redistribution (the N0 BS.1770 item).
- [ ] N1, after `feature/plugin-host-lv2` merges: `plugins/native/format`
      on DPF, LV2 and VST3; `lv2lint` and Steinberg `validator` in CI; the
      DPF-VST3 checkpoint on the EQ (Unverified 2). dsp-engineer,
      plugin-engineer reviews.
- [x] N1 follow-up (PR #40 review, code L2): render through a bundle the
      paths the host fixture never reaches. Done in `feature/dsp-n1-io`:
      a parameter moved on the ring mid-render (`automation-48000`, every
      processor, both formats, bit-exact), VST3's one-block-late delivery
      at a nonzero offset (`native_format_late_vst3_*`), and the EQ's mode
      and the limiter's look-ahead set at load through a host that
      re-activates (`reconfigure-48000`, host `--reactivate`).
- [ ] N1, with M9: re-activating a plugin while it runs, for a
      latency-changing value moved during playback, then re-planning PDC.
      Needs the HostControl channel: the host pauses its processing
      thread, re-activates on its main thread (`Processor::reactivate`
      exists), publishes the new latency. Only the load-time case
      (`--reactivate`) is tested now. plugin-engineer + rt-engineer.
- [x] (#224) N1, with M9: how the engine routes a key to a plugin's side-chain.
      ADR-0012 amendment of 2026-11-01: the key is the region's last input planes,
      layout version stays 1; `InsertChainRef::key_channels`, and `process_chain`
      takes the key planes as their own argument. plugin-engineer + rt-engineer.
- [ ] N1 side-chain key follow-ups from #224 (bump the session format): the model
      field for the key source (an aux bus's sum before its return fader, a second input
      edge of the InsertChain node so PDC aligns it; a key depending on the keyed
      track's own output is refused as a loop), the key edge in `plan_builder`, and the
      supervisor spawning a chain with `key_channels` set from it. Until then
      `engine/core`'s chain runner builds unkeyed refs, so a keyed slot is a counted
      shape fault (silence). plugin-engineer + rt-engineer.
- [x] (#249) N1 follow-up (PR #40 RT audit, low): DPF's `lv2_set_options` calls
      `setBufferSize(..., true)`, which deactivates and re-activates, and so
      re-prepares and allocates, on whatever thread the host calls
      `options:set` from. Check the LV2 options interface's threading class
      and what Ardour, Carla and our host do. If a host can call it beside
      `run()`, defer the change to the next `activate()`. dsp-engineer.
      Done: `options` is instantiation-class, Ardour and Carla call it off the audio thread, ours
      never; kept immediate (deferring would move the allocation into `run()` on a lazy
      activate); held by `native_format_options_lv2_*`.
  - [x] (#312) #249 review: add a state-dependent input (a decaying tail) to the options sub-check so
        dropping `reset()` on the same-configuration path fails; the alloc counter sees
        `operator new` only.
  - [x] (#312) #249: a VST3 counterpart: `setupProcessing` with a new rate or block size between two
        `process()` calls on an active component, held to a fresh instance.
  - [ ] (#312 review) Load flakes seen in a loaded full-suite run: `plugin_host_vst3_gain_mono`/`_gain_futex`/
        `_latency` ("blocks dropped"), `plugin_client_host_control_unsolicited`, `plugin_client_host_crash`; re-run on
        an idle main, then widen the bars or make them load-aware as #281 did.
- [ ] N1, with M9: plugin-parameter target on `ParameterChange` and the
      read-only telemetry region in `contracts/plugin`. plugin-engineer +
      rt-engineer + ui-engineer.
- [x] (#257) N1: descriptor-driven Qt editor panels in `sonora-ui`: `Knob.qml`, toggle and choices row from the catalog's `api::PluginParam`, no per-plugin QML. ui-engineer.
  - [ ] Plugin knob lane awareness: a knob under a Read/Touch/Latch/Trim lane lies now that #250 plays lanes: show the lane value at the playhead, mark the knob automated, hold a notice on a move (ADR-0027 §2). ui-engineer.
  - [ ] `Knob.qml`: keyboard control and `Accessible` roles; `param_origin()`/`param_position()` return NaN for an infinite min or max (#257 review).
  - [ ] Meters in the generic editor wait for the telemetry region (the line above).
- [x] (#315, #332, #346) N1: engine track and master meters on `common/dsp` (peak, loudness,
      true-peak), gated by rt-safety-auditor. rt-engineer.
  - [ ] N1 meters follow-ups, unverified at the 2026-11-04 audit: peak hold, K-system scale and RTSan coverage of the meter path.
- [x] N2 slice 1, `feature/dsp-n2`: the FDN reverb end to end.
      `common/dsp` `fdn.h` (16 lines, Hadamard, three-band T60 per line
      after Jot and Chaigne, lossless freeze), `plugins/native/reverb`
      against its `quality.json` (T30 per octave band, ISO 3382-1, within
      5 % of the set decay; onset on the pre-delay to the sample), LV2 and
      VST3 bundles, stereo and mono, through N1's format layer.
      Measurements: `brain/research/native-reverb-n2.md`. dsp-engineer.
- [x] N2 slice 2, `feature/dsp-n2-tube`: ngspice in the plugins image and
      the SPICE reference harness (`measure/spice.h`: netlists generated
      from the model's own values, committed, re-run by `spice_triode_*`);
      the triode stage in `common/dsp` (`triode.h`: Dempwolf and Koren laws,
      grid current, interelectrode capacitances, MNA/DK Newton solve); the
      tube drive processor on it (2x/4x/8x, LV2 and VST3, stereo and mono).
      Measurements: `brain/research/native-tube-n2.md`. dsp-engineer.
- [x] N2 slice 3 (#214): transformer (core saturation and hysteresis, LF first)
      as an output stage of the tube drive, with the supply sag an output
      stage draws (slice 2 has one preamp stage, which draws too little
      for sag to matter). dsp-engineer.
- [x] (#219) N2 slice 3 follow-up: `OutputStage::tick` clamps |u| before u^4; cheaper
      solve (one exp, warm-started Newton).
- [ ] N2 slice 3 follow-ups from #219: (a) class B is not met with the stage on at eco
      (about 106 us calibrated against 60 us), standard or high; needs a tabulated core
      at the base rate (`brain/research/native-tube-n2.md`); until then the stage-on
      path ships only beside an eco mode that meets the class (ADR-0011 §3.5). (b) The research note and the
      comment in `tick` get the old failure wrong: x = 1e100 or 1e300 collapsed vs to 0
      (u^4 overflowed), NaN came only above about 7.2e305. (c) The extremes test does not
      assert the output stays near the rail during the huge input. (d) The note says eco
      at stage 0 % still meets class B, but that run's kernel gate failed (1.79 > 1.76):
      rerun and record. dsp-engineer.
      Update (#258): (b), (c), (d) done and the stage runs once per step at the base rate; class B with the stage on is still
      NOT met (1.81 kernels hot against 1.76). The gate stays.
  - [ ] Transformer stage-on eco CPU gate (#258 review): #288 shortened the core step's dependency chain
        (0.57-0.69 of the time per block) but kept the gate. Record the stage-on worst case from a nightly
        on the EPYC runner, then hold eco stage-on to the class bar plus that figure and lift the gate in
        `cpu_qualities`; if the EPYC figure is over 1.76 the next cut is algebraic (Estrin form of the
        Hermite polynomial and the psi update; changes bits at ~1e-16, needs a deliberate golden note). dsp-engineer.
  - [ ] (#288 review N1) tube: add a golden at transformer 100 %, sag 100 % (eco and standard) so the
        output stage's own output, including #288's one-step rail lag, is pinned; today every golden runs
        with the stage bypassed. dsp-engineer.
  - [x] (#260) `test_dsp_transformer_generic` and the shared `f64x2.h`.
- [ ] N2 tube follow-ups (slice 2): (a) CPU: eco (2x) meets class B at
      44-48 us p99.9 per q128 stereo block on programme and full-drive
      worst cases (Docker Desktop, i7-11800H); standard (4x) is 72-110 us
      and high (8x) 137-155 us, over it, beside eco as ADR-0011 §3.5
      allows. Next candidates, measured on the reference machine first:
      the DK method's precomputed solution table over the two port
      voltages (Yeh 2010) against accuracy to ngspice, and fewer passes on
      regime changes (`brain/research/native-tube-n2.md`). (e) Before the
      first arm64 build: flush-to-zero in `common/dsp/src/arch/aarch64/`
      (FPCR.FZ); the generic arch does not flush, and the oversampler's
      and delays' histories reach subnormals after ~16 s of silence.
      (b) The triode laws against published 12AX7 plate
      curves or the owner's tubes (slice 2 checks the solver against SPICE
      on the same laws, not the laws against a tube). (c) The bias
      (cathode resistor) and a second stage as parameters, each with its
      SPICE cases. (d) Golden files under Clang and MSVC once those jobs
      exist. dsp-engineer.
- [x] N2 slice 4: tape (Jiles-Atherton hysteresis, head bump, gap loss,
      NAB and IEC record and playback EQ, wow and flutter) (#227). The bundles are
      `EXPERIMENTAL` (built and tested, installed only with
      `-DSONORA_INSTALL_EXPERIMENTAL=ON`) until the CPU class is held. dsp-engineer.
  - [x] (#256) Tape CPU class B (60 us p99.9) held in eco: Langevin table and a differential-algebraic
        integrator, one substep per sample in eco, `tape_run_pair`; EXPERIMENTAL lifted. Standard and high are
        reported, not held (ADR-0011 §3.5).
  - [x] (#261) Tape follow-ups from #256: c clamp, aarch64 FPCR.FZ denormals, golden against the 512-substep reference.
  - [ ] Tape follow-ups (#256 review): `SONORA_RT` on `TapeHysteresis::sync()`/`reset()`; record the standard/high CPU
        bars measured on the hot case (the eco hot case has about 10 % to spare; a quiet reference-machine run is still to record).
  - [ ] Tape follow-ups (#261 review): `cpu.p999_kernels` (1.66 x 1.15 = 1.91) is looser than the calibrated class bar (1.84), so it
        never trips: re-measure unloaded and fix the value or the note; add tape to the nightly calibrated gate if it should be held.
        `test_reversibility_limit` should assert near the measured 1.5e-4 Ms remanence (bar about 5e-4). Run `test_dsp_dynamics` and
        `test_dsp_tape` on real aarch64 hardware.
  - [ ] Move the tape pair file onto the shared `f64x2.h` (#260), and document the V interface or add a `static_assert` concept check.
  - [ ] Tape aliasing above 8 kHz is a real defect (19 kHz tone, drive 12 dB: eco -4 to
        -11 dBc, standard -23 to -37, high -52 to -62 at 44.1/48 kHz): reduce it and
        extend the aliasing bar to 19 kHz.
  - [x] (#286) `thd.nominal_pct` for tape re-measured: a measured band at drive 0 and 12 dB, held in every quality.
    - [ ] (#286 review) Write the regeneration command for the THD bands (`sonora-dsp-measure --processor tape`
          with `SONORA_DSP_QUICK=1` and the JSON rows) into `brain/research/native-tape-n2.md` "THD bars".
    - [ ] (#286) `thd.h2_below_h3_db` stays at -20 dB against a measured -102.7 dB (H2 is at the numerical
          floor, -146 dBc); tighten to about -90 dB or drop it.
    - [ ] (#286 review) Add the 44.1 and 96 kHz points to the THD band check, or say in the quality.json
          note that the bands are 48 kHz only.
  - [ ] Tape goldens under Clang and MSVC (the substep count is discontinuous);
        rt-safety-auditor run; RTSan.
  - [ ] The quick `native_tape` run took about 103 s on a loaded host (target 60 s):
        re-time it in CI; if over 60 s, a cheaper denormal check. dsp-engineer.
- [x] N2 slice 5, `feature/dsp-n2-noise-hum-recovered` (PR #141): modelled noise and hum in
      `common/dsp` (`noise.h`: seeded xoshiro256** and near-Gaussian noise,
      a hum oscillator bank; `supply.h`: a bridge rectifier, reservoir and
      RC filter integrated to steady state; `triode.h`: the stage's
      thermal and shot noise and its supply transfer, small-signal), each
      held to ngspice on the same circuit (`measure/spice_noise.h`, ctest
      `spice_noise_0..4`), wired into the tube drive as `noise`, `hum`
      (0-100 %, 100 % the modelled level, 0 % digitally silent) and
      `mains` (50/60 Hz). Off by default until the owner rules on item 7.
      Measurements: `brain/research/native-noise-hum-n2.md`. dsp-engineer.
- [ ] N2 slice 5 follow-ups: (a) flicker (1/f) noise of the triode, from
      measurements of the owner's tubes or a citable published figure (no
      12AX7 figure found that we could cite; Blencowe's measurements are
      the lead). (b) Heater hum at the mains fundamental (heater-cathode
      leakage and capacitance): needs a measured or published coupling
      figure. (c) Each instance's contribution in dBFS in its editor
      (ADR-0011 §3.3, "do not stack silently"): needs the N1 telemetry
      region (with M9); the suite reports the figures today. (d) Wire noise
      and hum into the transformer (slice 3) and tape (slice 4) processors
      when they exist; tape hiss from the tape's own published noise
      spectrum. (e) Owner item 7, the default: flip `noise` and `hum`'s
      default to 100 % if the owner rules "on". dsp-engineer.
- [x] N2 slice 6a, `feature/dsp-n2-dynamics`: the optical levelling
      amplifier. `common/dsp` `opto.h` (the published attenuator and side
      chain, the EL brightness law, CdS photoconductor kinetics with two
      trap levels), its SPICE reference (`measure/spice_opto.h`, ctest
      `spice_opto_0..5`), "Sonora Opto" (eco 1x zero latency, standard 4x,
      high 8x; LV2 and VST3, stereo and mono, key input). Measurements:
      `brain/research/native-opto-n2.md`. dsp-engineer.
- [ ] N2 slice 6b, `feature/dsp-n2-fet` (PR #74), landed; open on (e) of
      the follow-ups below (eco's CPU): the FET peak limiter ("Sonora
      FET") from the reissue manual's published circuit (Figs. 3 and 5):
      the JFET as the divider's bottom leg with the LN gate, the feedback
      side chain, ratio and bias strings, rectifier, attack (R54 || C27,
      R55) and release (R56, R57) networks, C9, the stereo link joining the
      C22 nodes; [SH] with the National 2N5457 model; a joint per-sample
      Newton solve of the drain and the rectifier (`common/dsp` `fet.h`).
      SPICE reference through `measure/spice_fet.h` (ngspice's own NJF and
      diode), `plugins/native/fet` with LV2 and VST3, stereo and mono, with
      the key input. Measurements: `brain/research/native-fet-n2.md`.
      dsp-engineer.
- [ ] N2 FET follow-ups (slice 6b): (a) The all-button mode: under our
      reading of Fig. 5's switch it gives about 3.6:1 from a threshold
      12 dB below 4:1's, where the manual says "between 12:1 and 20:1".
      Trace the switch's contacts on the original service schematic or a
      unit, and model what it shows. (b) The release's slow stage: C9
      (0.22 uF behind R6 + R7) holds half the gate's excursion for about a
      second, so from 11 dB at the fastest release the reduction takes
      0.36 s to halve. Confirm C9's value and the R6 arm's DC return on
      the service schematic or a unit before anything changes. (c) The
      ratios come out 10-24 % under the labels with the National 2N5457
      model; measure the bias string's voltages and the side chain's gain
      on a unit, and the FET in it. (d) The class-A output stage and its
      transformer, the input transformer and the preamplifier's own
      colour, after the transformer slice (3). (e) CPU, before the FET
      enters the default insert list: margin under class A. The first
      round (the libm calls out of the solve, bit-exact) took eco from
      20.5 to 19.66 us p99.9 per q128 stereo block on the golden
      configuration (quiet host at the reference kernel's speed,
      i7-11800H; 16.6 us on the hot programme): inside class A by 1.7 %,
      which is not margin. Measured and not kept, with figures in
      `brain/research/native-fet-n2.md` (CPU): an error-based stop, starts
      from the linear network, a chord second iteration, the two channels
      in SSE2 lanes (same bits, 6-14 % slower), an inline table-driven
      exp, looser stop tolerances. The p99.9 is blocks of two iterations
      around slow zero crossings. Next candidates: the rectifier solved in
      its current rather than its junction voltage; a predictor across
      the zero crossings. Then add the FET's eco to the nightly gate and
      record `cpu.p999_kernels`; standard (80 us) and high (147 us) ship
      over the class only beside an eco that meets it (§3.5).
      (f) Eco under-reads high-frequency peaks (up to 2.5 dB at fs/4) and
      aliases heavily at the fastest settings (-34 dBc at 48 kHz): an
      inter-sample peak estimate for eco's rectifier, if a low-latency eco
      is wanted. (g) The slowest attack is a third of the manual's 800 us
      on the suite's step: settle how the manual measured it. (h) The
      Aveiro thesis and Gerat, Eichas and Zolzer (AES 143) for
      validation figures, not reached here. (i) A component-level
      netlist of Figs. 3 and 5 for the SPICE reference (the transistors
      of the preamplifier and side chain, the bias string, the switch,
      the gate network with C3 and C6): today ngspice runs the same
      reduced circuit as the model, with the gate, side chain, bias taps
      and rest point as behavioural sources, so it checks the solver and
      the device laws, not that reduction. dsp-engineer.
- [ ] N2 opto follow-ups (slice 6a): (a) CPU: standard (4x) is 42-47 us
      p99.9 per q128 stereo block over class A (20 us), beside eco at
      9 us that meets it; candidates, measured on the reference machine
      first: the two channels in SIMD lanes (as the triode pair), a
      tabulated EL law (1e-4 relative is enough, under 0.001 dB), the
      side chain at half the audio path's rate. (b) The SignalTrain LA-2A
      recordings (Zenodo 3824876, CC BY 4.0, 20.7 GB): the gain-reduction
      envelope at the dataset's settings against the model, and the
      cell's constants refitted if it disagrees; the researcher confirms
      the terms cover the refit first. (c) The original amplifier (12AX7
      voltage amplifier, 12BH7 cathode follower, transformers) on slice
      2's triode, with its SPICE cases, as an option (about class B).
      (d) Unverified readings to settle on hardware: the limit/compress
      switch (R7 shorted in compress), and the side chain not loading the
      tap. (e) Record `cpu.p999_kernels` for the opto's eco from two
      nightly runs, so the calibrated gate also holds its regression.
      dsp-engineer.
- [ ] Nightly CPU gate (PR #55 follow-up): an inconclusive calibrated run
      (exit 3) is a warning and passes the night, so a runner that drifts
      every night would hide a regression indefinitely. Retry the
      calibrated step once on exit 3, and fail the workflow after N
      consecutive inconclusive nights (the count kept as a workflow
      artifact or cache entry), N set from the inconclusive rate the
      nightly has seen. dsp-engineer.
- [x] (#281) Timing-ratio bars are reported, not held, under a sanitizer (the `native_fet` flake).
  - [ ] (#281 review) Re-align the continuation lines of the converted `check_time_le` calls in the fet and opto
        `suite.cpp` and `measure/checks.cpp`.
- [x] Wall-clock bars under the sanitizers (found on the opto PR, not
      caused by it; done in #73: Suite::check_time_le, SONORA_SANITIZED): the tube suite's `hot_input` holds every quality's
      worst block to the 2.67 ms period (`check_le`, 2667 us) in every
      build, ASan/UBSan included, and with or without SONORA_DSP_QUICK.
      It passes on the GitHub runners (CI `sanitizers`, nightly `asan`),
      but an ASan/UBSan ctest at -j16 on the owner's laptop (Docker
      Desktop, i7-11800H, 2026-10-14) failed high (8x) at 4.5-4.9 ms per
      block. The opto suite has the same check (worst 0.1 ms in Release;
      it passed in that ASan run). A sanitizer slows code by an unknown
      factor, so the bar means nothing there: hold it in the uninstrumented
      builds only and report the figure under a sanitizer (a CMake define
      from the sanitizer flags, not a platform `#ifdef`). The bound on the
      output, the point of the regression test, stays held everywhere.
      dsp-engineer.
- [ ] N2 slice 7: the mix bus processor (console-bus colour, bus
      compressor) on slices 2 to 6. dsp-engineer.
- [x] N2 slice 8: the tuner's DSP (YIN-family detection, PSOLA or phase
      vocoder shifting, key and scale as parameters), evaluated on VocalSet
      and vocadito (CC BY 4.0). dsp-engineer. Done: DSP in #383, #592, #734; follow-through in #993, #998; the listening run is the owner's (#1003).
- [ ] N2 reverb follow-ups (slice 1 review): slow modulation of the line
      lengths against metallic ringing at long decays, measured as a
      spectral-flatness or modal-ringing figure first; an early-reflection
      stage; decay calibration and listening against the Arni and Motus
      room responses (CC BY 4.0); the 63 Hz band, reported but not held to
      the bar below a bandwidth-time product of 100, held by averaging more
      responses or a longer render; the shortest decays' residue (decay
      0.2 s, high x0.1: a -224 dB second-order shelf whose pole near DC
      leaves a tail 80 dB down falling at about 60 dB/s,
      `brain/research/native-reverb-n2.md`), by capping the per-line shelf
      depth or a higher-order absorption design. dsp-engineer.
- [ ] Before the first capture session: class-E cost of NAM-class
      architectures plus a 200 ms cabinet IR at q128 (Unverified 9).
      dsp-engineer.
- [ ] N3: `common/dsp/neural` kernels, `.nam` reader, partitioned
      convolution, amp and cab processors; equivalence test against the NAM
      MIT reference implementation; first captures and IRs of owned or
      rented hardware with capture cards. dsp-engineer; hardware is the
      owner's (item 6).
  - [x] (#307) Slice 1: zero-latency partitioned convolution in `common/dsp` (`convolver.h`, -145.5 dB vs direct).
  - [x] (#318) Slice 1: WaveNet kernel in `common/dsp/neural`, `.nam` reader, equivalence with the NAM reference
        (max 1.7e-7 against 1e-5); network half of `ampcab-budget`.
  - [ ] (#318) LSTM kernel and its `.nam` reading; AVX2 product with run-time selection and a cheaper tanh held to
        2.5e-7 (needed for "standard" to fit class E; #324 was closed); re-run `ampcab-budget` and the reference bench
        on a quiet machine with the 200 ms IR; amp processor (load-time class-E check, resampling from the capture
        rate with its latency, loudness normalisation).
  - [ ] (#307 review) `ConvolutionKernel::set()` refuses taps above a bound (|h| > 1e30), so a finite but huge IR
        cannot overflow the tail spectra to Inf and make the output NaN (add to test_refusals).
  - [ ] (#318 review) `read_nam_file` reads the whole file into an `ostringstream` and copies it before the 64 MiB
        cap; `version` is required but never checked; warm-up cap 2^30 refuses 64-channel gated WaveNets.
  - [ ] (#331 review, open PR) cab: `resample()` runs over the whole input before the 1 s cut (cut first, tabulate the
        Kaiser window, `cab.cpp:285, 442`); dead `l1` loop and `g_unit_impulse` in `tests/suite.cpp`, `build-cab/` in
        `.gitignore`, `quality.json` says "about 55 %" for 53 %.
  - [x] (#319) native_fet's 667 us period bar held on the reference machine's scale (`Suite::check_period_le`);
        the bar's unit was wrong, not the processor.
  - [ ] (#319) Record high's hot-square worst block on a quiet reference machine; consider moving the tube's and
        opto's period bars (2667 us) to `check_period_le`. (#319 review) Cap the `check_period_le` slowdown
        (min(slowdown, 4), INCONCLUSIVE past it); a loaded-host `hot_input` regression guard, because a 3x regression
        passes at slowdown 2.6.
- [ ] N4: mastering console as one processor; `sonora-analyze` with a
      rule-based mastering-suggestion pass. dsp-engineer.
- [ ] Research, before N5: a source-separation model whose weights we may
      ship (Unverified 10); accuracy of reverb/delay estimation from a
      reference (Unverified 11). researcher.
- [ ] N5: mix assistant plan machinery (plans as `common/model`
      operations, diff preview, one compound undo); first feature
      tempo-synced reverb and delay with reference estimation and the
      excess check; then gain staging, buses, parallel chains, mix bus.
      dsp-engineer with ui-engineer.
- [ ] N6: ONNX Runtime in `sonora-analyze`, model cards and manifest; key
      detection, timbre matching, artist-tone matching, tuner following the
      session key. dsp-engineer; researcher clears each card.
- [ ] N7, only after the owner's rulings (item 8): `sonora-assistant`, the
      optional Claude layer over analysis features and session state, never
      audio; graceful fallback to native suggestions. ui-engineer.
- [ ] M-1c follow-up: a fader ride during an unanswered Open may change the
      gain of the track at that index in A. Non-blocking; ui-engineer.

## Harness follow-ups (chore 2026-11-14)

- [ ] harness: build-slot.sh reap() and supervisor lock_remove delete a slot by path after a slow liveness probe; re-read the owner file (pid/start token) immediately before removal, or rename-then-verify, so a reaper never deletes a slot claimed since its probe
- [ ] harness: RealSys.container_kill returns success and kill_entry returns False when the container could not be confirmed stopped, so the slot is kept while docker is unresponsive
- [ ] harness: build-wait.sh exit codes collide with the build's own (70/75/2); print a machine-readable state line or map the build's rc out of the reserved range
- [ ] harness: build-job state "lost" checks the lock for a holder/waiter from the job's cwd before telling the caller to start again
- [ ] harness: build-job.sh start takes a mkdir lock around the one-job-per-checkout check
- [ ] harness: test that a build-job runner survives its starting shell's process-tree kill (and document the no-breakaway outcome)
- [ ] harness: status.py tasks_total still counts closed slices (from #706)
- [ ] harness: lock_probe.entry_alive treats a recycled winpid as a live holder (pid_alive only); with no container the slot stays until build-slot.sh's MSYS reaper drops it — use is_holder there too (supervisor_checks.py:105)
- [ ] harness: supervisor_sys._created_nt sets no restype/argtypes on OpenProcess/GetProcessTimes/CloseHandle; declare HANDLE types so a 64-bit handle cannot be truncated
- [ ] harness: _created_linux uses btime+starttime, which can drift from wall time after suspend or a WSL2 clock resync; compare against a start read on the same clock, or also check the cmdline
- [ ] harness: remainder._parked_roots parks a root forever on any blocked wake with a hardware cause (a stall-resolver wake included), with no expiry and no check that software slices remain; key parking on the remainder-plan wake only and list what is left (#726 follow-up)
- [ ] harness: a re-plan's _retire closes a slice blocked with cause hardware, so the parked hardware run drops out of tracking; keep cause=hardware slices in replan.KEEP or record them (#726 follow-up)
- [ ] harness: console_session._ended_ok reads an 8 KB tail, so a final result line longer than 8 KB loses its "type" key and the clean exit counts as dead; find the last result line instead (#726 follow-up)
- [ ] harness: blockinfo.kept_open keeps any blocked task with an owner set, including the legacy false asks (docker, coordinator, third bounce); use waits_on_owner or the hardware cause (#726 follow-up)
- [ ] harness: a third-bounced slice whose re-plan wake blocks (max_attempts) or whose pending re-plan is invalid (replan_invalid) is never retried when no sibling stalls; route it to the owner or re-queue the re-plan (#726 review)
- [ ] harness: stall_resolver.resolve skips a feature with replan_pending (meta replan_pending:fid) so no resolver is queued while a re-plan waits to apply (#726 review)
- [ ] harness.selfupdate.restore-scope: selfupdate_runtime.restore() writes back only files git removed or that match HEAD's tracked copy, not ones another writer changed during the move (paused.json pause reverted; event lines appended mid-move lost) (follow-up #767)
- [ ] harness.selfupdate.restore-atomic: selfupdate_runtime reuses store.write_json_atomic (Windows PermissionError retry) and _move_to calls store.mark_dirty() unconditionally after a move (follow-up #767)
- [ ] harness.store.empty-refusal-expiry: refuse_start keeps refusing past 24 h while a .bak with content exists, unless an explicit reset marker is given; alert deduplicated per backup (follow-up #767)
- [ ] harness.selfupdate.runtime-strip-event: a self-update that only strips runtime files logs self_update_runtime_stripped, not the "touched more than plans" ALERT (follow-up #767)
- [ ] harness.gitguard.nested-shell: gitguard/commitguard parse bash -c / sh -c / eval arguments (follow-up #767)
- [ ] harness.untrack-harness-plans: git rm --cached the 4 .harness/plan/*.plan.json files main still tracks (follow-up #767)
- [ ] ui: ChannelStrip.qml master-pair block sits between the implicit-mute comment and implicitlyMuted; move it above the comment (follow-up #792)
- [ ] ui: implicit_solo() runs per QML binding read (SessionModel::implicitSolos and SendModel::refresh); compute once per snapshot and cache (follow-up #792)
- [ ] ui: QML test for the Master 'Out' button pair cycle (nextMasterPair) (follow-up #792)
- [ ] ltc: replace the ltc_tap test's `good + 2 >= 200*1024/1920` slack with the decoder's measured start-up frame loss (follow-up #788)
- [ ] interchange.audio.export: refuse an Ogg Vorbis bitrate/rate libvorbis cannot encode in bounce_check (trial vorbis_encode_init), not in Sink::finish after the render (bounce.h allows 6..512 for ogg) (follow-up #789)
- [ ] docs: ARCHITECTURE.md Bounce Mix section names Opus/Ogg Vorbis files and the bitrate word (ADR-0182 amendment 2026-11-14) (follow-up #789)
- [ ] refactor: split engine/control/src/bounce.cpp (570 lines) - move Sink into its own file (follow-up #789)
- [ ] harness: micro-build prints "rtsan skipped (nothing built)" while the plan says rtsan=1 (#769 merge commit 160a224b, job 20261114-200012-720177); RTSan must build its targets or fail, never skip silently
- [ ] ui.editing.commands: paste_bring_in.cpp must not append "; nothing was pasted" to disk_copier's error (already included); assert the notice text in test_paste_wiring (follow-up #794)
- [ ] ui.editing.commands: run the paste copy (disk_copier) on a worker with a cancel flag and progress; BringInFn is synchronous today and freezes the UI on large files (follow-up #794)
- [ ] ADR-0142: rewrite the Unverified bullets to match the 2026-11-14 wiring line (worker still open) (follow-up #794)
- [ ] test_paste_wiring: unique temp dir plus RAII cleanup; cover empty destination folder and a failing copy (follow-up #794)
- [ ] harness: wt_holder.why_kept treats a timed-out/failed fetch as TIMED_OUT (wait) instead of reading stale origin refs and blocking as "unpushed commits" (follow-up #795)
- [ ] harness: alert when a hardware-parked remainder has no open-parts marker in its note, so un-marked software work is not parked forever (follow-up #795)
- [ ] harness: one-off backfill of merged_at/closed_at for features merged before #795 (follow-up #795)
- [ ] harness: wt_holder.run_git starts git with start_new_session=True on POSIX so a timeout kills the whole git tree (follow-up #795)
- [ ] harness: a branch held by the main checkout goes to the coordinator, not cause infra, so no agent acts on the "switch that checkout" note (follow-up #795)
- [ ] ui_session_import: end-to-end test on the fake engine (DiskImportPlanner on a temp source session, apply, single undo restores, refused while recording), driven by finishNow and bounded event processing, no sleeps (follow-up #805)
- [ ] ImportSessionPanel: visible styled folder field with placeholder and a folder picker (follow-up #805)
- [ ] ControllerImportApplier: surface the submit() refusal text, and chunk or refuse cleanly a plan over kMaxCompoundMembers (follow-up #805)
- [ ] harness: hold_check.landed requires every non-merged slice of a closed feature to carry a landed note (all, not any), so a partly-landed dependency keeps its dependents held and alerts (review of #804)
- [ ] harness: reset the [triage:infra n] mark when a task changes state, so infra retries spent while building do not shorten the integrator's and fixer's budget (review of #804)
- [ ] harness: pr_sync.sync_tasks sets state_since when it moves a stray task to pr_open/ci_fix (or goes through store.advance), so #803's fixer FIFO order holds (review of #803)
- [ ] ui.session_import: move the synthetic_peaks comment back above the SessionModel constructor in session_model.h (follow-up #805)
- [ ] harness tests: unittest discover from tools/harness/tests errors in test_broker/test_daemon_alias (cannot import tools) and test_build_job_killed (only inside the full suite); make the suite pass when discovered from tests/ (from #804 report)
- [ ] harness: a run whose task is closed by the coordinator/console keeps running (interchange.audio.export.rest.contract-r526 ran >1 h after its task closed, holding a seat); the daemon kills or ends runs of closed tasks (2026-11-14)
- [ ] harness: an engineer/tester whose sub-branch was cut from an old main lacks current tools (build-slot --detach, build-wait.sh); the launcher merges origin/main into the sub-branch (or rebases tools/) before the run starts (ampcab.artist_tone.tests 2026-11-15)
- [ ] plugins.host.editors follow-up: integration test of PluginEditors over PluginHosting with the real sonora-plugin-host (open/raise/close, swap closes windows, crash -> Closed with reason, LV2 -> Failed) (#813)
- [ ] split engine/control/src/plugin_hosting.cpp (1858 lines): move Chain/Member to a private header and the editor section to plugin_hosting_editors.cpp (#813)
- [ ] fold tools/module-deps.d/editor_service.allow into tools/module-deps.allow (#813)
- [ ] harness: tools/pre-pr.sh runs tools/contracts-lock.sh so a stale CONTRACTS.lock is caught before push (missed on #813)
- [ ] harness: tools/pre-pr.sh flags 'ADR-NNNN is also added by open PR #N' when #N is the PR being checked (self-reference false positive, seen on #814)
- [ ] plugins.host.editors follow-up: a PluginHosting test where a host deaf to OpenEditor is faulted and the editor's Closed reason carries "no answer to OpenEditor" (not a hand-fed host_gone string) (#813)
- [ ] plugins.host.editors follow-up: measure OpenEditor reply time on heavy VST3 editors; if any exceed kReplyTimeoutMs, the host answers EditorOpened before the window finishes building instead of the chain being killed (#813)
- [ ] flake: plugin_rescan_presets fails at cleanup 'cannot remove: Directory not empty' in a shared build tree (seen on #813 micro build); unique temp dir per run
- [ ] ui.mixer.io.followup: test a non-zero aux peak reaches the aux Meter (RecordingAdapter take_aux_peak override or FakeEngine bus data) and that frame() chains reach InsertModel slot state for aux/Master (#817)
- [ ] ui.mixer.io.followup: aux meter for a bus the engine has not published yet shows NO DATA, not a zero bar (#817)
- [ ] ui.mixer.io.followup: tooltip explains why a keyable plugin on an aux/Master insert has no key chooser (#817)
- [ ] engine: test of the AuxFader fence path (late worker writing the aux meter across a plan swap) in test_session_parallel (#817 audit)
- [ ] engine: bus and Master chain PDC shortfall reported per strip (compensate sets track_shortfall only for track edges) (#817 audit)
- [ ] engine: PluginHosting::strips() returns a reference to a mutable cache; return by value or make nested calls safe (#817 audit)
Harness follow-ups from the review of PR #725 (2026-11-13), for the coordinator's next chore PR:
- [ ] plugins.host.oop: a server_touch_counts scenario in test_plugin_hosting (real host, Fault{EventsDropped}/Fault{ParamUnmapped}) asserting touches_lost/touches_unmapped in the client's state block (#822 follow-up)
- [ ] plugins.host.oop: reuse one TrackPluginCounts buffer in EngineControlServer instead of a vector per turn (#822 follow-up)
- [ ] plugins.host.oop: show touches_lost / touches_unmapped in the UI (insert slot / track strip) (#822 follow-up)
- [ ] ADR-0149: dated amendment 2026-11-15 (architect): a new session starts at the default Nudge preference (#819), not GRID; NudgeController is the single holder of the nudge value (#816)
- [ ] ADR-0245 Consequences: state the merge-order rule (if it lands before ADR-0244, ADR-0244 renumbers to session 29 / window 24) (#824 follow-up)
- [ ] flake: native_fet denormals CPU-timing ratio 1.40 vs bar 1.2 on the windows-latest runner (run 43697885449), passed on rerun with no change; make the measurement load-independent (fix-flaky-test), do not raise the bar
- [ ] docs: insert_chain_runner.h end() comment and ADR-0012 §7.2 step 3 say the tick follows the last InsertChain node; now it runs once after the whole mix (#817)
- [ ] engine tests: second bus chain on one bus refused; aux meter reset; opening an editor on a bus/Master insert at control/UI level (#817 follow-up)
- [ ] engine: varispeed piecing may call InsertChainRunner::run() more than once per node per callback (begin() not gated on vs_on_, session.cpp:1326); prove with a counting-runner test (max_block 256, nframes 200, ratio 1.5) and fix (pre-existing)
- [ ] model: locate_strip_slot switch needs a default for future StripKind values (#817)
- [ ] session_files: kept_file_key folds case on Windows (or save() re-keys from the folder scan / fs::equivalent), so a session opened as "mix.sonora" over "Mix.sonora" does not lose its new MIDI sequence to clean(); regression in test_kept_file_key (#823 follow-up, Windows data-loss)
- [ ] ci: build and run session_kept_file_key in the Windows Portable job so its _WIN32 separator cases actually run (#823 follow-up)
- [ ] ui: session_path_problem measures the saver's longest path (Session File Backups/<name>.<stamp>-NNNNNN.sonora.tmp, root + 2*name + 57), or embed longPathAware in tools/windows-utf8.manifest, so accepted names can autosave and keep backups on Windows (#823 follow-up)
- [ ] ui.workflow.preferences follow-up: an engine-app test that starts with an unusable stored record_folder and asserts the session is in the sessions folder and a Notice event says so (#827)
- [ ] record folder: refuse a record folder whose parent is an unmounted static mount point (same st_dev as its parent's parent / not in the mount list), so takes never land under a mount point while the drive is unplugged (#827 follow-up)
- [ ] Preferences record folder: when overridden by --sessions/--dir, say "until the engine starts without --sessions" (not "choose it again"); model the override in FakeEngineSettings (#827 follow-up)
- [ ] Open panel: show the parent folder for sessions whose name appears in both the sessions and the record folder (#827 follow-up)
- [ ] engine start: a record folder equal to the sessions folder is reported as in use, not kSettingsPendingRecordFolder (#827 follow-up)
- [ ] ui.record.punch_loop: surface a refused transport.punch_selection (loop record on) sent before Record, and do not send the record when the punch was refused (#835)
- [ ] ui.record.punch_loop: decide and test whether a punch range set by Record-over-selection is cleared when the take ends (#835)
- [ ] ui.record.punch_loop: test that a bar-button record click and record_ready then play behave like the key path for selection-as-punch (#835)

## Follow-ups (chore 2026-11-15 evening)

- [x] native.ai_analysis.key_vst3: the VST3 build of the Sonora Tuner follows the session key (param ids, normalised values) (#845; done in #993)
- [x] native.ai_analysis.key_seed: seed a newly inserted tuner from the session key (#845; done in #998)
- [ ] native.ai_analysis.key_suggest: run `sonora-analyze key` on the selection and offer it in the Session Key dialog (#845)
- [ ] ui: show the session key beside tempo/meter in the counter or transport (#845)
- [ ] session.key sends whole SessionSettings: stale-snapshot overwrite, as tempo.edit does; send only the key (#845 review)
- [ ] audio.device: drop to no-device on device loss in place instead of ending the engine (#852)
- [ ] audio.device: re-read the kept round trip after a switch; announce AudioDevices when the list or reason changes; close retired JACK clients (#852 review)
- [ ] audio.device: tests for refused-during-take and double-failure; runtime buffer change (#852 review)
- [ ] ui kiosk: fall back to FakeEngine only on request, not when the engine socket is not live at start (ui/qt/src/main.cpp:501) (#851 review)
- [ ] iso: tools/test-virtualcard-qemu.sh needs sonora.nogui now that the GUI is the default (#851 review)
- [ ] logic.stem_split: split Main.qml and main.cpp by domain; a region-level context menu for "Split into stems" (#847)
- [ ] time.pitch: key binding and command id for the Note Pitch panel (touches contracts/api); read_mono chunking (#858 review)
- [ ] interchange: essence_lookup test for extra_dir ordering; copy_essence when from == to (#857 review)

## Follow-ups (chore 2026-11-16)

Done on 2026-11-15/16 (from the PR bodies):

- [x] ui.track_input_selector: pick a track's input on the Edit header and the Mix strip (#865)
- [x] ui.import_foreign_session: File > Import > Session (.ptx, .aaf, .omf, .mid), native file dialog, compact import sheet, readable failures (#895, #896)
- [x] ptx import: missing audio pauses for Skip/Stop, searched by name and reported (#897); overlapping clips get a crossfade (#898)
- [x] ptx import: stereo tracks fold into one 2-channel track, Pro Tools clip names (#904)
- [x] ptx import: drop libptformat crossfade-misread clips by family ownership, listed in the report (#908, #909)
- [x] aaf import: full mix (fader, pan, mute, solo, automation, clip gain lines, curves, stereo) and missing-media scan (#905)
- [x] aaf import: source length from the copied file so clips draw waveforms (#910); Pro Tools stereo tracks fold into one 2-channel track (#911)
- [x] engine.rate.switch: open a session at its own sample rate (ADR-0270, protocol 92), on a stock PipeWire (#899, #900)
- [x] engine.track_capacity follow-ups (RT audit #903): loop change and locate never wait on 128 tracks, idle tracks cost ~nothing (#907)
- [x] ui: notifications as toasts, bell + popover, condition chip; no full-width bars (#917)
- [x] test(core): automatic delay compensation as a null test over every routing, ADR-0012 section 7.3 (#918)
- [x] ui: Mix window scrolling, Fades dialog (Ctrl+F), Smart Tool crossfade drag (#913, #906)

Open, from today's reviews:

- [ ] session Hello carries the document track count explicitly (#903/#907 review)
- [ ] a stale idle meter after a track goes idle (#903/#907 review)
- [ ] gain ramp when a track returns from idle (#903/#907 review)
- [ ] conformance test: exact input count (#903/#907 review)
- [ ] test rig for the add-track-past-capacity refusal (#903/#907 review)
- [ ] audio.device: a manual all-disconnected is overridden by housekeeping (#912 review)
- [ ] audio.device: playback_device is never set; wire the #887 chooser (#912 review)
- [ ] audio.device: a notice for the HDMI fallback (#912 review)
- [ ] ui: per-track applied compensation shown in the UI (needs a state_block amendment to its owner) (#918)
- [ ] engine: low-latency input monitoring, ADR-0012 section 1.5 (#918)
- [ ] native saturator/tape/tube: "off" aliasing (#919 review)
- [ ] native limiter: instant sample-peak only (#919 review)
- [ ] ui: create a VCA or folder from Ctrl-picked tracks (#914 review)
- [ ] ui: Move Up/Down moves the whole selection (#914 review)
- [ ] ui: the Groups list open state is saved (#914 review)
- [ ] ptx import: post the libptformat upstream issue (draft in #909); waits on the owner; then update the libptformat pin and the same-start flag stops firing
- [ ] plugins.response-graphs slice A: engine/analysis data for the response graphs (planning/plans/plugins.response-graphs.md, #921, ADR-0272)
- [ ] plugins.response-graphs slice B: wire and state for the graph data (same plan)
- [ ] plugins.response-graphs slice C: the views, from the spec and mockups of #922 (same plan)
- [ ] plugins.response-graphs slice D: native editors show the live graphs, with screenshots (same plan)
- [ ] ui: StemSplitDialog prints null property errors at startup
- [ ] ui_comping: test_comping.cpp:577 is red; find the cause (not "fix" the check)
- [ ] ui_tracks: test_tracks.cpp:293 is red; find the cause (not "fix" the check)
- [ ] ui: a manual "Combine to stereo" command for two mono tracks (the owner may want it)
- [ ] engine.rate.switch: clear a stale clock.force-rate when the engine starts; split engine/app/src/main.cpp and ui/qt/src/session_model.h in their own refactor PR (#899)
- [ ] ui.import_foreign_session: per-file progress for .ptx media copy and a cancel for the worker (the library has no cancel hook) (#895)
- [ ] ptx import: pair `X L` / `X R` names; playlist, volume and pan need AAF (#904)

## Follow-ups (chore 2026-11-17)

Done on 2026-11-16/17 (from the PR bodies):

- [x] contract: bounce source, MP3 words, ADR-0263, protocol 90 (#882)
- [x] ui.bounce_sources_mp3: bounce any source (main, bus, tracks), one file each, MP3 CBR/VBR (#886)
- [x] contracts: direct hardware outputs, RouteToHardware, ADR-0265, protocol 91, format 30 (#884)
- [x] routing.direct_hardware_outputs: tracks and buses route to any device output, engine and UI (#887)
- [x] routing: a track on a mono sub-path of Main's outputs (Out 1 / Out 2) goes through Main (ADR-0265 amendment) (#920)
- [x] ui.compact_toolbar: one 36 px icon toolbar replaces the transport and edit bars (#880)
- [x] ui.usability_pass_1 so far: toolbar text edit modes and one status line (#891), Edit header (#892), dialogs Bounce, New Tracks, Preferences, inserts (#890), Mix strip sections (#931, replaces #893)
- [x] ui: track selection by name, New Group dialog (Ctrl+G), Groups list, group send/submix, track drag reorder (#914)
- [x] ui: track header In and Out, playlist as a menu (#876)
- [x] ui.plugin_picker_filter_groups: insert picker shows plugins that fit the slot, grouped by category (#864)
- [x] time.pitch.rest: pitch.edit command and pitched-region enable (#873)
- [x] mixassist.workflow.rest: bus chains become AddInsert plan steps (#878)
- [x] logic.loop_browser: loop browser with tempo-following preview (#885); Insert Loop stretches to session tempo (#930, #933)
- [x] plugins.response-graphs slice A: contract, ADR-0272 (#924)
- [x] plugins: every native processor's default reports 0 samples of latency (#919)
- [x] stereo fold: any L/R marker in track names, clip edges up to 32 samples apart, AAF and ptx (#916)
- [x] jack: engine outputs connect to the playback device in channel order (#912); startup grace before the stall watch (#929)
- [x] plugins/format: bundle driver --state-param; eq and opto no longer waive the reset check (#926)
- [x] drivers.sync.ltc.rest, engine part: LTC channel tap, sync runner, sync.ltc.set and the Sync window, protocol 79 (#855); the hardware line is below
- [x] interchange.sessions.ptx.rest docs: ADR-0278 and libptformat packaging notes (#932)
- [x] harness: the orchestrator daemon runs natively on Linux (#927); fix main red on Windows folder picker (#928)

Open, from the PR bodies:

- [ ] LTC on a UMC1820: decode/lock on an input, generated LTC read by an external reader, input-to-tick latency measured (ADR-0124 Unverified; drivers.sync.ltc.rest hardware part, #855)
- [ ] ltc: default the Sync window's rate to the session's timecode rate (#855)
- [ ] ltc: persist the LTC settings (Preferences or session) across engine restarts (#855)
- [ ] ltc: compensate the chase for input ring age (#855)
- [ ] routing.direct_hardware_outputs: engine/app passes the backend's port names into `Options::output_names`; SwitchableBackend::report() fills `output_names` on a device change (until then the UI shows "Out N") (#884)
- [ ] ui: Bounce "Import into session" needs a small contract PR (wire field and engine path) (#890)
- [ ] ui: Aux Output reads "Master" (engine label) instead of "Main" (#890)
- [ ] ui: Edit header all-stereo 48-track frame is 19.1 ms, over a 60 Hz budget; add a peak cache or lane cull (#892)
- [ ] ui: test_edit_header stereo scene needs a way to make a stereo track with regions (#892)
- [ ] interchange.sessions.ptx.rest: pin libptformat hash (TODO in ADR-0278), file the upstream issue, GPL licence fit; waits on the owner (#932)
- [ ] interchange/ptx/README says libptformat decodes Pro Tools 5 to 7 era files; the ADR matrix says 5 to 8; align (#932)
- [ ] logic.loop_browser: real-engine stretch end to end, sha256 re-download of loop content, plan file planning/plans/logic.loop_browser.rest.md absent (#930, #933)
- [ ] logic.loop_browser: refusal notice prefixes the text (verbatim substring) (#930)

## Follow-ups (chore 2026-11-18)

Done on 2026-11-17/18 (from the PR bodies; each checked on origin/main):

- [x] ui.editing waveform, selection, modes, smart tool, commands: the five items of `ui.editing.rest-5` are on main: peak files #471, linked selection #705, Shuffle ripple #693, Zoomer/Scrubber #697 #814, edit commands and batch fades on several selected tracks #957 (`refuse_several` and "batch fades are not built" no longer in ui/qt/src)
- [x] contracts: overlapping groups, ADR-0287, protocol 99, session 31 (#958)
- [x] ui.groups.manage: select, hide, show, Show Only, Rename, Edit Group and overlapping groups in Edit and Mix (#964); not included: a per-group colour change (see Open)
- [x] contract: session.consolidate takes several tracks, ADR-0288, protocol 100 (#963); Consolidate on several tracks as one undo step, one flat Compound, at most 256 members (#966)
- [x] edit.combine_stereo: shared stereo_pair rule (#941, protocol 98), Combine to Stereo / Split to Mono in engine, import and UI, ADR-0279 (#943)
- [x] import: stereo-pair fold for ptx and aaf, any L/R marker (#916), ptx (#904), aaf (#911)
- [x] contracts: two or more audio interfaces, DeviceSet, ADR-0289, protocol 101, session 32 (#965); amendment: RT marks, unassigned/lost lists, protocol 102 (#973)
- [x] drivers.multi_interface S2: clock domain, follower ring, sinc resampler, drift servo (#968, hardened #970); S3: one alignment target, device pads and PDC fold (#971); S4: tracks bound to interfaces, DeviceGone per device, arm gated on lock (#972); S5: ALSA device set, follower outputs, ADR-0125 pin, `--backend multi` (#975); S6 ui.multi_interface: Interfaces panel, grouped pickers, notices, strip delay in ms (#974)
- [x] system.install.desktop_deb: .deb and install.sh for Debian/Ubuntu desktops, ADR-0290 (#979; plan #978)

Open, from the PR bodies and reviews (the items stay `doing` until these close):

- [ ] ui.groups.manage: a per-group colour change needs a contract change (an owner-engineer amendment to ADR-0287); the Edit Groups list colours are not the whole job (#964)
- [ ] drivers.multi_interface: `devices.measure_latency` and `interfaces.json` (the contract names them; not built yet) (#975)
- [ ] drivers.multi_interface: a StateView reader for per-interface live state (#975, #974)
- [ ] drivers.multi_interface: the libasound ClockMixer that applies the ADR-0125 pin on real cards (the fake covers it today) (#975)
- [ ] drivers.multi_interface: hardware verification with two UMC1820, by the owner (#975; waits on the owner)
- [ ] system.install.desktop_deb: first nightly run of `desktop-packages.yml` (not confirmed green yet) (#979)
- [ ] system.install.desktop_deb: real Maintainer and homepage in the package control file (#979)
- [ ] system.install.desktop_deb: signing and an apt repository decision (the artefact is unsigned today; waits on the owner) (#979)
- [ ] system.install.desktop_deb: owner QA on a real Debian/Ubuntu desktop (install, launch, remove) (#979; waits on the owner)
- [ ] system.install.desktop_deb: `sonora` launcher `--backend` usage text (review of #979)
- [ ] system.install.desktop_deb: confirm the release job of `desktop-packages.yml` has `contents: write` on the publish job only (the workflow top level is `contents: read`) (review of #979)
- [ ] refactor (own PRs, never mixed with features): split `engine/app/src/main.cpp` (1471 lines), `engine/control/src/engine_control_server.cpp` (3756), `engine/core/src/session.cpp` (3412), `engine/control/src/plan_builder.cpp` (654) and `ui/qt/src/session_model.h` (1188) by domain
- [x] plugins.response-graphs slice D: multiband, saturator, modulation and delay editors show live graphs (#991); tape, tube, transformer and reverb graphs, delay host tempo, saturator tolerance (#1000)
- [ ] plugins.response-graphs slice D2: the amp graph needs a contract first (#1000)

## Follow-ups (chore 2026-11-18 evening)

Merged since the last chore, each checked on origin/main:

- [x] native.ai_analysis.key_vst3 (#993, ADR-0294) and key_seed (#998): the tuner follows and starts at the session key
- [x] plugins.response-graphs slice D (#991, #1000); D2 (amp) is open above
- [x] conformance: wait for the insert's running flag before the first parameter change (#995)
- [x] plugins.host.editors follow-ups: PluginEditors over PluginHosting tests with the real host (#989 items 1-2); plugins.host.oop touch-count scenario through the server (#990); the open parts stay (display run, sandbox deny-list hardware)
- [x] mixassist.reverb_delay.rest: already on main (#994); only the hardware listening run is left
- [x] ui: New Tracks dialog re-land: per-row input chooser, sectioned outputs, inline refusals, keys (#1001)
- [x] plugins.graph.benchmark (partial): hardware script fixed, honest xrun column (#1008); the laptop 18x4 and UMC1820 measurements are owner steps
- [x] native.tuner: nothing implementable left (#1003); the hardware listening run is the owner's
- [x] plan ui.comping.exit_test (#1005): machine scenario over the fake engine; the item stays `doing` until the signed human run

Open, ui.editing.navigation_keys (ADR-0295; contract #1002, key sequences in the router #1006, clip boundaries and recall by number #1007): code is merged but the keys are not bound until slice U3 (PR in flight); not ticked.

- [x] ui.editing.navigation_keys U3: keypad recall and Tab / Ctrl+Tab bound in the protools key map, keymaps README (#1011)
- [ ] ui.editing.navigation_keys: the transients half stays open

Non-blocking, from the PR bodies and reviews:

Plugins and graphs (#1000, #991):

- [ ] tape model runs at standard quality while its default is 'off'
- [ ] tube graph is valid only up to 1 V and is not marked in the UI (dashed or "approximate")
- [ ] delay: float cast of a huge host tempo before the atomic store
- [ ] delay: `host_tempo_` shares a cache line with another member
- [ ] tape/transformer `transfer()`: the Langevin table is rebuilt per point; cache it
- [ ] amp graph needs a contract (see D2)
- [ ] `set_graph_band` is never called by the host: multiband and EQ band curves do not follow the selected band
- [ ] multiband `linear_phase_lowpasses` has a 32 KB stack array
- [ ] ADR-0147/0294: add the comment explaining the DPF offset
- [ ] ADR-0128: a stale sentence about impulse responses
- [ ] VST3 `OpenEditor` timing on heavy plugins (needs hardware)

UI (#1001, #1006, #1007):

- [ ] `InsertPanel.qml` (536 lines) and `NewTracksDialog.qml` (593) need splitting
- [ ] `ChannelStrip.qml:68` warns "Unable to assign [undefined] to double"
- [ ] keymaps/README Interface command list (U3 does it; skip if done)
- [ ] ui.tui.key_sequences: TerminalView resolves with `KeyMap::resolve` and never feeds `SequenceMatcher`
- [ ] an unrecognised key does not cancel an open sequence (`shell_model.cpp` eventFilter)
- [ ] while a sequence is open, expire only non-sequence status text and re-show the pending text
- [ ] cancel an open sequence on window focus loss or a modal
- [ ] `test_shell_pending_sequence` also covers `setMap` and a Sent match
- [ ] `shell_model.cpp` is 943 lines: split it
- [ ] `marker.recall`: an overflowing argument wraps via `static_cast<int>`; check the range and refuse
- [ ] tests for Tab with no track selected and `marker.recall` bad arguments
- [ ] paste of large files is synchronous
- [ ] 'NO DATA' state for the aux meter
- [ ] native.ai_analysis.key_suggest for the session key needs a plan

Tests and tools (#984, #1005):

- [ ] isolate HOME in `tools/failed-take-quit.py` and `crash-recovery-kill.py`: the engine reads the owner's `~/.config/sonora/engine-settings.conf` (the leak #984 fixed in the fake_engine_* tests)
- [ ] ui_comping_exit: hold the `edit.consolidate` no-range refusal via `setTrackRefusal` and turn the FINDING print at `test_comping_exit_scenario.cpp:296` into a CHECK
- [ ] ui_comping_exit: Machine check rows 5.3 and 6.3 overclaim
- [ ] ui_comping_exit: run `--repeat until-fail:3` and the held-notice removal experiment
- [ ] ui_comping_exit: step 9 turns on when `comp.make_main` lands

## Follow-ups (chore 2026-11-18 night)

Merged since the evening chore, each checked on origin/main (main at 5b61ac5cc):

- [x] harness: no more stalls on blocked tasks; hardware and human checks become a simulation plus a line in `planning/FINAL-ACCEPTANCE.md`; ADR release; quiet lock toast (#1014)
- [x] docs: who merges (coordinator through `tools/enqueue-pr.sh`, orchestrator after its gate, agents never) (#1015)
- [x] harness: locks hardening, realpath of lock paths, queue hand-off exit 75, no "running anyway", pid reuse (#1016)
- [x] harness: a locked worktree whose checkout is missing (Windows leftover) no longer blocks a launch (#1017)
- [x] ui.comping.exit_test machine scenario over the fake engine (#1009); the item stays `doing`, see below

New owner rule (2026-11-18): nothing waits for the owner. Hardware and human checks run as a simulation, merge, and the real run is a line in `planning/FINAL-ACCEPTANCE.md`, done at the end. The integration branches (`int-*`, `integ-*`) were all discarded: every PR landed by squash.

Real work still missing, each checked against origin/main (nothing below is on main):

- [ ] ui.comping slice A, Make Main: built on the local branch `ui-comping-make-main` (827736ea3: button on the take lane header, ADR-0049 amendment, `test_comping_make_main.cpp`, 4 files +210); not pushed, no PR. Rebase on main (conflict only in `ui/qt/CMakeLists.txt`) and open the PR
- [ ] ui_comping_exit: step 9 turns on when `comp.make_main` lands (follows the line above)
- [ ] ui.comping slice B: record-path punch (high risk, plan #997)
- [ ] six hardware run sheets are docs only (mixassist.aux_inserts, ampcab.budget, plugins.formats.yabridge, plugins.host.scan_worker.rest, interchange.sessions.ptx.rest2, mixassist.aux_inserts.rest): each becomes a simulated test in the software and one line in FINAL-ACCEPTANCE.md
- [ ] the eight tasks that were blocked on hardware or listening are re-run under the new rule (software side against a simulation, real check in FINAL-ACCEPTANCE.md): ampcab.budget.rest, interchange.sessions.aaf_import.rest3, mixassist.aux_inserts.rest2, plugins.host.oop.rest (sandbox deny-list), plugins.formats.yabridge.rest, plugins.host.scan_worker.rest2, plugins.graph.benchmark.rest3 (laptop 18x4, UMC1820), logic.loop_browser.rest3
- [ ] drivers.sync.ltc.rest (hardware part: decode/lock on a UMC1820 input, generated LTC read by an external reader, input-to-tick latency) and system.usb.windows: the plans were refused over a reserved ADR number, fixed by #1014; relaunch, simulate, list in FINAL-ACCEPTANCE.md
- [ ] devenv.wsl.wsl-hw-checklist was blocked by a permission guard on the symlinked path; relaunch from the real path
- [ ] multi-interface ALSA follow-ups (ADR-0289, the open lines above) and ui.windows_nightly_tests are the next planned items

Harness follow-ups (from the reviews of #1014 to #1017):

- [ ] `tools/test-micro-build-native.sh` must unset `SONORA_HEAVY_HELD` and `SONORA_HEAVY_SLOT_DIR` before it runs, and run in the CI Harness job
- [ ] `tools/micro-build.sh` `queue_detached` writes `files.queued` (line 120) before build-job accepts the job; write it only after it accepts
- [ ] `git fetch: bad object refs/remotes/origin/feat/logic.stem_split.rest` makes launches fail (`launch_failed`); repair the ref and make the launcher survive a bad ref
- [ ] the daemon's stdout log has no rotation
- [ ] owner decisions with a recommended default are taken automatically: `owner_infer.py` only routes asks to `waits_on_owner`; make it pick the default and record it
- [ ] the remainder-parking code (`tools/harness/remainder.py`) is nearly unused since #1014: remove it, in a refactor PR of its own
- [ ] BUG: the daemon's `plan` tick step raises `TypeError: '<' not supported between instances of 'str' and 'NoneType'` (events.jsonl `step_error`, about every 20 minutes, before and after #1014); find the comparison and fix it with a regression test first

## Follow-ups (chore 2026-11-20)

Merged since the 2026-11-18 night chore, each checked with `gh pr view` (state MERGED). Ticked only where the whole item is on main; a contract is ticked as a contract, never as the feature.

Done:

- [x] ui.insert_panel_layout: one layout system for the generic Insert panel, ADR-0304 (plan #1057, #1063). The owner's hand scenarios are in `planning/FINAL-ACCEPTANCE.md`
- [x] engine.missing_source_plays_silence: contract ADR-0301 (#1064), UI notice with Locate and Skip (#1071), engine (#1076); plan #1049. Follow-ups of #1071: no key-bound command opens the Missing media dialog (needs a command in `contracts/api/command.h` and both keymaps); Edit > Undo does not undo a Locate (the button does); the notice names the clip count, not the tracks
- [x] ui.pan_and_hscroll: middle-button pan in Mix and Edit, Edit horizontal scroll bar (#1058; plan #1044)
- [x] ui.group_override_modifier: Ctrl+Shift overrides the group on one track, groups drop Record, readable group icons (#1048; plan #1043)
- [x] ui: Delete is Clear in the Pro Tools map; Separate with a region selected explains itself (#1046)
- [x] ui: `--demo` never reaches a live engine; `--demo-on-engine` names a throwaway one (#1052)
- [x] ui: Bounce opens with Normalise on at -12 LUFS, UI default only (#1059)
- [x] ui: F fades the edge a selection crosses when it runs past the region end (#1060)
- [x] research: open models, runtimes and datasets licences for the neural plugins (#1074); offline bounce with inserts, R0 measurement (#1086, slice R0 of engine.offline_bounce_with_inserts)
- [x] design: multiband faceplate spec, slice D1 of ui.multiband_design (#1066); Tone Match window spec, slice D of ai.tone_match_plugin (#1079)
- [x] plans merged: claude.assistant (#1065), ai.tone_match_plugin (#1067), ai.tone_match_drums (#1068), ai.vocal_glue (#1069), ai.mix_balance (#1070), ai.master (#1072), ai.neural_models (#1073), ai.tone_match_neural (#1085), ui.bounce_range (#1051), ui.bounce_result (#1061), engine.offline_bounce_with_inserts (#1062), ui.autosave_restore (#1054), ui.multiband_design (#1047), ui.meter_notation (#1042), ui.insert_panel_layout (#1057)

Contracts merged (the contract slice only; each feature stays open below):

- [x] claude.assistant C1 contract: Mix Assistant wire, ADR-0307, protocol 106 (#1084)
- [x] ai.tone_match_plugin S1 contract: features, proposal, search seams, report, ADR-0309 (#1077)
- [x] ai.mix_balance S1 contract: features, targets, proposal limits, seams, report, ADR-0315 (#1081)
- [x] ai.neural_models S1 contract: model lifecycle, card `training` block, ADR-0321 (#1080)
- [x] ai.tone_match_neural N0 contract: model asset, plugin state, trainer report, ADR-0323/0324 (#1088)
- [x] ui.autosave_restore contract: restore on Load, DiscardAutosave, autosave_keep, ADR-0303, protocol 105 (#1078)

Contract open (PR not merged yet; do not build on it):

- [ ] ai.master S1 contract, ADR-0318 (#1082, open)
- [ ] ai.vocal_glue S1 contract, ADR-0312/0313 (#1083, open)
- [ ] ui.bounce_range S0 contract: preroll word and `mix.bounce.range` capability, ADR-0302 (#1087, open)
- [ ] ui.autosave_restore UI half: open at launch, Revert to saved (#1089, open)

Work still missing, from the merged plans (slice, difficulty/risk, origin PR). PR-B is the engine/analysis half, PR-C the UI half; one PR per feature end to end where the plan allows:

- [ ] claude.assistant (plan #1065; contract #1084): A1 TLS policy and iso libssl (M/high), E1 mix_assist_service (M/high), E2 feature_extract (M/med), D1 design (S/low), U1 assistant_runner (M/med), U3 settings page (S/med), U2 Mix Assistant window (L/med), T1 tests, docs, FINAL-ACCEPTANCE line (M/med)
- [ ] ai.tone_match_plugin (plan #1067; contract #1077): PR-B S2 features (L/med), S3 renderer (M/med), S4 CMA-ES search (M/med), S5 isolation (S/med), S7 tests (M/med), `cmd_tonematch.cpp`; PR-C S6 UI window (L/med) from the spec in #1079
- [ ] ai.tone_match_drums (plan #1068, ADR-0311): S1d contract (M/high); PR-B S2d hits (M/med), S3d families (L/med), S4d profiles (M/med), S5d isolation (M/med), S7d tests (M/med); PR-C Dd design (S/low), S6d UI (M/med). Starts after ai.tone_match_plugin PR-B
- [ ] ai.tone_match_neural (plan #1085; contract #1088): N1a trainer (L/med), N1b base library and datasets manifest (M/med), N1c analyze `--neural` (M/med), N1d tests (M/med); N2a plugin processor, loader, swap, eco (L/high), N2b session asset copy, backup, missing (M/high), N2c RT tests and class E budget (M/med); N3a design amendments (S/low), N3b UI window and editor (L/med)
- [ ] ai.vocal_glue (plan #1069): S1 contract (#1083 open); PR-B S2 seat features (M/med), S3 seat search (M/med), S4 key and harmony (L/med), S5 bed render (S/med), S7 tests (M/med); PR-C D design (S/low), S6 UI (L/med)
- [ ] ai.mix_balance (plan #1070; contract #1081): PR-B S2 features (L/med), S3 search (L/med), S4 targets (S/med), S5 planner (M/med), S7 tests (M/med); PR-C D design (S/low), S6 UI (L/med)
- [ ] ai.master (plan #1072): S1 contract (#1082 open); PR-B S2 diagnosis (M/med), S3 renderer (M/med), S4 search, verify, cost (L/med), S5 planner and CLI (M/med), S7 tests (M/med); PR-C D design (S/low), S6 window (L/med), S8 bounce rule (S/med)
- [ ] ai.neural_models (plan #1073; contract #1080): S2 training pipeline and container (M/med), S2b `neural-render` generator (M/med), S3 train and ship the tube-drive capture, ADR-0322 (M/med), S4 tests and QA (M/med)
- [ ] ui.bounce_range (plan #1051): S0 contract (#1087 open, S/high), S1 split bounce.cpp, RangePlan, preroll (M/high), S2 RANGE UI (M/med), S3 engine tests and QA (M/med)
- [ ] ui.bounce_result (plan #1061, ADR-0306): contract (M/high), B1 split bounce.cpp (M/high), B2 dropout record, collector, policy (L/high), B3 engine tests (M/med), A1 result panel and dropout notice (M/med), A2 `revealPath` and clipboard (S/med), A3 UI tests (M/med). Shares bounce.cpp with ui.bounce_range: one after the other
- [ ] engine.offline_bounce_with_inserts (plan #1062, ADR-0305; R0 done in #1086): S0 contract (M/high), S1 ChainRunner seam refactor (M/high), S2 host render mode (M/high), S3 engine RenderHosting and offline loop (L/high), S4 UI (S/med), S5 tests and QA (M/med). Third user of bounce.cpp
- [ ] ui.autosave_restore (plan #1054, ADR-0303; contract #1078, UI half #1089 open): engine restore, discard and final flush (L/high), autosave rotation (M/high), notification hygiene (S/low), kill and restart integration test (M/med); follow-up: the saved HH:MM indicator. Check what is already on main before launching
- [ ] ui.multiband_design (plan #1047; D1 done in #1066): C1 layout hint, ADR, fake, test (M/med), P1 plugin declares layout and clamp (S/med), U1 Band panel, strip, column, colours (L/med), T1 tests (M/low)
- [ ] ui.meter_notation (plan #1042, ADR-0298): C1 contract (M/high; the plan says protocol 103, but 105 and 106 are taken: the coordinator reserves the next number), U1 MeterScale and MeterItem (M/med), U2 LevelMeter.qml (S/med), U3 strips, aux, master, header migration (L/med), U4 plug-in panel groups and GR look (M/med), T tests (M/med)
- [ ] ui.insert_panel_layout follow-up: a test for drop-down wheel stepping (S/low, from #1063)

## Follow-ups (chore 2026-11-21)

Merged since the 2026-11-20 chore (#1090), 88 commits, each PR body read through `gh pr view`. Ticked only where the whole slice is on main; a contract is ticked as a contract, never as the feature, and a line that still names an open part is split. This section supersedes the "Contract open" and "Work still missing" lines of the previous one where it says otherwise. Progress: `release.windows_installer` added (doing) and `system.install.exit` set doing; the other items are not catalogue ids (the catalogue is coarse), so the BACKLOG carries them.

Done:

- [x] contracts merged: ai.master S1 (#1082, ADR-0318); ai.vocal_glue S1 (#1083, ADR-0312/0313); ui.bounce_range S0 (#1087, ADR-0302, preroll word and `mix.bounce.range`); ui.meter_notation C1 (#1110 protocol 108, engine half #1127); engine.offline_bounce_with_inserts S0 (#1105, ADR-0305, SetRenderMode wire 6); ui.multiband_design C1 (#1097, protocol 107, ADR-0308); ui.bounce_result contract (#1131, ADR-0306, protocol 109); ai.mix_space contract (#1153, ADR-0335); ai.reference_fx_analysis C1 (#1154, ADR-0339); ai.agent_protocol C1 (#1152, ADR-0337/0338, protocol 110) and the full-coverage amendment (#1164, ADR-0341, protocol 111); ai.tone_match_predictor P1 (#1161, ADR-0310); ai.presets_agent C1 (#1143, ADR-0330); ai.tone_match_drums_neural D0 and ai.tone_match_drums PR-A' (#1111, ADR-0325/0326/0327); claude.assistant L1 ClaudeEngine (#1138, ADR-0332)
- [x] ui.autosave_restore: engine half (#1092: restore on Load, Revert to saved, rotation, final autosave, kill and restart test) and UI half (#1089). Open parts are below
- [x] ui.bounce_range: engine (#1109: warm-up, name stamp, `mix.bounce.range`) and RANGE block UI (#1108). Open: QA of the plan section 8 scenarios on a real session
- [x] ui.bounce_result: slice B, real-time bounce reports its dropouts (#1149) and slice A1-A3, result panel, `revealPath`, clipboard, "Finished with dropouts" notice (#1170). Open parts are below
- [x] engine.offline_bounce_with_inserts: S1 ChainRunner seam (#1107) and S2 plug-in host render mode (#1133). S3 (RenderHosting and the offline loop) is next
- [x] ui.meter_notation: contract (#1110), engine half (#1127), UI half U1-U4 (#1146, one notation, mono/L-R labels on every meter)
- [x] ui.multiband_design: P1 plugin declares its bands and orders crossovers a third of an octave apart (#1135); U1 Band panel with named coloured bands and crossover strip (#1158)
- [x] claude.assistant: A1 network half (#1099, TLS-only transport), E1+E2 engine half (#1100), U1-U3 runner, window, Settings page (#1104), D1 design (#1093), L1 contract (#1138), L2 ClaudeCodeCliEngine and POSIX launcher (#1168); security review of the network code (#1119); the micro gate now builds `assistant/` PRs (#1174)
- [x] ai.tone_match_plugin: PR-B S2-S5, S7 baseline search stage, CLI end to end (#1098, ADR-0309) and PR-C S6 Tone Match window (#1096); design specs (#1122)
- [x] ai.tone_match_neural: N2a+N2c plugin with real-time neural model and eco fallback (#1101), N2b assets travel with the session (#1106), N3a design amendment (#1125); timing tests made load independent (#1116)
- [x] ai.tone_match_drums_neural: D1a+D1b trainer, Shape twin and Timbre fit (#1147), D2b assets travel with the session (#1144), D2 plugin, Shape + Timbre + trim EQ (#1177), D3 window spec (#1124)
- [x] ai.neural_models: G1 PR-B, S2 training pipeline, S2b neural-render, S3 Sonora Tube Drive (neural), S4 tests (#1103, ADR-0322); G2 separation backend, ORT model or HPSS fallback, NC weights in the manifest (#1102, ADR-0328)
- [x] ai.vocal_glue: PR-B Harmony half, key from audio and own-voice harmony layer (#1112); Harmony follow-ups, vibrato_scale, own pYIN, librubberband3 in the image (#1165); window spec (#1121)
- [x] ai.mix_balance: PR-B analysis and planner (#1113), plan amendment (#1114), D window spec (#1120)
- [x] ai.master: PR-B analysis and chain search (#1115, ADR-0318), D window spec (#1118)
- [x] dsp.master_adaptive_eq (Tonal Trim, ADR-0333): A core (#1148), B processor, params, PDC, A/B, quality.json, CPU decision Live experimental and High not offered (#1159), C target sources (#1166), E faceplate spec (#1139)
- [x] ai.mix_space PR A: Space and Parallel planners split out of mix_planner.cpp, no behaviour change (#1178); plan and inventory (#1137), dense-mix research note (#1141)
- [x] system.install.exit software half: the install-to-disk reboot test and layout test run in the nightly boot workflow (#1172). The progress item stays doing until the first green nightly
- [x] release.windows_installer: Sonora Setup for Windows, plugins, stick writer, WSL preview, ADR-0342 (#1176; plan #1173). CI-unproven until the first nightly `windows-setup` run; the laptop install is in FINAL-ACCEPTANCE
- [x] ui: Preferences > Keyboard spec (#1128), Bounce window visual spec (#1136), user guide for the 2026-11-20/21 features (#1123), Backspace plays in the Pro Tools profile (#1095), missing-media dialog with a null model stays hidden and inert (#1145)
- [x] tools and harness: engine-process micro-build tests use a private HOME and XDG dirs (#1150); heavy commands and Qt tests run headless (#1151); the daemon's disk probe pinned in tests (#1155); `desktop_notify` never raises a real toast in a test run (#1156); `test_tick_guard` bad-result flake fixed (#1167); refactor: `plugin_scanner.cpp` split by domain (#1094)
- [x] plans merged: ai.presets_agent (#1129, flags #1130), ai.agent_protocol (#1140, full coverage amendment #1157), ai.reference_fx_analysis (#1142), dsp.master_adaptive_eq (#1134), ai.tone_match_predictor (#1160), ai.tone_match_drums_neural (#1091), release.windows_installer (#1173); ADR-0332 (#1132); RT audit of #1092, #1107, #1109, #1076 (#1117, no blocking finding)

Still open, by item (each names what is left; nothing below is ticked):

- [ ] claude.assistant: L3 runner on `ClaudeEngine`, Settings probe and states text (M/med), L4 tests, docs page, FINAL-ACCEPTANCE line (M/med), R1 remove the network code, OpenSSL and key UI and add the check-deps ban (M/med, a refactor alone, after the feature PR). The security review (#1119) found one blocking item, SIGPIPE from `SSL_write` killing the UI when the peer resets (the plan says a fix is in flight until R1; I did not find it on main, check before R1), and two non-blocking ones, below
- [ ] claude.assistant (security review #1119, non-blocking): `getaddrinfo` runs outside the deadline and the shutdown join; an unframed body is accepted at EOF without `close_notify` (both go away with R1 if R1 lands first)
- [ ] claude.assistant (follow-ups of #1104 and #1093): window width preference and fold of the Claude group; a Settings line when `tls_available()` is false; classic-theme token column when the theme switch lands; measure the spec's font-width assumptions at 360 px on the appliance; TSan on the worker handoff was not run
- [ ] claude.assistant (re-review of #1168, non-blocking): `ClaudeCodeCliEngine` accepts an `mcp__sonora__*` tool_use when `mcp_config` is empty, refuse any tool_use when tools are off (`claude_cli_reply.cpp`); the POSIX launcher fallback without `close_range` (kernel < 5.9) leaves fds >= 65536 open in the child; `exec_child` breaks when the host has fd 0-2 closed; the `loggedIn` field and the refusal wording are unverified against a real CLI (FINAL-ACCEPTANCE line added); detect `NotEntitled` from the CLI output
- [ ] claude.assistant (engine, from #1100): the engine does not measure LRA, correlation, bands or the mix yet (codec defaults are sent); Redo brings back the structure but not the values; wire steps carry no dependency field
- [ ] ai.agent_protocol: engine E1 and the MCP server, the coverage table tools, T3f session trash (agent-deleted files go to the session trash), conformance tests per area, AP-1 to AP-8 in FINAL-ACCEPTANCE (added)
- [ ] ai.agent_protocol (reviews of #1152, non-blocking): the fake commit while recording sets held but the session stays open, so `agent.apply` still stages and the deferred commit applies N+k after promising N, and the failure result is dropped in `set_recording` (refuse apply/note after a held commit and close the session when it goes Stale, fake and ADR-0337 text); `check_agent_op` lets `preset.apply` and `plan.propose` skip the op/tool pairing for every allowed op (restrict it to the insert and mix ops they expand to, with a test); the fake `check_member` applies FaderChange only to SetMix, not SetBusMix or SetVcaMix, and `agent_policy.h` should say which ops each AgentLimit covers; the `tools/module-deps.allow` edge contracts/api -> common/json is per module, so it also permits production includes (scope it to the test target or move `test_ssp_schemas`); split `messages.h`, `command.h`, `wire.cpp`, `test_wire.cpp` by domain
- [ ] ai.agent_protocol (re-review of #1164, non-blocking): decide destructiveness for `clip.gain_render`, `edit.strip_silence`, `edit.consolidate`, `session.consolidate`, `session.import_audio` and add a test that every catalogue id is classified, so a new command cannot default to unreviewed in Review mode (ADR-0341 section 5); engine E1 tests pinning ADR-0341 section 6 (no file command touches a source an in-progress take is writing)
- [ ] ai.tone_match_plugin: UNMET plan bars from #1098, owner decision needed. (1) at 400 evaluations the 15-parameter chain does not reach every feature green (spectrum amber 1.55 vs 1.5, `timbre.mfcc` red 8.9 vs 2.0); the gate asserts cost halves and drive within 0.2. (2) mix robustness "within 1.5x after hpss" is not met (HPSS removes 1.8 dB of a synthetic bed and not a sustained bass); the mix error is printed, not gated
- [ ] ai.tone_match_plugin (follow-ups of #1096): the analyzer has no progress stream (the runner reads `evaluation N of M` from stderr when present, so the meters read "not measured"); no render path for the "Mine" A/B; Record DI is off; the ML stem backend and NC manifest lookup are seams that are off; layout at 680/760/720 px and token contrast not looked at; `docs/user/tone-match.md` not written; Main.qml, MixWindow.qml, main.cpp grew; the real catalog id `urn:sonora:native:<id>` is not exercised against a real engine
- [ ] ai.tone_match_neural: N1a trainer (L/med), N1b base library and datasets manifest (M/med), N1c analyze `--neural` (M/med), N1d tests (M/med), N3b UI window and editor (L/med) from the spec #1125; follow-ups of #1101 and #1106: Tone Match LV2/VST3 bundle once the bundle driver has a `.nam` state scenario, goldens with a committed fitted model, `ampcab-budget` quiet rerun through the whole plugin, a standing per-session NC flag would need a protocol amendment if N3 needs it (the NC mark is a held notice at open)
- [ ] ai.tone_match_drums_neural: D1c ML isolation, D1d `sonora-analyze tonematch-drum --neural` orchestration and Verify, D3 window and plugin UI (spec #1124), D4a Voice synth fit and the Voice stage (reserved and disabled, ADR-0327; the owner may veto it, the default is to build it last); run `tools/train.sh test` once the venv exists; the LV2/VST3 bundle needs a `.nam` state scenario in the bundle driver; the standard-WaveNet class E margin (248 of 250 us on a loaded machine) needs a quiet-machine re-measure (FINAL-ACCEPTANCE line added); a fragment edit of `plugins/analyze/CMakeLists.txt` left in another worktree was not brought over (#1144)
- [ ] ai.tone_match_drums (plan #1068): PR-B S2d hits, S3d families, S4d profiles, S5d isolation, S7d tests and PR-C S6d UI remain on paper; the plan #1091 folds them into ai.tone_match_drums_neural, check it before launching either
- [ ] ai.tone_match_predictor (plan #1160): P2 to P7 stay open; P4 makes the real CMA-ES searcher honour `warm_start` (seed and initial sigma) and adds the JSON `warm_start` report field; review follow-ups of #1161: `warm_start_valid` must refuse seed params outside the profile's min/max or not in the profile (a corrupt model predicting drive = 1e300 passes today) and an empty seed chain; PR-C: the `warm_start` hook on `SeatSearchRequest` and a resolve path without InstrumentProfile for `PredictorHead::Vocal`; P4 test that CMA-ES with `warm_start` unset is bit-identical to main on a fixed fixture
- [ ] ai.vocal_glue: Seat half (render the bed, 9 features, CMA-ES search generalising `NativeChainRenderer` to compressor/deesser/vocal_balance/reverb/delay, planner with Apply as one undo, `seat` in `cmd_vocalglue.cpp`, which exits 1 "seat: not implemented"), PR-C UI from the spec #1121 (L/med); the formant bar of 1.5 dB is still unmet (#1165 covered vibrato and the package only); real-voice test set for the envelope post-correction prototype; ISO test of librubberband3
- [ ] ai.mix_balance: UNMET plan bars from #1113: (i) bus 6 dB heavy at 200-400 Hz goes 5.17 -> 2.64 dB against the plan bar 2 dB (the gate asserts halved and within 3 dB); (iii) the multiband has no effectiveness test because the search proposes none for 6 or 12 dB swings. Plan amendment #1114 keeps the 4 dB cap and lists follow-ups A to D; `ai.mix_balance_multiband`: find why no bus multiband beats the residuals on a stepped-level band (`SONORA_MIXBALANCE_TRACE=1`), then restore the "range within 3 dB" assertion. Not implemented: per-track multiband, roles beyond manifest/star, non-leader masking the leader. PR-C window from the spec #1120 (L/med), QA and the owner A/B
- [ ] ai.master: PR-C window and Bounce QML (spec #1118; nothing calls `MasterAssistantPlanner` or the loudness-owner rule yet, so the owner cannot Apply from a window), S8 bounce rule. UNMET plan bars of #1115: budget 300 never exercised or timed (only QUICK 40; a 4-minute whole-song verify time is extrapolated); the ADR-0046 rule table is not the seed (an analytic third-octave seed is, ADR-0318 section 8); multiband and imager are searched only when the seed finds a reason, imager mid/high width +-15 % and multiband attack/release are never searched; the planner does not refuse a chain over the Master CPU budget (needs the per-processor CPU class table)
- [ ] dsp.master_adaptive_eq (Tonal Trim): D remaining plan section 7 tests on the processor (zipper at the host, RTSan on `process`, offline vs real-time bounce null) and an idle-machine CPU figure (FINAL-ACCEPTANCE line added); F editor UI (spec #1139); G user doc; wire the file slot "target" and a menu to the slice C functions, and `ai.presets_agent` should emit `{"bands_hz","db"}`; remove `EXPERIMENTAL` if Live linked meets class C; M/S cost reduction (one analysis FFT for M and S); High hop-256 attempt if wanted
- [ ] ai.mix_space: contract follow-ups (#1153): v2 / ADR-0335 amendment with ranges for `decay_s`, `predelay_ms`, `width` in `SpaceLimits`; `sub_role_of` guitar keywords before BackingVocal so "Gtr Dbl" and "Guitar Double" are guitars; `validate_space` power sum keyed by track id (an unset id 0 merges into a false SourceSumTooWet); check duplicate `bus_name` and a send into its own return; PR C (feature, ADR-0336): the preset library rejects a SpaceStyle whose kind is Unset
- [ ] ai.reference_fx_analysis: slice S1 is partial (#1175: width, reverb, modulation descriptors, separation leak/confidence, distance mean, privacy gate hardening). Left: delay, dynamics, EQ, saturation and density descriptors; pre-delay and wet estimates for reverb (analysis by synthesis); the real `RefxSearcher` (CMA-ES, S3), `RefxChainRenderer` over our processors, the `sonora-analyze reference-fx` command and cache, drum-piece split, `docs/user/reference-fx.md`, UI and apply (S2, S4-S6); modulation needs the inverse estimator (PR-3) for fast sweeps and tonal sources
- [ ] ai.reference_fx_analysis (review of #1154, partly covered by #1175; check each before doing it): `write_refx_report` validates like the parser (no exact grade, 64-hex sha256, ranges) and fails instead of emitting a report the parser then rejects; amend `planning/plans/ai.reference_fx_analysis.md` line 73 and the C1/S1 rows to say `plugins/analyze/include/sonora/analyze/refx_*`
- [ ] ai.presets_agent: F1 binds `PluginCatalog` to the native registry and adds `to_plan()`, then the rest of the plan (library, agent, UI)
- [ ] ui.bounce_result: B1 split `bounce.cpp`, B2 collector and policy (check what #1149 already did), B3 engine tests. Follow-ups of #1149: the end log line does not carry memlock yes/no, RT scheduling yes/no or the 1-minute load average (plan B); late-callback kind only where a backend reports it (N/A today). Follow-ups of #1170: the dropout chip click should move the playhead to start + frame (`transport.locate`, spec Q4; the chips are not clickable yet); the machine line ("memory is not locked"), the measured line (duration, LUFS, spec Q2), speed, the mode and loudness blocks and the `BounceWindow.qml` split of the spec #1136; times are file-relative mm:ss, not the session time format; `shell_model.cpp/.h` split by domain. Open owner questions from #1136: Q1 "Open file" vs the plan's "open the folder, never the file" (default: show the file selected in the file manager); Q2 duration and LUFS are not in `bounce_report.h` (an additive amendment is asked of the contract's owner; the measured line stays hidden)
- [ ] ui.autosave_restore: the quiet "saved HH:MM" indicator (needs a last-autosave time in the state block, an amendment by rt-engineer); notification hygiene (S/low, a success posts nothing, "Autosaved, but..." stays `post_transient`; not checked in #1089 or #1092); the QA scenarios of plan section 8 on the real engine; MIDI sessions (a bare autosave that names sequences falls back to the file); the cost on a USB stick (plan section 4); split `engine_control_server.cpp` (3738 lines), `main.cpp`, `session_folder.cpp`
- [ ] ui.bounce_range: QA scenarios of plan section 8 and the owner's ear; from the RT audit #1117 (non-blocking): `RealTimeBounce::release_tap` frees the tap after a 200 ms bounded wait (pre-existing, a use after free if a callback is stalled inside `push`), and a same-name replaced source keeps its old slot's frame count (#1076)
- [ ] engine.offline_bounce_with_inserts: S3 engine RenderHosting and offline loop (L/high, third user of `bounce.cpp`), S4 UI (S/med), S5 tests and QA (M/med); the owner's null test is in FINAL-ACCEPTANCE already
- [ ] ui.meter_notation: native stereo plug-ins declare `channel` in `descriptor.json` (plugins track; none has per-channel meters today, the shared in/out meters publish one peak); the QA scenario of plan section 8 on a real engine and an owner session; split `ChannelStrip.qml` and `insert_model.cpp`
- [ ] ui.multiband_design: T1 tests of the plan, QA scenarios of plan section 8 (the owner looks; offscreen scenes at 640/900 px are covered); split `insert_model.cpp` (641 lines) by domain; split `plugins/native/multiband/tests/suite.cpp` (593 lines) by area
- [ ] ui: `ToneMatchWindow.qml` and `StemSplitDialog.qml` raise teardown-time `TypeError`s on a null controller (#1145; the root cause of the null model at startup is not found, #1145 only fences the symptom)
- [ ] ai.neural_models: G2 follow-ups: the `allow_non_commercial_models` setting in `engine/control` and the "NC model" label in the UI; `htdemucs_cac_v1` layout once the owner has an export to validate against; streaming by chunk; a drum-piece model via a clean ONNX export; unify with the ADR-0284 separator. G1 follow-ups: `ampcab-budget` quiet run with the 200 ms IR (FINAL-ACCEPTANCE line added); a "neural" tag in the Amp capture list when the processor arrives (the capture is not selectable yet, `ampcab` is library-only on main); reload `nvidia_uvm` (root) if a larger model needs the GPU (`cuInit` fails with 999 here); `code-reviewer` review of #1103 (the author does not review its own diff); the `pipeline_commit` in the card points at the pre-squash commit. G3 (predictors), G4 owner captures (hardware, FINAL-ACCEPTANCE line added), G5 pitch/notes and G6 mix/master predictors stay open
- [ ] release.windows_installer follow-ups (#1176 and its workflow review, non-blocking): confirm ISCC does not log the expanded `SONORA_SIGNTOOL_COMMAND` (passwords via env, not inline) before the secret is ever set (`package-windows-setup.ps1` ~71/78; GitHub masks only the exact secret string, ADR-0342); the nightly `windows-setup` job (nightly.yml 194-273) duplicates the steps of `windows-setup.yml` and already differs (upgrade step), make nightly call `windows-setup.yml` with an input for the upgrade case; `windows-setup.yml` has no previous-setup step, so the release-time smoke test never covers an upgrade; a per-user flag in the smoke test if the first nightly needs one; Stick Writer should download the image inside the tool. Unverified: the `.iss` was never compiled, the PowerShell never run, every plugin dependency building under /MT, `.exe` reproducibility (no `TouchDate`), that common hosts scan the per-user VST3 path, MSVC runtime and Inno stub licence wording
- [ ] release.windows_native_app: the native Windows engine and UI wait on a Windows ADR (ADR-0008 section 6) and the ASIO licence record; not started on purpose
- [ ] system.hardening.crash_recovery, system.hardening.soak, system.boot_tests.hardware, system.usb.physical, system.usb.windows: hardware only (power pull, 24 h on the UMC1820, a physical stick); their FINAL-ACCEPTANCE lines exist; the software halves are on main (`crash-recovery-kill.py`, `crash-recovery-hw.sh --self-test`, `soak-record.sh --self-test`); a QEMU power-cut test of the engine would need an ISO boot with a recording engine in the guest, not attempted
- [ ] harness and tools: the engine-process micro-build tests passed on the owner's machine only with the real saved device present (#1150), a full micro-build run through the entrypoint was not run; `plugin_host_vst3_*` and `plugin_client_bench_real` fail on a micro build here because third-party plug-ins are not installed (reported by #1127, #1133, #1135; not re-run on main, so unverified as pre-existing)

## Follow-ups from 2026-12-08 (reviews of #1269–#1283 and owner session)

- [ ] bounce: Normalise caps true peak as well as loudness
- [ ] engine: reconfigure on a parameter change that only takes effect at activation
- [ ] agent tools: hold removals in Full mode; apply the 12 dB limit beyond tracks; do not let child processes inherit the token
- [ ] phone: bound HTTP slot use; engine reconnect must not block; check mlockall in the helper; fix the /state header comment
- [ ] phone: playback-only return-to-start command that refuses while a take is in progress (ADR-0361 s3); list POST /start in the header comments
- [ ] phone token store: fsync the parent directory after the rename and after the failure-path unlink
- [ ] CI build image: add node so the phone_web_* tests run in the PR gate
- [ ] Mix Balance: the Bounce window says Mix Balance is rendering, and its Cancel does not cancel that render
- [ ] Mix Balance: a render finishing after its window closed is still claimed and its scratch file removed
- [ ] Mix Balance role from name: "backing" plus an instrument word is that instrument
- [ ] Mix Balance: a bus-fed side-chain key is silent in a pre-fader render; remove scratch files left by a crash
- [ ] bounce: running out of memory for delay lines reports an error instead of ending the engine; size its pool from the session
- [ ] UI: the delay compensation warning distinguishes "out of delay lines" from "over the maximum"
- [ ] UI: InputPicker.qml:161 TypeError "Cannot read property 'number' of undefined" at startup
- [ ] pitch editor: Redo falls through to the session's redo
- [ ] mixer: linked group peers that have automation lanes
- [ ] engine: re-measure CPU cost at 256 tracks

## Follow-ups from 2026-12-12 (reviews of #1313-#1323)

- [ ] Owner: decide AS Tape's default 4x latency and which Open variant stays (ADR-0369).
- [ ] Owner: steps that reproduce the click jump on the kiosk build (ADR-0374).
- [ ] dsp: AS De-Hum, isolate the -22.6 dB residual on attacks with hum (mid-note vs attack windows, per-harmonic gain/scatter under a -20 dBFS guitar) (ADR-0370).
- [ ] engine: track filters, swap-two-rows test, mono to stereo channel-1 reset test, live-vs-bounce null, clear the filter banks at transport start (ADR-0371).
- [ ] ui: Clear automation, model test asserts lane order after Undo, refusal order against an empty lane, keymaps/README entry, QML dim test (ADR-0372).
- [ ] engine: re-encode the Latin-1 section-sign bytes as UTF-8 and have pre-pr.sh refuse invalid UTF-8 in changed files.
- [ ] engine/ui: remove the dead `fader_heard` branches in the planner and applied report (ADR-0373).
- [ ] ui: follow-playhead centred mode (ADR-0374).
- [ ] ui: split `edit_controller.h` by domain.
- [ ] ui: test that a session open forgets `wish_scroll_y` when `scroll_y` is already 0 (ADR-0374).
- [ ] ui: Separation grabber carry moves the whole selected range, or says what it left behind (ADR-0376).
- [ ] ui: Trim Stretch against the next clip and from the left edge; Smart Tool honours sub-modes; Edit menu entries (ADR-0376).
- [ ] ui: FineWaveCache retries a failed block when the source's path or length changes (ADR-0377).
- [ ] ui: test_render fine-zoom check waits on FineWaveCache idle, not a 5 s wall clock (ADR-0377).
- [ ] ui: Grabber Separation carry and Object mode across tracks (ADR-0375).
- [ ] ui: offscreen QML test of the track-name drag in the edit and mix windows (ADR-0375).
- [ ] ui: clip drag to another track in Shuffle, rippling both tracks (ADR-0375).
- [ ] ui: move the `visible_steps` comment in range_targets.h back above its declaration.
- [ ] ui: test copying a gapped clip group along its own track by more than its gap (ADR-0375).

## Follow-ups from 2026-12-13 (reviews of #1325-#1326)

- [ ] ui: Groups list and Tracks list treat an armed hidden track as hidden (dimmed, counted in "N members hidden") while Edit and Mix draw it; use `hidden && !armed` there too.
- [ ] ui: Move/Copy Range segfaults when the range includes an Instrument track and the row offset is not 0 (`transfer_range` filters only MIDI; `add_span` stores a null playlist); skip every track with no audio playlist, with a test.
- [ ] ui: paste of a non-empty lane onto an Instrument track is dropped silently or refused with "a compound needs at least one operation"; refuse naming the track.
- [ ] ui: Insert/Delete Time moves the MIDI clips and MIDI/Instrument automation of the tracks in the range along with the audio and markers.
- [ ] ui: Insert/Delete Time on a MIDI-only range moves only the markers; refuse as `shift_range` does, or say the markers moved.
- [ ] ui: a same-track clip group move keeps the crossfades between its members (read, not tested).
- [ ] ui: frozen tracks refuse fade clearing, range Duplicate and Repeat too.
- [ ] ui: rubber-band selection; clip gain, colour, rename and Repeat on several picked clips; Shuffle delete of several picks.
- [ ] build: `tools/package.sh` ends with exit 2 when `dist` holds older packages (`dpkg-deb --info` globs them all); name the new version only.

## Open after the owner build of 2026-12-31

- [ ] AS Amp: redo the Capture, Glass, Tweed, Crown and Molten voices to the level of the new Bulwark (owner, 2026-12-29).
- [ ] Bounce window: the owner sees Real time selected; the code defaults to Offline. Reproduce with a screenshot and fix.
- [ ] Bounce: the app's bounce had 8 dB more at 43 Hz than a headless render of the same saved session. Probably the measuring script reading an earlier render; confirm with a fresh render before looking for an app defect.
- [ ] AS Loudness Reference view: references of an unsaved new session live only in memory; Save Copy In does not copy them; analysis goes on if recording starts.
- [ ] AS Loudness Reference view: RT audit, CPU measurement, and the owner's check against a hand-made chart.
- [ ] AS EQ dynamics meters: contract review (meter limit 8 to 16, protocol 136) and RT audit; CPU with an open editor unmeasured.
- [ ] AS EQ: split eq.cpp (over 500 lines); a shelf detector falls 6 dB/oct where ADR-0396 says 12.
- [ ] AS Channel: VST3 sessions saved before the 0.05 to 1.2 s release read their normalized release differently.
- [ ] Drum Trigger: the snare sample is still not chosen (the owner liked the kick).
- [ ] Guitar tone: heads must reach the target of Flying Whales 2:37 to 2:48 and offer a clean option.
- [ ] engine_fake_record fails on a loaded machine (49024 to 49152 frames where it allows 48999); passes 5 of 5 idle. Make it wait on state, not time.
- [ ] Release packages: the Debian trixie package job hits its 60 minute limit at 96% (v0.0.2); make the build faster or decide the limit.
