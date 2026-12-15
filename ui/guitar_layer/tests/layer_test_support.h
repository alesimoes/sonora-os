// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <string>

#include "sonora/api/fake_guitar_layer.h"
#include "sonora/ui_guitar_layer/layer_model.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

namespace sonora::ui_guitar_layer::test {

inline LayerOutcome document(const api::LayerAnalysis& a) {
    LayerOutcome o;
    o.kind = LayerOutcome::Kind::Document;
    o.document_json = api::encode_layer_analysis(a);
    return o;
}

// A model reviewing the fake's six notes.
inline LayerModel reviewed() {
    LayerModel m("12", "Gtr Bus");
    m.begin_analyze();
    m.finish(document(api::testing::fake_layer_analysis()));
    return m;
}

}  // namespace sonora::ui_guitar_layer::test
