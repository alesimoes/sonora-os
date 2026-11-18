# `--backend multi` (ALSA direct) against PipeWire owning the cards

Code reading only. Nothing here was run on hardware or built; every command
is marked verified (by documentation or code in this tree) or unverified.

## 1. What the code does (read in this tree)

- Enumeration works while PipeWire holds the card. `AlsaSystem::cards()`
  (`drivers/alsa/src/alsa_system.cpp`, ~line 316) opens the control device,
  and for USB cards reads channel counts and rates from
  `/proc/asound/cardN/stream0` first ("it answers while PipeWire holds
  them"); the PCM probe `probe_channels()` (`hw:N,0`, nonblocking) is only a
  fallback and its failure is ignored. So a busy card is still *listed*,
  with its key, and passes `AlsaDeviceSet::present()`.
- The failure is at open. `open_one()`
  (`drivers/alsa/src/alsa_device_set.cpp` ~111) calls the duplex open, which
  does `snd_pcm_open("hw:CARD=<id>,DEV=0", SND_PCM_NONBLOCK)`
  (`alsa_system.cpp` ~233). On `-EBUSY` the error is:
  `capture hw:CARD=UMC1820,DEV=0: Device or resource busy (another program
  holds the card, usually PipeWire; this backend needs the card to itself)`,
  wrapped as `cannot open Interface N (card UMC1820): <that>`.
- No fallback. `AlsaDeviceSet::open()` calls `close_all()` and returns false
  at the first card that fails (the earlier ones are released again).
  `engine/app/src/main.cpp` (~1030) prints `sonora: <error>` to stderr; with
  `--record` it exits 1, interactive it starts with no device and waits
  ("opens one when the operator picks it", ADR-0248).
- Lost / unassigned: not touched by an open failure. ADR-0289 (S5
  amendment) fills `unassigned` from `bind_tracks()` and `lost` from
  `poll()` of an opened set; a set that never opened has neither. (Not traced
  end to end in `MultiDeviceBackend`; unverified that no list is posted.)
- Nothing in the code names *who* holds the card, and nothing releases it.
  ADR-0289 states it: "Like `AlsaBackend` (ADR-0053) it needs the cards free".

## 2. Is it EBUSY? (established facts)

Yes in the normal case. The usb-audio driver exposes one PCM substream per
direction on `hw:`; a second open returns EBUSY. WirePlumber/PipeWire's ALSA
node opens the PCM only while the node is running; it is suspended (PCM
closed) after `session.suspend-timeout-seconds` (default 5 s) with no
client, which would free it, but (a) the profile may start the node again,
(b) our own appliance config sets that timeout to 0 for the UMC1820
(`audio-stack/wireplumber-sonora.conf`), and (c) the Pro Audio profile that
file selects keeps the device node, so do not rely on idle suspend. Also,
PipeWire takes the D-Bus device reservation (`org.freedesktop.ReserveDevice1`);
our code does not implement it, so it can neither ask for the card nor be
asked. Not measured here: whether an idle-suspended UMC1820 opens.

Who holds a card, from the kernel (documented procfs; unverified on this
machine): `cat /proc/asound/card*/pcm0p/sub0/status` and `.../pcm0c/sub0/status`
show `closed` or `owner_pid: N`; `fuser -v /dev/snd/pcmC*D0*` also names it.

## 3. What the appliance ISO does

- `iso/config/package-lists/sonora.list.chroot`: PipeWire only, with
  `pipewire-jack` as the system JACK (ADR-0003, no jackd). `alsa-utils` too.
- `audio-stack/wireplumber-sonora.conf`: Pro Audio profile on every
  `alsa_card.*`, no stored state, UMC1820 rule (no suspend, period 128). It
  does not release cards: there is no `api.alsa.disable`, no
  `device.disabled`, no JACK-only mode. grep of `brain/` and `audio-stack/`
  for those finds nothing.
- So on the ISO too, `--backend multi` is not usable as shipped: PipeWire
  owns the cards. The default backend there is `jack` via pipewire-jack.
  `brain/research/2026-11-18-multi-interface-owner-steps.md` already says
  steps 2-5 "need the cards free of PipeWire" and lists, under "Also open",
  whether PipeWire can give each unit its own driver (ADR-0289 R1).

## 4. Recommendation for the owner, today (desktop, Ubuntu)

Two ways. The ALSA path is the one under test; the PipeWire path is the
control and is the only one that works without stopping the desktop audio.

(a1) Stop the whole user audio stack (the sequence already in the owner
steps note; commands are standard systemd, unverified on this machine):

    systemctl --user stop pipewire.socket pipewire-pulse.socket pipewire.service pipewire-pulse.service wireplumber.service
    # confirm free:  cat /proc/asound/card*/pcm0p/sub0/status   (want: closed)
    build/engine/app/sonora-engine --backend multi ...
    systemctl --user start pipewire.socket pipewire-pulse.socket pipewire.service wireplumber.service

Stop the two `.socket` units too: a browser or the desktop mixer connecting
to the pulse socket restarts PipeWire and WirePlumber and takes the cards
back mid-test. Desktop sound is gone while stopped.

(a2) Keep PipeWire for the other cards (onboard), free only the UMCs by
setting their profile to off (works through `pipewire-pulse`; unverified
here, node names differ):

    pactl list short cards                      # note alsa_card.usb-BEHRINGER_UMC1820-00 (and ..._1 / second serial)
    pactl set-card-profile <card name> off      # one per UMC
    wpctl status                                # UMC nodes should be gone

Undo: `pactl set-card-profile <card name> pro-audio`. WirePlumber may
restore the stored profile on restart; with our `99-sonora.conf` installed it
is stateless and re-selects pro-audio at the next WirePlumber start.
`pw-cli set-param <device id> Profile '{ index: 0 }'` is an alternative
(index 0 is `off`; unverified). I am not sure `wpctl` has a profile command
in WirePlumber 0.5.x, so it is not recommended.

(a3) One card, no stopping: `sonora-engine` default `--backend jack` through
pipewire-jack, at 128 frames. That is the existing path, not the multi test;
it does not exercise clock domains. With two cards it runs on one PipeWire
driver (route A in ADR-0289), which is what multi exists to avoid.

Verify freedom first with `/proc/asound/card*/pcm0p/sub0/status`, then the
engine; if it prints `Device or resource busy ... PipeWire`, something
restarted the stack (check `systemctl --user status wireplumber`).

## 5. Is a code change needed? Yes, small; not blocking the tests above

Spec (one paragraph, for a `drivers/alsa` + `engine/app` task, grade S/M,
risk med): when `snd_pcm_open` returns EBUSY in `AlsaDuplex::configure`,
look up the holder from `/proc/asound/card<N>/pcm0{p,c}/sub0/status`
(`owner_pid`) and `/proc/<pid>/comm`, and extend the message to
`Interface 1 (card UMC1820) is in use by pipewire (pid 2345); stop it with
"systemctl --user stop pipewire.socket pipewire-pulse.socket pipewire.service
wireplumber.service" or set the card profile to off (pactl set-card-profile
<card> off)`, the command text chosen by holder name (pipewire, wireplumber,
pulseaudio, jackd, otherwise just the pid and comm). The procfs read goes
through the `System` interface so a fake can test it (a fake card with a
canned status file, no hardware). Optional second step, a launcher option
`--release-pipewire` that performs the stop and restores on exit, only
after the owner decides (it silences the desktop and can be left stopped by
a crash); until then the message is enough. Longer term, implementing
`org.freedesktop.ReserveDevice1` (request release, then open) would let
PipeWire give the card up cleanly; that needs a D-Bus dependency and an ADR
amendment, and whether WirePlumber honours it for a Pro Audio card was not
determined.

## 6. Not determined

- Whether an idle-suspended UMC1820 under WirePlumber is openable by hw:
  (needs the owner's machine).
- Exact card/node names for two identical UMC1820 (`..._1` suffix?).
- Whether `pactl set-card-profile ... off` survives a WirePlumber restart
  on stock Ubuntu config.
- That open failure posts no `lost`/`unassigned` entries (read from ADR, not
  traced through `MultiDeviceBackend`).
