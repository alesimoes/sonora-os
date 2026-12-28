// SPDX-License-Identifier: GPL-3.0-or-later
//
// lv2_state_text: what a plugin saves comes back through lilv unchanged, is
// written without a line on stderr, and states saved before it still restore.
#include "lv2_state_text.h"
#include "urid_map.h"

#include <lilv/lilv.h>
#include <lv2/atom/atom.h>

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

namespace {

int failures = 0;
#define CHECK(x)                                                        \
    do {                                                                \
        if (!(x)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);    \
            ++failures;                                                 \
        }                                                               \
    } while (0)

const char* const kPlugin = "urn:sonora:test:state";
const char* const kState = "urn:sonora:plugin-state";

struct Value {
    std::string type, bytes;
    bool operator==(const Value& o) const { return type == o.type && bytes == o.bytes; }
};

struct Fake {
    sonora::plugin_host::UridMap urids;
    std::map<std::string, Value> held, restored;
};

LV2_URID id(Fake& f, const std::string& uri) { return f.urids.map(uri.c_str()); }

LV2_State_Status save(LV2_Handle h, LV2_State_Store_Function store, LV2_State_Handle to, uint32_t,
                      const LV2_Feature* const*) {
    Fake& f = *static_cast<Fake*>(h);
    for (const auto& [key, v] : f.held)
        store(to, id(f, key), v.bytes.data(), v.bytes.size(), id(f, v.type),
              LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE);
    return LV2_STATE_SUCCESS;
}

LV2_State_Status restore(LV2_Handle h, LV2_State_Retrieve_Function retrieve, LV2_State_Handle from, uint32_t,
                         const LV2_Feature* const*) {
    Fake& f = *static_cast<Fake*>(h);
    for (const char* name : {"#target", "#empty", "#absolute", "#data"}) {
        const std::string key = std::string(kPlugin) + name;
        size_t size = 0;
        uint32_t type = 0, flags = 0;
        const void* v = retrieve(from, id(f, key), &size, &type, &flags);
        if (v != nullptr) f.restored[key] = {f.urids.unmap(type), std::string(static_cast<const char*>(v), size)};
    }
    return LV2_STATE_SUCCESS;
}

const LV2_State_Interface kIface = {save, restore};
const void* extension_data(const char* uri) {
    return std::strcmp(uri, LV2_STATE__interface) == 0 ? &kIface : nullptr;
}

bool restore_text(LilvWorld* world, Fake& f, const std::string& text) {
    LilvState* state = lilv_state_new_from_string(world, f.urids.map_feature(), text.c_str());
    if (state == nullptr) return false;
    LV2_Descriptor descriptor{};
    descriptor.extension_data = extension_data;
    LilvInstance instance{&descriptor, &f, nullptr};
    f.restored.clear();
    lilv_state_restore(state, &instance, nullptr, nullptr, 0, nullptr);
    lilv_state_free(state);
    return true;
}

// Everything `work` writes to stderr.
template <typename Work>
std::string stderr_of(Work work) {
    std::fflush(stderr);
    std::FILE* into = std::tmpfile();
    const int before = dup(2);
    dup2(fileno(into), 2);
    work();
    std::fflush(stderr);
    dup2(before, 2);
    close(before);
    std::string out;
    std::rewind(into);
    for (int c = std::fgetc(into); c != EOF; c = std::fgetc(into)) out.push_back(static_cast<char>(c));
    std::fclose(into);
    return out;
}

Value path(const std::string& s) { return {LV2_ATOM__Path, s + '\0'}; }

}  // namespace

int main() {
    LilvWorld* world = lilv_world_new();
    Fake f;
    const std::string uri = kPlugin;
    f.held[uri + "#target"] = path("Plugin Files/abc/REFERENCIA esquerda.wav");
    f.held[uri + "#empty"] = path("");
    f.held[uri + "#absolute"] = path("/home/someone/kit.askit");
    f.held[uri + "#data"] = {LV2_ATOM__String, std::string("match-learned 3 2 100 -1500 250\0", 32)};

    std::string error, text;
    const std::string said = stderr_of([&] {
        text = sonora::plugin_host::lv2_state_text(kIface, &f, kPlugin, kState, nullptr, f.urids.map_feature(),
                                                   f.urids.unmap_feature(), error);
    });
    CHECK(said.empty());
    CHECK(!text.empty());
    CHECK(restore_text(world, f, text));
    CHECK(f.restored == f.held);

    // The same bytes lilv writes for it, so a session does not rename its
    // state files over nothing.
    LilvState* state = lilv_state_new_from_string(world, f.urids.map_feature(), text.c_str());
    char* theirs = nullptr;
    stderr_of([&] {
        theirs = lilv_state_to_string(world, f.urids.map_feature(), f.urids.unmap_feature(), state, kState, nullptr);
    });
    CHECK(theirs != nullptr && text == theirs);
    if (theirs != nullptr && text != theirs) std::printf("ours:\n%s\nlilv's:\n%s\n", text.c_str(), theirs);
    lilv_free(theirs);
    lilv_state_free(state);

    // A state as sessions saved it before this writer.
    const std::string old =
        "<urn:sonora:plugin-state>\n\ta pset:Preset ;\n\tlv2:appliesTo <urn:sonora:test:state> ;\n"
        "\tstate:state [\n\t\t<urn:sonora:test:state#target> \"Plugin Files/abc/ref.wav\"^^atom:Path\n\t] .\n\n";
    CHECK(restore_text(world, f, old));
    CHECK(f.restored.size() == 1 && f.restored[uri + "#target"] == path("Plugin Files/abc/ref.wav"));

    lilv_world_free(world);
    if (failures == 0) std::printf("state text: ok\n");
    return failures == 0 ? 0 : 1;
}
