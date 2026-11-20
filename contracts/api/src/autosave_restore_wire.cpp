// SPDX-License-Identifier: GPL-3.0-or-later
//
// The restore Load's path prefix (ADR-0303, protocol 105). Its own file so
// wire.cpp does not grow.
#include "sonora/api/autosave_restore.h"

#include "sonora/api/messages.h"
#include "sonora/api/wire.h"

namespace sonora::api::wire {

namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

std::string encode_load(std::string_view file, std::string_view load, const LoadOptions& options) {
    if (!options.restore_autosave) return encode_load(file, load);
    std::string path(kLoadRestoreAutosavePrefix);
    path.append(file);
    return encode_save(path, load);
}

bool decode_load(std::string_view op, std::string& file, std::string_view& load,
                 LoadOptions& options, std::string& error) {
    options = LoadOptions{};
    const std::size_t end = op.find('\0');
    const std::string_view prefix = kLoadRestoreAutosavePrefix;
    if (end == std::string_view::npos || !starts_with(op.substr(0, end), prefix)) {
        return decode_load(op, file, load, error);
    }
    if (end - prefix.size() > kMaxSavePath) {
        error = "a session open whose path is over " + std::to_string(kMaxSavePath) + " bytes";
        return false;
    }
    const std::string_view path = op.substr(prefix.size(), end - prefix.size());
    if (starts_with(path, kLoadTemplatePrefix) || !is_absolute_folder(std::string(path))) {
        error = "a restore from autosave names a saved session file by its absolute path, not \"" +
                std::string(path) + "\"";
        return false;
    }
    file.assign(path.data(), path.size());
    load = op.substr(end + 1);
    options.restore_autosave = true;
    return true;
}

}  // namespace sonora::api::wire
