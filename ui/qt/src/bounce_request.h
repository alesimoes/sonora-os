// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's choices as mix.bounce's options, shared by Bounce Mix
// and Export Stems so the two cannot spell a file differently: before Opus,
// Stems mapped any word it did not know to a BWF, which would have written a
// WAV for an operator who chose Opus. The window offers only the contract's
// words (bounce.h).
#pragma once

#include <QString>
#include <QtGlobal>

#include "sonora/api/bounce.h"

namespace sonora::ui {

// `file` bwf, wav, aiff, flac, opus, ogg or mp3; `bits` 16, 24 or 32 (float);
// `rate` 0 for the session's; `dither` auto, none, tpdf or shaped; `kbps`
// the lossy bitrate, 0 for the default. Opus and Ogg are encoded from the
// float render at their own rate, so depth, rate and dither are not sent
// for them (the contract refuses a rate with a lossy file). `file` also takes
// mp3 (ADR-0263): CBR at `kbps` (0: 320), or LAME VBR quality `vbr` (0 or 2)
// when it is not kBounceNoVbr; the engine refuses an MP3 above 48 kHz.
inline api::BounceOptions bounce_request(bool real_time, const QString& file, int bits, int rate,
                                         const QString& dither, int kbps,
                                         int vbr = api::kBounceNoVbr) {
    api::BounceOptions o;
    o.mode = real_time ? api::BounceMode::RealTime : api::BounceMode::Offline;
    if (!api::parse_bounce_file(file.toStdString(), o.file)) o.file = api::BounceFile::Bwf;
    if (o.file == api::BounceFile::Mp3 && vbr != api::kBounceNoVbr) {
        o.vbr = vbr;
        return o;
    }
    if (o.file == api::BounceFile::Mp3) {
        o.bitrate_kbps = kbps > 0 ? static_cast<uint32_t>(kbps) : api::kBounceMp3DefaultKbps;
        return o;
    }
    if (api::bounce_file_is_lossy(o.file)) {
        o.bitrate_kbps = kbps > 0 ? static_cast<uint32_t>(kbps) : api::kBounceDefaultKbps;
        return o;
    }
    o.format = bits == 32 ? api::BounceFormat::Float32
               : bits == 16 ? api::BounceFormat::Int16 : api::BounceFormat::Int24;
    o.sample_rate = rate > 0 ? static_cast<uint32_t>(rate) : 0;
    o.dither = dither == QStringLiteral("none") ? api::BounceDither::None
               : dither == QStringLiteral("tpdf") ? api::BounceDither::Tpdf
               : dither == QStringLiteral("shaped") ? api::BounceDither::Shaped
                                                    : api::BounceDither::Auto;
    return o;
}

// The RANGE block's words (ADR-0302). `start` and `end` are [start, end)
// timeline frames (end 0: the last region); `preroll` goes only to an engine
// that announced "mix.bounce.range", since an older one refuses the word by
// name, and the window hides the warm-up row there.
inline void apply_bounce_range(api::BounceOptions& o, qlonglong start, qlonglong end,
                               qlonglong preroll, bool preroll_allowed) {
    o.start = start > 0 ? static_cast<uint64_t>(start) : 0;
    o.end = end > 0 ? static_cast<uint64_t>(end) : 0;
    o.preroll = preroll_allowed && preroll > 0 ? static_cast<uint64_t>(preroll) : 0;
}

}  // namespace sonora::ui
