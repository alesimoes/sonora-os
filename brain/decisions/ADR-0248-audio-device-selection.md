# ADR-0248: Choosing the audio device from the interface (protocol 78)

Status: Accepted (2026-11-15; architect decisions delegated by the owner 2026-11-14)

## Summary
The operator picks the audio interface inside Sonora, in Setup > Preferences >
Audio device, from the list of devices the engine's backend sees, and the
engine moves its stream to it while it runs. The engine no longer needs a
device to start: with none ready (no audio server yet, the card named in the
Preferences unplugged, two interfaces and no name), an interactive engine
starts anyway, says "no audio device" and why, retries each second, and opens
the device once it comes or is picked. `--wait-for-inputs` stays as an opt-in
flag; its default is 0 and nothing at start blocks on a device. Protocol 78
adds the commands `audio.device.list` and `audio.device.select`, the event
`EventKind::AudioDevices` (12) and the capability `audio.device`.
Amended 2026-12-27: the output device is chosen apart from the input's and kept,
and a stream that stops is opened again without a restart (last section).

## Context
The owner (2026-11-15): "Inside Sonora we must be able to select the audio
cards", and boot must not wait 60 s for the interface. The image's unit ran
`sonora-engine --wait-for-inputs 60`, and an engine whose named device was
absent, or which saw two USB interfaces, exited into a systemd restart loop.
The device was a free-text Preferences value (ADR-0204) applied at the next
engine start, and the backend contract (`contracts/backend`) opens one device
per backend object, for the life of the session (`choose_capture_device()`
refuses a second choice so inputs never move under the tracks by themselves).

## Decision
1. **One backend the engine keeps, real ones underneath.**
   `engine/control`'s `SwitchableBackend` implements `AudioBackend` and holds
   the real backend (JACK/PipeWire, ALSA, fake) made by a factory. A switch, on
   the control thread, deactivates the old backend (after which no
   `process()` call runs), makes a new one, opens it on the device asked for
   with the session's config and callback, activates it and connects the
   inputs. Never two at once, so the session's callback is never concurrent
   with itself; nothing on the audio thread changes. Any-thread readers
   (`xruns()`, `fatal()`, `buffer_frames()`; the state publisher's thread)
   read the backend in use through an atomic pointer, and a backend switched
   from is kept, deactivated, until the engine exits, so such a reader never
   meets a freed object. The backend contract is unchanged.
2. **No device is a state, not an exit.** `open()` remembers the config and
   callback even when it fails; the engine carries on with no backend
   (interactive only: headless `--record` still refuses without a device).
   The wiring layer's housekeeping calls `try_open()` every period, so an
   engine started before PipeWire or the interface records once they come. A
   named device absent, two USB interfaces with no name, or several onboard
   devices are shown, not fatal. `--tracks auto` with no channels starts at
   the default track count interactively.
3. **Wire (protocol 78, `contracts/api/include/sonora/api/audio_device.h`).**
   `audio.device.list` (no argument) makes the engine look again (Refresh:
   hot-plug is a re-list on request) and send the AudioDevices event.
   `audio.device.select` takes the device id (`PortInfo::device`; "" for the
   default policy) and answers Ok when the stream moved. The event's `flags`
   is an `AudioDeviceState` (None, Running), its `text` the report: state,
   device in use, rate, period, why there is none, the last select's
   refusal, then one line per device (id, inputs, outputs, USB). It stands:
   a client that attaches later is sent the latest, and the engine announces
   again when the device in use changes underneath (the onboard fallback,
   `try_open()`). The decoder refuses a report of another shape, a state it
   does not define or flags that are not the report's state.
4. **Refusals keep the device.** A select is refused, nothing stopped, while
   a take records or closes (its frames would end mid-file), for a device
   not present ("refresh the list") and for one with no inputs. A device that
   will not open (busy, wrong rate) is refused after the old one is opened
   again; only if that also fails is the engine left with no device, saying
   why. The refusal is the reply's message and the event's `refused`, which
   the interface holds until the next choice: a refusal the operator must
   see is not the status line.
5. **Kept across a reboot.** A select that moves is stored as the
   Preferences `device_id` (ADR-0204), and `EngineSettingsFile::use_device()`
   marks it running, so no restart is reported pending. The next start opens
   it, or starts without it if it is gone.
6. **Only the device moves at run time.** The sample rate is the session's
   (open() refuses another) and the period is the plug-in hosts' block for an
   activation (`PluginHostingConfig::block_frames`), so the buffer stays an
   EngineSettings value for the next start. A rate change is a new session.
7. **Interface.** Preferences gets an AUDIO DEVICE section: the state line
   ("No audio device: ..." in the caution colour), the engine's list with the
   device in use marked, Refresh, Apply (offered only for a device with
   inputs that is not the one in use) and the held refusal. With no device in
   use and some to pick from, Preferences opens once on its own (first run,
   or the interface gone). The free-text device row of ENGINE SETTINGS goes.
   The terminal interface ignores the event: InputsMissing already says when
   nothing is connected there.

## Consequences
- The image can drop `--wait-for-inputs 60` and `sonora-wait-for-audio`: the
  engine starts at once, with or without a device. The engine CLI default is
  `--wait-for-inputs 0` (unchanged), and the no-device start needs no flag.
- A device lost while running (`fatal()`) still ends the engine and the unit
  restarts it; it now restarts into the no-device state instead of a loop.
  Dropping to no-device without a restart is a follow-up.
- The round trip L is keyed per device (ADR-0019) but is not re-read after a
  switch; a follow-up re-reads the kept figure for the new device.
- xrun and clock-step counts start again from the new backend's after a
  switch.
- Unverified on hardware: the gap a switch leaves on a UMC1820 under
  PipeWire, and whether a running plug-in host tolerates it without a missed
  block being counted.

## Alternatives rejected
- **Restart the engine to change device** (the ADR-0204 path): drops every
  connected interface and takes seconds; the owner asked for selection
  inside Sonora.
- **Reopen the same backend object:** the contract does not promise open()
  after deactivate(), and `choose_capture_device()` deliberately refuses a
  second device; a fresh backend per open keeps the contract as it is.
- **New wire message types for list/select:** commands plus a standing event
  reuse the existing reply, inbox and replay paths, as plug-in editors did
  (ADR-0088, protocol 73).
- **Buffer and rate at run time:** the session's rate is a construction-time
  value and the plug-in hosts are built for one block size; changing them
  live is a re-architecture, not this item.

## Amendment of 2026-12-27: the output device, and a lost stream
**Output device.** The outputs followed the card recorded from, so headphones patched by hand
were lost at every start and reconnect.
- Contract, `contracts/backend`: `choose_playback_device()` and `playback_device()`, both with a
  default, so ALSA and multi are unchanged (their outputs are not patched and a choice is
  refused in words). JACK undoes only the outputs' links to physical ports.
- Wire (`contracts/api/include/sonora/api/audio_output.h`): the command `audio.output.select` (a
  device id, "" to follow the input), the standing event `EventKind::AudioOutput` (20) and the
  capability `audio.output`. An interface built before it refuses the new event kind, so the
  merge needs the next protocol number, which the coordinator reserves; until then an engine and
  an interface of different builds must not be mixed.
- The choice is kept in `output-device` beside the preferences file, not in EngineSettings, whose
  wire form would change. It holds across a change of input device.
- While the chosen device is away the default one plays; once a second the engine goes back to
  the chosen one if it has returned, except during a take. A patch made by hand stands.
- Refused while a take records.
- **The default, and following the desktop.** With no choice the outputs play through the USB card
  recorded from, else through the server's default output, and only then through a built-in card
  recorded from: a laptop used without its interface plays where every other program does. The
  id `@system` follows the server's default even beside an interface. The once-a-second check
  moves the outputs when either answer changes, never during a take or over a patch made by hand.
  `PortInfo::system_default` carries it; a server that names none leaves the rules as they were.
  The JACK API cannot ask, so the backend takes the device whose ports pipewire-jack lists first,
  which is its default sink (from its port order; not confirmed on hardware).

**Lost stream.** This replaces the second consequence above. A stream that stops (suspend, a card
or the server gone) no longer ends an interactive engine:
- the control thread closes the take, keeps what it recorded and says so, sets the dead backend
  aside (`SwitchableBackend::let_go()`), and the housekeeping's `try_open()` opens the device
  again. It is pinned to the device that was recorded from, so the laptop's microphone does not
  take the place of an interface still waking up. No Fatal event is sent.
- Letting go can block on a wedged server: a 5 s watchdog then ends the process.
- `--backend multi`, `--record` and a stop caused by a rate switch leave as before.
- The first block waits until the server has run one buffer size for a second
  (`PeriodGuard::set_settle_frames()`): PipeWire changed it just after the links were made, and the
  engine ended on it. `--record` and the probes take the first size, as before.
- If the server returns with another buffer size, the operator is told to restart: the plug-in
  hosts are built for one block size.
- The desktop launcher starts an engine that died after it was listening again, up to 5 times, as
  the unit does on the appliance.

Unverified on hardware: a real suspend, and a Bluetooth headset under PipeWire.

## Amendment of 2026-12-29: a set-aside stream lets go of the server
- A retired backend was deactivated but stayed a client, so the next one was renamed
  "sonora-NNN" by pipewire-jack and whatever connects by name (the phone's `sonora:out_1`) stayed
  on the dead one. `contracts/backend` gains `release()`: deactivate and give up the server
  connection, the object staying alive for the any-thread readers. `SwitchableBackend` calls it on
  every backend it sets aside; JACK closes its client there.
- A chosen output that is absent is taken for the one device present with the same name but for
  the server id ("WH-1000XM5-320"), which either name may lack, and the output report names it as
  it is called now. Two such devices are ambiguous and neither is taken.
