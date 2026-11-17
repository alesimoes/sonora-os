// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tuner follows the session key (ADR-0247 §3). Setting the key is one
// operation the interface sends: the SetSettings that stores it, and for every
// Sonora Tuner insert a SetInsertParams with its Key and Scale moved to it.
// The values then reach the plugin as any parameter move does (engine/control
// PluginHosting::post_values, the plugin's parameter ring), so the audio
// thread reads a key the way it reads every other parameter and nothing new
// runs there.
#pragma once

#include <string>

#include "sonora/model/operations.h"

namespace sonora::model {

// The Sonora Tuner's LV2 URIs, stereo and mono (plugins/native/format,
// "urn:sonora:native:<name>"), and its parameter symbols (tuner.cpp kParams).
inline constexpr const char* kTunerUri = "urn:sonora:native:tuner";
inline constexpr const char* kTunerMonoUri = "urn:sonora:native:tuner-mono";
inline constexpr const char* kTunerKeyParam = "key";
inline constexpr const char* kTunerScaleParam = "scale";
// The tuner's Scale choices for the two modes (tuner.cpp kScales: chromatic,
// major, minor, ...), as LV2 plain values.
inline constexpr float kTunerScaleMajor = 1.0f;
inline constexpr float kTunerScaleMinor = 2.0f;

// Whether an insert of this plugin is set to the session key.
bool follows_session_key(const PluginRef& plugin);

// The operation that sets the session key to `key`: a Compound labelled
// "Session Key" of the SetSettings and, when `key` is set, one
// SetInsertParams per Sonora Tuner insert on any strip. Clearing the key
// leaves every tuner where it is. False, with `why`, when the key is already
// that one, or the session holds more tuners than a compound carries.
bool session_key_operation(const Snapshot& doc, const SessionKey& key, Operation& out,
                           std::string& why);

}  // namespace sonora::model
