// SPDX-License-Identifier: GPL-3.0-or-later
//
// plugin.file.set and plugin.file.get (ADR-0345, api/plugin_files.h) on the
// control thread, apart from engine_control_server.cpp, which is long
// enough. A set is answered in three steps: the insert's host loads the
// file (SetFile, contracts/plugin set_file.h), the insert's state is saved
// as a FlushPluginState saves it, which copies the file into the session's
// Plugin Files by hash (ADR-0029 §6), and the document names that state.
// Nothing here is on the audio thread.
#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "sonora/api/plugin_files.h"
#include "sonora/engine_control_server.h"
#include "sonora/model/insert_strips.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_scanner.h"

namespace sonora {

namespace {

bool parse_insert_id(const std::string& text, model::Id& out) {
    if (text.empty() || text.size() > 20) return false;
    uint64_t v = 0;
    for (const char c : text) {
        if (c < '0' || c > '9' || v > (UINT64_MAX - 9) / 10) return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    out = v;
    return v != 0;
}

// The one file a saved state names that `slot` takes, relative to the session
// folder. The state does not say which slot a file was in, so a file two
// slots could hold, or a slot with two candidates, gives none.
const model::PluginFileRef* saved_file(const model::StateRef& state, const std::vector<api::PluginFileSlotInfo>& slots,
                                       const api::PluginFileSlotInfo& slot) {
    const model::PluginFileRef* found = nullptr;
    for (const model::PluginFileRef& f : state.files) {
        if (!api::file_fits_slot(slot, f.path)) continue;
        const auto takers = std::count_if(slots.begin(), slots.end(), [&](const api::PluginFileSlotInfo& s) {
            return api::file_fits_slot(s, f.path);
        });
        if (takers != 1 || found != nullptr) return nullptr;
        found = &f;
    }
    return found;
}

}  // namespace

void EngineControlServer::install_plugin_file_commands() {
    if (opts_.plugin_host.empty()) return;
    // In the registry only so Hello lists them; take_plugin_files() answers.
    for (const char* id : {api::kCommandPluginFileSet, api::kCommandPluginFileGet}) {
        registry_.install(id, ExplainingHandler([](const CommandContext&, std::string& why) {
                              why = "plug-in files are answered before the registry";
                              return false;
                          }));
    }
}

bool EngineControlServer::plugin_insert_info(model::Id insert, api::InsertInfo& out, std::string& why) const {
    const model::EditState& edit = *document_->current().edit;
    model::StripInsertAt at;
    if (!model::find_strip_insert(edit, insert, at)) {
        why = "insert " + std::to_string(insert) + " is not on any track, aux bus or the Master";
        return false;
    }
    const auto& held = model::strip_inserts(edit, at)[at.index];
    const model::PluginRef& plugin = held.plugin;
    const std::vector<api::PluginFileSlotInfo>* slots =
        scanner_ ? scanner_->catalog()->find_file_slots(static_cast<api::PluginFormat>(plugin.format), plugin.id)
                 : nullptr;
    if (slots == nullptr || slots->empty()) {
        why = plugin.name + " has no file slots";
        return false;
    }
    const model::InsertMix* mix = document_->current().mix.find_insert(insert);
    out.insert = insert;
    out.files = *slots;
    for (api::PluginFileSlotInfo& s : out.files) {
        const auto it = file_paths_.find({insert, s.id});
        if (it != file_paths_.end()) {
            s.path = it->second;
        } else if (mix != nullptr && mix->state) {
            // Nothing chosen since the session opened: what its state restored.
            const model::PluginFileRef* f = saved_file(*mix->state, *slots, s);
            if (f != nullptr) s.path = (std::filesystem::absolute(*session_.folder()) / f->path).string();
        }
    }
    return true;
}

bool EngineControlServer::take_plugin_files(ClientId from, const api::CommandRequest& r) {
    const bool set = r.command == api::kCommandPluginFileSet;
    if (!set && r.command != api::kCommandPluginFileGet) return false;
    if (!registry_.implemented(r.command)) return false;
    api::InsertInfo info;
    std::string why;
    if (!set) {
        model::Id insert = 0;
        if (!parse_insert_id(r.argument, insert)) {
            reply(from, r.seq, DispatchResult::Failed, "\"" + r.argument.substr(0, 64) + "\" is not an insert id");
            return true;
        }
        const bool ok = plugin_insert_info(insert, info, why);
        reply(from, r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? api::encode_insert_info(info) : why);
        return true;
    }
    api::PluginFileSet m;
    if (!api::decode_plugin_file_set(r.argument, m, why) || !plugin_insert_info(m.insert, info, why)) {
        reply(from, r.seq, DispatchResult::Failed, why);
        return true;
    }
    const api::PluginFileSlotInfo* slot = nullptr;
    for (const api::PluginFileSlotInfo& s : info.files)
        if (s.id == m.slot) slot = &s;
    if (slot == nullptr) {
        why = "the plug-in has no file slot \"" + m.slot + "\"";
    } else if (!m.path.empty() && !api::is_absolute_file_path(m.path)) {
        why = "the file must be named by an absolute path";
    } else if (!m.path.empty() && !api::file_fits_slot(*slot, m.path)) {
        why = slot->name + " takes only files of these kinds: " + [&] {
            std::string list;
            for (const std::string& e : slot->extensions) list += (list.empty() ? "." : ", .") + e;
            return list;
        }();
    } else if (takes_in_flight()) {
        // The copy into the session would wait for after the take (ADR-0029
        // §6: no bulk I/O beside the disk thread), and the set with it.
        why = "a plug-in's file is chosen while stopped; stop the take first";
    } else if (!hosting_) {
        why = "plug-in hosting is not running";
    }
    uint32_t request = 0;
    if (why.empty()) request = hosting_->set_file(m.insert, m.slot, m.path, why);
    if (request == 0) {
        reply(from, r.seq, DispatchResult::Failed, why);
        return true;
    }
    PendingFileSet p;
    p.to = from;
    p.seq = r.seq;
    p.generation = session_generation_;
    p.insert = m.insert;
    p.slot = std::move(m.slot);
    p.path = std::move(m.path);
    file_sets_[request] = std::move(p);
    return true;
}

void EngineControlServer::follow_file_sets() {
    if (!hosting_) return;
    for (PluginHosting::FileSetDone& done : hosting_->take_file_sets()) {
        const auto it = file_sets_.find(done.request);
        if (it == file_sets_.end()) continue;
        PendingFileSet p = std::move(it->second);
        file_sets_.erase(it);
        if (p.generation != session_generation_) {
            reply(p.to, p.seq, DispatchResult::Failed, "a session was opened while the plug-in loaded the file");
            continue;
        }
        if (!done.ok) {
            // The plug-in keeps what it had (set_file.h); its own words.
            reply(p.to, p.seq, DispatchResult::Failed, done.text);
            continue;
        }
        file_paths_[{p.insert, p.slot}] = p.path;
        // The FlushPluginState path for this insert alone; finish_flush()
        // answers with its insert.info once the state is named.
        PendingFlush f;
        f.to = p.to;
        f.seq = p.seq;
        f.generation = session_generation_;
        f.file_insert = p.insert;
        f.reading = hosting_->request_states(p.insert, document_->current(), takes_in_flight());
        flushes_[next_flush_++] = std::move(f);
    }
}

}  // namespace sonora
