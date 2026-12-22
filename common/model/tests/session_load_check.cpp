// SPDX-License-Identifier: GPL-3.0-or-later
//
// session_load_check FILE: opens a session file with the real loader
// (model::deserialize) and exits 1, printing the loader's refusal with its
// key path, when it is refused. The rack-session test uses it so a generated
// session that the app could not open fails the test, not the owner.
#include <cstdio>
#include <fstream>
#include <sstream>

#include "sonora/model/session_file.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: session_load_check FILE\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 2;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    sonora::model::Loaded loaded;
    sonora::model::LoadError error;
    if (!sonora::model::deserialize(ss.str(), loaded, error)) {
        std::fprintf(stderr, "refused: %s\n", error.text().c_str());
        return 1;
    }
    return 0;
}
