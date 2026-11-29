// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: plug-in editors (ADR-0088).
#include "sonora/plugin_hosting.h"
#include "plugin_hosting_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <thread>
#include <tuple>

#include "sonora/api/state_block.h"
#include "sonora/json/json.h"
#include "sonora/model/insert_strips.h"
#include "sonora/plan_builder.h"
#include "sonora/plugin_editor_link.h"
#include "sonora/platform/process.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin/probe_record.h"
#include "sonora/plugin_chain_runner.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_client/plugin_client.h"
#include "sonora/plugin_scanner.h"
#include "sonora/session.h"
#include "sonora/sha256.h"

namespace sonora {

namespace {

// A host that cannot take it is going, and its windows go with it.
void send_close_editor(plugin_client::HostProcess& host, uint32_t instance) {
    pc::CloseEditor m;
    m.instance = instance;
    std::string frame, e;
    pc::encode(m, frame);
    host.send(frame, e);
}

}  // namespace

// ---- plug-in editors (ADR-0088)

uint32_t PluginHosting::open_editor(model::Id insert, model::Id& track, std::string& why) {
    for (auto& [id, cp] : chains_) {
        Chain& c = *cp;
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
            if (c.running_spec[i].insert != insert) continue;
            if (!c.running || !c.running->host() || c.running->down()) break;
            if (c.running->restarting()) {
                why = "its plug-in host is restarting; open the editor once it runs again";
                return 0;
            }
            pc::OpenEditor m;
            m.request = next_editor_request_;
            next_editor_request_ = next_editor_request_ == std::numeric_limits<uint32_t>::max()
                                       ? kEditorRequestBase
                                       : next_editor_request_ + 1;
            m.instance = i;
            std::string frame, e;
            pc::encode(m, frame);
            if (!c.running->host()->send(frame, e)) {
                why = "its plug-in host would not take the request: " + e;
                return 0;
            }
            track = id;
            return m.request;
        }
    }
    why = "the plug-in is not running: the insert is inactive, its plug-in is missing or down, or its chain "
          "is still starting";
    return 0;
}

plugin_client::HostProcess* PluginHosting::running_host(model::Id insert, model::Id& track, uint32_t& instance,
                                                        std::string& why) {
    for (auto& [id, cp] : chains_) {
        Chain& c = *cp;
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
            if (c.running_spec[i].insert != insert) continue;
            if (!c.running || !c.running->host() || c.running->down()) break;
            if (c.running->restarting()) {
                why = "its plug-in host is restarting; try again once it runs";
                return nullptr;
            }
            track = id;
            instance = i;
            return c.running->host();
        }
    }
    why = "the plug-in is not running: the insert is inactive, its plug-in is missing or down, or its chain "
          "is still starting";
    return nullptr;
}

void PluginHosting::close_editor(model::Id insert) {
    for (auto& [id, cp] : chains_) {
        Chain& c = *cp;
        if (!c.running || !c.running->host()) continue;
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
            if (c.running_spec[i].insert != insert) continue;
            send_close_editor(*c.running->host(), i);
            return;
        }
    }
}

void PluginHosting::editors_gone(Chain& c, const std::string& why, bool close_windows) {
    if (!editor_link_) return;
    if (close_windows && c.running && c.running->host())
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) send_close_editor(*c.running->host(), i);
    editor_link_->editor_host_gone(c.track, why);
}

}  // namespace sonora
