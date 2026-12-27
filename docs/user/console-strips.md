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

Soloing a return plays the return alone: what the tracks send to it, without
their dry sound. A track or bus routed into it by its output plays through it.
A track you solo as well, or one that is solo safe, keeps its own sound.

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

## The Master's monitor buttons

**DIM** (20 dB down), **MONO** and **M** (mute) change what you hear, the click
included. They never change a bounce, a recording or the Master's meter. They
go off when a session opens. While one is on, the toolbar says which; click it
there to turn it off.

## Low latency monitoring

**Low Latency Monitoring**, in the Transport window. On, a track that is
hearing its input is heard straight away, however slow the session's plug-ins
are.

- You hear it dry: its inserts, its buses' inserts and the Master's are left
  out. An amp plug-in on the track is not heard while you monitor.
- Trim, phase, filters, fader, pan, mute, solo and the faders of the buses it
  goes through still work.
- Its sends still play, as late as before: a reverb arrives a little after you.
- The Master's meter does not show it.
- Playback, the take's position and bounces do not change.
- A track that plays through other outputs than the Master keeps its delay.
- It goes off when a session opens.

## What it does not do


- A return has no Latch or Write yet, and no pan automation by hand.
- The Master has no automation selector yet.
- In a linked group a return's fader moves its peers and writes no automation.
