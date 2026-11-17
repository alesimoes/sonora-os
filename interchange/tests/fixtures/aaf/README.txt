Real AAF files, taken unmodified from libaaf's test set
(https://github.com/agfline/LibAAF, test/aaf and test/res), which is
GPL-2.0-or-later; this project is GPL-3.0-or-later, so they may travel with it.
They are the maintainer's own test material, not third-party sessions.

  PT_WAV_External.aaf   written by Pro Tools; one mono clip, external WAV at ../res/
  MC_Fades.aaf          written by Media Composer; fade-in/out, cross-fades (linear, power)
  MC_Audio_Levels.aaf   written by Media Composer; constant clip gain +3 dB and volume envelopes
  res/1000hz-18dbs16b44.1k.wav   the essence PT_WAV_External.aaf points at

MC_*.aaf reference Avid MXF that is not shipped: they test the document, not the media copy.
Used by test_aaf_fixture (needs SONORA_WITH_LIBAAF).
