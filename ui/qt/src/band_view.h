// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the banded panel draws, from a plug-in's layout hint and its values
// (ADR-0308, docs/design/multiband-faceplate.md): the active bands low to
// high with their name, Hz span, colour slot, knobs, solo and bypass; the
// crossovers between them with the limits each keeps; and the parameters no
// band owns, which stay in a generic section. The interface never tests the
// plug-in's id: a plug-in that declares layout kind Bands gets this view,
// every other one the generic panel. An inactive band has no entry at all.
#pragma once

#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <string>

#include "sonora/api/messages.h"

namespace sonora::ui {

using BandValueOf = std::function<float(const api::PluginParam&)>;

// True when the plug-in declares a banded layout this version can draw.
bool band_layout_usable(const api::PluginInfo& plugin);

// {active: false} for a plug-in with no usable layout, else
// {active, count, countKey, crossovers: [...], columns: [...], globals:
// [section], curve: {...}, grMeters: [ids]}. `panel_params` are the panel's
// parameter entries (InsertModel::panelParams), reused for the knobs.
QVariantMap band_view(const api::PluginInfo& plugin, const QVariantList& panel_params, const BandValueOf& value_of);

// The parameter and the value an edit of crossover `index` to `hz` ends on,
// after the limits against its neighbours. False when there is no such
// active crossover.
bool band_crossover_target(const api::PluginInfo& plugin, const BandValueOf& value_of, int index, double hz,
                           const api::PluginParam*& param, float& value);

// The ends the crossover can reach now, low or high.
bool band_crossover_limit(const api::PluginInfo& plugin, const BandValueOf& value_of, int index, bool high,
                          double& hz);

// The parameter of active crossover `index` (its range and default); null
// when there is none.
const api::PluginParam* band_crossover_param(const api::PluginInfo& plugin, const BandValueOf& value_of, int index);

// Which active crossover `key` is, or -1: so a knob of the faceplate, a typed
// value and a reset keep the same limits as the strip's handles.
int band_crossover_index(const api::PluginInfo& plugin, const BandValueOf& value_of, const std::string& key);

}  // namespace sonora::ui
