# ADR-0290: Desktop install - a CPack .deb plus a thin install.sh

Status: accepted (2026-11-18)

## Summary
Outside the ISO, Sonora installs as one .deb built by CPack from CMake
install() rules (Debian 13, Ubuntu 24.04 LTS and current), and a thin
install.sh for other distros running the same steps. postinst grants the
audio-group RT limits from audio-stack/limits-audio.conf and adds only the
invoking user to `audio`. The launcher refuses to record when memlock is not
unlimited and says how to fix it.

Amendment (2026-12-09): the CI package is built in trixie (Qt 6.8), so it
installs on Debian 13 only; Ubuntu 24.04 (Qt 6.4) is not tested or supported
until a second package is built there.

## Context
The ISO ships RT limits and puts the user in `audio`. A desktop user has
neither: the owner hit memlock 8192 KiB and no `audio` group; the engine fell
back to --no-memlock (page faults on the audio thread = xruns). There was no
package, no install() rules, no install script.

## Decision
1. Format: one binary .deb `sonora` (amd64) via CPack DEB generator from the
   install() rules; same rules feed a tarball (CPack TGZ) carrying install.sh.
2. Layout as in the plan table (FHS, relocatable lookups relative to the exe).
3. postinst: copy limits file to /etc/security/limits.d/95-sonora-audio.conf
   unless an admin-modified one is present; `usermod -aG audio` for
   $SUDO_USER only if set, not root and existing; else for the single active
   logind seat user only if exactly one; otherwise print the command. Never
   loops over users. Prints the re-login notice.
4. postrm purge: remove the limits file if its checksum matches ours. Never
   removes group membership or user data.
5. Launcher check fails loud before the engine starts; --no-memlock is the
   explicit opt-out.
6. Packages build in nightly and on release tags, not in the PR micro gate.

## Rationale
Losing a take is the worst outcome; a silent --no-memlock is exactly that
risk. Debs are what our target users' apt already handles, including deps and
removal. CPack reuses the install() rules so one source of truth feeds the
.deb, the tarball and (later) the ISO.

## Consequences
- Every installed artefact needs an install() rule; new targets must add one.
- The limits file is single-sourced in audio-stack/.
- Group change needs re-login; we cannot avoid it, only say it.
- Depends pinned to distro package names; Ubuntu/Debian name drift handled by
  alternatives in Depends.

## Alternatives rejected
- install.sh only: no dependency resolution, no clean removal, users of
  Debian/Ubuntu expect apt.
- Flatpak/Snap: sandbox blocks rtprio/memlock and PipeWire JACK access needs
  portals we do not control; the RT guarantee is the product.
- Hand-written debian/ (dpkg-buildpackage): second source of file lists that
  drifts from CMake; needs Debian build infra; reconsider for an official
  Debian upload.
- Adding every user in /home to audio: silently edits other accounts.
- Shipping limits as a dpkg conffile: purge semantics fine but admin edits
  prompt on every upgrade; checksum-guarded file is simpler.

## Unverified
- Ubuntu 24.04 vs 25.10 package names for Qt6/pipewire-jack (measure: apt-cache
  policy in both containers, slice T).
- Whether Ubuntu's default `audio` group + pipewire's own rtkit already grants
  enough rtprio without limits.d (researcher: run engine with/without the file
  on stock Ubuntu desktop, report rtprio obtained and xrun counts).
```
