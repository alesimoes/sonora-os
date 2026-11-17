// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <memory>

#include "sonora/audio_import.h"
#include "sonora/interchange/aaf_import.h"
#include "sonora/interchange/foreign_import.h"
#include "sonora/interchange/interchange.h"
#include "sonora/interchange/omf_import.h"
#include "convert_ptx.h"
#include "mxf_essence.h"
#include "essence_lookup.h"

namespace sonora::interchange {

namespace fs = std::filesystem;

namespace {

const char* kUsage =
    "usage: sonora-convert smf-import <in.mid> <out.sonora>\n"
    "       sonora-convert aaf-import <in.aaf> <out.sonora>\n"
    "       sonora-convert omf-import <in.omf> <out.sonora>\n"
    "       sonora-convert ptx-import <in.ptx> <out.sonora>\n"
    "       sonora-convert import     <in.mid|in.aaf|in.omf|in.ptx> <out.sonora>\n"
    "       sonora-convert smf-export <in.sonora> <out.mid>\n"
    "       sonora-convert session    <in.sonora> <out.sonora>\n"
    "\n"
    "smf-import   a Standard MIDI File to a new session of MIDI tracks\n"
    "aaf-import   an AAF composition; its essence is copied into Audio Files/\n"
    "omf-import   an OMF composition; embedded media is extracted into Audio Files/\n"
    "ptx-import   a Pro Tools .ptx session (needs libptformat); audio is copied into Audio Files/\n"
    "import       smf-import, aaf-import, omf-import or ptx-import, chosen by extension\n"
    "smf-export   the MIDI and instrument tracks of a session to a format 1 file\n"
    "session      a session rewritten in the current format version\n"
    "\n"
    "Offline: never run against a session an engine has open. What did not\n"
    "survive is listed on standard output. Exit 0 done, 1 failed, 2 usage.\n";

void print_report(const ConversionReport& r, std::string& out) {
    for (const std::string& d : r.dropped) out += "dropped: " + d + "\n";
    for (const std::string& a : r.approximated) out += "approximated: " + a + "\n";
}

bool has_ext(const std::string& p, const char* ext) {
    const std::string e = ext;
    return p.size() > e.size() &&
           std::equal(e.rbegin(), e.rend(), p.rbegin(), [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) ==
                      std::tolower(static_cast<unsigned char>(b));
           });
}

// A missing file is an error naming it, never a silent gap. The copy's own
// frame count replaces the length the document claimed: an AAF or OMF media
// descriptor can be shorter than its file (Pro Tools' AAF export is, by the
// handles), and the interface draws no waveform for a source whose length is
// not its file's, since it only trusts peaks of the session's length.
bool copy_essence(const std::string& aaf, const std::string& dest, model::Snapshot& snap,
                  std::string& error, const ForeignProgress& progress,
                  const fs::path& extra_dir = {}) {
    if (!snap.sources) return true;
    int total = 0, done = 0;
    for (const model::Source& s : snap.sources->sources)
        if (s.kind == model::SourceKind::Imported) ++total;
    const fs::path aaf_dir = fs::absolute(fs::path(aaf)).parent_path();
    const fs::path folder = fs::absolute(fs::path(dest)).parent_path();
    auto pool = std::make_shared<model::SourcePool>(*snap.sources);
    for (model::Source& s : pool->sources) {
        if (s.kind != model::SourceKind::Imported) continue;
        if (progress) progress("Copying audio", done++, total);
        fs::path from;
        std::string detail;
        // Media the importer itself extracted (extra_dir) is authoritative: it
        // comes from this file, whatever else sits near the input.
        EssenceFind fr = extra_dir.empty() ? EssenceFind::Missing
                                           : find_essence(extra_dir, s.path, from, detail);
        if (fr == EssenceFind::Missing) fr = find_essence(aaf_dir, s.path, from, detail);
        if (fr != EssenceFind::Found) {
            error = fr == EssenceFind::Ambiguous ? "essence file ambiguous: " + detail
                                                : "essence file not found: " + s.path;
            return false;
        }
        const fs::path to = folder / fs::path(s.path);
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        // Avid media is MXF: decoded to a temporary WAV, then imported like any other.
        fs::path wav_src = from;
        std::string why;
        const bool mxf = has_ext(from.string(), ".mxf");
        if (mxf) {
            wav_src = to.string() + ".mxf-tmp.wav";
            if (!mxf_to_wav(from.string(), wav_src.string(), why)) {
                error = from.string() + ": " + why;
                return false;
            }
        }
        ImportResult r;
        const bool ok = import_audio(wav_src.string(), to.string(), snap.settings.sample_rate,
                                     nullptr, nullptr, r, why);
        if (mxf) fs::remove(wav_src, ec);
        if (!ok) {
            error = from.string() + ": " + why;
            return false;
        }
        s.length = r.frames;
        s.format = r.floating ? model::AudioFormat::Float32 : model::AudioFormat::Int24;
    }
    snap.sources = std::move(pool);
    return true;
}

// Pro Tools opens a session with the audio it cannot find left out; so does
// this: a file that is nowhere under the AAF's folder is a gap, not an error.
AafMediaProbe media_probe_for(const std::string& aaf) {
    const fs::path dir = fs::absolute(fs::path(aaf)).parent_path();
    return [dir](const std::string& path) {
        fs::path from;
        std::string detail;
        return find_essence(dir, path, from, detail) != EssenceFind::Missing;
    };
}

bool aaf_import(const std::string& in, const std::string& dest, model::Snapshot& snap,
                ConversionReport& report, std::string& error, const ForeignProgress& progress) {
    std::unique_ptr<AafReader> reader(make_libaaf_reader());
    if (!reader) {
        error = "built without AAF support (CMake option SONORA_WITH_LIBAAF is off)";
        return false;
    }
    AafImporter importer(reader.get());
    if (!importer.can_read(in)) {
        error = in + ": not an AAF file";
        return false;
    }
    importer.set_media_probe(media_probe_for(in));
    return importer.read(in, snap, report, error) && copy_essence(in, dest, snap, error, progress) &&
           write_session(dest, snap, report, error);
}

bool omf_import(const std::string& in, const std::string& dest, model::Snapshot& snap,
                ConversionReport& report, std::string& error, const ForeignProgress& progress) {
    // Embedded media is extracted beside the session, then copied into
    // Audio Files/ by the same path the AAF import uses.
    const fs::path folder = fs::absolute(fs::path(dest)).parent_path();
    std::error_code ec;
    fs::create_directories(folder, ec);
    std::unique_ptr<Importer> importer = make_omf_importer(folder.string());
    if (!importer->can_read(in)) {
        error = in + ": not an OMF file";
        return false;
    }
    return importer->read(in, snap, report, error) &&
           copy_essence(in, dest, snap, error, progress, folder) &&
           write_session(dest, snap, report, error);
}

}  // namespace

bool aaf_missing_media(const std::string& in, std::vector<std::string>& missing,
                       std::string& error) {
    missing.clear();
    std::unique_ptr<AafReader> reader(make_libaaf_reader());
    if (!reader) {
        error = "built without AAF support (CMake option SONORA_WITH_LIBAAF is off)";
        return false;
    }
    AafImporter importer(reader.get());
    importer.set_media_probe(media_probe_for(in), &missing);
    model::Snapshot snap;
    ConversionReport report;
    return importer.read(in, snap, report, error);
}

bool import_by_extension(const std::string& in, const std::string& dest, model::Snapshot& snap,
                         ConversionReport& report, std::string& error,
                         const ForeignProgress& progress) {
    if (progress) progress("Reading " + fs::path(in).filename().string(), 0, 0);
    if (has_ext(in, ".aaf")) return aaf_import(in, dest, snap, report, error, progress);
    if (has_ext(in, ".omf")) return omf_import(in, dest, snap, report, error, progress);
    if (has_ext(in, ".ptx")) return ptx_import(in, dest, snap, report, error);
    SmfImporter importer;
    if (!importer.can_read(in)) {
        error = in + ": not a Standard MIDI File";
        return false;
    }
    return importer.read(in, snap, report, error) && write_session(dest, snap, report, error);
}

int run_convert(const std::vector<std::string>& args, std::string& out, std::string& err) {
    if (args.size() == 1 && (args[0] == "-h" || args[0] == "--help")) {
        out += kUsage;
        return 0;
    }
    if (args.size() != 3) {
        err += kUsage;
        return 2;
    }
    std::string command = args[0];
    const std::string& in = args[1];
    const std::string& dest = args[2];
    if (command == "import")
        command = has_ext(in, ".aaf") ? "aaf-import"
                  : has_ext(in, ".omf") ? "omf-import"
                  : has_ext(in, ".ptx") ? "ptx-import"
                                        : "smf-import";
    ConversionReport report;
    std::string error;
    model::Snapshot snapshot;
    bool ok = false;
    if (command == "smf-import") {
        SmfImporter importer;
        ok = importer.can_read(in) ? importer.read(in, snapshot, report, error) &&
                                         write_session(dest, snapshot, report, error)
                                   : (error = in + ": not a Standard MIDI File", false);
    } else if (command == "aaf-import") {
        ok = aaf_import(in, dest, snapshot, report, error, {});
    } else if (command == "omf-import") {
        ok = omf_import(in, dest, snapshot, report, error, {});
    } else if (command == "ptx-import") {
        ok = ptx_import(in, dest, snapshot, report, error);
    } else if (command == "smf-export") {
        SmfExporter exporter;
        ok = read_session(in, snapshot, report, error) &&
             exporter.write(snapshot, dest, report, error);
    } else if (command == "session") {
        ok = read_session(in, snapshot, report, error) &&
             write_session(dest, snapshot, report, error,
                           fs::absolute(fs::path(in)).parent_path().string());
    } else {
        err += "sonora-convert: unknown command \"" + command + "\"\n" + kUsage;
        return 2;
    }
    if (!ok) {
        err += "sonora-convert: " + error + "\n";
        return 1;
    }
    print_report(report, out);
    out += "wrote " + dest + "\n";
    return 0;
}

}  // namespace sonora::interchange
