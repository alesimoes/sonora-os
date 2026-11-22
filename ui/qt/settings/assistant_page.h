// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings > Assistant (docs/design/mix-assistant-window.md section 8): the
// switch for the optional Claude layer (off by default), the model name, and
// the sheet "What is sent". The sheet only builds the request body
// (build_request) and shows it; it never touches the transport, so opening it
// is always free. Sonora holds no API key (ADR-0332).
#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <string>

#include "assistant_prefs.h"
#include "assistant_runner.h"
#include "features_source.h"

namespace sonora::ui {

class AssistantSettingsModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(QString switchLabel READ switchLabel CONSTANT)
    // "Claude is off (Settings)" under the switch while it is off: the reason,
    // not a warning.
    Q_PROPERTY(QString offLine READ offLine NOTIFY changed)
    Q_PROPERTY(QString modelName READ modelName WRITE setModelName NOTIFY changed)
    Q_PROPERTY(QString modelRefusal READ modelRefusal NOTIFY changed)
    Q_PROPERTY(bool sheetOpen READ sheetOpen NOTIFY changed)
    Q_PROPERTY(bool sheetBusy READ sheetBusy NOTIFY changed)
    Q_PROPERTY(QString sheetBody READ sheetBody NOTIFY changed)
    Q_PROPERTY(QString sheetSize READ sheetSize NOTIFY changed)
    Q_PROPERTY(bool sheetOverCap READ sheetOverCap NOTIFY changed)
    Q_PROPERTY(QString sheetError READ sheetError NOTIFY changed)

public:
    struct Hooks {
        // What the operator has typed in the Mix Assistant's field now.
        std::function<std::string()> intent;
    };

    AssistantSettingsModel(Hooks hooks, AssistantRunner& runner, FeaturesSource& features,
                           QObject* parent = nullptr);

    bool enabled() const { return runner_.prefs().enabled(); }
    void setEnabled(bool on);
    static QString switchLabel();
    QString offLine() const;
    QString modelName() const;
    void setModelName(const QString& name);
    QString modelRefusal() const { return model_refusal_; }
    bool sheetOpen() const { return sheet_open_; }
    bool sheetBusy() const { return sheet_busy_; }
    QString sheetBody() const { return sheet_body_; }
    QString sheetSize() const { return sheet_size_; }
    bool sheetOverCap() const { return sheet_over_cap_; }
    QString sheetError() const { return sheet_error_; }

    Q_INVOKABLE void showSent();
    Q_INVOKABLE void closeSent();
    // The page opens clean: no refusal and no sheet from the last visit.
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    void build_sheet(const std::string& features, const std::string& intent);

    Hooks hooks_;
    AssistantRunner& runner_;
    FeaturesSource& features_;
    QString model_refusal_;
    bool sheet_open_ = false;
    bool sheet_busy_ = false;
    QString sheet_body_;
    QString sheet_size_;
    bool sheet_over_cap_ = false;
    QString sheet_error_;
    std::uint64_t sheet_seq_ = 0;
};

}  // namespace sonora::ui
