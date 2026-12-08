# ADR-0361 - Listen on the phone: a helper process beside the engine

Status: **Proposed** (architect, 2026-12-08). Feature asked for by the owner;
prototype approved by him. Plan: `planning/plans/ui.phone.listen.md`.

## Summary

A separate C++ process, `sonora-phone`, serves one web page on the LAN. It
taps `sonora:out_1/out_2` as an ordinary JACK client on PipeWire, reads
transport state from the engine's control socket, and plays or stops through
two new commands that the engine itself refuses whenever a take is running,
pending or armed to start (back to start: section 3). No change to the
real-time path. Off by default,
the switch never persisted, a 128-bit token kept per machine until "New
address" (section 8), dies with the interface. Linux only.

## Context

The prototype (a Python script) proved the idea: raw s16 PCM over HTTP,
scheduled by Web Audio, about 180 ms of cushion, play/stop through
`sonora-ctl`. It cannot ship as it is: 24-bit token, bound without a peer or
Host check, one `pw-record` process per listener, 48 kHz assumed, page read
from the home folder, and an unsafe transport guard:

- `transport.stop` finishes a take, and `transport.play` while record-ready
  **starts** one (`engine/control/src/session_commands.cpp`). The state block
  reads "stopped" while record-ready. The prototype's play button can
  therefore start a recording.
- Check-then-send in any client races the operator's Record.

## Decision

### 1. Process, language, modules

`sonora-phone`, C++17, a new top-level module `phone/`:

- `phone/core`: neutral. Request parsing, routing, token and peer policy,
  state replies, PCM fan-out. Takes `AudioTap` and `api::EngineControl` as
  injected interfaces.
- `phone/app`: edge (POSIX sockets, interface enumeration, `main`, the tap
  adapter). This extends ADR-0008 section 1's list of edge modules.
- The JACK code lives in `drivers/jack` (`sonora_jack_tap`, its own target),
  the only place `<jack/jack.h>` is included.

New ADR-0007 edges: `phone -> contracts/api, common/base, ui/client,
drivers/jack`. A module of its own because `ui/* -> drivers/*` is forbidden.
Engine and interface never link `phone/`.

Dependencies: libjack from pipewire-jack (LGPL-2.1+ API library, MIT
implementation; already in the `.deb` Depends and the image). The QR code in
the interface is our own encoder (`ui/qt/src/qr_code.cpp`: byte mode, level
M, versions 1 to 10), tested against the standard's known answers; see the
implementation note below. HTTP is our own, strict, four routes. Nothing new
at run time.

The page is the prototype's, same look, compiled into the binary. Text is
Portuguese when the phone's language is `pt*`, English otherwise.

### 2. Audio

The tap joins the graph once when the helper starts and leaves when it exits,
so listeners coming and going never touch the graph. It requests no latency
or quantum. Its callback only writes into a pre-sized `RingBuffer` and counts
drops. The helper's loop converts to s16 and fans out to a bounded queue per
listener (4 s since section 9); a slow phone loses old blocks, nobody waits for it.
The stream is at the graph's rate, named in `X-Sample-Rate`; the page uses it
for buffers and for the clock. At most 4 listeners.

No `sonora:out_1` port (engine on the ALSA, multi or fake backend, or not
running): the helper stays up and both the page and the window say there is
no audio to hear. It never opens a device itself. The `/state` line ends with
`1` or `0` for this, so the page warns before and during listening.

The helper must load the same libjack as the engine, or it never sees those
ports. It is the interface's child, so the launchers start the interface under
`pw-jack` whenever they start the engine under it. The image needs nothing:
PipeWire's libjack is the system one there (ADR-0003).

### 3. State and transport

The helper is one more control-socket client (`SocketEngine`) with its own
`StateView`; no `sonora-ctl` subprocess. Meters on the page are computed from
the received audio, as in the prototype.

Two new catalogue commands, handled on the engine's control thread:

- `transport.playback_start`: rolls from the playhead. Never becomes a take.
  Refused while record-ready, record requested, recording or measuring
  latency. Waits for loading plug-ins as `transport.play` does.
- `transport.playback_stop`: stops a plain roll and withdraws a waiting play.
  Refused while recording, record requested or a punch/loop take is waiting
  to begin. Record-ready is left as it is.

The helper never sends `transport.play`, `stop` or `toggle_play`. No wire or
state-layout change, so no protocol bump; an older engine answers that it does
not know the command, which is safe.

**Back to start** (added 2026-12-08, owner): POST `/start`, with the same
checks as play and stop, sends the existing `transport.return_to_zero`. A roll
goes on from the start. The engine itself refuses it during a take, but keeps
record-ready across a locate (ADR-0009), so the phone's refusal while
record-ready is the helper's: it sends the command only when the published
state is stopped or rolling. That leaves one window: record-ready switched on
between the helper reading the state and the engine handling the command moves
the playhead, as a locate at the computer would. It starts no take and removes
nothing. A playback-only locate command in the engine would close it.

### 4. Lifecycle

Setup menu, "Listen on Phone...", opens a window with the switch, the URL, the
QR code and the listener count. The interface starts the helper with
`QProcess`, passing the control socket path. The helper prints line messages
on stdout (`READY url=...`, `LISTENERS n`, `AUDIO ok|none`, `ERROR text`) and
**exits when its stdin reaches EOF**, so an interface that crashes or is
killed leaves no server behind. Switching off closes stdin, then kills after
2 s. An unexpected exit turns the switch off and shows the reason; there is
no automatic restart. The switch is not saved: every launch starts off.

### 5. Security

- Bind one private IPv4 address (the default-route interface, else the first
  physical one), never `0.0.0.0`. Virtual interfaces (docker, veth, virbr,
  tun) are skipped. No private address: refuse to start and say so.
- Accept only peers inside that interface's subnet.
- Token: 16 random bytes from `getrandom`, 32 hex characters, first path
  segment, constant-time compare, made by the helper (never on argv or in a
  log; kept in a 0600 file, section 8).
- `Host` must equal `address:port` (DNS rebinding).
- GET (`/`, `/state`, `/pcm`) changes nothing. Play, stop and start are POST, need
  header `X-Sonora: 1`, and `Origin`, when present, must equal our own. No
  CORS headers.
- `no-store`, `Referrer-Policy: no-referrer`, `nosniff`, a
  `Content-Security-Policy` limited to self and the inline page.
- Requests are capped at 4 KiB and 8 connections, with read timeouts.
  Everything else, wrong token included, is a bare 404.
- Plain HTTP. Someone who can sniff the LAN can hear the mix and read the
  token; the window says "use it on a network you trust".

### 6. Firewall and platforms

Fixed TCP port 8737; busy is an error, not another port. Sonora never changes
a firewall. The user guide gives the ufw and firewalld rules, restricted to
the local subnet, and mentions Wi-Fi client isolation. Windows is out of
scope: the target is not built and the menu row is hidden when the helper is
absent.

### 7. Implementation notes (2026-12-08, with the code)

- **QR encoder.** The vendored `qrcodegen` was not fetched: the
  implementation ran without access to the upstream source. A purpose-built
  encoder of about 350 lines (byte mode, level M, versions 1 to 10, mask
  chosen by the standard's penalty rules) replaces it, with no licence to
  carry. Swapping in `qrcodegen` later changes `qr_code.cpp` only.
- **One thread.** The tap's ring is drained, converted and fanned out by the
  helper's single `poll()` loop (10 ms turns) instead of a pump thread; the
  JACK callback is the only other thread. Nothing in that loop blocks on a
  phone: every socket is non-blocking.
- **ADR-0332 exception.** `tools/check-deps.sh` scans `phone/` and allows
  `<sys/socket.h>`, `<netinet/*>` and `<arpa/inet.h>` in `phone/app` only;
  TLS, HTTP libraries and DNS stay forbidden everywhere.
- **Play and stop replies.** POST `/play` and `/stop` send the command and
  answer with the current `/state` line at once, without waiting for the
  engine's reply; the page sees the outcome on its next state poll (1 s).

### 8. Amendment (2026-12-08): the page manages itself

Asked for by the owner after using the first build.

- **Delay is calculated, then held; stability comes first** (revised after
  the owner's first try on a phone, where about 44 ms stayed queued and it
  broke up). Automatic starts at 200 ms, measures arrival lateness for 3 s and
  can only raise the value (99th percentile plus one block plus 60 ms), at
  most 1 s. Low, Medium and High are 120, 250 and 500 ms. No choice goes below
  four times the audio context's `baseLatency`. Every underrun adds 100 ms,
  the first one included, and it comes down only on a new connection or a new
  choice. Audio is scheduled in blocks of at least 40 ms. There is no speed
  change; audio is cut, with a 4 ms crossfade, only when the page stays more
  than 300 ms over the reserve for 5 s, or is over it by more than 1 s.
  `outputLatency` is shown beside the reserve, not added to it: it is after
  the schedule and cannot cause an underrun.
- **The phone's own sample rate.** The audio context is not given one; the
  page converts. `navigator.audioSession.type = 'playback'` is set where it
  exists, so an iPhone's silent switch does not mute the page.
- **One `/state` request at a time**, aborted after 3 s; a reply older than
  one already shown is dropped; polling stops once the address is dead.
- **Server delay.** Blocks of 256 frames (were 1024), a 5 ms loop (was 10),
  `TCP_NODELAY` and a 32 KiB send buffer on the stream.
- **Meters.** BS.1770 short-term and integrated loudness and sample peak,
  computed in the page from the received samples.
- **App style.** Full screen is asked for on the first tap anywhere, before
  that tap does anything else; where a page cannot have it (iPhone Safari) one
  line says to use "Add to Home Screen". A web app manifest and icon on two
  more GET routes (`manifest-src 'self'` added to the policy). No HTTPS.
- **The token persists** (replaces "new on every switch-on" in section 5 and
  reverses the rejected alternative below): a home-screen shortcut is useless
  if the address changes. It is kept in
  `$XDG_CONFIG_HOME/sonora/phone-token`, mode 0600; a file others could read,
  or that is not a token, is replaced. "New address" in the window writes
  `NEW-ADDRESS` to the helper's stdin: new token, every connection dropped,
  `READY` again. The cost is the one the alternative named: a phone that ever
  had the address can listen again while the switch is on, until "New
  address". The switch is still off at every launch.

### 9. Amendment (2026-12-08): one pulled output, a deep queue, stats

Two rounds of tuning section 8 left the owner's iPhone stuttering over home
Wi-Fi even on High, while the helper's `/pcm` was measured clean and real
time for 90 s and a desktop Chrome probe saw no gaps. Wi-Fi to the phone
showed about 2 % TCP retransmits (RTO about 220 ms). The mechanism changes;
this replaces the delay and scheduling bullets of section 8.

- **Playback is pulled, not scheduled.** The page writes the stream into a
  ring (10 s) and one `ScriptProcessorNode` of 4096 frames pulls from it.
  Deprecated, but the only continuous output an iPhone gives a plain-HTTP
  page (`AudioWorklet` needs a secure context). The reader converts stream
  rate to the context's rate continuously (linear, the position carries
  across callbacks), so there are no block seams and no per-block sources.
  The context still gets no `sampleRate`; `audioSession.type` stays
  `playback`.
- **Prebuffer, always.** Nothing plays until the reserve is full, at the
  start and after every underrun: an underrun fades out (256 frames), plays
  silence until the reserve is full again, then fades in. Never a drip of
  fragments.
- **Reserves.** Automatic 1 s, plus 0.5 s at each underrun, up to 3 s, kept
  across reconnections for the page's life. Low 0.5 s, Medium 1 s, High 2 s,
  fixed. A new choice takes effect at once, downwards by a crossfaded cut.
- **Drift.** The smoothed reserve (4 s) steers the read rate by at most
  0.2 % (about 3.5 cents); a backlog more than 0.5 s over the reserve, as a
  long stall leaves behind, is cut once with a 256-frame crossfade.
- **Main thread.** The audio callback shares it with the page on WebKit:
  meters repaint at 20 Hz and the loudness numbers at 4 Hz; no per-sample
  work runs in `requestAnimationFrame`.
- **The helper keeps 4 s per listener** (was about 200 ms): at 48 kHz the
  old queue dropped audio during a 400 ms TCP stall, which is a stutter no
  page reserve can hide. A stall is now delivered late, and the page cuts a
  backlog itself. Sized for 96 kHz (1.5 MB per listener, 4 listeners).
- **Self-report.** While a context exists the page posts one line every 5 s
  to `POST /<token>/stats` (same Host, Origin, token and `X-Sonora` checks as
  the transport): phase, context state, hidden, context and stream rates,
  underruns, silence inserted, cuts, reserve target, min and max, rate
  correction, the largest gap between network reads and between audio
  callbacks, user agent. The parser takes a body only on POST, at most 512
  bytes, one `Content-Length`, nothing past it. The helper replaces anything
  outside printable ASCII, keeps at most one line a second, and appends it
  with a UTC time to `$XDG_CACHE_HOME/sonora/phone-stats.log` (else
  `~/.cache/...`; `--stats-file` overrides), mode 0600, moved to `.1` past
  256 KiB. The write is on the helper's loop, which the audio never waits on.
- **Tests.** `test_buffer.js` simulates jitter, 2 % retransmission holds,
  500 ms stalls, a 2.5 s outage and ±500 ppm drift under node.
  `probe_chrome.js` runs the real page in headless Chrome against a mock
  helper under the same conditions and prints the page's own stats lines.

## Rationale

The engine records; a web server is the last thing that should share its
address space. A crash, a hostile request or a stuck phone costs the helper
and nothing else. C++ lets the helper use the existing client library and the
existing fake engine in tests. The take guard belongs in the engine because
only the control thread sees Record and Stop in one order.

## Consequences

- One more binary in the `.deb`, `iso/staged.list` and the nightly.
- Two commands to carry in the catalogue, `FakeEngine`, conformance and the
  ssp/1 coverage tables; `contracts/CONTRACTS.lock` is regenerated.
- A hand-written HTTP parser on a network port is ours to keep strict.
- The tap adds a node to the audio graph while the switch is on.
- The image has no network configuration or Wi-Fi tooling in its package
  lists; the feature there depends on the machine already having an address.

## Alternatives rejected

- **Ship the Python prototype.** Interpreter and `pipewire-bin` tools as a
  runtime contract, `pw-link` retry loops, a subprocess per state poll, and a
  second implementation of the control protocol or a `sonora-ctl` that the
  image does not stage.
- **Serve from the engine.** Network parsing and extra threads in the process
  that holds the take.
- **Serve from the interface (Qt).** The audio would stall with the UI thread
  or need Qt threads plus a `ui -> drivers` edge, and a server bug takes the
  interface down.
- **Client-side guard only** (read state, then `transport.stop`). Loses the
  race and does not see record-ready.
- **WebRTC or Opus/Icecast.** WebRTC is a large dependency and wants HTTPS
  signalling; `<audio>` streaming buffers seconds. Raw PCM costs about
  1.5 Mbit/s at 48 kHz, which a LAN carries.
- **HTTPS with a self-signed certificate.** Browser warnings teach the owner
  to click through them and add nothing against an attacker who can also
  present one.
- **A persistent token.** A bookmark keeps working, and so does any phone
  that ever saw the QR. (Accepted later with "New address"; section 8.)
- **libqrencode.** Fine licence (LGPL), but a new build and runtime package
  in every image and CI container for two source files' worth of work.

## Unverified

1. Adding or removing the tap node causes no xrun, during a take included.
   Measure: 20 on/off cycles while recording at 64 and 256 frames, count
   xruns and compare the take (researcher, real hardware).
2. A stalled tap client cannot stall the graph beyond one cycle on PipeWire.
   Measure: SIGSTOP the helper during a take, count xruns.
3. End-to-end delay and Wi-Fi dropouts on Android Chrome and iOS Safari
   (streaming `fetch`, 44.1 and 96 kHz buffers).
4. Which pending-take states exist for punch and quick punch beyond
   `record_requested()`: the implementer reads them and tests each.
5. Whether the booted image gets a wired DHCP address (`ip -4 addr`).
