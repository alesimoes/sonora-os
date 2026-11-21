// SPDX-License-Identifier: GPL-3.0-or-later
//
// tempo.edit and session.key are Interface-domain commands: the engine has
// no handler for them, so the mix agent's agent.command found nothing. The
// agent's host now makes the operation the interface would have sent. These
// tests build it from a document and apply it with the model, as the engine
// does, so a refusal here is a refusal there.
#include <cstdio>
#include <string>

#include "agent_session_state.h"
#include "sonora/api/messages.h"
#include "sonora/api/wire.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_key.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora;

model::Snapshot fresh() { return model::new_session(model::SessionSettings{}); }

// The op as the document applies it; the new snapshot's settings.
bool run(const std::string& id, const std::string& arg, model::Snapshot& doc, std::string& why) {
    model::Operation op{model::SetSettings{}};
    if (!agent_session_state_op(id, arg, doc, op, why)) return false;
    model::Document d(doc);
    model::ReplicationUpdate update;
    if (!d.apply(op, update, why)) return false;
    doc = d.current();
    return true;
}

void only_two_commands_are_taken() {
    CHECK(is_agent_session_state_command("tempo.edit"));
    CHECK(is_agent_session_state_command("session.key"));
    CHECK(!is_agent_session_state_command("tempo.undo"));
    CHECK(!is_agent_session_state_command("transport.play"));
    model::Snapshot doc = fresh();
    std::string why;
    CHECK(!run("transport.play", "", doc, why));
}

void a_tempo_is_set_at_a_frame() {
    model::Snapshot doc = fresh();
    std::string why;
    CHECK(run("tempo.edit", "96", doc, why));
    CHECK(doc.settings.tempo.size() == 1 && doc.settings.tempo[0].bpm == 96.0f);
    CHECK(run("tempo.edit", "140 bpm@480000", doc, why));
    CHECK(doc.settings.tempo.size() == 2 && doc.settings.tempo[1].at == 480000 &&
          doc.settings.tempo[1].bpm == 140.0f);
    // The same map again is a refusal the model would not make, said plainly.
    CHECK(!run("tempo.edit", "140@480000", doc, why) && !why.empty());
}

void a_ramp_and_a_scale_need_their_range() {
    model::Snapshot doc = fresh();
    std::string why;
    CHECK(!run("tempo.edit", "120>90", doc, why));
    CHECK(why.find("tempo.edit takes") != std::string::npos);
    CHECK(!run("tempo.edit", "x2@0", doc, why));
    const std::size_t before = doc.settings.tempo.size();
    CHECK(run("tempo.edit", "120>90@0..960000", doc, why));
    CHECK(doc.settings.tempo.size() > before);
    CHECK(run("tempo.edit", "x2@0..96000", doc, why));
}

void a_meter_goes_on_a_bar_line_and_a_change_can_go() {
    model::Snapshot doc = fresh();
    std::string why;
    CHECK(run("tempo.edit", "3/4@100000", doc, why));
    CHECK(doc.settings.tempo.size() == 2 && doc.settings.tempo[1].meter[0] == 3 &&
          doc.settings.tempo[1].meter[1] == 4);
    CHECK(!run("tempo.edit", "0/4", doc, why));
    CHECK(run("tempo.edit", "remove@100000", doc, why));
    CHECK(doc.settings.tempo.size() == 1);
    CHECK(!run("tempo.edit", "remove", doc, why));   // one tempo, nothing to remove
}

void nothing_the_interface_needs_a_selection_for_is_guessed() {
    model::Snapshot doc = fresh();
    std::string why;
    CHECK(!run("tempo.edit", "", doc, why));
    CHECK(!run("tempo.edit", "fast", doc, why));
    CHECK(!run("tempo.edit", "detect", doc, why));
    CHECK(!run("tempo.edit", "96@-5", doc, why));
    CHECK(!run("tempo.edit", "96@10..5", doc, why));
    CHECK(doc.settings.tempo.size() == 1 && doc.settings.tempo[0].bpm == 120.0f);
}

void the_key_is_set_and_cleared() {
    model::Snapshot doc = fresh();
    std::string why;
    CHECK(run("session.key", "A minor", doc, why));
    CHECK(doc.settings.key.set && doc.settings.key.tonic == 9 &&
          doc.settings.key.mode == model::KeyMode::Minor);
    CHECK(!run("session.key", "A minor", doc, why));   // already that key
    CHECK(!run("session.key", "H flat", doc, why));
    CHECK(run("session.key", "none", doc, why));
    CHECK(!doc.settings.key.set);
}

void the_request_is_the_apply_an_interface_sends() {
    model::Snapshot doc = fresh();
    std::string request, why;
    CHECK(agent_session_state_request("tempo.edit", "100", doc, request, why));
    api::ModelRequest m;
    CHECK(api::wire::decode(request, m, why) && m.action == api::ModelAction::Apply && !m.op.empty());
    CHECK(!agent_session_state_request("tempo.edit", "fast", doc, request, why));
}

}  // namespace

int main() {
    only_two_commands_are_taken();
    a_tempo_is_set_at_a_frame();
    a_ramp_and_a_scale_need_their_range();
    a_meter_goes_on_a_bar_line_and_a_change_can_go();
    nothing_the_interface_needs_a_selection_for_is_guessed();
    the_key_is_set_and_cleared();
    the_request_is_the_apply_an_interface_sends();
    if (failures != 0) return 1;
    std::puts("agent_session_state: ok");
    return 0;
}
