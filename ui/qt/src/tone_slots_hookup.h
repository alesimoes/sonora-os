// SPDX-License-Identifier: GPL-3.0-or-later
//
// Connects the tone library picker of the amp and cabinet panels and the
// missing-model dialog (docs/user/tone-library.md) to the engine link, the
// session and the insert panel, and publishes them to QML as the context
// properties "toneSlotPicker", "toneCabPicker" (the amp's cabinet response)
// and "missingModels". main.cpp calls this once.
//
// plugin.file.get and plugin.file.set have one reply hook each, shared by
// everything that sends them: the trim panel is asked first, then the picker,
// then the dialog; a set reply none of them sent goes to `unclaimed_set`
// (Tone Match's Apply).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "missing_models_controller.h"
#include "tone_slot_picker_controller.h"

class QQmlContext;

namespace sonora::ui {

class ControlAdapter;
class InsertModel;
class SessionModel;
class ShellModel;

struct ToneSlots {
    std::unique_ptr<ToneSlotPickerController> picker;
    std::unique_ptr<ToneSlotPickerController> cab_picker;
    std::unique_ptr<MissingModelsController> missing;
};

std::unique_ptr<ToneSlots> wire_tone_slots(
    ControlAdapter& engine, ShellModel& model, SessionModel& session, InsertModel& inserts, QQmlContext* context,
    std::function<void(uint64_t seq, bool ok, const std::string& message)> unclaimed_set);

}  // namespace sonora::ui
