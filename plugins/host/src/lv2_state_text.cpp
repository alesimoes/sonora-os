// SPDX-License-Identifier: GPL-3.0-or-later
#include "lv2_state_text.h"

#include <lv2/atom/atom.h>
#include <lv2/presets/presets.h>
#include <serd/serd.h>
#include <sratom/sratom.h>

#include <map>
#include <vector>

namespace sonora::plugin_host {

namespace {

struct Property {
    LV2_URID type = 0;
    std::vector<uint8_t> value;
};

// By key URID, the order lilv writes them in, so an unchanged state keeps
// its bytes and with them its file name in the session.
using Properties = std::map<LV2_URID, Property>;

LV2_State_Status store_property(LV2_State_Handle handle, uint32_t key, const void* value, size_t size,
                                uint32_t type, uint32_t flags) {
    if (key == 0 || value == nullptr) return LV2_STATE_ERR_UNKNOWN;
    // A state that is not plain data cannot be written down.
    if (!(flags & LV2_STATE_IS_POD)) return LV2_STATE_ERR_BAD_FLAGS;
    Properties& all = *static_cast<Properties*>(handle);
    if (all.count(key) != 0) return LV2_STATE_SUCCESS;  // the first store wins, as in lilv
    const auto* bytes = static_cast<const uint8_t*>(value);
    all[key] = Property{type, std::vector<uint8_t>(bytes, bytes + size)};
    return LV2_STATE_SUCCESS;
}

const uint8_t* u(const char* s) { return reinterpret_cast<const uint8_t*>(s); }

void set_prefixes(SerdEnv* env) {
    const auto set = [env](const char* name, const char* uri) {
        serd_env_set_prefix_from_strings(env, u(name), u(uri));
    };
    set("atom", LV2_ATOM_PREFIX);
    set("lv2", LV2_CORE_PREFIX);
    set("pset", LV2_PRESETS_PREFIX);
    set("rdf", "http://www.w3.org/1999/02/22-rdf-syntax-ns#");
    set("rdfs", "http://www.w3.org/2000/01/rdf-schema#");
    set("state", LV2_STATE_PREFIX);
    set("xsd", "http://www.w3.org/2001/XMLSchema#");
}

class Writer {
public:
    Writer(LV2_URID_Map* map, LV2_URID_Unmap* unmap) : unmap_(unmap), env_(serd_env_new(nullptr)) {
        set_prefixes(env_);
        writer_ = serd_writer_new(SERD_TURTLE,
                                  static_cast<SerdStyle>(SERD_STYLE_RESOLVED | SERD_STYLE_ABBREVIATED |
                                                         SERD_STYLE_CURIED),
                                  env_, &SERD_URI_NULL, serd_chunk_sink, &chunk_);
        // No @prefix lines: lilv_state_to_string() writes none, and its reader
        // knows these.
        sratom_ = sratom_new(map);
        sratom_set_sink(sratom_, nullptr, reinterpret_cast<SerdStatementSink>(serd_writer_write_statement),
                        reinterpret_cast<SerdEndSink>(serd_writer_end_anon), writer_);
        path_type_ = map->map(map->handle, LV2_ATOM__Path);
    }
    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;
    ~Writer() {
        sratom_free(sratom_);
        serd_writer_free(writer_);
        serd_env_free(env_);
        serd_free(const_cast<uint8_t*>(chunk_.buf));
    }

    std::string write(const char* plugin_uri, const char* state_uri, const Properties& properties) {
        const SerdNode subject = serd_node_from_string(SERD_URI, u(state_uri));
        statement(0, subject, serd_node_from_string(SERD_URI, u("http://www.w3.org/1999/02/22-rdf-syntax-ns#type")), curie("pset:Preset"));
        statement(0, subject, curie("lv2:appliesTo"), serd_node_from_string(SERD_URI, u(plugin_uri)));
        if (!properties.empty()) {
            const SerdNode state = serd_node_from_string(SERD_BLANK, u("state"));
            statement(SERD_ANON_O_BEGIN, subject, curie("state:state"), state);
            for (const auto& [key, property] : properties) write_property(state, key, property);
            serd_writer_end_anon(writer_, &state);
        }
        serd_writer_finish(writer_);
        const uint8_t* text = serd_chunk_sink_finish(&chunk_);
        return text != nullptr ? std::string(reinterpret_cast<const char*>(text)) : std::string();
    }

private:
    static SerdNode curie(const char* s) { return serd_node_from_string(SERD_CURIE, u(s)); }

    void statement(SerdStatementFlags flags, const SerdNode& s, const SerdNode& p, const SerdNode& o,
                   const SerdNode* datatype = nullptr) {
        serd_writer_write_statement(writer_, flags, nullptr, &s, &p, &o, datatype, nullptr);
    }

    void write_property(const SerdNode& state, LV2_URID key, const Property& property) {
        const char* uri = unmap_->unmap(unmap_->handle, key);
        if (uri == nullptr) return;
        const SerdNode predicate = serd_node_from_string(SERD_URI, u(uri));
        const char* text = reinterpret_cast<const char*>(property.value.data());
        const bool terminated = !property.value.empty() && property.value.back() == 0;
        // A relative path (or an emptied slot) is a typed literal; sratom
        // writes the same one, after complaining that it has no base.
        if (property.type == path_type_ && terminated && text[0] != '/') {
            const SerdNode object = serd_node_from_string(SERD_LITERAL, u(text));
            const SerdNode datatype = curie("atom:Path");
            statement(SERD_ANON_CONT, state, predicate, object, &datatype);
            return;
        }
        sratom_write(sratom_, unmap_, SERD_ANON_CONT, &state, &predicate, property.type,
                     static_cast<uint32_t>(property.value.size()), property.value.data());
    }

    LV2_URID_Unmap* unmap_;
    SerdEnv* env_;
    SerdWriter* writer_ = nullptr;
    Sratom* sratom_ = nullptr;
    SerdChunk chunk_{nullptr, 0};
    LV2_URID path_type_ = 0;
};

}  // namespace

std::string lv2_state_text(const LV2_State_Interface& iface, LV2_Handle instance, const char* plugin_uri,
                           const char* state_uri, const LV2_Feature* const* features, LV2_URID_Map* map,
                           LV2_URID_Unmap* unmap, std::string& error) {
    Properties properties;
    const LV2_State_Status status = iface.save(instance, store_property, &properties,
                                               LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE, features);
    if (status != LV2_STATE_SUCCESS) {
        error = "save() answered LV2 state status " + std::to_string(int(status));
        return {};
    }
    std::string text = Writer(map, unmap).write(plugin_uri, state_uri, properties);
    if (text.empty()) error = "its state could not be written as Turtle";
    return text;
}

}  // namespace sonora::plugin_host
