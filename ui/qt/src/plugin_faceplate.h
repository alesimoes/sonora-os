// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which hardware-style faceplate the insert panel draws for a plug-in: one
// of our own native processors, and only when the catalog entry has every
// parameter the panel puts under the hand. Anything else gets the generic
// panel: a faceplate with a knob that moves nothing would be a control that
// lies.
//
// Five are drawn each in a file of its own ("lume", "talon" and "aurea" from the
// pictures in docs/images/plugins/mockups, "tape" the machine itself, "echo" the
// tape echo). The rest are a
// rack panel laid out from a table (plugin_face_racks.cpp, kind "rack").
// The names are ours (SN-...); no brand, no model.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::ui {

// Dial: a rotary switch of many positions (a note value), printed along the radius.
enum class FaceControlKind { BigKnob, SmallKnob, Toggle, Selector, Dial };

struct FaceControl {
    const char* key;    // PluginParam::key
    const char* label;  // printed under it
    FaceControlKind kind;
    int row;            // 0 the big knobs, 1 to 3 under them
    // A big knob: its printed scale, least first. A selector: its positions.
    std::vector<std::string> marks;
    // Live only while the parameter `enabled_key` stands at step `enabled_step`
    // (a Modern-only knob while the Classic engine runs). Empty: always live.
    // A control that does not apply is not drawn (it was greyed until
    // 2026-12-27; the owner read a greyed knob as a broken one). Its slot is
    // kept, so the rest of the panel does not move.
    const char* enabled_key = "";
    int enabled_step = 0;
    // The band it belongs to, 1-based, 0 none: every control of one band is
    // lettered in that band's colour (the graph's node colour of the same
    // number), so a gain and its frequency read as one band.
    int band = 0;
    // Stands under the row-0 control of this index instead of taking the next
    // even slot of its row, so a band's knobs make one column. -1: even slots.
    int column = -1;
    // Two more conditions, each on top of `enabled_key` and hidden the same
    // way. Live only while the choice `among_key` stands at one of `among`
    // (a macro that only some roles have a path for). Empty: no condition.
    const char* among_key = "";
    std::vector<int> among;
    // Live only while the knob `from_key` stands at or past `from_position`
    // of its travel, 0 to 1 (a detector that needs the look-ahead to be on).
    const char* from_key = "";
    double from_position = 0.0;
    // A big knob that turns against its parameter: its greatest printed value
    // is the parameter's least (a trigger level lettered SENSITIVITY).
    bool invert = false;
    // Not on the front panel: listed under it behind "Advanced", and there
    // only while its conditions above hold.
    bool advanced = false;
};

// A band of a rack faceplate's second unit (FaceBandStrip.qml): the tab that
// picks it, and the meter that says how far it has moved ("" for none).
struct FaceBandTab {
    int band;  // as FaceControl::band
    const char* tag;
    const char* name;
    const char* meter;
};

// A rack faceplate, as a table.
struct FaceRack {
    const char* native;   // the processor's directory under plugins/native
    const char* name;     // its catalog name, for a format whose id is not the URI
    const char* product;  // the name printed on the panel
    const char* line;     // what it is, under the name
    std::uint32_t top, bottom, ink;  // panel paint, top and bottom, and lettering (ARGB)
    const char* finish;   // "paint", "brushed", "hammer" or "grain"
    int units;            // 2, 3 or 4 rack units high
    const char* look;     // its big knobs: "pointer", "knurled" or "fluted"
    bool meter;           // a gain-reduction meter, when the plug-in publishes one
    std::vector<FaceControl> controls;
    // A unit with no gain reduction to show (a generator) names the meters of
    // its readout window instead: a number (a tracked frequency) and a bar
    // (a level). The window shows only what the plug-in declares.
    const char* readout = "";  // meter id of the number
    const char* bar = "";      // meter id of the level bar
    // A unit with a window of its own names it. "bass_mono" draws the curve its controls
    // shape (it reads the parameters only) and "resonance" the cuts the unit publishes: both
    // always shown. "tuner" and "imager" read the plug-in's meters and are shown when it
    // declares them. "rider" is a fader that moves with the meter "ride" (AS Vocal Rider).
    const char* curve = "";
    // Parameters the processor keeps only so an old session loads (a retired
    // id: nothing reads it while running). No control on the panel and no row
    // in the list under it; the id, its state and its automation are untouched.
    std::vector<const char*> retired;
    // The meter id of a detector's level over its trigger point, drawn as a bar
    // under the gain-reduction meter; shown only when the plug-in declares it.
    const char* trigger = "";
    // More controls a band than a column can hold: a second unit under the first
    // with the picked band's own, `column` being the place on it. Empty: none.
    std::vector<FaceBandTab> tabs = {};
    std::vector<FaceControl> detail = {};
    // A meter that reads 1 while the unit cannot do its job (no model loaded),
    // and the words the name plate then shows. Empty: none.
    const char* warning = "";
    const char* warning_text = "";
    // A panel drawn in a file of its own that takes this one's place while the
    // choice `variant_key` stands at step `variant_from` or past it (ADR-0417):
    // "heads" (FaceplateHeads.qml) or "cabs" (FaceplateCabs.qml). It is used
    // only when the plug-in has every one of `variant_params`, the parameters
    // the table above has no control for; those are never listed as loose knobs,
    // since away from the variant they move nothing.
    const char* variant = "";
    const char* variant_key = "";
    int variant_from = 0;
    std::vector<const char*> variant_params = {};
};

struct Faceplate {
    std::string kind;      // what InsertModel::panelFaceplate says: "lume", "talon", "aurea", "tape", "echo", "dehum", "stereolock", "mastering2", "consoleeq", "channel", "drumtrigger", "rack"
    std::string native;
    std::string name;
    std::string product;
    std::vector<std::string> required;  // PluginParam::key of every control on it
    const FaceRack* rack = nullptr;     // the table, for kind "rack"
};

const std::vector<FaceRack>& face_racks();
// The second table (plugin_face_racks_more.cpp): the modulation, tone and utility units.
std::vector<FaceRack> more_racks();
// The third (plugin_face_racks_rest.cpp): the units that also have an editor of their own.
std::vector<FaceRack> rest_racks();

// Every faceplate there is, in a fixed order: the three drawn ones, then the racks.
const std::vector<Faceplate>& faceplates();

// The faceplate of `p`, or nullptr: not one of ours, or a parameter the
// panel needs is not in the entry.
const Faceplate* faceplate_for(const api::PluginInfo& p);

// One letter per kind, as the panel's table carries it: K, k, T, S, D.
const char* face_control_letter(FaceControlKind kind);

}  // namespace sonora::ui
