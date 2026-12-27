// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim panel's target file (ADR-0345): the button is offered only once
// plugin.file.get answered with the slot (plan B: hidden for an engine that
// has no such command, answers it with nothing, or has no capability), a
// set goes out as the wire text, a refusal is held and keeps the slot, and a
// reset forgets everything.
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/plugin_files.h"
#include "trim_files.h"
#include "trim_rig.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

struct Rig {
    bool available = true;
    uint64_t next_seq = 1;
    std::vector<std::pair<std::string, std::string>> sent;
    std::vector<std::string> held;
    TrimFiles files{TrimFiles::Link{
        [this] { return available; },
        [this](const std::string& c, const std::string& a) {
            sent.emplace_back(c, a);
            return next_seq++;
        },
        [this](const std::string& t) { held.push_back(t); }}};
};

std::string info_text(const std::string& path) {
    api::InsertInfo i = api::testing::fake_trim_insert_files(7);
    i.files[0].path = path;
    return api::encode_insert_info(i);
}

int hidden_until_answered() {
    Rig r;
    CHECK(!r.files.visible(7, "target"));
    r.files.request(7);
    CHECK(r.sent.size() == 1 && r.sent[0].first == "plugin.file.get" && r.sent[0].second == "7");
    CHECK(!r.files.visible(7, "target"));         // asked, not answered
    r.files.request(7);
    CHECK(r.sent.size() == 1);                    // once
    CHECK(r.files.on_reply(1, true, info_text("")));
    CHECK(r.files.visible(7, "target") && r.files.take_changed());
    CHECK(!r.files.visible(7, "other"));
    CHECK(!r.files.on_reply(99, true, ""));       // not ours
    return 0;
}

int plan_b_hidden() {
    Rig none;
    none.available = false;
    none.files.request(7);
    CHECK(none.sent.empty() && !none.files.visible(7, "target"));

    Rig unknown;            // UnknownCommand: a failed get
    unknown.files.request(7);
    CHECK(unknown.files.on_reply(1, false, "unknown command"));
    CHECK(!unknown.files.visible(7, "target") && unknown.held.empty());

    Rig empty;              // an answer with no slot at all
    empty.files.request(7);
    api::InsertInfo i;
    i.insert = 7;
    empty.files.on_reply(1, true, api::encode_insert_info(i));
    CHECK(!empty.files.visible(7, "target"));

    Rig garbage;
    garbage.files.request(7);
    garbage.files.on_reply(1, true, "not an insert info");
    CHECK(!garbage.files.visible(7, "target"));
    return 0;
}

int set_and_refusal() {
    Rig r;
    r.files.request(7);
    r.files.on_reply(1, true, info_text(""));
    CHECK(r.files.choose(7, "target", "/home/x/shape.json"));
    CHECK(r.sent.size() == 2 && r.sent[1].first == "plugin.file.set");
    api::PluginFileSet m;
    std::string why;
    CHECK(api::decode_plugin_file_set(r.sent[1].second, m, why));
    CHECK(m.insert == 7 && m.slot == "target" && m.path == "/home/x/shape.json");
    CHECK(r.files.busy(7));
    // A refusal: held, slot kept.
    CHECK(r.files.on_reply(2, false, "the file has 12 values, not 24"));
    CHECK(!r.files.busy(7));
    CHECK(r.held.size() == 1 && r.held[0] == "the file has 12 values, not 24");
    CHECK(r.files.visible(7, "target") && r.files.slot(7, "target")->path.empty());
    // The reason stays for the panel after the held notice is dismissed, and
    // the panel is told to redraw.
    CHECK(r.files.error(7) == "the file has 12 values, not 24" && r.files.take_changed());
    // Ok: the reply carries the slot as it is now.
    CHECK(r.files.choose(7, "target", "/home/x/shape.json"));
    CHECK(r.files.error(7).empty());             // a new attempt: the old reason is gone
    CHECK(r.files.on_reply(3, true, info_text("/home/x/shape.json")));
    CHECK(r.files.error(7).empty());
    CHECK(r.files.slot(7, "target")->path == "/home/x/shape.json");
    // Back to the default: an empty path.
    CHECK(r.files.choose(7, "target", ""));
    CHECK(api::decode_plugin_file_set(r.sent.back().second, m, why) && m.path.empty());
    return 0;
}

int refuses_before_sending() {
    Rig r;
    CHECK(!r.files.choose(7, "target", "/x.json"));          // not offered yet
    CHECK(r.sent.empty() && r.held.size() == 1);
    r.files.request(7);
    r.files.on_reply(1, true, info_text(""));
    const std::size_t sent = r.sent.size();
    CHECK(!r.files.choose(7, "target", "relative/shape.json"));
    CHECK(r.sent.size() == sent && r.held.size() == 2);
    return 0;
}

int reset_forgets() {
    Rig r;
    r.files.request(7);
    r.files.on_reply(1, true, info_text(""));
    r.files.reset();
    CHECK(!r.files.visible(7, "target"));
    r.files.request(7);
    CHECK(r.sent.size() == 2);                    // asked again for the new session
    return 0;
}

}  // namespace

int main() {
    if (int r = hidden_until_answered()) return r;
    if (int r = plan_b_hidden()) return r;
    if (int r = set_and_refusal()) return r;
    if (int r = refuses_before_sending()) return r;
    if (int r = reset_forgets()) return r;
    return 0;
}
