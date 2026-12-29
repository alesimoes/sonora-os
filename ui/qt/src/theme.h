// SPDX-License-Identifier: GPL-3.0-or-later
//
// The design tokens, in one place. brain/specs/ui-design.md is the spec and
// says why each value is what it is; this is the only file that may spell a
// colour or a size. The scene-graph items (meters, timeline, rulers) read
// these constants directly, and QML reads the same values through the
// `Theme` singleton (theme_object.h), so a token changed here changes every
// view and no literal can drift away from it.
//
// No Qt here: meter_model.cpp and timeline_scene.cpp are Qt-free and their
// tests check colours by these names.
#pragma once

#include <cstdint>

namespace sonora::ui::theme {

// Colours are 0xAARRGGBB, opaque unless the name says otherwise.

// --- surfaces, darkest to lightest ---
constexpr uint32_t kSunken = 0xff0d0f12;     // timeline lanes, meter wells
constexpr uint32_t kWindow = 0xff121417;     // the window behind everything
constexpr uint32_t kPanel = 0xff1a1d22;      // transport, toolbars, headers
constexpr uint32_t kRaised = 0xff252930;     // buttons at rest, strips
constexpr uint32_t kHover = 0xff2e333b;      // a raised surface under the pointer
constexpr uint32_t kLaneA = 0xff14171b;      // alternate timeline lanes
constexpr uint32_t kLaneB = 0xff111316;
constexpr uint32_t kBorderSubtle = 0xff2a2f36;
constexpr uint32_t kBorderStrong = 0xff3a4048;
// Depth without chrome: a 1 px light edge on top of a raised surface, and a
// soft dark edge under a panel. Translucent, so they work on any surface.
constexpr uint32_t kHighlight = 0x12ffffff;
constexpr uint32_t kShadow = 0x73000000;

// --- text ---
constexpr uint32_t kText = 0xffe8ebef;       // 14.1:1 on panel
constexpr uint32_t kTextSecondary = 0xffa3abb5;  // 7.3:1 on panel
constexpr uint32_t kTextTertiary = 0xff7c8590;   // 4.5:1 on panel; never on raised
constexpr uint32_t kTextOnAccent = 0xff121417;   // dark text on a lit button

// --- meaning; each used for one thing only ---
constexpr uint32_t kAccent = 0xff3fc1b0;     // selection, focus, the insertion cursor
constexpr uint32_t kBrand = 0xff5ad1a0;      // the app icon's green: the loading bars
constexpr uint32_t kRecord = 0xfff0524f;     // record arm, record transport, recording
constexpr uint32_t kSolo = 0xfff2c14e;
constexpr uint32_t kMute = 0xff6b9bf2;
constexpr uint32_t kInput = 0xff4cc38a;      // input monitoring, "engine alive"
constexpr uint32_t kCaution = 0xffe8b04b;    // status line, unverified, stale
constexpr uint32_t kAlarm = 0xffff5a5f;      // banners: engine gone, software GL
constexpr uint32_t kAlarmSurface = 0xff3a1618;
// Tone Match verdicts (docs/design/tone-match.md section 7): WITHIN, CLOSE,
// BEYOND. Always drawn with their word, so colour is never the only cue, and
// kept apart from kAlarm: an engine banner and a red meter never share a surface.
constexpr uint32_t kToneWithin = 0xff4cd98f;
constexpr uint32_t kToneClose = 0xfff0b64a;
constexpr uint32_t kToneBeyond = 0xffff7a7a;
constexpr uint32_t kPlayhead = 0xfff5f7fa;
constexpr uint32_t kBypass = 0xff9d7cf0;     // a bypassed insert
// Mix Assistant: the Claude source badge's fill, accent at 25 % over panel (the
// accent itself means selection and focus); text on it is kText, 8.6:1.
constexpr uint32_t kAssistantClaudeFill = 0xff234646;
// Track kind badges (KindBadge.qml); apart from the meaning colours above.
constexpr uint32_t kKindAudio = 0xff6fa8dc;
constexpr uint32_t kKindAux = 0xffc58ae0;
constexpr uint32_t kKindBus = 0xff7fd0a0;
constexpr uint32_t kKindMaster = 0xfff0f0f0;
constexpr uint32_t kKindMidi = 0xffe69a6a;
constexpr uint32_t kMarker = 0xffe0a83c;     // markers and memory locations
constexpr uint32_t kMarkerRange = 0x59e0a83c;  // a selection marker's bar: marker at 35 %
constexpr uint32_t kConductor = 0xff8ccf7e;  // tempo and meter changes on their rulers
constexpr uint32_t kAutomationVolume = 0xff7ec8f2;  // breakpoint lanes (ADR-0027)
constexpr uint32_t kAutomationPan = 0xffd9a2f0;
// Read mode lit, and a fader its volume lane is playing; apart from Off.
constexpr uint32_t kAutomationRead = 0xff45c95a;
// The trim lane and the fader while it is the trim fader (Trim, Write/Trim).
constexpr uint32_t kAutomationTrim = 0xffb8dc64;
constexpr uint32_t kAutomationGuide = 0xff262b32;   // the unity or centre line behind a lane
// A scaled lane's gridlines (ADR-0364): each step, each 3 dB, and the 0 dB line.
constexpr uint32_t kAutomationGridMinor = 0xff171b20;
constexpr uint32_t kAutomationGridMajor = 0xff2b3138;
constexpr uint32_t kAutomationUnity = 0xff3b434d;

// --- timeline ---
constexpr uint32_t kGridBar = 0xff2b3038;
constexpr uint32_t kGridBeat = 0xff1d2127;
constexpr uint32_t kRulerTick = 0xff4a525b;
// The loop and punch ranges as bands on the time rulers: accent for the loop,
// the record colour for the punch, as each is lit on the transport bar.
constexpr uint32_t kLoopBand = 0xb33fc1b0;
constexpr uint32_t kPunchBand = 0xb3f0524f;
constexpr uint32_t kSelectionFill = 0x333fc1b0;  // accent at 20 %, over regions
constexpr uint32_t kRegionSelectedOutline = kAccent;
// Fades: the gain curve as a `text` line, the part of the region the fade
// takes away darkened beneath it, a crossfade as a faint box over the cut.
constexpr uint32_t kFadeLine = 0xffe8ebef;
// Clip gain: the line and its breakpoints, on top of the waveform.
constexpr uint32_t kGainLine = 0xffffc247;
// Clip groups and loops: a bar along the foot of every member, so grouped
// clips read as one; a loop's repeats wear the second colour.
constexpr uint32_t kClipGroup = 0xff4fb3bf;
constexpr uint32_t kClipLoop = 0xff8f7cf0;
constexpr uint32_t kFadeShade = 0x8c000000;       // black at 55 %
constexpr uint32_t kCrossfadeFill = 0x1fe8ebef;   // text at 12 %
constexpr uint32_t kCrossfadeEdge = 0x80e8ebef;   // text at 50 %

// The colour palette (ADR-0023, update of 2026-11-02): what a track's or a
// region's stored colour, model::kColours of them, indexes. Muted mid-tones
// so a session of 18 tracks reads as calm; the waveform is drawn lighter
// than the body. New tracks cycle the first eight (model::kAutoColours),
// the set the window used before colours were stored.
constexpr int kRegionPaletteSize = 16;
constexpr uint32_t kRegionPalette[kRegionPaletteSize] = {
    0xff4c7fd9,  // blue
    0xff2fa39a,  // teal
    0xff5ba85a,  // green
    0xffa3a34a,  // olive
    0xffd9873e,  // orange
    0xffc9545a,  // red
    0xff8c6bd1,  // violet
    0xff6b8299,  // slate
    0xff3fa7d6,  // sky
    0xff4fbf8a,  // mint
    0xff8fb83f,  // lime
    0xffd1ad3a,  // gold
    0xffe0705b,  // coral
    0xffc2569e,  // magenta
    0xff5a63c9,  // indigo
    0xffa68b6b,  // sand
};
constexpr const char* kPaletteNames[kRegionPaletteSize] = {
    "Blue", "Teal", "Green", "Olive", "Orange", "Red",     "Violet", "Slate",
    "Sky",  "Mint", "Lime",  "Gold",  "Coral",  "Magenta", "Indigo", "Sand",
};

// --- meters (meter_model.cpp) ---
constexpr uint32_t kMeterWell = kSunken;
constexpr uint32_t kMeterNoData = 0xff2a2e34;
constexpr uint32_t kMeterGreen = 0xff3dd68c;
constexpr uint32_t kMeterAmber = 0xfff2b33d;
constexpr uint32_t kMeterRed = 0xfff0524f;
constexpr uint32_t kMeterHold = 0xfff5f7fa;
constexpr uint32_t kMeterOverOff = 0xff2b3036;
constexpr uint32_t kMeterOverOn = 0xffff3b3b;
constexpr uint32_t kMeterMark = 0xff4a525b;

// --- response graphs (docs/design/response-graphs.md section 2, dark) ---
// Where the spec says "= token" the value is that token; the alpha ones are
// the spec's 18 % and 70 %. Light values wait for a light theme.
constexpr uint32_t kGraphWell = kSunken;
constexpr uint32_t kGraphBorder = kBorderStrong;
constexpr uint32_t kGraphGridMinor = 0xff1c2026;
constexpr uint32_t kGraphGridMajor = kBorderSubtle;
constexpr uint32_t kGraphZero = 0xff5b636d;
constexpr uint32_t kGraphAxisText = kTextSecondary;
constexpr uint32_t kGraphText = kText;
constexpr uint32_t kGraphCurveSum = kAccent;
constexpr uint32_t kGraphPreFill = 0x2ea3abb5;
constexpr uint32_t kGraphPostLine = 0xb3e8ebef;
constexpr uint32_t kGraphLevel = kInput;
constexpr uint32_t kGraphThreshold = kCaution;
constexpr uint32_t kGraphBypass = kBypass;
constexpr uint32_t kGraphPeak = kCaution;
constexpr uint32_t kGraphNodeFace = kPanel;
constexpr uint32_t kGraphStale = kCaution;
// Band 1..8: curve, node ring and number; never the only mark of a band.
constexpr uint32_t kGraphBands[8] = {0xff7ec8f2, 0xff4cc38a, 0xffb8dc64, 0xffe8b04b, 0xfff08a5d, 0xffff7a90, 0xffd9a2f0, 0xff9d9df5};

// The four bands of a multiband panel, low to high (docs/design/
// multiband-faceplate.md section 2): orange, yellow-green, sky blue, violet.
// Colour is never the only cue (the name is always beside it) and none is
// the accent's teal or the solo's yellow. Modern is the saturated set the
// dark theme draws; classic and light are its muted and light-theme
// variants for when a theme switch exists. The same hue marks a band's
// strip region, column header, knob arcs and gain-reduction bar.
constexpr uint32_t kBandColours[4] = {0xfff28e2b, 0xff9bcb3b, 0xff4cb5e8, 0xffb58cf2};
constexpr uint32_t kBandColoursClassic[4] = {0xffd98a3f, 0xff8db04a, 0xff5aa6cc, 0xffa08ad0};
constexpr uint32_t kBandColoursLight[4] = {0xffc2650a, 0xff5e8c0f, 0xff1479b0, 0xff7a4fc8};
// A region's fill, and a soloed band's, are the band colour at these alphas.
constexpr float kBandFillAlpha = 0.22f;
constexpr float kBandFillSoloAlpha = 0.36f;
constexpr float kBandDimAlpha = 0.45f;

// --- spacing: a 4 px grid ---
constexpr int kSpace1 = 4;
constexpr int kSpace2 = 8;
constexpr int kSpace3 = 12;
constexpr int kSpace4 = 16;
constexpr int kSpace6 = 24;
constexpr int kRadius = 4;
constexpr int kRadiusSmall = 2;

// --- typography: one sans family, a five-step scale ---
constexpr const char* kFontFamily = "Inter";
constexpr const char* kFontFallback = "DejaVu Sans";
constexpr int kTextOverline = 9;   // upper-case field labels above a value
constexpr int kTextCaption = 10;   // ruler labels, meter scales
constexpr int kTextSmall = 11;     // button captions, secondary labels
constexpr int kTextBody = 13;      // names, status
constexpr int kTextTitle = 15;     // window tabs
constexpr int kTextReadout = 20;   // readout tiles (Master Assistant), tabular numerals
constexpr int kTextCounter = 28;   // the main counter, tabular numerals
constexpr int kTextDisplay = 40;   // NO DATA over dead meters, and nothing else

// --- fixed layout dimensions ---
constexpr int kTransportHeight = 64;
constexpr int kToolbarHeight = 40;
constexpr int kBarHeight = 36;          // the one compact toolbar (ADR-0250)
constexpr int kBarCollapsedHeight = 14; // its folded strip
constexpr int kRulerHeight = 20;
constexpr int kTrackHeaderWidth = 216;
constexpr int kTrackHeight = 64;
constexpr int kRegionNameBand = 14;
// The marker ruler's flag, from the marker's frame rightwards, and how far
// outside it a click still takes the marker.
constexpr int kMarkerFlagWidth = 9;
constexpr int kMarkerHitSlop = 3;
constexpr int kInsertSlotHeight = 16;
// The generic Insert panel (ADR-0304; panel_layout.h has the same widths).
constexpr int kInsertCellMin = 74;    // one control cell: a 64 px knob and its margin; four across the default panel
constexpr int kInsertCellMax = 132;   // a cell grows to fit its readout, no further
constexpr int kInsertPanelMinWidth = 360;
constexpr int kInsertPanelMaxWidth = 900;
constexpr int kKindBadgeSize = 16;
// The banded panel (multiband-faceplate.md section 3), in dp.
constexpr int kBandStripHeight = 120;   // names row 16, plot 88, axis row 16
constexpr int kBandPlotHeight = 88;
constexpr int kBandHandleHit = 24;      // the pointer area of a crossover handle
constexpr int kBandHeaderHeight = 40;
constexpr int kBandColumnMin = 144;
constexpr int kBandColumnMax = 220;
constexpr int kBandKnobSize = 40;
constexpr int kBandGrWidth = 10;
constexpr int kBandGrHeight = 252;
// Mixer strip widths (ui-design.md, "Mixer strip anatomy"): fixed, never the
// window divided by the strip count. The master is always Wide.
constexpr int kStripNarrow = 64;
constexpr int kStripRegular = 96;
constexpr int kStripWide = 128;
constexpr int kStripExpanded = 160;
// The fader zone's share of the strip height, in percent: the floor with
// the default views, which this layout holds with everything expanded; the
// inserts and sends scroll inside their frames before the fader gives it up.
constexpr int kFaderSharePercent = 55;
// With an F-J bank of inserts or sends expanded the floor is lower
// (ui-design.md: every view expanded, at least 35 %); the banks scroll.
constexpr int kFaderShareExpandedPercent = 35;
// The fewest insert slots a strip shows, A to E, before the fader gives way.
constexpr int kStripMinSlots = 5;

// Palette colour `index`, a stored track or region colour. Out of range is
// the first: the model refuses such a colour, so it is never drawn.
constexpr uint32_t region_colour(int index) {
    return kRegionPalette[index < 0 || index >= kRegionPaletteSize ? 0 : index];
}

// Mixes `a` toward `b` by `t` (0..1), opaque. For the region body (palette
// toward the lane) and the waveform (palette toward white).
constexpr uint32_t mix(uint32_t a, uint32_t b, float t) {
    const auto ch = [](uint32_t c, int s) { return static_cast<float>((c >> s) & 0xffu); };
    const auto lerp = [t](float x, float y) {
        return static_cast<uint32_t>(x + (y - x) * t + 0.5f) & 0xffu;
    };
    return 0xff000000u | (lerp(ch(a, 16), ch(b, 16)) << 16) | (lerp(ch(a, 8), ch(b, 8)) << 8) |
           lerp(ch(a, 0), ch(b, 0));
}

constexpr uint32_t region_body(uint32_t palette) { return mix(palette, kSunken, 0.62f); }
constexpr uint32_t region_body_selected(uint32_t palette) { return mix(palette, kSunken, 0.45f); }
constexpr uint32_t region_name_band(uint32_t palette) { return mix(palette, kSunken, 0.40f); }
constexpr uint32_t region_wave(uint32_t palette) { return mix(palette, 0xffffffffu, 0.35f); }
constexpr uint32_t region_muted(uint32_t) { return 0xff2a2e34; }

}  // namespace sonora::ui::theme
