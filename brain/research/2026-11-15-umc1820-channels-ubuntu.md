# UMC1820 channel count on Ubuntu 26.04 / PipeWire (measured 2026-11-15)

Host: Ubuntu 26.04, kernel 7.0.0-43-generic, libpipewire 1.6.2, UMC1820 on
usb-0000:00:14.0-1, high speed, serial D9EDE5FB. Rate 48000 Hz. No ADAT device
attached. Nothing in /etc/wireplumber or ~/.config/wireplumber (the repo's
`audio-stack/wireplumber-sonora.conf` is not installed here).

## Measured

- `arecord -l` / `aplay -l`: card 2 `UMC1820`, device 0 `USB Audio`.
- `/proc/asound/card2/stream0`: playback 12 ch S24_3LE, capture 10 ch S32_LE
  (24 bit), rates 44100/48000/88200/96000, one altset each way, async.
- `lsusb -v`: UAC2 descriptors, exactly one capture format with
  bNrChannels 10 and one playback format with 12. One configuration in use.
- `pw-cli ls Node`: `alsa_input.usb-BEHRINGER_UMC1820_D9EDE5FB-00.multichannel-input`
  (Audio/Source, "UMC1820 Multichannel") and `...multichannel-output` (Sink).
- Card profiles offered: off, `output:multichannel-output+input:multichannel-input`
  ("Multichannel Duplex", active), `output:multichannel-output`, `pro-audio`.
- Ports in Multichannel Duplex: `capture_AUX0`..`capture_AUX9` (10) and
  `monitor_AUX0..11` on the sink.
- Switched the card to `pro-audio` with `pw-cli set-param 93 Profile
  '{ index: 3, save: false }'`: node `alsa_input.usb-BEHRINGER_UMC1820_D9EDE5FB-00.pro-input-0`,
  `capture_AUX0`..`capture_AUX9`: still 10. Restored to index 1 afterwards
  (re-read: Multichannel Duplex, 10 capture ports).
- `pactl` and `jack_lsp` are not installed on this host; `pw-link -o` was used
  for the port lists. Not measured: xruns, latency (no recording was made).

## Conclusion

No PipeWire profile exposes more than 10 inputs: the ceiling is what the
device tells the kernel. The old "stereo pair" worry does not apply to this
card, whose default profile here is already multichannel (10), and Pro Audio
adds nothing in channel count. Reports from other users (forums, anecdotal,
not verified here) say the descriptor advertises 18 in / 20 out only when an
ADAT source is present at the UMC1820's power-up, and that ADAT channels fall
with sample rate (8 at 48 kHz, 4 at 88.2/96 kHz). 18 therefore needs an ADAT
unit connected (and clocked) before the UMC1820 is powered and re-plugged.
Status of `drivers.umc1820.channels`: 10 of 10 native inputs reachable;
the 18 claim stays unverified until an ADAT source is attached.

## How the engine picks it

- `select_device` (`contracts/backend/include/sonora/audio_backend.h`): empty
  name means the single USB device, so the UMC1820 is chosen by `--tracks auto`.
- The log lines come from `engine/app/src/device_policy.cpp` (late USB notice,
  deliberately not auto-switched since channels change) and
  `drivers/jack/src/jack_backend.cpp` (10 capture channels, 2 tracks:
  channels 3..10 not recorded). The session had its 2 default tracks created
  while the laptop's onboard audio was the device; picking the device in
  Preferences does not resize the session.

## Proposed change (no plan yet, not made here)

1. Config: none needed for channel count. Optional: install
   `audio-stack/wireplumber-sonora.conf` for Pro Audio and no suspend; the node
   name pattern `alsa_input.usb-BEHRINGER_UMC1820.*` matches the real name.
2. Engine: after choosing a USB device in Preferences, offer or perform
   growing the track count to the device's channel count (or start with
   `--tracks auto` with the UMC1820 plugged in). Needs an architect plan.

## Steps for the owner today

1. Quit Sonora, plug in the UMC1820 and power it on (rear switch on class
   compliant / USB mode if the unit has one).
2. Start the engine with the interface already attached: `--tracks auto`
   (creates 10 tracks, capture_AUX0..9 mapped in order).
   `tools/` launcher: add `--tracks auto --device "UMC1820 Multichannel"`
   if more than one USB device is attached.
3. Or, already running: Preferences, Audio device, pick UMC1820, then add
   tracks until there are 10 and arm them.
4. Check the log: no "capture channels but only N tracks" line.
5. For 18: attach an ADAT unit (e.g. an 8-channel preamp) to ADAT in, set the
   UMC1820 clock to ADAT/sync as needed, power the ADAT unit first, then
   re-plug the UMC1820; `grep Channels /proc/asound/card2/stream0` must say
   18; at 48 kHz.
