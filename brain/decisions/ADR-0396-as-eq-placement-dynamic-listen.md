# ADR-0396: AS EQ bands with a type, a placement, a dynamic gain and Listen

Status: Accepted (dsp-engineer, 2026-12-27; the owner asked for every plug-in
to stand on the best studio equipment, and the usability review of the same day
listed what a current parametric EQ has and ours lacked).

## Summary

- Section 1: 46 parameters appended to `org.sonora.eq`; no id, order, range or
  default changes. Every default is what the EQ did, so an old session, which
  does not name them, sounds the same (the golden files are not regenerated).
- Section 2: placement is per band, stereo, mid or side, inside the one chain.
- Section 3: a dynamic band adds an offset to its gain, at most Range, 1 dB for
  every dB its own region is over Threshold.
- Section 4: Listen plays the band's region of the EQ's input, the signal the
  detector hears. It is never in a bounce and never saved.
- Section 5: the panel gets a second unit that shows one band at a time.
- Section 6: figures were not measured when this was written; the bars are in
  `plugins/native/eq/quality.json` and the suite holds them.

## 1. Parameters

For each band with a gain (low shelf, high shelf, bells 1 to 4): `_type`,
`_place`, `_range`, `_threshold`, `_attack`, `_release`, `_listen`. For the
high-pass and the low-pass: `_place`, `_listen`. Type and placement are
structure: not automatable, switched at the bottom of a declick. The dynamic
controls are smoothed and automatable. Listen is not automatable.

A range of 0 dB is a fixed band. A separate dynamic switch would be a second way
to say the same thing, and a way to set a range that does nothing.

The existing Q ranges stay (a host stores a normalised value): a bell turned into
a shelf uses its Q between 0.5 and 1.5, where a shelf is still a shelf.

## 2. Placement

M = (L + R) / 2 and S = (L - R) / 2, encoded and decoded round each placed band,
so bands placed differently keep their order in the chain and the part a band is
not on passes unchanged. The stereo path is the arithmetic it was. Mono: placement
does nothing.

## 3. Dynamic bands

- **What it hears**: the band's region of the EQ's input, on its placement, the
  louder channel deciding for both. The input, not the band's own output or the
  one before it: the detector does not move when another band is turned.
- **The region** is one trapezoidal SVF: band-pass at the band's frequency and Q
  for a bell, 12 dB/oct below or above the frequency for a shelf. For a bell, the
  product of its low- and high-pass outputs gives the quadrature of its band-pass,
  so the envelope of a steady tone has no ripple and a fast attack does not
  distort a low note.
- **The gain computer** is a limiter's curve with a 6 dB knee (Giannoulis,
  Massberg and Reiss 2012). It is smoothed as a share of Range, so attack and
  release are 63 % times of the gain for any threshold and range.
- **Rate**: every 16 samples, on a grid that runs on across blocks, the matched
  design is ramped to the new gain. The host's block size does not change the
  output. A move under 0.005 dB is not redesigned.
- No look-ahead: latency is what it was in both modes.

Rejected: a ratio control (Range and Threshold say it), and mixing in a parallel
band-pass (cheaper, but its curve is not the band's at every gain).

## 4. Listen

It takes the input, so a sweep finds a problem without boosting it first, and what
is heard is what the detector reacts to. For the filters it is what they take out.
Several listened bands add up, and the panel says so whichever band is picked.

Listen is never printed. While the host writes to a file (`Transport::offline`,
ADR-0389 section 6: an offline bounce, or a real-time one while it records) its
weight is 0, so the output is the one with Listen off, sample for sample. It is
not saved either: the value lives in the document, so every window shows it, but
the session file, the autosave and a template leave it out
(`common/model/audition_params.h`), and a session opens with it off. A host other
than ours does not say it is writing to a file, and there Listen is heard.

## 5. The panel

A column of the 4U panel has no room for seven more controls. `FaceRack` gets
`tabs` and `detail`; `FaceBandStrip.qml` draws them as a second unit for the band
picked on the graph, its key or a tab. The spectrum behind the curve was already
there (ADR-0272).

The curve stays static: it draws a dynamic band at its set gain and a mid or side
band as if on the whole signal. The band's key and read-out name the placement,
and a meter for each dynamic band says how far it has moved.

## 6. Consequences

- The meters fill the eight telemetry slots of the contract; another meter needs
  one freed or the contract grown.
- With all six bands dynamic the matched design runs six times every 16 samples.
  The suite holds three dynamic bands at 2x to class A and reports six.
- Linear phase, spectral dynamics, auto gain, an external key and slopes over
  48 dB/oct are not here.
