// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Guitar Rebuild window's words (docs/design/guitar-rebuild.md section 8),
// English and Portuguese (pt-BR). One table, one lookup; the model never
// writes a sentence of its own. Numbers follow the language: Portuguese
// writes the decimal comma.
#pragma once

#include <cstddef>
#include <string>

namespace sonora::ui_guitar_rebuild {

enum class Lang { En, Pt };

enum class Key {
    Title, ReferenceLabel, ChooseFile, Suggest, UseRegion, BusLabel, BusEmpty, Analyse, AnalyseAgain,
    CurveTitle, LegendNow, LegendTarget, LegendAfter, LegendAfterPending, MetersTitle, Mud, Harsh,
    Within, Beyond, NoVerdict, EqTitle, EqEmpty, LayersTitle, LayersEmpty, Over, NotesTitle, Apply,
    Undo, Cancel, Close, HelpTip, Help,
    // Region names, in the contract's order.
    RegionLow, RegionBody, RegionLowMid, RegionPresence, RegionBite, RegionFizz, FizzCeiling,
    // Equaliser band kinds.
    KindBell, KindLowShelf, KindHighShelf, KindHighPass, KindLowPass,
    // Layer and summary rows.
    RowBand, RowNotch, RowNoNotch, RowDrive, RowSend, RowWidth, RowNoImager,
    RowNow, RowTarget, RowAfter, SummaryLoudness, SummaryCorr, Approximate,
    // Status lines (section 4).
    StIdleNoReference, StIdleNoRegion, StIdleNoBus, StIdleReady, StAnalysing, StMatched, StPartly,
    StNoChange, StRecording, StStale, StApplied, StUndoGone, StRefInvalid, StRefShort, StRegionSilent,
    StFailed, StInterrupted, StInvalid, StNoAnalyzer, StRefused,
    // Region readout and progress steps.
    RegionReadout, Step1, Step2, Step3, Step4,
    // The closed-loop run: its progress line and the button that stops it.
    StIteration, Stop,
    // Tolerance (owner, 2026-12-15) and how the closed loop ended.
    Tolerance, StopWithin, StopPrecision, StopCap, Iterations, WithinTolerance, OutsideTolerance,
    EqPreview, ApplyNote, LegendRemaining,
};

const char* text(Lang lang, Key key);
// Number of table rows, so a test can prove the table matches the enum.
std::size_t text_count();

// Replaces each "{name}" of `pattern` by `value`, one name at a time.
std::string subst(std::string pattern, const std::string& name, const std::string& value);

// "-2.1", "+0.3" (signed) or "0.5"; Portuguese uses a comma.
std::string number(double v, int decimals, Lang lang, bool signed_value);

}  // namespace sonora::ui_guitar_rebuild
