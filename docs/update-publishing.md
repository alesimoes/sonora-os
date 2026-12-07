# Publishing an update (owner)

How a Sonora release becomes visible to the update check (ADR-0344). The
app only reads a small **signed** file; whoever hosts it cannot change what
it says, so any static https host will do.

## Once: the signing key

On your own machine, offline if you can, outside every git checkout:

    tools/update-keygen.sh ~/sonora-keys

It writes `~/sonora-keys/sonora-update.key` (mode 600) and prints the
public key, 64 hex digits. The private key **never** goes into the
repository, CI, a server or a chat. Back it up (an encrypted USB stick); if
it is lost, users can only be moved to a new key by an app release.

Builds trust the public key through CMake:

    -DSONORA_UPDATE_PUBLIC_KEYS=<hex>
    -DSONORA_UPDATE_BASE_URL=https://your.host/sonora

Both are empty by default. Empty means "updates are not configured": the
app never asks anyone anything. The dev channel (`SONORA_CHANNEL=dev`)
never checks either.

## Every release

The first release tag must be `v0.0.2` or higher: untagged builds are versioned
`0.0.1+<commit time>.g<commit>`, which `apt` ranks above a plain `0.0.1`.

1. Build the release packages (`release-packages.yml` or `tools/build-deb.sh`).
2. Stage and sign the manifest:

        tools/publish-update-manifest.sh --out site --version 1.3.0 \
            --deb dist/sonora_1.3.0_amd64.deb \
            --deb-url https://your.host/sonora/pkg/sonora_1.3.0_amd64.deb \
            --notes-url https://your.host/sonora/notes/1.3.0 \
            --min-supported 1.0.0 --days 90 \
            --key ~/sonora-keys/sonora-update.key --expect-pub <hex>

   `--expect-pub` refuses to sign with a key the builds do not trust.
   `--revoked 1.2.1` warns users still on a withdrawn version.
3. Upload `site/stable/manifest.json` and `manifest.json.sig` to
   `<base>/stable/`, and the package to the URL you gave. Upload the package
   first: the manifest pins its size and SHA-256, so a manifest that points
   at a missing file only produces a failed download.
4. Re-sign before `expires` (default 90 days) even without a release:
   past it the app says it cannot confirm it is on the latest version and
   will not install.

To sign a manifest you wrote by hand: `tools/sign-manifest.sh KEY manifest.json`.

## Rotating the key

1. Make the next key (`tools/update-keygen.sh ~/sonora-keys-next`).
2. Release a version built with both keys:
   `-DSONORA_UPDATE_PUBLIC_KEYS=<current>,<next>`, its manifest signed with
   the current key.
3. Once most installs run that version, sign manifests with the next key.
   The version after can drop the old key.

## What the server sees

A GET of `<base>/stable/manifest.json` and `.sig`, `User-Agent:
Sonora-update-check`, `Accept-Language: *`, no cookie, no query, no body,
no version. Your host still sees the address and time of each request; do
not turn on access logs you do not need.

## Administrators

`/etc/sonora/update.conf` with `base_url=<url>` points every user of the
machine at another host; `base_url=` (empty) turns the check off for good.
