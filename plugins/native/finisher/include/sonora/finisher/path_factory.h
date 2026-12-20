// SPDX-License-Identifier: GPL-3.0-or-later
//
// How the Modern engine gets a path stage (ADR-0356 section 11): a stage's
// `kind` in the profile data is a stable native plug-in id
// ("org.sonora.compressor"), and the factory makes that kernel behind the
// SDK Processor interface. Injected, so the path runner is tested with a
// fake (tests/fake_path_factory.h) and only the real factory links the
// native kernel libraries. Called from prepare() (control thread): it
// allocates; the audio thread only runs what it built.
#pragma once

#include <memory>
#include <string_view>

#include "sonora/native/processor.h"

namespace sonora::finisher {

class PathFactory {
public:
    virtual ~PathFactory() = default;
    // Whether `kind` names a kernel this factory makes: the schema-2
    // validator refuses a profile whose stage it does not know.
    virtual bool knows(std::string_view kind) const = 0;
    // Null for an unknown kind; the caller fails prepare() loudly then.
    virtual std::unique_ptr<native::Processor> create(std::string_view kind) = 0;
};

}  // namespace sonora::finisher
