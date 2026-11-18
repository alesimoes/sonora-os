# Two interfaces on real hardware: the owner's steps (drivers.multi_interface)

Plan `planning/plans/drivers.multi_interface.md` section 0.6 and 12; ADR-0289
"Unverified" and its S5 amendment. Everything below needs two real USB
interfaces (two identical UMC1820) and has **not** been run: the engine side
is tested only on fake devices. Results go back to the coordinator, who
records them under ADR-0289 "Unverified".

Build once (in a checkout of main with the S5 PR merged):

    tools/build-engine.sh            # or the native build; needs libasound headers
    # binaries: build/engine/app/sonora-engine, build/drivers/alsa/sonora-alsa-set-drift

All of steps 2-5 need the cards free of PipeWire:

    systemctl --user stop pipewire.socket pipewire.service wireplumber.service
    # ... the step ...
    systemctl --user start pipewire.socket pipewire.service wireplumber.service

## 1. Unit keys survive reboots and a port swap (5 reboots + 1 swap)

    tools/mi-measure.sh identity          # now
    sudo reboot                           # then again after each boot, 5 times
    tools/mi-measure.sh identity
    # power off, swap the two USB cables between ports, boot
    tools/mi-measure.sh identity
    tools/mi-measure.sh report

Passes when each unit shows one key across the five boots. After the swap:
a unit with a serial keeps its key; without a serial the two keys swap
(expected: the engine then asks again through the Skip dialog).

## 2. Drift and USB jitter, one hour

    tools/mi-measure.sh drift --seconds 3600 --period 128

Prints per follower the drift in ppm against the master and its per-minute
spread, xruns per unit, and each unit's callback-interval histogram.
Passes when drift is within +-100 ppm, its spread stable, xruns 0, and the
worst callback interval under 4 periods (10.7 ms at 128/48 kHz: the ring).

## 3. Loopback latency per unit (cable output 1 -> input 1 on each)

    tools/mi-measure.sh latency --device UMC1820
    tools/mi-measure.sh latency --device UMC1820_1

Ten runs each; passes when each unit's spread is within 1 sample.

## 4. A click recorded on both units, compared in a bounce

    sonora-engine --backend multi --tracks 2 --arm-all --record 20
    # (track 1 on Interface 1 input 1, track 2 on Interface 2 input 1;
    #  one click source split to both inputs)

Then open the session, bounce, and compare the two tracks' click onsets:
passes when they land on the same sample. Arming must be refused with
"Interface 2 is not locked to the clock master yet" for the first seconds.

## 5. Unplug a follower mid-take

During a take with `--backend multi`, pull Interface 2's cable. Passes when
the take continues and is kept, Interface 2's tracks are silent from that
point, and the held notice reads "Interface 2 lost at <time>".

## Also open

- Whether PipeWire can open each unit as its own driver (plan 0.6 row 4):
  if it can, a PipeWire route may replace the ALSA-direct one; until then
  `--backend multi` needs PipeWire stopped.
