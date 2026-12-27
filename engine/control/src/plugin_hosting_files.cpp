// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in's file slots through its host (ADR-0345; contracts/plugin
// set_file.h, wire 7): SetFile out, FileSet back. Control thread; the host
// loads the file on its own main thread, never beside the audio. What is
// loaded reaches the session by the state save the caller runs next
// (request_states), which copies and hashes it (ADR-0029 §6).
#include <string>
#include <utility>
#include <vector>

#include "sonora/platform/process.h"
#include "sonora/plugin/set_file.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_hosting.h"

namespace sonora {

namespace pc = plugin::control;

uint32_t PluginHosting::set_file(model::Id insert, const std::string& slot, const std::string& path,
                                 std::string& why) {
    for (const auto& [request, p] : file_sets_) {
        if (p.insert == insert) {
            why = "the plug-in is still loading the last file chosen; try again once it answers";
            return 0;
        }
    }
    model::Id track = 0;
    uint32_t instance = 0;
    plugin_client::HostProcess* host = running_host(insert, track, instance, why);
    if (host == nullptr) return 0;
    pc::SetFile m;
    m.request = next_file_request_;
    next_file_request_ = next_file_request_ == kEditorRequestBase - 1 ? kFileRequestBase : next_file_request_ + 1;
    m.instance = instance;
    m.slot = slot;
    m.path = path;
    std::string frame, e;
    pc::encode(m, frame);
    if (!host->send(frame, e)) {
        why = "its plug-in host would not take the request: " + e;
        return 0;
    }
    file_sets_[m.request] = PendingFileSet{insert, track};
    // A state read before the file was loaded would lose it.
    if (const auto c = chains_.find(track); c != chains_.end()) defer_reconfigure(*c->second);
    return m.request;
}

std::vector<PluginHosting::FileSetDone> PluginHosting::take_file_sets() {
    std::vector<FileSetDone> out;
    out.swap(file_sets_done_);
    return out;
}

void PluginHosting::take_file_set(model::Id track, const std::string& bytes) {
    pc::FileSet m;
    std::string e;
    if (!pc::decode(bytes, m, e)) return;
    // The supervisor accepted it as the answer to a SetFile this host has
    // outstanding; ids are unique across hosts.
    const auto it = file_sets_.find(m.request);
    if (it == file_sets_.end() || it->second.track != track) return;
    FileSetDone d;
    d.request = m.request;
    d.insert = it->second.insert;
    d.ok = m.ok;
    d.text = std::move(m.text);
    file_sets_.erase(it);
    file_sets_done_.push_back(std::move(d));
}

void PluginHosting::fail_file_sets(model::Id track, const std::string& why) {
    for (auto it = file_sets_.begin(); it != file_sets_.end();) {
        if (it->second.track != track) {
            ++it;
            continue;
        }
        file_sets_done_.push_back(FileSetDone{it->first, it->second.insert, false, why});
        it = file_sets_.erase(it);
    }
}

}  // namespace sonora
