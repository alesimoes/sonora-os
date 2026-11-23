// SPDX-License-Identifier: GPL-3.0-or-later
//
// Online references (ADR-0350) against FakeOnlineFetcher and FakeRefxSource: no
// process, no network, no clock (the dates are injected, poll() is called by the
// test). Off by default and off means no fetcher is ever created; the notice is
// asked once per version of its text; the link runs Downloading -> Converting
// -> the ordinary analysis; the report is graded as a lossy source; the note of
// origin goes to the library and the panel line only; folders are private and
// deleted; every refusal is a held notice in words.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <memory>
#include <string>

#include "online_refs_env.h"
#include "online_ref_model.h"
#include "refx_fakes.h"
#include "sonora/analyze/refx_online_fakes.h"

using namespace sonora::ui;
namespace an = sonora::analyze;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

const char* kGoodLink = "https://youtu.be/dQw4w9WgXcQ?t=42&si=abc";
const char* kNormalised = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";

// A fetcher that refuses to start: the downloader is too old.
class TooOldFactory final : public an::OnlineFetcherFactory {
public:
    struct F final : an::OnlineFetcher {
        an::OnlineError start(const an::NormalizedUrl&, const std::string&) override {
            return an::OnlineError::ToolTooOld;
        }
        an::OnlineStatus poll() override { return {}; }
        void cancel() override {}
    };
    an::OnlineFetcher* create() override { return &f_; }
    F f_;
};

struct Rig {
    MemoryOnlineRefsPrefs prefs;
    MemoryReferencesStore library;
    an::FakeOnlineFetcherFactory factory;
    FakeRefxSource* src = nullptr;
    std::unique_ptr<RefxPanelModel> panel;
    std::unique_ptr<OnlineRefModel> online;
    std::vector<std::string> removed;
    int made = 0;
    std::uint64_t size = 1000;

    explicit Rig(an::FakeOnlineFetcher::Mode mode = an::FakeOnlineFetcher::Mode::Ok, bool tool = true,
                 an::OnlineFetcherFactory* other = nullptr)
        : factory(mode, tool) {
        auto fake = std::make_unique<FakeRefxSource>();
        src = fake.get();
        src->outcome.kind = RefxOutcome::Kind::Report;
        src->outcome.report_json = sample_refx_report();
        panel = std::make_unique<RefxPanelModel>(
            RefxPanelModel::Hooks{[](const std::string&, std::string&) { return true; }}, std::move(fake));
        OnlineRefsEnv env;
        env.make_dir = [this]() { return "/scratch/run" + std::to_string(++made); };
        env.remove_dir = [this](const std::string& d) { removed.push_back(d); };
        env.file_size = [this](const std::string&) { return size; };
        env.now_utc = []() { return std::string("2026-11-22T19:00:00Z"); };
        env.today_local = []() { return std::string("2026-11-22"); };
        env.tool_version = []() { return std::string("yt-dlp 2025.01.01"); };
        online = std::make_unique<OnlineRefModel>(prefs, other ? other : &factory, library, *panel, env);
    }
    void allow() {
        online->setEnabled(true);
        online->confirmAck();
    }
    void run_fetch() {
        online->setLink(QString::fromLatin1(kGoodLink));
        online->fetch();
        for (int i = 0; i < 10 && online->state() != QLatin1String("analysing") && online->busy(); ++i)
            online->poll();
    }
    void finish_analysis() {
        for (int i = 0; i < 20 && panel->running(); ++i) panel->poll();
    }
};

void off_by_default_and_creates_nothing() {
    Rig r;
    CHECK(!r.online->enabled());
    CHECK(r.online->state() == QLatin1String("off"));
    CHECK(!r.online->linkEnabled());
    CHECK(r.online->linkHint().contains(QLatin1String("Preferences")));
    r.online->setLink(QString::fromLatin1(kGoodLink));
    r.online->fetch();
    CHECK(r.factory.created() == 0);
    CHECK(r.made == 0);
    CHECK(r.src->starts == 0);
    CHECK(r.online->noticeKind() == QLatin1String("alarm"));
    CHECK(r.online->notice().contains(QLatin1String("Preferences")));
}

void enabling_asks_first_and_decline_stays_off() {
    Rig r;
    r.online->setEnabled(true);
    CHECK(r.online->askingAck());
    CHECK(!r.online->enabled() && !r.prefs.enabled());
    r.online->declineAck();
    CHECK(!r.online->askingAck() && !r.online->enabled());
    CHECK(r.prefs.ack_version() == 0);
    r.online->setEnabled(true);
    r.online->confirmAck();
    CHECK(r.online->enabled() && r.prefs.enabled());
    CHECK(r.prefs.ack_version() == an::kOnlineAckVersion);
    CHECK(r.prefs.ack_date() == "2026-11-22");
    CHECK(r.online->ackLine().contains(QLatin1String("2026-11-22")));
    // Turned off and on again: the answer stands, no second question.
    r.online->setEnabled(false);
    CHECK(!r.prefs.enabled());
    r.online->setEnabled(true);
    CHECK(!r.online->askingAck() && r.online->enabled());
}

void an_older_acknowledgement_asks_again() {
    Rig r;
    r.prefs.set_enabled(true);
    r.prefs.set_ack(an::kOnlineAckVersion - 1, "2026-01-01");
    CHECK(!r.online->enabled());
    CHECK(r.online->state() == QLatin1String("off"));
    r.online->setLink(QString::fromLatin1(kGoodLink));
    r.online->fetch();
    CHECK(r.factory.created() == 0);
    r.online->setEnabled(true);
    CHECK(r.online->askingAck());
}

void the_notice_text_is_pinned_to_its_version() {
    // Change the text in online_notice_text.h: raise kOnlineAckVersion in
    // refx_online.h and update BOTH numbers here, so everyone is asked again.
    constexpr int kPinnedVersion = 1;
    constexpr std::uint64_t kPinnedFingerprint = 8078171939672119287ull;
    CHECK(an::kOnlineAckVersion == kPinnedVersion);
    CHECK(online_notice_fingerprint() == kPinnedFingerprint);
    CHECK(OnlineRefModel::noticePoints().size() == 3);
}

void bad_links_are_refused_in_words_before_anything_is_created() {
    Rig r;
    r.allow();
    struct Case { const char* link; const char* word; };
    const Case cases[] = {
        {"", "Paste"},
        {"http://youtu.be/dQw4w9WgXcQ", "https"},
        {"https://youtube.com/playlist?list=PL1", "playlist"},
        {"https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=PL1", "playlist"},
        {"https://www.youtube.com/@someone", "channel"},
        {"https://www.youtube.com/results?search_query=x", "search"},
        {"https://youtube.com.evil.example/watch?v=dQw4w9WgXcQ", "youtube.com"},
        {"-x", "not a link"},
        {"https://youtu.be/short", "one video"},
    };
    for (const Case& c : cases) {
        r.online->setLink(QString::fromLatin1(c.link));
        r.online->fetch();
        CHECK(r.online->notice().contains(QLatin1String(c.word), Qt::CaseInsensitive));
        CHECK(r.online->noticeKind() == QLatin1String("alarm"));
    }
    CHECK(r.factory.created() == 0 && r.made == 0);
}

void a_link_becomes_a_lossy_report_with_a_note_of_origin() {
    Rig r;
    r.allow();
    r.run_fetch();
    CHECK(r.factory.created() == 1);
    CHECK(r.factory.last()->started_url() == kNormalised);
    CHECK(r.online->state() == QLatin1String("analysing"));
    CHECK(r.src->starts == 1 && r.src->last_path == "/scratch/run1/ref.wav");
    r.finish_analysis();
    CHECK(r.panel->state() == QLatin1String("report"));
    CHECK(r.panel->lossySource());
    CHECK(r.panel->lossyBadge() == QLatin1String("Lossy source (AAC/Opus)"));
    CHECK(r.panel->originLine().contains(QLatin1String(kNormalised)));
    CHECK(r.panel->originLine().contains(QLatin1String("2026-11-22T19:00:00Z")));
    CHECK(r.panel->originLine().contains(QLatin1String("yt-dlp 2025.01.01")));
    CHECK(r.library.notes.size() == 1);
    CHECK(r.library.notes[0].url == kNormalised);
    CHECK(r.library.notes[0].report_sha256 == std::string(64, 'a'));
    CHECK(r.online->state() == QLatin1String("idle"));
    // The audio is deleted at the end; keep_audio is off.
    CHECK(r.removed.size() == 1 && r.removed[0] == "/scratch/run1");
    // The note never reaches the report that is applied.
    CHECK(r.panel->canApply());
    r.panel->apply();
    CHECK(r.src->registered.size() == 1);
    CHECK(r.src->registered[0].find("youtube") == std::string::npos);
    CHECK(r.src->registered[0].find("\"url\"") == std::string::npos);
}

void progress_runs_through_the_two_stages() {
    Rig r;
    r.allow();
    r.online->setLink(QString::fromLatin1(kGoodLink));
    r.online->fetch();
    CHECK(r.online->state() == QLatin1String("downloading") && r.online->stageText() == QLatin1String("Downloading"));
    r.online->poll();
    CHECK(r.online->percent() == 50);
    r.online->poll();
    CHECK(r.online->state() == QLatin1String("converting") && r.online->stageText() == QLatin1String("Converting"));
    CHECK(r.online->busy());
    r.online->poll();
    CHECK(r.online->state() == QLatin1String("analysing"));
}

void keep_audio_keeps_a_finished_run_but_never_a_cancelled_one() {
    Rig r;
    r.allow();
    r.online->setKeepAudio(true);
    r.run_fetch();
    r.finish_analysis();
    CHECK(r.removed.empty());
    Rig c(an::FakeOnlineFetcher::Mode::Hang);
    c.allow();
    c.online->setKeepAudio(true);
    c.online->setLink(QString::fromLatin1(kGoodLink));
    c.online->fetch();
    c.online->poll();
    c.online->cancel();
    CHECK(c.removed.size() == 1);
}

void cancel_returns_to_the_start_and_removes_the_partial_folder() {
    Rig r(an::FakeOnlineFetcher::Mode::Hang);
    r.allow();
    r.online->setLink(QString::fromLatin1(kGoodLink));
    r.online->fetch();
    r.online->poll();
    CHECK(r.online->busy());
    r.online->cancel();
    CHECK(r.factory.last()->cancels() == 1);
    CHECK(!r.online->busy() && r.online->state() == QLatin1String("cancelled"));
    CHECK(r.online->notice().contains(QLatin1String("Cancelled")));
    CHECK(r.removed.size() == 1);
    CHECK(r.src->starts == 0);
    CHECK(r.library.notes.empty());
}

void failures_are_said_in_words() {
    {
        Rig r(an::FakeOnlineFetcher::Mode::Fail);
        r.allow();
        r.run_fetch();
        CHECK(r.online->state() == QLatin1String("failed"));
        CHECK(r.online->notice().contains(QLatin1String("exit 1")));
        CHECK(r.online->notice().contains(QLatin1String("ERROR: tool failed")));
        CHECK(r.removed.size() == 1);
    }
    {
        Rig r(an::FakeOnlineFetcher::Mode::Private);
        r.allow();
        r.run_fetch();
        CHECK(r.online->notice().contains(QLatin1String("private")));
    }
    {
        Rig r(an::FakeOnlineFetcher::Mode::Ok, /*tool=*/false);
        r.allow();
        r.run_fetch();
        CHECK(r.online->notice().contains(
            QLatin1String("Downloader not installed. Install with: sudo apt install yt-dlp ffmpeg")));
        CHECK(r.online->notice().contains(QLatin1String("Preferences")));
        CHECK(!r.online->busy() && r.removed.size() == 1);
    }
    {
        TooOldFactory old;
        Rig r(an::FakeOnlineFetcher::Mode::Ok, true, &old);
        r.allow();
        r.run_fetch();
        CHECK(r.online->notice().contains(QLatin1String("too old")));
        CHECK(r.online->notice().contains(
            QLatin1String("Update with: sudo apt install --only-upgrade yt-dlp (or yt-dlp -U)")));
    }
}

void a_download_over_the_size_limit_is_refused_before_analysis() {
    Rig r;
    r.allow();
    r.size = kOnlineMaxAudioBytes + 1;
    r.run_fetch();
    CHECK(r.online->state() == QLatin1String("failed"));
    CHECK(r.online->notice().contains(QLatin1String("too large")));
    CHECK(r.src->starts == 0);
    CHECK(r.removed.size() == 1);
}

void a_local_analysis_after_an_online_one_is_not_badged() {
    Rig r;
    r.allow();
    r.run_fetch();
    r.finish_analysis();
    CHECK(r.panel->lossySource());
    r.panel->setPath(QStringLiteral("/music/mine.wav"));
    r.panel->analyse();
    r.finish_analysis();
    CHECK(r.panel->state() == QLatin1String("report"));
    CHECK(!r.panel->lossySource());
    CHECK(r.panel->originLine().isEmpty());
}

void a_report_that_says_online_lossy_is_badged_too() {
    Rig r;
    std::string j = sample_refx_report();
    const std::string key = "\"chain\":[]";
    j.insert(j.find(key), "\"source\":{\"kind\":\"online_lossy\",\"codec_class\":\"lossy\",\"grade_policy\":\"lossy_v1\"},");
    r.src->outcome.report_json = j;
    r.panel->setPath(QStringLiteral("/music/ref.wav"));
    r.panel->analyse();
    r.finish_analysis();
    CHECK(r.panel->state() == QLatin1String("report"));
    CHECK(r.panel->lossySource());
}

void forgetting_the_origin_removes_the_note() {
    Rig r;
    r.allow();
    r.run_fetch();
    r.finish_analysis();
    CHECK(r.library.notes.size() == 1);
    r.online->forgetOrigin();
    CHECK(r.library.notes.empty() && r.panel->originLine().isEmpty());
}

void a_library_that_cannot_be_written_is_said() {
    Rig r;
    r.allow();
    r.library.fail_with = "disk full";
    r.run_fetch();
    r.finish_analysis();
    CHECK(r.online->notice().contains(QLatin1String("disk full")));
    CHECK(r.panel->originLine().isEmpty());
}

void a_new_session_forgets_the_link_and_keeps_the_preference() {
    Rig r;
    r.allow();
    r.online->setLink(QString::fromLatin1(kGoodLink));
    r.online->fetch();
    CHECK(r.online->busy());
    r.online->reset();
    CHECK(!r.online->busy() && r.online->link().isEmpty() && r.online->notice().isEmpty());
    CHECK(r.factory.last()->cancels() == 1);
    CHECK(r.online->enabled());
}

void preferences_default_and_are_stored() {
    Rig r;
    CHECK(!r.prefs.enabled() && !r.prefs.keep_audio() && r.prefs.ytdlp_path().empty() && r.prefs.ack_version() == 0);
    r.online->setYtdlpPath(QStringLiteral("  /opt/bin/yt-dlp "));
    CHECK(r.prefs.ytdlp_path() == "/opt/bin/yt-dlp");
    CHECK(online_prefs_of(r.prefs).ytdlp_path == "/opt/bin/yt-dlp");
}

void the_library_file_holds_the_note_and_refuses_foreign_files() {
    QTemporaryDir dir;
    const std::string path = dir.filePath(QStringLiteral("lib/references.json")).toStdString();
    auto store = make_json_references_store(path);
    std::string err;
    CHECK(store->put({"sha1", kNormalised, "2026-11-22T19:00:00Z", "yt-dlp 2025.01.01"}, err));
    CHECK(store->put({"sha1", kNormalised, "2026-11-23T10:00:00Z", "yt-dlp 2025.02.01"}, err));
    CHECK(store->list().size() == 1 && store->list()[0].fetched_at == "2026-11-23T10:00:00Z");
    CHECK(store->remove("sha1", err) && store->list().empty());
    const QString foreign = dir.filePath(QStringLiteral("other.json"));
    QFile f(foreign);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("{\"format\":\"something.else\"}");
    f.close();
    auto other = make_json_references_store(foreign.toStdString());
    CHECK(!other->put({"s", "u", "t", "x"}, err) && !err.empty());
    QFile again(foreign);
    CHECK(again.open(QIODevice::ReadOnly) && again.readAll() == QByteArray("{\"format\":\"something.else\"}"));
}

void the_folders_are_private_and_swept() {
    QTemporaryDir base;
    const QString root = base.filePath(QStringLiteral("online-refs"));
    OnlineRefsEnv env = make_online_refs_env(root);
    const std::string a = env.make_dir();
    const std::string b = env.make_dir();
    CHECK(!a.empty() && a != b);
    // The *User bits mirror the owner's for the current user: only the mode counts.
    const QFile::Permissions user = QFile::ReadUser | QFile::WriteUser | QFile::ExeUser;
    CHECK((QFileInfo(QString::fromStdString(a)).permissions() & ~user) ==
          (QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    env.remove_dir(a);
    CHECK(!QFileInfo::exists(QString::fromStdString(a)));
    env.remove_dir(base.path().toStdString());  // outside the base: nothing happens
    CHECK(QFileInfo::exists(base.path()));
    env.sweep();
    CHECK(!QFileInfo::exists(QString::fromStdString(b)));
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    off_by_default_and_creates_nothing();
    enabling_asks_first_and_decline_stays_off();
    an_older_acknowledgement_asks_again();
    the_notice_text_is_pinned_to_its_version();
    bad_links_are_refused_in_words_before_anything_is_created();
    a_link_becomes_a_lossy_report_with_a_note_of_origin();
    progress_runs_through_the_two_stages();
    keep_audio_keeps_a_finished_run_but_never_a_cancelled_one();
    cancel_returns_to_the_start_and_removes_the_partial_folder();
    failures_are_said_in_words();
    a_download_over_the_size_limit_is_refused_before_analysis();
    a_local_analysis_after_an_online_one_is_not_badged();
    a_report_that_says_online_lossy_is_badged_too();
    forgetting_the_origin_removes_the_note();
    a_library_that_cannot_be_written_is_said();
    a_new_session_forgets_the_link_and_keeps_the_preference();
    preferences_default_and_are_stored();
    the_library_file_holds_the_note_and_refuses_foreign_files();
    the_folders_are_private_and_swept();
    if (failures == 0) std::printf("test_ui_online_refs: all passed\n");
    return failures == 0 ? 0 : 1;
}
