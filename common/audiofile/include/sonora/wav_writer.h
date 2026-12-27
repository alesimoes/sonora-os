// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <utility>

namespace sonora {

// Broadcast Wave (BWF) writer. Writes a bext chunk so the file carries its
// own timecode origin, which is what every other DAW reads on import.
//
// All writes happen on the disk thread, never on the audio callback.
class WavWriter {
public:
    enum class Format { Int24, Float32 };

    // Fills `out` with the local wall-clock time, or returns false if there
    // is none to give.
    using LocalClock = bool (*)(std::tm& out);

    // The largest RIFF ckSize a plain WAV can state. A take that would grow
    // past it becomes RF64 (EBU Tech 3306) in place: every file reserves a
    // JUNK chunk for ds64, and write() turns it into one, on the disk
    // thread, just before the first frame that does not fit.
    static constexpr uint64_t kRiffSizeLimit = 0xFFFFFFFFu;

    WavWriter() = default;
    ~WavWriter();

    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;

    // time_reference is the sample position of the first frame relative to
    // midnight, as BWF defines it. Fails, leaving it untouched, if `path`
    // already exists; errno is then EEXIST. Fails too, leaving no file, if
    // the header cannot be written to disk. On any failure errno says why.
    bool open(const std::string& path, uint32_t sample_rate, uint16_t channels,
              Format format, uint64_t time_reference);

    // Writes interleaved float frames, converting to the on-disk format, and
    // hands them to the OS before returning: the stream is unbuffered, so
    // frames_written() never counts a frame the OS has not taken.
    // Returns false and marks the take failed when the frames cannot all be
    // written: the file then ends at the last whole frame that was, and
    // every later call writes nothing until the next open().
    bool write(const float* interleaved, std::size_t frames);

    // Makes the take so far survive the engine dying: patches the sizes
    // (and a time_reference set since open()) to the frames written, then
    // syncs the file to the medium through common/platform, and on the
    // first call its folder, so the file itself is found after a power cut.
    // A reader then opens a valid file of that length while the take goes
    // on; recover_take() adds whatever reached the file after it. The header
    // counts no pad byte, which close() adds: it describes the file as it
    // is. Blocks on the device; same thread as write(). False, doing
    // nothing, if no take is open or it has failed; false, marking the take
    // failed, if the disk reports the data could not be kept.
    bool checkpoint();

    // Hands anything still in stdio to the OS, without a sync: a kill -9
    // after it loses none of it, a power cut may. write() leaves nothing
    // there on an unbuffered stream, so this is cheap, and the disk thread
    // calls it every pass. Same thread as write(). False, doing nothing, if
    // no take is open or it has failed; false, marking the take failed, if
    // the write fails.
    bool flush();

    // Patches the RIFF/data sizes, pads an odd data chunk, and closes. Safe
    // to call twice. On a failed take the sizes count only the whole frames
    // the file holds, measured on disk, and never more than were written; a
    // pad the disk refuses costs the last frame instead, and fails the take.
    // frames_written() then says what the header says.
    bool close();

    // Replaces the time_reference given to open(); close() writes it. For an
    // origin known only once the first frame has been recorded, which is
    // after the file had to be opened. Same thread as write() and close().
    void set_time_reference(uint64_t time_reference) {
        time_reference_ = time_reference;
        patch_time_reference_ = true;
    }

    // Where OriginationDate and OriginationTime come from. The default reads
    // the system's local time. Set before open().
    void set_clock(LocalClock clock) { clock_ = clock; }

    // The bext Description (EBU Tech 3285 §2.3): what a take says about
    // itself, for recovery and other DAWs' browsers. Bytes past the field's
    // 256 are dropped. Kept for every later open() until replaced. Set
    // before open().
    void set_description(std::string description) { description_ = std::move(description); }

    // Tests lower this to reach the switch to RF64 (or the stop, if RF64 is
    // not allowed) without writing 4 GiB; it cannot be raised past
    // kRiffSizeLimit. Set before open().
    void set_riff_size_limit(uint64_t bytes);

    // Default true. False keeps a plain WAV: the take then stops at the
    // limit with a failure instead of becoming RF64. Set before open().
    void set_rf64_allowed(bool allowed) { rf64_allowed_ = allowed; }

    bool is_rf64() const { return rf64_; }

    // Whether this take has failed, and why. Safe to ask from another thread
    // while the take runs; failure() is settled once failed() is true, and
    // stays until the next open().
    bool failed() const { return failed_.load(std::memory_order_acquire); }
    const std::string& failure() const { return failure_; }

    bool is_open() const { return file_ != nullptr; }
    uint64_t frames_written() const { return frames_written_; }
    // The last open()'s: what one frame given to write() holds.
    uint16_t channels() const { return channels_; }
    const std::string& path() const { return path_; }

    using SyncData = bool (*)(std::FILE* f);

private:
    // Only a test defines it, to reach set_sync().
    friend struct WavWriterTestAccess;
    // Replaces platform::sync_data() in checkpoint(), to stand in for a
    // disk that fails or is slow. Null restores it. Same thread as
    // checkpoint().
    void set_sync(SyncData sync) { sync_ = sync; }

    bool write_header(uint32_t sample_rate, uint16_t channels,
                      uint64_t time_reference);
    // Writes the RIFF and data sizes and a pending time_reference in place.
    void patch_sizes(uint64_t riff_bytes, uint64_t data_bytes);
    // Turns the reserved JUNK chunk into ds64 and the headers into RF64's.
    // Marks the take failed, returning false, if the disk refuses.
    bool convert_to_rf64();
    void fail(const char* why);
    uint32_t bytes_per_frame() const;

    std::FILE* file_ = nullptr;
    std::string path_;
    Format format_ = Format::Int24;
    uint16_t channels_ = 0;
    uint64_t frames_written_ = 0;
    long data_size_offset_ = 0;
    long riff_size_offset_ = 0;
    long time_reference_offset_ = 0;
    uint64_t time_reference_ = 0;
    bool patch_time_reference_ = false;
    bool folder_synced_ = false;
    bool rf64_ = false;
    bool rf64_allowed_ = true;
    LocalClock clock_ = nullptr;
    SyncData sync_ = nullptr;
    uint64_t riff_size_limit_ = kRiffSizeLimit;
    std::string description_;
    std::string failure_;
    std::atomic<bool> failed_{false};
};

}  // namespace sonora
