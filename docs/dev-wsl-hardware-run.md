# tools/dev-wsl.sh: hardware-run checklist (owner's laptop)

The software side of `tools/dev-wsl.sh` is on main (#44 #206 #223 #284 #292 #309).
Five parts remain, and each needs the real laptop, WSLg and the real microphone.
Run them in order from inside the WSL distro, in the repository checkout.
Nothing here changes the code; record what you see in `brain/research/`
(machine, buffer size, xrun count).

Status of the five parts is tracked by the owner, not by this file.

## 1. Ten-minute xrun run

Command:

    tools/dev-wsl.sh measure 600

Expected result: the report written to the state directory (the path is
printed at the end, `also written to ...`) contains

    quantum: stable
    engine: ... xruns=0 ...

`engine: ... xruns=0` is the pass. `quantum: NOT stable` or any
`xruns=` above zero is a finding: keep the report and the tail of
`pipewire.log` from the same state directory.

## 2. Round-trip latency

`measure` already measures it with `jack_iodelay`. Two ways to get a loop:

- Speakers to microphone (needs a working microphone, see part 3):

      tools/dev-wsl.sh measure 60

- Two JACK ports joined by a cable (no microphone needed):

      tools/dev-wsl.sh measure 60 --loop-out PORT --loop-in PORT

Expected result: the `round-trip latency:` line shows a value in milliseconds,
for example `round-trip latency: 12.3 ms`. A line beginning `not measured:`
names the cause (no `jack_iodelay`, no loop ports, or no signal came back).
A loopback tool of its own is not needed.

## 3. Microphone check with a real microphone

Command (speak or clap into the microphone during the four seconds):

    tools/dev-wsl.sh selftest

Expected result: the `levels` section reports a non-silent peak for the take,
and the last line is `selftest passed; the files are in ...`. Before that,
`microphone: ...` lists a capture port. If it says `no microphone node`,
allow the microphone for WSLg in Windows (Settings > Privacy > Microphone) and
run `tools/dev-wsl.sh stop` then retry. A silent take (RDPSource was silent
before) fails the take checks; then try `tools/dev-wsl.sh selftest --tone` to
separate the microphone path from the engine path.

## 4. WSLg PulseAudio stall while the microphone tunnel is linked

Symptom: the speakers stop, and `pipewire.log` in the state directory fills
with overrun lines until the end of the file.

Check the count of overrun lines after a stall:

    grep -c -i overrun "$XDG_RUNTIME_DIR/sonora-dev/pipewire.log"

If the stall reproduces, update WSL and reopen the distro from Windows:

    wsl --update
    wsl --shutdown

Then run `tools/dev-wsl.sh selftest` again. Expected result: no stall, and the
take passes. If the stall still reproduces with WSL updated, open the microphone
tunnel only while recording (start `tools/dev-wsl.sh audio` without the mic and
link it just before `selftest`), and record the result in `brain/research/`.

## 5. Owner records and plays a session

Command:

    tools/dev-wsl.sh run

Record a short take in the engine, stop, and play it back through the speakers.
Expected result: the take is audible on the speakers and the session file
opens again after `tools/dev-wsl.sh stop` and `tools/dev-wsl.sh run`. Then
`tools/dev-wsl.sh stop` ends the engine and the UI.
