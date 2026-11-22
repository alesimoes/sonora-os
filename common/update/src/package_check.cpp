// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/update/package_check.h"

#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

#include "sonora/update/manifest_parse.h"
#include "sonora/update/sha2.h"

namespace sonora::update {

std::string StreamFileHasher::sha256_hex(const std::string& path, std::string& why) const {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        why = "the downloaded file could not be read";
        return {};
    }
    Sha256 h;
    std::vector<char> buf(64 * 1024);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        h.update(buf.data(), static_cast<std::size_t>(in.gcount()));
    }
    if (in.bad()) {
        why = "the downloaded file could not be read";
        return {};
    }
    const auto d = h.finish();
    return to_hex(d.data(), d.size());
}

bool check_package(const std::string& path, const Artifact& artifact, const FileHasher& hasher,
                   std::string& why) {
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(path, ec);
    bool ok = false;
    if (ec) {
        why = "the downloaded file is missing";
    } else if (size != artifact.size) {
        why = "the download is not the size the signed manifest gives";
    } else {
        const std::string digest = hasher.sha256_hex(path, why);
        if (!digest.empty() && digest != artifact.sha256) {
            why = "the download does not match the signed manifest's digest";
        } else {
            ok = !digest.empty();
        }
    }
    if (!ok) std::filesystem::remove(path, ec);
    return ok;
}

void download_package(PackageFetcher& fetcher, const FileHasher& hasher, const Artifact& artifact,
                      const std::string& path, uint32_t timeout_ms,
                      std::function<void(uint64_t, uint64_t)> progress,
                      std::function<void(bool, std::string)> done) {
    if (!is_https_url(artifact.url) || artifact.size == 0) {
        done(false, "the package address is not https");
        return;
    }
    FetchRequest q;
    q.url = artifact.url;
    q.max_bytes = static_cast<std::size_t>(artifact.size);
    q.timeout_ms = timeout_ms;
    fetcher.fetch(q, path, std::move(progress), [&hasher, artifact, path, done](FetchResult r) {
        if (r.status != FetchStatus::Ok) {
            std::error_code ec;
            std::filesystem::remove(path, ec);
            done(false, r.reason.empty() ? std::string("the download failed") : r.reason);
            return;
        }
        std::string why;
        const bool ok = check_package(path, artifact, hasher, why);
        done(ok, why);
    });
}

}  // namespace sonora::update
