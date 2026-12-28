// SPDX-License-Identifier: GPL-3.0-or-later
//
// The DPF glue (ADR-0011 §1.2): one DISTRHO::Plugin that wraps whichever
// Processor the bundle names (entry.h). Compiled once per bundle and format,
// because DPF describes a plugin with per-bundle macros
// (DistrhoPluginInfo.h, generated). Everything that is not translation
// between DPF's calls and ours lives in the neutral Bridge, where it is
// tested without DPF.
//
// What maps to what:
// - Parameter table (ParamInfo) -> DPF Parameter: the id is the LV2 symbol
//   and the VST3 state key of every parameter but index 0, the index is the
//   VST3 ParamID (plus DPF's internal offset), so ids and indices stay
//   append-only (§2.4) in every format.
// - Index 0, our latency-compensated bypass (§1.5), carries DPF's bypass
//   designation, so a host's own bypass button drives it instead of
//   cutting the plugin out with no delay. In LV2 that port is the standard
//   lv2:enabled: DPF's exporter forces the symbol "lv2_enabled", not our
//   id "bypass", and inverts the value (1 = processing). The bundle's
//   descriptor.json carries that mapping (bundle_files.cpp), so a
//   descriptor-driven editor finds the port.
// - Latency is reported from activate(), the only place it changes.
// - Audio: the main ports first (one group, stereo or mono), then the key
//   input's ports when the bundle has one, flagged as side-chain and in no
//   group. DPF turns that into lv2:isSideChain ports in LV2, and in VST3
//   into a second, auxiliary input bus that is inactive until the host
//   activates it (DistrhoPluginVST3.cpp, fillInBusInfoDetails).
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#if defined(__linux__)
#include <dlfcn.h>
#endif

#include "plugin_description.h"
#include "DistrhoPlugin.hpp"
#include "sonora/native/format/bridge.h"
#include "sonora/native/format/entry.h"
#include "sonora/native/format/response_publisher.h"
#include "sonora/plugin/printing_hook.h"
#include "sonora/plugin/response_hook.h"
#include "sonora/native/telemetry.h"

START_NAMESPACE_DISTRHO

namespace {

using sonora::native::Descriptor;
using sonora::native::ParamInfo;
using sonora::native::Taper;
using sonora::native::Unit;

const sonora::native::Processor& bundle_probe() {
    // DPF asks for the parameter and state counts before the instance
    // exists (the Plugin base constructor), so the tables are read from a
    // probe instance once. They are static data; the probe is never prepared.
    static const std::unique_ptr<sonora::native::Processor> probe = [] {
        auto p = sonora::native::format::make_bundle_processor();
        // The probe lives for the whole run and never publishes: it must not
        // be the instance a host's bind_pending() finds first.
        sonora::native::Telemetry::bind_pending(nullptr);
        return p;
    }();
    return *probe;
}

// The state key of what a processor learned.
constexpr const char* kLearnedKey = "data";

const Descriptor& bundle_descriptor() { return bundle_probe().descriptor(); }

// Slots of file state (ADR-0029 §6 amendment): one DPF state each. Only a
// bundle built with FILES has the state feature on (DistrhoPluginInfo.h).
uint32_t bundle_state_count() {
#if DISTRHO_PLUGIN_WANT_STATE
    const sonora::native::FileSlots* f = bundle_probe().files();
    const uint32_t files = f != nullptr ? f->slot_count() : 0;
    return files + (bundle_probe().state_data() != nullptr ? 1u : 0u);
#else
    return 0;
#endif
}

const char* unit_text(Unit u) {
    // DPF maps "dB", "Hz", "ms", "s" and "%" to LV2's unit vocabulary;
    // anything else is written as a custom unit with this text.
    switch (u) {
    case Unit::Decibel: return "dB";
    case Unit::Hertz: return "Hz";
    case Unit::Milliseconds: return "ms";
    case Unit::Seconds: return "s";
    case Unit::Percent: return "%";
    case Unit::Bpm: return "BPM";
    case Unit::Cents: return "ct";
    case Unit::Octaves: return "oct";
    default: return "";
    }
}

// The insert's telemetry block (ADR-0057, amendment 2026-11-07). The bundle
// exports nothing but its format's entry points (lv2lint refuses any other
// global symbol), so the hand-over runs the other way: the Sonora plugin
// host exports sonora_host_telemetry_take(), and the instance asks for the
// block while the host instantiates it. Any other host does not export it,
// the answer is nullptr and the telemetry stays private. Control thread,
// before audio.
void* take_host_telemetry_block() {
#if defined(__linux__)
    using Take = void* (*)();
    // dlsym returns an object pointer; the cast is the loader's own idiom.
    const Take take = reinterpret_cast<Take>(dlsym(RTLD_DEFAULT, "sonora_host_telemetry_take"));
    return take != nullptr ? take() : nullptr;
#else
    return nullptr;
#endif
}

// The response-publish hook (contracts/plugin response_hook.h, ADR-0272
// amendment 2026-11-17), handed over the same way as the block: a Sonora
// host exports the register function, any other host does not and the
// curves stay unpublished. Control thread, while the host instantiates.
void register_response_hook(sonora::native::format::ResponsePublisher& publisher) {
#if defined(__linux__)
    using sonora::plugin::ResponseRegisterFn;
    const auto reg = reinterpret_cast<ResponseRegisterFn>(dlsym(RTLD_DEFAULT, sonora::plugin::kResponseRegisterSymbol));
    if (reg != nullptr) reg(&publisher, &sonora::native::format::ResponsePublisher::hook);
#else
    (void)publisher;
#endif
}

// Whether this block is being written to a file (contracts/plugin
// printing_hook.h). Control thread; null in any other host.
sonora::plugin::PrintingFn host_printing() {
#if defined(__linux__)
    return reinterpret_cast<sonora::plugin::PrintingFn>(dlsym(RTLD_DEFAULT, sonora::plugin::kPrintingSymbol));
#else
    return nullptr;
#endif
}

// A file slot's load failure, in the plug-in's own words, to a Sonora host
// (ADR-0345): it exports sonora_host_file_refused() and passes the text on
// as SetFile's answer. Any other host does not export it; stderr then is
// the only place the reason goes. The thread restoring the state.
#if DISTRHO_PLUGIN_WANT_STATE
void tell_host_file_refused(const std::string& reason) {
#if defined(__linux__)
    using Refused = void (*)(const char*);
    const auto refused = reinterpret_cast<Refused>(dlsym(RTLD_DEFAULT, "sonora_host_file_refused"));
    if (refused != nullptr) refused(reason.c_str());
#else
    (void)reason;
#endif
}
#endif

}  // namespace

class SonoraPlugin final : public Plugin {
public:
    SonoraPlugin()
        : Plugin(bundle_descriptor().param_count, 0, bundle_state_count()),
          bridge_(sonora::native::format::make_bundle_processor(), SONORA_CHANNELS,
                  SONORA_SIDECHAIN_CHANNELS) {
        // Prepared once here so the latency is known before the host
        // activates (a VST3 host may ask getLatencySamples() first); the
        // host's own rate and block size arrive with activate().
        bridge_.activate(getSampleRate(), getBufferSize());
        setLatency(bridge_.latency());
        telemetry_block_ = take_host_telemetry_block();
        bind_telemetry();
        response_.set_block(telemetry_block_);
        response_.set_sample_rate(getSampleRate());
        if (response_.active()) register_response_hook(response_);
    }

protected:
    const char* getLabel() const override { return bridge_.descriptor().id; }
    const char* getDescription() const override {
        return sonora::native::format::plugin_description(bridge_.descriptor().id, bridge_.descriptor().category);
    }
    const char* getMaker() const override { return "Sonora"; }
    const char* getLicense() const override { return "GPL-3.0-or-later"; }
    // The suite's version, not the state version (that one travels in the
    // state itself, ADR-0011 §2.4). Odd LV2 minor numbers mark development
    // builds, which these are until N1 ships in the image.
    uint32_t getVersion() const override { return d_version(0, 1, 0); }
    int64_t getUniqueId() const override { return d_cconst(SONORA_PLUGIN_UNIQUE_ID); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override {
        if (input && index >= SONORA_CHANNELS) {
            // Ours, and stable like a parameter id: an LV2 host connects
            // the port by its symbol ("lv2_" + this).
            const uint32_t k = index - SONORA_CHANNELS;
            port.hints = kAudioPortIsSidechain;
            port.groupId = kPortGroupNone;
            port.name = SONORA_SIDECHAIN_CHANNELS == 1 ? "Key" : (k == 0 ? "Key L" : "Key R");
            port.symbol = "key_in_";
            port.symbol += String(k + 1);
            return;
        }
        port.groupId = SONORA_CHANNELS == 1 ? kPortGroupMono : kPortGroupStereo;
        Plugin::initAudioPort(input, index, port);
    }

    void initParameter(uint32_t index, Parameter& p) override {
        const Descriptor& d = bridge_.descriptor();
        if (index >= d.param_count) return;
        const ParamInfo& info = d.params[index];
        if (index == 0) {
            // ParamInfo index 0 is always kBypassParam (param.h).
            p.initDesignation(kParameterDesignationBypass);
            // The VST3 state key. The LV2 exporter writes "lv2_enabled"
            // whatever this says (see the top of the file).
            p.symbol = info.id;
            return;
        }
        p.name = info.name;
        p.symbol = info.id;
        p.unit = unit_text(info.unit);
        p.ranges.min = info.min;
        p.ranges.max = info.max;
        p.ranges.def = info.def;
        uint32_t hints = 0;
        if (info.automatable) hints |= kParameterIsAutomatable;
        if (info.taper == Taper::Stepped) hints |= kParameterIsInteger;
        if (info.unit == Unit::Toggle) hints |= kParameterIsBoolean | kParameterIsInteger;
        if (info.taper == Taper::Log) hints |= kParameterIsLogarithmic;
        p.hints = hints;
        if (info.unit == Unit::Choice && info.choices != nullptr && info.choice_count > 0) {
            // Choice values are min, min + 1, ...: the index into `choices`
            // offset by the range's start (param.h).
            ParameterEnumerationValue* const values = new ParameterEnumerationValue[info.choice_count];
            for (uint32_t i = 0; i < info.choice_count; ++i) {
                values[i].value = info.min + static_cast<float>(i);
                values[i].label = info.choices[i];
            }
            p.enumValues.count = static_cast<uint8_t>(info.choice_count);
            p.enumValues.restrictedMode = true;
            p.enumValues.values = values;
        }
    }

#if DISTRHO_PLUGIN_WANT_STATE
    // A file slot is a filename-path state: in LV2 an atom:Path property
    // the host writes (patch:Set, delivered to setState() on DPF's Worker
    // thread, never in run()) and saves through state:mapPath, so the file
    // lands in the session's Plugin Files folder and the state names it
    // relative to the session (ADR-0029 §6). In VST3 it is a plain string
    // in the component state: the path is saved as given, and no host
    // places the file (ADR-0029, amendment).
    void initState(uint32_t index, State& state) override {
        const sonora::native::FileSlots* files = bridge_.processor().files();
        if (files != nullptr && index == files->slot_count() && bridge_.processor().state_data() != nullptr) {
            state.key = kLearnedKey;
            state.label = "Learned";
            return;
        }
        if (files == nullptr || index >= files->slot_count()) return;
        const sonora::native::FileSlotInfo& info = files->slot(index);
        state.hints = kStateIsFilenamePath;
        state.key = info.id;
        state.label = info.name;
    }

    // The host's main thread or DPF's Worker (LV2 restore() and patch:Set,
    // VST3 setState()), the threads where a file may be read. A file that
    // does not load leaves the previous response in place; the reason goes
    // to a Sonora host (tell_host_file_refused) and to stderr.
    void setState(const char* key, const char* value) override {
        sonora::native::FileSlots* files = bridge_.processor().files();
        if (files == nullptr || key == nullptr || value == nullptr) return;
        if (std::strcmp(key, kLearnedKey) == 0) {
            sonora::native::StateData* data = bridge_.processor().state_data();
            std::string error;
            if (data != nullptr && !data->load_data(value, error))
                d_stderr("sonora: cannot restore what was learned: %s", error.c_str());
            return;
        }
        for (uint32_t i = 0; i < files->slot_count(); ++i) {
            if (std::strcmp(key, files->slot(i).id) != 0) continue;
#if DISTRHO_PLUGIN_WANT_FULL_STATE
            // What the host asked for, loaded or not: a save must not drop
            // the name of a file that is missing today.
            if (wanted_.size() <= i) wanted_.resize(i + 1);
            wanted_[i] = value;
#endif
            std::string error;
            if (!files->load(i, value, error)) {
                d_stderr("sonora: %s: cannot load '%s': %s", key, value, error.c_str());
                tell_host_file_refused(error);
            }
            return;
        }
    }
#endif

#if DISTRHO_PLUGIN_WANT_STATE && DISTRHO_PLUGIN_WANT_FULL_STATE
    // Asked at save time: what the processor learned from the signal
    // (state_data.h), and the files as the host last set them.
    String getState(const char* key) const override {
        // Bridge's accessor is not const; nothing here writes through it.
        const sonora::native::Processor& processor = const_cast<sonora::native::format::Bridge&>(bridge_).processor();
        const sonora::native::FileSlots* files = processor.files();
        if (std::strcmp(key, kLearnedKey) == 0) {
            const sonora::native::StateData* data = processor.state_data();
            return data != nullptr ? String(data->save_data().c_str()) : String();
        }
        for (uint32_t i = 0; files != nullptr && i < files->slot_count() && i < wanted_.size(); ++i)
            if (std::strcmp(key, files->slot(i).id) == 0) return String(wanted_[i].c_str());
        return String();
    }
#endif

    float getParameterValue(uint32_t index) const override { return bridge_.value(index); }
    void setParameterValue(uint32_t index, float value) override { bridge_.set_value(index, value); }

    // From the host's activate (LV2 activate, VST3 setActive), from DPF
    // around a rate or block-size change, and from DPF's own lazy
    // activation inside run() when a host processes an instance it never
    // activated: that last one is on the audio thread. Never while run()
    // is running. The rate and block size were prepared for in the
    // constructor or in the two callbacks below, so unless a reconfiguring
    // value is pending this does not allocate (Bridge::activate).
    void activate() override {
        bridge_.activate(getSampleRate(), getBufferSize());
        setLatency(bridge_.latency());
        bind_telemetry();
    }

    // DPF calls these on the host's main thread (VST3 setupProcessing, LV2
    // instantiate and options), whether or not the instance is active.
    // Preparing here, rather than at the next activate(), keeps a lazy
    // activation on the audio thread free. LV2's options:set is in the
    // "instantiation" threading class (lv2/options.h), never beside run();
    // Ardour and Carla call it from their buffer-size and rate callbacks,
    // off the audio thread (bundle_driver.cpp, --scenario options).
    void bufferSizeChanged(uint32_t) override {
        bridge_.activate(getSampleRate(), getBufferSize());
        setLatency(bridge_.latency());
    }
    void sampleRateChanged(double) override {
        bridge_.activate(getSampleRate(), getBufferSize());
        setLatency(bridge_.latency());
        // The host's main thread, as are the hook's calls.
        response_.set_sample_rate(getSampleRate());
    }

    void run(const float** inputs, float** outputs, uint32_t frames) override {
        sonora::native::Transport transport;
        transport.offline = printing_ != nullptr && printing_() != 0;
#if DISTRHO_PLUGIN_WANT_TIMEPOS
        const TimePosition& pos = getTimePosition();
        if (pos.bbt.valid && pos.bbt.beatsPerMinute > 0.0) {
            transport.tempo_bpm = pos.bbt.beatsPerMinute;
            transport.tempo_valid = true;
        }
#endif
        response_.set_host_tempo(transport.tempo_valid ? transport.tempo_bpm : 0.0);
#if SONORA_SIDECHAIN_CHANNELS > 0
        bridge_.run(inputs, outputs, inputs + SONORA_CHANNELS, frames, transport);
#else
        bridge_.run(inputs, outputs, nullptr, frames, transport);
#endif
    }

private:
    // A processor that publishes offers its Telemetry when it is prepared,
    // which can be after the constructor (VST3 setActive); the oldest
    // pending instance takes the block, as it did when the host pushed it.
    void bind_telemetry() {
        if (telemetry_block_ != nullptr) sonora::native::Telemetry::bind_pending(telemetry_block_);
    }

    const sonora::plugin::PrintingFn printing_ = host_printing();
    void* telemetry_block_ = nullptr;
    sonora::native::format::Bridge bridge_;
#if DISTRHO_PLUGIN_WANT_FULL_STATE
    std::vector<std::string> wanted_;  // control thread: by file slot
#endif
    // After bridge_, which it reads.
    sonora::native::format::ResponsePublisher response_{bridge_};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SonoraPlugin)
};

Plugin* createPlugin() { return new SonoraPlugin(); }

END_NAMESPACE_DISTRHO
