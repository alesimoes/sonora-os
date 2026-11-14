# ADR-0217: Stale-profile check for the tone profiles (amends ADR-0072)

Status: accepted (contract; amends ADR-0072 §3 and §9 for the tool's command line)

Builds on: ADR-0072 (reference-tone matching, §3 capture profiles, §7 cards are read never written), ADR-0069 (capture cards and the capture manifest), ADR-0011 §3.3 (neural captures for the amp and cabinet family only), §4.6 (captures and cards), §6 item 6 (order of work: real captures wait for the owner naming hardware).

## Context

ADR-0072 ships `sonora-analyze tone` with a precomputed profile per capture, at `plugins/native/ampcab/captures/profiles/<id>.json`. Each profile carries `card_sha256`, the SHA-256 of the bytes of its card `brain/models/<id>.md`. The matcher refuses a stale profile at load time (`check_fresh`), so an out-of-date profile fails the pass with exit 1, but only when someone runs the pass.

That is too late for the build. A card can change (a new amp setting, a corrected provenance line) while its profile is not regenerated, and nothing else in the tree notices until a user runs a tone match. The generator `ampcab-tone-profile` (`plugins/analyze/tools/tone_profile_gen.cpp`) already reads every capture card and writes the stamp, so the staleness question has one owner and one place to answer it.

No capture is installed yet (ADR-0072 §5, no capture cards). The check therefore ships as a no-op that is exercised by a test fixture, and it becomes live the day the first capture card lands.

## Decision

1. **`ampcab-tone-profile --check DIR` is a read-only verification mode.** It adds one option to the generator's command line: `--check DIR`, where `DIR` is the profiles directory to verify (the directory the generator writes with `--out`). The existing options (`--manifest`, `--cards`, `--captures`) keep their meaning and defaults.

2. **What it checks.** For every capture card listed in the capture manifest (the installed set, ADR-0069):
   - it recomputes the SHA-256 of the card file's bytes, the same digest the generator stamps (`sonora::sha256_hex` over the card bytes, ADR-0072 §3);
   - it reads `DIR/<id>.json` and compares that file's `card_sha256` with the recomputed digest.

3. **Exit codes.**
   - `0`: every installed capture has a profile whose stamp matches its card, or no capture cards are installed (the shipped state, ADR-0072 §5). The no-cards case prints nothing that looks like an error.
   - `1`: at least one installed capture has no profile file in `DIR`, or its profile does not parse, or its stamp differs from the card's digest. The message names each offending capture id, one per line on stderr, and the reason: `missing`, `unreadable`, or `stale`.
   - `2`: usage (unknown option, `--check` without a directory).

   The check never writes. It does not regenerate a profile; the operator or the build step runs the generator without `--check` to repair a stale profile.

4. **Scope of the stamp.** The check compares the card digest only, as ADR-0072 §3 defines `card_sha256`. It does not compare `ir_card_sha256` in this ADR (see Unverified 2).

5. **Cabinet IR rendering stays deferred.** The generator's render of a capture through a cabinet IR needs partitioned convolution, which does not exist yet. This ADR adds no render path and no IR handling. Real captures and IRs wait for the owner to name the hardware (ADR-0011 §6 item 6).

## Rationale

- **One owner of staleness.** The generator already knows how a stamp is computed. Putting `--check` beside it means the stamp rule is written once, not re-derived in a test script or a CI step that could drift from it.
- **Read-only.** A check that repaired files would hide the change that made the profile stale. The failure should reach a person, who regenerates on purpose.
- **Exit 0 with no cards.** The feature ships before any capture exists. A build gate that failed on an empty library would block every PR for a state that is correct by design.
- **Naming the capture id.** The message must say which capture to regenerate, so the fix is one command.

## Consequences

- `ampcab-tone-profile` gains a `--check` mode and a test that runs it against a fixture directory: a matching stamp (exit 0), a stale stamp (exit 1, id named), a missing profile (exit 1, id named), and an empty manifest (exit 0).
- The build or CI step that verifies profiles calls `ampcab-tone-profile --check <profiles dir>`. That wiring is a follow-up, not part of this contract.
- Because the check only reads cards and profiles, it is not reachable from any `process` path (ADR-0011 §1.4). It allocates and reads files, as the rest of `sonora-analyze` does.
- The command line in ADR-0072 §9 is extended by one option. The option list there is otherwise unchanged.
- Until the first capture card lands, the check is a no-op in every build.

## Unverified

1. **Render CPU cost per capture at build time.** Regenerating a profile renders each capture (and, once IRs exist, renders through them). The cost per capture and the total for a full library are not measured. The check itself only hashes files and is expected to be negligible, but that is also unmeasured. Measured figures go on the capture card when the first render runs.
2. **IR card digest is not checked.** A profile also stands for the IR it was rendered through (ADR-0072 §3, `ir_card_sha256`). A changed IR card with an unchanged capture card passes `--check` in this ADR. Closing that gap needs the IR manifest, which does not exist yet; it is a follow-up for the first cabinet IR.
3. **Windows path handling** of `DIR` and of the card paths in the manifest is exercised only by the portable build, not yet run on the MSVC job.
4. **Behaviour on a symlinked profile or card** is not specified; the check follows what the platform's file open does.

## Alternatives rejected

- **Regenerate in `--check` mode and diff.** Rejected: it renders the captures, which is the cost in Unverified 1, and it turns a read-only gate into a writer.
- **Check the stamp inside `sonora-analyze tone` only.** Rejected: that runs at use time, not at build time, and the owner would find a stale profile only when matching a reference.
- **Fail the check when no captures are installed.** Rejected: it would block every build before the first capture exists, which is the intended shipped state (ADR-0072 §5).
- **A separate checker script.** Rejected: it would re-implement the stamp rule and could drift from the generator. A script calling the generator is still possible for CI wiring.

## INDEX line (for the coordinator; not edited here)

- ADR-0217 — Stale-profile check (amends ADR-0072): `ampcab-tone-profile --check DIR` compares each installed capture card's SHA-256 with its profile stamp; missing or stale exits 1 naming the capture id; no cards exits 0. Read-only. Cabinet IR rendering stays deferred.
