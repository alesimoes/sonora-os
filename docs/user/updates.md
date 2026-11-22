# Updates

Sonora can tell you when a new version is out. It is **off** until you say
otherwise: the first time Sonora starts, a small notice asks; until you
answer, nothing goes on the network.

Preferences > Updates has three choices:

- **Off**: no connection at all. "Check now" in Setup > About Sonora still
  checks once, because you asked.
- **Tell me**: one check when Sonora starts.
- **Download in the background**: the same, and the new package is
  downloaded and checked against its signature.

Sonora never installs anything without your click, and not while it is
recording, playing, or has unsaved changes. (Installing from inside Sonora
comes in a later version; for now the About window shows where the checked
package is.)

## Privacy

A check asks the update server for one small signed file. Nothing about
you, this computer, your sessions or even your Sonora version is sent. The
server inevitably sees your network address and the time.

## Trust

The file is signed with the Sonora release key; anything that does not
verify is ignored, and a download whose size or digest differs from the
signed file is deleted. An expired file is shown as "cannot confirm this is
the latest" and nothing installs from it.
