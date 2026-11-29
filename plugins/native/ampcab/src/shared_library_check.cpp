// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the shared library accepts (shared_library.h): a `.nam` the reader
// takes, a WAV the cabinet can load. A refusal names the cause and the next
// step in the operator's words; the reader's own sentence follows it, so a
// report still says exactly what was met.
#include <cstdio>
#include <cstring>

#include "sonora/ampcab/nam_file.h"
#include "sonora/ampcab/shared_library.h"

namespace sonora::ampcab {

namespace {

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

std::uint32_t le32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
std::uint16_t le16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

std::string figure(double v, const char* fmt) {
    char b[48];
    std::snprintf(b, sizeof b, fmt, v);
    return b;
}

constexpr std::uint16_t kPcm = 1, kFloat = 3, kExtensible = 0xFFFE;
// cab_file.cpp's bounds: what the cabinet's loader refuses.
constexpr std::uint32_t kMinRate = 1000, kMaxRate = 768000, kMaxChannels = 8;

}  // namespace

bool check_nam(std::string_view text, std::string* format, double* sample_rate, std::string* why) {
    NamModel m;
    std::string error;
    if (parse_nam(text, &m, &error)) {
        if (format) *format = "nam " + m.version + " " + m.architecture;
        if (sample_rate) *sample_rate = m.sample_rate;
        return true;
    }
    std::string said;
    if (has(error, "not a valid .nam file")) {
        said = "The file is damaged or is not an amp capture: download it again.";
    } else if (has(error, "is not supported") || has(error, "has no 'version'") || has(error, "has no 'architecture'")) {
        // A newer generation of the format, or a variant of it, that the
        // fixed kernels do not run (ADR-0011 section 3.3: fixed architectures).
        said = "This capture uses a format Sonora's reader does not take: it reads the standard WaveNet and LSTM "
               "captures, file format 0.5.x and 0.6.x. If the site offers the same profile in the earlier standard "
               "format (often labelled A1), download that version.";
    } else {
        said = "The file is incomplete or damaged: download it again.";
    }
    if (why) *why = said + " (" + error + ")";
    return false;
}

bool check_ir(std::string_view bytes, std::string* format, double* sample_rate, std::uint32_t* channels,
              double* seconds, std::string* why) {
    const auto refuse = [&](const std::string& said) {
        if (why) *why = said;
        return false;
    };
    const auto* p = reinterpret_cast<const unsigned char*>(bytes.data());
    const std::size_t n = bytes.size();
    const char* const not_wav = "This is not a WAV file the cabinet can read: export the response as WAV, PCM or "
                                "float, and import that.";
    if (n < 12 || std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0) return refuse(not_wav);
    std::uint16_t tag = 0, chans = 0, bits = 0, align = 0;
    std::uint32_t rate = 0;
    std::uint64_t data = 0;
    bool have_fmt = false, have_data = false;
    for (std::size_t at = 12; at + 8 <= n;) {
        const std::uint64_t size = le32(p + at + 4);
        const unsigned char* body = p + at + 8;
        const std::size_t room = n - (at + 8);
        if (std::memcmp(p + at, "fmt ", 4) == 0 && size >= 16 && room >= 16) {
            tag = le16(body);
            chans = le16(body + 2);
            rate = le32(body + 4);
            align = le16(body + 12);
            bits = le16(body + 14);
            if (tag == kExtensible && size >= 26 && room >= 26) tag = le16(body + 24);
            have_fmt = true;
        } else if (std::memcmp(p + at, "data", 4) == 0) {
            // A header that declares more than the file holds is a cut download.
            if (size > room) return refuse("The file is cut short (its header declares more audio than it holds): "
                                           "download it again.");
            data = size;
            have_data = true;
            break;
        }
        at += 8 + static_cast<std::size_t>(size) + (size & 1u);
    }
    if (!have_fmt || !have_data) return refuse(not_wav);
    if (tag != kPcm && tag != kFloat)
        return refuse("This WAV is compressed (not PCM or float): export the response as plain WAV and import that.");
    if (chans == 0 || chans > kMaxChannels || align == 0 || rate < kMinRate || rate > kMaxRate)
        return refuse("This WAV has a header the cabinet cannot use (channels or sample rate out of range).");
    const std::uint64_t frames = data / align;
    if (frames == 0) return refuse("This WAV holds no audio.");
    const double secs = static_cast<double>(frames) / rate;
    if (secs > kIrMaxSeconds)
        return refuse("This file is " + figure(secs, "%.1f") + " s long, which is not a cabinet response (30 s at "
                      "most): choose the impulse response of the pack, not a loop or a take.");
    if (format) *format = std::string("wav ") + (tag == kFloat ? "float " : "pcm ") + std::to_string(bits) + "-bit";
    if (sample_rate) *sample_rate = rate;
    if (channels) *channels = chans;
    if (seconds) *seconds = secs;
    // Not a refusal: what the cabinet does with the file when it loads it
    // (cab.h, cab_file.cpp), said at import so nothing is a surprise later.
    std::string notice;
    if (chans > 1) notice += "It has " + std::to_string(chans) + " channels: the cabinet uses the first. ";
    if (secs > kIrUsedSeconds)
        notice += "It is " + figure(secs, "%.2f") + " s long: the cabinet uses the first second and fades the cut. ";
    notice += "The cabinet resamples it from " + std::to_string(rate) + " Hz to the session's rate when it loads.";
    if (why) *why = notice;
    return true;
}

}  // namespace sonora::ampcab
