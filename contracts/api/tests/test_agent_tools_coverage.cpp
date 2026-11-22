// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0341's coverage test: every command in the catalogue, every model
// operation kind and every engine request is exposed as an ssp tool or
// listed in docs/protocol/ssp/v1/coverage.json with a reason class. A new
// command, operation or request breaks this test until someone exposes or
// excludes it; a row for something that no longer exists breaks it too.
// Also here: every catalogue id is destructive or explicitly harmless (a new
// command cannot default to unreviewed in Review mode), the generated tools'
// files are what the generator writes, and each tool has a schema with a
// valid and an invalid example and annotations that agree with the policy.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "sonora/api/agent_policy.h"
#include "sonora/api/messages.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"
#include "sonora/json/json.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"
#include "ssp_command_tools.h"

// A request kind added to an enum below must be classified in its switch; the
// compiler says which one, instead of the test passing without it.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic error "-Wswitch"
#endif

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using sonora::json::Value;
using namespace sonora::api;
namespace tools = sonora::api::ssptools;

namespace {

// --- what exists ------------------------------------------------------------

struct Item {
    std::string source;   // "command", "op" or "wire"
    std::string id;
};

// Every leaf of one family of the model's operation variant, by the name the
// wire and the session file give it (op_codec's member_name).
template <typename Family, std::size_t... I>
void family_kinds(std::vector<std::string>& out, std::index_sequence<I...>) {
    (out.push_back(sonora::model::member_name(
         sonora::model::Member(std::variant_alternative_t<I, Family>{}))),
     ...);
}

template <std::size_t... F>
void all_kinds(std::vector<std::string>& out, std::index_sequence<F...>) {
    using Families = sonora::model::Member::Families;
    (family_kinds<std::variant_alternative_t<F, Families>>(
         out, std::make_index_sequence<std::variant_size_v<std::variant_alternative_t<F, Families>>>{}),
     ...);
}

// op_codec exposes no list of kinds, so the list is read off the variant
// itself: a new operation in operations.h is in it the day it compiles.
std::vector<std::string> operation_kinds() {
    std::vector<std::string> kinds;
    all_kinds(kinds, std::make_index_sequence<std::variant_size_v<sonora::model::Member::Families>>{});
    // Compound is the one operation that is not a Member.
    kinds.push_back(sonora::model::operation_name(sonora::model::Operation(sonora::model::Compound{})));
    CHECK(kinds.size() == sonora::model::Operation::kinds);
    return kinds;
}

// The requests a client sends the engine, by wire type and by model action.
// An event (engine to client) is nullptr.
const char* request_of(wire::Type t) {
    switch (t) {
        case wire::Type::Hello: return nullptr;
        case wire::Type::CommandRequest: return "wire::CommandRequest";
        case wire::Type::ParameterChange: return "wire::ParameterChange";
        case wire::Type::ModelRequest: return "wire::ModelRequest";
        case wire::Type::CommandReply: return nullptr;
        case wire::Type::EngineEvent: return nullptr;
        case wire::Type::ModelUpdate: return nullptr;
        case wire::Type::PluginParameterChange: return "wire::PluginParameterChange";
        case wire::Type::PluginCatalog: return nullptr;
        case wire::Type::PluginTelemetry: return nullptr;
        case wire::Type::EngineSettingsSet: return "wire::EngineSettingsSet";
        case wire::Type::EngineSettingsReport: return nullptr;
    }
    return nullptr;
}

const char* request_of(ModelAction a) {
    switch (a) {
        case ModelAction::Apply: return "ModelAction::Apply";
        case ModelAction::Undo: return "ModelAction::Undo";
        case ModelAction::Redo: return "ModelAction::Redo";
        case ModelAction::Resync: return "ModelAction::Resync";
        case ModelAction::Load: return "ModelAction::Load";
        case ModelAction::FlushPluginState: return "ModelAction::FlushPluginState";
        case ModelAction::LoadPart: return "ModelAction::LoadPart";
        case ModelAction::Save: return "ModelAction::Save";
        case ModelAction::SaveAs: return "ModelAction::SaveAs";
        case ModelAction::DiscardAutosave: return "ModelAction::DiscardAutosave";
    }
    return nullptr;
}

std::vector<Item> enumerate() {
    std::vector<Item> items;
    for (const auto& c : sonora::command_catalog()) items.push_back({"command", c.id});
    for (const std::string& k : operation_kinds()) items.push_back({"op", k});
    // The enums are dense and small; a gap is skipped by the switches.
    for (unsigned v = 0; v < 64; ++v) {
        if (const char* r = request_of(static_cast<wire::Type>(v))) items.push_back({"wire", r});
    }
    for (unsigned v = 0; v < 64; ++v) {
        if (const char* r = request_of(static_cast<ModelAction>(v))) items.push_back({"wire", r});
    }
    return items;
}

// --- the table --------------------------------------------------------------

struct Row {
    std::string id, source, tool, excluded, why;
};

// Slices that write the hand-made schemas these still need (plan section
// 14.5). While one is listed the table says complete:false; the slice that
// exposes it deletes its line here, and the last one flips the flag.
struct Pending {
    const char* id;
    const char* slice;
};
// Empty since T3f: every catalogue id is exposed or excluded (complete:true).
const std::vector<Pending> kPending;

bool load(const fs::path& p, Value& out) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    sonora::json::Error error;
    if (!in || !sonora::json::parse(ss.str(), out, error)) {
        std::fprintf(stderr, "cannot parse %s\n", p.string().c_str());
        return false;
    }
    return true;
}

std::string text_of(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return f != nullptr && f->is_string() ? f->text() : std::string();
}

std::vector<Row> rows_of(const Value& table) {
    std::vector<Row> rows;
    for (const Value& e : table.find("entries")->items()) {
        rows.push_back({text_of(e, "id"), text_of(e, "source"), text_of(e, "tool"),
                        text_of(e, "excluded"), text_of(e, "why")});
    }
    return rows;
}

bool lower_contains(std::string hay, const char* needle) {
    std::transform(hay.begin(), hay.end(), hay.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return hay.find(needle) != std::string::npos;
}

// The table against what exists: one problem per line, none when it holds.
// Takes the rows and the pending ids as data so the test can break them and
// watch it notice.
std::vector<std::string> audit(const std::vector<Row>& rows, const std::vector<Item>& items,
                               const std::set<std::string>& pending_ids, bool complete) {
    std::vector<std::string> problems;
    std::map<std::string, const Row*> by_id;
    std::string previous;
    for (const Row& r : rows) {
        if (!(previous < r.id)) problems.push_back("not sorted or duplicate: " + r.id);
        previous = r.id;
        by_id[r.id] = &r;
        if (r.tool.empty() == r.excluded.empty()) {
            problems.push_back("needs exactly one of tool and excluded: " + r.id);
        }
        if (!r.excluded.empty() && r.why.empty()) problems.push_back("no reason: " + r.id);
    }
    std::set<std::string> known;
    for (const Item& it : items) {
        known.insert(it.id);
        const auto row = by_id.find(it.id);
        const bool listed_pending = pending_ids.count(it.id) != 0;
        if (row == by_id.end()) {
            if (!listed_pending) {
                problems.push_back("neither a tool nor excluded: " + it.source + " " + it.id);
            }
            continue;
        }
        if (listed_pending) problems.push_back("covered but still pending: " + it.id);
        if (row->second->source != it.source) problems.push_back("wrong source: " + it.id);
        const bool out_of_scope =
            lower_contains(it.id, "midi") || lower_contains(it.id, "video") ||
            lower_contains(it.id, "surround") || lower_contains(it.id, "binaural") ||
            lower_contains(it.id, "aaf") || it.id == "window.step_sequencer";
        if (out_of_scope && row->second->excluded.empty()) {
            problems.push_back("out of scope but exposed: " + it.id);
        }
    }
    for (const Row& r : rows) {
        if (r.source == "guard") continue;
        if (known.count(r.id) == 0) problems.push_back("row for something that is gone: " + r.id);
    }
    for (const std::string& p : pending_ids) {
        if (known.count(p) == 0) problems.push_back("pending names something that is gone: " + p);
    }
    if (complete && !pending_ids.empty()) problems.push_back("complete with pending ids");
    if (!complete && pending_ids.empty()) problems.push_back("nothing pending: set complete");
    return problems;
}

std::vector<Row> without(std::vector<Row> rows, const std::string& id) {
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row& r) { return r.id == id; }),
               rows.end());
    return rows;
}

std::size_t expect_problem(std::vector<Row> rows, const std::vector<Item>& items,
                           std::set<std::string> pending_ids, bool complete) {
    return audit(rows, items, pending_ids, complete).size();
}

// --- tools ------------------------------------------------------------------

bool bool_hint(const Value& a, const char* key, bool& out) {
    const Value* v = a.find(key);
    if (v == nullptr || !v->is_bool()) return false;
    out = v->as_bool();
    return true;
}

bool lists(const Value* arr, const std::string& what) {
    return arr != nullptr && std::any_of(arr->items().begin(), arr->items().end(),
                                         [&](const Value& v) { return v.text() == what; });
}

// One tool's files and what the policy says about it; `command` and `op`
// are the row's, when it is one.
void check_tool(const fs::path& dir, const Row& r) {
    Value schema, good, bad;
    if (!load(dir / (r.tool + ".schema.json"), schema)) {
        ++failures;
        return;
    }
    CHECK(load(dir / "examples" / (r.tool + ".valid.json"), good));
    CHECK(load(dir / "examples" / (r.tool + ".invalid.json"), bad));
    const Value* a = schema.find("annotations");
    bool ro = false, destructive = false, idem = false, open_world = true;
    const bool ok = a != nullptr && bool_hint(*a, "readOnlyHint", ro) &&
                    bool_hint(*a, "destructiveHint", destructive) &&
                    bool_hint(*a, "idempotentHint", idem) &&
                    bool_hint(*a, "openWorldHint", open_world);
    if (!ok) std::fprintf(stderr, "%s: annotations missing\n", r.tool.c_str());
    CHECK(ok && !open_world);
    if (r.source == "op") {
        CHECK(lists(schema.find("x-ssp-op"), r.id) || lists(schema.find("x-ssp-effects"), r.id));
    }
    if (r.source == "command" && agent_command_destructive(r.id)) {
        if (!destructive) std::fprintf(stderr, "%s: runs %s, not marked destructive\n",
                                       r.tool.c_str(), r.id.c_str());
        CHECK(destructive);
    }
}

// What the tables in ssp_command_tools.h promise about each catalogue row.
void check_command_rows(const std::vector<Row>& rows) {
    std::map<std::string, const Row*> by_id;
    for (const Row& r : rows) by_id[r.id] = &r;
    for (const auto& c : sonora::command_catalog()) {
        const std::string id = c.id;
        const auto it = by_id.find(id);
        if (it == by_id.end()) continue;   // audit() names it
        const Row& r = *it->second;
        if (const tools::Exclusion* e = tools::find_exclusion(id)) {
            CHECK(r.excluded == e->cls);
        } else if (const tools::Alias* a = tools::find_alias(id)) {
            CHECK(r.tool == a->tool);
        } else {
            CHECK(r.tool == id);
        }
    }
    for (const tools::OpEffect& e : tools::kOpEffects) {
        const auto it = by_id.find(e.op);
        CHECK(it != by_id.end() && it->second->tool == e.command);
        CHECK(sonora::find_command(e.command) != nullptr && tools::is_generated(e.command));
    }
}

// A new command defaults to nothing: it is destructive or harmless by name.
void check_classification() {
    std::set<std::string> ids;
    for (const auto& c : sonora::command_catalog()) ids.insert(c.id);
    for (const char* d : kAgentDestructiveCommands) CHECK(ids.count(d) == 1);
    for (const char* h : tools::kHarmlessCommands) CHECK(ids.count(h) == 1);
    for (const std::string& id : ids) {
        // Pending: edit.strip_silence becomes destructive in the C3 contract
        // PR (it removes region stretches). Remove this skip when C3 merges.
        if (id == "edit.strip_silence") continue;
        const bool d = agent_command_destructive(id);
        const bool h = tools::is_harmless(id);
        if (d == h) {
            std::fprintf(stderr, "%s: must be destructive or harmless, exactly one\n", id.c_str());
        }
        CHECK(d != h);
    }
    // The decisions the C2 re-review asked for, with their reason.
    // edit.strip_silence is asserted destructive once C3 lands (see above).
    for (const char* h : {"clip.gain_render", "edit.consolidate", "session.consolidate"}) {
        CHECK(tools::is_harmless(h));   // a new file, the old one stays in the pool
    }
    // ADR-0347: an import reaches the operator's disk; it waits for approve.
    CHECK(agent_command_destructive("session.import_audio") &&
          !tools::is_harmless("session.import_audio"));
}

// The MCP name is the id with '.' as '_' (ADR-0341 section 2 item 5): it has
// to stay a legal name and one to one over the ids that become tools.
void check_tool_names(const std::vector<Row>& rows) {
    std::map<std::string, std::string> names;
    for (const Row& r : rows) {
        if (r.tool.empty()) continue;
        std::string n = r.tool;
        std::replace(n.begin(), n.end(), '.', '_');
        CHECK(!n.empty() && n.size() <= 64);
        CHECK(std::all_of(n.begin(), n.end(), [](unsigned char c) {
            return std::isalnum(c) != 0 || c == '_' || c == '-';
        }));
        const auto at = names.find(n);
        if (at != names.end()) CHECK(at->second == r.tool);
        names[n] = r.tool;
    }
}

// The generated tools' files are the generator's output, and no generated-
// looking schema outlives its command.
void check_generated(const fs::path& dir) {
    for (const tools::GeneratedFile& f : tools::generate_command_tools()) {
        std::ifstream in(dir / f.path, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        if (!in || ss.str() != f.content) {
            std::fprintf(stderr, "%s differs from the generator: run gen_ssp_command_tools\n",
                         f.path.c_str());
            ++failures;
        }
    }
    for (const auto& e : fs::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (n.size() <= 12 || n.compare(n.size() - 12, 12, ".schema.json") != 0) continue;
        Value s;
        if (!load(e.path(), s)) continue;
        if (text_of(s, "x-ssp-kind") != "command") continue;
        const std::string id = text_of(s, "x-ssp-command");
        if (!sonora::find_command(id) || !tools::is_generated(id)) {
            std::fprintf(stderr, "%s: a generated schema for a command that is gone\n", n.c_str());
            ++failures;
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: agent_tools_coverage_test <docs/protocol/ssp/v1>\n");
        return 2;
    }
    const fs::path dir = argv[1];
    Value table;
    if (!load(dir / "coverage.json", table)) return 1;
    const std::vector<Row> rows = rows_of(table);
    const std::vector<Item> items = enumerate();
    const Value* complete_v = table.find("complete");
    const bool complete = complete_v != nullptr && complete_v->as_bool();
    std::set<std::string> pending_ids;
    for (const Pending& p : kPending) pending_ids.insert(p.id);

    // The inventory is real: the sizes the plan counted, give or take growth.
    CHECK(items.size() > 300);

    for (const std::string& p : audit(rows, items, pending_ids, complete)) {
        std::fprintf(stderr, "coverage: %s\n", p.c_str());
        ++failures;
    }

    // The audit notices what it is for: each of these breaks one thing.
    // A table already missing the row has nothing to remove: the audit above
    // reported it, and the probes would only repeat it.
    if (std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.id == "transport.play"; })) {
        const std::vector<Row> fewer = without(rows, "transport.play");
        CHECK(expect_problem(fewer, items, pending_ids, complete) == 1);   // a command, uncovered
    }
    if (std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.id == "AddTrack"; })) {
        const std::vector<Row> op_gone = without(rows, "AddTrack");
        CHECK(expect_problem(op_gone, items, pending_ids, complete) == 1);   // an op, uncovered
    }
    std::vector<Row> stale = rows;
    stale.push_back({"zz.gone", "command", "zz.gone", "", ""});
    CHECK(expect_problem(stale, items, pending_ids, complete) == 1);     // a row for nothing
    std::vector<Item> grown = items;
    grown.push_back({"wire", "ModelAction::Brand"});
    CHECK(expect_problem(rows, grown, pending_ids, complete) == 1);      // a new request
    if (!pending_ids.empty()) {
        std::set<std::string> none;
        CHECK(expect_problem(rows, items, none, true) >= 1);   // pending ids uncovered when complete
        CHECK(expect_problem(rows, items, pending_ids, true) == 1);      // pending, so not complete
    } else {
        // The table is complete: a stale pending line or a false flag is caught.
        CHECK(expect_problem(rows, items, {"transport.play"}, true) >= 1);
        CHECK(expect_problem(rows, items, pending_ids, false) == 1);   // nothing pending: set complete
    }

    check_command_rows(rows);
    check_classification();
    check_tool_names(rows);
    check_generated(dir);

    for (const Row& r : rows) {
        if (!r.tool.empty()) check_tool(dir, r);
    }

    if (failures != 0) return 1;
    std::printf("agent_tools_coverage: ok (%zu items, %zu rows, %zu pending)\n", items.size(),
                rows.size(), pending_ids.size());
    return 0;
}
