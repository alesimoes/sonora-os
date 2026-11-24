// SPDX-License-Identifier: GPL-3.0-or-later
//
// THE text of the first-use notice for online references, in one file so a
// legal review reads one place (ADR-0350). Nothing else in the interface
// words these points.
//
// Changing ANY string below changes the fingerprint; test_ui_online_refs pins
// (kOnlineAckVersion, fingerprint) together and fails until both are bumped:
// raise kOnlineAckVersion in sonora/analyze/refx_online.h so every operator is
// asked again, then update the pinned pair in that test.
#pragma once

#include <cstdint>
#include <string_view>

namespace sonora::ui {

inline constexpr std::string_view kOnlineNoticeTitle = "Online references";

// The service is named only here, where the warning needs it.
inline constexpr std::string_view kOnlineNoticePoints[] = {
    "The terms of service of the video site may forbid downloading. Sonora runs "
    "the downloader you installed yourself, on your machine; you are responsible "
    "for following those terms.",
    "The audio may be protected by copyright. It is used only to measure this "
    "mix against it, it is deleted afterwards unless you choose to keep it, and "
    "it is never sent anywhere. How you use it is your responsibility.",
    "The audio arrives compressed with loss (AAC or Opus). That makes reverb, "
    "dynamics and saturation harder to measure, so those results are graded "
    "lower and marked as coming from a lossy source.",
};

inline constexpr std::string_view kOnlineNoticeAccept = "I understand, allow";
inline constexpr std::string_view kOnlineNoticeDecline = "Cancel";

// The text of the lossy-source warning shown beside the notes.
inline constexpr std::string_view kLossyBadge = "Lossy source (AAC/Opus)";
inline constexpr std::string_view kLossyWarning =
    "Reverb, dynamics and delay are at best Approximate, saturation is not "
    "measured, and the EQ above 16 kHz is ignored.";

constexpr std::uint64_t fnv1a(std::string_view s, std::uint64_t h = 1469598103934665603ull) {
    for (char c : s) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}

constexpr std::uint64_t online_notice_fingerprint() {
    std::uint64_t h = fnv1a(kOnlineNoticeTitle);
    for (std::string_view p : kOnlineNoticePoints) h = fnv1a(p, h);
    h = fnv1a(kOnlineNoticeAccept, h);
    h = fnv1a(kOnlineNoticeDecline, h);
    h = fnv1a(kLossyBadge, h);
    return fnv1a(kLossyWarning, h);
}

}  // namespace sonora::ui
