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


#include "gui/config_dialog/welcome_dialog.h"

#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

#include "gui/config_dialog/paste_learn_dialog.h"

namespace mozc {
namespace gui {
namespace {

constexpr int kPageCount = 4;
constexpr int kTarget = 44;  // touch target height

// A key name drawn like a key cap, in the accent colour.
QString Key(const QString& text) {
  return QStringLiteral(
             "<span style=\"background:#EEF2FF; color:#2F5BEA; "
             "font-weight:bold;\">&nbsp;%1&nbsp;</span>")
      .arg(text);
}

QString Em(const QString& text) {
  return QStringLiteral("<b style=\"color:#2F5BEA;\">%1</b>").arg(text);
}

QWidget* MakePage(const QString& title, const QString& body_html,
                  QWidget* extra, QWidget* parent) {
  auto* page = new QWidget(parent);
  auto* layout = new QVBoxLayout(page);
  layout->setContentsMargins(8, 8, 8, 8);
  auto* head = new QLabel(
      QStringLiteral("<span style=\"font-size:20px; font-weight:bold; "
                     "color:#1C202C;\">%1</span>")
          .arg(title),
      page);
  head->setTextFormat(Qt::RichText);
  head->setWordWrap(true);
  layout->addWidget(head);
  auto* body = new QLabel(body_html, page);
  body->setTextFormat(Qt::RichText);
  body->setWordWrap(true);
  body->setStyleSheet(QStringLiteral("font-size:15px; color:#1C202C;"));
  layout->addWidget(body);
  if (extra != nullptr) layout->addWidget(extra);
  layout->addStretch(1);
  return page;
}

}  // namespace

WelcomeDialog::WelcomeDialog(QWidget* parent) : QDialog(parent) {
  setWindowTitle(QStringLiteral("サキヨミ はじめに"));
  setMinimumSize(560, 400);
  setStyleSheet(QStringLiteral(
      "QDialog { background:white; }"
      "QPushButton { min-height:44px; padding:0 20px; border-radius:8px; "
      "font-size:15px; border:1px solid #C9D0E0; background:white; "
      "color:#2F5BEA; }"
      "QPushButton:hover { background:#F2F5FF; }"));
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(20, 16, 20, 16);

  pages_ = new QStackedWidget(this);

  // (a) the three keys.
  pages_->addWidget(MakePage(
      QStringLiteral("打つと、続きがうすく出ます"),
      QStringLiteral(
          "<p>うすいグレーの文字が、次に打ちそうな言葉です。</p>"
          "<p>グレーの文字を全部入れる：%1</p>"
          "<p>次の言葉の候補から選ぶ：%2</p>"
          "<p>グレーの文字を<b>1語だけ</b>入れる：%3</p>")
          .arg(Key(QStringLiteral("Enter")),
               Key(QStringLiteral("Ctrl")) + QStringLiteral("＋") +
                   Key(QStringLiteral("1〜9")),
               Key(QStringLiteral("Tab"))),
      nullptr, this));

  // (b) fixing a wrong candidate.
  pages_->addWidget(MakePage(
      QStringLiteral("違う変換が出たとき"),
      QStringLiteral(
          "<p>変な候補は、右クリックして %1 を選ぶと、もう出てきません。</p>"
          "<p>ひらがなにもどしたいとき：%2</p>")
          .arg(Em(QStringLiteral("「出さない」")), Key(QStringLiteral("F6"))),
      nullptr, this));

  // (c) paste past text.
  auto* paste = new QPushButton(
      QStringLiteral("過去の文章を貼り付けて覚えさせる…"), this);
  paste->setStyleSheet(QStringLiteral(
      "QPushButton { background:#2F5BEA; color:white; font-weight:bold; }"
      "QPushButton:hover { background:#244BC8; }"));
  QObject::connect(paste, &QPushButton::clicked, this,
                   [this]() { PasteLearnDialog::Run(this); });
  pages_->addWidget(MakePage(
      QStringLiteral("初日から、あなたの言葉で"),
      QStringLiteral(
          "<p>これまでに書いたメールやメモを貼り付けると、<b>初日から</b>"
          "あなたの言い回しを覚えた状態で始められます。</p>"
          "<p>貼り付けた文章そのものは保存しません。あとから設定の "
          "sakiyomi タブでもできます。</p>"),
      paste, this));

  // (d) privacy and the small helpers.
  pages_->addWidget(MakePage(
      QStringLiteral("安心して使えます"),
      QStringLiteral(
          "<p>%1</p>"
          "<p>更新があるかは、言語バーの %2 から確かめられます。</p>"
          "<p>%3：コピーした文字・ファイル・画像が、画面の端の取っ手から開く棚に並びます。ドラッグして別のアプリに入れられます。"
          "<br>%4：打った文字と消した文字をふり返れます（設定でオンにしたとき、"
          "暗号化してこのPCにだけ残します）。</p>")
          .arg(Em(QStringLiteral("打った文字は、このPCの外に出ません。")),
               Em(QStringLiteral("「更新を確認」")),
               Em(QStringLiteral("コピー棚")), Em(QStringLiteral("ドラレコ"))),
      nullptr, this));

  layout->addWidget(pages_, 1);

  auto* row = new QHBoxLayout();
  skip_ = new QPushButton(QStringLiteral("スキップ"), this);
  counter_ = new QLabel(this);
  counter_->setStyleSheet(QStringLiteral("color:#8A91A1; font-size:14px;"));
  back_ = new QPushButton(QStringLiteral("もどる"), this);
  next_ = new QPushButton(QStringLiteral("つぎへ"), this);
  next_->setStyleSheet(QStringLiteral(
      "QPushButton { background:#2F5BEA; color:white; font-weight:bold; }"
      "QPushButton:hover { background:#244BC8; }"));
  for (QPushButton* b : {skip_, back_, next_}) b->setAutoDefault(false);
  row->addWidget(skip_);
  row->addStretch(1);
  row->addWidget(counter_);
  row->addStretch(1);
  row->addWidget(back_);
  row->addWidget(next_);
  layout->addLayout(row);

  QObject::connect(skip_, &QPushButton::clicked, this, [this]() { reject(); });
  QObject::connect(back_, &QPushButton::clicked, this, [this]() {
    Go(pages_->currentIndex() - 1);
  });
  QObject::connect(next_, &QPushButton::clicked, this, [this]() {
    if (pages_->currentIndex() + 1 >= kPageCount) {
      accept();
    } else {
      Go(pages_->currentIndex() + 1);
    }
  });
  Go(0);
}

WelcomeDialog::~WelcomeDialog() = default;

// static
void WelcomeDialog::Run(QWidget* parent) {
  WelcomeDialog dialog(parent);
  dialog.exec();
}

void WelcomeDialog::Go(int page) {
  if (page < 0 || page >= kPageCount) return;
  pages_->setCurrentIndex(page);
  counter_->setText(QStringLiteral("%1 / %2").arg(page + 1).arg(kPageCount));
  back_->setEnabled(page > 0);
  next_->setText(page + 1 >= kPageCount ? QStringLiteral("はじめる")
                                        : QStringLiteral("つぎへ"));
}

}  // namespace gui
}  // namespace mozc
