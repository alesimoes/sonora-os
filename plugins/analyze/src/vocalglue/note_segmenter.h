// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lead's notes for the harmony layer (ADR-0313 §4). Pitch comes from the
// YIN tracker and note segmentation of common/pitch (ADR-0143 §3, de Cheveigne
// and Kawahara, JASA 111(4), 2002), which is ours and already tested. It is
// YIN, not pYIN (Mauch and Dixon, ICASSP 2014): the c4dm pYIN is GPL-2-only
// and stays out (brain/research/2026-11-20-open-models-licences.md); a
// probabilistic layer over this contour is a follow-up that does not change
// the seam.
//
// Voiced notes carry a median pitch in fractional MIDI. What the pitch
// pass leaves between them - consonants, breaths, sibilants - becomes an
// unvoiced segment wherever the lead is audible, so the renderer can follow
// it in unison instead of dropping it. Offline: allocates.
#pragma once

#include "sonora/analyze/vocal_glue.h"

namespace sonora::analyze::vocalglue {

// Frames quieter than this (10 ms RMS) are silence, not an unvoiced segment.
constexpr double kUnvoicedGateDb = -50.0;
constexpr double kUnvoicedMinMs = 10.0;

class YinNoteSegmenter final : public NoteSegmenter {
public:
    bool segment(const MonoBuffer& vocal, NoteSegmentation& out, std::string& error) override;
};

// How far the lead sits from A = 440 equal temperament, in semitones within
// +-0.5: the duration-weighted circular mean of each voiced note's distance
// to its nearest note. A singer a few cents flat must still land on the
// scale degree that was meant, and the shift is then taken from the note's
// own pitch, so the layer keeps the singer's intonation.
double lead_tuning_semitones(const NoteSegmentation& notes);

}  // namespace sonora::analyze::vocalglue
