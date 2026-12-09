// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Automation Dip commands (ADR-0363): automation.dip asks (no argument)
// or applies ("db=-4;in=50;out=50;lane=volume"), automation.dip.repeat applies
// the last values again. A refusal is also held as a notice, because the
// dialog may be closed and the status line gone before it is read.
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

void SessionModel::installAutomationDipCommands(CommandRegistry& /*local*/,
                                                const InstallSimple& simple) {
    using Why = std::string;
    const auto held = [this](bool ok, const Why& why) {
        if (!ok && !why.empty()) emit heldNotice(q(why));
        return ok;
    };
    simple("automation.dip", [this, held](const CommandContext& ctx, Why& why) {
        if (ctx.argument.empty()) {
            int tracks = 0;
            if (!held(ctl_.dip_ready(tracks, why), why)) return false;
            const DipArgs& last = ctl_.dip_last();
            emit automationDipRequested(
                last.db, last.in_ms, last.out_ms,
                QString::fromLatin1(last.param == AutomationParam::VolumeTrim ? "trim" : "volume"),
                tracks);
            return true;
        }
        DipArgs args;
        if (!held(parse_dip_args(ctx.argument, ctl_.dip_last(), args, why), why)) return false;
        return held(ctl_.automation_dip(args, why), why);
    });
    simple("automation.dip.repeat", [this, held](const CommandContext&, Why& why) {
        return held(ctl_.automation_dip_repeat(why), why);
    });
}

}  // namespace sonora::ui
