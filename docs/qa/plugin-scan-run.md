# Plugin scan worker: run record on the appliance stick

Record for ADR-0012 Unverified 11 (probe cost and session-open time) and
Unverified 12 (probe I/O against a take on the stick), as ADR-0289 asks.
This file is a checklist and a results table. It holds no measurements yet:
every cell is empty until a run on real stick hardware fills it.

Rules for the run:

- Measure on the stick, booted from the image, not on a dev host.
- Plugins are third-party code. Record the file names and versions the
  scan found; do not copy plugin binaries, presets or sample content into
  this repository (ADR-0004).
- A cell left empty means "not measured". Do not estimate into it.

## 1. Setup

- [ ] Image id (the ISO build id or git commit it was built from): ______
- [ ] Kernel (`uname -r`): ______
- [ ] Stick model (vendor, capacity, USB speed as `lsusb -t`): ______
- [ ] Stick filesystem and mount options: ______
- [ ] Plugin set installed, Debian's: `lsp-plugins-lv2`, `x42-plugins`, other: ______
- [ ] Plugin set installed, yabridge (Windows VST, via Wine): yabridge version ______, bridged plugin count ______
- [ ] Plugin count per format (LV2 bundles, VST3 bundles, yabridge-wrapped VST3): ______
- [ ] Engine started with `XDG_RUNTIME_DIR` isolated from any live engine
- [ ] Page cache state for each cold run noted (`echo 3 > /proc/sys/vm/drop_caches` before, as root, or a reboot)

## 2. Cold and warm time to generation 1 (Unverified 11)

Generation 1 is published once every cached bundle's fingerprint has been
re-checked (ADR-0012 amendment 2026-10-19). Time from engine start to that
publication.

- [ ] Cold run 1, 2, 3 (cache removed, page cache dropped before each)
- [ ] Warm run 1, 2, 3 (cache kept, page cache warm)
- [ ] Per format: LV2 probe wall time for one plugin of each kind (eg-amp, x42-dpl, one LSP plugin)
- [ ] Per format: VST3 probe wall time for one native plugin
- [ ] Per format: yabridge probe wall time (includes the Wine start)
- [ ] Open-to-all-Ready for the session chains (18 chains x 4 plugins), cold and warm, probes serial and capped-parallel
- [ ] Reserved chain-start probe slot respected: a first-boot catalog scan did not consume the 10 s play-wait

## 3. Disk-thread underruns during a scan (Unverified 12)

Record 18 channels to the stick while `--probe` runs against LV2 and VST3
bundles on the same stick.

- [ ] Ring fill high-water mark, no scan, 18 channels recording: ______
- [ ] Ring fill high-water mark, scan running, idle I/O class off: ______
- [ ] Ring fill high-water mark, scan running, idle I/O class on (`ionice -c3`): ______
- [ ] Overrun count (short writes counted by the engine), each of the three runs: ______
- [ ] Take length of each run (seconds): ______
- [ ] Walker and probes at `nice 10` confirmed in effect (`ps -o pid,ni,cls`): ______

## 4. Results table

Fill one row per run. Leave a cell empty when it was not measured.

| Run | Kind | Cache | Page cache | Time to generation 1 (s) | Probe wall time (s) | Overruns | Ring fill high-water | Notes |
|---|---|---|---|---|---|---|---|---|
| 1 | cold | removed | dropped | | | n/a | n/a | |
| 2 | cold | removed | dropped | | | n/a | n/a | |
| 3 | cold | removed | dropped | | | n/a | n/a | |
| 4 | warm | kept | warm | | | n/a | n/a | |
| 5 | warm | kept | warm | | | n/a | n/a | |
| 6 | warm | kept | warm | | | n/a | n/a | |
| 7 | take, no scan | kept | warm | n/a | n/a | | | |
| 8 | take, scan, idle class off | kept | warm | n/a | | | | |
| 9 | take, scan, idle class on | kept | warm | n/a | | | | |

## 5. Sign-off

- [ ] Unverified 11 closed by the rows 1-6 and the open-to-Ready figures
- [ ] Unverified 12 closed by rows 7-9
- [ ] Results pasted with the commands that produced them
- Operator: ______  Date: ______

## Open

- The measurement needs the stick and the operator. Until it is run, both
  Unverified items stay open and the ADR-0289 gate is not passed.
