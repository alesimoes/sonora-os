#include "paste_bring_in.h"

#include <atomic>
#include <filesystem>
#include <memory>

#include "sonora/session_files/paste_sources.h"
#include "sonora/session_files/session_writers.h"

namespace sonora::ui {

namespace sf = sonora::session_files;

BringInFn make_paste_bring_in(std::function<std::string()> destination_folder) {
    return [folder = std::move(destination_folder)](
               const model::Snapshot& dest, const std::vector<model::Source>& sources,
               const std::string& origin_folder, std::uint32_t origin_rate, BroughtIn& out,
               std::string& why) {
        const std::string here = folder ? folder() : std::string();
        if (here.empty()) {
            why = "this session's folder is not known yet, so the clipboard's audio cannot be "
                  "copied into it; nothing was pasted";
            return false;
        }
        sf::PasteSourcesRequest request;
        request.sources = sources;
        request.origin_folder = origin_folder;
        request.origin_sample_rate = origin_rate;
        request.source_readable = [](const std::string& path) {
            std::error_code ec;
            return std::filesystem::is_regular_file(path, ec);
        };
        sf::PasteSourcesPlan plan;
        if (!sf::plan_paste_sources(dest, request, plan)) {
            why = plan.problem;
            return false;
        }
        // Nothing here is cancellable: the paste is one gesture the operator waits on.
        static const std::atomic<bool> never_cancelled{false};
        std::string error;
        auto mark = std::make_shared<sf::SessionWriterMark>();
        if (!plan.copies.empty() && !mark->begin(here, error)) {
            why = "Paste: " + error + "; nothing was pasted";
            return false;
        }
        if (!sf::bring_in_sources(plan, sf::disk_copier(here, never_cancelled), out.ops, error)) {
            why = error + "; nothing was pasted";
            return false;
        }
        out.remap = plan.remap;
        out.next_id = plan.next_id;
        out.writing = std::move(mark);
        return true;
    };
}

}  // namespace sonora::ui
