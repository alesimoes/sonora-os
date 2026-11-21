# 2026-11-21 Mix space inventory (what the Mix Assistant adds for ambience on main)

Verified by reading main at 1ab55db29. Plan that acts on it: `planning/plans/ai.mix_space.md`.

## Facts (file:line)

- Roles: `engine/control/include/sonora/mix_planner.h:61` `Role { Unknown, Drums, Bass, Guitars, Keys, Vocals }`. Name table `engine/control/src/mix_planner.cpp:170-183`: kick/snare/tom/oh all collapse to `Drums`; bv/backing/harmony collapse to `Vocals`. No sub-role (kick vs snare vs room, lead vs backing, rhythm vs solo).
- Scopes: `mix_planner.h:201` `MixPlanKind { Gain, Buses, Parallel, Space, All }`; run order `mix_planner.cpp:722-726`.
- Parallel: `mix_planner.cpp:505-537` "Drums Parallel" only with >= 2 drum tracks and crest >= 10 dB; Sonora Compressor ratio 8, attack 5 ms, release 80 ms; one send level (-6..-15 dB) for every drum track. `:539-548` "Bass Saturation" (Sonora Saturator, send -12 dB).
- Space: `mix_planner.cpp:636-672` "Vocal Reverb" (Sonora Reverb: decay and pre-delay from the reference, size 70, low_cut 200, high_cut 9000) and "Vocal Delay" (Sonora Delay synced to tempo, hpf 300, lpf 6000); the power-summed wet is clamped to `max_wet_db` (default -10 dB, `mix_planner.h:177`). `:675-690` "Drum Room": short room <= 1.2 s, under one beat, only with >= 2 drum tracks. Guitars, Keys and Bass get nothing in Space. Error when no vocal and < 2 drums (`:692`).
- Reference: `mix_planner.h:169-177` `ReverbDelayReference` (decay_s, predelay_ms, reverb_wet_db, delay_ms, delay_wet_db, max_wet_db), measured by `engine/control/include/sonora/space_measure.h:18,46-50`.
- Reverb plugin params include `width`, `low_cut`, `high_cut`, `freeze` (`plugins/native/reverb/src/reverb.cpp:25-38`); the planner never sets `width`.
- Claude layer: `assistant/include/sonora/assistant/reply_parser.h:25` `kReplyOps` = set_track_gain, set_track_pan, set_send_level, set_bus_gain. It cannot create a bus, send or insert, nor set a plugin parameter.
- Pitch: `common/pitch/include/sonora/pitch/shifter.h` is "Offline only: never called from `process`" (Rubber Band, `engine/pitch/src/rubberband_shifter.h`). No real-time harmonizer or pitch-shifter plugin in `plugins/native/`.
- Vocal harmony today: Vocal Glue renders it offline as new tracks (`plugins/analyze/src/vocalglue/harmony_render.h`, plan `planning/plans/ai.vocal_glue.md`).
- Sidechain: the session model (`common/model/include/sonora/model/`) has no sidechain/key-input route, so ducking a reverb return by the vocal is impossible today.

## Answer to the owner

The mix is not raw: Space gives the vocal a synced reverb and delay and the drums a short room; Parallel gives drums parallel compression and bass saturation. It is incomplete: no guitar or keys ambience, no big drum reverb or snare plate, no per-piece parallel, no doubler/harmony bus, no ducking, no genre styles, and Claude cannot add any of it.
