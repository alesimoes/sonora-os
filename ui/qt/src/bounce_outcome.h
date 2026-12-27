// SPDX-License-Identifier: GPL-3.0-or-later
//
// How a bounce ended, read for the Bounce window (ADR-0306, protocol 109):
// which panel variant, its words, the dropout chips and the paths. Pure: the
// engine's event in, strings out, so a test needs no window and the QML draws
// words it did not compose. The rule it keeps: a bounce with dropouts, or one
// whose report cannot be read, is never worded or coloured as a clean "Saved".
#pragma once

#include <QString>
#include <QVariantList>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/bounce.h"
#include "sonora/api/bounce_report.h"

namespace sonora::ui {

class BounceOutcome {
public:
    // The variant the panel shows; the QML picks its colours from `kindWord()`.
    enum class Kind {
        None,
        Ok,            // clean file, absolute path known
        RelativeOnly,  // an engine without the report: the relative line only
        Dropouts,      // file kept, with gaps
        Stopped,       // stop_on_dropout abandoned the file
        Failed,
        Cancelled,
        Stems,         // one file each: the folder is the result
        Unreadable,    // finished, but the report could not be read
    };

    BounceOutcome() = default;
    // `files`: the stems' file count (the event's insert); `rate`: frames per
    // second of the file, to turn a dropout's frame into a time.
    static BounceOutcome from_event(api::BounceState state, const std::string& text, bool stems,
                                    uint64_t files, uint32_t rate);

    Kind kind() const { return kind_; }
    // "ok", "dropouts", ... for the QML; empty for None.
    QString kindWord() const;
    // The first line of the panel.
    QString title() const { return title_; }
    // The one short line held in the footer.
    QString notice() const { return notice_; }
    QString fileName() const { return name_; }
    // Absolute path of the file (stems: empty, the folder is derived from the
    // session folder and relativeFolder()).
    QString absolutePath() const { return absolute_; }
    QString relativePath() const { return relative_; }
    int dropoutCount() const { return static_cast<int>(count_); }
    // {time, word, why, frame} per listed dropout, in order.
    QVariantList dropouts() const;
    // "Showing the first 256 of 1 340 positions." or empty.
    QString listNote() const;
    // "-11.5 LUFS, true peak -1.0 dBTP, gain +3.2 dB"; empty when the engine
    // sent no measure.
    QString measureText() const;
    // Why the file is under the loudness asked for, or empty.
    QString shortText() const;
    int fileCount() const { return static_cast<int>(files_); }
    bool hasFile() const { return kind_ == Kind::Ok || kind_ == Kind::Dropouts; }

    static QString kindName(api::BounceDropoutKind kind);
    static QString kindWhy(api::BounceDropoutKind kind);
    static QString timeText(uint64_t frame, uint32_t rate);

private:
    Kind kind_ = Kind::None;
    QString title_;
    QString notice_;
    QString name_;
    QString absolute_;
    QString relative_;
    uint32_t count_ = 0;
    uint64_t files_ = 0;
    uint32_t rate_ = 0;
    std::vector<api::BounceDropout> dropouts_;
    api::BounceMeasure measure_;
};

}  // namespace sonora::ui
