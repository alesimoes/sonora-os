// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_migrations.h"

namespace sonora::model::detail {

namespace {

// A key already there is kept and checked by the reader as a current
// one: a file re-labelled to an older version by hand, or by the tests
// that make old files out of new ones, still names a valid mode or is
// refused for it.
void fill_read(json::Value& v) {
    if (!v.is_object() || v.find("automation_mode") != nullptr) return;
    v.set("automation_mode", json::Value::string("read"));
}

}  // namespace

// Every aux bus and the monitor bus gain "automation_mode": "read"
// (ADR-0027 §10): a version 36 session played their lanes as Read, which
// is what it plays now.
bool v36_to_v37(json::Value& root, std::vector<Repair>&, std::string&) {
    json::Value* buses = root.find("buses");
    for (std::size_t i = 0; buses != nullptr && buses->is_array() && i < buses->items().size();
         ++i) {
        fill_read(buses->items()[i]);
    }
    if (json::Value* master = root.find("monitor_bus")) fill_read(*master);
    return true;
}

}  // namespace sonora::model::detail
