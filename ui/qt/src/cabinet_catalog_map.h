// SPDX-License-Identifier: GPL-3.0-or-later
//
// common/cabinets as the faceplates read it (ADR-0417): panelFaceSpec.cabinets.
//   list      [{choice, name, open, slanted, width, height, matched, shape,
//               speakers: [{x, y, radius}]}]          `shape`: has a speaker choice
//   speakers  [{name, inches, watts, magnet, ohms, resonance, low, high, sensitivity}]
//   mics      [{name, kind, low, high}]
//   spots     [{name, radius}]                          in the order of "position"
//   partners  [{voice, cabinet, speaker, mic, sourced}]
//   maxDistance
// A figure with no source is 0 and a magnet with none is "": the panel leaves
// the line out.
#pragma once

#include <QVariantMap>

namespace sonora::ui {

QVariantMap cabinet_catalog_map();

}  // namespace sonora::ui
