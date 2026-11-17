# ADR-0154 - AAF import via libaaf behind a neutral document

- Status: Proposed
- Date: 2026-11-12
- Item: `interchange.sessions.aaf_import` (contract slice)
- Relates to: ADR-0004, ADR-0007 §4.5; `brain/specs/session-format.md` "Interchange constraints"

## Context

Phase 4 needs AAF import. libaaf reads AAF structured storage; its types and ABI
are third-party, and a hostile file must not be able to end a session.

## Decision

1. libaaf is confined to `interchange/` behind the abstract `AafReader`, which
   fills a neutral `AafDocument` (plain structs: mobs, slots with an exact
   rational edit rate, `SourceClip`, `Filler`, `Transition`, timecode, markers).
2. It runs only in `sonora-convert` (ADR-0007 §4.5), never in the engine.
3. `AafImporter` (an `Importer`) takes an `AafReader*` by injection; with null,
   `can_read` is false. Mapping follows the table in `session-format.md`
   "Interchange constraints".
4. A non-native edit rate is converted by exact rational arithmetic; any
   rounding is listed in `ConversionReport.approximated`.
5. Unmappable content (automation, effects other than gain, inactive playlists,
   video) goes in `ConversionReport.dropped`.
6. A source without a UMID gets a generated one, and the report says so.
7. Media is copied into the session folder, never referenced outside it.
8. This slice adds the document, the reader interface, the importer declaration
   with its error paths, and a header-only `FakeAafReader`; the mapping and the
   libaaf reader follow in later slices.

## Rationale

A neutral document makes the mapping testable without libaaf and keeps its ABI
out of the rest of the tree. Process isolation makes a parser crash cost one
conversion.

## Consequences

Two layers to maintain (reader, mapper). The document must grow when a real
file shows a construct it cannot hold.

## Alternatives rejected

- Parsing AAF structured storage ourselves: large, error-prone, no gain.
- Linking libaaf into the engine: ADR-0007, a crash kills a session.
- Mapping straight from libaaf types: untestable without the library, and ties
  us to its ABI.

## Unverified

1. The fade representation (`SourceClip` optional fades) is an assumption: which
   one libaaf reads, and what other DAWs emit, is not checked.
2. That libaaf exposes every field of `AafDocument` (gain via `OperationGroup`,
   markers, timecode) is assumed.
3. That exact rational conversion plus reported rounding is acceptable to users
   for video-rate files is assumed.
4. libaaf's licence compatibility and build on our toolchain are not checked.
5. No real-world AAF file (from any DAW) has been opened; the document shape is
   from the spec table only.
6. Whether `AafMob.media_path` suffices for embedded essence is assumed.

## Amendment 2026-11-13: libaaf provenance, packaging, fixture

- **What it is.** LibAAF (Adrien Gesta-Fline, github.com/agfline/LibAAF), a C
  library that only reads AAF; it reports v1.0 and Ardour vendors it
  (commit "Update libaaf to v1.0-1-gdef35bf", 2024-03-10), so it is a
  published, freely licensed route as ADR-0004 requires.
- **Licence: not confirmed.** The CMake comment says LGPL-2.1+; the sources
  I could reach (Ardour's copy carries an FSF header) point to a GPL family
  licence but do not state which. The LICENSE file was not read. Until it is,
  treat "LGPL-2.1+" as an assumption; either way the importer links it only in
  the short-lived `sonora-convert` process, never the engine.
- **Debian packaging.** A packages.debian.org name search and a
  sources.debian.org search for `libaaf` both returned no result: there is no
  Debian package. libaaf is therefore built from source (or vendored like
  Ardour does) and `SONORA_WITH_LIBAAF` stays OFF by default; the image does
  not get it from apt.
- **Compile status.** `aaf_libaaf_reader.cpp` has NOT been compiled: libaaf is
  absent here, so the ON path (that file, `test_aaf_libaaf`, `test_aaf_fixture`)
  is unverified. Only the OFF path and the mapper were built.
- **Mapper split.** `aaf_map.cpp` (524 lines) is now `aaf_map.cpp` plus
  `aaf_map_util.{h,cpp}` (text/UMID/path helpers); behaviour unchanged.
- **Fixture.** `tests/fixtures/aaf/minimal.aaf` is not committed (cannot be
  authored without libaaf or a DAW; a hand-made binary would be unverifiable).
  `test_aaf_fixture` runs when libaaf is on and reports SKIPPED (exit 77)
  while the file is missing.

## Amendment 2026-11-15: compiled and run against real files

- **Licence resolved.** LibAAF's LICENSE file is GPL-2.0 and the source headers say
  "version 2 of the License, or (at your option) any later version": GPL-2.0-or-later,
  not LGPL. Fine for us (GPL-3.0-or-later project, separate `sonora-convert`
  process); the earlier "LGPL-2.1+" comments are corrected. Unverified 4 is closed
  for the licence; the build on our toolchain is closed too (below).
- **Compiled.** Master of LibAAF built as a static library in the `sonora-build`
  image (GCC 14, Debian trixie) and `aaf_libaaf_reader.cpp` compiled and linked
  with `SONORA_WITH_LIBAAF=ON`. The old reader did not compile against current
  libaaf (`clip->Essence` is now `essencePointerList`); rewritten.
- **Real fixtures.** libaaf's own test set (GPL-2.0-or-later, so redistributable
  with us): `PT_WAV_External.aaf` (Pro Tools), `MC_Fades.aaf`, `MC_Audio_Levels.aaf`
  (Media Composer) are committed under `interchange/tests/fixtures/aaf/` with their
  provenance. Closes Unverified 5 for those two DAWs.
- **Fades (Unverified 1).** libaaf exposes a fade as a transition item next to its
  clip (`aafi_getFadeIn/Out`); cross-fades stay in the sequence as `AafTransition`.
  Lengths are in track edit units (5 frames at 30000/1001 in `MC_Fades.aaf`;
  `aaftool` prints the same value as 8008 samples).
- **Gain (Unverified 2).** A constant clip gain is read (`MC_Audio_Levels.aaf`: +3 dB
  on the second clip). Volume envelopes, clip mute, fader automation, markers and
  video tracks are reported in `unmapped`, not carried.
- **Essence lookup.** A path outside the session ("../res/x.wav") is rewritten by the
  mapper to `Audio Files/x.wav`. `sonora-convert` tries the exact and same-folder
  candidates first, then searches the AAF's own folder tree (two levels) by name.
  It never searches the parent folder (another session's media shares Pro Tools
  names), and two matches are an error naming both, not a pick (`essence_lookup`).
- **Still open.** Media Composer essence is Avid MXF; the 2026-11-17 amendment
  below reads OP-Atom PCM. Fade shape (linear/power) and
  the gain round trip back out (export) are not checked. The tests that need libaaf
  are not in the PR gate (option OFF); they were run by hand in the build image,
  and the last edit to two expected values (fade 5, below) was not re-run.

## Amendment 2026-11-17: MXF essence (Avid OP-Atom, PCM)

- **Decision.** Avid media is MXF OP-Atom, not WAV. `interchange/src/mxf_essence`
  walks the KLV triples (every length checked against the file's end, never
  throws), reads the Generic Sound / Wave Audio descriptor (channels, bits,
  rate, coding UL) and the sound essence element
  (`06.0E.2B.34.01.02.01.01.0D.01.03.01.16.*`), decodes 16/24/32-bit
  little-endian PCM and writes a WAV through `WavWriter`. `copy_essence`
  converts a found `.mxf` to a temporary WAV, then runs the normal
  `import_audio` path and deletes the temporary. The earlier "MXF imports as a
  document" limit is gone.
- **Refused, never partial.** A compressed coding UL, zero channels, a bit depth
  other than 16/24/32, a missing sample rate, a non-interleaved block layout,
  a length past EOF, essence before a descriptor, or no essence returns an
  error naming the cause and removes the WAV. 32-bit integer PCM is written as
  float32 (24 significant bits survive).
- **Tests.** `test_mxf_essence` builds synthetic files (16/24-bit, mono and
  stereo, bit-exact; truncated, wrong key, zero channels, length past EOF,
  compressed, no descriptor); no libaaf and no real Avid file.

### Unverified (MXF)

1. Real Media Composer files were not opened: descriptor variants (tag layouts
   via the primer pack rather than the static tags assumed here, extra
   descriptors, index tables, edit-unit wrapping of several frames) are
   assumed. Settled by importing one OP-Atom file exported from Media Composer
   and comparing the WAV's samples with the same clip exported as WAV.
2. The libaaf-ON run was not exercised: no AAF-with-MXF import was run end to
   end. Settled by building with `SONORA_WITH_LIBAAF=ON` and importing an AAF
   plus its `.mxf` media, checking track audio against the source.
3. Multi-descriptor Avid files are not measured: only the first sound
   descriptor is read, and real Media Composer files (more than one descriptor,
   index tables) remain unmeasured against this reader.
