// SPDX-License-Identifier: GPL-3.0-or-later
//
// The production RebuildRunner (ADR-0379 §6): the guitar bus is rendered
// offline by the engine (mix.bounce source=output:<bus>, through a
// BusRenderer the Qt side wires to the engine), then
//
//   sonora-analyze guitar-rebuild <ref> --region S:E --bus <bounce>
//       --session <dir> --tolerance T --phase minimum|linear --out <proposal>
//
// runs as a child process. With --session the analyser writes the matched
// render under <dir>/Audio Files/ and names it in the schema /2 proposal,
// which Apply then places as the Gtr Match track. Nothing here blocks: start()
// returns at once and poll() is called from the interface's timer.
//
// Exit codes (ADR-0046): 0 proposal written, 1 failed, 2 usage, 130 cancelled.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/ui_guitar_rebuild/rebuild_runner.h"

namespace sonora::ui_guitar_rebuild {

// Renders one bus to one file, offline, off the audio thread.
class BusRenderer {
public:
    enum class Status { Running, Done, Failed, Cancelled };
    virtual ~BusRenderer() = default;
    virtual bool start(const std::string& bus_id, std::string& error) = 0;
    // Never blocks. Done: `path` is the rendered file, absolute.
    virtual Status poll(std::string& path, std::string& error) = 0;
    virtual void cancel() = 0;
};

// The argv after the program.
std::vector<std::string> rebuild_args(const RebuildRequest& r, const std::string& bus_file,
                                      const std::string& session_dir, const std::string& proposal_path);

// `exe` empty: env SONORA_ANALYZE_EXE, else sonora-analyze next to the running
// binary; it must exist (else null, with `why`). `session_folder` is the
// engine's folder for this session: the render is written there.
std::unique_ptr<RebuildRunner> make_process_runner(std::unique_ptr<BusRenderer> bounce,
                                                   std::function<std::string()> session_folder,
                                                   const std::string& exe, std::string& why);

}  // namespace sonora::ui_guitar_rebuild
