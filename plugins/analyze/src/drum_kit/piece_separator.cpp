// SPDX-License-Identifier: GPL-3.0-or-later
#include "piece_separator.h"

#include "sonora/analyze/mix_analysis.h"

namespace sonora::analyze::drumkit_extract {

bool run_separation(SeparationBackend& backend, const Audio& in, const std::atomic<bool>* cancel,
                    SeparationOutput& out, std::string& error) {
    SeparationInput input;
    input.interleaved = in.interleaved.data();
    input.channels = in.channels;
    input.frames = in.frames();
    input.sample_rate = in.rate;
    RunOptions run;
    run.cancel = cancel;
    return backend.separate(input, run, out, error);
}

bool take_stem(SeparationOutput& out, const char* name, Audio& stem, std::string& error) {
    for (SeparatedStem& s : out.stems) {
        if (s.name != name) continue;
        stem = Audio{};
        stem.rate = static_cast<std::uint32_t>(out.sample_rate);
        stem.channels = out.channels;
        stem.interleaved = std::move(s.samples);
        return finish_audio(stem, error);
    }
    error = std::string("drum-kit: the separator gives no \"") + name + "\" stem";
    return false;
}

bool BackendPieceSeparator::split(const Audio& drums, Audio& kick, Audio& snare, const std::atomic<bool>* cancel,
                                  std::string& error) {
    SeparationOutput out;
    return run_separation(backend_, drums, cancel, out, error) && take_stem(out, "kick", kick, error) &&
           take_stem(out, "snare", snare, error);
}

}  // namespace sonora::analyze::drumkit_extract
