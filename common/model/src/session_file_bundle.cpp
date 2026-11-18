#include "session_file_internal.h"

namespace sonora::model {

using namespace sfio;

namespace {

// "SNRLOAD" and the bundle's own version, 1. Then, little-endian: the
// session file's length (u64) and bytes, the number of sequence files
// (u32), and each one's length (u64) and bytes. A file is named by its
// hash, so the bundle carries no names.
constexpr char kBundleMagic[8] = {'S', 'N', 'R', 'L', 'O', 'A', 'D', '\x01'};

void put_u64(std::string& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>(v >> (8 * i)));
}

void put_u32(std::string& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i)));
}

bool get_le(std::string_view in, std::size_t& at, int bytes, std::uint64_t& out) {
    if (in.size() - at < static_cast<std::size_t>(bytes)) return false;
    out = 0;
    for (int i = 0; i < bytes; ++i) {
        out |= static_cast<std::uint64_t>(static_cast<unsigned char>(in[at + i])) << (8 * i);
    }
    at += static_cast<std::size_t>(bytes);
    return true;
}

class BundleSource : public SequenceSource {
public:
    void add(std::string_view bytes) { files_[midi_sequence_file(sha256_hex(bytes))] = bytes; }
    bool read(const std::string& file, std::string& bytes, std::string& why) override {
        const auto it = files_.find(file);
        if (it == files_.end()) {
            why = "the interface did not send it: its file was missing there too";
            return false;
        }
        bytes.assign(it->second.data(), it->second.size());
        return true;
    }

private:
    std::unordered_map<std::string, std::string_view> files_;
};

}  // namespace

bool encode_session_bundle(const Snapshot& s, const WriteInfo& info, std::string& out,
                           std::string& error, SequenceDigests* digests) {
    SequenceDigests local;
    if (digests == nullptr) digests = &local;
    std::string session;
    if (!serialize(s, info, session, error, digests)) return false;
    std::vector<NamedSequence> named = named_sequences(s, *digests);
    std::uint32_t count = 0;
    for (const NamedSequence& n : named) count += n.data->missing ? 0 : 1;
    out.assign(kBundleMagic, sizeof kBundleMagic);
    put_u64(out, session.size());
    out += session;
    put_u32(out, count);
    for (NamedSequence& n : named) {
        if (n.data->missing) continue;
        if (n.encoded.empty()) n.encoded = encode_sequence(*n.data);
        put_u64(out, n.encoded.size());
        out += n.encoded;
    }
    return true;
}

bool decode_session_bundle(std::string_view bytes, Loaded& out, LoadError& error) {
    if (bytes.size() < sizeof kBundleMagic ||
        std::memcmp(bytes.data(), kBundleMagic, sizeof kBundleMagic) != 0) {
        return deserialize(bytes, out, error);
    }
    error = LoadError{};
    std::size_t at = sizeof kBundleMagic;
    std::uint64_t length = 0, count = 0;
    if (!get_le(bytes, at, 8, length) || length > bytes.size() - at) {
        error.message = "session bundle: the session file is cut short";
        return false;
    }
    const std::string_view session = bytes.substr(at, static_cast<std::size_t>(length));
    at += static_cast<std::size_t>(length);
    if (!get_le(bytes, at, 4, count) || count > (bytes.size() - at) / 8) {
        error.message = "session bundle: the sequence count is cut short or too large";
        return false;
    }
    BundleSource source;
    for (std::uint64_t i = 0; i < count; ++i) {
        if (!get_le(bytes, at, 8, length) || length > bytes.size() - at) {
            error.message = "session bundle: sequence file " + std::to_string(i) + " is cut short";
            return false;
        }
        source.add(bytes.substr(at, static_cast<std::size_t>(length)));
        at += static_cast<std::size_t>(length);
    }
    if (at != bytes.size()) {
        error.message = "session bundle: bytes after the last sequence file";
        return false;
    }
    return deserialize(session, out, error, &source);
}

// --- a Load in parts (ADR-0015 §4) -------------------------------------------

namespace {

// "SNRLIDX" and its version, 1, then the number of sequences (u32) and how
// many chunks of the table each holds (u64 each), in table order; the bare
// session file is the rest.
constexpr char kLoadIndexMagic[8] = {'S', 'N', 'R', 'L', 'I', 'D', 'X', '\x01'};

}  // namespace

bool encode_load_parts(const Snapshot& s, const WriteInfo& info, std::string& load,
                       std::vector<std::string>& parts, std::string& error,
                       SequenceDigests* digests, std::size_t max_part_bytes) {
    SequenceDigests local;
    if (digests == nullptr) digests = &local;
    std::string session;
    if (!serialize(s, info, session, error, digests)) return false;
    const std::vector<NamedSequence> named = named_sequences(s, *digests);
    std::vector<const MidiChunk*> table;
    std::string index;
    std::uint32_t sequences = 0;
    for (const NamedSequence& n : named) {
        if (n.data->missing) continue;
        std::uint64_t chunks = 0;
        for (const MidiSpineNode& node : n.data->spine()) {
            for (const MidiSpineEntry& e : node.leaf->chunks) {
                table.push_back(e.chunk.get());
                ++chunks;
            }
        }
        put_u64(index, chunks);
        ++sequences;
    }
    std::vector<std::string> out;
    if (!encode_chunk_parts(table, max_part_bytes, out, error)) return false;
    std::string bytes(kLoadIndexMagic, sizeof kLoadIndexMagic);
    put_u32(bytes, sequences);
    bytes += index;
    bytes += session;
    load = std::move(bytes);
    parts = std::move(out);
    return true;
}

bool is_load_in_parts(std::string_view load) {
    return load.size() >= sizeof kLoadIndexMagic &&
           std::memcmp(load.data(), kLoadIndexMagic, sizeof kLoadIndexMagic) == 0;
}

LoadParts::LoadParts(std::uint64_t max_entries) : max_entries_(max_entries) {}

bool LoadParts::add(std::string_view part, std::string& why) {
    const std::size_t before = table_.size();
    std::string error;
    // Leaves the table as it was when it fails.
    if (!decode_chunk_part(part, table_, error)) {
        why = "a part of the session's MIDI: " + error;
        return false;
    }
    std::uint64_t entries = entries_;
    for (std::size_t i = before; i < table_.size(); ++i) entries += table_[i]->data.entries();
    if (entries > max_entries_) {
        table_.resize(before);
        why = "the session's MIDI holds more than this engine's midi_max_entries of " +
              std::to_string(max_entries_) + " notes and events; raise the setting to open it";
        return false;
    }
    entries_ = entries;
    return true;
}

bool LoadParts::open(std::string_view load, std::string_view& session_file, std::string& why) {
    if (!is_load_in_parts(load)) {
        why = "the Load after its parts carries no index of them";
        return false;
    }
    std::size_t at = sizeof kLoadIndexMagic;
    std::uint64_t count = 0;
    if (!get_le(load, at, 4, count) || count > (load.size() - at) / 8) {
        why = "the Load's index is cut short";
        return false;
    }
    std::vector<std::uint64_t> sizes(static_cast<std::size_t>(count));
    std::uint64_t named = 0;
    for (std::uint64_t& n : sizes) {
        get_le(load, at, 8, n);
        if (n > table_.size() - named) {
            why = "the Load's index names more chunks than its parts brought (" +
                  std::to_string(table_.size()) + ")";
            return false;
        }
        named += n;
    }
    if (named != table_.size()) {
        why = "the Load's index names " + std::to_string(named) + " chunks and its parts brought " +
              std::to_string(table_.size());
        return false;
    }
    std::size_t next = 0;
    for (std::size_t s = 0; s < sizes.size(); ++s) {
        const std::size_t end = next + static_cast<std::size_t>(sizes[s]);
        std::vector<std::shared_ptr<const MidiSpineLeaf>> leaves;
        while (next < end) {
            const std::int64_t leaf = table_[next]->index / kMidiLeafChunks;
            std::vector<std::shared_ptr<const MidiChunk>> in_leaf;
            while (next < end && table_[next]->index / kMidiLeafChunks == leaf) {
                in_leaf.push_back(std::move(table_[next++]));
            }
            std::shared_ptr<const MidiSpineLeaf> l;
            if (!MidiSequence::make_leaf(std::move(in_leaf), l, why)) {
                why = "sequence " + std::to_string(s) + " of the Load: " + why;
                return false;
            }
            leaves.push_back(std::move(l));
        }
        auto seq = std::make_shared<MidiSequence>();
        std::string where;
        if (!MidiSequence::from_leaves(std::move(leaves), *seq, why)) {
            why = "sequence " + std::to_string(s) + " of the Load: " + why;
            return false;
        }
        why = detail::sequence_problem(*seq, where);
        if (!why.empty()) {
            why = "sequence " + std::to_string(s) + " of the Load: " + where + ": " + why;
            return false;
        }
        // Its name is the hash of the file it would be, as a bundle's is.
        const std::string bytes = encode_sequence(*seq);
        files_.emplace(sha256_hex(bytes), File{bytes.size(), std::move(seq)});
    }
    table_.clear();
    table_.shrink_to_fit();
    session_file = load.substr(at);
    return true;
}

bool LoadParts::read(const std::string&, std::string&, std::string& why) {
    why = "the interface did not send it: its file was missing there too";
    return false;
}

std::shared_ptr<const MidiSequence> LoadParts::decoded(const std::string& sha256,
                                                       std::uint64_t& bytes) {
    const auto it = files_.find(sha256);
    if (it == files_.end()) return nullptr;
    bytes = it->second.bytes;
    return it->second.seq;
}

}  // namespace sonora::model
