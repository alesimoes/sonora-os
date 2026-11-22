// SPDX-License-Identifier: GPL-3.0-or-later
//
// The update check's network edge (ADR-0344 section 1): ManifestSource and
// PackageFetcher over QNetworkAccessManager, in the interface process only.
// Each request is the bare GET of ADR-0344 section 4: the fixed
// User-Agent, a fixed Accept-Language (Qt would otherwise send the user's
// locale), no cookie, no cache, no body, no query added; a redirect only to
// https (NoLessSafeRedirectPolicy, then the final URL checked again).
//
// Lives on the thread that owns the QNetworkAccessManager; `done` runs there.
#pragma once

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>

#include "sonora/update/fetch.h"

class QNetworkReply;

namespace sonora::ui {

// The test server is plain http on 127.0.0.1; nothing else may be http.
enum class UpdateSchemes { HttpsOnly, LoopbackHttpForTests };

inline constexpr const char* kUpdateAcceptLanguage = "*";

// Whether `url` may be asked for under `schemes`.
bool update_url_allowed(const QUrl& url, UpdateSchemes schemes);
// The one request shape both fetchers send.
QNetworkRequest bare_update_request(const QUrl& url, uint32_t timeout_ms);

class QtManifestSource final : public update::ManifestSource {
public:
    explicit QtManifestSource(QNetworkAccessManager& nam, UpdateSchemes schemes = UpdateSchemes::HttpsOnly);
    void get(const update::FetchRequest& request, std::function<void(update::FetchResult)> done) override;
    void cancel() override;

private:
    QNetworkAccessManager& nam_;
    UpdateSchemes schemes_;
    QPointer<QNetworkReply> reply_;
};

class QtPackageFetcher final : public update::PackageFetcher {
public:
    explicit QtPackageFetcher(QNetworkAccessManager& nam, UpdateSchemes schemes = UpdateSchemes::HttpsOnly);
    void fetch(const update::FetchRequest& request, const std::string& path,
               std::function<void(uint64_t, uint64_t)> progress,
               std::function<void(update::FetchResult)> done) override;
    void cancel() override;

private:
    QNetworkAccessManager& nam_;
    UpdateSchemes schemes_;
    QPointer<QNetworkReply> reply_;
};

}  // namespace sonora::ui
