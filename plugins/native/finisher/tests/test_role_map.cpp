// SPDX-License-Identifier: GPL-3.0-or-later
//
// data/roles_default.json (plan finisher.role_rack, section 0 item 5 and G4):
// the default track-name to role map is data, so it is checked against the
// profiles it names:
//   - every role id (rules, bus roles, aliases, the Master's) is a profile
//     of the Modern seed (`role_<id>`, or the Master's `dense`);
//   - every Track role profile has a way in: a name rule or a bus rule;
//   - no word names two roles (a track name must not match twice);
//   - no recording-specific name is in the file: the words are generic
//     instrument words, lower case, and a session's own names go in its
//     roles.json (a name stays out of the repository).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/json/json.h"

namespace fin = sonora::finisher;
namespace m = sonora::finisher::modern;
namespace json = sonora::json;

namespace {

bool has_role(fin::Variant v, const std::string& id) {
    const std::string want = v == fin::Variant::Track ? "role_" + id : id;
    for (const m::SeedProfile& e : m::seed_entries(v))
        if (e.role && e.profile.id == want) return true;
    return false;
}

bool load(json::Value& root) {
    std::ifstream f(std::string(FINISHER_DATA_DIR) + "/roles_default.json", std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    json::Error error;
    return json::parse(s.str(), root, error);
}

// The (role, words) pairs of a rule list.
bool read_rules(const json::Value& root, const char* key, std::vector<std::pair<std::string, std::vector<std::string>>>& out) {
    const json::Value* list = root.find(key);
    if (list == nullptr || !list->is_array()) return false;
    for (const json::Value& r : list->items()) {
        const json::Value* role = r.find("role");
        const json::Value* words = r.find("words");
        if (role == nullptr || !role->is_string() || words == nullptr || !words->is_array() || words->items().empty())
            return false;
        std::vector<std::string> w;
        for (const json::Value& x : words->items()) {
            if (!x.is_string()) return false;
            w.push_back(x.text());
        }
        out.emplace_back(role->text(), std::move(w));
    }
    return true;
}

int test_every_role_exists() {
    json::Value root;
    CHECK(load(root));
    std::vector<std::pair<std::string, std::vector<std::string>>> rules, buses;
    CHECK(read_rules(root, "rules", rules) && read_rules(root, "bus_roles", buses));
    std::set<std::string> reached;
    for (const auto& r : rules) {
        if (!has_role(fin::Variant::Track, r.first)) std::fprintf(stderr, "no profile for role %s\n", r.first.c_str());
        CHECK(has_role(fin::Variant::Track, r.first));
        reached.insert(r.first);
    }
    for (const auto& r : buses) {
        if (!has_role(fin::Variant::Track, r.first)) std::fprintf(stderr, "no profile for role %s\n", r.first.c_str());
        CHECK(has_role(fin::Variant::Track, r.first));
        reached.insert(r.first);
    }
    const json::Value* alias = root.find("aliases");
    CHECK(alias != nullptr && alias->is_object());
    for (const auto& kv : alias->members()) {
        CHECK(kv.second.is_string() && has_role(fin::Variant::Track, kv.second.text()));
        // An alias is a name for a role, never a role of its own.
        CHECK(!has_role(fin::Variant::Track, kv.first));
    }
    // Muted tracks are skipped, not mapped.
    const json::Value* skip = root.find("skip");
    CHECK(skip != nullptr && skip->find("muted") != nullptr && skip->find("muted")->is_bool());
    // Skip patterns name words, never a role; the treated snare reaches snare.
    const json::Value* pats = skip->find("patterns");
    CHECK(pats != nullptr && pats->is_array() && !pats->items().empty());
    for (const json::Value& pat : pats->items()) CHECK(pat.find("all_words") != nullptr && pat.find("role") == nullptr);
    bool treated = false;
    for (const auto& r : rules)
        if (r.first == "snare")
            for (const std::string& w : r.second) treated = treated || w == "tratada" || w == "treated";
    CHECK(treated);
    const json::Value* master = root.find("master");
    CHECK(master != nullptr && master->find("profile") != nullptr);
    CHECK(has_role(fin::Variant::Master, master->find("profile")->text()));
    // Every Track role profile can be reached.
    for (const m::SeedProfile& e : m::seed_entries(fin::Variant::Track)) {
        if (!e.role) continue;
        const std::string id = e.profile.id.substr(5);
        if (reached.count(id) == 0) std::fprintf(stderr, "role %s has no rule\n", id.c_str());
        CHECK(reached.count(id) == 1);
    }
    return 0;
}

int test_words_are_generic_and_unique() {
    json::Value root;
    CHECK(load(root));
    std::vector<std::pair<std::string, std::vector<std::string>>> all;
    CHECK(read_rules(root, "rules", all) && read_rules(root, "bus_roles", all));
    std::map<std::string, std::string> owner;
    for (const auto& r : all)
        for (const std::string& w : r.second) {
            for (char c : w) CHECK(std::islower(static_cast<unsigned char>(c)) != 0 || c == ' ');
            CHECK(w.size() >= 3);
            if (owner.count(w) != 0) std::fprintf(stderr, "word \"%s\" names %s and %s\n", w.c_str(), owner[w].c_str(), r.first.c_str());
            CHECK(owner.count(w) == 0);
            owner[w] = r.first;
        }
    return 0;
}

}  // namespace

int main() {
    const int failed = test_every_role_exists() + test_words_are_generic_and_unique();
    if (failed == 0) std::printf("test_native_finisher_role_map: pass\n");
    return failed == 0 ? 0 : 1;
}
