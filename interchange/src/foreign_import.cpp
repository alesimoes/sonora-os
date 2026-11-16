// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/interchange/foreign_import.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <memory>

#include "convert_internal.h"
#include "convert_ptx.h"
#include "sonora/interchange/aaf_import.h"

namespace sonora::interchange {

namespace fs = std::filesystem;

namespace {

std::string lower_ext(const std::string& path) {
    std::string e = fs::path(path).extension().string();
    std::transform(e.begin(), e.end(), e.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return e;
}

bool aaf_reader_built() {
    std::unique_ptr<AafReader> r(make_libaaf_reader());
    return r != nullptr;
}

FormatSupport format(const char* ext, const char* label, bool built, const char* library,
                     const char* option) {
    FormatSupport f;
    f.extension = ext;
    f.label = label;
    f.available = built;
    if (!built) {
        f.missing = library;
        f.how_to_enable = std::string("install ") + library +
                          ", then configure the build with -D" + option +
                          "=ON (and -DCMAKE_PREFIX_PATH where it is installed)";
    }
    return f;
}

ForeignSummary summarise(const model::Snapshot& snap) {
    ForeignSummary s;
    if (!snap.edit) return s;
    s.tracks = static_cast<int>(snap.edit->tracks.size());
    for (const auto& t : snap.edit->tracks) {
        for (const auto& pl : t->playlists) {
            for (const model::Region& r : pl->regions) {
                ++s.clips;
                if (r.fade_in.length > 0 || r.fade_out.length > 0) ++s.clips_with_fades;
                if (r.gain_db != 0.0f || !r.gain_line.empty()) ++s.clips_with_gain;
            }
        }
        for (const auto& pl : t->midi_playlists) s.clips += static_cast<int>(pl->regions.size());
    }
    return s;
}

}  // namespace

std::vector<FormatSupport> foreign_format_support() {
    return {
        format(".ptx", "Pro Tools session", ptx_reader_built(), "libptformat",
               "SONORA_WITH_LIBPTFORMAT"),
        format(".aaf", "AAF composition", aaf_reader_built(), "LibAAF", "SONORA_WITH_LIBAAF"),
        format(".omf", "OMF composition", true, "", ""),
        format(".mid", "Standard MIDI File", true, "", ""),
    };
}

const FormatSupport* foreign_format_for(const std::vector<FormatSupport>& all,
                                        const std::string& path) {
    std::string e = lower_ext(path);
    if (e == ".midi") e = ".mid";
    for (const FormatSupport& f : all)
        if (f.extension == e) return &f;
    return nullptr;
}

bool scan_foreign_missing_media(const std::string& in, std::vector<std::string>& missing,
                                std::string& error) {
    missing.clear();
    const std::string ext = lower_ext(in);
    if (ext != ".ptx" && ext != ".aaf") return true;
    try {
        return ext == ".ptx" ? ptx_missing_media(in, missing, error)
                             : aaf_missing_media(in, missing, error);
    } catch (const std::exception& e) {
        error = in + ": " + e.what();
    } catch (...) {
        error = in + ": unreadable";
    }
    return false;
}

bool import_foreign(const std::string& in, const std::string& dest, ForeignImportResult& out,
                    const ForeignProgress& progress) {
    out = ForeignImportResult{};
    const std::vector<FormatSupport> all = foreign_format_support();
    const FormatSupport* f = foreign_format_for(all, in);
    if (!f) {
        out.error = in + ": not a .ptx, .aaf, .omf or .mid file";
        return false;
    }
    if (!f->available) {
        out.error = f->label + "s need " + f->missing + ", which this build does not include; " +
                    f->how_to_enable;
        return false;
    }
    const fs::path folder = fs::absolute(fs::path(dest)).parent_path();
    std::error_code ec;
    const bool existed = fs::exists(folder, ec);
    model::Snapshot snap;
    bool ok = false;
    // A hostile file may throw from a reader; the caller must get a message.
    try {
        ok = import_by_extension(in, dest, snap, out.report, out.error, progress);
    } catch (const std::exception& e) {
        out.error = in + ": " + e.what();
    } catch (...) {
        out.error = in + ": unreadable";
    }
    if (!ok) {
        if (out.error.empty()) out.error = in + ": the conversion failed";
        // Half a session in a folder this call made would look like one.
        if (!existed) fs::remove_all(folder, ec);
        return false;
    }
    if (progress) progress("Done", 1, 1);
    out.summary = summarise(snap);
    out.session_file = dest;
    return true;
}

}  // namespace sonora::interchange
