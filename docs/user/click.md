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

## The Click strip in the Mix window

Beside the Master, the Mix window shows the click's strip while the click is
on. With the click off it is a narrow tab marked "Click off"; clicking the tab
turns the click on, as the transport's Click button does.

- **Fader**: drag it; hold Ctrl for fine steps. Double-click it, or Alt-click,
  for 0 dB. The scale runs from -inf to +6 dB.
- **Level field** (under the fader): click it and type a level such as `-12`,
  `-6.5 dB` or `-inf`. A level above +6 dB is refused with a notice that stays
  until you dismiss it, and nothing changes.
- **M**: mutes the click without turning it off.
- **Output**: opens the list of the Master, the audio device's outputs and its
  output pairs ("Out 1", "Out 1-2"). Aux buses are not in the list: the click
  is mixed after them. If the session's route is on outputs the connected device
  does not have, the button says "(missing)" and its tooltip says the click
  plays nowhere.

The strip has no meter, pan, inserts or sends: the click has none. Its level,
mute and output are mix settings saved with the session; they are not steps of
Undo, as no fader is.
