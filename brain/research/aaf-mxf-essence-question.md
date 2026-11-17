# AAF import: Avid MXF essence - measurement to run

Question (ADR-0282): can libaaf (`SONORA_WITH_LIBAAF=ON`) resolve and extract
Avid MXF essence from a Media Composer AAF, so the importer can copy PCM into
the session?

Run, on a libaaf-ON build in the build image, against the GPL `MC_*.aaf`
fixtures: `aaftool --info` and `aaftool --extract` on one file with
OP-Atom MXF essence. Record: essence paths found, whether PCM comes out, the
sample format, and the libaaf version.

Assumption, unverified: libaaf reads the MXF descriptors but extraction
needs the MXF files beside the AAF. Outcome decides a small slice or
dropping the part.
