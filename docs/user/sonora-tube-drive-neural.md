# Sonora Tube Drive (neural)

Português: [sonora-tube-drive-neural.pt.md](sonora-tube-drive-neural.pt.md)

## What it is

A drive plug-in whose sound comes from a small neural network. We trained the
network ourselves on our own tube stage (Sonora Tube Drive at Drive +12 dB),
using only signals we generated (ADR-0322). The network is inside the plug-in:
there is no model file to install, download or choose.

It is the first neural plug-in you can put on a track. It is one fixed sound.
For a drive you can shape (Drive, Quality, noise, hum, transformer), use
**Sonora Tube Drive**, which is the circuit model the network learned from.

## Use it

1. Open **Mix**.
2. Click an empty insert slot on the track.
3. Choose **Sonora Tube Drive (neural)** in the plug-in list (category
   Distortion). On a mono track the list offers the mono version.
4. Play. The panel shows three controls and three meters.

Nothing else is needed. It works with no network connection.

## Controls

| Control | Range | What it does |
|---|---|---|
| **Input** | -24 to +12 dB, default 0 | Level sent into the network. This is the only drive control: louder in, more distortion. |
| **Output** | -24 to +12 dB, default 0 | Level after the network. |
| **Mix** | 0 to 100 %, default 100 | Dry against driven. The dry part is delayed to stay in time. |
| Bypass | on / off | Passes the input, delayed by the plug-in's latency. |

Meters: **Input**, **Output**, and **Model loaded**. Model loaded reads 1 when
the network is what you hear, and 0 when it could not start on this machine
(see below).

## When "Model loaded" reads 0

When the plug-in starts, it times the network on your machine. If one
128-sample block takes more than 250 microseconds (99.9 % of blocks) or 500
microseconds at worst, the network is refused, because it could cause dropouts
while you record. The plug-in then passes your signal through unchanged. It
never goes silent.

What to do: stop other heavy programs, then stop and start playback (or reopen
the session). The plug-in tries again each time the engine restarts it.

## CPU and latency

- CPU: measured on the development machine (i7-11800H) at 128-sample blocks,
  48 kHz, stereo: about 61 microseconds per block for the whole plug-in,
  against a limit of 250. One instance per track is fine; many instances add
  up.
- Latency: 0 samples at 48 kHz. At any other session rate the plug-in
  resamples to 48 kHz and back, which adds a fixed delay (90 samples at
  44.1 kHz, 178 samples at 96 kHz). Sonora compensates for it.

## Limits

- One sound. The network learned one Drive setting; there is no Drive, tone or
  Quality control, and no Live or Eco mode. (Eco belongs to Tone Match.)
- Mono inside. A stereo input is summed to one signal, driven once, and sent to
  both sides. Do not put it on a stereo bus if you need the stereo image.
- Input above 0 dBFS at the network is outside what it was trained on. It
  still works, but it is no longer a measured copy of the tube stage.
- It follows our tube stage closely, not exactly: error-to-signal ratio 0.0032
  and harmonic distortion within 0.9 dB on signals it never saw (ADR-0322).

## What it does not do

- It is not a copy of any hardware or of any other maker's plug-in.
- It does not load other captures. To import your own `.nam` files, see
  [Shared tone library](tone-library.md).
- It does not learn from your audio and sends nothing anywhere.

## Licence of the model

The network was trained by us on our own processor with generated signals, so
it carries no third-party licence. Its card is `brain/models/sonora-tube-drive.md`.
See [Model licences](model-licences.md).
