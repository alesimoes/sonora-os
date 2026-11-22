// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the note of origin of an online reference lives: the owner's local
// library `references.json` (ADR-0350 section 3.4) and nowhere else. It never
// goes into the report, the agent payload, a preset or git. One interface so
// tests use a memory fake and no file.
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace sonora::ui {

struct OriginNote {
    std::string report_sha256;  // the report's name in the cache
    std::string url;            // normalised link
    std::string fetched_at;     // UTC, ISO 8601
    std::string tool;           // "yt-dlp <version>"
};

class ReferencesStore {
public:
    virtual ~ReferencesStore() = default;
    virtual bool put(const OriginNote& note, std::string& error) = 0;
    virtual bool remove(const std::string& report_sha256, std::string& error) = 0;
    virtual std::vector<OriginNote> list() const = 0;
};

class MemoryReferencesStore final : public ReferencesStore {
public:
    bool put(const OriginNote& note, std::string& error) override {
        if (fail_with.empty()) {
            remove(note.report_sha256, error);
            notes.push_back(note);
            return true;
        }
        error = fail_with;
        return false;
    }
    bool remove(const std::string& sha, std::string&) override {
        for (auto it = notes.begin(); it != notes.end(); ++it)
            if (it->report_sha256 == sha) {
                notes.erase(it);
                break;
            }
        return true;
    }
    std::vector<OriginNote> list() const override { return notes; }

    std::vector<OriginNote> notes;
    std::string fail_with;
};

// references.json on disk: {"format":"sonora.references/1","entries":[{"sha256",
// "origin":{"kind":"online","url","fetched_at","tool"}}]}. Written whole, to a
// temp file then renamed, so a crash leaves the old file.
std::unique_ptr<ReferencesStore> make_json_references_store(const std::string& path);

}  // namespace sonora::ui
