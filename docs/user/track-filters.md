# Track filters (HPF and LPF)

Every audio track has a high-pass filter (HPF) and a low-pass filter (LPF)
built into its channel strip, above the inserts. Use the HPF to take rumble
and handling noise out from below a voice or a guitar, and the LPF to tame
hiss or harsh top end, without spending an insert slot on an EQ.

## Using them

- **Mix window, wide strips:** each filter has an **In** button (lit when
  the filter is in), a frequency knob with its value under it, and a
  **12 / 24** button for the slope in dB per octave.
- **Regular and narrow strips, and tall Edit-window track headers:** two
  buttons, **HP** and **LP**, with their frequencies. Click to switch a
  filter in or out; right-click either to open the knobs and slopes.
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
- MIDI and instrument tracks, aux buses and the Master have no strip
  filters yet. A session from an older version opens with every filter out.
