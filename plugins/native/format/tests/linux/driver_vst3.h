// SPDX-License-Identifier: GPL-3.0-or-later
//
// The VST3 side of the bundle driver: a loaded bundle and the parameter
// queues a host hands process(), through DPF's travesty headers.
#pragma once

#include "driver_common.h"

namespace bundle_driver {

// --- VST3, through travesty ---------------------------------------------

// A parameter queue with one point, and a list of them: what a host hands
// process(). The object pointer DPF receives is the address of `vt`.
struct Queue {
    const v3_param_value_queue_cpp* vt;
    v3_param_id id;
    int32_t offset;
    double value;
};

inline v3_result V3_API no_interface(void*, const v3_tuid, void** obj) {
    *obj = nullptr;
    return V3_NO_INTERFACE;
}
inline uint32_t V3_API static_ref(void*) { return 1; }
inline v3_param_id V3_API queue_id(void* self) { return static_cast<Queue*>(self)->id; }
inline int32_t V3_API queue_count(void*) { return 1; }
inline v3_result V3_API queue_point(void* self, int32_t idx, int32_t* offset, double* value) {
    if (idx != 0) return V3_INVALID_ARG;
    *offset = static_cast<Queue*>(self)->offset;
    *value = static_cast<Queue*>(self)->value;
    return V3_OK;
}
inline v3_result V3_API queue_add(void*, int32_t, double, int32_t*) { return V3_NOT_IMPLEMENTED; }

inline v3_param_value_queue_cpp make_queue_vt() {
    v3_param_value_queue_cpp vt{};
    vt.query_interface = no_interface;
    vt.ref = static_ref;
    vt.unref = static_ref;
    vt.queue.get_param_id = queue_id;
    vt.queue.get_point_count = queue_count;
    vt.queue.get_point = queue_point;
    vt.queue.add_point = queue_add;
    return vt;
}
inline const v3_param_value_queue_cpp kQueueVt = make_queue_vt();

struct Changes {
    const v3_param_changes_cpp* vt;
    Queue* queues;
    int32_t count;
};

inline int32_t V3_API changes_count(void* self) { return static_cast<Changes*>(self)->count; }
inline v3_param_value_queue** V3_API changes_data(void* self, int32_t idx) {
    Changes* c = static_cast<Changes*>(self);
    if (idx < 0 || idx >= c->count) return nullptr;
    return reinterpret_cast<v3_param_value_queue**>(&c->queues[idx]);
}
// Output changes are not collected: DPF only reports latency through them.
inline v3_param_value_queue** V3_API changes_add(void*, const v3_param_id*, int32_t*) { return nullptr; }

inline v3_param_changes_cpp make_changes_vt() {
    v3_param_changes_cpp vt{};
    vt.query_interface = no_interface;
    vt.ref = static_ref;
    vt.unref = static_ref;
    vt.changes.get_param_count = changes_count;
    vt.changes.get_param_data = changes_data;
    vt.changes.add_param_data = changes_add;
    return vt;
}
inline const v3_param_changes_cpp kChangesVt = make_changes_vt();

struct Vst3 {
    void* lib = nullptr;
    v3_plugin_factory** factory = nullptr;
    v3_component** comp = nullptr;
    v3_audio_processor** proc = nullptr;
    v3_edit_controller** ctrl = nullptr;
    int32_t channels = 2;  // of the main buses, read in open()

    bool open(const char* path) {
        lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (lib == nullptr) {
            std::fprintf(stderr, "dlopen %s: %s\n", path, dlerror());
            return false;
        }
        using Entry = bool (*)(void*);
        using GetFactory = const void* (*)();
        const auto entry = reinterpret_cast<Entry>(dlsym(lib, "ModuleEntry"));
        const auto get = reinterpret_cast<GetFactory>(dlsym(lib, "GetPluginFactory"));
        if (entry == nullptr || get == nullptr || !entry(lib)) return false;
        factory = static_cast<v3_plugin_factory**>(const_cast<void*>(get()));
        v3_class_info info{};
        if (factory == nullptr || v3_cpp_obj(factory)->get_class_info(factory, 0, &info) != V3_OK) return false;
        if (v3_cpp_obj(factory)->create_instance(factory, info.class_id, v3_component_iid,
                                                 reinterpret_cast<void**>(&comp)) != V3_OK)
            return false;
        if (v3_cpp_obj_initialize(comp, nullptr) != V3_OK) return false;
        if (v3_cpp_obj_query_interface(comp, v3_audio_processor_iid, &proc) != V3_OK) return false;
        if (v3_cpp_obj_query_interface(comp, v3_edit_controller_iid, &ctrl) != V3_OK) return false;
        v3_bus_info bi{};
        if (v3_cpp_obj(comp)->get_bus_info(comp, V3_AUDIO, V3_INPUT, 0, &bi) != V3_OK) return false;
        channels = bi.channel_count;
        v3_cpp_obj(comp)->activate_bus(comp, V3_AUDIO, V3_INPUT, 0, true);
        v3_cpp_obj(comp)->activate_bus(comp, V3_AUDIO, V3_OUTPUT, 0, true);
        return true;
    }

    bool setup(double rate, int32_t max_block) {
        v3_process_setup s{};
        s.process_mode = V3_REALTIME;
        s.symbolic_sample_size = V3_SAMPLE_32;
        s.max_block_size = max_block;
        s.sample_rate = rate;
        return v3_cpp_obj(proc)->setup_processing(proc, &s) == V3_OK;
    }

    // The ParamID of the bypass, and of the first continuous parameter.
    bool find_params(v3_param_id& bypass, v3_param_id& continuous) {
        bool got_bypass = false, got_cont = false;
        for (int32_t i = 0, n = v3_cpp_obj(ctrl)->get_parameter_count(ctrl); i < n; ++i) {
            v3_param_info pi{};
            if (v3_cpp_obj(ctrl)->get_parameter_info(ctrl, i, &pi) != V3_OK) continue;
            if (pi.flags & V3_PARAM_IS_BYPASS) {
                bypass = pi.param_id;
                got_bypass = true;
            } else if (!got_cont && (pi.flags & V3_PARAM_CAN_AUTOMATE) && !(pi.flags & V3_PARAM_READ_ONLY) &&
                       pi.step_count == 0) {
                continuous = pi.param_id;
                got_cont = true;
            }
        }
        return got_bypass && got_cont;
    }

    // g_state_params as one-point queues for a process() call: DPF's VST3
    // processor takes values from the host's input parameter changes, not
    // from the controller. `queues` is what Changes points at.
    std::vector<Queue> queues;
    bool state_param_queues() {
        queues.clear();
        queues.reserve(g_state_params.size());
        for (const auto& [index, plain] : g_state_params) {
            // DPF's VST3 controller lists the latency output first, so the
            // Descriptor's parameter k is controller parameter k + 1.
            v3_param_info pi{};
            if (v3_cpp_obj(ctrl)->get_parameter_info(ctrl, static_cast<int32_t>(index) + 1, &pi) != V3_OK)
                return false;
            // Said, so the index mapping is read off the log (title is UTF-16).
            std::string title;
            for (int q = 0; q < 128 && pi.title[q] != 0; ++q) title += static_cast<char>(pi.title[q]);
            std::printf("state-param %u -> VST3 parameter %u \"%s\"\n", index, pi.param_id, title.c_str());
            queues.push_back({&kQueueVt, pi.param_id, 0, v3_cpp_obj(ctrl)->plain_parameter_to_normalised(ctrl, pi.param_id, plain)});
        }
        return true;
    }

    void close() {
        if (comp != nullptr) v3_cpp_obj(comp)->set_active(comp, false);
        if (ctrl != nullptr) v3_cpp_obj_unref(ctrl);
        if (proc != nullptr) v3_cpp_obj_unref(proc);
        if (comp != nullptr) {
            v3_cpp_obj_terminate(comp);
            v3_cpp_obj_unref(comp);
        }
        if (factory != nullptr) v3_cpp_obj_unref(factory);
        if (lib != nullptr) {
            using Exit = bool (*)();
            if (const auto exit_fn = reinterpret_cast<Exit>(dlsym(lib, "ModuleExit"))) exit_fn();
            dlclose(lib);
        }
    }
};

}  // namespace bundle_driver
