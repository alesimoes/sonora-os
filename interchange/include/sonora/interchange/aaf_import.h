// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/interchange/aaf_document.h"
#include "sonora/interchange/interchange.h"

namespace sonora::interchange {

// AAF to a native session (ADR-0154). The reader is injected; with none,
// can_read is false.
class AafImporter : public Importer {
public:
    explicit AafImporter(AafReader* reader) : reader_(reader) {}
    // Media the probe cannot find is left out of the session and reported;
    // `missing`, when given, collects the file names.
    void set_media_probe(AafMediaProbe probe, std::vector<std::string>* missing = nullptr) {
        probe_ = std::move(probe);
        missing_ = missing;
    }
    bool can_read(const std::string& path) const override;
    bool read(const std::string& path, model::Snapshot& out, ConversionReport&,
              std::string& error) override;

private:
    AafReader* reader_;
    AafMediaProbe probe_;
    std::vector<std::string>* missing_ = nullptr;
};

// A reader over libaaf, or nullptr when built without SONORA_WITH_LIBAAF.
// The caller owns it.
AafReader* make_libaaf_reader();

}  // namespace sonora::interchange
