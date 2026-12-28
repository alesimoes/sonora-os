// SPDX-License-Identifier: GPL-3.0-or-later
//
// An optional second separator that splits a drum stem into its pieces. None
// is shipped, downloaded or assumed: the user may install one, and it is
// reached only through this seam. Offline only.
#pragma once

#include <atomic>
#include <string>

#include "kit_audio.h"
#include "sonora/analyze/separation.h"

namespace sonora::analyze::drumkit_extract {

class PieceSeparator {
public:
    virtual ~PieceSeparator() = default;
    virtual std::string model_name() const = 0;
    virtual bool non_commercial() const = 0;
    // `kick` and `snare` come back on `drums`' timeline and rate, finished
    // (finish_audio). False with `error`; "cancelled" when `cancel` went true.
    virtual bool split(const Audio& drums, Audio& kick, Audio& snare, const std::atomic<bool>* cancel,
                       std::string& error) = 0;
};

// A separation backend whose stems include "kick" and "snare".
class BackendPieceSeparator final : public PieceSeparator {
public:
    explicit BackendPieceSeparator(SeparationBackend& backend) : backend_(backend) {}
    std::string model_name() const override { return backend_.model_name(); }
    bool non_commercial() const override { return backend_.non_commercial(); }
    bool split(const Audio& drums, Audio& kick, Audio& snare, const std::atomic<bool>* cancel,
               std::string& error) override;

private:
    SeparationBackend& backend_;
};

// The stem called `name` of one separation of `in`, finished.
bool take_stem(SeparationOutput& out, const char* name, Audio& stem, std::string& error);
bool run_separation(SeparationBackend& backend, const Audio& in, const std::atomic<bool>* cancel,
                    SeparationOutput& out, std::string& error);

}  // namespace sonora::analyze::drumkit_extract
