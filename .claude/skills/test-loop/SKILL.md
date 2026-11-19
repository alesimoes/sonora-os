---
name: test-loop
description: Pick the cheapest test that can prove the change, and keep test output out of the context. Use before running any test or build in this repository.
---

# Test with the fast loop, prove with the full one

Iterate on the fast loop. Run the full loop once, at the end, before handing
back or opening a PR. Never iterate on the full loop.

| Area changed | Fast loop (iterate) | Full loop (once, at the end) |
|---|---|---|
| `common/`, `contracts/`, `engine/`, `drivers/`, `ui/` (C++ modules, ADR-0007) | `tools/build-engine.sh` (incremental, root CMake + ctest) | + `tools/test-engine-docker.sh` (seconds) |
| `ui/qt` (Qt 6 shell) | `tools/build-ui.sh` (container, ctest incl. the Xvfb pixel test) | + `tools/build-ui.sh --measure` only if measured cost is the point (minutes) |
| `iso/`, `audio-stack/` | inspect the built ISO with `xorriso` in the livebuild container | `tools/build-iso.sh` (about 10 min with cache), then `tools/test-boot-qemu.sh` (about 2 min) |
| `tools/write-usb.sh` | `WRITE_USB_BOOT=0 tools/test-write-usb.sh` (about 2 min, container only) | `tools/test-write-usb.sh` (about 12 min, five QEMU boots) |
| any `tools/*.sh` | `bash -n` on the file | shellcheck as CI runs it (below) |

Shellcheck as CI runs it: Ubuntu 24.04's apt shellcheck (0.9.0); a newer
release flags things CI does not. From the repository root, in Git Bash or
on Linux. `MSYS2_ARG_CONV_EXCL` stops Git Bash rewriting `/mnt`, and
`pwd -W` gives Docker a Windows path, falling back to `pwd` on Linux:

    MSYS2_ARG_CONV_EXCL='*' docker run --rm \
      -v "$(pwd -W 2>/dev/null || pwd):/mnt:ro" -w /mnt ubuntu:24.04 bash -c '
        apt-get update -qq && apt-get install -y -qq shellcheck >/dev/null 2>&1 &&
        shellcheck tools/*.sh iso/auto/config iso/config/hooks/normal/*.hook.chroot &&
        echo SHELLCHECK_OK'

The builds above take the heavy lock (`tools/build-slot.sh`). Never wrap
them in `timeout`: under a tool call a busy lock queues the command detached
and exits 75; collect it with `tools/build-wait.sh` (75 = call again, 70 =
start it again; `.claude/rules/build-lock-and-machine.md`).

Timings were measured on the owner's Windows host with Docker Desktop and
QEMU/WHPX (2026-10-12). Use them to choose; do not quote them as results.

## Output stays out of the context

- Redirect every long run to a file under the ignored `build-*/` directory
  and read back only the verdict:

      mkdir -p build-usb
      tools/test-write-usb.sh > build-usb/run.log 2>&1; echo "exit=$?" >> build-usb/run.log
      grep -E "FAIL|RESULT|TEST (PASS|FAIL)|^exit=" build-usb/run.log

  Open more of the log only when something failed, and then only around it.
- Long runs go in the background; wait with an until-loop on the `exit=` line,
  not with repeated reads.
- Do not edit a file a running test reads. Bash reads scripts as it goes, so
  an edit corrupts the run, and the run has to be thrown away. Finish the
  edits, then run.
- Read big files by line range. `grep -n` first to find the range.

## Leave no disk behind

The owner's laptop runs these tests next to their other projects' Docker.

- A test that creates images or volumes cleans them up, pass or fail: a
  `trap ... EXIT` removes per-run volumes and per-run images, and sparse
  disk images are capped (`tools/test-write-usb-entrypoint.sh`, `sparse`).
- Label everything ours: `docker build --label org.sonora=1`,
  `docker volume create --label org.sonora=1`, names starting `sonora-`,
  `docker run --rm` unless the container must persist. `tools/clean.sh`
  only ever removes what carries the label or the prefix.
- After merging a PR, the coordinator runs the `janitor` agent.

## A result you can report

The verdict line, the count, and the log path, for example
`tools/test-write-usb.sh: 81 ok, 0 FAIL, build-usb/run.log`. If a test could
not run, say so and call the code unverified.
