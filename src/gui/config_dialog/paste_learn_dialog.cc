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

#include "gui/config_dialog/paste_learn_dialog.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "base/file_util.h"
#include "base/system_util.h"
#include "client/client.h"
#include "client/client_interface.h"
#include "gui/config_dialog/mio_style.h"
#include "prediction/personal_text_import.h"
#include "protocol/config.pb.h"

namespace mozc {
namespace gui {
namespace {

namespace pti = ::mozc::prediction::personal_text_import;

QString Number(size_t n) {
  // "1,234"
  return QLocale(QLocale::Japanese, QLocale::Japan)
      .toString(static_cast<qlonglong>(n));
}

// Merges `rows` into continuation_personal.tsv in the user profile folder.
// The file is replaced atomically (written to ".tmp" first, then renamed), so
// the IME never reads half a file. Returns false on any error; the existing
// file is then left as it was.
bool MergeIntoPersonalTable(const std::vector<pti::PersonalRow>& rows,
                            pti::MergeStats* stats) {
  const std::string path = FileUtil::JoinPath(
      SystemUtil::GetUserProfileDirectory(), pti::kPersonalTableFileName);
  std::string existing;
  absl::StatusOr<std::string> contents = FileUtil::GetContents(path);
  if (contents.ok()) {
    existing = *std::move(contents);
  } else if (FileUtil::FileExists(path).ok()) {
    // It is there but cannot be read: do not overwrite it.
    return false;
  }
  const std::string merged = pti::MergePersonalTable(existing, rows, stats);
  const std::string tmp = path + ".tmp";
  if (!FileUtil::SetContents(tmp, merged).ok()) {
    FileUtil::UnlinkIfExists(tmp).IgnoreError();
    return false;
  }
  if (!FileUtil::AtomicRename(tmp, path).ok()) {
    FileUtil::UnlinkIfExists(tmp).IgnoreError();
    return false;
  }
  return true;
}

}  // namespace

PasteLearnDialog::PasteLearnDialog(QWidget* parent)
    : QDialog(parent), client_(client::ClientFactory::NewClient()) {
  setWindowTitle(QStringLiteral("前に書いた文章から覚える"));
  mio::FollowTheme(this, [this]() { setStyleSheet(mio::WindowStyle()); });
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(24, 22, 24, 20);
  layout->setSpacing(0);
  const auto add_text = [this, layout](const QString& text, const char* role) {
    auto* label = new QLabel(text, this);
    label->setProperty("role", role);
    label->setWordWrap(true);
    layout->addWidget(label);
    return label;
  };
  add_text(QStringLiteral("前に書いた文章から覚える"), "title");
  layout->addSpacing(6);
  add_text(QStringLiteral(
               "自分で書いたチャットやメール、メモを貼り付けると、言い回しと"
               "言葉のつながりを覚えます。端末内で処理し、<b>貼った文章"
               "そのものは保存しません。</b>"),
           "");
  layout->addSpacing(14);
  editor_ = new QPlainTextEdit(this);
  editor_->setPlaceholderText(QStringLiteral("ここに貼り付けてください"));
  editor_->setAccessibleName(QStringLiteral("覚えさせる文章"));
  editor_->setTabChangesFocus(true);
  editor_->setMinimumSize(560, 240);
  layout->addWidget(editor_, 1);
  layout->addSpacing(10);
  add_text(QStringLiteral(
               "ほかの人が書いた文章は貼らないでください。一度に覚えるのは "
               "%1個までです。珍しい名前は、違う読みで覚えることがあります。"
               "覚えた内容は、設定の「自分の情報」の下で消せます。")
               .arg(Number(pti::kMaxHistoryEntries)),
           "sub");
  layout->addSpacing(16);
  // What came of it stands beside the buttons, so that nothing moves.
  auto* buttons = new QHBoxLayout();
  buttons->setSpacing(8);
  result_ = new QLabel(this);
  result_->setWordWrap(true);
  buttons->addWidget(result_, 1);
  buttons->addSpacing(16);
  close_button_ = new QPushButton(QStringLiteral("閉じる"), this);
  learn_button_ = new QPushButton(QStringLiteral("覚えさせる"), this);
  mio::SetKind(close_button_, mio::Kind::kPlain);
  mio::SetKind(learn_button_, mio::Kind::kPrimary);
  for (QPushButton* button : {close_button_, learn_button_}) {
    button->setMinimumWidth(96);
    mio::PressWithEnter(button);
    buttons->addWidget(button, 0, Qt::AlignBottom);
  }
  layout->addLayout(buttons);
  resize(640, 480);

  QObject::connect(learn_button_, &QPushButton::clicked, this,
                   [this]() { Learn(); });
  QObject::connect(close_button_, &QPushButton::clicked, this,
                   [this]() { reject(); });
}

PasteLearnDialog::~PasteLearnDialog() = default;

// static
void PasteLearnDialog::Run(QWidget* parent) {
  PasteLearnDialog dialog(parent);
  dialog.exec();
}

void PasteLearnDialog::Learn() {
  const QString kLearningOff = QStringLiteral(
      "入力の学習がオフになっているため、覚えられませんでした。"
      "（設定の「辞書」の学習の設定で変えられます）");

  std::vector<std::string> texts;
  {
    const QByteArray utf8 = editor_->toPlainText().toUtf8();
    texts = pti::SplitIntoTexts(
        absl::string_view(utf8.constData(), static_cast<size_t>(utf8.size())));
  }
  if (texts.empty()) {
    result_->setText(QStringLiteral("文章が貼り付けられていません。"));
    return;
  }
  bool truncated = false;
  const std::vector<std::string> entries =
      pti::HistoryEntries(texts, pti::kMaxHistoryEntries, &truncated);

  // The server refuses ADD_USER_HISTORY when history learning is off or in
  // incognito mode (SessionHandler::AddUserHistory). Ask first, so that
  // nothing is sent in that case.
  client_->CheckVersionOrRestartServer();
  config::Config config;
  if (!client_->GetConfig(&config)) {
    result_->setText(QStringLiteral(
        "変換サーバーに接続できなかったため、覚えられませんでした。"));
    return;
  }
  if (config.incognito_mode() ||
      config.history_learning_level() != config::Config::DEFAULT_HISTORY ||
      !config.use_history_suggest()) {
    result_->setText(kLearningOff);
    return;
  }

  learn_button_->setEnabled(false);
  close_button_->setEnabled(false);
  result_->clear();

  // 1. Phrases and words into the user history, one at a time.
  size_t accepted = 0;
  bool canceled = false;
  if (!entries.empty()) {
    QProgressDialog progress(QStringLiteral("覚えています…"),
                             QStringLiteral("中止"), 0,
                             static_cast<int>(entries.size()), this);
    progress.setWindowTitle(windowTitle());
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setValue(0);
    for (size_t i = 0; i < entries.size(); ++i) {
      if (progress.wasCanceled()) {
        canceled = true;
        break;
      }
      if (client_->AddUserHistory("", entries[i])) ++accepted;
      progress.setValue(static_cast<int>(i + 1));
      QCoreApplication::processEvents();
    }
    progress.setValue(static_cast<int>(entries.size()));
    if (accepted > 0) {
      // Write the history file now (it is otherwise written later).
      client_->SyncData();
    }
  }

  learn_button_->setEnabled(true);
  close_button_->setEnabled(true);

  if (!entries.empty() && accepted == 0 && !canceled) {
    result_->setText(kLearningOff);
    return;
  }

  // 2. Word pairs into continuation_personal.tsv (not after a cancel).
  pti::MergeStats stats;
  bool table_failed = false;
  if (!canceled) {
    const std::vector<pti::PersonalRow> rows = pti::BuildRows(texts);
    if (!rows.empty() && !MergeIntoPersonalTable(rows, &stats)) {
      table_failed = true;
    }
  }

  QString message;
  if (canceled) {
    message = QStringLiteral("途中で中止しました（%1個の言い回しは覚えました）。")
                  .arg(Number(accepted));
  } else {
    message =
        QStringLiteral("%1個の言い回しと %2組の言葉のつながりを覚えました。")
            .arg(Number(accepted), Number(stats.added + stats.raised));
    if (truncated) {
      message += QStringLiteral(
                     "一度に覚えるのは %1個までのため、残りの言い回しは"
                     "覚えていません。")
                     .arg(Number(pti::kMaxHistoryEntries));
    }
    if (table_failed) {
      message += QStringLiteral("言葉のつながりの保存には失敗しました。");
    }
  }
  result_->setText(message);
  // Do not keep the pasted text around longer than needed.
  editor_->clear();
}

}  // namespace gui
}  // namespace mozc
