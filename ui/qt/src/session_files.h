// SPDX-License-Identifier: GPL-3.0-or-later
//
// Session files on disk, as File > Save and Open in the interface see them.
//
// The interface reads and never writes: File > Save hands the bytes to the
// engine, whose saver thread writes the session folder (ModelAction::Save,
// ADR-0015 update of 2026-10-25), so only the engine writes or deletes in a
// session's "MIDI Sequences/". File > Open reads the session file and the
// sequence files it names here, because the engine reads nothing from the
// interface's folder (ModelAction::Load carries the bytes, and the file's
// path only so the engine records into its folder, ADR-0018 §2).
//
// The layout is the spec's: <dir>/<Name>/<Name>.sonora, one folder per
// session, all under one sessions folder. The interface lists that folder,
// and what was opened from elsewhere (session_listing.h).
#pragma once

#include <QString>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/model/session_file.h"
#include "sonora/model/session_template.h"

namespace sonora::ui {

// $SONORA_SESSIONS_DIR, else ~/Sessions: /home is what the persistence
// partition keeps across boots (ADR-0005).
QString default_sessions_dir();

// Where session templates are kept (ADR-0030 §4): $SONORA_TEMPLATES_DIR,
// else $XDG_DATA_HOME/sonora/Session Templates (~/.local/share/...). Apart
// from the sessions folder, so Open never lists a template. The layout is
// the sessions folder's, <dir>/<Name>/<Name>.sonora, so list_sessions()
// lists them.
QString default_templates_dir();

// Why `name` cannot name a session folder, or empty when it can. Refused
// rather than rewritten, so the folder is called what the session is.
std::string session_name_problem(const QString& name);

// Windows refuses a path past MAX_PATH (260 with its terminator), and a save
// writes <root>/<name>/<name>.sonora.tmp first. Why that would not fit, or
// empty: always empty where the filesystem has no such limit.
std::string session_path_problem(const QString& root, const QString& name);

// <dir>/<name>/<name>.sonora
QString session_file_path(const QString& dir, const QString& name);

// The first of "name", "name 2", "name 3".. with no folder in `dir`.
QString unused_session_name(const QString& dir, const QString& name);

struct SessionEntry {
    QString name;  // the folder's name
    QString file;  // its .sonora file
};

// Every <dir>/<Name>/<Name>.sonora, sorted by name. A folder without its
// session file is not listed.
std::vector<SessionEntry> list_sessions(const QString& dir);

// Whether `path` is a link of any kind (a symlink, or a junction on
// Windows), read afresh from the disk on every call, never from a cache.
bool is_link(const QString& path);

// The templates under `dir` as the browser lists them (ADR-0146): one
// category level, each template's declared format version, and nothing
// reached through a link, so Rename and Delete never leave the folder.
std::vector<model::TemplateInfo> list_session_templates(const QString& dir);

// Any audio in `folder`, links not followed, extension in any case: a
// template has none, so a folder that has some is a session misplaced.
bool holds_audio(const QString& folder);

// Deletes the template folder `folder`. It is first renamed to a hidden
// name beside it, so the template leaves the list whole or not at all;
// then removed without following a link (each folder re-checked as it is
// entered), read-only entries made writable, stopping at the first entry
// that will not go. On failure `why` names that entry and where the rest
// is; when the rename itself fails nothing has changed.
bool remove_template_folder(const QString& folder, std::string& why);

struct RecordingEntry {
    QString name;      // the folder's name
    QString folder;    // its path
    QString autosave;  // the engine's autosave of it, empty when there is none
};

// Every folder of `dir` with no session file of any name and either a take
// in its "Audio Files/" or an autosave, sorted by name: an untitled session
// the engine had when it stopped, or a Save As cut short (ADR-0018 §3, §5).
std::vector<RecordingEntry> list_unsaved_recordings(const QString& dir);

// Reads and parses `file`, and each sequence file it names from its
// session folder's "MIDI Sequences/". On failure `why` says where in the
// file. A sequence file that is not there or does not verify is not a
// failure: it is in `out.missing_sequences` (ADR-0015 O2).
bool read_session_file(const QString& file, std::string& bytes, model::Loaded& out,
                       std::string& why);

// The session folder of a session file: its own folder, or, for a file in
// "Session File Backups/", the folder above it.
QString session_folder_of(const QString& file);

// Whether `file` is in a "Session File Backups/": something to open and
// save elsewhere, never the session's own file.
bool is_backup_file(const QString& file);

// The engine's autosave of `file`'s session: "<folder>/Session File
// Backups/<session stem>.autosave.sonora" (common/session_files'
// autosave_file_of(), the same rule).
QString autosave_file_of(const QString& file);

// Whether that autosave is there and newer than the file just opened, whose
// save_generation is `generation` (session-format.md, "Autosave": offered,
// never applied silently). False for one written before the file, and for
// the autosave itself.
bool newer_autosave(const QString& file, uint64_t generation, QString& autosave);

}  // namespace sonora::ui
