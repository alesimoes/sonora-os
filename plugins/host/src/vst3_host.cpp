// SPDX-License-Identifier: GPL-3.0-or-later
#include "vst3_host.h"
#include "vst3_offline.h"

#include "editor.h"
#include "loader.h"

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "pluginterfaces/vst/vstspeaker.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <system_error>

namespace sonora::plugin_host {

namespace fs = std::filesystem;
namespace V = Steinberg::Vst;
using Steinberg::FUnknown;
using Steinberg::int32;
using Steinberg::int64;
using Steinberg::tresult;
using Steinberg::TUID;
using Steinberg::uint32;
using plugin::Refusal;

namespace {

constexpr const char* kPrefix = "vst3:";

// The trap behind every channel pointer array (see Vst3Processor): the same
// signalling-NaN pattern as the chain's canaries.
constexpr uint32_t kTrapCanary = 0x7FA5A5A5u;
// Spare channel pointers past each bus's declared count. A plugin that
// declares 2 channels and writes 8 writes 6 of them into the trap.
constexpr int32 kSpareChannels = 8;
constexpr uint32_t kTrapCheckWords = 64;

bool iid_is(const TUID a, const TUID b) { return std::memcmp(a, b, sizeof(TUID)) == 0; }

std::string hex_of(const TUID id) {
    static const char* const digits = "0123456789ABCDEF";
    std::string s;
    for (int i = 0; i < 16; ++i) {
        const auto b = static_cast<unsigned char>(id[i]);
        s += digits[b >> 4];
        s += digits[b & 15];
    }
    return s;
}

bool parse_hex(const std::string& s, TUID out) {
    if (s.size() != 32) return false;
    for (int i = 0; i < 16; ++i) {
        unsigned v = 0;
        for (int k = 0; k < 2; ++k) {
            const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(s[2 * i + k])));
            v <<= 4;
            if (c >= '0' && c <= '9') v |= unsigned(c - '0');
            else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10);
            else return false;
        }
        out[i] = static_cast<char>(v);
    }
    return true;
}

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// The same class ID in the other byte order: a COM-style GUID stores its
// first three fields little-endian, Linux and macOS store them as written.
// A Windows bundle's moduleinfo.json can carry either, and yabridgectl
// rewrites only Contents/moduleinfo.json, not the original it links in
// under Contents/Resources (ADR-0017 Y3). `hex` is 32 upper-case digits.
std::string other_byte_order(const std::string& hex) {
    static constexpr int kOrder[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
    std::string out(32, '0');
    for (int i = 0; i < 16; ++i) {
        out[2 * i] = hex[2 * kOrder[i]];
        out[2 * i + 1] = hex[2 * kOrder[i] + 1];
    }
    return out;
}

// What a bundle's moduleinfo.json files say, upper-cased and joined: the
// SDK's place (Contents/Resources) and the one yabridgectl writes
// (Contents). Empty when the bundle has neither.
std::string module_info_of(const std::string& bundle) {
    std::string all;
    for (const fs::path& p : {fs::path(bundle) / "Contents" / "Resources" / "moduleinfo.json",
                              fs::path(bundle) / "Contents" / "moduleinfo.json"}) {
        std::ifstream f(p);
        if (!f) continue;
        std::stringstream ss;
        ss << f.rdbuf();
        all += upper(ss.str());
        all += '\n';
    }
    return all;
}

std::string utf8(const Steinberg::char16* s, std::size_t max) {
    std::string out;
    for (std::size_t i = 0; i < max && s[i]; ++i) {
        uint32_t c = static_cast<uint16_t>(s[i]);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < max && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint16_t>(s[i + 1]) - 0xDC00);
            ++i;
        }
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::string cstr(const char* s, std::size_t max) { return std::string(s, strnlen(s, max)); }

V::SpeakerArrangement arrangement_for(uint32_t channels) {
    if (channels == 1) return V::SpeakerArr::kMono;
    if (channels == 2) return V::SpeakerArr::kStereo;
    return 0;  // no standard arrangement this host asks for
}

uint32_t channels_of(V::SpeakerArrangement a) {
    return static_cast<uint32_t>(V::SpeakerArr::getChannelCount(a));
}

// Host objects outlive every plugin object that holds them (they belong to
// the world or the processor), so their reference counts are not counted.
#define SONORA_UNCOUNTED                                                     \
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }            \
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

// Messages between a plugin's processor and its controller. Plugins create
// them through IHostApplication::createInstance; LSP's processor reports
// latency changes this way, from its own sync thread, and its controller
// turns them into restartComponent(kLatencyChanged). Never created by this
// host on its processing thread.
class Refcounted {
protected:
    std::atomic<uint32> refs_{1};
};

class HostAttributeList final : public V::IAttributeList, Refcounted {
public:
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, V::IAttributeList_iid)) {
            addRef();
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++refs_; }
    uint32 PLUGIN_API release() override {
        const uint32 r = --refs_;
        if (r == 0) delete this;
        return r;
    }
    tresult PLUGIN_API setInt(AttrID id, int64 v) override {
        if (!id) return Steinberg::kInvalidArgument;
        ints_[id] = v;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API getInt(AttrID id, int64& v) override {
        auto it = id ? ints_.find(id) : ints_.end();
        if (it == ints_.end()) return Steinberg::kResultFalse;
        v = it->second;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API setFloat(AttrID id, double v) override {
        if (!id) return Steinberg::kInvalidArgument;
        floats_[id] = v;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API getFloat(AttrID id, double& v) override {
        auto it = id ? floats_.find(id) : floats_.end();
        if (it == floats_.end()) return Steinberg::kResultFalse;
        v = it->second;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API setString(AttrID id, const V::TChar* s) override {
        if (!id || !s) return Steinberg::kInvalidArgument;
        std::u16string& v = strings_[id];
        v.clear();
        for (; *s; ++s) v += static_cast<char16_t>(*s);
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API getString(AttrID id, V::TChar* s, uint32 size_bytes) override {
        auto it = id ? strings_.find(id) : strings_.end();
        if (it == strings_.end() || !s || size_bytes < sizeof(V::TChar)) return Steinberg::kResultFalse;
        const std::size_t room = size_bytes / sizeof(V::TChar) - 1;
        const std::size_t n = std::min(room, it->second.size());
        for (std::size_t i = 0; i < n; ++i) s[i] = static_cast<V::TChar>(it->second[i]);
        s[n] = 0;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API setBinary(AttrID id, const void* data, uint32 size) override {
        if (!id || (!data && size)) return Steinberg::kInvalidArgument;
        const auto* p = static_cast<const char*>(data);
        binaries_[id].assign(p, p + size);
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API getBinary(AttrID id, const void*& data, uint32& size) override {
        auto it = id ? binaries_.find(id) : binaries_.end();
        if (it == binaries_.end()) return Steinberg::kResultFalse;
        data = it->second.data();
        size = static_cast<uint32>(it->second.size());
        return Steinberg::kResultOk;
    }

private:
    using AttrID = V::IAttributeList::AttrID;
    ~HostAttributeList() = default;
    std::map<std::string, int64> ints_;
    std::map<std::string, double> floats_;
    std::map<std::string, std::u16string> strings_;
    std::map<std::string, std::vector<char>> binaries_;
};

class HostMessage final : public V::IMessage, Refcounted {
public:
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, V::IMessage_iid)) {
            addRef();
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++refs_; }
    uint32 PLUGIN_API release() override {
        const uint32 r = --refs_;
        if (r == 0) delete this;
        return r;
    }
    Steinberg::FIDString PLUGIN_API getMessageID() override { return id_.c_str(); }
    void PLUGIN_API setMessageID(Steinberg::FIDString id) override { id_ = id ? id : ""; }
    V::IAttributeList* PLUGIN_API getAttributes() override { return attributes_; }

private:
    ~HostMessage() { attributes_->release(); }
    std::string id_;
    HostAttributeList* attributes_ = new HostAttributeList;
};

class HostApplication final : public V::IHostApplication {
public:
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, V::IHostApplication_iid)) {
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    SONORA_UNCOUNTED
    tresult PLUGIN_API getName(V::String128 name) override {
        const char* n = "Sonora";
        int i = 0;
        for (; n[i]; ++i) name[i] = static_cast<Steinberg::char16>(n[i]);
        name[i] = 0;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API createInstance(TUID cid, TUID iid, void** obj) override {
        *obj = nullptr;
        FUnknown* made = nullptr;
        if (iid_is(cid, V::IMessage_iid)) made = new HostMessage;
        else if (iid_is(cid, V::IAttributeList_iid)) made = new HostAttributeList;
        else return Steinberg::kResultFalse;
        const tresult r = made->queryInterface(iid, obj);
        made->release();
        return r;
    }
};

// The latency notice, and the controller's edits, both from any thread.
// Edits become touches for the engine (contracts/plugin host_control.h,
// "Parameter touches"): mapped to the dense index here, never applied to
// the processor here, since the engine sends them back through the ring.
class ComponentHandler final : public V::IComponentHandler {
public:
    explicit ComponentHandler(std::atomic<bool>& latency_dirty) : latency_dirty_(latency_dirty) {}

    // The main thread, once the dense list is final. Everything the plugin's
    // threads read is written before the release store of the sink.
    void attach(TouchSink* sink, uint32_t instance, const std::vector<std::pair<uint32_t, uint32_t>>* by_id,
                int bypass_dense, V::IEditController* controller) {
        instance_ = instance;
        by_id_ = by_id;
        bypass_dense_ = bypass_dense;
        controller_ = controller;
        sink_.store(sink, std::memory_order_release);
    }
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, V::IComponentHandler_iid)) {
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    SONORA_UNCOUNTED
    // Begin and end carry the controller's current value, so a gesture with
    // no performEdit still ends on a value.
    tresult PLUGIN_API beginEdit(V::ParamID id) override {
        forward(TouchKind::Begin, id, current(id));
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API performEdit(V::ParamID id, V::ParamValue v) override {
        forward(TouchKind::Perform, id, v);
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API endEdit(V::ParamID id) override {
        forward(TouchKind::End, id, current(id));
        return Steinberg::kResultOk;
    }
    // Only flags and wakes: the re-read happens on the host's main thread
    // (Processor::control), never here and never on the processing thread.
    tresult PLUGIN_API restartComponent(int32 flags) override {
        if (flags & V::kLatencyChanged) {
            latency_dirty_.store(true, std::memory_order_release);
            notify_control();
        }
        return Steinberg::kResultOk;
    }

private:
    V::ParamValue current(V::ParamID id) {
        return sink_.load(std::memory_order_acquire) && controller_ ? controller_->getParamNormalized(id) : 0.0;
    }
    void forward(TouchKind kind, V::ParamID id, V::ParamValue v) noexcept {
        TouchSink* sink = sink_.load(std::memory_order_acquire);
        if (!sink) return;  // before the chain is assembled: nobody to tell
        const auto it = std::lower_bound(by_id_->begin(), by_id_->end(), std::make_pair(uint32_t(id), 0u));
        if (it == by_id_->end() || it->first != id || !std::isfinite(v)) {
            sink->touch(instance_, TouchKind::Unmapped, 0, 0.f);
            return;
        }
        uint32_t dense = it->second;
        float value = static_cast<float>(std::clamp(v, 0.0, 1.0));
        // The plugin's own bypass is the engine's bypass (kIsBypass: 1 is bypassed).
        if (static_cast<int>(dense) == bypass_dense_) {
            dense = plugin::kBypassParam;
            value = value > 0.5f ? 1.f : 0.f;
        }
        sink->touch(instance_, kind, dense, value);
    }

    std::atomic<bool>& latency_dirty_;
    std::atomic<TouchSink*> sink_{nullptr};
    uint32_t instance_ = 0;
    const std::vector<std::pair<uint32_t, uint32_t>>* by_id_ = nullptr;
    int bypass_dense_ = -1;
    V::IEditController* controller_ = nullptr;
};

constexpr int32 kMaxViewSide = 16384;

bool view_size_ok(const Steinberg::ViewRect& r) {
    const int32 w = r.getWidth(), h = r.getHeight();
    return w >= 1 && h >= 1 && w <= kMaxViewSide && h <= kMaxViewSide;
}

// What an editor's view is given (IPlugFrame) and asks its frame for on
// Linux (Linux::IRunLoop): resizes, and the descriptors and timers its
// toolkit needs, all called back on the host's main thread (editor.h).
// Handlers are held (addRef) while registered, and every one is let go when
// the editor closes, so a view that forgets to unregister is never called
// after removed().
class PlugFrame final : public Steinberg::IPlugFrame, public Steinberg::Linux::IRunLoop {
public:
    PlugFrame(EditorDisplay& display, EditorWindow& window) : display_(display), window_(window) {}
    ~PlugFrame() { drop_all(); }
    PlugFrame(const PlugFrame&) = delete;
    PlugFrame& operator=(const PlugFrame&) = delete;

    void set_view(Steinberg::IPlugView* view) { view_ = view; }
    void drop_all() {
        display_.remove_owner(this);
        for (const Held& h : held_) h.handler->release();
        held_.clear();
    }

    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, Steinberg::IPlugFrame_iid)) {
            *obj = static_cast<Steinberg::IPlugFrame*>(this);
            return Steinberg::kResultOk;
        }
        if (iid_is(iid, Steinberg::Linux::IRunLoop_iid)) {
            *obj = static_cast<Steinberg::Linux::IRunLoop*>(this);
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    SONORA_UNCOUNTED

    // The window follows, then the view is told (onSize) before this
    // returns, as VST3 asks. A view that resizes again from inside its
    // onSize gets its window resized and is not called back a second time.
    tresult PLUGIN_API resizeView(Steinberg::IPlugView* view, Steinberg::ViewRect* r) override {
        if (!view || view != view_ || !r || !view_size_ok(*r)) return Steinberg::kInvalidArgument;
        const int32 w = r->getWidth(), h = r->getHeight();
        window_.set_size(uint32_t(w), uint32_t(h), window_.resizable());
        if (!in_resize_) {
            in_resize_ = true;
            Steinberg::ViewRect now(0, 0, w, h);
            view->onSize(&now);
            in_resize_ = false;
        }
        return Steinberg::kResultTrue;
    }

    tresult PLUGIN_API registerEventHandler(Steinberg::Linux::IEventHandler* handler,
                                            Steinberg::Linux::FileDescriptor fd) override {
        if (!handler || fd < 0) return Steinberg::kInvalidArgument;
        handler->addRef();
        const EditorDisplay::Id id = display_.watch_fd(fd, this, [handler, fd] { handler->onFDIsSet(fd); });
        held_.push_back({id, handler, false});
        return Steinberg::kResultTrue;
    }
    tresult PLUGIN_API unregisterEventHandler(Steinberg::Linux::IEventHandler* handler) override {
        if (!handler) return Steinberg::kInvalidArgument;
        let_go(handler, false);
        return Steinberg::kResultTrue;
    }
    tresult PLUGIN_API registerTimer(Steinberg::Linux::ITimerHandler* handler,
                                     Steinberg::Linux::TimerInterval ms) override {
        if (!handler) return Steinberg::kInvalidArgument;
        handler->addRef();
        const auto interval = static_cast<uint32_t>(std::min<Steinberg::Linux::TimerInterval>(ms, 60'000));
        const EditorDisplay::Id id = display_.add_timer(interval, this, [handler] { handler->onTimer(); });
        held_.push_back({id, handler, true});
        return Steinberg::kResultTrue;
    }
    tresult PLUGIN_API unregisterTimer(Steinberg::Linux::ITimerHandler* handler) override {
        if (!handler) return Steinberg::kInvalidArgument;
        let_go(handler, true);
        return Steinberg::kResultTrue;
    }

private:
    struct Held {
        EditorDisplay::Id id;
        FUnknown* handler;
        bool timer;
    };
    void let_go(FUnknown* handler, bool timer) {
        // Moved out first: a release may run the plugin's destructor, which
        // may unregister something else.
        std::vector<Held> going;
        for (auto it = held_.begin(); it != held_.end();) {
            if (it->handler == handler && it->timer == timer) {
                going.push_back(*it);
                it = held_.erase(it);
            } else {
                ++it;
            }
        }
        for (const Held& h : going) {
            display_.remove(h.id);
            h.handler->release();
        }
    }

    EditorDisplay& display_;
    EditorWindow& window_;
    Steinberg::IPlugView* view_ = nullptr;
    std::vector<Held> held_;
    bool in_resize_ = false;
};

// Component state handed to the controller at load. Not RT.
class MemoryStream final : public Steinberg::IBStream {
public:
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, Steinberg::IBStream_iid)) {
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    SONORA_UNCOUNTED
    tresult PLUGIN_API read(void* buffer, int32 n, int32* got) override {
        const int64 left = static_cast<int64>(data_.size()) - pos_;
        const int32 k = static_cast<int32>(std::max<int64>(0, std::min<int64>(n, left)));
        if (k > 0) std::memcpy(buffer, data_.data() + pos_, static_cast<std::size_t>(k));
        pos_ += k;
        if (got) *got = k;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API write(void* buffer, int32 n, int32* put) override {
        if (n < 0) return Steinberg::kInvalidArgument;
        if (pos_ + n > static_cast<int64>(data_.size())) data_.resize(static_cast<std::size_t>(pos_ + n));
        std::memcpy(data_.data() + pos_, buffer, static_cast<std::size_t>(n));
        pos_ += n;
        if (put) *put = n;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API seek(int64 pos, int32 mode, int64* result) override {
        int64 base = 0;
        if (mode == kIBSeekCur) base = pos_;
        else if (mode == kIBSeekEnd) base = static_cast<int64>(data_.size());
        const int64 to = base + pos;
        if (to < 0) return Steinberg::kInvalidArgument;
        pos_ = to;
        if (result) *result = pos_;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API tell(int64* pos) override {
        if (pos) *pos = pos_;
        return Steinberg::kResultOk;
    }

    std::string bytes() const { return std::string(data_.begin(), data_.end()); }
    void assign(const std::string& s) {
        data_.assign(s.begin(), s.end());
        pos_ = 0;
    }

private:
    std::vector<char> data_;
    int64 pos_ = 0;
};

// Parameter changes for one block. Fixed capacity, filled between blocks
// from the ring and the last-value table and read by the plugin inside
// process(): nothing here allocates after construction. An output-side
// instance takes what a plugin reports (meters) and discards it at the end
// of the block.
class ParamQueue final : public V::IParamValueQueue {
public:
    static constexpr int32 kMaxPoints = 16;
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, V::IParamValueQueue_iid)) {
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    SONORA_UNCOUNTED
    V::ParamID PLUGIN_API getParameterId() override { return id_; }
    int32 PLUGIN_API getPointCount() override { return count_; }
    tresult PLUGIN_API getPoint(int32 index, int32& offset, V::ParamValue& value) override {
        if (index < 0 || index >= count_) return Steinberg::kResultFalse;
        offset = points_[index].offset;
        value = points_[index].value;
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API addPoint(int32 offset, V::ParamValue value, int32& index) override {
        if (count_ >= kMaxPoints) return Steinberg::kResultFalse;
        points_[count_] = {offset, value};
        index = count_++;
        return Steinberg::kResultOk;
    }
    void reset(V::ParamID id) noexcept {
        id_ = id;
        count_ = 0;
    }
    // A ring change at its frame offset (ADR-0012 §5.1). VST3 wants points
    // in ascending offset order; a second change at the same offset replaces
    // the first. Full: a change at or after the last point replaces it, so
    // the block still ends on the newest value; an out-of-order one is
    // refused and counted.
    bool add_sorted(int32 offset, V::ParamValue value) noexcept {
        int32 at = count_;
        while (at > 0 && points_[at - 1].offset > offset) --at;
        if (at > 0 && points_[at - 1].offset == offset) {
            points_[at - 1].value = value;
            return true;
        }
        if (count_ >= kMaxPoints) {
            if (at != count_) return false;
            points_[count_ - 1] = {offset, value};
            return true;
        }
        for (int32 k = count_; k > at; --k) points_[k] = points_[k - 1];
        points_[at] = {offset, value};
        ++count_;
        return true;
    }
    // A last-value table value: from the first sample, and nothing queued
    // before it in this block survives (contracts/plugin, auditor L1).
    void set_only(V::ParamValue value) noexcept {
        points_[0] = {0, value};
        count_ = 1;
    }

private:
    struct Point {
        int32 offset;
        V::ParamValue value;
    };
    V::ParamID id_ = 0;
    int32 count_ = 0;
    Point points_[kMaxPoints]{};
};

class ParamChanges final : public V::IParameterChanges {
public:
    // Not RT. Input side: one queue per dense parameter, so a block in which
    // the whole last-value table is re-applied still has room. Output side:
    // a fixed number of queues the plugin may fill.
    void reserve(int32 queues, uint32_t dense_count) {
        queues_.assign(static_cast<std::size_t>(std::max<int32>(queues, 1)), ParamQueue{});
        dense_of_.assign(queues_.size(), -1);
        slot_of_.assign(dense_count, -1);
        used_ = 0;
    }
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, V::IParameterChanges_iid)) {
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    SONORA_UNCOUNTED
    int32 PLUGIN_API getParameterCount() override { return used_; }
    V::IParamValueQueue* PLUGIN_API getParameterData(int32 index) override {
        return index >= 0 && index < used_ ? &queues_[index] : nullptr;
    }
    V::IParamValueQueue* PLUGIN_API addParameterData(const V::ParamID& id, int32& index) override {
        for (int32 i = 0; i < used_; ++i)
            if (queues_[i].getParameterId() == id) {
                index = i;
                return &queues_[i];
            }
        if (used_ >= static_cast<int32>(queues_.size())) return nullptr;
        queues_[static_cast<std::size_t>(used_)].reset(id);
        index = used_;
        return &queues_[static_cast<std::size_t>(used_++)];
    }
    // Input side, by dense index: the queue for this block, made on first use.
    ParamQueue* queue_for(uint32_t dense, V::ParamID id) noexcept {
        if (dense >= slot_of_.size()) return nullptr;
        int32 s = slot_of_[dense];
        if (s < 0) {
            if (used_ >= static_cast<int32>(queues_.size())) return nullptr;
            s = used_++;
            queues_[static_cast<std::size_t>(s)].reset(id);
            slot_of_[dense] = s;
            dense_of_[static_cast<std::size_t>(s)] = static_cast<int32>(dense);
        }
        return &queues_[static_cast<std::size_t>(s)];
    }
    void clear() noexcept {
        for (int32 i = 0; i < used_; ++i) {
            int32& d = dense_of_[static_cast<std::size_t>(i)];
            if (d >= 0) slot_of_[static_cast<std::size_t>(d)] = -1;
            d = -1;
        }
        used_ = 0;
    }

private:
    std::vector<ParamQueue> queues_;
    std::vector<int32> dense_of_;  // queue -> dense index, or -1
    std::vector<int32> slot_of_;   // dense index -> queue this block, or -1
    int32 used_ = 0;
};

// No events in (effects only, for now); events out are dropped.
class EventList final : public V::IEventList {
public:
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (iid_is(iid, Steinberg::FUnknown_iid) || iid_is(iid, V::IEventList_iid)) {
            *obj = this;
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    SONORA_UNCOUNTED
    int32 PLUGIN_API getEventCount() override { return 0; }
    tresult PLUGIN_API getEvent(int32, V::Event&) override { return Steinberg::kResultFalse; }
    tresult PLUGIN_API addEvent(V::Event&) override { return Steinberg::kResultOk; }
};

#undef SONORA_UNCOUNTED

template <class T>
T* query(FUnknown* from, const TUID iid) {
    void* p = nullptr;
    if (!from || from->queryInterface(iid, &p) != Steinberg::kResultOk) return nullptr;
    return static_cast<T*>(p);
}

}  // namespace

// ---------------------------------------------------------------------------
// Modules

class Vst3HostContext {
public:
    HostApplication app;
};

struct Vst3Module {
    struct Class {
        char cid[16];
        std::string id, name, category, sub_categories, vendor, version;
    };
    std::string bundle;
    void* library = nullptr;
    Steinberg::IPluginFactory* factory = nullptr;
    bool (*exit_fn)() = nullptr;
    std::vector<Class> classes;

    ~Vst3Module() {
        if (factory) factory->release();
        if (exit_fn) exit_fn();
        close_library(library);
    }
};

Vst3World::Vst3World() : context_(std::make_unique<Vst3HostContext>()) {}

// Processors are gone by now (the chain is destroyed first); modules unload
// in reverse load order.
Vst3World::~Vst3World() {
    while (!modules_.empty()) modules_.pop_back();
}

bool Vst3World::is_vst3_id(const std::string& id) { return id.rfind(kPrefix, 0) == 0; }

void Vst3World::add_bundle(const std::string& path) { explicit_.push_back(path); }

std::vector<std::string> Vst3World::bundles() const {
    std::vector<std::string> out = explicit_;
    for (const std::string& root : vst3_default_roots()) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) continue;
        std::vector<std::string> found;
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            const fs::path& p = it->path();
            if (p.extension() != ".vst3") continue;
            found.push_back(p.string());
            // A bundle is a leaf: plugins do not nest bundles.
            if (it->is_directory(ec)) it.disable_recursion_pending();
        }
        std::sort(found.begin(), found.end());
        out.insert(out.end(), found.begin(), found.end());
    }
    return out;
}

std::string Vst3World::bridge_of(const std::string& bundle) {
    std::error_code ec;
    const fs::path b(bundle);
    // A bundle may legitimately carry a native Windows build beside the
    // Linux one (the SDK's multi-platform layout), so the Windows module
    // alone is not enough: the Linux binary must be yabridge's chainloader,
    // which names the library it loads (ADR-0017 Y2).
    if (!fs::exists(b / "Contents" / "x86_64-win", ec) && !fs::exists(b / "Contents" / "x86-win", ec)) return {};
    std::ifstream f(b / "Contents" / vst3_architecture() / (b.stem().string() + ".so"), std::ios::binary);
    if (!f) return {};
    // The chainloader is under 100 KiB; a plugin binary much larger than
    // the cap is not one, and reading it all would cost the scan.
    constexpr std::size_t kMaxChainloader = std::size_t{4} << 20;
    std::string bytes(kMaxChainloader, '\0');
    f.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<std::size_t>(f.gcount()));
    return bytes.find("libyabridge-vst3.so") != std::string::npos ? "yabridge" : std::string();
}

Vst3Module* Vst3World::load(const std::string& bundle, std::string& error) {
    for (auto& m : modules_)
        if (m->bundle == bundle) return m.get();
    std::error_code ec;
    const fs::path b = fs::absolute(bundle, ec);
    std::string binary;
    if (fs::is_directory(b, ec)) {
        binary = (b / "Contents" / vst3_architecture() / (b.stem().string() + ".so")).string();
    } else if (fs::is_regular_file(b, ec)) {
        binary = b.string();  // the pre-3.6.10 single-file layout
    } else {
        error = "no VST3 bundle at " + bundle;
        return nullptr;
    }
    auto m = std::make_unique<Vst3Module>();
    m->bundle = bundle;
    m->library = open_library(binary, error);
    if (!m->library) return nullptr;
    using Entry = bool (*)(void*);
    using GetFactory = Steinberg::IPluginFactory* (*)();
    if (auto entry = reinterpret_cast<Entry>(library_symbol(m->library, "ModuleEntry"))) {
        if (!entry(m->library)) {
            error = bundle + ": ModuleEntry failed";
            return nullptr;
        }
        m->exit_fn = reinterpret_cast<bool (*)()>(library_symbol(m->library, "ModuleExit"));
    }
    auto get = reinterpret_cast<GetFactory>(library_symbol(m->library, "GetPluginFactory"));
    if (!get || !(m->factory = get())) {
        error = bundle + ": no plugin factory";
        return nullptr;
    }
    auto* f2 = query<Steinberg::IPluginFactory2>(m->factory, Steinberg::IPluginFactory2_iid);
    const int32 n = m->factory->countClasses();
    for (int32 i = 0; i < n; ++i) {
        Steinberg::PClassInfo ci{};
        if (m->factory->getClassInfo(i, &ci) != Steinberg::kResultOk) continue;
        Vst3Module::Class c;
        std::memcpy(c.cid, ci.cid, sizeof c.cid);
        c.id = kPrefix + hex_of(ci.cid);
        c.name = cstr(ci.name, sizeof ci.name);
        c.category = cstr(ci.category, sizeof ci.category);
        Steinberg::PClassInfo2 ci2{};
        if (f2 && f2->getClassInfo2(i, &ci2) == Steinberg::kResultOk) {
            c.sub_categories = cstr(ci2.subCategories, sizeof ci2.subCategories);
            c.vendor = cstr(ci2.vendor, sizeof ci2.vendor);
            c.version = cstr(ci2.version, sizeof ci2.version);
        }
        // A class that names no vendor of its own is its factory's.
        if (c.vendor.empty()) {
            Steinberg::PFactoryInfo fi{};
            if (m->factory->getFactoryInfo(&fi) == Steinberg::kResultOk) c.vendor = cstr(fi.vendor, sizeof fi.vendor);
        }
        m->classes.push_back(std::move(c));
    }
    if (f2) f2->release();
    modules_.push_back(std::move(m));
    return modules_.back().get();
}

Vst3Module* Vst3World::module_for(const std::string& id, int& class_index, ChainError& error) {
    TUID cid;
    if (!is_vst3_id(id) || !parse_hex(id.substr(std::strlen(kPrefix)), cid)) {
        error.reason = Refusal::NotFound;
        error.message = "not a VST3 class id (want vst3: and 32 hex digits): " + id;
        return nullptr;
    }
    const std::string want = upper(id);
    auto has = [&](Vst3Module* m) {
        for (std::size_t i = 0; i < m->classes.size(); ++i)
            if (upper(m->classes[i].id) == want && m->classes[i].category == kVstAudioEffectClass) {
                class_index = static_cast<int>(i);
                return true;
            }
        return false;
    };
    for (auto& m : modules_)
        if (has(m.get())) return m.get();

    // Bundles whose moduleinfo.json (VST 3.7.5 and later) names the class
    // first, then those without one. A bundle whose moduleinfo.json does not
    // name it, in either byte order, is not loaded: no code of an unrelated
    // plugin runs here.
    const std::string hex = want.substr(std::strlen(kPrefix));
    const std::string swapped = other_byte_order(hex);
    std::vector<std::string> unknown;
    std::string last_error;
    for (const std::string& b : bundles()) {
        const std::string info = module_info_of(b);
        if (info.empty()) {
            unknown.push_back(b);
            continue;
        }
        if (info.find(hex) == std::string::npos && info.find(swapped) == std::string::npos) continue;
        if (Vst3Module* m = load(b, last_error); m && has(m)) return m;
    }
    for (const std::string& b : unknown)
        if (Vst3Module* m = load(b, last_error); m && has(m)) return m;
    error.reason = Refusal::NotFound;
    error.message = "no VST3 effect class " + id + " is installed" +
                    (last_error.empty() ? "" : " (last load error: " + last_error + ")");
    return nullptr;
}

// ---------------------------------------------------------------------------
// Processor

namespace {

class Vst3Processor final : public Processor {
public:
    Vst3Processor(Vst3HostContext& context, Vst3Module& module, const Vst3Module::Class& cls)
        : context_(context), module_(module), cls_(cls), handler_(latency_dirty_) {}

    ~Vst3Processor() override {
        close_editor();
        for (Instance& i : inst_) {
            if (i.processing) i.processor->setProcessing(false);
            if (i.active) i.component->setActive(false);
        }
        if (comp_cp_ && ctrl_cp_) {
            comp_cp_->disconnect(ctrl_cp_);
            ctrl_cp_->disconnect(comp_cp_);
        }
        if (comp_cp_) comp_cp_->release();
        if (ctrl_cp_) ctrl_cp_->release();
        if (controller_) {
            controller_->setComponentHandler(nullptr);
            if (own_controller_) controller_->terminate();
            controller_->release();
        }
        for (Instance& i : inst_) {
            if (i.processor) i.processor->release();
            if (i.component) {
                i.component->terminate();
                i.component->release();
            }
        }
    }

    // Create the first instance and its controller, and describe the class:
    // buses at their default arrangement, parameters from the controller.
    bool open(ChainError& error) {
        info_.format = "vst3";
        info_.uri = cls_.id;
        info_.name = cls_.name;
        info_.class_label = cls_.sub_categories.empty() ? cls_.category : cls_.sub_categories;
        info_.vendor = cls_.vendor;
        info_.version = cls_.version;
        // subCategories as the SDK spells them, "Fx|Dynamics": broadest first.
        for (std::size_t at = 0; at <= cls_.sub_categories.size();) {
            const std::size_t bar = std::min(cls_.sub_categories.find('|', at), cls_.sub_categories.size());
            if (bar > at) info_.categories.push_back(cls_.sub_categories.substr(at, bar - at));
            at = bar + 1;
        }
        {
            std::error_code ec;
            const fs::path b = fs::absolute(module_.bundle, ec);
            info_.bundle = ec ? module_.bundle : b.lexically_normal().string();
            while (info_.bundle.size() > 1 && info_.bundle.back() == '/') info_.bundle.pop_back();
        }
        info_.bridge = Vst3World::bridge_of(module_.bundle);
        who_ = info_.name + " <" + info_.uri + ">";
        if (!add_instance(error)) return false;
        open_controller();

        V::IComponent* c = inst_[0].component;
        n_in_ = c->getBusCount(V::kAudio, V::kInput);
        n_out_ = c->getBusCount(V::kAudio, V::kOutput);
        for (int dir = 0; dir < 2; ++dir) {
            const auto d = dir == 0 ? V::kInput : V::kOutput;
            const int32 n = dir == 0 ? n_in_ : n_out_;
            for (int32 b = 0; b < n; ++b) {
                V::BusInfo bi{};
                c->getBusInfo(V::kAudio, d, b, bi);
                V::SpeakerArrangement a = 0;
                inst_[0].processor->getBusArrangement(d, b, a);
                PortInfo p;
                p.index = static_cast<uint32_t>(b);
                p.symbol = p.name = utf8(bi.name, 128);
                p.kind = PortKind::Audio;
                p.input = dir == 0;
                p.optional = bi.busType != V::kMain;
                p.channels = channels_of(a);
                if (b == 0) (dir == 0 ? info_.audio_in : info_.audio_out) = p.channels;
                // The first aux input is the key: VST3 names no other
                // convention, and every side-chain plugin we know uses it.
                if (dir == 0 && b > 0 && bi.busType == V::kAux && key_bus_ < 0) {
                    p.sidechain = true;
                    key_bus_ = b;
                    info_.sidechain_in = p.channels;
                }
                info_.ports.push_back(std::move(p));
            }
        }
        if (n_in_ < 1 || n_out_ < 1 || !main_bus(V::kInput) || !main_bus(V::kOutput)) {
            error.reason = Refusal::ChannelMismatch;
            error.message = who_ + " has no main audio input and output; this chain carries effects";
            return false;
        }
        if (controller_) {
            const int32 n = controller_->getParameterCount();
            for (int32 i = 0; i < n; ++i) {
                V::ParameterInfo pi{};
                if (controller_->getParameterInfo(i, pi) != Steinberg::kResultOk) continue;
                PortInfo p;
                p.index = pi.id;
                p.symbol = p.name = utf8(pi.title, 128);
                p.units = utf8(pi.units, 128);
                p.kind = PortKind::Control;
                p.input = !(pi.flags & V::ParameterInfo::kIsReadOnly);
                p.min = 0.f;
                p.max = 1.f;
                p.def = static_cast<float>(pi.defaultNormalizedValue);
                p.automatable = (pi.flags & V::ParameterInfo::kCanAutomate) != 0;
                // stepCount: 0 continuous, 1 a toggle, n a choice of n + 1
                // values; a list's values are named by the controller.
                // A very wide one (>= 4096) is not counted or named, but it
                // still takes only some values: its lane holds.
                if (pi.stepCount > 0) p.discrete = true;
                if (pi.stepCount > 0 && pi.stepCount < 4096) {
                    p.steps = static_cast<uint32_t>(pi.stepCount) + 1;
                    p.toggle = pi.stepCount == 1;
                    if (pi.flags & V::ParameterInfo::kIsList) {
                        p.enumeration = true;
                        for (int32 k = 0; k <= pi.stepCount; ++k) {
                            V::String128 s{};
                            if (controller_->getParamStringByValue(pi.id, double(k) / double(pi.stepCount), s) !=
                                Steinberg::kResultOk) {
                                p.labels.clear();
                                break;
                            }
                            p.labels.push_back(utf8(s, 128));
                        }
                    }
                }
                if (p.input) {
                    if ((pi.flags & V::ParameterInfo::kIsBypass) && bypass_dense_ < 0)
                        bypass_dense_ = static_cast<int>(dense_ids_.size());
                    // The first program-change parameter of each unit is
                    // the one that selects its programs.
                    if ((pi.flags & V::ParameterInfo::kIsProgramChange) && !program_param(pi.unitId))
                        program_params_.push_back(
                            {pi.unitId, pi.id, static_cast<uint32_t>(dense_ids_.size()), pi.stepCount});
                    by_id_.push_back({pi.id, static_cast<uint32_t>(dense_ids_.size())});
                    dense_ids_.push_back(pi.id);
                    dense_ports_.push_back(info_.ports.size());
                }
                info_.ports.push_back(std::move(p));
            }
            std::sort(by_id_.begin(), by_id_.end());
        }
        in_changes_.reserve(static_cast<int32>(dense_ids_.size()), static_cast<uint32_t>(dense_ids_.size()));
        out_changes_.reserve(kOutputQueues, 0);
        // The default arrangement, for a describe-only start(); negotiate()
        // replaces it with the one agreed.
        read_arrangements(inst_[0]);
        return true;
    }

    // Ask for `channels` on the main buses; failing that, mono replicated.
    // What the plugin says afterwards is read back and must match: a "yes"
    // that kept the old arrangement is a refusal, not a configuration.
    // `out_channels` 2 on a 1-channel chain is a widening insert (ADR-0367):
    // mono in and stereo out on the main buses, nothing else.
    bool negotiate(uint32_t channels, uint32_t out_channels, ChainError& error) {
        if (channels == 1 && out_channels == 2) {
            if (negotiate_one(inst_[0], 1, 2)) {
                replicas_ = 1;
                return true;
            }
            error.reason = Refusal::ChannelMismatch;
            error.message = who_ + " declares " + std::to_string(info_.audio_in) + " in / " +
                            std::to_string(info_.audio_out) + " out and did not take mono in, stereo out";
            return false;
        }
        if (negotiate_one(inst_[0], channels)) {
            replicas_ = 1;
            return true;
        }
        if (channels > 1 && negotiate_one(inst_[0], 1)) {
            replicas_ = channels;
            for (uint32_t r = 1; r < replicas_; ++r) {
                if (!add_instance(error)) return false;
                if (!negotiate_one(inst_.back(), 1)) break;
            }
            if (inst_.size() == replicas_) return true;
        }
        error.reason = Refusal::ChannelMismatch;
        error.message = who_ + " declares " + std::to_string(info_.audio_in) + " in / " +
                        std::to_string(info_.audio_out) +
                        " out and did not take the arrangement asked for; the chain carries " +
                        std::to_string(channels) + " channels";
        return false;
    }

    // Buffers, bus activation, setup, activation. `in` and `out` are null
    // for a describe-only open, which keeps the default arrangement. With
    // `key` channels, the key bus is activated and reads them; without, it
    // stays inactive, and the plugin reads its own silence there.
    //
    // Channel pointers are laid out from the arrangement agreed in
    // negotiate(), never from a fresh answer: a plugin that now says 8 on a
    // 2-channel chain would have the host index past the chain's buffers.
    // A fresh answer that differs is refused.
    bool start(const ChainConfig& config, const std::vector<float*>* in,
               const std::vector<float*>* out, const std::vector<float*>* key, ChainError& error) {
        keyed_ = key != nullptr && !key->empty() && key_bus_ > 0;
        max_frames_ = config.max_frames;
        trap_.assign(config.max_frames, 0.f);
        float canary;
        std::memcpy(&canary, &kTrapCanary, sizeof canary);
        std::fill(trap_.begin(), trap_.end(), canary);
        ctx_.sampleRate = config.sample_rate;
        ctx_.tempo = 120.0;
        ctx_.timeSigNumerator = 4;
        ctx_.timeSigDenominator = 4;
        ctx_.state = V::ProcessContext::kPlaying | V::ProcessContext::kTempoValid |
                     V::ProcessContext::kTimeSigValid | V::ProcessContext::kContTimeValid |
                     V::ProcessContext::kProjectTimeMusicValid;
        rate_ = config.sample_rate;

        for (std::size_t r = 0; r < inst_.size(); ++r) {
            Instance& i = inst_[r];
            V::IComponent* c = i.component;
            // Only the main buses, and the key bus when the chain has a key,
            // carry audio here. Other aux buses stay inactive and still get
            // silent buffers: some plugins read them anyway.
            for (int32 b = 0; b < n_in_; ++b)
                c->activateBus(V::kAudio, V::kInput, b, b == 0 || (keyed_ && b == key_bus_));
            for (int32 b = 0; b < n_out_; ++b) c->activateBus(V::kAudio, V::kOutput, b, b == 0);
            for (int dir = 0; dir < 2; ++dir) {
                const auto d = dir == 0 ? V::kInput : V::kOutput;
                const int32 n = c->getBusCount(V::kEvent, d);
                for (int32 b = 0; b < n; ++b) c->activateBus(V::kEvent, d, b, false);
            }
            for (int dir = 0; dir < 2; ++dir) {
                const auto d = dir == 0 ? V::kInput : V::kOutput;
                const int32 n = dir == 0 ? n_in_ : n_out_;
                auto& buses = dir == 0 ? i.in_bus : i.out_bus;
                auto& ptrs = dir == 0 ? i.in_ptrs : i.out_ptrs;
                buses.assign(static_cast<std::size_t>(n), V::AudioBusBuffers{});
                ptrs.assign(static_cast<std::size_t>(n), {});
                const auto& agreed = dir == 0 ? i.in_arr : i.out_arr;
                const std::vector<float*>* chain = dir == 0 ? in : out;
                for (int32 b = 0; b < n; ++b) {
                    V::SpeakerArrangement now = 0;
                    i.processor->getBusArrangement(d, b, now);
                    const V::SpeakerArrangement a = agreed[static_cast<std::size_t>(b)];
                    const uint32_t ch = channels_of(a);
                    const uint32_t want = !chain ? ch : replicas_ > 1 ? 1u : uint32_t(chain->size());
                    if (now != a || (b == 0 && ch != want)) {
                        error.reason = Refusal::ChannelMismatch;
                        error.message = who_ + " agreed to " + std::to_string(ch) + " channel(s) on its " +
                                        (dir == 0 ? "input" : "output") + " bus " + std::to_string(b) +
                                        " and now answers " + std::to_string(channels_of(now));
                        return false;
                    }
                    auto& p = ptrs[static_cast<std::size_t>(b)];
                    for (uint32_t k = 0; k < ch; ++k) {
                        if (b == 0 && chain) {
                            p.push_back((*chain)[replicas_ > 1 ? r : k]);
                        } else if (dir == 0 && keyed_ && b == key_bus_) {
                            const std::size_t kc = replicas_ > 1 ? r : k;
                            p.push_back((*key)[std::min(kc, key->size() - 1)]);
                        } else {
                            auto& pool = dir == 0 ? aux_in_ : aux_out_;
                            pool.emplace_back(config.max_frames, 0.f);
                            p.push_back(pool.back().data());
                        }
                    }
                    for (int32 k = 0; k < kSpareChannels; ++k) p.push_back(trap_.data());
                    buses[static_cast<std::size_t>(b)].numChannels = static_cast<int32>(ch);
                    buses[static_cast<std::size_t>(b)].channelBuffers32 = p.data();
                }
            }
            V::ProcessSetup setup{config.offline ? V::kOffline : V::kRealtime, V::kSample32,
                                  static_cast<int32>(config.max_frames), static_cast<double>(config.sample_rate)};
            if (!setup_processing(*i.processor, setup, who_)) {
                error.reason = Refusal::InstantiateFailed;
                error.message = who_ + " refused processing at " + std::to_string(config.sample_rate) +
                                " Hz, " + std::to_string(config.max_frames) + " frames, 32-bit float";
                return false;
            }
            if (c->setActive(true) != Steinberg::kResultOk) {
                error.reason = Refusal::InstantiateFailed;
                error.message = who_ + " failed to activate";
                return false;
            }
            i.active = true;
            V::ProcessData& d = i.data;
            // What setupProcessing accepted: kOffline in render mode, unless
            // the plug-in refused it (setup_processing).
            d.processMode = setup.processMode;
            d.symbolicSampleSize = V::kSample32;
            d.numInputs = n_in_;
            d.numOutputs = n_out_;
            d.inputs = i.in_bus.data();
            d.outputs = i.out_bus.data();
            d.inputParameterChanges = &in_changes_;
            d.outputParameterChanges = &out_changes_;
            d.inputEvents = &in_events_;
            d.outputEvents = &out_events_;
            d.processContext = &ctx_;
        }
        latency_.store(inst_[0].processor->getLatencySamples(), std::memory_order_release);
        info_.latency_frames = latency();
        return true;
    }

    // setProcessing is the last step before the first process() (VST3
    // workflow). kNotImplemented is a legal answer.
    void begin_processing() {
        for (Instance& i : inst_) {
            i.processor->setProcessing(true);
            i.processing = true;
        }
    }

    uint32_t replicas() const noexcept override { return static_cast<uint32_t>(inst_.size()); }

    void run(uint32_t frames) noexcept SONORA_RT override {
        const auto n = static_cast<int32>(std::min(frames, max_frames_));
        for (Instance& i : inst_) {
            for (std::size_t b = 1; b < i.in_bus.size(); ++b) {
                // The key bus reads the chain's key, which the chain copies
                // in again before every plugin (Chain::process); any other
                // aux input is silence again whatever a plugin left in it.
                if (keyed_ && static_cast<int32>(b) == key_bus_) continue;
                for (int32 k = 0; k < i.in_bus[b].numChannels; ++k)
                    std::memset(i.in_ptrs[b][static_cast<std::size_t>(k)], 0, std::size_t(n) * sizeof(float));
            }
            for (auto& b : i.in_bus) b.silenceFlags = 0;
            for (auto& b : i.out_bus) b.silenceFlags = 0;
            i.data.numSamples = n;
            i.processor->process(i.data);
            // A plugin may flag a channel silent instead of writing it; the
            // next plugin must not see the previous block's samples there.
            const V::AudioBusBuffers& main = i.out_bus[0];
            for (int32 k = 0; k < main.numChannels && k < 64; ++k)
                if (main.silenceFlags & (uint64_t(1) << k))
                    std::memset(main.channelBuffers32[k], 0, std::size_t(n) * sizeof(float));
            out_changes_.clear();
        }
        in_changes_.clear();
        ctx_.projectTimeSamples += n;
        ctx_.continousTimeSamples += n;
        ctx_.projectTimeMusic = double(ctx_.projectTimeSamples) / rate_ * (ctx_.tempo / 60.0);
    }

    // restartComponent(kLatencyChanged) came in, from whatever thread the
    // plugin chose. getLatencySamples() is a main-thread call in VST3, so it
    // is read here, on the thread that created the plugin, while process()
    // keeps running on its own thread; the value reaches the engine through
    // the next block's publish. The workflow's deactivate/reactivate around
    // the read is not done (brain/research/plugin-host-vst3.md, Finding 4).
    void control() override {
        if (latency_dirty_.exchange(false, std::memory_order_acq_rel))
            latency_.store(inst_[0].processor->getLatencySamples(), std::memory_order_release);
    }

    // VST3's order: processing off, inactive, active, processing on. The
    // latency is a main-thread read, here. An instance that will not
    // activate again is left off and the chain is refused: processing an
    // inactive component is outside the VST3 workflow.
    bool reactivate(uint64_t, std::string&) override {
        for (Instance& i : inst_) {
            if (i.processing) i.processor->setProcessing(false);
            i.processing = false;
            if (i.active) i.component->setActive(false);
            i.active = i.component->setActive(true) == Steinberg::kResultOk;
            if (!i.active) return false;
            i.processing = true;
            i.processor->setProcessing(true);
        }
        latency_dirty_.store(false, std::memory_order_relaxed);
        latency_.store(inst_[0].processor->getLatencySamples(), std::memory_order_release);
        info_.latency_frames = latency();
        return true;
    }

    bool intact() const noexcept SONORA_RT override {
        const std::size_t words = std::min<std::size_t>(kTrapCheckWords, trap_.size());
        for (std::size_t k = 0; k < words; ++k) {
            uint32_t bits;
            std::memcpy(&bits, &trap_[k], sizeof bits);
            if (bits != kTrapCanary) return false;
        }
        return true;
    }

    uint32_t latency() const noexcept SONORA_RT override { return latency_.load(std::memory_order_acquire); }

    // Some plugins only know their latency once they have processed (LSP's
    // getLatencySamples() is 0 after setActive and 240 after one block), so
    // the value read at activation is not the one the engine plans with.
    void validated() override {
        latency_dirty_.store(false, std::memory_order_relaxed);
        latency_.store(inst_[0].processor->getLatencySamples(), std::memory_order_release);
        info_.latency_frames = latency();
    }

    // --list: a few blocks of silence through the default arrangement, so
    // the latency printed is the one the plugin settles on.
    void settle(uint32_t block_frames) {
        begin_processing();
        for (int k = 0; k < 4; ++k) run(block_frames);
        validated();
    }

    uint32_t param_count() const noexcept override { return static_cast<uint32_t>(dense_ids_.size()); }

    // At its frame offset, normalised and clamped to [0, 1] (ADR-0012 §5.2).
    bool set_param(uint32_t dense, float value, uint32_t offset) noexcept SONORA_RT override {
        if (dense >= dense_ids_.size() || !std::isfinite(value)) return false;
        ParamQueue* q = in_changes_.queue_for(dense, dense_ids_[dense]);
        return q && q->add_sorted(static_cast<int32>(offset), std::clamp(static_cast<double>(value), 0.0, 1.0));
    }

    bool replace_param(uint32_t dense, float value) noexcept SONORA_RT override {
        if (dense >= dense_ids_.size() || !std::isfinite(value)) return false;
        ParamQueue* q = in_changes_.queue_for(dense, dense_ids_[dense]);
        if (!q) return false;
        q->set_only(std::clamp(static_cast<double>(value), 0.0, 1.0));
        return true;
    }

    bool param_index(const std::string& symbol, uint32_t& dense) const override {
        if (!symbol.empty() && symbol[0] == '#') {
            const auto id = static_cast<uint32_t>(std::strtoul(symbol.c_str() + 1, nullptr, 10));
            const auto it = std::lower_bound(by_id_.begin(), by_id_.end(), std::make_pair(id, 0u));
            if (it == by_id_.end() || it->first != id) return false;
            dense = it->second;
            return true;
        }
        for (std::size_t d = 0; d < dense_ids_.size(); ++d)
            if (info_.ports[dense_ports_[d]].symbol == symbol) {
                dense = static_cast<uint32_t>(d);
                return true;
            }
        return false;
    }

    void set_touch_sink(TouchSink* sink, uint32_t instance) override {
        handler_.attach(sink, instance, &by_id_, bypass_dense_, controller_);
    }

    bool current_value(uint32_t dense, float& v) const override {
        if (!controller_ || dense >= dense_ids_.size()) return false;
        v = static_cast<float>(std::clamp(controller_->getParamNormalized(dense_ids_[dense]), 0.0, 1.0));
        return true;
    }

    // Section 0 is the component's state, section 1 a separate controller's
    // (empty for a single-component plugin). Replicas are copies of
    // instance 0, so its state is theirs.
    SaveResult save_state(std::vector<std::string>& sections, std::string& error) override {
        MemoryStream comp;
        if (inst_[0].component->getState(&comp) != Steinberg::kResultOk) {
            error = who_ + ": getState() refused";
            return SaveResult::Failed;
        }
        MemoryStream ctrl;
        if (controller_ && own_controller_ && controller_->getState(&ctrl) != Steinberg::kResultOk)
            ctrl = MemoryStream{};
        sections = {comp.bytes(), ctrl.bytes()};
        return SaveResult::Saved;
    }

    // Before the processing thread starts. The component of every replica,
    // then the controller told the component's state, then the controller's
    // own: the order VST3 hosts use when they load a project.
    bool restore_state(const std::vector<std::string>& sections, uint64_t, std::string& error) override {
        if (sections.empty()) return true;
        if (sections.size() > 2) {
            error = who_ + ": a VST3 state has two sections, not " + std::to_string(sections.size());
            return false;
        }
        for (Instance& i : inst_) {
            MemoryStream comp;
            comp.assign(sections[0]);
            if (i.component->setState(&comp) != Steinberg::kResultOk) {
                error = who_ + ": setState() refused the component state";
                return false;
            }
        }
        if (controller_) {
            MemoryStream comp;
            comp.assign(sections[0]);
            controller_->setComponentState(&comp);
            if (own_controller_ && sections.size() > 1 && !sections[1].empty()) {
                MemoryStream ctrl;
                ctrl.assign(sections[1]);
                if (controller_->setState(&ctrl) != Steinberg::kResultOk) {
                    error = who_ + ": the controller refused its state";
                    return false;
                }
            }
        }
        return true;
    }

    // A controller call: the main thread (brain/research/plugin-host-vst3.md).
    bool describe_value(uint32_t dense, float value, std::string& out) const override {
        if (dense >= dense_ids_.size() || !controller_) return Processor::describe_value(dense, value, out);
        Steinberg::Vst::String128 s{};
        if (controller_->getParamStringByValue(dense_ids_[dense], std::clamp(double(value), 0.0, 1.0), s) !=
            Steinberg::kResultOk)
            return Processor::describe_value(dense, value, out);
        out = utf8(s, 128);
        const std::string& units = info_.ports[dense_ports_[dense]].units;
        if (!out.empty() && !units.empty()) out += " " + units;
        return true;
    }

    // Units with a program list and a program-change parameter, through the
    // controller's IUnitInfo (ADR-0029 §1). The plugin's counts are clamped:
    // a program list of two billion is a plugin lying, not a menu.
    std::vector<FactoryProgram> factory_programs(std::size_t cap) const override {
        std::vector<FactoryProgram> out;
        if (!controller_ || program_params_.empty()) return out;
        V::IUnitInfo* units = query<V::IUnitInfo>(controller_, V::IUnitInfo_iid);
        if (!units) return out;
        const int32 n_units = std::clamp<int32>(units->getUnitCount(), 0, kMaxUnits);
        for (int32 u = 0; u < n_units && out.size() < cap; ++u) {
            V::UnitInfo ui{};
            if (units->getUnitInfo(u, ui) != Steinberg::kResultOk || ui.programListId == V::kNoProgramListId ||
                !program_param(ui.id))
                continue;
            const int32 count = program_count(units, ui.programListId);
            for (int32 k = 0; k < count && out.size() < cap; ++k) {
                V::String128 name{};
                std::string n;
                if (units->getProgramName(ui.programListId, k, name) == Steinberg::kResultOk) n = utf8(name, 128);
                if (n.empty()) n = "Program " + std::to_string(k + 1);
                out.push_back({ui.id, k, std::move(n)});
            }
        }
        units->release();
        return out;
    }

    // The controller first, as an editor's program menu would, then the
    // processor through the next block's parameter changes: the processor
    // is what getState() reads.
    bool select_program(int32_t unit, int32_t index, std::string& error) override {
        const ProgramParam* pp = program_param(unit);
        V::IUnitInfo* units = controller_ ? query<V::IUnitInfo>(controller_, V::IUnitInfo_iid) : nullptr;
        int32 count = 0;
        if (units && pp) {
            const int32 n_units = std::clamp<int32>(units->getUnitCount(), 0, kMaxUnits);
            for (int32 u = 0; u < n_units; ++u) {
                V::UnitInfo ui{};
                if (units->getUnitInfo(u, ui) == Steinberg::kResultOk && ui.id == unit &&
                    ui.programListId != V::kNoProgramListId) {
                    count = program_count(units, ui.programListId);
                    break;
                }
            }
        }
        if (units) units->release();
        if (!pp || index < 0 || index >= count) {
            error = who_ + " lists no program " + std::to_string(index) + " in unit " + std::to_string(unit);
            return false;
        }
        double v = controller_->plainParamToNormalized(pp->id, double(index));
        if (!std::isfinite(v))
            v = pp->step_count > 0 ? double(index) / double(pp->step_count) : count > 1 ? double(index) / (count - 1) : 0.0;
        v = std::clamp(v, 0.0, 1.0);
        controller_->setParamNormalized(pp->id, v);
        if (!set_param(pp->dense, float(v), 0)) {
            error = who_ + ": the program change could not be queued";
            return false;
        }
        return true;
    }

    bool is_program_change(uint32_t dense) const override {
        for (const ProgramParam& pp : program_params_)
            if (pp.dense == dense) return true;
        return false;
    }

    const PortInfo& param_port(uint32_t dense) const override { return info_.ports[dense_ports_[dense]]; }
    std::string param_key(uint32_t dense) const override { return std::to_string(dense_ids_[dense]); }
    std::string param_symbol(uint32_t dense) const override { return info_.ports[dense_ports_[dense]].symbol; }
    float param_default(uint32_t dense) const override { return info_.ports[dense_ports_[dense]].def; }
    int bypass_param() const noexcept SONORA_RT override { return bypass_dense_; }

    // The controller's view, attached into our toplevel as an X11 embed.
    // The frame is set before attached(): a Linux view asks it for the run
    // loop while it attaches.
    bool open_editor(EditorDisplay& display, EditorWindow& window, std::string& error) override {
        if (view_) {
            error = who_ + ": its editor is already open";
            return false;
        }
        if (!controller_) {
            error = who_ + " has no edit controller, so no editor";
            return false;
        }
        Steinberg::IPlugView* view = controller_->createView(V::ViewType::kEditor);
        if (!view) {
            error = who_ + " has no editor of its own";
            return false;
        }
        if (view->isPlatformTypeSupported(Steinberg::kPlatformTypeX11EmbedWindowID) != Steinberg::kResultTrue) {
            view->release();
            error = who_ + " has no X11 editor";
            return false;
        }
        frame_ = std::make_unique<PlugFrame>(display, window);
        frame_->set_view(view);
        view->setFrame(frame_.get());
        // A size it cannot give, or one no screen holds, is not trusted:
        // the window opens at a default and the editor may resize it.
        Steinberg::ViewRect r{};
        uint32_t w = 640, h = 480;
        if (view->getSize(&r) == Steinberg::kResultTrue && view_size_ok(r)) {
            w = uint32_t(r.getWidth());
            h = uint32_t(r.getHeight());
        }
        window.set_size(w, h, view->canResize() == Steinberg::kResultTrue);
        if (view->attached(reinterpret_cast<void*>(static_cast<uintptr_t>(window.native_handle())),
                           Steinberg::kPlatformTypeX11EmbedWindowID) != Steinberg::kResultTrue) {
            view->setFrame(nullptr);
            view->release();
            frame_.reset();
            error = who_ + " refused to attach its editor";
            return false;
        }
        view_ = view;
        return true;
    }

    void close_editor() override {
        if (!view_) return;
        view_->removed();
        view_->setFrame(nullptr);
        view_->release();
        view_ = nullptr;
        frame_.reset();
    }

    void editor_resized(uint32_t& width, uint32_t& height) override {
        if (!view_) return;
        Steinberg::ViewRect r(0, 0, int32(std::min<uint32_t>(width, kMaxViewSide)),
                              int32(std::min<uint32_t>(height, kMaxViewSide)));
        if (view_->canResize() != Steinberg::kResultTrue) {
            Steinberg::ViewRect keep{};
            if (view_->getSize(&keep) == Steinberg::kResultTrue && view_size_ok(keep)) {
                width = uint32_t(keep.getWidth());
                height = uint32_t(keep.getHeight());
            }
            return;
        }
        view_->checkSizeConstraint(&r);
        if (!view_size_ok(r)) return;
        view_->onSize(&r);
        width = uint32_t(r.getWidth());
        height = uint32_t(r.getHeight());
    }

private:
    struct Instance {
        V::IComponent* component = nullptr;
        V::IAudioProcessor* processor = nullptr;
        bool active = false, processing = false;
        std::vector<V::AudioBusBuffers> in_bus, out_bus;
        // Per bus: the declared channels, then kSpareChannels trap pointers.
        std::vector<std::vector<float*>> in_ptrs, out_ptrs;
        // Per bus: the arrangement read back after negotiation.
        std::vector<V::SpeakerArrangement> in_arr, out_arr;
        V::ProcessData data{};
    };

    struct ProgramParam {
        V::UnitID unit;
        V::ParamID id;
        uint32_t dense;
        int32 step_count;
    };
    static constexpr int32 kMaxUnits = 1024;
    static constexpr int32 kMaxProgramLists = 1024;
    static constexpr int32 kMaxPrograms = 4096;

    const ProgramParam* program_param(V::UnitID unit) const {
        for (const ProgramParam& pp : program_params_)
            if (pp.unit == unit) return &pp;
        return nullptr;
    }

    static int32 program_count(V::IUnitInfo* units, V::ProgramListID list) {
        const int32 n = std::clamp<int32>(units->getProgramListCount(), 0, kMaxProgramLists);
        for (int32 l = 0; l < n; ++l) {
            V::ProgramListInfo li{};
            if (units->getProgramListInfo(l, li) == Steinberg::kResultOk && li.id == list)
                return std::clamp<int32>(li.programCount, 0, kMaxPrograms);
        }
        return 0;
    }

    bool main_bus(V::BusDirection d) {
        V::BusInfo bi{};
        return inst_[0].component->getBusInfo(V::kAudio, d, 0, bi) == Steinberg::kResultOk &&
               bi.busType == V::kMain;
    }

    bool add_instance(ChainError& error) {
        void* obj = nullptr;
        if (module_.factory->createInstance(cls_.cid, V::IComponent_iid, &obj) != Steinberg::kResultOk ||
            !obj) {
            error.reason = Refusal::InstantiateFailed;
            error.message = who_ + " failed to instantiate";
            return false;
        }
        Instance i;
        i.component = static_cast<V::IComponent*>(obj);
        if (i.component->initialize(&context_.app) != Steinberg::kResultOk) {
            i.component->release();
            error.reason = Refusal::InstantiateFailed;
            error.message = who_ + " failed to initialise";
            return false;
        }
        i.processor = query<V::IAudioProcessor>(i.component, V::IAudioProcessor_iid);
        if (!i.processor) {
            i.component->terminate();
            i.component->release();
            error.reason = Refusal::UnsupportedFeature;
            error.message = who_ + " is not an IAudioProcessor";
            return false;
        }
        inst_.push_back(i);
        if (i.processor->canProcessSampleSize(V::kSample32) != Steinberg::kResultOk) {
            error.reason = Refusal::UnsupportedFeature;
            error.message = who_ + " cannot process 32-bit float";
            return false;
        }
        return true;
    }

    // Single-component plugins are their own controller; otherwise the
    // controller class is created, connected and told the component's state.
    // A plugin without a controller still runs; it has no parameters here.
    void open_controller() {
        V::IComponent* c = inst_[0].component;
        controller_ = query<V::IEditController>(c, V::IEditController_iid);
        if (!controller_) {
            TUID ccid{};
            void* obj = nullptr;
            if (c->getControllerClassId(ccid) != Steinberg::kResultOk) return;
            if (module_.factory->createInstance(ccid, V::IEditController_iid, &obj) != Steinberg::kResultOk ||
                !obj)
                return;
            controller_ = static_cast<V::IEditController*>(obj);
            if (controller_->initialize(&context_.app) != Steinberg::kResultOk) {
                controller_->release();
                controller_ = nullptr;
                return;
            }
            own_controller_ = true;
            comp_cp_ = query<V::IConnectionPoint>(c, V::IConnectionPoint_iid);
            ctrl_cp_ = query<V::IConnectionPoint>(controller_, V::IConnectionPoint_iid);
            if (comp_cp_ && ctrl_cp_) {
                comp_cp_->connect(ctrl_cp_);
                ctrl_cp_->connect(comp_cp_);
            }
            MemoryStream state;
            if (c->getState(&state) == Steinberg::kResultOk) {
                state.seek(0, Steinberg::IBStream::kIBSeekSet, nullptr);
                controller_->setComponentState(&state);
            }
        }
        controller_->setComponentHandler(&handler_);
    }

    bool negotiate_one(Instance& i, uint32_t channels) { return negotiate_one(i, channels, channels); }

    bool negotiate_one(Instance& i, uint32_t channels, uint32_t out_channels) {
        const V::SpeakerArrangement want = arrangement_for(channels);
        const V::SpeakerArrangement want_out = arrangement_for(out_channels);
        if (!want || !want_out) return false;
        std::vector<V::SpeakerArrangement> ins(static_cast<std::size_t>(n_in_)),
            outs(static_cast<std::size_t>(n_out_));
        for (int32 b = 0; b < n_in_; ++b) i.processor->getBusArrangement(V::kInput, b, ins[std::size_t(b)]);
        for (int32 b = 0; b < n_out_; ++b) i.processor->getBusArrangement(V::kOutput, b, outs[std::size_t(b)]);
        ins[0] = want;
        outs[0] = want_out;
        i.processor->setBusArrangements(ins.data(), n_in_, outs.data(), n_out_);
        read_arrangements(i);
        return i.in_arr[0] == want && i.out_arr[0] == want_out;
    }

    void read_arrangements(Instance& i) {
        i.in_arr.assign(static_cast<std::size_t>(n_in_), 0);
        i.out_arr.assign(static_cast<std::size_t>(n_out_), 0);
        for (int32 b = 0; b < n_in_; ++b) i.processor->getBusArrangement(V::kInput, b, i.in_arr[std::size_t(b)]);
        for (int32 b = 0; b < n_out_; ++b)
            i.processor->getBusArrangement(V::kOutput, b, i.out_arr[std::size_t(b)]);
    }

    Vst3HostContext& context_;
    Vst3Module& module_;
    const Vst3Module::Class& cls_;
    std::string who_;
    std::vector<Instance> inst_;
    V::IEditController* controller_ = nullptr;
    bool own_controller_ = false;
    V::IConnectionPoint* comp_cp_ = nullptr;
    V::IConnectionPoint* ctrl_cp_ = nullptr;
    std::atomic<bool> latency_dirty_{false};
    ComponentHandler handler_;
    ParamChanges in_changes_, out_changes_;
    EventList in_events_, out_events_;
    V::ProcessContext ctx_{};
    double rate_ = 48000.0;
    int32 n_in_ = 0, n_out_ = 0;
    uint32_t replicas_ = 1, max_frames_ = 0;
    int32 key_bus_ = -1;  // the first aux input bus, if any
    bool keyed_ = false;  // it reads the chain's key channels
    std::vector<std::vector<float>> aux_in_, aux_out_;
    std::vector<float> trap_;
    // The dense parameter list: writable ParamIDs in controller order, where
    // each sits in info_.ports, and (ParamID, dense) sorted for "#id".
    std::vector<uint32_t> dense_ids_;
    std::vector<std::size_t> dense_ports_;
    std::vector<std::pair<uint32_t, uint32_t>> by_id_;
    int bypass_dense_ = -1;  // the kIsBypass parameter, if any
    std::vector<ProgramParam> program_params_;  // writable kIsProgramChange ones, one per unit
    static constexpr int32 kOutputQueues = 256;
    std::atomic<uint32_t> latency_{0};  // written by the main thread, read by the processing one
    // The open editor, main thread only.
    Steinberg::IPlugView* view_ = nullptr;
    std::unique_ptr<PlugFrame> frame_;
};

}  // namespace

std::unique_ptr<Processor> Vst3World::instantiate(const std::string& id, const ChainConfig& config,
                                                  const std::vector<float*>& in,
                                                  const std::vector<float*>& out,
                                                  const std::vector<float*>& key,
                                                  ChainError& error) {
    int ci = -1;
    Vst3Module* m = module_for(id, ci, error);
    if (!m) return nullptr;
    // The plugin pulls the insert's telemetry block while it is created (loader.h).
    TelemetryOffer telemetry(config.telemetry);
    auto p = std::make_unique<Vst3Processor>(*context_, *m, m->classes[std::size_t(ci)]);
    if (!p->open(error) || !p->negotiate(config.channels, config.out_channels, error) ||
        !p->start(config, &in, &out, &key, error))
        return nullptr;
    p->begin_processing();
    return p;
}

bool Vst3World::describe(const std::string& id, PluginInfo& out, ChainError& error) {
    int ci = -1;
    Vst3Module* m = module_for(id, ci, error);
    if (!m) return false;
    Vst3Processor p(*context_, *m, m->classes[std::size_t(ci)]);
    ChainConfig cfg;
    if (!p.open(error) || !p.start(cfg, nullptr, nullptr, nullptr, error)) return false;
    p.settle(cfg.block_frames);
    out = p.info();
    return true;
}

bool Vst3World::describe_bundle(const std::string& bundle,
                                const std::function<void(const PluginInfo&)>& each, std::string& error) {
    Vst3Module* m = load(bundle, error);
    if (!m) return false;
    for (const Vst3Module::Class& c : m->classes) {
        if (c.category != kVstAudioEffectClass) continue;
        PluginInfo info;
        {
            Vst3Processor p(*context_, *m, c);
            ChainError err;
            ChainConfig cfg;
            if (p.open(err) && p.start(cfg, nullptr, nullptr, nullptr, err)) {
                p.settle(cfg.block_frames);
                info = p.info();
            } else {
                info = p.info();
                info.format = "vst3";
                info.uri = c.id;
                info.name = c.name;
                info.missing_features.push_back(err.message);
            }
        }
        each(info);
    }
    return true;
}

}  // namespace sonora::plugin_host
