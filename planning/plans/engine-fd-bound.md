# Plan: engine-fd-bound - the playback reader holds a bounded number of source files

Grade: L, risk high (engine core, disk reader) -> senior (opus), rt-engineer.

## 1. Goal and user experience  (architect)
A session of hundreds or thousands of take files plays. Today the engine
reaches RLIMIT_NOFILE (soft 1024) and refuses playback with "Too many open
files" (EMFILE); the plug-in probe fails beside it.

## 2. Design  (visual-designer)
N/A: no screen changes.

## 3. Contracts and integrations  (architect + owner engineer)
None. No wire, session format or contract change. `common/platform` gains
`raise_open_file_limit()` (process_setup.h), at the task's request.

## 4. DAW core  (rt-engineer)
Cause: `DiskReader::add_source()` opened every source file (a `WavReader`,
one FILE*) and kept it for the run; the source table is append-only, so the
descriptors grew with every take ever played and never closed.
Fix: `add_source()` reads the header and closes the file. The reader thread
opens a source when it reads it, keeps at most `ReaderConfig::max_open_files`
(64) open, closes the least recently read one to make room, and closes every
source neither live plan names when the plans change. All on the reader
thread; the audio thread is untouched (a failed open is a counted read error,
the chunk stays absent, the plan waits for residency as for a slow disk).
`SessionConfig::max_sources` 1024 -> 16384: an entry now holds no descriptor.
`engine/app` raises the soft open-file limit to the hard one at start,
logged once, never fatal.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A.

## 6. UI  (ui-engineer)
N/A: the refusal disappears; nothing new to show.

## 7. Tests  (tester)
`engine/core/tests/test_disk_reader_files.cpp` (label core, Linux only):
200 sources under a soft RLIMIT_NOFILE of baseline + 35, five play / stop /
locate cycles with rebuilt plans, fd count per cycle at most 16 and 0 after
stop; an edit dropping a source closes its file. Fails on the old code
(EMFILE at source 35). `test_process_setup`: the raise is idempotent.

## 8. QA  (tester)
Owner's session of ~970 take files: play, stop, play; `ls /proc/PID/fd | wc -l`
stays near 100.

## 9. Quality checks
RTSan through the micro build on the PR; `ctest -L core`.

## 10. Code standards
disk_reader.cpp stays under 600 lines; new behaviour in its own test file.

## 11. Dependencies and order
None.

## 12. Risks and open questions
- Reopening a source evicted from the LRU costs an open per read run on a
  session whose window spans more than 64 files at once; the default can be
  raised. Default: 64.
- A file replaced under its name with other channels reads as an error.

## 13. Done =
Tests above pass; PR merged.
