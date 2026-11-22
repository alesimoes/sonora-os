// SPDX-License-Identifier: GPL-3.0-or-later
// Writes the generated command tools' schemas and examples into
// docs/protocol/ssp/v1 (ADR-0341): gen_ssp_command_tools <that directory>.
// The coverage test fails when the checked-in files differ from this output,
// so a catalogue change is followed by one run of this tool.
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "ssp_command_tools.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: gen_ssp_command_tools <docs/protocol/ssp/v1>\n");
        return 2;
    }
    namespace fs = std::filesystem;
    const fs::path dir = argv[1];
    fs::create_directories(dir / "examples");
    std::size_t n = 0;
    for (const auto& f : sonora::api::ssptools::generate_command_tools()) {
        std::ofstream out(dir / f.path, std::ios::binary | std::ios::trunc);
        out << f.content;
        if (!out) {
            std::fprintf(stderr, "cannot write %s\n", f.path.c_str());
            return 1;
        }
        ++n;
    }
    std::printf("gen_ssp_command_tools: wrote %zu files\n", n);
    return 0;
}
