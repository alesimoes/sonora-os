// SPDX-License-Identifier: GPL-3.0-or-later
//
// --proof-file: the reset proofs of a processor whose signal memory is in
// its file. The amp's proofs run with a small test network loaded over its
// built-in capture (they were written when the amp with no capture was a
// gain at 48 kHz, where a burst leaves nothing for reset() to clear and "the
// burst left state" cannot be shown). The proofs load it first, through the
// host's own door (LV2 state restore, VST3 setState), and run kProofWarmUp
// blocks of silence so the hand-over to the audio thread (a fade out, the
// swap, a fade in: amp.h) is over before the burst.
//
// One thing changes in what is compared. A file loaded into a running
// instance is cross-faded in, and the network then holds what the silence
// left in it; an instance reset later holds the state reset() makes. So the
// reference ("fresh") instance of a proof is reset too, after the same
// warm-up and with no burst: the comparison is "reset after a burst" against
// "reset after silence", bit for bit, and the instance that is not reset
// still has to differ.
#pragma once

#include <cstring>
#include <string>

#include "driver_lv2_state.h"
#include "driver_vst3.h"

namespace bundle_driver {

// 32 blocks of at least 128 frames: 85 ms, over the amp's two 4 ms fades
// and the settle between them.
constexpr int kProofWarmUp = 32;

inline bool proof_file_wanted() { return !g_proof_file.empty(); }

// LV2: the state names the file by its absolute path (no mapPath feature is
// given, so the plugin takes the string as it is).
inline bool lv2_load_proof_file(Lv2Instance& in) {
    if (in.desc->extension_data == nullptr || g_uri.empty()) return false;
    const auto* state_if = static_cast<const LV2_State_Interface*>(in.desc->extension_data(LV2_STATE__interface));
    if (state_if == nullptr || state_if->restore == nullptr) return false;
    StateStore saved;
    saved.entries[UridMap::map(&in.urids, (g_uri + "#" + g_slot_id).c_str())] = {
        g_proof_file, UridMap::map(&in.urids, LV2_ATOM__Path)};
    const LV2_Feature* const none[] = {nullptr};
    return state_if->restore(in.h, StateStore::retrieve, &saved, 0, none) == LV2_STATE_SUCCESS;
}

// VST3: a component state as DPF writes it (DistrhoPluginVST3.cpp getState):
// null-terminated strings, the states between two markers as key, value,
// and 0xfe at the end.
struct ChunkStream {
    const v3_bstream_cpp* vt;
    std::string bytes;
    std::size_t at = 0;
};

inline v3_result V3_API chunk_read(void* self, void* buffer, int32_t wanted, int32_t* got) {
    ChunkStream* s = static_cast<ChunkStream*>(self);
    const std::size_t n = std::min(static_cast<std::size_t>(wanted < 0 ? 0 : wanted), s->bytes.size() - s->at);
    std::memcpy(buffer, s->bytes.data() + s->at, n);
    s->at += n;
    if (got != nullptr) *got = static_cast<int32_t>(n);
    return V3_OK;
}
inline v3_result V3_API chunk_write(void*, void*, int32_t, int32_t*) { return V3_NOT_IMPLEMENTED; }
inline v3_result V3_API chunk_seek(void*, int64_t, int32_t, int64_t*) { return V3_NOT_IMPLEMENTED; }
inline v3_result V3_API chunk_tell(void* self, int64_t* pos) {
    if (pos != nullptr) *pos = static_cast<int64_t>(static_cast<ChunkStream*>(self)->at);
    return V3_OK;
}
inline v3_bstream_cpp make_chunk_vt() {
    v3_bstream_cpp vt{};
    vt.query_interface = no_interface;
    vt.ref = static_ref;
    vt.unref = static_ref;
    vt.stream.read = chunk_read;
    vt.stream.write = chunk_write;
    vt.stream.seek = chunk_seek;
    vt.stream.tell = chunk_tell;
    return vt;
}
inline const v3_bstream_cpp kChunkVt = make_chunk_vt();

inline bool vst3_load_proof_file(Vst3& p) {
    ChunkStream s{&kChunkVt, {}, 0};
    for (const std::string& part : {std::string("__dpf_state_begin__"), g_slot_id, g_proof_file,
                                    std::string("__dpf_state_end__")}) {
        s.bytes += part;
        s.bytes.push_back('\0');
    }
    s.bytes.push_back('\xfe');
    return v3_cpp_obj(p.comp)->set_state(p.comp, reinterpret_cast<v3_bstream**>(&s)) == V3_OK;
}

}  // namespace bundle_driver
