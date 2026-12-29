// SPDX-License-Identifier: GPL-3.0-or-later
#include "loading_hookup.h"

#include <QQuickItem>
#include <QVariant>
#include <utility>

#include "sonora/version.h"

namespace sonora::ui {

std::unique_ptr<LoadingModel> attach_loading(QQuickView& view, LoadingSources sources) {
    ReplicaDocument* const document = &sources.document;
    SessionModel* const session = &sources.session;
    auto model = std::make_unique<LoadingModel>(
        QString::fromLatin1(version::kProductName), QString::fromLatin1(version::version()),
        [document, session, deciding = std::move(sources.deciding), hosted = sources.hosted](const EngineFrame& f) {
            LoadFacts facts;
            facts.synced = document->synced();
            facts.deciding = deciding && deciding();
            facts.rate_pending = session->rateSwitchPending() != 0;
            facts.opening = document->opening();
            if (hosted && (f.transport.health_flags & kHealthPluginsDisabled) == 0) {
                facts.plugins = count_plugin_load(*document->snapshot().edit, f);
            }
            return facts;
        });
    QObject::connect(session, &SessionModel::sessionOpened, model.get(), &LoadingModel::onSessionOpened);
    QObject::connect(session, &SessionModel::openNotice, model.get(), &LoadingModel::onOpenNotice);
    model->startup();
    view.rootObject()->setProperty("loading", QVariant::fromValue(static_cast<QObject*>(model.get())));
    return model;
}

}  // namespace sonora::ui
