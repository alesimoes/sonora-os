// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes of common/update's interfaces (ADR-0344), for slice D's and the
// interface's tests: no network, no clock, no installer. Each records what
// it was asked, so a test can hold the privacy rule (exactly the requests
// expected, none while Off) and the gate (nothing applied while busy).
#pragma once

#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "sonora/update/apply.h"
#include "sonora/update/fetch.h"
#include "sonora/update/settings.h"
#include "sonora/update/verify.h"

namespace sonora::update::testing {

// Answers each URL with what was scripted for it, at once and on the
// caller's thread; an unscripted URL is a NetworkError.
class FakeManifestSource final : public ManifestSource {
public:
    void script(const std::string& url, FetchResult result) { answers_[url] = std::move(result); }
    void get(const FetchRequest& request, std::function<void(FetchResult)> done) override {
        requests_.push_back(request);
        const auto it = answers_.find(request.url);
        FetchResult r;
        if (it == answers_.end()) {
            r.reason = "no answer scripted for " + request.url;
        } else {
            r = it->second;
        }
        if (r.status == FetchStatus::Ok && r.bytes.size() > request.max_bytes) {
            r = FetchResult{FetchStatus::TooLarge, {}, "over the size cap"};
        }
        done(std::move(r));
    }
    void cancel() override { ++cancels_; }
    const std::vector<FetchRequest>& requests() const { return requests_; }
    uint32_t cancels() const { return cancels_; }

private:
    std::map<std::string, FetchResult> answers_;
    std::vector<FetchRequest> requests_;
    uint32_t cancels_ = 0;
};

// Writes the bytes scripted for a URL to the caller's path, at once and on
// the caller's thread, with one progress call; honours max_bytes like a
// real fetcher. An unscripted URL is a NetworkError and writes nothing.
class FakePackageFetcher final : public PackageFetcher {
public:
    void script(const std::string& url, std::string bytes) { bodies_[url] = std::move(bytes); }
    void fetch(const FetchRequest& request, const std::string& path,
               std::function<void(uint64_t, uint64_t)> progress,
               std::function<void(FetchResult)> done) override {
        requests_.push_back(request);
        const auto it = bodies_.find(request.url);
        if (it == bodies_.end()) {
            done(FetchResult{FetchStatus::NetworkError, {}, "no answer scripted"});
            return;
        }
        if (it->second.size() > request.max_bytes) {
            done(FetchResult{FetchStatus::TooLarge, {}, "over the size cap"});
            return;
        }
        std::ofstream(path, std::ios::binary) << it->second;
        if (progress) progress(it->second.size(), it->second.size());
        done(FetchResult{FetchStatus::Ok, {}, {}});
    }
    void cancel() override { ++cancels_; }
    const std::vector<FetchRequest>& requests() const { return requests_; }

private:
    std::map<std::string, std::string> bodies_;
    std::vector<FetchRequest> requests_;
    uint32_t cancels_ = 0;
};

// Accepts exactly the (message, signature) pairs it was told are signed.
class FakeSignatureVerifier final : public SignatureVerifier {
public:
    void sign(std::string message, std::string signature) {
        signed_.emplace_back(std::move(message), std::move(signature));
    }
    bool verify(std::string_view message, std::string_view signature) const override {
        ++calls_;
        for (const auto& s : signed_) {
            if (s.first == message && s.second == signature) return true;
        }
        return false;
    }
    uint32_t calls() const { return calls_; }

private:
    std::vector<std::pair<std::string, std::string>> signed_;
    mutable uint32_t calls_ = 0;
};

class FakeActivityGate final : public ActivityGate {
public:
    Activity now = Activity::Unknown;   // closed until a test says otherwise
    Activity activity() const override { return now; }
};

// Records each apply; refuses whenever the gate is not idle, as a real
// applier must, and otherwise answers `result`.
class FakeUpdateApplier final : public UpdateApplier {
public:
    explicit FakeUpdateApplier(const ActivityGate& gate) : gate_(gate) {}
    ApplyResult result{ApplyStatus::Started, {}};
    ApplyResult apply(const std::string& package, const std::string& manifest,
                      const std::string& signature) override {
        (void)manifest;
        (void)signature;
        if (!may_install(gate_.activity())) {
            refused_.push_back(package);
            return {ApplyStatus::Refused, "Sonora is busy; stop and save first"};
        }
        applied_.push_back(package);
        return result;
    }
    const std::vector<std::string>& applied() const { return applied_; }
    const std::vector<std::string>& refused() const { return refused_; }

private:
    const ActivityGate& gate_;
    std::vector<std::string> applied_;
    std::vector<std::string> refused_;
};

class FakeUpdateSettings final : public UpdateSettings {
public:
    UpdateLevel level_value = UpdateLevel::Off;
    bool asked_value = false;
    std::string base = {};
    uint64_t last = 0;
    UpdateLevel level() const override { return asked_value ? level_value : UpdateLevel::Off; }
    void set_level(UpdateLevel l) override {
        level_value = l;
        asked_value = true;
    }
    bool asked() const override { return asked_value; }
    std::string base_url() const override { return base; }
    uint64_t last_check() const override { return last; }
    void set_last_check(uint64_t unix_s) override { last = unix_s; }
};

class FakeClock final : public Clock {
public:
    uint64_t now = 0;
    uint64_t unix_seconds() const override { return now; }
};

}  // namespace sonora::update::testing
