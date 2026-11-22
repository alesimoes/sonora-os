// SPDX-License-Identifier: GPL-3.0-or-later
#include "update_fetch_qt.h"

#include <QFile>
#include <QHostAddress>
#include <QNetworkReply>
#include <memory>

#include "sonora/update/manifest.h"

namespace sonora::ui {

namespace {

using update::FetchResult;
using update::FetchStatus;

// Why a finished reply is not Ok; Ok when it is a 200 from an allowed URL.
FetchResult judge_reply(QNetworkReply* reply, UpdateSchemes schemes, bool too_large, bool cancelled) {
    if (too_large) return {FetchStatus::TooLarge, {}, "The update server sent more than expected"};
    if (cancelled) return {FetchStatus::Cancelled, {}, "Cancelled"};
    if (!update_url_allowed(reply->url(), schemes))
        return {FetchStatus::InsecureUrl, {}, "The update server redirected to an insecure address"};
    if (reply->error() == QNetworkReply::InsecureRedirectError)
        return {FetchStatus::InsecureUrl, {}, "The update server redirected to an insecure address"};
    const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError && http == 0)
        return {FetchStatus::NetworkError, {}, "The update server could not be reached"};
    if (http != 200)
        return {FetchStatus::HttpError, {}, "The update server answered " + std::to_string(http)};
    return {FetchStatus::Ok, {}, {}};
}

}  // namespace

bool update_url_allowed(const QUrl& url, UpdateSchemes schemes) {
    if (!url.isValid() || url.host().isEmpty()) return false;
    if (url.scheme() == QLatin1String("https")) return true;
    return schemes == UpdateSchemes::LoopbackHttpForTests && url.scheme() == QLatin1String("http") &&
           QHostAddress(url.host()).isLoopback();
}

QNetworkRequest bare_update_request(const QUrl& url, uint32_t timeout_ms) {
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(update::kUserAgent));
    r.setRawHeader("Accept-Language", kUpdateAcceptLanguage);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    r.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    // No CacheLoadControl: the manager has no cache, and AlwaysNetwork only
    // makes Qt add Cache-Control and Pragma headers the request must not carry.
    r.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    if (timeout_ms > 0) r.setTransferTimeout(static_cast<int>(timeout_ms));
    return r;
}

QtManifestSource::QtManifestSource(QNetworkAccessManager& nam, UpdateSchemes schemes)
    : nam_(nam), schemes_(schemes) {}

void QtManifestSource::get(const update::FetchRequest& request, std::function<void(FetchResult)> done) {
    const QUrl url(QString::fromStdString(request.url), QUrl::StrictMode);
    if (!update_url_allowed(url, schemes_) || url.hasQuery() || url.hasFragment()) {
        done({FetchStatus::InsecureUrl, {}, "The update address is not https"});
        return;
    }
    QNetworkReply* reply = nam_.get(bare_update_request(url, request.timeout_ms));
    reply_ = reply;
    struct State {
        QByteArray body;
        bool too_large = false;
        bool cancelled = false;
    };
    auto state = std::make_shared<State>();
    const qint64 cap = static_cast<qint64>(request.max_bytes);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, state, cap] {
        state->body += reply->readAll();
        if (state->body.size() > cap) {
            state->too_large = true;
            state->body.clear();
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, reply, [this, reply, state, done, cap] {
        state->body += reply->readAll();
        if (state->body.size() > cap) state->too_large = true;
        state->cancelled = reply->error() == QNetworkReply::OperationCanceledError && !state->too_large;
        FetchResult r = judge_reply(reply, schemes_, state->too_large, state->cancelled);
        if (r.status == FetchStatus::Ok) r.bytes = state->body.toStdString();
        reply->deleteLater();
        done(std::move(r));
    });
}

void QtManifestSource::cancel() {
    if (reply_) reply_->abort();
}

QtPackageFetcher::QtPackageFetcher(QNetworkAccessManager& nam, UpdateSchemes schemes)
    : nam_(nam), schemes_(schemes) {}

void QtPackageFetcher::fetch(const update::FetchRequest& request, const std::string& path,
                             std::function<void(uint64_t, uint64_t)> progress,
                             std::function<void(FetchResult)> done) {
    const QUrl url(QString::fromStdString(request.url), QUrl::StrictMode);
    if (!update_url_allowed(url, schemes_) || url.hasQuery() || url.hasFragment()) {
        done({FetchStatus::InsecureUrl, {}, "The package address is not https"});
        return;
    }
    auto file = std::make_shared<QFile>(QString::fromStdString(path));
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        done({FetchStatus::NetworkError, {}, "The download could not be written"});
        return;
    }
    QNetworkReply* reply = nam_.get(bare_update_request(url, request.timeout_ms));
    reply_ = reply;
    auto too_large = std::make_shared<bool>(false);
    auto write_failed = std::make_shared<bool>(false);
    const qint64 cap = static_cast<qint64>(request.max_bytes);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, file, too_large, write_failed, cap] {
        const QByteArray chunk = reply->readAll();
        if (file->size() + chunk.size() > cap) {
            *too_large = true;
            reply->abort();
            return;
        }
        if (file->write(chunk) != chunk.size()) {
            *write_failed = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply,
                     [progress, cap](qint64 received, qint64 total) {
                         if (progress) progress(static_cast<uint64_t>(received),
                                                static_cast<uint64_t>(total > 0 ? total : cap));
                     });
    QObject::connect(reply, &QNetworkReply::finished, reply,
                     [this, reply, file, too_large, write_failed, done, cap] {
        const QByteArray rest = reply->readAll();
        if (!*too_large && !*write_failed) {
            if (file->size() + rest.size() > cap) {
                *too_large = true;
            } else if (file->write(rest) != rest.size()) {
                *write_failed = true;
            }
        }
        file->close();
        const bool cancelled = reply->error() == QNetworkReply::OperationCanceledError && !*too_large &&
                               !*write_failed;
        FetchResult r = judge_reply(reply, schemes_, *too_large, cancelled);
        if (r.status == FetchStatus::Ok && *write_failed)
            r = {FetchStatus::NetworkError, {}, "The download could not be written"};
        if (r.status != FetchStatus::Ok) file->remove();
        reply->deleteLater();
        done(std::move(r));
    });
}

void QtPackageFetcher::cancel() {
    if (reply_) reply_->abort();
}

}  // namespace sonora::ui
