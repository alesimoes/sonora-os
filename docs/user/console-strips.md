# Mixer strips: solo, peak, aux returns

## Solo and mute clicks

On a track and on an aux return:

| Click | S | M |
|---|---|---|
| plain | adds or removes this solo | mutes or unmutes |
| **Shift** | only this one: every other solo, tracks and returns, goes off. Again: no solo left | as plain |
| **Alt** | every track (or every return) | every track (or every return) |
| **Ctrl** | track: solo safe. Return: the status line says it is always solo safe | as plain |
| **Ctrl+Shift** | this strip, without its group | this strip, without its group |

Soloing a return also plays the dry tracks that feed it.

## Peak level in numbers

The number under a strip's meter is the highest level it has reached, in dBFS.
It holds until you clear it and turns red at full scale.

- Click it to clear that strip; **Alt**-click to clear every strip.
- It keeps counting while the Mix window is closed.
- Switching the meters between input and output clears the tracks' numbers,
  and opening a session clears all of them.

## Aux returns

- The wheel moves the fader and the pan (**Ctrl** for fine). It also moves a
  VCA's fader and the send window's.
- Click the pan's value to type one: `L30`, `R50`, `C`.
- The selector beside S is the return's automation: **Off**, **Read** or
  **Touch**. In Touch, ride the fader while playing and the ride is written;
  let go and the written volume plays again. While a volume lane plays, a tick
  by the fader and the number show the level you hear.

## What it does not do

- A return has no Latch or Write yet, and no pan automation by hand.
- The Master has no automation selector, mute, dim or mono button yet.
- In a linked group a return's fader moves its peers and writes no automation.
