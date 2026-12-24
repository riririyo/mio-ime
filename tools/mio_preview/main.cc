// Shows はじめに, 月末まとめ and モジレコ with made-up data and saves
// pictures of them, or steps through a moving part frame by frame.
//   preview OUT MODE [dark]
//   MODE: welcome recap empty off history long many image toast show-NAME press
//   press: works the lines of モジレコ with the mouse and says what is wrong
//         frames (the four pages of はじめに, 40 ms apart)
// MIO_T=<ms> holds the moving pictures at one moment.
// MIO_SWITCH=1 changes the theme 2.5 s after the start.
#include <QApplication>
#include <QMouseEvent>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QStyleFactory>
#include <QTimer>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <string>

#include "absl/time/clock.h"
#include "gui/config_dialog/monthly_recap_dialog.h"
#include "base/sakiyomi_update.h"
#include "gui/config_dialog/notice.h"
#include "gui/config_dialog/typing_history_dialog.h"
#include "gui/config_dialog/welcome_dialog.h"
#include "preview_palette.h"
#include "session/monthly_recap.h"
#include "session/typing_history.h"

using namespace mozc;

static QString out, suffix;

static void Shot(QWidget* w, const QString& name) {
  for (int i = 0; i < 4; ++i) QApplication::processEvents();
  w->grab().save(out + "/" + name + suffix + ".png");
}

static session::RecapData Month(const char* m, double k, bool now) {
  std::string s = "month\t" + std::string(m) + "\nchars\t" + std::to_string((int64_t)(84213 * k)) + "\nkeys\t" + std::to_string((int64_t)(19640 * k)) + "\npicks\t" + std::to_string((int64_t)(1284 * k)) + "\nnotified\t1\n";
  auto app = [&](const char* a, double v) { s += "app\t" + std::string(a) + "\t" + std::to_string((int64_t)(v * k)) + "\n"; };
  app("chrome.exe", now ? 38400 : 30100); app("Discord.exe", now ? 21900 : 30200); app("Code.exe", 12700); app("notepad.exe", 6100); app("WINWORD.EXE", 3400);
  auto word = [&](const char* a, int v) { s += "word\t" + std::string(a) + "\t" + std::to_string((int64_t)(v * k) + 1) + "\n"; };
  word("今日", 212); word("確認", 187); word("デザイン", 164); word("明日", 139); word("動画", 121); word("変換", 98); word(now ? "水脈" : "課題", 84); word("リリース", 73); word("授業", 66); word("更新", 58); word("北海道", 41); word("プレゼンテーション資料", 22);
  auto phrase = [&](const char* a, int v) { s += "phrase\t" + std::string(a) + "\t" + std::to_string((int64_t)(v * k) + 3) + "\n"; };
  phrase("とりあえず", 46); phrase("いい感じ", 31); phrase("そういえば", 19); phrase("ありがとうございます", 15); phrase("ちょっと待って", 9);
  return session::RecapData::Parse(s);
}

static std::string Profile() { const char* p = getenv("MIO_PROFILE"); return p ? p : "/tmp/mio-profile"; }

static void WriteFiles(bool longer, int many) {
  const std::string p = Profile();
  const std::string now_month = absl::FormatTime("%Y-%m", absl::Now(), absl::FixedTimeZone(9 * 3600));
  std::ofstream(p + "/monthly_recap.dat") << Month(now_month.c_str(), 0.71, true).Serialize();
  std::ofstream(p + "/monthly_recap_prev.dat") << Month("2026-11", 1.0, true).Serialize();
  std::ofstream(p + "/monthly_recap_archive.dat") << session::RecapData::SerializeMany({Month("2026-11", 1.0, true), Month("2026-10", 0.62, false)});
  const int64_t n = absl::ToUnixMillis(absl::Now());
  std::string s;
  auto add = [&](int64_t ago, char k, const char* a, const std::string& t) { s += std::to_string(n - ago * 1000) + "\t" + std::to_string(n - ago * 1000 + 1500) + "\t" + k + "\t" + a + "\t" + t + "\n"; };
  for (int i = many; i > 0; --i) add(200000 + i * 97, i % 7 == 0 ? 'd' : 't', i % 40 < 20 ? "chrome.exe" : "Code.exe", "見本の入力 " + std::to_string(i) + "。折り返しの様子も見るための、少し長めの文です。");
  if (longer) {
    add(260000, 't', "WINWORD.EXE", "来週の発表について、構成を考え直しました。");
    std::string t; for (int i = 0; i < 9; ++i) t += "とても長い文を続けて打ったときに、画面からはみ出さず、折り返して読めるかを確かめるための見本です。"; add(172000, 't', "notepad.exe", t);
    add(171000, 't', "a_very_long_application_name_without_any_space_in_it_1234567890.exe", "https://example.com/a/very/long/address/without/any/space/that/has/to/be/broken/somewhere/0123456789012345678901234567890123456789");
    add(90000, 't', "Slack.exe", "昨日の件、確認しました。");
  }
  add(9000, 't', "chrome.exe", "水脈　意味"); add(8800, 't', "chrome.exe", "舟の通る道");
  add(4300, 't', "notepad.exe", "買うもの\\n牛乳\\n卵\\n単三電池");
  add(1500, 't', "Discord.exe", "今日の夜、新しい版を出すよ"); add(1480, 'd', "Discord.exe", "明日の夜"); add(1470, 't', "Discord.exe", "ありがとう！");
  add(620, 't', "chrome.exe", "＊＊＊＊＊＊＊＊");
  add(300, 't', "Code.exe", "設定画面の余白をそろえる");
  add(130, 't', "notepad.exe", "明日の会議は"); add(120, 't', "notepad.exe", "2時からです。"); add(110, 'd', "notepad.exe", "2時からです。"); add(100, 't', "notepad.exe", "3時からです。");
  add(80, 't', "notepad.exe", "場所はいつもの部屋です。資料は前日までに送ります。もし都合が悪ければ、今日中に連絡してください。よろしくお願いします。");
  std::ofstream(p + "/typing_history.dat") << s;
}

int main(int c, char** v) {
  out = v[1];
  const QString mode = v[2];
  const bool dark = c > 3 && std::string(v[3]) == "dark";
  suffix = dark ? "-dark" : "";
  QApplication::setStyle(QStyleFactory::create("fusion"));
  QApplication app(c, v);
  PreviewPalette(&app, dark);
  // MIO_SWITCH: the theme changes while the window is open.
  if (getenv("MIO_SWITCH")) QTimer::singleShot(2500, [&] { PreviewPalette(&app, !dark); });
  const std::string prof = Profile();
  QDir(QString::fromStdString(prof)).removeRecursively();
  QDir().mkpath(QString::fromStdString(prof));
  if (mode == "long" || mode == "many" || mode == "show-long") setenv("MIO_MINUTES", "43200", 1);
  if (mode == "off") setenv("MIO_OFF", "1", 1);
  if (mode != "empty" && mode != "off") WriteFiles(mode == "long" || mode == "show-long", mode == "many" ? 20000 : 0);
  const auto hold = [](QDialog* d, int t) { for (auto* s : d->findChildren<QWidget*>("stage")) s->setProperty("t", t); };
  const auto next = [](QDialog* d) { for (auto* b : d->findChildren<QPushButton*>()) if (b->text() == "次へ") { b->click(); return; } };
  const auto wait = [](int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 5); };
  if (mode == "show-welcome") { gui::WelcomeDialog d(nullptr); return d.exec(); }
  if (mode == "show-recap") { gui::MonthlyRecapDialog d(nullptr, true); return d.exec(); }
  if (mode == "show-history" || mode == "show-long") { gui::TypingHistoryDialog d(nullptr); return d.exec(); }
  if (mode == "welcome") {
    gui::WelcomeDialog d(nullptr); d.show();
    for (int i = 0; i < 4; ++i) { const int at[] = {3300, 2200, 2400, 0}; hold(&d, getenv("MIO_T") ? atoi(getenv("MIO_T")) : at[i]); Shot(&d, QString("welcome%1").arg(i + 1)); next(&d); wait(400); }
  }
  if (mode == "frames") {
    gui::WelcomeDialog d(nullptr); d.show();
    for (int i = 0; i < 3; ++i) { for (int t = 0; t < 8000; t += 40) { hold(&d, t); Shot(&d, QString("p%1-%2").arg(i + 1).arg(t, 5, 10, QChar('0'))); } next(&d); wait(400); }
  }
  if (mode == "turn") {  // One page giving way to the next.
    gui::WelcomeDialog d(nullptr); d.show(); wait(3300); next(&d);
    QElapsedTimer t; t.start();
    for (int i = 0; t.elapsed() < 420; ++i) { d.grab().save(QString("%1/turn-%2.png").arg(out).arg(t.elapsed(), 4, 10, QChar('0'))); wait(16); }
  }
  if (mode == "recap") { gui::MonthlyRecapDialog d(nullptr, true); d.show(); Shot(&d, "recap"); d.findChild<QComboBox*>()->setCurrentIndex(0); Shot(&d, "recap-now"); d.findChild<QComboBox*>()->setCurrentIndex(2); Shot(&d, "recap-first"); }
  if (mode == "empty" || mode == "off") { gui::MonthlyRecapDialog d(nullptr, false); d.show(); Shot(&d, "recap-" + mode); gui::TypingHistoryDialog h(nullptr); h.show(); Shot(&h, "history-" + mode); }
  if (mode == "history" || mode == "long" || mode == "many") { QElapsedTimer t; t.start(); gui::TypingHistoryDialog d(nullptr); d.show(); Shot(&d, mode == "history" ? "history" : "history-" + mode); qInfo("%s: %lld ms", qPrintable(mode), t.elapsed()); }
  if (mode == "press") {
    int bad = 0;
    const auto check = [&bad](bool good, const char* what) { if (!good) ++bad; qInfo("%s %s", good ? "ok  " : "BAD ", what); };
    const auto stored = [&](const QString& t) { std::string d; session::TypingHistory::ReadStored(&d); return QString::fromStdString(d).contains(t); };
    {
      gui::TypingHistoryDialog d(nullptr); d.show(); wait(100);
      auto* list = d.findChild<QListWidget*>(); auto* view = list->viewport();
      QPushButton* undo = nullptr; for (auto* b : d.findChildren<QPushButton*>()) if (b->text() == "元に戻す") undo = b;
      const auto line = [&](const QString& t) -> QListWidgetItem* { const auto f = list->findItems(t, Qt::MatchContains); return f.isEmpty() ? nullptr : f.first(); };
      const auto at = [&](QListWidgetItem* i, int from_right) { const QRect r = list->visualItemRect(i); return QPoint(r.right() - from_right, r.top() + 14); };
      const auto send = [&](QEvent::Type e, QPoint p, Qt::MouseButton b, Qt::MouseButtons bs) { QMouseEvent m(e, QPointF(p), QPointF(view->mapToGlobal(p)), b, bs, Qt::NoModifier); QApplication::sendEvent(view, &m); };
      const auto move = [&](QPoint p) { send(QEvent::MouseMove, p, Qt::NoButton, Qt::NoButton); };
      const auto down = [&](QPoint p, bool twice = false) { send(twice ? QEvent::MouseButtonDblClick : QEvent::MouseButtonPress, p, Qt::LeftButton, Qt::LeftButton); };
      const auto up = [&](QPoint p) { send(QEvent::MouseButtonRelease, p, Qt::LeftButton, Qt::NoButton); };
      const int mark = 16 + 9, del = 16 + 48 + 52 - 22;  // from the right end of a line
      const QString a = "設定画面の余白", b = "今日の夜", e = "ありがとう！";
      const auto clip = [] { return QApplication::clipboard()->text(); };
      down(at(line(a), mark)); up(at(line(a), mark)); check(line(a) && clip().startsWith(a), "a press on the mark at once copies");
      move(at(line(b), mark)); wait(500); d.grab().save(out + "/press-over" + suffix + ".png");
      down(at(line(b), mark)); up(at(line(b), mark)); check(line(b) && clip().startsWith(b), "a press on the mark after a while copies");
      wait(2700);
      QApplication::clipboard()->clear();
      down(at(line(e), del)); up(at(line(e), del)); check(line(e) && clip() == e, "a finger where 消す will be copies");
      wait(2700); list->setCurrentItem(nullptr); QApplication::clipboard()->clear();
      move(at(line(a), del)); wait(60); down(at(line(a), del)); up(at(line(a), del)); check(line(a) != nullptr, "a quick click does not delete");
      wait(2700); list->setCurrentItem(nullptr); move(QPoint(5, 5)); QApplication::clipboard()->clear();
      const int before = list->count();
      move(at(line(a), del)); wait(400); const QPoint p = at(line(a), del); down(p); up(at(line(e), del)); check(line(a) && line(e) && clip().isEmpty(), "let go on another line: nothing");
      down(p); up(p); check(!line(a) && undo && undo->isVisible(), "消す deletes and offers 元に戻す");
      const int after = list->count(); down(p, true); up(p); check(list->count() == after && clip().isEmpty() && list->selectedItems().isEmpty(), "a double click deletes one line and copies nothing");
      wait(50); d.grab().save(out + "/press-deleted" + suffix + ".png");
      check(stored(a), "the record still has the line");
      undo->click(); check(line(a) && list->count() == before && !undo->isVisible(), "元に戻す brings it back");
      wait(700); move(QPoint(5, 5)); move(at(line(a), del)); wait(400); down(at(line(a), del)); up(at(line(a), del)); wait(6300);
      check(!line(a) && !undo->isVisible() && !stored(a), "after a while it is gone from the record");
      move(at(line(e), del)); wait(400); down(at(line(e), del)); up(at(line(e), del)); check(!line(e) && stored(e), "another one, not finished yet");
      QListWidgetItem* secret = line("＊＊＊"); QApplication::clipboard()->clear(); down(at(secret, mark)); up(at(secret, mark)); check(clip().isEmpty(), "nothing to copy on a password");
    }
    check(!stored("ありがとう！"), "closing the window finishes the deletion");
    qInfo("bad %d", bad);
    return bad;
  }
  if (mode == "apps") {
    gui::TypingHistoryDialog d(nullptr); d.show();
    QTimer::singleShot(400, [&] { if (auto* w = QApplication::activeModalWidget()) Shot(w, "history-apps"); std::_Exit(0); });
    for (auto* b : d.findChildren<QPushButton*>()) if (b->text().startsWith("記録しないアプリ")) b->click();
  }
  if (mode == "image") {
    const auto a = Month("2026-11", 1.0, true), b = Month("2026-10", 0.62, false), big = Month("2026-11", 14.7, true);
    gui::MonthlyRecapDialog::RenderImage(a, {}, &b).save(out + "/image.png");
    gui::MonthlyRecapDialog::RenderImage(big, {"今日", "確認", "デザイン", "明日", "動画", "変換", "水脈", "とりあえず", "いい感じ", "そういえば"}, nullptr).save(out + "/image-big.png");
    gui::MonthlyRecapDialog::RenderImage(Month("2026-10", 0.004, false), {}, nullptr).save(out + "/image-small.png");
    gui::MonthlyRecapDialog::RenderImage(session::RecapData::Parse("month\t2026-10\nchars\t12\napp\tnotepad.exe\t12\n"), {}, nullptr).save(out + "/image-none.png");
  }
  if (mode == "update") {  // Every step of the update, and 標準変換.
    using gui::mio::Notice;
    namespace upd = mozc::sakiyomi_update;
    const auto q = [](const std::string& t) { return QString::fromStdString(t); };
    const auto none = [] {};
    Notice n(nullptr, Qt::Window); n.show();
    n.Show("更新があるか確認しています…", "", Notice::kBusy, {{"閉じる", none}}); Shot(&n, "update-1checking");
    n.Show("最新の版です", q(upd::BuildIdForPeople("20261223-0024-daa5ba0", 540)), Notice::kNoBar, {{"閉じる", none, true}}); Shot(&n, "update-2latest");
    n.Show("新しい版があります", q(upd::VersionChangeText("20261223-0024-daa5ba0", "build-20261224-0310-abcdef0", 540)) + "\n\n開いている mio の画面は、更新のときに閉じます。", Notice::kNoBar, {{"ダウンロードして更新", none, true}, {"あとで", none}}, "current 20261223-0024 / latest 20261224-0310"); Shot(&n, "update-3found");
    n.Show(q(upd::DownloadProgressText(42, 100)), "ほかの作業を続けられます。", 42, {{"やめる", none}}); Shot(&n, "update-4downloading");
    n.Show("ダウンロードできました", "次に出る Windows の確認画面で「はい」を押してください。", Notice::kNoBar, {{"インストールを始める", none, true}, {"閉じる", none}}); Shot(&n, "update-5ready");
    const auto f = upd::CheckFailedMessage(false);
    n.Show(q(f.title), q(f.body), Notice::kNoBar, {{"もう一度試す", none, true}, {"ブラウザで開く", none}, {"閉じる", none}}, "WinHttpSendRequest 12007"); Shot(&n, "update-6failed");
    for (auto* b : n.findChildren<QPushButton*>()) if (b->text().startsWith("詳しく")) b->click();
    Shot(&n, "update-7detail");
    const auto done = upd::InstallMessage(upd::InstallOutcome::kDone);
    n.Show(q(done.title), q(done.body), Notice::kNoBar, {{"閉じる", none, true}}); Shot(&n, "update-8done");
    Notice p(nullptr, Qt::Tool | Qt::FramelessWindowHint); p.show();
    p.Show("標準変換にしました", "予測、グレーの文字、文脈に合わせた補正を止めています。もう一度選ぶと戻ります。", Notice::kNoBar, {}); Shot(&p, "update-9plain");
  }
  if (mode == "toast") {
    QTimer::singleShot(300, [&] { for (auto* w : QApplication::topLevelWidgets()) if (w->isVisible() && w->objectName() == "notice") Shot(w, "toast"); std::_Exit(0); });
    gui::RunMonthlyRecapToast(nullptr);
  }
  return 0;
}
