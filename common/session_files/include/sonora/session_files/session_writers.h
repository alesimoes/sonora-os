// SPDX-License-Identifier: GPL-3.0-or-later
//
// Writers into a session's "Audio Files/" or "Rendered/" that are not the
// engine (ADR-0358 §3, update of 2026-12-07). Import Session Data, a paste
// from another session, Import Audio and Split to Stems write files there
// from the interface's process, one by one, and name them with AddSource
// only once every file is in place. Until then the engine sees files no
// session names, so Remove Unused Audio must not scan or move anything.
//
// A writer holds a SessionWriterMark from before its first file until its
// sources are applied or its files deleted. The mark is an OS advisory lock
// (platform::FolderLock) on a folder of its own under
// "<session>/.sonora-writers/", so a writer that dies, however it dies,
// releases it with no cleanup: a folder left behind is free to lock and
// counts for nothing.
//
// The engine holds a SessionWritersGate around a scan or a remove: the lock
// on ".sonora-writers/" itself, then a look for a held writer. A writer
// takes its mark first, then looks for the gate. Each side publishes before
// it looks, so either the engine sees the writer or the writer sees the
// engine, and whichever sees the other backs off. No contract change: both
// sides only touch the folder.
//
// Where the platform has no file lock (FolderLock claims no exclusion) the
// marks exclude nothing, as the engine's own folder lock does not there.
//
// The control thread's and the interface's workers'. Never the audio
// thread: it creates folders and takes locks on the medium.
#pragma once

#include <memory>
#include <string>

namespace sonora::platform {
class FolderLock;
}

namespace sonora::session_files {

// The folder under a session that holds one folder per writer.
inline constexpr const char* kSessionWritersDir = ".sonora-writers";

class SessionWriterMark {
public:
    SessionWriterMark();
    ~SessionWriterMark();
    SessionWriterMark(const SessionWriterMark&) = delete;
    SessionWriterMark& operator=(const SessionWriterMark&) = delete;

    // Registers a writer into `session_folder`. False, with `why` in the
    // operator's words, when Remove Unused Audio is working on the session
    // or the mark could not be made; then nothing is held and nothing may
    // be written. A mark already held stays held.
    bool begin(const std::string& session_folder, std::string& why);
    // Releases the mark and removes its folder. Safe to call twice.
    void end();
    bool held() const;

private:
    std::unique_ptr<platform::FolderLock> lock_;
    std::string dir_;
};

class SessionWritersGate {
public:
    SessionWritersGate();
    ~SessionWritersGate();
    SessionWritersGate(const SessionWritersGate&) = delete;
    SessionWritersGate& operator=(const SessionWritersGate&) = delete;

    // True, holding the gate until destroyed, when no writer holds a mark
    // in `session_folder`. False when one does, when a writer is looking
    // for the gate at this moment, or when ".sonora-writers/" cannot be made
    // (the session cannot be told safe then). Folders of writers that are
    // gone are removed on the way.
    bool acquire(const std::string& session_folder);

private:
    std::unique_ptr<platform::FolderLock> lock_;
};

}  // namespace sonora::session_files
