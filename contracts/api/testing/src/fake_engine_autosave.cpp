// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's restore from autosave (ADR-0303, protocol 105): a Load with
// restore opens the autosave a test scripted for the file, keeping the file
// as the session's saved file, and DiscardAutosave opens the file's bytes
// again and sets the autosave aside. In memory: the fake reads no file.
#include "sonora/api/fake_engine.h"

#include <filesystem>
#include <string>
#include <utility>

#include "sonora/api/autosave_restore.h"

namespace sonora::api::testing {

void FakeEngine::set_autosave(const std::string& file, std::string bytes, uint64_t saved_at_ms) {
    autosaves_[file] = ScriptedAutosave{std::move(bytes), saved_at_ms};
}

bool FakeEngine::restore_op(const std::string& op, std::string& plain, uint64_t& restored_at,
                            std::string& why) {
    std::string file;
    std::string_view bytes;
    LoadOptions options;
    restored_at = 0;
    if (!wire::decode_load(op, file, bytes, options, why)) return false;
    opening_file_.clear();
    opening_bytes_.clear();
    std::error_code ec;
    const bool saved = options.restore_autosave ||
                       (!file.empty() && std::filesystem::is_regular_file(file, ec));
    if (saved) {
        opening_file_ = file;
        opening_bytes_.assign(bytes.data(), bytes.size());
    }
    const auto found = options.restore_autosave ? autosaves_.find(file) : autosaves_.end();
    if (found == autosaves_.end()) {
        plain = options.restore_autosave ? wire::encode_load(file, bytes) : op;
        return true;
    }
    restored_at = found->second.saved_at_ms;
    plain = wire::encode_load(file, found->second.bytes);
    return true;
}

void FakeEngine::note_opened() {
    saved_file_ = std::move(opening_file_);
    saved_bytes_ = std::move(opening_bytes_);
    opening_file_.clear();
    opening_bytes_.clear();
    // A scan's token and the trash belong to the session that was open.
    unused_report_ = UnusedMediaReport{};
    trash_.clear();
}

bool FakeEngine::discard_autosave(std::string& why) {
    if (saved_file_.empty()) {
        why = "this session has no saved file to revert to";
        return false;
    }
    opening_file_ = saved_file_;
    opening_bytes_ = saved_bytes_;
    if (!load(wire::encode_load(saved_file_, saved_bytes_), why)) return false;
    autosaves_.erase(saved_file_);
    ++autosaves_discarded_;
    return true;
}

}  // namespace sonora::api::testing
