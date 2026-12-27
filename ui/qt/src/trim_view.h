// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the trim faceplate draws (ADR-0345, docs/design/faceplate-tonaltrim.md),
// from a plug-in's BandTrim layout hint, its values and its telemetry: the
// bars of what the trim applied, the excess it found, the meters, the
// saturation warning and the target file. Every id comes from the hint and
// from the catalog entry: the interface never tests a plug-in id, so a
// plug-in declaring the same keys gets the same panel and every other one
// the generic sections. The parameters themselves stay in those sections.
#pragma once

#include <QVariantMap>

#include <functional>
#include <string>

#include "sonora/api/messages.h"
#include "sonora/api/plugin_files.h"
#include "trim_text.h"

namespace sonora::ui {

using TrimValueOf = std::function<float(const api::PluginParam&)>;

// True when the plug-in declares a trim layout this version can draw.
bool trim_layout_usable(const api::PluginInfo& plugin);

// The Range in force, in dB, or 0 when the plug-in has no such parameter.
double trim_range_db(const api::PluginInfo& plugin, const TrimValueOf& value_of);

// Adds the frame's applied curve to the history. False when there is no
// applied curve in it (nothing is added: a missing frame must not clear a
// warning, nor raise one).
bool trim_push_history(const api::PluginInfo& plugin, const TrimValueOf& value_of, const api::PluginTelemetry& frame,
                       TrimSatHistory& history);

struct TrimInputs {
    TrimValueOf value_of;
    // Null when no frame is current (waiting or stopped): the curves and
    // meters read as not valid, never as a flat zero.
    const api::PluginTelemetry* frame = nullptr;
    const TrimSatHistory* history = nullptr;
    // Null: the File button is hidden.
    const api::PluginFileSlotInfo* file = nullptr;
    bool file_busy = false;
    // Why the last file chosen was refused; empty when none was.
    std::string file_error;
    // The strip the insert is on, for the role its name suggests.
    std::string track_name;
};

// {active: false} for a plug-in with no usable layout, else
// {active, bars, live, range, rangeMax, applied: [], excess: [], appliedLimit,
//  excessLimit, sustained: [bool], meters: {in, out, sat, rms, abComp},
//  readout, warning: {on, text}, file: {visible, slot, name, path, base, busy,
//  error, extensions, selectKey, selectStep, selected}}. selectKey is the
//  choice parameter named like the slot whose "File" step puts the file in
//  use (empty: the plug-in has none, a loaded file is always in use).
QVariantMap trim_view(const api::PluginInfo& plugin, const TrimInputs& in);

}  // namespace sonora::ui
