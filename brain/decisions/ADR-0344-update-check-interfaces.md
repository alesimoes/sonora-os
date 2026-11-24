# ADR-0344: Update check - signed manifest, opt-in, interfaces

- Status: Accepted (interfaces); the implementation lands in PR 3 to 6 of
  the plan
- Date: 2026-11-22
- Plan: `planning/plans/app.about_and_update_check.md` (sections 3.3 to 3.8)
- Amends: none. Related: ADR-0035 (apt policy), ADR-0044 (image A/B,
  `sonora-update`), ADR-0101 (no apt updater on the image), ADR-0290 (.deb)
- Protocol: none (nothing on the engine's wire)

## Summary

Sonora may tell the user a newer version exists, and later install it, only
from a **signed static manifest** fetched over HTTPS from a configurable
base URL, and only with consent: the level is **Off** by default and stays
Off until the user answers a first-run question; "Check now" is consent for
that one check. The request is a bare GET (`<base>/<channel>/manifest.json`
and `.sig`, User-Agent `Sonora-update-check`, no query, cookie, body or
version header). Nothing in the manifest is read before its Ed25519
signature passes; a package is used only after its size and SHA-256 match.
Installing always takes a click, never runs while recording, playing or
with unsaved changes, and refuses when that cannot be told. All of it runs
in the interface process; the engine gains no network code. `common/update`
holds the manifest's shape and the injected interfaces (`ManifestSource`,
`PackageFetcher`, `SignatureVerifier`, `FileHasher`, `UpdateApplier`,
`ActivityGate`, `UpdateSettings`, `Clock`) with fakes; no network code.

## Context

The owner asked for an About window with an update check that lets Sonora
update itself, without telemetry. Sonora ships as a .deb (ADR-0290), an
image with its own A/B updater (ADR-0044) and, later, a Windows setup
(ADR-0342). PR #1183 removes the last network client from the app.

## Decision

1. **Where.** The interface process: the fetchers are an edge
   (`QNetworkAccessManager` or libcurl in `ui/qt`), behind
   `ManifestSource`/`PackageFetcher`. `common/update` is neutral (ADR-0008)
   and the engine never links it; `tools/module-deps.allow` gets no engine
   edge.
2. **Manifest** (`sonora/update/manifest.h`). JSON, at most 64 KiB, schema 1:
   `product`, `channel`, `issued`, `expires`, `latest` (`version`,
   `build_id`, `notes_url`, `min_supported`), `revoked`, `artifacts`
   (`kind` deb / windows-installer / image-bundle, `arch`, `url`, `sha256`,
   `size`). An unknown artifact kind is skipped. Rules (slice D): offer only
   a higher semver; the running version in `revoked` is a strong warning;
   past `expires` nothing installs; https only, redirects too.
3. **Trust** (`sonora/update/verify.h`). Detached Ed25519 signature over the
   exact manifest bytes; up to two built-in public keys (current, next),
   the next one announced in a manifest signed by the current. The library
   is slice D's choice (open question 1); the image keeps `gpgv` for its own
   bundles (ADR-0044).
4. **Privacy** (`sonora/update/fetch.h`). Exactly the GET above; the fake
   records every request so a test holds it, and holds zero requests while
   Off. The server inevitably sees the IP and time; Preferences and the docs
   say so.
5. **Consent and gate** (`settings.h`, `apply.h`). Levels Off / Notify /
   Download; `level()` is Off until `asked()`. `may_install()` is true only
   for `Activity::Idle`; `Unknown` is busy. The applier checks the package
   again itself (the .deb helper under pkexec, PR 4).
6. **Base URL.** Build default `SONORA_UPDATE_BASE_URL`, empty until the
   owner picks a host (the check then says "updates not configured");
   overridden by the user's setting and by `/etc/sonora/update.conf`, where
   an empty value disables it for good.

## Rationale

A static signed file needs no server code, works on any host the owner
chooses, and its signature makes the host untrusted. Keeping the network
in the interface keeps the engine's attack surface and its real-time path
untouched.

## Consequences

- Slices D (parse, semver, verify, state machine), E (Qt edge, model,
  Preferences), F (.deb helper, rollback), G (signing tools), H (Windows), I
  (image) build on these headers; a change to them is an amendment here.
- An update changes the image's build id and so its plugin cache (ADR-0012),
  as expected.

## Alternatives rejected

- An apt repository for the .deb: apt verifies, but the recording gate and
  rollback would sit outside the app. Left as a later option.
- Checking by default: contradicts "no telemetry" without consent.
- Network code in the engine: a socket in the process that runs the audio
  thread, for no gain.

## Open questions (defaults taken)

1. Ed25519 library (vendored small permissive one, or libsodium): slice D,
   licence checked first. **Resolved (PR 3):** neither. Verify-only Ed25519
   and SHA-256/512 are written in `common/update` (about 450 lines), the
   field and group arithmetic adapted from TweetNaCl (public domain, so no
   licence obligation; credited in `ui/qt/about/CREDITS.txt`). Why: libsodium
   is not in the build image and would be one more runtime package on the
   .deb, the image and Windows; a vendored tree is larger than the code we
   need. Checked against RFC 8032 section 7.1 and FIPS 180-4 vectors, plus
   signatures made by Python's `cryptography` (`tests/make_golden_vectors.py`).
   Signing stays outside the app: the owner's `openssl` CLI
   (`tools/sign-manifest.sh`), never linked.
2. Hosting of manifest and packages: any static HTTPS host; default none.
3. Private key custody: offline on the owner's machine.
4. Qt6::Network and TLS in the .deb, image and Windows: to measure; libcurl
   otherwise. PR 3 uses Qt6::Network (qtbase); its TLS backend loads at run
   time and still needs measuring on each channel.
