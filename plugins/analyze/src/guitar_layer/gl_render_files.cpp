// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_render_files.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <utility>

#include "sonora/wav_writer.h"

namespace sonora::analyze::guitar_layer {

namespace fs = std::filesystem;

namespace {

constexpr const char kDir[] = "Audio Files";
constexpr const char kSidecarSuffix[] = ".guitarlayer.json";
constexpr std::size_t kBlock = 8192;

class Disk final : public LayerFileOps {
public:
    bool exists(const std::string& p) override {
        std::error_code ec;
        return fs::exists(p, ec);
    }
    bool make_dir(const std::string& p, std::string& error) override {
        std::error_code ec;
        fs::create_directories(p, ec);
        if (ec) error = p + ": " + ec.message();
        return !ec;
    }
    bool write_wav(const std::string& p, const std::vector<float>& mono, std::uint32_t rate, std::uint64_t tref,
                   std::string& error) override {
        WavWriter w;
        if (!w.open(p, rate, 1, WavWriter::Format::Float32, tref)) {
            error = p + ": cannot create";
            return false;
        }
        for (std::size_t at = 0; at < mono.size(); at += kBlock)
            if (!w.write(mono.data() + at, std::min(kBlock, mono.size() - at))) {
                w.close();
                error = p + ": write failed";
                return false;
            }
        if (!w.close()) {
            error = p + ": write failed";
            return false;
        }
        return true;
    }
    bool write_text(const std::string& p, const std::string& bytes, std::string& error) override {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f << bytes;
        f.flush();
        if (!f.good()) {
            error = p + ": cannot write";
            return false;
        }
        return true;
    }
    bool rename(const std::string& from, const std::string& to, std::string& error) override {
        std::error_code ec;
        fs::rename(from, to, ec);
        if (ec) error = to + ": " + ec.message();
        return !ec;
    }
    void remove(const std::string& p) override {
        std::error_code ec;
        fs::remove(p, ec);
    }
};

// Removes, on the way out, every path still listed: what a failed run wrote.
struct Undo {
    LayerFileOps& ops;
    std::vector<std::string> paths;
    ~Undo() {
        for (const std::string& p : paths) ops.remove(p);
    }
};

}  // namespace

LayerFileOps& disk_file_ops() {
    static Disk disk;
    return disk;
}

std::string layer_stem(const std::string& source_name) {
    std::string s = source_name;
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|')
            c = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    if (s.size() > 80) s.resize(80);
    return (s.empty() ? std::string("Guitar") : s) + " Layer";
}

bool write_layer_files(const std::string& session_dir, api::LayerAnalysis& a, const std::vector<float>& mono,
                       std::uint64_t time_reference, std::string& error, LayerFileOps& ops) {
    const std::string dir = (fs::path(session_dir) / kDir).string();
    if (!ops.make_dir(dir, error)) return false;
    const std::string base = layer_stem(a.source_name);
    std::string stem = base;
    for (int n = 2; ops.exists(dir + "/" + stem + ".wav") || ops.exists(dir + "/" + stem + kSidecarSuffix); ++n) {
        if (n > 9999) {
            error = dir + ": no free name for the layer";
            return false;
        }
        stem = base + " " + std::to_string(n);
    }
    api::LayerAnalysis done = a;
    done.render.track_name = base;
    done.render.audio_file = std::string(kDir) + "/" + stem + ".wav";
    done.render.sidecar = std::string(kDir) + "/" + stem + kSidecarSuffix;
    if (!api::validate_layer_analysis(done, error)) return false;

    const std::string wav = dir + "/" + stem + ".wav", sidecar = dir + "/" + stem + kSidecarSuffix;
    Undo undo{ops, {wav + ".partial", sidecar + ".partial"}};
    if (!ops.write_wav(wav + ".partial", mono, static_cast<std::uint32_t>(a.sample_rate), time_reference, error) ||
        !ops.write_text(sidecar + ".partial", api::encode_layer_analysis(done), error))
        return false;
    if (!ops.rename(wav + ".partial", wav, error)) return false;
    undo.paths.push_back(wav);
    if (!ops.rename(sidecar + ".partial", sidecar, error)) return false;
    undo.paths.clear();
    a = std::move(done);
    return true;
}

}  // namespace sonora::analyze::guitar_layer
