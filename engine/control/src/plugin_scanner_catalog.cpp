// SPDX-License-Identifier: GPL-3.0-or-later
// The scan worker: the catalog it publishes (record -> wire entry, the
// published snapshot, results stored) (plugin_scanner.h).
#include "plugin_scanner_worker.h"

namespace sonora {

uint16_t catalog_channels(uint32_t in, uint32_t out) {
    if (in == out && (in == 1 || in == 2)) return 2;
    if (in == out && in > 0) return uint16_t(std::min<uint32_t>(in, 64));
    return uint16_t(std::max<uint32_t>(1, std::min<uint32_t>(std::max(in, out), 64)));
}

namespace {

// A Sonora native bundle carries descriptor.json (plugins/native/format): at
// the top of an LV2 bundle, in Contents/Resources of a VST3 one.
std::string bundle_descriptor(const std::string& bundle, bool vst3) {
    namespace fs = std::filesystem;
    const fs::path base(bundle);
    return read_file((vst3 ? base / "Contents" / "Resources" / "descriptor.json" : base / "descriptor.json").string());
}

}  // namespace

api::PluginInfo catalog_entry(const pr::Record& r, std::vector<api::PluginFileSlotInfo>* files) {
    api::PluginInfo p;
    const bool vst3 = r.format == "vst3";
    p.format = vst3 ? api::PluginFormat::Vst3 : api::PluginFormat::Lv2;
    p.id = vst3 && r.uri.rfind("vst3:", 0) == 0 ? r.uri.substr(5) : r.uri;
    p.name = r.name.empty() ? p.id : r.name;
    p.vendor = r.vendor;
    p.version = r.version;
    p.categories = r.categories;
    if (p.categories.size() > api::wire::kMaxPluginCategories) p.categories.resize(api::wire::kMaxPluginCategories);
    p.inputs = r.audio_in;
    p.outputs = r.audio_out;
    p.key_inputs = r.sidechain_in;
    p.usable = r.ok();
    p.refusal = r.ok() ? std::string() : r.reason;
    p.has_editor = r.has_editor;
    p.bridge = vst3 && r.bridge == "yabridge" ? api::PluginBridge::Yabridge : api::PluginBridge::None;
    for (const pr::Param& q : r.params) {
        if (p.params.size() >= api::wire::kMaxPluginParams) break;
        // A key past the catalog's cap could not be named by a client.
        if (q.key.size() > api::wire::kMaxParamKeyBytes) continue;
        api::PluginParam a;
        a.index = uint32_t(p.params.size());
        a.key = q.key;
        a.name = q.name;
        a.min = q.min;
        a.max = q.max;
        a.default_value = q.default_value;
        a.flags = q.flags;
        a.unit = q.unit;
        a.steps = q.steps;
        if (q.labels.size() <= api::wire::kMaxParamLabels) a.labels = q.labels;
        p.params.push_back(std::move(a));
    }
    // What a Sonora native plugin says about its editor (ADR-0057). A bundle
    // with no descriptor, or one this engine cannot take whole, is shown as
    // any plugin is: the hints are all optional.
    if (r.ok() && !r.bundle.empty()) {
        const std::string descriptor = bundle_descriptor(r.bundle, vst3);
        if (!descriptor.empty()) apply_descriptor_hints(p, descriptor, files);
    }
    return p;
}

// ---- what the control thread sees

const pr::Record* PluginScanner::Worker::known(const Key& k) const {
    if (auto it = run_only.find(k); it != run_only.end()) return &it->second;
    for (const auto& [path, b] : cache.bundles)
        for (const pr::Record& r : b.plugins)
            if (same_key(r, k)) return &r;
    return nullptr;
}

void PluginScanner::Worker::rebuild_api() {
    // One entry per plugin: the record at its catalog channel count,
    // else the widest one known.
    std::map<std::pair<std::string, std::string>, const pr::Record*> pick;
    for (const auto& [path, b] : cache.bundles) {
        for (const pr::Record& r : b.plugins) {
            if (r.outcome == pr::Outcome::NotInstalled) continue;
            const pr::Record*& p = pick[{r.format, r.uri}];
            const uint16_t want = catalog_channels(r.audio_in, r.audio_out);
            if (!p || (r.channels == want && p->channels != want) ||
                (p->channels != want && r.channels > p->channels))
                p = &r;
        }
    }
    // Blocked and known to no bundle: listed so plugin.unblock reaches it.
    std::deque<pr::Record> orphans;
    for (const auto& [id, name] : block_list.plugins) {
        const std::string fmt = format_of(id);
        if (pick.count({fmt, id})) continue;
        pr::Record o;
        o.uri = id;
        o.format = fmt;
        o.name = name;
        o.outcome = pr::Outcome::Blocked;
        pick[{fmt, id}] = &orphans.emplace_back(std::move(o));
    }
    api::PluginCatalog c;
    std::map<std::pair<uint32_t, std::string>, std::vector<api::PluginFileSlotInfo>> slots;
    for (const auto& [k, r] : pick) {
        if (c.plugins.size() >= api::wire::kMaxCatalogPlugins) break;
        std::vector<api::PluginFileSlotInfo> files;
        c.plugins.push_back(catalog_entry(shown(*r), &files));
        const api::PluginInfo& e = c.plugins.back();
        if (!files.empty()) slots[{static_cast<uint32_t>(e.format), e.id}] = std::move(files);
    }
    // Not on the wire, so outside the generation test below: a descriptor
    // whose slots changed alone still reaches plugin.file.get.
    if (slots != file_slots) {
        file_slots = std::move(slots);
        publish_wanted = true;
    }
    std::sort(c.plugins.begin(), c.plugins.end(), [](const api::PluginInfo& a, const api::PluginInfo& b) {
        return std::tie(a.name, a.id) < std::tie(b.name, b.id);
    });
    std::string bytes, e;
    c.generation = 0;
    if (!api::wire::encode(c, bytes, e)) {
        notice("the plug-in catalog cannot be sent: " + e);
        c.plugins.clear();
        api::wire::encode(c, bytes, e);
    }
    if (generation == 0 || bytes != api_bytes) {
        ++generation;
        api_bytes = std::move(bytes);
        api = std::move(c);
        api.generation = generation;
        std::string wire;
        api::wire::encode(api, wire, e);
        // Split once here; every client is then handed these frames.
        std::vector<std::string> split;
        auto frames = std::make_shared<Catalog::Frames>();
        if (api::wire::split_frames(wire, split, e)) {
            frames->reserve(split.size());
            for (std::string& f : split) frames->push_back(std::make_shared<const std::string>(std::move(f)));
        }
        api_frames = std::move(frames);
        api_index.clear();
        for (std::size_t i = 0; i < api.plugins.size(); ++i)
            api_index[{static_cast<uint32_t>(api.plugins[i].format), api.plugins[i].id}] = i;
    }
    publish_wanted = true;
    urgent = true;
}

void PluginScanner::Worker::publish() {
    auto c = std::make_shared<Catalog>();
    c->serial = ++serial;
    c->generation = generation;
    c->ready = ready;
    c->scanned = scanned_once;
    c->disabled = disabled;
    c->api = api;
    c->api_frames = api_frames;
    c->api_index = api_index;
    c->file_slots = file_slots;
    for (const auto& [path, b] : cache.bundles)
        for (const pr::Record& r : b.plugins) c->probes[{r.uri, uint16_t(r.channels)}] = shown(r);
    for (const auto& [k, r] : run_only) c->probes[k] = shown(r);
    for (const auto& [id, name] : block_list.plugins) c->blocked.insert(id);
    std::shared_ptr<const Catalog> untaken;
    {
        std::lock_guard<std::mutex> l(s.exchange_mu_);
        untaken = std::move(s.out_catalog_);
        s.out_catalog_ = std::move(c);
    }
    // A publish the control thread never took is freed here, outside
    // the lock.
    untaken.reset();
    publish_wanted = false;
    urgent = false;
    published_ms = steady_ms();
}

// ---- results

void PluginScanner::Worker::store(const Key& k, pr::Record r, const std::string& bundle_hint) {
    // Run-only: a plugin not installed has no bundle to be cached under
    // (a rescan forgets it), nor has a blocked one whose bundle no
    // enumeration named.
    // A chain waits on this answer, and what it reads beyond the record
    // (the file slots plugin.file.get serves) comes only from
    // rebuild_api(): left to the scan's end, a loaded insert waited on
    // the probe of every installed plugin.
    const bool asked = chain_asked.erase(k) > 0;
    if (asked) urgent = true;
    std::string bundle = r.bundle.empty() ? bundle_hint : r.bundle;
    // A record the engine wrote (Blocked) says no more than the key: a
    // Windows plug-in that hung is still shown as one.
    if (r.bridge.empty() && r.format == "vst3" && is_bridged(bundle)) r.bridge = "yabridge";
    if (r.outcome == pr::Outcome::NotInstalled || bundle.empty()) {
        run_only[k] = std::move(r);
        publish_wanted = true;
        if (asked) rebuild_api();
        return;
    }
    run_only.erase(k);
    CachedBundle& b = cache.bundles[bundle];
    if (b.format.empty()) {
        // Found by a chain-start probe before any walk reached it. Only
        // the walk records a fingerprint, after enumerating the bundle:
        // one recorded here would let the walk skip the bundle's other
        // plugins for good (code-reviewer A on #95).
        b.format = r.format;
        b.fingerprint = BundleFingerprint{};
        b.fingerprint.complete = false;
    }
    b.plugins.erase(std::remove_if(b.plugins.begin(), b.plugins.end(),
                                   [&](const pr::Record& x) { return same_key(x, k); }),
                    b.plugins.end());
    b.plugins.push_back(std::move(r));
    dirty = true;
    publish_wanted = true;
    if (asked) rebuild_api();
}

}  // namespace sonora
