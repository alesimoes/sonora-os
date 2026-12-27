# Track input: trim, phase, HPF and LPF

Every audio track has a high-pass filter (HPF) and a low-pass filter (LPF)
built into its channel strip, above the inserts. Use the HPF to take rumble
and handling noise out from below a voice or a guitar, and the LPF to tame
hiss or harsh top end, without spending an insert slot on an EQ.

Above them are the **input trim**, which raises or lowers a track before its
filters and inserts (use it on a track recorded too low), and the **phase**
switch, **ø**, which turns the signal upside down.

## Using them

- **Trim:** drag the value up or down, from -24 to +24 dB; **Ctrl** for fine
  steps, **Alt**-click for 0 dB. **ø** lights when the phase is inverted.
- **Mix window, wide strips:** each filter has an **In** button (lit when
  the filter is in), a frequency knob with its value under it, and a
  **12 / 24** button for the slope in dB per octave.
- **Regular and narrow strips:** two buttons, **HP** and **LP**, with their
  frequencies. Click to switch a filter in or out; right-click either to open
  the knobs and slopes.
- **Edit window:** a Medium or Large track header has **ø**, **HP** and
  **LP**; right-click one for the trim, knobs and slopes. A Jumbo header shows
  them all. Mini and Small headers have no room for them.
- Drag a knob up or down to move the frequency; hold **Ctrl** for fine
  steps; **Alt**-click a knob to return it to its default.

| Filter | Range | Default |
|---|---|---|
| HPF | 20 Hz to 2 kHz | 80 Hz, 12 dB/oct, out |
| LPF | 1 kHz to 20 kHz | 12 kHz, 12 dB/oct, out |

Moving a knob, switching a filter or changing its slope while the session
plays does not click. A filter that is out leaves the track exactly as it
was.

## What to know

- The filters work on the track's own signal before its inserts, so a
  compressor on the track no longer reacts to the rumble you cut. On a mono
  track that a plug-in turns stereo, the filters work on the mono signal
  before it.
- They have no latency.
- They are saved with the session. Like a fader move, a filter change is
  not an undo step.
- Bounces, Render in Place and the offline mix hear the filters exactly as
  playback does.
- Commands: **Track HPF in/out** (`track.hpf.toggle`) and **Track LPF
  in/out** (`track.lpf.toggle`) act on the selected track. No key is bound
  by default; you can add one in your key profile.
- `track.trim`, `track.polarity.toggle`, `track.hpf.set` and `track.lpf.set`
  do the same from a key, or for the mix agent.
- A frozen track already has these printed in its audio: unfreeze it to
  change them. **Commit** prints them too and sets them to neutral; undoing a
  Commit does not bring their values back. **Process Selection** is refused
  while any of them is in, because that part would play through them twice.
- MIDI and instrument tracks, aux buses and the Master have no strip
  filters yet. A session from an older version opens with every filter out.
