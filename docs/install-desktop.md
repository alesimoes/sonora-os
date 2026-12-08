# Install Sonora on a Debian or Ubuntu desktop

This installs the Sonora recording engine and its Qt interface on a desktop you
already run. It does not replace the desktop. For the bootable USB image, see
the ISO instructions in the main README instead.

Sonora is built for amd64. It records through PipeWire (its JACK API); without
PipeWire running there is no audio input to record from. The README describes
the fake backend for trying the interface without one.

## Option 1: the .deb package

Download `sonora_<version>_amd64.deb` from the release page, then:

    sudo apt install ./sonora_<version>_amd64.deb

`apt` resolves the runtime dependencies and also installs `yt-dlp` and `ffmpeg`
(Recommends) for the optional online reference, which stays off until enabled in
Preferences. Skip them with `--no-install-recommends`. Update the downloader with
`sudo apt install --only-upgrade yt-dlp`. The tarball's `install.sh` asks before
installing them (`--with-deps` answers yes). The Windows installer does not carry them. Afterwards "Sonora" appears in the
application menu under Audio, and `sonora` runs from a terminal.

## Option 2: the tarball and install.sh

Unpack the `sonora-<version>-linux-amd64.tar.gz` release tarball, then from
inside it:

    sudo ./install.sh

To install under another prefix (for example `/usr/local`), pass it on:

    sudo ./install.sh --prefix /usr/local

The binaries find their keymaps and plugin host relative to where they are
installed, so any prefix works. `install.sh --help` lists the options that
exist in your version.

## Option 3: build the package from a checkout

`tools/package.sh` makes the same `.deb` and `.tar.gz` CI makes, from your
clone, into `dist/` (with `SHA256SUMS`). `--with-deps` also turns on AAF/.ptx
import and the VST3 host; libaaf and libptformat are not Debian packages, so
that `.deb` carries them in `/usr/lib/sonora` (licences in
`/usr/share/doc/sonora`) and needs nothing extra installed. CI builds on
Debian trixie; on another distro the dependency list in the `.deb` is that distro's.

    tools/package.sh
    sudo apt install ./dist/sonora_*.deb

Before the first release tag the version is
`0.0.1+<commit time, UTC, AAAAMMDDhhmmss>.g<commit>`, so `apt` installs a newer
commit as an upgrade. It comes from the commit, not the clock: rebuilding one
commit, with or without local changes, gives the same version, and `apt` needs
`--reinstall` to replace it.

## Claude Code

The package installs `sonora-agent-tools`, which lets your own Claude Code
operate parts of a running Sonora. It is off unless you start Sonora with a
token: see [connect-claude-code.md](user/connect-claude-code.md).

## Log out and log in again

Installing adds your user to the `audio` group and installs a limits file that
lets members of that group lock memory and run with real-time priority. Group
membership and resource limits are read when a login session starts, so the
change does not reach the session you installed from. Log out of the desktop
and log back in once. A terminal opened from the old session will not see it.

If the installer could not tell which user should join `audio` (for example
when it runs as root with no `SUDO_USER`), it prints the exact `usermod`
command to run yourself:

    sudo usermod -aG audio <your-user>

## Check the memory lock limit

After logging back in, open a terminal and run:

    ulimit -l

It must print `unlimited`. A number instead means the limit is still in force
and the engine will refuse to start without `--no-memlock`. Check the group
membership and the limits file if it does not:

    id -nG | tr ' ' '\n' | grep -x audio
    cat /etc/security/limits.d/95-sonora-audio.conf

The limits file contains the `@audio` lines for `rtprio`, `memlock` and `nice`.

`sonora --no-memlock` starts the engine without the memory lock. It works, but
it is not the setup Sonora is tested with, and recording may glitch under load.

## Uninstall

Installed with the .deb:

    sudo apt remove sonora         # removes the program, keeps the limits file
    sudo apt purge sonora          # also removes the limits file, if unchanged

`purge` removes `/etc/security/limits.d/95-sonora-audio.conf` only when it still
matches what Sonora installed. A file you edited is left alone.

Neither command removes your `audio` group membership or any session or take
data you recorded.

Installed with install.sh:

    sudo ./install.sh --uninstall          # removes the files under the prefix
    sudo ./install.sh --uninstall --purge  # also removes the limits file

Pass the same `--prefix` you installed with. `--purge` leaves the limits file
alone when you edited it, and neither option touches your `audio` group
membership or your sessions.
