# sonora-ui

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Normal quit |
| 1 | The interface never ran (engine refused, QML error, refusal page closed) |
| 2 | Bad command line |
| 3 | Unfit display (ADR-0010 section 4): under `--kiosk` the platform is not Wayland. `sonora-ui.service` lists 3 in `RestartPreventExitStatus=`, so the unit fails at once and `OnFailure=` switches the console to tty2 (the terminal UI runs there only from ADR-0010 stage 2; until then tty2 is an empty console). |

## Kiosk

`--kiosk` makes no full-screen request. The window's `app_id` is `sonora-ui`
(`setDesktopFileName`), which the labwc rule in
`iso/config/includes.chroot/usr/share/sonora/labwc/rc.xml` matches to maximize
it and keep it below plugin editors. The first frame logs
`sonora-ui: first frame after N ms` on stderr (journal under the unit).

Not yet done: `sd_notify` READY/WATCHDOG through `common/platform`.

## Loading screen

From process start until the main window draws, `BootSplash`
(`qml/SplashWindow.qml`) shows the artwork (`assets/splash.png`, 1440x860, made
for this project from the owner's own session; it carries the logo and name)
at 960x573, with the version, bar and current step drawn over it. Then
`LoadingOverlay.qml` carries on over the application until the session is
usable, and comes back for an open that takes several frames. Every step is
read from state (`src/loading_progress.h`): the first Snapshot, the catalog's
generation 0 while the engine scans, a rate switch, a Load not yet accepted,
and each active insert's flags in the state block. It leaves on a failed open
(the held notice stays), when the engine stays dead, or on "Continue without
waiting". It sits under every dialog and takes no focus. It is off for
screenshots and `--measure`.

One plug-in host runs a whole strip's chain, so "N of M" moves a chain at a
time and the name shown is the first one still awaited, not necessarily the
one being instantiated. Per-plug-in order needs the engine to report it.
