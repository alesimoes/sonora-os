// SPDX-License-Identifier: GPL-3.0-or-later
//
// Rotated autosave copies (ADR-0303 §4): after an autosave lands, a copy
// "<stem>.autosave.<yyyymmdd-hhmmss>.sonora" beside it in "Session File
// Backups/", the newest `keep` kept. The plain "<stem>.autosave.sonora"
// stays the newest, so older readers keep working. The saver thread's
// alone; never reached from Session::process().
#pragma once

#include <cstddef>
#include <map>
#include <string>

#include "sonora/session_files/session_folder.h"

namespace sonora {

class AutosaveRotation {
public:
    // Seconds since the epoch; the tests pass one.
    using Clock = long long (*)();
    // A USB stick is not churned by a 60 s autosave period: at most one copy
    // this often per autosave file.
    static constexpr long long kMinSecondsBetweenCopies = 300;

    explicit AutosaveRotation(session_files::SessionFolder::SyncDirectory sync_directory = nullptr,
                              Clock clock = nullptr);

    void set_keep(std::size_t keep) { keep_ = keep; }
    std::size_t keep() const { return keep_; }

    // After `autosave_file` was written. No copy while a take is open (the
    // cost on the target medium during a take is unmeasured, ADR-0303
    // "Unverified"), when its bytes are those of the last copy, or sooner
    // than kMinSecondsBetweenCopies after it. Then the copies past `keep`
    // are pruned by `folder`'s rule. False with `caution` when a copy could
    // not be made durable; the autosave itself is already written.
    bool after_autosave(session_files::SessionFolder& folder, const std::string& autosave_file,
                        bool take_open, std::string& caution);

    std::size_t copies_written() const { return copies_written_; }

private:
    struct Last {
        long long at = 0;
        std::size_t hash = 0;
    };
    bool write_copy(const std::string& from_bytes, const std::string& to, std::string& why);

    session_files::SessionFolder::SyncDirectory sync_directory_;
    Clock clock_;
    std::size_t keep_ = 5;
    std::map<std::string, Last> last_;
    std::size_t copies_written_ = 0;
};

}  // namespace sonora
