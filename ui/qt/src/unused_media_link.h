// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Remove Unused Audio dialog and the Session Trash window need of
// the engine (ADR-0358), injected so a test drives them with no window; and
// the two ways they write a size and a date.
#pragma once

#include <QString>
#include <cstdint>
#include <functional>
#include <string>

#include "engine_adapter.h"

namespace sonora::ui {

struct UnusedMediaLink {
    // The engine is attached and its Hello announces session.unused_media.
    std::function<bool()> available;
    std::function<bool()> recording;
    // Queues the command; its seq, 0 when it could not be sent.
    std::function<uint64_t(const char* command, const std::string& argument)> send;
    // A held notice: kept until the operator dismisses it.
    std::function<void(const QString& text)> notice;
};

QString media_size_text(uint64_t bytes);
// Local date and time of Unix milliseconds.
QString media_date_text(uint64_t ms);
// "1 file", "3 files".
QString media_files_text(uint64_t files);
// A refused or failed reply as words. `why` is set to the engine's refusal
// when the reply carries one; a lost link or an unknown command does not.
QString media_refusal_text(const CommandOutcome& r, uint32_t* why = nullptr);

}  // namespace sonora::ui
