// SPDX-License-Identifier: GPL-3.0-or-later
//
// The values a new insert starts with (insert_start.h) against the processors'
// own sources: every symbol is a parameter of that processor and every value is
// inside its range, so a renamed parameter fails here and not in a session.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>

#include "sonora/model/insert_start.h"

using namespace sonora::model;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

namespace {

PluginRef lv2(const std::string& id) { return PluginRef{PluginFormat::Lv2, id, "", ""}; }

int every_value_is_a_parameter() {
    int found = 0;
    for (const char* name : {"compressor", "fet", "varimu", "saturator", "tube", "transient", "transformer", "limiter"}) {
        std::ifstream f(std::string(SONORA_NATIVE_DIR) + "/" + name + "/src/" + name + ".cpp");
        std::stringstream text;
        text << f.rdbuf();
        const std::string source = text.str();
        CHECK(!source.empty());
        const auto stereo = insert_start_params(lv2(std::string("urn:sonora:native:") + name));
        CHECK(!stereo.empty());
        CHECK(stereo == insert_start_params(lv2(std::string("urn:sonora:native:") + name + "-mono")));
        for (const ParamValue& v : stereo) {
            // {"symbol", "Name", Unit::X, Taper::Y, min, max, default, ...
            const std::regex row("\\{\"" + v.key +
                                 "\", \"[^\"]*\", Unit::\\w+, Taper::\\w+, (-?[0-9.]+)f, (-?[0-9.]+)f, (-?[0-9.]+)f");
            std::smatch m;
            if (!std::regex_search(source, m, row)) {
                std::fprintf(stderr, "FAIL %s has no parameter \"%s\"\n", name, v.key.c_str());
                return 1;
            }
            CHECK(v.value >= std::strtof(m[1].str().c_str(), nullptr) && v.value <= std::strtof(m[2].str().c_str(), nullptr));
            // A start that is the default says nothing and would only hide a change of it.
            CHECK(v.value != std::strtof(m[3].str().c_str(), nullptr));
            ++found;
        }
    }
    CHECK(found == 14);
    return 0;
}

int others_start_at_their_defaults() {
    CHECK(insert_start_params(lv2("urn:sonora:native:eq")).empty());
    CHECK(insert_start_params(lv2("urn:sonora:native:fetish")).empty());
    CHECK(insert_start_params(lv2("http://example.org/compressor")).empty());
    CHECK(insert_start_params(PluginRef{PluginFormat::Vst3, "urn:sonora:native:fet", "", ""}).empty());
    // The tuner's key still arrives through the one call the interface makes.
    SessionKey key;
    CHECK(new_insert_params(lv2("urn:sonora:native:tuner"), key).empty());
    CHECK(new_insert_params(lv2("urn:sonora:native:fet"), key) == insert_start_params(lv2("urn:sonora:native:fet")));
    return 0;
}

}  // namespace

int main() {
    if (every_value_is_a_parameter() || others_start_at_their_defaults()) return 1;
    std::printf("model insert start: ok\n");
    return 0;
}
