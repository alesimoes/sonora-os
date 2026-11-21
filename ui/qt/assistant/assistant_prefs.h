// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the operator chose for the Claude layer, kept apart from every session
// (Settings > Assistant). The switch is OFF on a fresh profile, after a reset
// and when the store cannot be read (ADR-0155 §1); the key is not here but in
// the KeyStore, so a settings file never holds a credential.
#pragma once

#include <cstddef>
#include <string>

namespace sonora::ui {

// The model the request names until the operator types another. Stored for
// the request envelope; assistant/ builds the body from the bundle alone
// today and does not carry it yet (see the PR notes).
inline constexpr const char* kDefaultAssistantModel = "claude-sonnet-5-5";
inline constexpr std::size_t kMaxModelNameChars = 64;

class AssistantPrefsStore {
public:
    virtual ~AssistantPrefsStore() = default;
    virtual bool enabled() const = 0;
    virtual void set_enabled(bool on) = 0;
    virtual std::string model() const = 0;
    virtual void set_model(const std::string& name) = 0;
};

// For tests and for a window that must not persist anything.
class MemoryAssistantPrefs final : public AssistantPrefsStore {
public:
    bool enabled() const override { return enabled_; }
    void set_enabled(bool on) override { enabled_ = on; }
    std::string model() const override { return model_; }
    void set_model(const std::string& name) override { model_ = name; }

private:
    bool enabled_ = false;
    std::string model_ = kDefaultAssistantModel;
};

}  // namespace sonora::ui
