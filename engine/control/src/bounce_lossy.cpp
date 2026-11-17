// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce_lossy.h"

#include "sonora/lossy_encoder.h"
#include "sonora/lossy_export.h"

namespace sonora {

namespace {

// Which codecs this build carries is fixed when it is linked, so the registry
// is filled once, on first use, and then only read (lossy_encoder.h). The
// static's initialisation is thread-safe; it runs on a control or worker
// thread, never the audio thread.
const LossyRegistry& builtin_codecs() {
    static const LossyRegistry registry = [] {
        LossyRegistry r;
        std::string ignored;   // only an accepted codec is ever registered here
        register_builtin_lossy_codecs(r, ignored);
        return r;
    }();
    return registry;
}

LossyCodec codec_of(api::BounceFile file) {
    if (file == api::BounceFile::Mp3) return LossyCodec::Mp3;
    return file == api::BounceFile::Opus ? LossyCodec::Opus : LossyCodec::Vorbis;
}

}  // namespace

bool bounce_file_available(api::BounceFile file) {
    return !api::bounce_file_is_lossy(file) || builtin_codecs().available(codec_of(file));
}

std::string bounce_lossy_problem(const api::BounceOptions& opts) {
    if (!api::bounce_file_is_lossy(opts.file) || bounce_file_available(opts.file)) return {};
    const LossyCodecInfo& info = lossy_codec_info(codec_of(opts.file));
    return std::string(info.name) + " export is not available in this build (" + info.library +
           " not installed)";
}

std::string bounce_file_extension(const api::BounceOptions& opts, const ExportSpec& spec) {
    if (api::bounce_file_is_lossy(opts.file)) return lossy_codec_info(codec_of(opts.file)).extension;
    return export_extension(spec.container);
}

uint32_t bounce_file_rate(const api::BounceOptions& opts, const ExportSpec& spec,
                          uint32_t render_rate) {
    if (opts.file == api::BounceFile::Opus) return 48000;
    if (opts.file == api::BounceFile::Ogg) return render_rate;
    return spec.sample_rate != 0 ? spec.sample_rate : render_rate;
}

bool bounce_convert(const std::string& src, const std::string& dst,
                    const api::BounceOptions& opts, const ExportSpec& spec,
                    const ExportMeta& meta, double gain_db, std::string& error) {
    if (!api::bounce_file_is_lossy(opts.file)) {
        return export_audio(src, dst, spec, meta, gain_db, error);
    }
    const uint32_t fallback = opts.file == api::BounceFile::Mp3 ? api::kBounceMp3DefaultKbps
                                                                 : api::kBounceDefaultKbps;
    const uint32_t kbps = opts.bitrate_kbps != 0 ? opts.bitrate_kbps : fallback;
    return export_lossy(src, dst, codec_of(opts.file), kbps * 1000u, meta, gain_db,
                        builtin_codecs(), error,
                        opts.vbr == api::kBounceNoVbr ? kLossyCbr : opts.vbr);
}

}  // namespace sonora
