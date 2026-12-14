# minimp3 (vendored)

- Upstream: https://github.com/lieff/minimp3
- Commit: eeac2cfdd459f29581132419f870c55cb76c1ddc
- Licence: CC0 1.0 Universal (LICENSE, unmodified)
- Files: `minimp3.h`, `minimp3_ex.h`, unmodified (sha256
  4cad6217a2aacbe0a0b3daef92832dc8b3c9157fead653b22d8e725708fb49a1 and
  4a1175a194764e745ceaa86050d14106cb0a6c9df5b9d87d38760dce67bb79cd).
- Used by `common/audiofile/src/mp3_reader.cpp` only, compiled with
  `MINIMP3_NO_STDIO` (no platform file mapping: Sonora reads the file itself)
  and `MINIMP3_FLOAT_OUTPUT`. Why vendored rather than libmpg123:
  ADR-0378.
