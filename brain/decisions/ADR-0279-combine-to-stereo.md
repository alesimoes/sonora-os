# ADR-0279: Combine to stereo, Split to mono, and one stereo-pair rule for import and edit

Status: Accepted (2026-11-17; plan edit.combine_stereo)

## Summary
Two commands, `track.combine_stereo` and `track.split_mono` (protocol 98),
turn two mono tracks into one stereo track and back as ONE undo step. The
engine builds a `Compound` of existing operation leaves; no new leaf joins
the `Operation` variant. Which tracks pair, and which clips pair, is decided
by one pure module, `common/model` `sonora/model/stereo_pair.h`: the name
marker rule (moved from `interchange/stereo_names`) and a span matcher (clip
start, length and source offset each within 32 samples, one to one). The AAF
and ptx import folds call the same module, which also fixes why the owner's
"Teclado L/R" and "Over L/R" did not fold. A combine that would change audio
(a clip without a partner, a span past 32 samples, an alternate playlist with
clips, an insert with no stereo layout, an armed or recording track) is
refused with a held notice naming the cause; nothing is changed.

## Context
The owner (2026-11-17) asked for "Combine to stereo" and "Split to mono".
PRs #904, #911 and #916 already fold stereo pairs on AAF and ptx import, but
with two separate implementations: `interchange/src/aaf_stereo.cpp` compares
the two slots component by component (same count, same kinds, by index) and
`interchange/ptx/src/ptx_stereo.cpp` matches regions by span. Both look only
at adjacent tracks. In the owner's session two true pairs stayed mono. The
edit command must use the same rule, or a pair the import refused could be
combined by hand with a different result, and vice versa.

## Decision
1. **Pair rule, one place.** `stereo_pair.h` in `common/model` (no
   dependencies beyond the standard library) holds:
   - `bool stereo_names_pair(left, right, std::string& stem)`, moved verbatim
     from `interchange/stereo_names.cpp` ("Name L"/"Name R", `_L`, `.L`,
     `Left`/`Right`, a capital trailing L/R); the interchange header becomes a
     forwarding include so existing callers keep compiling.
   - `struct StereoSpan { int64 start, length, source_offset; }` in samples
     and `StereoMatch match_stereo_spans(left, right, tolerance)`, which pairs
     each left span with one right span whose start, length and
     misplacement (source offset minus start, against the left's) are each
     within `tolerance`, returns the pairs, the lone spans on each side and
     the largest misplacement. `kStereoFoldTolerance = 32` samples (#916)
     lives here and nowhere else.
   - `find_stereo_partners(names)`: pairs every "L" track with the nearest
     unpaired "R" track of the same stem anywhere in the list, not only the
     next one.
2. **Import uses it.** AAF compares clips by timeline span (fillers and
   transitions are not compared by index), with spans converted from edit
   units to samples before the tolerance is applied. ptx uses the same
   matcher. Both use `find_stereo_partners`. The folded track sits where the
   left track was. Import may still fold with lone clips and a report line
   (it never refuses a file); the edit command refuses instead (point 4).
3. **Combine = one Compound.** The engine plans the Compound off the audio
   thread on the command thread: AddTrack (2 channels, at the L track's
   index, named the stem), each paired clip as a 2-channel clip (L's SourceRef
   then R's, L's edges, fades, clip gain and mute), the L track's inserts
   re-instantiated at 2 channels with L's state, L's sends, fader, mute, solo,
   output and automation except pan; pan becomes balance 0 when the sides are
   panned hard left and hard right, otherwise the mean of the two pans;
   then DeleteTrack for both sides. Whatever of the R side is dropped (fader,
   clip gain, inserts, sends, pan automation) is listed in a notice that does
   not refuse. Undo restores both mono tracks exactly. The audio thread sees
   only the swapped session snapshot, as with every other Compound.
4. **Refusals are held notices.** Refuse, changing nothing, when: the
   selection is not two mono audio tracks (or one marked track whose partner
   is found); any clip has no partner within 32 samples; either track has a
   non-active playlist with clips; an insert has no stereo layout; either
   track is armed, recording or frozen. The notice names the first cause and
   stays until dismissed.
5. **Split to mono** is the inverse Compound: two mono tracks "<name> L" and
   "<name> R" at the stereo track's index, each clip with one SourceRef, the
   inserts re-instantiated at 1 channel with the stereo instance's state
   (refuse when a plugin has no mono layout), pan -1 and +1, the same fader,
   sends and output; a non-zero balance is listed in the notice as dropped.
   Split refuses on a non-active playlist with clips, an armed or frozen
   track, or a track that is not 2-channel audio.
6. **Protocol 98.** The command names `track.combine_stereo` and
   `track.split_mono` and the capability `track.stereo_combine`; a peer of 97
   or lower is refused at Hello. No codec, window or session format change.

## Rationale
The cost later of two pair rules is a support case each time the import and
the command disagree; one module costs one move now. A Compound of existing
leaves keeps `operations.h` and the op codec unchanged (the variant is the
known compile-time trap, ADR-0059) and gets undo, autosave and the window
for free. Refusing instead of approximating follows "losing a take is the
worst outcome": a lone clip silently made dual-mono, or an alternate playlist
dropped, is a lost take the user only notices later.

## Consequences
- `interchange/stereo_names.*` shrinks to a forward; `aaf_stereo.cpp` loses
  its index-by-index `align_pair`.
- Import results change for sessions where pairs were not adjacent or had a
  sub-tolerance filler on one side: they now fold. A test pins each case.
- Plugins without a 2-channel (or 1-channel) layout block the command; the
  notice names them so the user can remove the insert first.
- Unverified: the root cause of the owner's two missed pairs is a hypothesis
  (see the plan, section 4.3) until the plugin-engineer reproduces it with
  the owner's AAF/ptx; the fix covers all three candidate causes.

## Alternatives rejected
- **A new `CombineStereo` operation leaf.** Simpler to undo in one place, but
  it grows the `Operation` variant and the codec and window formats (two
  format bumps) for something existing leaves express. Rejected.
- **Keep two pair rules (import and edit each their own).** No move now, but
  the import and the command would disagree on the same two tracks. Rejected.
- **Combine with lone clips made dual-mono, as import does.** Never refuses,
  but silently changes what the user hears on a hand edit. Rejected for the
  command; kept for import, which reports it and cannot ask.
- **Adjacent-only pairing (status quo).** Misses pairs separated by another
  track, which is the leading hypothesis for the owner's session. Rejected.
