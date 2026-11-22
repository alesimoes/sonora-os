// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora_make_factory_presets OUT_DIR: writes every factory preset to
// OUT_DIR/<family>/<slug>-<hash8>.preset.json, the layout of the read-only
// tier (preset_library.h). Run at install time; the output is reproducible
// (same build, same bytes), so a package never holds a hand-edited file.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "sonora/presets/factory_presets.h"
#include "sonora/presets/preset_codec.h"
#include "sonora/presets/preset_library.h"

int main(int argc, char** argv) {
    using namespace sonora::presets;
    if (argc != 2) {
        std::fprintf(stderr, "usage: sonora_make_factory_presets OUT_DIR\n");
        return 2;
    }
    namespace fs = std::filesystem;
    int written = 0;
    for (Family family : all_families()) {
        for (const Preset& p : factory_presets(family)) {
            std::string bytes;
            Errors errors;
            if (!write_preset(p, bytes, errors)) {
                std::fprintf(stderr, "%s: %s\n", p.name.c_str(), describe(errors).c_str());
                return 1;
            }
            const fs::path dir = fs::path(argv[1]) / to_string(family);
            std::error_code ec;
            fs::create_directories(dir, ec);
            if (ec) {
                std::fprintf(stderr, "cannot create %s\n", dir.string().c_str());
                return 1;
            }
            std::ofstream out(dir / preset_file_name(family, p.name), std::ios::binary);
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            if (!out) {
                std::fprintf(stderr, "cannot write %s\n", p.name.c_str());
                return 1;
            }
            ++written;
        }
    }
    std::printf("%d factory presets\n", written);
    return 0;
}
