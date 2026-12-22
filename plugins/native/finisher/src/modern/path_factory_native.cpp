// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/path_factory_native.h"

#include <array>

#include "sonora/native/bass_mono.h"
#include "sonora/native/clip.h"
#include "sonora/native/compressor.h"
#include "sonora/native/deesser.h"
#include "sonora/native/eq.h"
#include "sonora/native/gate.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/multiband.h"
#include "sonora/native/reverb.h"
#include "sonora/native/saturator.h"
#include "sonora/native/stereo_lock.h"
#include "sonora/native/tape.h"
#include "sonora/native/transient.h"
#include "sonora/native/tubeneural.h"
#include "sonora/native/utility.h"

namespace sonora::finisher::modern {

namespace {

using Make = std::unique_ptr<native::Processor> (*)();

struct Entry {
    std::string_view id;
    Make make;
};

std::unique_ptr<native::Processor> make_tube() { return native::make_tubeneural(); }

// The kernels plan A lists for the paths. Ids are the plug-ins' own
// descriptor ids, so a profile names a stage exactly as a session does.
const std::array<Entry, 15> kKernels = {{
    {"org.sonora.compressor", &native::make_compressor},
    {"org.sonora.eq", &native::make_eq},
    {"org.sonora.saturator", &native::make_saturator},
    {"org.sonora.transient", &native::make_transient},
    {"org.sonora.gate", &native::make_gate},
    {"org.sonora.deesser", &native::make_deesser},
    {"org.sonora.reverb", &native::make_reverb},
    {"org.sonora.bass_mono", &native::make_bass_mono},
    {"org.sonora.stereo_lock", &native::make_stereo_lock},
    {"org.sonora.multiband", &native::make_multiband},
    {"org.sonora.utility", &native::make_utility},
    {"org.sonora.tubeneural", &make_tube},
    // The Master's glue stage (glue.h).
    {"org.sonora.tape", &native::make_tape},
    {"org.sonora.mixbus", &native::make_mixbus},
    // The Master's Loudness stage (loudness.h).
    {"org.sonora.clip", &native::make_clip},
}};

class NativePathFactory final : public PathFactory {
public:
    bool knows(std::string_view kind) const override { return find(kind) != nullptr; }
    std::unique_ptr<native::Processor> create(std::string_view kind) override {
        const Entry* e = find(kind);
        return e == nullptr ? nullptr : e->make();
    }

private:
    static const Entry* find(std::string_view kind) {
        for (const Entry& e : kKernels)
            if (e.id == kind) return &e;
        return nullptr;
    }
};

}  // namespace

std::unique_ptr<PathFactory> make_native_path_factory() { return std::make_unique<NativePathFactory>(); }

}  // namespace sonora::finisher::modern
