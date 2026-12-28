// SPDX-License-Identifier: GPL-3.0-or-later
//
// Writes the bundle driver's two synthetic kits, which must sound different
// on the default drum: the second one's kick is the fake snare.
#include <cstdio>
#include <string>

#include "sonora/drumkit/fakes.h"
#include "sonora/drumkit/kit_file.h"

int main(int argc, char** argv) {
    namespace dk = sonora::drumkit;
    if (argc != 3) return 2;
    const dk::DrumKit a = dk::fake_kit();
    dk::DrumKit b = dk::fake_kit();
    b.name = "Test kit, other";
    b.samples[0].audio = b.samples[1].audio;
    b.samples[0].level_db = b.samples[1].level_db;
    std::string error;
    if (!dk::write_kit(argv[1], a, error) || !dk::write_kit(argv[2], b, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    return 0;
}
