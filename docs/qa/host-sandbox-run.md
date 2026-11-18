# Hardware run: host sandbox deny-list against the stock plug-in set

Checklist for the run of the sandbox (ADR-0237 amendment); the feature ADR is ADR-0288. The sandbox it exercises is
the amendment of ADR-0237 (2026-11-15): `apply_sandbox()` in
`plugins/host/src/sandbox.h`, called by `plugins/host/src/main.cpp` before any
plug-in loads, with the Linux implementation in
`plugins/host/src/linux/sandbox_linux.cpp`. The run makes no code changes. A
plug-in that is killed or refused is reported as a finding against ADR-0237,
not patched in this document.

The deny-list is default-allow: `ptrace`, `mount`, `umount2`, and `socket`
with `AF_INET` or `AF_INET6` return `EPERM`; a foreign syscall ABI is killed.
A denied call normally returns `EPERM`, which is an error the plug-in should
handle, not a crash. A SIGSYS means the host or a plug-in was killed by the
filter (a foreign syscall ABI, or a path the filter kills); that is the result
this run is looking for, and each one is a finding.

## Before you start

- The appliance image, or a Linux machine that boots the same image. Record
  the image id (the build id printed by the image, not a guess) and the kernel
  (`uname -r`). Both go in every row.
- The stock VST3 and LV2 plug-in set that the owner has licensed or built,
  listed by name and format in the results (not in the repository). Use only
  plug-ins the owner may run; no DRM-bypassed or unlicensed binaries.
- The host built for Linux with the sandbox compiled in (not `sandbox_none.cpp`,
  which is a no-op and reports ok, so it is not a run).
- Isolate the runtime: `export XDG_RUNTIME_DIR=$(mktemp -d)`. Do not run
  against the owner's live engine, its database or its lock directory.
- Keep the host's stderr in a log. The sandbox aborts with `kHostExitUsage`
  and a message on stderr if it cannot apply; record that as a row failure,
  not a skipped row.
- Time sources: note which clock the log timestamps use.

## Checklist

Run each step in order on a fresh host process for every plug-in.

1. Confirm the sandbox is applied: start the host with no plug-in and check
   that stderr reports no sandbox failure and that `NoNewPrivs` is `1` in
   `/proc/<pid>/status`.
2. Confirm the core limit: `RLIMIT_CORE` is `0` (`prlimit -p <pid> -c`).
3. Load the plug-in on an insert and let the host process one block of audio
   through it. Record whether it loads, whether it produces output, and
   whether the host is still alive afterwards.
4. Open the plug-in's editor if it has one (ADR-0088), with the display
   isolated as in `docs/qa/plugin-editor-display-run.md`. An editor that needs
   a denied syscall is a finding for ADR-0237, not a pass.
5. Check the kernel log and the host's exit status for SIGSYS:
   `dmesg | grep -i 'sigsys\|seccomp'` and the wait status of the host
   process. Record `yes` if any SIGSYS was delivered to the host or a child.
6. Unload the plug-in, then drop the host. Record whether the unload was clean.
7. Repeat steps 3 to 6 for each plug-in in the set. Do not reuse a host process
   between plug-ins.

## Results

One row per plug-in. Leave the table empty until the owner or host run fills
it in; do not fill it from a simulation or a CI run.

Columns: `#`, plug-in name, vendor, format (VST3 or LV2), SIGSYS (yes or no),
kernel (`uname -r`), image id, outcome (loaded, produced audio, editor opened,
clean unload) and notes (the log line, or the denied call if one was seen).

| # | Plug-in | Vendor | Format | SIGSYS | Kernel | Image id | Outcome | Notes |
|---|---|---|---|---|---|---|---|---|

## Refusals and limits

- Network is off by default; a plug-in that needs an inet socket is refused
  by design (ADR-0237). Record it; do not open the network to make it pass.
- Pid and net namespaces and read-only filesystem binds are decided and
  deferred, so they are not part of this run.
- A plug-in whose licence or vendor terms forbid this use is left out of the
  table and listed as skipped with the reason, not run.

## Unverified

- This document was written without an appliance image or the stock plug-in
  set at hand. Nothing in the results table has been observed.
- The sandbox amendment (ADR-0237, 2026-11-15) and `sandbox.h` exist on
  `origin/main`, not on the branch this document was written on; the branch
  must be rebased on main before the PR is opened.
