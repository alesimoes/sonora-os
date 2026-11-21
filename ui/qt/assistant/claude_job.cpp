// SPDX-License-Identifier: GPL-3.0-or-later
#include "claude_job.h"

#include <algorithm>
#include <utility>

#include "assistant_core.h"
#include "sonora/assistant/feature_bundle_json.h"
#include "sonora/assistant/key_store.h"
#include "sonora/assistant/request.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"

namespace sonora::ui {
namespace {

// The engine answers the native plan; here there is nothing to fall back to.
class NoNativePlanner final : public model::PlanSource {
public:
    bool propose(const model::Snapshot&, model::Plan&, std::string& error) override {
        error = "native steps come from the engine";
        return false;
    }
};

// Builds the real transport on the first request, so a switch that stays off
// never constructs one, and reads a timeout as the API failing to answer
// (mix-assistant-window.md section 14), which the core would read as offline.
class LazyTransport final : public assistant::HttpTransport {
public:
    explicit LazyTransport(const TransportFactory& factory) : factory_(factory) {}

    assistant::TransportStatus post(const assistant::Request& request, const std::string& key,
                                    assistant::Response& out) override {
        if (!inner_ && factory_) inner_ = factory_();
        if (!inner_) {
            // TODO(claude.assistant): a build without TLS has no transport to
            // construct; ADR-0307 §6 wants its own reason ("this build has no
            // TLS"), which needs a value in assistant::Unavailable. Until it
            // exists this is the generic API error line, never a silent skip.
            out = assistant::Response{};
            return assistant::TransportStatus::Failed;
        }
        const assistant::TransportStatus s = inner_->post(request, key, out);
        if (s != assistant::TransportStatus::Timeout) return s;
        out = assistant::Response{};
        return assistant::TransportStatus::Failed;
    }

private:
    const TransportFactory& factory_;
    std::unique_ptr<assistant::HttpTransport> inner_;
};

bool encode_steps(const model::Plan& plan, ClaudeAnswer& out) {
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        const model::PlanStep& s = plan.steps[i];
        std::string bytes;
        std::string error;
        if (!model::encode_operation(model::to_operation(s.op), bytes, error)) {
            out.detail = "step " + std::to_string(i + 1) + ": " + error;
            return false;
        }
        api::MixPlanStep step;
        step.id = "claude." + std::to_string(i + 1);
        step.title = s.title;
        step.reason = s.reason;
        step.members.push_back(std::move(bytes));
        out.steps.push_back(std::move(step));
    }
    return true;
}

ClaudeAnswer refused(assistant::Unavailable why, std::string detail = {}) {
    ClaudeAnswer a;
    a.why = why;
    a.detail = std::move(detail);
    return a;
}

}  // namespace

std::string clamp_intent(const std::string& intent) {
    std::size_t chars = 0;
    for (std::size_t i = 0; i < intent.size(); ++i) {
        // A byte that is not a continuation byte starts a character.
        if ((static_cast<unsigned char>(intent[i]) & 0xC0) == 0x80) continue;
        if (chars == kMaxIntentChars) return intent.substr(0, i);
        ++chars;
    }
    return intent;
}

ClaudeAnswer run_claude_job(const ClaudeJob& job) {
    // The two reasons that need no bundle: checked first so a switch that is
    // off, or a missing key, never depends on the features being readable.
    if (!job.settings.enabled) return refused(assistant::Unavailable::SwitchedOff);
    if (job.key.empty()) return refused(assistant::Unavailable::NoKey);

    assistant::FeatureBundle bundle;
    std::string error;
    if (!assistant::decode_bundle_json(job.features_json, bundle, error))
        return refused(assistant::Unavailable::ApiError, "session features: " + error);
    bundle.intent = clamp_intent(job.intent);

    assistant::MemoryKeyStore keys;
    keys.save(job.key, error);
    LazyTransport transport(job.transport);
    NoNativePlanner native;
    assistant::AssistantCore core(job.settings, keys, transport, native);
    const assistant::Suggestion s = core.suggest(bundle, job.at);
    if (s.source != assistant::Source::Claude) return refused(s.why, s.detail);

    ClaudeAnswer out;
    out.base_revision = s.plan.base_revision;
    if (!encode_steps(s.plan, out)) return refused(assistant::Unavailable::BadReply, out.detail);
    return out;
}

PreviewStatus preview_request(const std::string& features_json, const std::string& intent,
                              std::size_t max_bytes, std::string& body, std::string& error) {
    assistant::FeatureBundle bundle;
    if (!assistant::decode_bundle_json(features_json, bundle, error))
        return PreviewStatus::Unreadable;
    bundle.intent = clamp_intent(intent);
    assistant::Request request;
    if (assistant::build_request(bundle, max_bytes, request, error)) {
        body = std::move(request.body);
        return PreviewStatus::Ok;
    }
    // build_request fails for a size or for a name it cannot write; without
    // the cap it tells the two apart.
    std::string other;
    assistant::Request unbounded;
    return assistant::build_request(bundle, static_cast<std::size_t>(-1), unbounded, other)
               ? PreviewStatus::TooLarge
               : PreviewStatus::Unreadable;
}

std::string pretty_json(const std::string& text) {
    std::string out;
    out.reserve(text.size() * 2);
    int depth = 0;
    bool in_string = false;
    bool escaped = false;
    const auto newline = [&] {
        out += '\n';
        out.append(static_cast<std::size_t>(depth) * 2, ' ');
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (in_string) {
            out += c;
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
            continue;
        }
        switch (c) {
        case '"': in_string = true; out += c; break;
        case '{':
        case '[': {
            out += c;
            // An empty object or array stays on one line.
            const char close = c == '{' ? '}' : ']';
            if (i + 1 < text.size() && text[i + 1] == close) break;
            ++depth;
            newline();
            break;
        }
        case '}':
        case ']':
            if (i > 0 && (text[i - 1] == '{' || text[i - 1] == '[')) { out += c; break; }
            depth = std::max(0, depth - 1);
            newline();
            out += c;
            break;
        case ',': out += c; newline(); break;
        case ':': out += ": "; break;
        case ' ':
        case '\t':
        case '\n':
        case '\r': break;   // outside a string it is only layout
        default: out += c; break;
        }
    }
    return out;
}

}  // namespace sonora::ui
