# OMF real-file fixture checklist

Open part of `interchange.sessions.omf` (ADR-0222 closes the import code;
ADR-0277 records this checklist). Nothing here was run.

The import is built and tested against hand-built fixtures only. What is
missing is a real, redistributable OMF file, which needs the owner or a host
to supply it (ADR-0004: nothing is fetched from a proprietary product or
reverse-engineered to make one).

- [ ] Obtain an OMF 1 or 2 file with a licence allowing redistribution (or an owner-granted one). Record source and licence in the Result section below.
- [ ] Run `sonora-convert omf-import FILE.omf OUT.sonora`; record exit code, tracks, clips and sources found, and what the conversion report lists as dropped.
- [ ] Compare track count, clip positions and names with the originating DAW's view.
- [ ] Note any variant or limit failure (size, depth) and open a BACKLOG line.
- [ ] Add the file under `interchange/tests/fixtures/omf/` with its licence and provenance recorded next to it, and a test; only then close the item.

Result: pending.
