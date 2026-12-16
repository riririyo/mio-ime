// Copyright 2026 Run with you contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//     * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//     * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//     * Neither the name of Google Inc. nor the names of its
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


#include "gui/config_dialog/typing_history_dialog.h"

#include <QAbstractItemView>
#include <QClipboard>
#include <QColor>
#include <QFont>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QComboBox>
#include <QDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "base/clock.h"
#include "client/client.h"
#include "client/client_interface.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "session/typing_history.h"

namespace mozc {
namespace gui {
namespace {

using ::mozc::session::TypingHistory;
using ::mozc::session::TypingHistoryEntry;
using ::mozc::session::TypingHistoryLog;

// A new heading starts when the application changes or nothing happened for
// this long.
constexpr int64_t kGroupGapMs = 60 * 1000;
constexpr int kStartRole = Qt::UserRole + 1;
constexpr int kTextRole = Qt::UserRole + 2;

QString TimeText(int64_t ms) {
  // Qt is built without its time zone support. Mozc's clock gives the local
  // zone (absl::LocalTimeZone() is not used on Windows).
  return QString::fromStdString(absl::FormatTime(
      "%H:%M:%S", absl::FromUnixMillis(ms), Clock::GetTimeZone()));
}

QString OneLine(const std::string& text) {
  QString s = QString::fromStdString(text);
  s.replace(QStringLiteral("\r\n"), QStringLiteral("↵"));
  s.replace(QStringLiteral("\n"), QStringLiteral("↵"));
  s.replace(QStringLiteral("\r"), QStringLiteral("↵"));
  s.replace(QStringLiteral("\t"), QStringLiteral(" "));
  if (s.size() > 160) s = s.left(160) + QStringLiteral("…");
  return s;
}

QString RetentionText(uint32_t minutes) {
  if (minutes >= 1440 && minutes % 1440 == 0) {
    return minutes == 1440 ? QStringLiteral("24時間")
                           : QStringLiteral("%1日").arg(minutes / 1440);
  }
  if (minutes >= 60 && minutes % 60 == 0) {
    return QStringLiteral("%1時間").arg(minutes / 60);
  }
  return QStringLiteral("%1分").arg(minutes);
}

// "C:\\Apps\\KeePass.EXE " -> "keepass.exe" (as the server compares them).
std::string NormalizeApp(const std::string& name) {
  std::string s = name;
  const size_t slash = s.find_last_of("\\/");
  if (slash != std::string::npos) s = s.substr(slash + 1);
  const size_t begin = s.find_first_not_of(" \t");
  if (begin == std::string::npos) return std::string();
  const size_t end = s.find_last_not_of(" \t");
  s = s.substr(begin, end - begin + 1);
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

std::vector<std::string> SplitApps(const std::string& list) {
  std::vector<std::string> out;
  size_t pos = 0;
  while (pos <= list.size()) {
    size_t end = list.find_first_of(",;\n\r \t", pos);
    if (end == std::string::npos) end = list.size();
    const std::string item = NormalizeApp(list.substr(pos, end - pos));
    if (!item.empty() &&
        std::find(out.begin(), out.end(), item) == out.end()) {
      out.push_back(item);
    }
    pos = end + 1;
  }
  return out;
}

// Changes one or two fields of the settings through the converter, the way
// the settings window saves, so that nothing else the user changed elsewhere
// is overwritten. Tried again when the settings changed in between.
bool SaveThroughServer(client::ClientInterface* client,
                       const std::function<void(config::Config*)>& change) {
  for (int attempt = 0; attempt < 3; ++attempt) {
    config::Config config;
    if (!client->GetConfig(&config)) return false;
    const config::Config before = config;
    change(&config);
    config::Config committed;
    const auto result = client->CompareAndSetConfig(before, config, &committed);
    if (result == commands::Output::CONFIG_UPDATE_SUCCESS ||
        result == commands::Output::CONFIG_UPDATE_UNKNOWN) {
      return true;
    }
    if (result != commands::Output::CONFIG_UPDATE_CONFLICT) return false;
  }
  return false;
}

}  // namespace

TypingHistoryDialog::TypingHistoryDialog(QWidget* parent)
    : QDialog(parent), client_(client::ClientFactory::NewClient()) {
  setWindowTitle(QStringLiteral("モジレコ（打った文字の記録）"));
  auto* layout = new QVBoxLayout(this);
  status_ = new QLabel(this);
  status_->setWordWrap(true);
  layout->addWidget(status_);
  // While recording is off: one button turns it on (no trip to the settings).
  off_box_ = new QWidget(this);
  {
    auto* row = new QHBoxLayout(off_box_);
    row->setContentsMargins(0, 0, 0, 0);
    auto* turn_on = new QPushButton(QStringLiteral("モジレコをオンにする"),
                                    off_box_);
    turn_on->setAutoDefault(false);
    turn_on->setMinimumHeight(36);
    turn_on->setStyleSheet(QStringLiteral(
        "QPushButton { background:#2F5BEA; color:white; font-weight:bold; "
        "padding:0 18px; border-radius:6px; }"
        "QPushButton:hover { background:#244BC8; }"));
    row->addWidget(turn_on);
    row->addStretch(1);
    QObject::connect(turn_on, &QPushButton::clicked, this,
                     [this]() { TurnOn(); });
  }
  off_box_->setVisible(false);
  layout->addWidget(off_box_);
  auto* privacy = new QLabel(
      QStringLiteral("<b>この記録は、暗号化して、このPCの中だけに保存します。"
                     "外には送りません。</b>"),
      this);
  privacy->setWordWrap(true);
  layout->addWidget(privacy);

  auto* filter_row = new QHBoxLayout();
  search_ = new QLineEdit(this);
  search_->setPlaceholderText(QStringLiteral("さがす（文字の一部を入れてください）"));
  search_->setClearButtonEnabled(true);
  app_filter_ = new QComboBox(this);
  app_filter_->addItem(QStringLiteral("すべてのアプリ"), QString());
  filter_row->addWidget(search_, 1);
  filter_row->addWidget(app_filter_);
  layout->addLayout(filter_row);

  auto* legend = new QLabel(
      QStringLiteral("新しい順です。<b>クリックすると、その文字をコピーします。</b>"
                     "<span style=\"color:#c62828;\">赤い文字</span>は"
                     "消した文字、パスワード欄の文字は＊で表示します。"),
      this);
  legend->setWordWrap(true);
  layout->addWidget(legend);

  list_ = new QListWidget(this);
  list_->setMinimumSize(600, 380);
  list_->setSelectionMode(QAbstractItemView::SingleSelection);
  layout->addWidget(list_, 1);

  flash_ = new QLabel(this);
  flash_->setMinimumHeight(24);
  layout->addWidget(flash_);

  // 記録しないアプリ: one check box per app.
  auto* apps_title = new QLabel(
      QStringLiteral("<b>記録しないアプリ</b>　チェックしたアプリで打った文字は"
                     "記録しません（そのアプリの今までの記録も消えます）。"
                     "コピー棚と月末まとめでも、このアプリは数えません。"),
      this);
  apps_title->setWordWrap(true);
  layout->addWidget(apps_title);
  apps_ = new QListWidget(this);
  apps_->setMaximumHeight(120);
  apps_->setSelectionMode(QAbstractItemView::NoSelection);
  layout->addWidget(apps_);
  auto* add_row = new QHBoxLayout();
  add_app_ = new QLineEdit(this);
  add_app_->setPlaceholderText(
      QStringLiteral("ほかのアプリを足す（例: keepass.exe）"));
  auto* add_button = new QPushButton(QStringLiteral("足す"), this);
  add_button->setAutoDefault(false);
  add_row->addWidget(add_app_, 1);
  add_row->addWidget(add_button);
  layout->addLayout(add_row);
  QObject::connect(add_button, &QPushButton::clicked, this,
                   [this]() { AddApp(); });
  QObject::connect(add_app_, &QLineEdit::returnPressed, this,
                   [this]() { AddApp(); });
  QObject::connect(apps_, &QListWidget::itemChanged, this,
                   [this](QListWidgetItem* item) {
                     const std::string app =
                         item->data(Qt::UserRole).toString().toStdString();
                     const bool checked = item->checkState() == Qt::Checked;
                     const auto it =
                         std::find(excluded_.begin(), excluded_.end(), app);
                     if (checked == (it != excluded_.end())) return;
                     if (checked) {
                       excluded_.push_back(app);
                     } else {
                       excluded_.erase(it);
                     }
                     SaveExcluded();
                   });

  auto* buttons = new QHBoxLayout();
  delete_button_ = new QPushButton(QStringLiteral("選んだ1件を消す"), this);
  clear_button_ = new QPushButton(QStringLiteral("すべて消す"), this);
  close_button_ = new QPushButton(QStringLiteral("閉じる"), this);
  for (QPushButton* b : {delete_button_, clear_button_, close_button_}) {
    b->setAutoDefault(false);
    b->setMinimumHeight(32);
  }
  delete_button_->setEnabled(false);
  buttons->addWidget(delete_button_);
  buttons->addWidget(clear_button_);
  buttons->addStretch(1);
  buttons->addWidget(close_button_);
  layout->addLayout(buttons);

  QObject::connect(list_, &QListWidget::itemClicked, this,
                   [this](QListWidgetItem* item) { CopySelected(item); });
  QObject::connect(list_, &QListWidget::itemSelectionChanged, this, [this]() {
    const auto items = list_->selectedItems();
    delete_button_->setEnabled(!items.isEmpty() &&
                               items.first()->data(kStartRole).isValid());
  });
  QObject::connect(search_, &QLineEdit::textChanged, this,
                   [this](const QString&) { Rebuild(); });
  QObject::connect(app_filter_,
                   QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                   [this](int) { Rebuild(); });
  QObject::connect(delete_button_, &QPushButton::clicked, this,
                   [this]() { DeleteSelected(); });
  QObject::connect(clear_button_, &QPushButton::clicked, this,
                   [this]() { ClearHistory(); });
  QObject::connect(close_button_, &QPushButton::clicked, this,
                   [this]() { reject(); });

  client_->CheckVersionOrRestartServer();
  config::Config config;
  if (client_->GetConfig(&config)) {
    enabled_ = config.run_with_you_typing_history();
    minutes_ = config.run_with_you_typing_history_minutes();
    excluded_ = SplitApps(config.run_with_you_typing_history_exclude_apps());
  }

  // The server writes the file shortly after typing stops; look again every
  // two seconds while the window is open.
  timer_ = new QTimer(this);
  timer_->setInterval(2000);
  QObject::connect(timer_, &QTimer::timeout, this,
                   [this]() { Refresh(false); });
  timer_->start();
  Refresh(true);
}

TypingHistoryDialog::~TypingHistoryDialog() = default;

// static
void TypingHistoryDialog::Run(QWidget* parent) {
  TypingHistoryDialog dialog(parent);
  dialog.exec();
}

void TypingHistoryDialog::ShowStatus(const QString& text, bool highlight) {
  flash_->setText(
      highlight ? QStringLiteral("<b style=\"color:#2F5BEA;\">%1</b>").arg(text)
                : text);
  QTimer::singleShot(2500, this, [this]() { flash_->clear(); });
}

void TypingHistoryDialog::Refresh(bool force) {
  std::string data;
  TypingHistory::ReadStored(&data);
  if (!force && has_data_ && data == last_data_) return;
  has_data_ = true;
  last_data_ = std::move(data);
  Rebuild();
}

void TypingHistoryDialog::Rebuild() {
  TypingHistoryLog log;
  log.SetRetentionMinutes(minutes_);
  log.Load(last_data_, absl::ToUnixMillis(absl::Now()));

  // Forget deletions that the file already reflects.
  std::set<int64_t> present;
  for (const TypingHistoryEntry& e : log.entries()) present.insert(e.start_ms);
  for (auto it = deleted_starts_.begin(); it != deleted_starts_.end();) {
    it = present.count(*it) ? std::next(it) : deleted_starts_.erase(it);
  }

  QString status;
  if (enabled_) {
    status = QStringLiteral("直近%1に打った文字と消した文字です。"
                            "古いものから順に自動で消えます。")
                 .arg(RetentionText(log.retention_minutes()));
  } else {
    status = QStringLiteral(
        "<b style=\"color:#c62828;\">モジレコはオフです。</b>"
        "オンにすると、打った文字と消した文字の記録を始めます。");
  }
  status_->setText(status);
  off_box_->setVisible(!enabled_);
  for (const TypingHistoryEntry& e : log.entries()) {
    const std::string app = NormalizeApp(e.app);
    if (!app.empty()) seen_apps_.insert(app);
  }
  RebuildApps();

  // The application filter keeps its choice; the list of apps is refreshed.
  const QString chosen_app = app_filter_->currentData().toString();
  {
    const QSignalBlocker blocker(app_filter_);
    app_filter_->clear();
    app_filter_->addItem(QStringLiteral("すべてのアプリ"), QString());
    std::set<std::string> apps;
    for (auto it = log.entries().rbegin(); it != log.entries().rend(); ++it) {
      if (!it->app.empty() && apps.insert(it->app).second) {
        app_filter_->addItem(QString::fromStdString(it->app),
                             QString::fromStdString(it->app));
      }
    }
    const int index = app_filter_->findData(chosen_app);
    app_filter_->setCurrentIndex(index < 0 ? 0 : index);
  }
  const QString app_wanted = app_filter_->currentData().toString();
  const QString needle = search_->text().trimmed();

  const int old_scroll = list_->verticalScrollBar()->value();
  list_->clear();
  std::string group_app;
  int64_t group_first = 0;  // start of the newest entry of the group
  bool in_group = false;
  bool any = false;
  for (auto it = log.entries().rbegin(); it != log.entries().rend(); ++it) {
    const TypingHistoryEntry& entry = *it;
    if (deleted_starts_.count(entry.start_ms)) continue;
    if (!app_wanted.isEmpty() &&
        QString::fromStdString(entry.app) != app_wanted) {
      continue;
    }
    const QString text = QString::fromStdString(entry.text);
    if (!needle.isEmpty() && !text.contains(needle, Qt::CaseInsensitive)) {
      continue;
    }
    any = true;
    // Newest first: a group goes on while the app is the same and entries
    // are close in time.
    if (!in_group || entry.app != group_app ||
        group_first - entry.last_ms > kGroupGapMs) {
      auto* header = new QListWidgetItem(
          QStringLiteral("%1　%2")
              .arg(TimeText(entry.start_ms),
                   entry.app.empty() ? QStringLiteral("（アプリ名なし）")
                                     : QString::fromStdString(entry.app)),
          list_);
      header->setFlags(Qt::ItemIsEnabled);
      QFont f = header->font();
      f.setBold(true);
      header->setFont(f);
      header->setForeground(QColor(0x2F, 0x5B, 0xEA));
      header->setBackground(QColor(0xEE, 0xF2, 0xFF));
      in_group = true;
      group_app = entry.app;
    }
    group_first = entry.start_ms;
    auto* item = new QListWidgetItem(
        (entry.deleted ? QStringLiteral("（消した）") : QString()) +
            OneLine(entry.text),
        list_);
    item->setData(kStartRole, static_cast<qlonglong>(entry.start_ms));
    item->setData(kTextRole, text);
    item->setToolTip(QStringLiteral("クリックでコピー"));
    if (entry.deleted) item->setForeground(QColor(0xC6, 0x28, 0x28));
  }
  if (!any) {
    auto* empty = new QListWidgetItem(
        has_data_ && last_data_.empty() ? QStringLiteral("まだ記録はありません。")
                                        : QStringLiteral("見つかりませんでした。"),
        list_);
    empty->setFlags(Qt::NoItemFlags);
  }
  list_->verticalScrollBar()->setValue(old_scroll);
  clear_button_->setEnabled(!log.empty());
}

void TypingHistoryDialog::CopySelected(QListWidgetItem* item) {
  if (item == nullptr || !item->data(kStartRole).isValid()) return;
  QGuiApplication::clipboard()->setText(item->data(kTextRole).toString());
  ShowStatus(QStringLiteral("コピーしました"), true);
}

void TypingHistoryDialog::DeleteSelected() {
  const auto items = list_->selectedItems();
  if (items.isEmpty() || !items.first()->data(kStartRole).isValid()) return;
  const int64_t start_ms = items.first()->data(kStartRole).toLongLong();
  commands::SessionCommand command;
  command.set_type(commands::SessionCommand::RECORD_TYPING_HISTORY);
  command.set_typing_history_delete_start_ms(start_ms);
  commands::Output output;
  if (!client_->SendCommand(command, &output)) {
    // The server is not running: the file is the only copy.
    TypingHistory::DeleteEntryInFile(start_ms);
  }
  deleted_starts_.insert(start_ms);
  Rebuild();
  ShowStatus(QStringLiteral("1件消しました"), false);
}

void TypingHistoryDialog::ClearHistory() {
  const QMessageBox::StandardButton answer = QMessageBox::question(
      this, windowTitle(),
      QStringLiteral("モジレコの記録をすべて消します。元に戻せません。"
                     "よろしいですか？"),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  if (answer != QMessageBox::Yes) return;
  commands::SessionCommand command;
  command.set_type(commands::SessionCommand::RECORD_TYPING_HISTORY);
  command.set_typing_history_clear(true);
  commands::Output output;
  if (!client_->SendCommand(command, &output)) {
    // The server is not running: the file is the only copy.
    TypingHistory::DeleteFiles();
  }
  last_data_.clear();
  deleted_starts_.clear();
  Rebuild();
}

void TypingHistoryDialog::TurnOn() {
  const bool saved = SaveThroughServer(client_.get(), [](config::Config* c) {
    c->set_run_with_you_typing_history(true);
  });
  if (!saved) {
    QMessageBox::warning(
        this, windowTitle(),
        QStringLiteral("オンにできませんでした。少し待ってから、もう一度"
                       "おしてください。"));
    return;
  }
  enabled_ = true;
  Rebuild();
  ShowStatus(QStringLiteral("モジレコをオンにしました"), true);
}

void TypingHistoryDialog::RebuildApps() {
  std::vector<std::string> apps = excluded_;
  for (const std::string& app : seen_apps_) {
    if (std::find(apps.begin(), apps.end(), app) == apps.end()) {
      apps.push_back(app);
    }
  }
  const QSignalBlocker blocker(apps_);
  const int old_scroll = apps_->verticalScrollBar()->value();
  apps_->clear();
  for (const std::string& app : apps) {
    auto* item = new QListWidgetItem(QString::fromStdString(app), apps_);
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
    item->setData(Qt::UserRole, QString::fromStdString(app));
    const bool excluded =
        std::find(excluded_.begin(), excluded_.end(), app) != excluded_.end();
    item->setCheckState(excluded ? Qt::Checked : Qt::Unchecked);
  }
  if (apps.empty()) {
    auto* empty = new QListWidgetItem(
        QStringLiteral("（記録したアプリが、ここに並びます）"), apps_);
    empty->setFlags(Qt::NoItemFlags);
  }
  apps_->verticalScrollBar()->setValue(old_scroll);
}

void TypingHistoryDialog::AddApp() {
  bool changed = false;
  for (const std::string& app : SplitApps(add_app_->text().toStdString())) {
    if (std::find(excluded_.begin(), excluded_.end(), app) == excluded_.end()) {
      excluded_.push_back(app);
      changed = true;
    }
  }
  add_app_->clear();
  if (!changed) return;
  RebuildApps();
  SaveExcluded();
}

void TypingHistoryDialog::SaveExcluded() {
  std::string joined;
  for (const std::string& app : excluded_) {
    if (!joined.empty()) joined += ", ";
    joined += app;
  }
  const bool saved =
      SaveThroughServer(client_.get(), [&joined](config::Config* c) {
        c->set_run_with_you_typing_history_exclude_apps(joined);
      });
  if (saved) {
    ShowStatus(QStringLiteral("記録しないアプリを保存しました"), false);
  } else {
    QMessageBox::warning(
        this, windowTitle(),
        QStringLiteral("記録しないアプリを保存できませんでした。少し待って"
                       "から、もう一度ためしてください。"));
  }
}

}  // namespace gui
}  // namespace mozc
