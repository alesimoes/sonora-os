// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the plug-in scan reads from its own children's files, and what it
// forgets of a cache that recorded a read failure as a plug-in's fault.
// Free functions, so the scanner's worker stays one file of its own domain.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>

#include "sonora/plugin/probe_record.h"
#include "sonora/plugin_catalog_cache.h"

namespace sonora {

// Reads `path` whole into `out`, saying why it could not: an engine out of
// descriptors (EMFILE) cannot read a child's answer, and that is the
// engine's failure, never the plug-in's (owner, 2026-11-19). An empty file is
// a successful read of nothing.
bool read_file_checked(const std::string& path, std::string& out, std::string& error);

// True for a record a version of the scan cached for a probe whose answer
// the engine could not read, before that was told apart from a crash: the
// reason is exactly "its probe exited with code 0 without an answer". A
// probe that really ends has a code other than 0 or a signal, or a reason
// naming what it wrote; the host always prints a record before it exits 0.
bool is_unreadable_answer_record(const plugin::probe::Record& r);

// Drops every cached bundle holding such a record, so the next scan
// enumerates and probes it again (a bundle with its plug-in removed would
// never be enumerated again while its files are unchanged). Returns the
// number of records found. Other entries, crashed plug-ins included, stay.
std::size_t drop_unreadable_answers(PluginCatalogCache& cache);

// A cache written by a scan that could not see the LV2 core specification
// (an LV2_PATH without /usr/lib/lv2): lilv then knows no class but the root,
// so every LV2 plug-in was cached without categories, and unchanged bundles
// would keep them so for ever. When no usable LV2 record in the cache has a
// category, every bundle holding an uncategorised one is dropped so the scan
// probes it again. One categorised LV2 record proves the spec was seen, and
// nothing is dropped: a plug-in whose class is only lv2:Plugin is then real,
// not re-probed at every start. Returns the number of records found.
std::size_t drop_uncategorised_lv2(PluginCatalogCache& cache);

// The operator's retry of one plug-in at one channel count: forgets the
// record, in the cache and in `run_only`, unless it is the operator's own
// block (it is theirs to lift). True when anything was forgotten; `bundle`
// is then the cached bundle that held it ("" if none), so the new probe's
// answer goes back under it and a plug-in that fails again is not lost from
// its bundle's list.
bool forget_probe_record(PluginCatalogCache& cache,
                         std::map<std::pair<std::string, uint16_t>, plugin::probe::Record>& run_only,
                         const std::string& uri, uint16_t channels, std::string& bundle);

}  // namespace sonora
