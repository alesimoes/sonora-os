# Waves and UAD plug-ins on Sonora: what is public, what Sonora does, how to test

Date: 2026-11-20. Owner request: "we need to know how to integrate with Waves
and UAD plug-ins."

Evidence labels used on every claim:

- **vendor-stated**: on a vendor's own page, manual or staff post.
- **community-reported**: a forum post, an issue or bug tracker, a third party.
- **read-in-tree**: read in Sonora's source on 2026-11-20 (not run).
- **unverified**: nobody has shown it, or we could not read the source.

**Nothing in this note was measured here.** No Waves or UA binary was run, no
Wine was started, and no hardware was touched. Every Sonora statement is from
reading the tree. The test that would measure it is in section 7.

Rules that bind this note (CLAUDE.md, ADR-0004, ADR-0017): published formats,
free software and already-published results only. No decompiling, no
reverse-engineering, and no circumvention of licensing or copy protection. See
section 6 for the two places where the question brushes against that line.

All URLs were read on 2026-11-20 unless stated. Post dates are the posters'.

## 1. Verdict in four lines

- **Waves**: no Linux build, none planned (community-relayed). It can work as a
  Windows VST3 through yabridge+Wine. Community reports are mixed. The
  riskiest steps are installing and activating Waves Central under Wine, and
  stability (yabridge's own README warns against Waves V13 VST3). Possible, not
  supported by anyone, to be measured.
- **UAD hardware DSP plug-ins (UAD-2, Apollo)**: not possible on Sonora. The
  plug-in is a front end to DSP on UA hardware, driven by UA's macOS/Windows
  driver. There is no vendor Linux driver. A third-party GPL project exists
  (Open Apollo, 2026), experimental, built by reverse engineering, and not
  usable with the owner's UMC1820 anyway.
- **UA native plug-ins (UADx, UAD Spark)**: Windows/macOS only (vendor). No
  report that they run under yabridge was found. Authorisation goes through UA
  Connect and iLok. Unknown, untested.
- **Owner's interface**: the UMC1820 is class-compliant and already
  Sonora's target. It has no DSP, so it has nothing to do with UAD.

## 2. Waves

### 2.1 Formats and the shell

- Waves ships VST3, AU and AAX. **VST2 is not supported from V15**; for V14 and
  earlier Waves recommends VST3. Windows 10 22H2 / 11 and macOS only; the
  requirements page does not mention Linux or Wine. [vendor-stated]
  <https://www.waves.com/support/how-to-use-waves-plugins-when-using-custom-vst-folder>,
  <https://www.waves.com/support/tech-specs/system-requirements> (current
  version on the page: V17).
- **WaveShell**: the host never sees the individual plug-ins as files. A
  WaveShell is put in the host's plug-in folder and "connects your host
  application to the plugins as a software gateway". The plug-in files live in
  a separate Waves folder and "should not be moved". Windows VST3 shells
  go to `C:\Program Files\Common Files\VST3`; the file name carries the version,
  for example `WaveShell1-VST3 15.0_x64.vst3` (name as quoted in the Renoise
  report below). Copies are kept in a `WaveShells V<n>` folder; after every
  Waves Central install or update the shell must be copied again into a custom
  folder. [vendor-stated, same Waves page]
- **How a host sees a shell: one module, many classes.** The VST3 module
  architecture allows it: "the factory can create any number of classes, so one
  component library can contain multiple components of any type"
  <https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/VST+Module+Architecture/Index.html>
  [vendor-stated, Steinberg]. A JUCE forum post describes a host reading
  `countClasses()` on the shell and finding the plug-ins there
  <https://forum.juce.com/t/waveshell-fails-to-scan-in-audiopluginhost-on-windows/47772>
  (2021-09-10) [community-reported].
- **How many classes a shell holds, and which shells exist**: not found in
  any public source. [unverified]
- **Licence state changes the class list.** On Windows the same JUCE poster
  found `numClasses` 0 until the licences were activated in Waves Central:
  "the reason for this was a licensing issue" (2021-09-13)
  [community-reported]. So the catalog depends on the activation state.
- Class names and ids Waves puts in the factory: not published. [unverified]

### 2.2 Licensing

- Licences are activated from Waves Central to a target device: the computer,
  or a USB flash drive. For offline use you activate to a USB drive on an
  internet-connected computer; "the USB flash drive ... must remain connected
  to the offline computer"; the drive must be exFAT. The licences are not part
  of the offline installer. V14 and later plug-ins run in demo mode without a
  licence; V13 and earlier do not run without one. [vendor-stated]
  <https://www.waves.com/support/install-activate-products-on-offline-computers>
- Current-version licences activate older versions (V9 and above) if the
  product exists in that version; V15 can be activated by perpetual or Waves
  Creative Access licences. [vendor-stated]
  <https://www.waves.com/support/how-to-install-waves-v15> (2025-06-23).
- The activator **runs under Wine only with friction**, community-reported:
  - Waves Central under Wine needed Windows PowerShell for Wine installed;
    "then it just works", plugins through yabridge (2024-04-22).
  - Waves Central 13.0.1 worked, 13.4.1 could not see attached disks or USB
    drives, so authorisation failed (2022-12-27). A different poster: Wine
    "does not work" (2022-04-03); yabridge "sort of works but isn't stable
    enough" (2022-10-24).
    <https://forum.waves.com/t/waves-central-native-linux-support/2782>
  - WineHQ bugs about Waves Central: 47252 (stops working on Wine Staging 4.8,
    2019), 45506 (plug-in install broke between Staging 3.10 and 3.13, 2018),
    56619 (crashes at startup on Wine 9.7, filed 2024-04-28, UNCONFIRMED,
    cause not found). Titles and states as shown on the list archive.
    <https://list.winehq.org/hyperkitty/list/wine-bugs@list.winehq.org/thread/OE5NOX5ABJ7XPGOGJG6VY6RBMCHWYHZX/>
    [community-reported]
- Waves staff's position on Linux: the only trace is a user relaying that
  customer service "aren't planning a release for Linux" (2024-07-29). No staff
  post in the thread. [community-reported, second-hand]
  <https://forum.waves.com/t/linux-support-wine-maintenance/9462>. A staff
  statement that Wine is supported or unsupported was not found.
- Does it matter that licences are per machine? A licence activated inside one
  Wine prefix is tied to what Waves Central sees there. Moving a prefix or
  licence files between machines is **not** something this project will test
  or recommend: it would be working around the activation. Activate on the
  machine and in the prefix where the plug-ins will run, as the vendor
  documents. [policy, ADR-0004]

### 2.3 Linux/Wine status per plug-in family

No per-family table exists publicly. The only family-level statements found:

- yabridge's README, under caveats: "Waves V13 VST3 plugins have memory issues,
  at least under Wine", and "If you can avoid Waves, that would be for the
  best." <https://github.com/robbert-vdh/yabridge/blob/master/README.md>
  [community-reported, maintainer's README]. The page also says iZotope
  plug-ins cannot be authorised because of missing `crypt32` functionality in
  Wine; it names no other DRM.
- An Ardour forum post quotes the same warning and adds that Waves plug-ins
  can be placed on a track but their removal can freeze the host
  [community-reported, search snippet; page not re-read]. Treat as a lead.
- Ardour user: "latest wine staging and linVST, the entire waves bundle is
  fully functional" (a bridge other than yabridge; date not read).
  [community-reported, snippet; weak]
- Waves forum, 2026-01-06 (silventar) suggests Wine/yabridge as the workaround
  [community-reported].
- Per family (L-series, SSL, Abbey Road, Clarity Vx, StudioRack...): no source.
  [unverified]

### 2.4 Editor (GUI) under yabridge

- yabridge upstream is tested on Wine Staging 9.21. Its README says Wine 9.22
  and 10.x "currently don't work with yabridge 5.1.1". The problem is
  editor embedding: windows offset from the pointer, DPI cropping, popup menus
  vanishing. Issue 409 (opened 2025-03-01, still open) tracks a new approach;
  reports vary by host and plug-in, some good on yabridge 5.1.1-54 with
  Wine 11.15 and a 5.1.2 alpha with Wine Staging 11.21.
  <https://github.com/robbert-vdh/yabridge/issues/409> [community-reported]
- Sonora's pin is yabridge 5.1.1 with Wine 10.0 (ADR-0017 Y1, read-in-tree).
  That is the combination the README lists as broken for editors. ADR-0017
  measured the audio path only, with Sonora's own test plug-in, which has no
  editor under Wine.
- Sonora's host attaches the editor as an X11 embed into its own toplevel
  (`plugins/host/src/vst3_host.cpp`, `createView` ... `attached(...,
  kPlatformTypeX11EmbedWindowID)`, read-in-tree). That is the embed route
  yabridge implements, so it is the route that suffers from the above. No
  bridged editor has been opened from Sonora. [unverified]
- Waves GUIs under yabridge specifically: a user reported "badly scaled UI
  dialogs" with Waves shells on Wine 9.18 (2024-10-02)
  <https://forum.renoise.com/t/linux-vst3-plugins-with-dots-in-so-name-fail-to-scan-e-g-waveshell1-vst3-15-0-x64-vst3/74085>
  [community-reported].

### 2.5 Latency and PDC

- Waves publishes plug-in latency in samples per rate, for example Abbey Road
  Chambers 101 samples at 44.1/48 kHz and 33 at 88.2/96; Silk Vocal 1087 at
  48 kHz (Live mode 64). Some plug-ins say "Latency is not reported to
  host/DAW": Abbey Road Studio 3, 800-1500 samples.
  <https://www.waves.com/support/tech-specs/plugin-latency> [vendor-stated]
- Consequence for Sonora: a plug-in that adds latency without reporting it
  breaks PDC (alignment) silently. Sonora's host reads latency after four
  silent blocks (`brain/research/plugin-host-vst3.md`, finding 1) and the
  engine's PDC uses what is reported. A not-reported delay cannot be
  compensated and is audible as a phase shift between tracks. Nothing is done
  about it today. [read-in-tree]
- Whether a bridged plug-in's reported latency passes yabridge unchanged:
  not found in yabridge docs; the ADR-0017 pass-through test used a plug-in
  with no latency. [unverified]
- The extra bridge hop itself: p50 161 us, p99 598 us per block round trip
  against 58/250 us native, in a container, one mono pass-through plug-in
  (ADR-0017 Y5, **measured 2026-10-25, not appliance figures**).

### 2.6 CPU

- Waves does not publish CPU figures per plug-in. [unverified]
- The README's memory-issue warning (2.3) is the only stability statement.
- The appliance sign-off (ADR-0139) budgets 2000 us per 128-frame block at 48
  kHz and has not been run (`brain/research/yabridge-signoff-result.md`).

## 3. UAD

### 3.1 UAD-2 and Apollo hardware DSP plug-ins

- The UAD System Manual (UAD Software v11, manual version 250826) describes a
  host computer "that runs an operating system (macOS or Windows)". UAD
  drivers are "the low-level system software files" that tell the OS how to
  talk to the UAD hardware; each family (UAD-2 or Apollo) has its own set. The
  system requirements list Thunderbolt Mac and Windows, USB Windows only, and
  PCIe cards on Mac and Windows. Linux does not appear. [vendor-stated]
  <https://media.uaudio.com/support/manuals/UAD2/UAD+System+Manual+250826.pdf>
  (read as PDF text: sections "UAD Drivers", "System Requirements").
- The plug-in in the DAW is a front end: the manual describes the driver as the
  "middleman between the host application and the UAD hardware"; Apollo adds a
  Console application for Realtime UAD Processing at "near-zero latency,
  regardless of the DAW's I/O buffer size". UAD plug-in latency depends on the
  I/O buffer and is shown in the control panel. [vendor-stated, same manual]
- **There is no Linux driver from UA.** UA's forum thread shows users asking
  and staff only pointing to support; I could not read it (HTTP 403 on
  <https://uadforum.com/general-discussion/4020-i-need-linux-drivers-5.html>).
  The only evidence is community: "UAD will not work under Linux"
  (Ardour forum, 2020-03-22)
  <https://discourse.ardour.org/t/ardour-with-uad-apollo/103017>, and Paul
  Davis on the Apollo Twin: even as a USB audio class device "there is no
  support for any of the DSP functionality from Linux" (2017-08-10)
  <https://discourse.ardour.org/t/anyone-using-apollo-twin-mk-ii-on-linux/88727>
  [community-reported]. A UA statement that Linux will not be supported was
  not found. [unverified]
- Wine cannot stand in: the driver talks to PCIe/Thunderbolt hardware from
  kernel space, and no source shows UA's Windows driver running under Wine.
  [unverified; no source either way]

### 3.2 UAD Spark and UA native (UADx) plug-ins

- UADx plug-ins run on the computer's CPU, no hardware. Requirements: Windows
  10/11 64-bit and macOS, Intel/AMD/Apple silicon, free UA Connect app, a free
  iLok account, VST3/AU/AAX64 host; Boot Camp and Hackintosh are not
  supported; operating systems not listed are untested and unsupported.
  [vendor-stated, via search result excerpt of
  <https://help.uaudio.com/hc/en-us/articles/5172379808276-UAD-Native-Plug-ins-UADx-and-UAD-Spark-Studio-System-Requirements>;
  our fetch got HTTP 403, so the page itself was **not** read]
- Authorisation is through UA Connect, not the hardware control panel; Spark is
  licensed by iLok Cloud or iLok USB, and UADx perpetual licences are
  machine licences, up to three locations. [vendor-stated, same limitation:
  excerpts of help.uaudio.com articles 5085235532052 and 35180558198548 that
  we could not open]
- UA Connect under Wine: WineHQ bug 56860 (Wine Staging 9.11): "Plugin / App
  downloads fails due to missing tar utility"; later marked ABANDONED after
  the reporter said a later Staging worked
  <https://list.winehq.org/hyperkitty/list/wine-bugs@list.winehq.org/thread/BAHU74TLHGDAZEPF7FU5RAPSWLVT3XUI/>
  [community-reported, final status from a search excerpt]. A report of UADx
  plug-ins actually loading through yabridge: **none found**. [unverified]
- A Gearspace list says iLok works under Wine and authorises plug-ins from
  other makers (page returned 403; excerpt only) [community-reported, weak]
  <https://gearspace.com/threads/linux-compatible-hardware-software-plugins.1449241/>

### 3.3 Apollo as an audio interface on Linux

- Apollo is **not** a plain class-compliant interface. UA documents Apollo as
  its own driver family (3.1). Older community consensus: unusable on Linux
  (r/linuxaudio interface list, 2022; Ardour forum 2017).
  [community-reported]
- **Open Apollo** (2026): a GPL-2.0 Linux driver for Apollo Thunderbolt and USB
  models. README: "experimental", "not yet ready for production use"; verified
  by owners only on x4, x8p and Twin X Gen 2 (partial), Apollo Solo USB
  verified; Twin USB "Needs Testing"; Thunderbolt 2 models unsupported. It
  works on capture and playback and on the Apollo's DSP mixing, with "not much
  control yet". It "ships no Universal Audio files": setup extracts DSP
  programs and firmware from an existing UAD install (Windows partition, VM,
  Wine prefix). Its README says it was "built by reverse engineering the
  hardware and drivers for interoperability". UAD plug-in windows "open but
  don't change the sound" without its experimental plug-in hosting.
  <https://github.com/rolotrealanis98/open-apollo>,
  <https://librearts.org/2026/04/introducing-open-apollo/> (2026-04-13)
  [community-reported; README claims, not tested].
- The UA Console app does not exist for Linux (no source says otherwise).
  [unverified: absence of evidence]
- The owner's interface is the Behringer UMC1820, USB audio class compliant,
  `snd-usb-audio` (`brain/research/umc1820-profile.md`; from published
  `alsa-info`, **not measured on a unit**). It has no DSP and no Console.

## 4. What Sonora does today (read-in-tree, not run)

- Scan roots include `~/.vst3`, so `~/.vst3/yabridge` is scanned; a bundle with
  a Windows module and yabridge's chainloader is marked `"bridge":"yabridge"`
  and shown as "Windows (Wine)" (ADR-0017 Y2, `plugins/host/src/vst3_host.cpp`
  `Vst3World::bridge_of`).
- **A shell is listed as one entry per class.** `Vst3World::describe_bundle`
  (`vst3_host.cpp` around line 1758) walks every class of the module and
  describes each with category exactly `kVstAudioEffectClass` ("Audio Module
  Class"): it creates the class, starts it, and runs `settle` (four silent
  blocks). Classes of another category (instruments, per the note in
  `plugin-host-vst3.md`) are skipped. Resolving a plug-in is by class id
  (`module_for`, line 866). The picker therefore shows each class of a
  shell as its own plug-in, with the "Windows (Wine)" tag, if the shell
  exposes them as audio effect classes. Whether Waves' shell does:
  [unverified].
- The scan of one bundle is one child with a 120 s limit
  (`--scan-timeout`, default in `plugins/host/src/main.cpp`; ADR-0017 Y4: a
  class that hangs costs itself and the rest of its bundle). Native: LSP's 184
  classes take 19.9 s (`plugin-host-vst3.md`). Under Wine the per-class cost
  of a Waves class is unknown. A shell of a few hundred classes at over 0.4 s
  each would pass 120 s and lose the tail of the list. [unverified]
- Bundle file names with extra dots (`WaveShell1-VST3 15.0_x64.vst3`) broke
  Renoise because the Steinberg SDK's `module_linux.cpp` cut the stem at the
  first dot (Steinberg SDK issue 73, 2024-10-02) [community-reported]. Sonora
  builds the binary name with `std::filesystem::path::stem()` (`vst3_host.cpp`,
  `bridge_of` and `load`), which drops only the last extension, so the name
  maps to `WaveShell1-VST3 15.0_x64.so`, the name yabridgectl wrote in that
  report. Sonora is **not** expected to hit that bug. [read-in-tree; not run
  with such a bundle]
- Catalog freshness: the bundle fingerprint follows symlinks into the Wine
  prefix (`plugin_catalog_cache.cpp`, `fingerprint_bundle`), so a Waves update
  re-scans the bundle. A licence activation changes **no file in the bundle**,
  and a rescan "runs what it blocked again" without re-enumerating an
  unchanged bundle (`plugin_scanner.cpp` around line 812). If Waves lists more
  classes after activation (2.1), Sonora may keep the old list. [read-in-tree;
  effect unverified]
- Editors: hosted as an X11 embed; no bridged editor tested (2.4).
- Hardware inserts: Sonora has no send-out/return-in insert feature and no ADR
  for one (`grep` of `brain/` and `planning/BACKLOG.md` for "hardware insert"
  returns nothing; ADR-0060 and ADR-0273 cover hardware outputs only).
- The sign-off gating the offer of bridged plug-ins (ADR-0139) has not run:
  `brain/research/yabridge-signoff-result.md` says "not run".

## 5. Options, ranked by effort and risk

| | Option | Effort | Risk | Gives |
|---|---|---|---|---|
| a | yabridge + Wine for **Waves** (and UADx if it works): the path ADR-0017 already built | Test: 1 day owner. Code: S-M, see below | Medium-high: Waves Central under Wine, stability, editors on Wine 10, licence behaviour | Waves effects as inserts |
| b | **Second Windows/macOS computer** for UAD hardware (and Waves if wanted), Sonora as the recorder; analogue or digital through-path via the interface | No Sonora code for a tracking-only use; hardware inserts need a new feature (an ADR) | Low technical risk; latency of a converter round trip; owner's workflow cost | Real UAD DSP in the chain; recording stays on Sonora |
| c | Not supported; document it | Docs only | None | Honest scope |

Recommendation: do the owner test (section 7) of (a) with **one** Waves
plug-in before any code. Decide on the result. Keep (c) as the written answer
for UAD-2/Apollo plug-ins in any case: there is no software route that stays
inside the rules. (b) is the only way to the vendor DSP.

Code changes (a) would need, each only if the test shows the problem:

1. **Per-class scan budget for a big shell.** Either scale the bundle's scan
   limit with `countClasses()`, or resume a cut scan from the next class
   index so the tail is not lost. Owner: plugin-engineer, plugin host scan,
   M, risk med (changes `describe_bundle`, `--list`, the scanner's record).
2. **Re-enumerate a bridged bundle after Waves activation**: a rescan that
   ignores the fingerprint for `bridge:yabridge` bundles, or a button
   "Rescan Windows plug-ins". S-M, risk low.
3. **Group the picker by shell** if hundreds of classes flood the list: the
   picker already has groups (ADR-0249); a shell name is the bundle name.
   S-M, risk low.
4. **Unreported latency**: nothing Sonora can detect from the plug-in itself;
   a per-insert manual latency override is a model change. Only if a test
   shows a plug-in that lies (Waves documents some). M, risk high (touches PDC).
5. **Editor under Wine 10**: depends on yabridge upstream (issue 409); the
   pin stays until a release exists (ADR-0017 Y1). No Sonora code.

Nothing in these touches licensing: the plug-ins run as the vendor made them
and Sonora patches, emulates and bypasses nothing (ADR-0017 Y4).

## 6. What would cross the project line

- Reverse-engineering UA's driver, firmware or protocol, or Waves'
  licence system: out of scope. Not done and not proposed.
- Open Apollo is a published free-licence (GPL-2.0) reverse-engineering result,
  which ADR-0004 allows us to **read about**. We do **not** recommend adopting
  it: it needs UA's firmware copied from UA's own install, it is experimental,
  and it supports UA's interface, which the owner does not own. If the owner
  buys an Apollo later, that is a separate decision with its own ADR.
- Moving licences between machines or prefixes, or any trick to keep a plug-in
  running without its activation: out of scope.

## 7. Owner test: one Waves plug-in on the appliance

Goal: answer the questions in 7.2 with numbers and screenshots-in-words. The
image already has Wine 10.0 and yabridge 5.1.1
(`brain/research/yabridge-packaging.md`). Do not use the owner's live session:
use a throw-away session on the appliance with the UMC1820 attached. Do not
test while a take matters.

### 7.1 Steps

1. Record the machine: `uname -r`, `wine --version`, `yabridgectl --version`,
   `ulimit -r`, `ulimit -l`, the engine's quantum and rate (128 / 48000).
2. Waves account: sign in on the Waves site, check that the one plug-in you
   will test is licensed to the account. Pick a small one (an EQ or
   compressor), not a Live/Abbey Road one. Write down its name and version.
3. Install Waves Central **inside the prefix the scanner uses** (`~/.wine`,
   `brain/research/yabridge-packaging.md`). The Windows installer comes from
   the Waves site: `WINEPREFIX=~/.wine wine /path/to/WavesCentral-Installer.exe`.
   If it fails to start or to see the account, note the exact message and
   stop; do not use workarounds that alter licences. Known community
   workaround, install Windows PowerShell into the prefix
   (`winetricks powershell`) and retry [community-reported, 2.2].
4. In Waves Central: sign in, install the **one** plug-in (and the shell it
   needs), activate its licence to this computer. Write down whether the
   activation completed, and whether Central needed the internet only once.
5. Find the shell: `find ~/.wine -iname 'WaveShell*.vst3'`. Count the shells
   and write the file names, dots included.
6. `sonora-windows-plugins --check`, then `sonora-windows-plugins` (it adds
   `~/Windows-Plugins` and the prefix's `Common Files/VST3`, then syncs). If
   the shell is elsewhere, `sonora-windows-plugins <folder>`.
7. `ls ~/.vst3/yabridge`; look at the shell's bundle: `ls -l
   ~/.vst3/yabridge/WaveShell*/Contents/*`.
8. Scan: `time sonora-plugin-host --list --json | grep -c '"uri"'` for the
   shell's bundle, or the in-app rescan; then count entries whose bundle is
   the shell. Note: how many classes, how long, how many "scan hung / killed
   after 120 s", and whether the plug-in you licensed is there.
9. In Sonora: open a throw-away session, 128 frames, 48 kHz, one track with
   a 1 kHz tone or a recording, insert the Waves plug-in from the picker
   ("Windows (Wine)" tag expected).
10. Look at: the reported latency of the insert; an A/B null test with the
    plug-in bypassed and a delay by the reported latency; xruns
    (`journalctl -u sonora-session -b | grep -i xrun`); CPU
    (`top -H -p $(pgrep -f yabridge-host)`); RT threads
    (`ps -eLo cls,rtprio,comm | grep -i -E 'wine|yabridge'`).
11. Open the editor. Move a knob. Open a popup. Close it. Reopen it.
    Note the pointer offset, scale, black window, freeze.
12. Save, close, reopen the session. Does the plug-in come back, with its
    setting? Remove the plug-in from the insert while the transport plays
    (the Ardour report says removal can freeze the host).
13. Run the sign-off only if 8-12 pass:
    `tools/signoff-yabridge.sh --host ... --plugin <the bundle> --blocks
    225000` (ADR-0139; commands in `yabridge-packaging.md`).
14. Stop Wine when done: `wineserver -k`.

### 7.2 Questions the test must answer (a "yes/no/number" for each)

1. Did Waves Central install and start under the appliance's Wine 10.0? Which
   message if not?
2. Did the licence activate? Does the plug-in need Central running, or the
   internet, to load later (demo mode vs licensed)?
3. How many shells did the install create, and how many classes does each
   hold? How many does Sonora list, and are they all "Audio Module Class"?
4. How long did the scan of the shell take; did it stay under 120 s; did the
   licensed plug-in appear? After activation, did a rescan show new classes
   (section 4, catalog freshness)?
5. What latency does the plug-in report in Sonora; does it match Waves'
   published table (2.5); does the null test agree?
6. Round trip p99.9 below 2000 us at 128 frames (ADR-0139 criterion 1); zero
   dropped blocks in 10 min; any xrun in the engine?
7. Do Wine's audio threads get an RT class (ADR-0139 criterion 4)?
8. Does the editor open, accept the mouse at the right position, and close
   without taking the host with it? On Wine 10.0 with yabridge 5.1.1?
9. Does the session reload with the plug-in and its state? What does Sonora
   show if the Waves licence is missing (blocked, refused, demo)?
10. When the plug-in crashes or is killed (`pkill -f yabridge-host`), does
    the engine keep recording? (ADR-0017 Y4 predicts it does.)
11. CPU: percent of one core for the plug-in at 128 frames, idle and playing.

A "no" to 1, 2 or 6 ends option (a) for that plug-in family. A "no" to 8 means
(a) is usable without the editor only if the plug-in can be driven from
presets; record it as such.

## 8. Open questions

- Does Waves Central run in Wine 10.0 from Debian trixie? Reports are on
  Staging and older versions; no 10.0 report found.
- Number of classes in Waves' VST3 shells, and whether they are all audio
  effect classes. Not public.
- Does the licence state (activated or demo) change the class list in the
  Linux/Wine case, as it did on Windows (2.1)?
- Does yabridge pass Waves' latency through, and do the plug-ins that do not
  report latency matter for the owner's use?
- Is there any report of UADx plug-ins loading through yabridge? None found.
- Content of UA's help pages (HTTP 403 for our fetch tool on
  `help.uaudio.com`): the requirements and licence statements in 3.2 come
  from search-result excerpts of them. A person with a browser should read
  articles 5172379808276, 5085235532052 and 35180558198548 and confirm.
- UA's official position on Linux (none found).
- The Gearspace thread, UA forum thread and Waves "Linux support" follow-ups
  could not be read in full (403 or paywalled replies).
- Wine's `crypt32` and PACE iLok behaviour for UADx: no source.

## Sources (read 2026-11-20)

- Waves: support pages on custom VST folder, offline activation, V15
  install, plug-in latency, system requirements (URLs above); Waves forum
  threads 9462, 2782, 9499.
- yabridge README and issue 409 (GitHub, above); Renoise forum thread 74085.
- Steinberg VST3 developer portal, VST Module Architecture (above).
- UA: UAD System Manual PDF (above); help.uaudio.com articles (403, via
  excerpts).
- WineHQ bug list archive: 56619, 56860, 47252, 45506.
- Open Apollo: GitHub README and librearts.org post.
- Sonora tree: ADR-0010, ADR-0012, ADR-0017, ADR-0139,
  `brain/research/{plugin-host-vst3,yabridge-packaging,yabridge-signoff-result,umc1820-profile}.md`,
  `plugins/host/src/vst3_host.cpp`, `engine/control/src/plugin_scanner.cpp`,
  `engine/control/src/plugin_catalog_cache.cpp`.
