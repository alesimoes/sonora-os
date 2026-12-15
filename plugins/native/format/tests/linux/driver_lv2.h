// SPDX-License-Identifier: GPL-3.0-or-later
//
// The LV2 side of the bundle driver: the URID map, the host's half of
// state and Worker, and one activated instance.
#pragma once

#include "driver_block.h"

namespace bundle_driver {

// --- LV2 --------------------------------------------------------------------

// The only feature run() might use is the map, and only at instantiate.
struct UridMap {
    // Transparent, so that looking up a URI already mapped builds no
    // std::string: --scenario options counts the allocations around a
    // set() that calls this.
    std::map<std::string, LV2_URID, std::less<>> ids;
    static LV2_URID map(LV2_URID_Map_Handle h, const char* uri) {
        auto& ids = static_cast<UridMap*>(h)->ids;
        const auto it = ids.find(uri);
        if (it != ids.end()) return it->second;
        const LV2_URID id = static_cast<LV2_URID>(ids.size() + 1);
        ids.emplace(uri, id);
        return id;
    }
};


struct StateHost {
    std::string dir;  // the session folder; "files/<name>" abstracts <dir>/<name>
    std::vector<std::vector<std::uint8_t>> queued;

    static char* abstract_path(LV2_State_Map_Path_Handle h, const char* abs) {
        const std::string prefix = static_cast<StateHost*>(h)->dir + "/";
        const std::string a(abs);
        const std::string r = a.compare(0, prefix.size(), prefix) == 0 ? "files/" + a.substr(prefix.size()) : a;
        return strdup(r.c_str());
    }
    static char* absolute_path(LV2_State_Map_Path_Handle h, const char* rel) {
        const std::string r(rel);
        const std::string prefix = "files/";
        return strdup((r.compare(0, prefix.size(), prefix) == 0
                           ? static_cast<StateHost*>(h)->dir + "/" + r.substr(prefix.size())
                           : r).c_str());
    }
    static void free_path(LV2_State_Free_Path_Handle, char* p) { std::free(p); }
    static LV2_Worker_Status schedule_work(LV2_Worker_Schedule_Handle h, uint32_t size, const void* data) {
        const auto* p = static_cast<const std::uint8_t*>(data);
        static_cast<StateHost*>(h)->queued.emplace_back(p, p + size);
        return LV2_WORKER_SUCCESS;
    }

    LV2_State_Map_Path map_path{this, abstract_path, absolute_path};
    LV2_State_Free_Path free_path_feature{this, free_path};
    LV2_Worker_Schedule schedule{this, schedule_work};
    LV2_Feature f_map{LV2_STATE__mapPath, &map_path};
    LV2_Feature f_free{LV2_STATE__freePath, &free_path_feature};
    LV2_Feature f_work{LV2_WORKER__schedule, &schedule};
};

// One LV2 instance, instantiated with a rate, a max block length and a
// nominal one, and activated: what a host has before it starts running.
struct Lv2Instance {
    void* lib = nullptr;
    const LV2_Descriptor* desc = nullptr;
    LV2_Handle h = nullptr;
    const LV2_Options_Interface* opts = nullptr;
    UridMap urids;
    LV2_URID_Map map{&urids, UridMap::map};
    int32_t max_block, nominal;
    Block b;
    // The event input; --scenario state forges patch:Set messages into it.
    alignas(8) std::uint8_t extra[512] = {};
    alignas(8) std::uint8_t events_out[1024] = {};
    float latency_out = 0.0f;
    StateHost own_host;
    std::vector<float> state_values;  // g_state_params' values, behind their ports

    Lv2Instance(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, double rate,
                int32_t max, int32_t nom, StateHost* host = nullptr)
        : max_block(max), nominal(nom), b(max, static_cast<int32_t>(inputs), static_cast<int32_t>(outputs)) {
        lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (lib == nullptr) {
            std::fprintf(stderr, "dlopen %s: %s\n", path, dlerror());
            return;
        }
        using Get = const LV2_Descriptor* (*)(uint32_t);
        const auto get = reinterpret_cast<Get>(dlsym(lib, "lv2_descriptor"));
        desc = get != nullptr ? get(0) : nullptr;
        if (desc == nullptr) return;
        const LV2_URID atom_int = UridMap::map(&urids, LV2_ATOM__Int);
        // Mapped now, so that set() maps nothing new: the allocation count
        // around it is then the plugin's alone.
        UridMap::map(&urids, LV2_ATOM__Float);
        UridMap::map(&urids, LV2_PARAMETERS__sampleRate);
        const LV2_Options_Option options[] = {
            {LV2_OPTIONS_INSTANCE, 0, UridMap::map(&urids, LV2_BUF_SIZE__maxBlockLength), sizeof(int32_t),
             atom_int, &max_block},
            {LV2_OPTIONS_INSTANCE, 0, UridMap::map(&urids, LV2_BUF_SIZE__nominalBlockLength), sizeof(int32_t),
             atom_int, &nominal},
            {LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr},
        };
        const LV2_Feature map_feature{LV2_URID__map, &map};
        const LV2_Feature options_feature{LV2_OPTIONS__options, const_cast<LV2_Options_Option*>(options)};
        std::vector<const LV2_Feature*> features{&map_feature, &options_feature};
        if (host == nullptr && g_state_ports) host = &own_host;  // the worker feature is required
        if (host != nullptr) {
            features.push_back(&host->f_map);
            features.push_back(&host->f_free);
            features.push_back(&host->f_work);
        }
        features.push_back(nullptr);
        h = desc->instantiate(desc, rate, bundle, features.data());
        if (h == nullptr) return;
        if (desc->extension_data != nullptr)
            opts = static_cast<const LV2_Options_Interface*>(desc->extension_data(LV2_OPTIONS__interface));
        // The port order of lv2_lazy above.
        LV2_Atom_Sequence* seq = reinterpret_cast<LV2_Atom_Sequence*>(extra);
        seq->atom.size = sizeof(LV2_Atom_Sequence_Body);
        seq->atom.type = UridMap::map(&urids, LV2_ATOM__Sequence);
        uint32_t port = 0;
        for (float* in : b.ins) desc->connect_port(h, port++, in);
        for (float* out : b.outs) desc->connect_port(h, port++, out);
        desc->connect_port(h, port, extra);
        if (g_state_ports) {
            desc->connect_port(h, port + 1, events_out);
            desc->connect_port(h, port + 2, &latency_out);
        }
        // The parameter ports follow the latency output, in Descriptor order
        // (bypass is port 0 of them): events in, events out and latency with
        // state, the latency output alone without.
        const uint32_t first_param = port + (g_state_ports ? 3u : 1u);
        state_values.reserve(g_state_params.size());
        for (const auto& [index, plain] : g_state_params) {
            state_values.push_back(static_cast<float>(plain));
            desc->connect_port(h, first_param + index, &state_values.back());
        }
        if (desc->activate != nullptr) desc->activate(h);
    }
    ~Lv2Instance() {
        if (h != nullptr) {
            if (desc->deactivate != nullptr) desc->deactivate(h);
            desc->cleanup(h);
        }
        if (lib != nullptr) dlclose(lib);
    }
    Lv2Instance(const Lv2Instance&) = delete;
    Lv2Instance& operator=(const Lv2Instance&) = delete;
    bool ok() const {
        return h != nullptr && opts != nullptr && opts->set != nullptr && desc->activate != nullptr &&
               desc->deactivate != nullptr;
    }

    // A host stopping and restarting the instance, nothing changed.
    void reactivate() {
        desc->deactivate(h);
        desc->activate(h);
    }

    // What Ardour (Session::set_block_size) and Carla (bufferSizeChanged,
    // sampleRateChanged) send: the new nominal block length and rate.
    uint32_t set(int32_t new_nominal, float new_rate) {
        nominal = new_nominal;
        rate_ = new_rate;
        const LV2_Options_Option options[] = {
            {LV2_OPTIONS_INSTANCE, 0, UridMap::map(&urids, LV2_BUF_SIZE__nominalBlockLength), sizeof(int32_t),
             UridMap::map(&urids, LV2_ATOM__Int), &nominal},
            {LV2_OPTIONS_INSTANCE, 0, UridMap::map(&urids, LV2_PARAMETERS__sampleRate), sizeof(float),
             UridMap::map(&urids, LV2_ATOM__Float), &rate_},
            {LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr},
        };
        return opts->set(h, options);
    }

    // Runs `blocks` full blocks and appends the outputs, channel-interleaved
    // block by block, to `rendered`.
    void run(int blocks, std::vector<float>* rendered) {
        for (int k = 0; k < blocks; ++k) {
            b.step_tone(static_cast<std::size_t>(max_block));
            desc->run(h, static_cast<uint32_t>(max_block));
            if (rendered == nullptr) continue;
            for (const auto& c : b.out) rendered->insert(rendered->end(), c.begin(), c.end());
        }
    }

private:
    float rate_ = 0.0f;
};

}  // namespace bundle_driver
