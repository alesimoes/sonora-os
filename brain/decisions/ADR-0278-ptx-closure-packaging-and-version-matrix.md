# ADR-0278 — .ptx close-out: packaging of libptformat and the version matrix

- Status: Proposed
- Date: 2026-11-17
- Amends: ADR-0156 (packaging and support boundaries only; the read-only,
  neutral `PtxReader` design stands)

## Context

ADR-0156 decided that `.ptx` is read through libptformat, behind the neutral
`PtxReader` interface, and that a build without the library builds no reader.
It left open how the library reaches a shipped image, which Pro Tools versions
are supported, and who acts on the upstream side. The `.ptx` importer now
exists behind `SONORA_WITH_LIBPTFORMAT` (default OFF). Two facts constrain the
close-out:

- libptformat is not known to be packaged in Debian. Nothing in this
  repository proves that a `ptformat` package exists in Debian stable or in
  Ubuntu, so the image cannot assume one.
- The only `.ptx` fixtures we hold are `RegionTest.ptx` and `TestMXF.ptx`, both
  Pro Tools 12 files. Every other Pro Tools version is untested, and libptformat
  is documented as covering Pro Tools 5 to 8 (the matrix range; only Pro Tools
  12 is verified). A version we have not seen must not
  be claimed as read.

The image must also never run a half-working importer: a session that opens
with some tracks silently missing is worse than a clear refusal.

## Decision

1. **Packaging.** libptformat is not assumed to come from Debian. The ISO
   (`iso/`) and the `sonora-build` image build its single source file into a
   static library from a pinned upstream commit. The pin is **proposed, owner to
   approve**: zamaudio/ptformat commit `af15ee90825f59b84b9977591862cce96bb1d781`
   (upstream HEAD, read by `git ls-remote` on 2026-11-17).
   `SONORA_WITH_LIBPTFORMAT` stays OFF by default. When the
   library is missing, the importer is absent, and the File > Import menu entry
   reports "not available" rather than failing silently. A build that asks for
   the library (`ON`) and cannot find it fails loudly at configure time; it never
   produces a partial importer.
2. **Version matrix.**
   - Pro Tools 12: verified, with `RegionTest.ptx` and `TestMXF.ptx`.
   - Pro Tools 5 to 8: libptformat's documented range; no sample of ours has
     been opened. Listed as untested, not supported.
   - Any other version: unsupported until a redistributable fixture exists.
     An unreadable file produces an explicit error dialog that names the file
     and the reason. It never produces an empty session.
3. **Upstream.** Filing or following the libptformat upstream issue (the
   version-matrix gaps and the packaging request) is an owner action. Engineering
   does not contact upstream on the owner's behalf.

## Rationale

- Pinning a source commit makes the image reproducible without depending on a
  Debian package whose existence is unverified. A pin is a single, reviewable
  line that the owner approves.
- Keeping the option OFF by default means the engine and every default build
  never link GPL code (ADR-0156's licence question stays with the owner).
- Verified versions are the only claim we can defend in documentation. Naming
  the untested range keeps the claim honest without blocking the importer.
- A loud failure at configure time and an explicit dialog at open time are the
  two places an operator can see the problem; a partial import is neither.

## Consequences

- `interchange/ptx/README.md` states the version matrix and the packaging rule.
- The image build needs one pinned-source step once the owner approves the
  commit. Until then the library is not in the image and the menu reports
  "not available".
- Tests stay with the fixtures we hold. No test claims a version without a
  fixture.
- Adding a Pro Tools version to the verified column needs a redistributable
  fixture and a new ADR amendment, not a code change alone.

## Alternatives rejected

- **Depend on a Debian `ptformat` package.** Unverified to exist; would make the
  image build depend on a package we cannot confirm.
- **Vendor libptformat's source into this repository.** Brings GPL code into the
  tree and widens the licence question; a pinned fetch-at-build keeps it at the
  boundary.
- **Enable the option by default.** Links GPL code into every build before the
  owner decides on licence fit (ADR-0156).
- **Claim all Pro Tools versions libptformat decodes.** We have fixtures for one
  version; claiming more is a claim we cannot check.
- **Silently skip unreadable files.** Produces a session missing tracks with no
  sign of why; refused.

## Unverified

- Debian package availability: the researcher runs `apt-cache search ptformat`
  on Debian stable and on Ubuntu. Until that runs, "not in Debian" is an
  assumption, not a finding.
- Pro Tools 5 to 8 and every other version: no fixtures in the repository.
  Needs redistributable fixtures from the owner.
- The pinned commit hash: `af15ee90825f59b84b9977591862cce96bb1d781`
  (zamaudio/ptformat upstream HEAD on 2026-11-17), proposed, owner to approve.
- Licence fit of libptformat (GPL) with the distributed image: still the
  owner's decision (ADR-0156).
