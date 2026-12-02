# The click

The click sounds while the transport rolls, on the beats of the tempo ruler:
every tempo and meter change you mark moves it, and a bar's first beat is
higher and louder. Turn it on or off with the transport's Click button
(numpad 7 in the Pro Tools map); the count-off is beside it.

## Level, mute and output

The click has a strip of its own, like a track:

- **Level**: from -inf to +6 dB. 0 dB is the level the click always had.
- **Mute**: silences it without turning it off.
- **Output**: the Master (the default), a pair of device outputs, or one
  device output. On device outputs the click plays there only, for a
  headphone feed the control-room speakers do not hear.

The settings are saved with the session. From a script or a keymap:

    click.set_level -12        # dB, or -inf
    click.toggle_mute
    click.set_output master    # or "4" for outputs 5-6, "4 mono" for output 5

Outputs are counted from 0 in these commands.
