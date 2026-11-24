// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the engine is (ADR-0343, protocol 112): the About window shows the
// version, build and channel the engine process really runs, beside the
// interface's own, so a half-finished update (interface and engine of
// different builds) is visible instead of guessed.
//
//   Command  "about.get"   no target, no argument. Ok: the reply's message
//                          is encode_about_info() of the engine's
//                          AboutInfo ("about.info"). Failed: an argument
//                          was given.
//   Capability "about" in Hello::capabilities. An engine without it answers
//            about.get UnknownCommand; the interface then shows the
//            engine's protocol from Hello and "unknown" for the rest.
//
// The text is line based, "key=value\n", one line per field in the order of
// AboutInfo, the first line "about.info=1" naming the text's own version so
// a later field can be added without a protocol bump: a decoder ignores
// keys it does not know, and refuses a known key twice, a missing one, a
// control byte or a value over its cap.
//
// The contract reads no version header: the engine fills AboutInfo from
// common/version (sonora/version.h) and image_build_id(); the contract only
// carries the strings.
//
// Answered on the engine's control thread; nothing here is on the audio
// thread (it allocates).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::api {

inline constexpr const char* kCapabilityAbout = "about";
inline constexpr const char* kCommandAboutGet = "about.get";
inline constexpr uint32_t kAboutInfoFormat = 1;

// "1.2.3+4.gabc" fits in 64; a build id "20261122.abcdef123-dirty-dev" in 64.
inline constexpr std::size_t kMaxAboutFieldBytes = 64;
inline constexpr std::size_t kMaxAboutInfoBytes = 1024;

// How this build was distributed: the build's SONORA_CHANNEL, never guessed
// at run time from a path (ADR-0343 section 3).
inline constexpr const char* kChannelDeb = "deb";
inline constexpr const char* kChannelWindows = "windows";
inline constexpr const char* kChannelImage = "image";
inline constexpr const char* kChannelDev = "dev";
inline constexpr const char* kChannelTgz = "tgz";

inline bool is_known_channel(std::string_view c) {
    return c == kChannelDeb || c == kChannelWindows || c == kChannelImage || c == kChannelDev ||
           c == kChannelTgz;
}

struct AboutInfo {
    std::string version;       // "1.2.3+4.gabc", or "0.0.0+unknown" without git
    std::string build_id;      // "AAAAMMDD.<sha9>[-dirty]", the commit's date
    std::string commit_date;   // "AAAA-MM-DD", the commit's, not the clock's
    std::string channel;       // one of the kChannel* words
    uint32_t protocol = 0;     // the engine's kProtocolVersion
    std::string license;       // SPDX: "GPL-3.0-or-later"
    // The image's /usr/share/sonora/build-id (ADR-0012) when the engine runs
    // from the image; empty everywhere else.
    std::string image_build_id;

    bool operator==(const AboutInfo& o) const {
        return version == o.version && build_id == o.build_id && commit_date == o.commit_date &&
               channel == o.channel && protocol == o.protocol && license == o.license &&
               image_build_id == o.image_build_id;
    }
    bool operator!=(const AboutInfo& o) const { return !(*this == o); }
};

// The reply text. Fields are not checked here: validate first.
std::string encode_about_info(const AboutInfo& info);

// Empty when every field may go on the wire; otherwise words naming the
// first that may not (empty where required, over kMaxAboutFieldBytes, a
// control byte or '=', an unknown channel, protocol 0).
std::string validate_about_info(const AboutInfo& info);

// The text back, or false with `why`. Refused: over kMaxAboutInfoBytes, a
// first line other than "about.info=<n>" with n >= 1, a line without '=',
// a known key twice or missing, and whatever validate_about_info refuses.
bool decode_about_info(std::string_view text, AboutInfo& info, std::string& why);

}  // namespace sonora::api
