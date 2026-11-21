// SPDX-License-Identifier: GPL-3.0-or-later
// The bounce argument round-trips, a name keeps its spaces, ';' and '=', and
// what it cannot read is refused with a reason.
#include <cstdio>
#include <limits>

#include "sonora/api/bounce.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

using namespace sonora::api;

int main() {
    BounceOptions o;
    o.mode = BounceMode::RealTime;
    o.start = 48000;
    o.end = 96000;
    o.format = BounceFormat::Float32;
    o.normalise = true;
    o.target_lufs = -14.0;
    o.name = "Mix; v=2 final";
    BounceOptions back;
    std::string why;
    CHECK(parse_bounce_argument(format_bounce_argument(o), back, why));
    CHECK(back.mode == BounceMode::RealTime && back.start == 48000 && back.end == 96000);
    CHECK(back.format == BounceFormat::Float32 && back.normalise);
    CHECK(back.target_lufs == -14.0 && back.name == "Mix; v=2 final");

    // Protocol 61: the file, depth, rate and dither.
    BounceOptions e;
    e.file = BounceFile::Flac;
    e.format = BounceFormat::Int16;
    e.sample_rate = 44100;
    e.dither = BounceDither::Shaped;
    e.name = "For CD rate=1";
    CHECK(parse_bounce_argument(format_bounce_argument(e), back, why));
    CHECK(back.file == BounceFile::Flac && back.format == BounceFormat::Int16);
    CHECK(back.sample_rate == 44100 && back.dither == BounceDither::Shaped);
    CHECK(back.name == "For CD rate=1");
    CHECK(parse_bounce_argument("", back, why));
    CHECK(back.file == BounceFile::Bwf && back.sample_rate == 0 && back.dither == BounceDither::Auto);
    for (const char* bad : {"file=aac", "rate=100", "rate=500000", "rate=x", "dither=loud",
                            "file=flac format=float32", "format=float32 file=aiff"}) {
        why.clear();
        CHECK(!parse_bounce_argument(bad, back, why) && !why.empty());
    }
    CHECK(parse_bounce_argument("file=wav format=float32 rate=96000", back, why));

    // ADR-0182 section 4 (amended 2026-11-14): opus and ogg, with a bitrate.
    BounceOptions lossy;
    lossy.file = BounceFile::Opus;
    lossy.bitrate_kbps = 96;
    lossy.name = "Web bitrate=1";
    const std::string sent = format_bounce_argument(lossy);
    CHECK(sent.find("file=opus") != std::string::npos);
    CHECK(sent.find("bitrate=96") != std::string::npos);
    CHECK(parse_bounce_argument(sent, back, why));
    CHECK(back.file == BounceFile::Opus && back.bitrate_kbps == 96 && back.name == "Web bitrate=1");
    lossy.file = BounceFile::Ogg;
    lossy.bitrate_kbps = 0;   // the default is not written
    lossy.name = "Web";
    CHECK(format_bounce_argument(lossy).find("bitrate") == std::string::npos);
    CHECK(parse_bounce_argument(format_bounce_argument(lossy), back, why));
    CHECK(back.file == BounceFile::Ogg && back.bitrate_kbps == 0);
    CHECK(parse_bounce_argument("file=ogg bitrate=0", back, why) && back.bitrate_kbps == 0);
    CHECK(parse_bounce_argument("file=opus bitrate=6", back, why) && back.bitrate_kbps == 6);
    CHECK(parse_bounce_argument("file=opus bitrate=512", back, why));
    CHECK(bounce_file_is_lossy(BounceFile::Opus) && !bounce_file_is_lossy(BounceFile::Flac));
    for (const char* bad : {"file=opus bitrate=5", "file=opus bitrate=513", "file=ogg bitrate=x",
                            "file=ogg bitrate=-1", "file=opus bitrate=1000",
                            "file=wav bitrate=128", "bitrate=128",
                            "file=opus rate=44100", "rate=96000 file=ogg", "file=vorbis"}) {
        why.clear();
        CHECK(!parse_bounce_argument(bad, back, why) && !why.empty());
    }

    CHECK(parse_bounce_argument("", back, why));
    CHECK(!back.normalise && back.mode == BounceMode::Offline);  // off by default
    CHECK(parse_bounce_argument("end=9 start=3", back, why) && back.start == 3 && back.end == 9);

    for (const char* bad : {"mode=fast", "start=-1", "start=+1", "start=10 end=10",
                            "normalise=3", "normalise=nan", "normalise=-80", "colour=red",
                            "start=99999999999999999999", "format=mp3", "loose"}) {
        why.clear();
        CHECK(!parse_bounce_argument(bad, back, why) && !why.empty());
    }

    // ADR-0302: preroll round-trips and is left out at 0, so a default
    // argument stays byte-identical to the one before the word existed.
    CHECK(format_bounce_argument(BounceOptions{}) ==
          "mode=offline start=0 end=0 file=bwf format=int24 dither=auto");
    BounceOptions warm;
    warm.start = 480000;
    warm.end = 960000;
    warm.preroll = 96000;
    const std::string warm_text = format_bounce_argument(warm);
    CHECK(warm_text.find(" preroll=96000") != std::string::npos);
    CHECK(parse_bounce_argument(warm_text, back, why));
    CHECK(back.preroll == 96000 && back.start == 480000 && back.end == 960000);
    CHECK(parse_bounce_argument("start=10", back, why) && back.preroll == 0);
    for (const char* bad : {"preroll=-1", "preroll=+5", "preroll=2s", "preroll=",
                            "preroll=99999999999999999999"}) {
        why.clear();
        CHECK(!parse_bounce_argument(bad, back, why) && why.find("preroll") != std::string::npos);
    }
    return 0;
}
