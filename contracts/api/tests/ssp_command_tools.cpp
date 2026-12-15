// SPDX-License-Identifier: GPL-3.0-or-later
// The schemas of the tools generated from the command catalogue (ADR-0341
// section 2): one object per command, a `target` when the command acts on a
// track, an optional `argument` when it reads one, and the `reason` every
// write carries. The file bytes are a pure function of the catalogue and the
// tables in ssp_command_tools.h, so the coverage test can diff them.
#include "ssp_command_tools.h"

#include <algorithm>
#include <iterator>

#include "sonora/api/agent_policy.h"
#include "sonora/api/ssp_file_name.h"

namespace sonora::api::ssptools {

namespace {

template <typename T, std::size_t N, typename Pred>
const T* find_in(const T (&table)[N], Pred pred) {
    const T* end = std::end(table);
    const T* it = std::find_if(std::begin(table), end, pred);
    return it == end ? nullptr : it;
}

std::string quote(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            default: out += c;
        }
    }
    return out + "\"";
}

const char* const kIdText =
    "An opaque id the engine issued (trk:12, bus:3, ins:12/2).";

const char* const kStagedArgText =
    "Staged in this job's one undo step. Explicit targets as key=value words: tracks=trk:1,trk:2 "
    "regions=rgn:5 from=<frame> to=<frame> at=<frame> db=<dB> colour=<1-16> param=<lane> "
    "count=<n> channels=<1|2>, and name=<text> last (it takes the rest). See "
    "docs/protocol/ssp/mcp-server.md, Staged commands.";

std::vector<std::string> effects_of(const std::string& command) {
    std::vector<std::string> ops;
    for (const OpEffect& e : kOpEffects) {
        if (command == e.command) ops.push_back(e.op);
    }
    return ops;
}

std::string schema_text(const CommandSpec& c) {
    const std::string id = c.id;
    const bool has_target = c.target == CommandTarget::Track;
    std::string s = "{\n";
    s += "  \"$schema\": \"https://json-schema.org/draft/2020-12/schema\",\n";
    s += "  \"$id\": " + quote("ssp/1/" + id + ".schema.json") + ",\n";
    s += "  \"title\": " + quote(id) + ",\n";
    std::string help = c.help;
    if (!help.empty() && help.back() != '.') help += '.';
    s += "  \"description\": " + quote(help) + ",\n";
    s += "  \"x-ssp-kind\": \"command\",\n";
    s += "  \"x-ssp-command\": " + quote(id) + ",\n";
    const std::vector<std::string> ops = effects_of(id);
    if (!ops.empty()) {
        s += "  \"x-ssp-effects\": [\n";
        for (std::size_t i = 0; i < ops.size(); ++i) {
            s += "    " + quote(ops[i]) + (i + 1 < ops.size() ? ",\n" : "\n");
        }
        s += "  ],\n";
    }
    s += "  \"annotations\": {\n";
    s += "    \"readOnlyHint\": false,\n";
    s += std::string("    \"destructiveHint\": ") +
         (agent_command_destructive(id) ? "true" : "false") + ",\n";
    s += "    \"idempotentHint\": false,\n";
    s += "    \"openWorldHint\": false\n";
    s += "  },\n";
    s += "  \"type\": \"object\",\n";
    s += "  \"properties\": {\n";
    if (has_target) {
        s += "    \"target\": {\n      \"type\": \"string\",\n      \"minLength\": 1,\n"
             "      \"maxLength\": 64,\n      \"description\": " + quote(kIdText) + "\n    },\n";
    }
    // ADR-0380 E2: a staged id takes its explicit targets in the argument,
    // since the engine has no selection to read them from.
    const bool staged = agent_command_staged(id, id);
    if (c.takes_argument || staged) {
        s += "    \"argument\": {\n      \"type\": \"string\",\n      \"minLength\": 1,\n"
             "      \"maxLength\": 512,\n      \"description\": " +
             quote(staged ? kStagedArgText
                          : "The command's argument, as its description says; omitted when it "
                            "has a default.") +
             "\n    },\n";
    }
    s += "    \"reason\": {\n      \"type\": \"string\",\n      \"minLength\": 1,\n"
         "      \"maxLength\": 200,\n"
         "      \"description\": \"One line: why. Goes to the audit.\"\n    }\n";
    s += "  },\n";
    s += std::string("  \"required\": [\n") + (has_target ? "    \"target\",\n" : "") +
         "    \"reason\"\n  ],\n";
    s += "  \"additionalProperties\": false\n}\n";
    return s;
}

std::string example_text(const CommandSpec& c, bool valid) {
    const bool has_target = c.target == CommandTarget::Track;
    std::string s = "{\n";
    // The invalid one drops the reason: every write must say why.
    if (has_target) s += "  \"target\": \"trk:3\"" + std::string(valid ? ",\n" : "\n");
    if (valid) s += "  \"reason\": \"example\"\n";
    return s + "}\n";
}

}  // namespace

const Exclusion* find_exclusion(const std::string& id) {
    return find_in(kCommandExclusions, [&](const Exclusion& e) { return id == e.id; });
}

const Alias* find_alias(const std::string& id) {
    return find_in(kCommandAliases, [&](const Alias& a) { return id == a.command; });
}

bool is_generated(const std::string& id) {
    return find_exclusion(id) == nullptr && find_alias(id) == nullptr;
}

bool is_harmless(const std::string& id) {
    return std::any_of(std::begin(kHarmlessCommands), std::end(kHarmlessCommands),
                       [&](const char* h) { return id == h; });
}

std::vector<GeneratedFile> generate_command_tools() {
    std::vector<GeneratedFile> files;
    for (const CommandSpec& c : command_catalog()) {
        if (!is_generated(c.id)) continue;
        const std::string stem = sonora::api::ssp_file_stem(c.id);
        files.push_back({stem + ".schema.json", schema_text(c)});
        files.push_back({"examples/" + stem + ".valid.json", example_text(c, true)});
        files.push_back({"examples/" + stem + ".invalid.json", example_text(c, false)});
    }
    return files;
}

}  // namespace sonora::api::ssptools
