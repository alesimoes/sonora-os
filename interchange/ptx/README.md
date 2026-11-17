# .ptx import

Read-only. There is no `.ptx` export; to hand a session to Pro Tools use AAF
or stems. Decoding is libptformat (the published reverse-engineering result
that ships inside Ardour), behind the neutral `PtxReader` interface
(ADR-0156). It runs only in `sonora-convert`, never in the engine.

Build: `-DSONORA_WITH_LIBPTFORMAT=ON`. The library is found on the system
(`find_path`/`find_library`, then pkg-config `ptformat`); nothing is fetched.
With the option OFF, or the library missing, no `.ptx` reader is built.

## Kept
Audio sources (copied into the session folder; a missing file is an error
naming it), audio tracks, region positions, offsets and lengths, sample rate.

## Dropped (reported in the conversion report)
MIDI, plug-ins, automation, fades, inactive playlists, clip gain, markers,
routing. libptformat's range is Pro Tools 5 to 8; only Pro Tools 12 is verified
(see the version matrix below). Other versions fail loudly.

## Fallback
Export AAF from Pro Tools and import that (`interchange.sessions.aaf_import`).

## Version matrix and packaging (ADR-0278)

| Pro Tools version | Status |
|---|---|
| 12 | Verified: `RegionTest.ptx`, `TestMXF.ptx` |
| 5 to 8 | Documented by libptformat, untested here; not supported |
| Any other | Unsupported until a redistributable fixture exists; an unreadable file shows an error dialog naming the file |

libptformat is not assumed to come from Debian. The ISO and the `sonora-build`
image build it from a pinned upstream commit (the pin is pending owner approval
and is not yet set). With `SONORA_WITH_LIBPTFORMAT` OFF, or the library missing,
the importer is absent and the menu entry reports "not available". A build that
asks for the library and cannot find it fails at configure time; it never
produces a partial importer.
