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


#include "gui/config_dialog/monthly_recap_dialog.h"

#include <QApplication>
#include <QColor>
#include <QDialog>
#include <QFileDialog>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QLocale>
#include <QStringList>
#include <QtGlobal>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "client/client.h"
#include "gui/config_dialog/welcome_dialog.h"
#include "client/client_interface.h"
#include "protocol/commands.pb.h"
#include "session/monthly_recap.h"

namespace mozc {
namespace gui {
namespace {

using ::mozc::session::MonthlyRecap;
using ::mozc::session::RecapData;

constexpr int kImageW = 1080;
constexpr int kImageH = 1350;
constexpr int kBlue = 0x2F5BEA;

// "2026-11" -> "2026年11月"
QString MonthText(const std::string& month) {
  const QString m = QString::fromStdString(month);
  const QStringList parts = m.split('-');
  if (parts.size() != 2) return m;
  return QStringLiteral("%1年%2月").arg(parts[0]).arg(parts[1].toInt());
}

QString Number(int64_t n) {
  return QLocale(QLocale::Japanese).toString(static_cast<qlonglong>(n));
}

QString BooksText(int64_t chars) {
  const double books = RecapData::Paperbacks(chars);
  return books < 0.1 ? QStringLiteral("文庫本 0.1冊分より少し手前")
                     : QStringLiteral("文庫本 %1冊分").arg(books, 0, 'f', 1);
}

// "2026-11" -> "2026-10" (empty when |month| is not YYYY-MM).
std::string MonthBefore(const std::string& month) {
  if (month.size() != 7 || month[4] != '-') return std::string();
  int y = std::atoi(month.substr(0, 4).c_str());
  int m = std::atoi(month.substr(5, 2).c_str());
  if (y <= 0 || m < 1 || m > 12) return std::string();
  if (--m == 0) {
    m = 12;
    --y;
  }
  return QStringLiteral("%1-%2")
      .arg(y, 4, 10, QChar('0'))
      .arg(m, 2, 10, QChar('0'))
      .toStdString();
}

// "+1,234" / "-56" / "±0"
QString Signed(int64_t n) {
  if (n == 0) return QStringLiteral("±0");
  return (n > 0 ? QStringLiteral("+") : QStringLiteral("-")) +
         Number(n > 0 ? n : -n);
}

QString Bar(double share) {
  const int n = std::max(1, static_cast<int>(share * 20 + 0.5));
  return QString(n, QChar(0x2588));
}

QFont MakeFont(int px, bool bold) {
  QFont f;
  f.setFamilies({QStringLiteral("Noto Sans JP"), QStringLiteral("Meiryo UI"),
                 QStringLiteral("Yu Gothic UI"), QStringLiteral("Segoe UI")});
  f.setPixelSize(px);
  f.setBold(bold);
  return f;
}

}  // namespace

// static
QImage MonthlyRecapDialog::RenderImage(const RecapData& data,
                                       const std::set<std::string>& hidden,
                                       const RecapData* before) {
  QImage image(kImageW, kImageH, QImage::Format_ARGB32);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);
  QLinearGradient g(0, 0, kImageW, kImageH);
  g.setColorAt(0.0, QColor(0x2F, 0x5B, 0xEA));
  g.setColorAt(1.0, QColor(0x1B, 0x37, 0xA8));
  p.fillRect(0, 0, kImageW, kImageH, g);

  const QColor white(255, 255, 255);
  const QColor soft(255, 255, 255, 190);
  p.setPen(soft);
  p.setFont(MakeFont(40, true));
  p.drawText(QRect(80, 70, 920, 60), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("sakiyomi"));
  p.setPen(white);
  p.setFont(MakeFont(76, true));
  p.drawText(QRect(80, 140, 920, 110), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("%1のまとめ").arg(MonthText(data.month())));

  // Big number card.
  p.setBrush(QColor(255, 255, 255, 235));
  p.setPen(Qt::NoPen);
  p.drawRoundedRect(QRect(80, 290, 920, 260), 36, 36);
  p.setPen(QColor(0x6B, 0x72, 0x80));
  p.setFont(MakeFont(34, false));
  p.drawText(QRect(120, 310, 840, 50), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("この月に打った文字"));
  p.setPen(QColor(kBlue));
  p.setFont(MakeFont(110, true));
  p.drawText(QRect(120, 360, 840, 120), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("%1字").arg(Number(data.chars())));
  p.setPen(QColor(0x1C, 0x20, 0x2C));
  p.setFont(MakeFont(38, true));
  p.drawText(QRect(120, 480, 840, 56), Qt::AlignLeft | Qt::AlignVCenter,
             BooksText(data.chars()));
  // 先月比: only against the calendar month just before.
  if (before != nullptr && before->month() == MonthBefore(data.month()) &&
      before->chars() > 0) {
    const RecapData::Comparison c = data.CompareWith(*before);
    p.setPen(QColor(kBlue));
    p.setFont(MakeFont(36, true));
    p.drawText(QRect(120, 480, 840, 56), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("先月より %1%").arg(
                   c.percent > 0 ? QStringLiteral("+%1").arg(c.percent)
                                 : QString::number(c.percent)));
  }

  // Words.
  int y = 590;
  p.setPen(white);
  p.setFont(MakeFont(44, true));
  p.drawText(QRect(80, y, 920, 60), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("よく使った言葉"));
  y += 70;
  p.setFont(MakeFont(46, true));
  int shown = 0;
  for (const auto& w : data.TopWords(30)) {
    if (hidden.count(w.first) || shown >= 6) continue;
    p.setPen(white);
    p.drawText(QRect(100, y, 620, 66), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("%1. %2").arg(shown + 1).arg(
                   QString::fromStdString(w.first)));
    p.setPen(soft);
    p.drawText(QRect(720, y, 280, 66), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("%1回").arg(Number(w.second)));
    y += 66;
    ++shown;
  }
  if (shown == 0) {
    p.setPen(soft);
    p.setFont(MakeFont(36, false));
    p.drawText(QRect(100, y, 880, 60), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("（まだ集計できる言葉がありません）"));
    y += 66;
  }

  // 口ぐせ.
  y = std::max(y + 20, 1010);
  std::vector<RecapData::Counted> habits;
  for (const auto& h : data.TopPhrases(10)) {
    if (!hidden.count(h.first)) habits.push_back(h);
    if (habits.size() >= 2) break;
  }
  p.setPen(white);
  p.setFont(MakeFont(40, true));
  p.drawText(QRect(80, 1000, 920, 54), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("口ぐせ"));
  p.setFont(MakeFont(38, false));
  int hy = 1058;
  for (const auto& h : habits) {
    p.drawText(QRect(100, hy, 880, 52), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("「%1」 %2回").arg(QString::fromStdString(h.first))
                   .arg(Number(h.second)));
    hy += 54;
  }
  if (habits.empty()) {
    p.setPen(soft);
    p.drawText(QRect(100, hy, 880, 52), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("（くり返し打った言い回しはまだありません）"));
  }

  // Footer: apps and saved keys.
  p.setPen(soft);
  p.setFont(MakeFont(32, false));
  QString apps;
  int count = 0;
  for (const auto& a : data.TopApps(3)) {
    if (data.chars() <= 0) break;
    if (count++) apps += QStringLiteral("　");
    apps += QStringLiteral("%1 %2%")
                .arg(QString::fromStdString(a.first))
                .arg(a.second * 100 / data.chars());
  }
  p.drawText(QRect(80, 1190, 920, 44), Qt::AlignLeft | Qt::AlignVCenter,
             apps.isEmpty() ? QString() : QStringLiteral("よく使ったアプリ　") + apps);
  p.setPen(white);
  p.setFont(MakeFont(38, true));
  p.drawText(QRect(80, 1240, 920, 56), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("sakiyomi で減らせたキー入力 %1回 ／ 次の言葉を選んだ %2回")
                 .arg(Number(data.keys_saved()))
                 .arg(Number(data.next_word_picks())));
  p.end();
  return image;
}

// static
bool MonthlyRecapDialog::ClearData(QWidget* parent,
                                   client::ClientInterface* client) {
  if (QMessageBox::Yes !=
      QMessageBox::question(
          parent, QStringLiteral("月末まとめ"),
          QStringLiteral("まとめに使ったデータ（今月ここまでの集計と、"
                         "比べるために残している過去の月のまとめ）"
                         "をすべて消します。元に戻せません。よろしいですか？"),
          QMessageBox::Yes | QMessageBox::No, QMessageBox::No)) {
    return false;
  }
  commands::SessionCommand command;
  command.set_type(commands::SessionCommand::RECORD_TYPING_HISTORY);
  command.set_monthly_recap_clear(true);
  commands::Output output;
  if (client == nullptr || !client->SendCommand(command, &output)) {
    // The server is not running: the files are the only copy.
    MonthlyRecap::DeleteFiles();
  }
  return true;
}

MonthlyRecapDialog::MonthlyRecapDialog(QWidget* parent, bool prefer_previous)
    : QDialog(parent), client_(client::ClientFactory::NewClient()) {
  setWindowTitle(QStringLiteral("月末まとめ"));
  auto* layout = new QVBoxLayout(this);

  month_ = new QComboBox(this);
  layout->addWidget(month_);
  empty_ = new QLabel(this);
  empty_->setWordWrap(true);
  layout->addWidget(empty_);
  summary_ = new QLabel(this);
  summary_->setTextFormat(Qt::RichText);
  summary_->setWordWrap(true);
  layout->addWidget(summary_);
  apps_ = new QLabel(this);
  apps_->setTextFormat(Qt::RichText);
  apps_->setWordWrap(true);
  layout->addWidget(apps_);
  compare_ = new QLabel(this);
  compare_->setTextFormat(Qt::RichText);
  compare_->setWordWrap(true);
  layout->addWidget(compare_);

  layout->addWidget(new QLabel(
      QStringLiteral("<b>よく使った言葉</b>（チェックを外した言葉は、保存する画像に出ません）"),
      this));
  words_ = new QListWidget(this);
  words_->setMinimumHeight(150);
  layout->addWidget(words_);
  layout->addWidget(new QLabel(
      QStringLiteral("<b>口ぐせ</b>（3回以上くり返した言い回し。こちらも外せます）"),
      this));
  phrases_ = new QListWidget(this);
  phrases_->setMaximumHeight(90);
  layout->addWidget(phrases_);
  auto* privacy = new QLabel(
      QStringLiteral("<b>集計は、暗号化して、このPCの中だけに保存します。</b>"
                     "打った文章そのものは残さず、回数だけを数えています。"),
      this);
  privacy->setWordWrap(true);
  layout->addWidget(privacy);

  auto* buttons = new QHBoxLayout();
  save_ = new QPushButton(QStringLiteral("画像を保存…"), this);
  clear_ = new QPushButton(QStringLiteral("まとめに使ったデータを消す"), this);
  close_ = new QPushButton(QStringLiteral("閉じる"), this);
  for (QPushButton* b : {save_, clear_, close_}) {
    b->setAutoDefault(false);
    b->setMinimumHeight(34);
  }
  save_->setStyleSheet(QStringLiteral(
      "QPushButton { background:#2F5BEA; color:white; font-weight:bold; "
      "padding:4px 16px; border-radius:6px; }"));
  buttons->addWidget(save_);
  buttons->addWidget(clear_);
  buttons->addStretch(1);
  buttons->addWidget(close_);
  layout->addLayout(buttons);

  // Which months exist: this month so far, the previous month and the months
  // kept for the comparison, newest first.
  months_ = MonthlyRecap::StoredMonths();
  std::string text;
  if (MonthlyRecap::ReadStored(false, &text)) {
    this_month_ = RecapData::Parse(text).month();
  }
  std::string prev_month;
  if (MonthlyRecap::ReadStored(true, &text)) {
    prev_month = RecapData::Parse(text).month();
  }
  int prefer_index = 0;
  for (size_t i = 0; i < months_.size(); ++i) {
    const std::string& m = months_[i].month();
    QString label;
    if (m == this_month_) {
      label = QStringLiteral("今月ここまで（%1）").arg(MonthText(m));
    } else if (m == prev_month) {
      label = QStringLiteral("先月のまとめ（%1）").arg(MonthText(m));
    } else {
      label = QStringLiteral("%1のまとめ").arg(MonthText(m));
    }
    month_->addItem(label, static_cast<int>(i));
    if (prefer_previous && m == prev_month) prefer_index = static_cast<int>(i);
  }
  if (!months_.empty()) month_->setCurrentIndex(prefer_index);

  QObject::connect(month_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                   this, [this](int) { Reload(); });
  QObject::connect(save_, &QPushButton::clicked, this,
                   [this]() { SaveImage(); });
  QObject::connect(clear_, &QPushButton::clicked, this, [this]() {
    if (ClearData(this, client_.get())) reject();
  });
  QObject::connect(close_, &QPushButton::clicked, this, [this]() { reject(); });
  Reload();
}

MonthlyRecapDialog::~MonthlyRecapDialog() = default;

// static
void MonthlyRecapDialog::Run(QWidget* parent, bool prefer_previous) {
  MonthlyRecapDialog dialog(parent, prefer_previous);
  dialog.exec();
}

void MonthlyRecapDialog::Reload() {
  words_->clear();
  phrases_->clear();
  has_current_ = month_->count() > 0;
  save_->setEnabled(has_current_);
  month_->setVisible(has_current_);
  if (!has_current_) {
    empty_->setText(QStringLiteral(
        "まだまとめを作れるだけの入力がありません。しばらく使うと、"
        "月が変わるときに「先月のまとめ」ができます。"
        "（設定の sakiyomi タブで、まとめを作る設定がオンか確認できます）"));
    summary_->clear();
    apps_->clear();
    compare_->clear();
    return;
  }
  empty_->clear();
  const int index = month_->currentData().toInt();
  current_ = months_[static_cast<size_t>(index)];
  before_ = static_cast<size_t>(index) + 1 < months_.size()
                ? &months_[static_cast<size_t>(index) + 1]
                : nullptr;
  summary_->setText(
      QStringLiteral(
          "<p style=\"font-size:11pt;\">この月に打った文字<br>"
          "<span style=\"font-size:22pt; font-weight:bold; color:#2F5BEA;\">"
          "%1字</span>　%2</p>"
          "<p>sakiyomi の予測・グレーの文字で減らせたキー入力："
          "<b>%3回</b>　次の言葉を選んだ回数：<b>%4回</b></p>")
          .arg(Number(current_.chars()), BooksText(current_.chars()),
               Number(current_.keys_saved()),
               Number(current_.next_word_picks())));
  QString apps = QStringLiteral("<b>よく使ったアプリ</b><br>");
  int shown = 0;
  for (const auto& a : current_.TopApps(5)) {
    if (current_.chars() <= 0) break;
    const double share = static_cast<double>(a.second) / current_.chars();
    apps += QStringLiteral("<span style=\"color:#2F5BEA;\">%1</span> %2 %3%<br>")
                .arg(Bar(share), QString::fromStdString(a.first).toHtmlEscaped())
                .arg(static_cast<int>(share * 100 + 0.5));
    ++shown;
  }
  apps_->setText(shown ? apps : QString());
  // 月ごとの比較: against the next older stored month.
  if (before_ != nullptr && before_->chars() > 0) {
    const RecapData::Comparison c = current_.CompareWith(*before_);
    QString html = QStringLiteral("<b>%1と比べて</b>").arg(
        MonthText(before_->month()));
    if (current_.month() == this_month_) {
      html += QStringLiteral("（今月はまだ途中です）");
    }
    html += QStringLiteral("<br>打った文字：<b>%1字</b>").arg(
        Signed(c.chars_diff));
    if (c.has_percent) {
      html += QStringLiteral("（%1%）").arg(
          c.percent > 0 ? QStringLiteral("+%1").arg(c.percent)
                        : QString::number(c.percent));
    }
    QStringList app_lines;
    for (const auto& a : c.apps) {
      app_lines << QStringLiteral("%1 %2%（%3）")
                       .arg(QString::fromStdString(a.app).toHtmlEscaped())
                       .arg(a.now_percent)
                       .arg(a.now_percent == a.before_percent
                                ? QStringLiteral("変わらず")
                                : QStringLiteral("%1%2").arg(
                                      a.now_percent > a.before_percent
                                          ? QStringLiteral("+")
                                          : QStringLiteral("-"))
                                      .arg(std::abs(a.now_percent -
                                                    a.before_percent)));
    }
    if (!app_lines.isEmpty()) {
      html += QStringLiteral("<br>アプリの割合：") +
              app_lines.join(QStringLiteral("、"));
    }
    QStringList words;
    for (const std::string& w : c.new_words) {
      words << QString::fromStdString(w).toHtmlEscaped();
    }
    html += QStringLiteral("<br>新しく上位に入った言葉：") +
            (words.isEmpty() ? QStringLiteral("なし")
                             : words.join(QStringLiteral("、")));
    compare_->setText(html);
  } else {
    compare_->setText(QStringLiteral(
        "前の月のまとめがたまると、ここで前の月と比べられます。"));
  }
  for (const auto& w : current_.TopWords(12)) {
    auto* item = new QListWidgetItem(
        QStringLiteral("%1　%2回").arg(QString::fromStdString(w.first),
                                       Number(w.second)),
        words_);
    item->setData(Qt::UserRole, QString::fromStdString(w.first));
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(Qt::Checked);
  }
  for (const auto& h : current_.TopPhrases(5)) {
    auto* item = new QListWidgetItem(
        QStringLiteral("「%1」　%2回").arg(QString::fromStdString(h.first),
                                          Number(h.second)),
        phrases_);
    item->setData(Qt::UserRole, QString::fromStdString(h.first));
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(Qt::Checked);
  }
}

void MonthlyRecapDialog::SaveImage() {
  if (!has_current_) return;
  std::set<std::string> hidden;
  for (QListWidget* list : {words_, phrases_}) {
    for (int i = 0; i < list->count(); ++i) {
      QListWidgetItem* item = list->item(i);
      if (item->checkState() != Qt::Checked) {
        hidden.insert(item->data(Qt::UserRole).toString().toStdString());
      }
    }
  }
  const QString default_name = QStringLiteral("sakiyomi-まとめ-%1.png")
                                   .arg(QString::fromStdString(current_.month()));
  const QString path = QFileDialog::getSaveFileName(
      this, QStringLiteral("画像を保存"), default_name,
      QStringLiteral("PNG (*.png)"));
  if (path.isEmpty()) return;
  const QImage image = RenderImage(current_, hidden, before_);
  if (image.save(path, "PNG")) {
    QMessageBox::information(
        this, windowTitle(),
        QStringLiteral("画像を保存しました。\n%1").arg(path));
  } else {
    QMessageBox::warning(this, windowTitle(),
                         QStringLiteral("画像を保存できませんでした。"));
  }
}

// ---- the small "先月のまとめができました" window ----
// Like every sakiyomi notice: on top, never takes focus, and waits while a
// full-screen app is in front.

int RunMonthlyRecapToast(QWidget* parent) {
  auto* toast = new QWidget(
      parent, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
  toast->setAttribute(Qt::WA_ShowWithoutActivating, true);
  toast->setAttribute(Qt::WA_DeleteOnClose, false);
  toast->setStyleSheet(QStringLiteral(
      "QWidget#toast { background:white; border:2px solid #2F5BEA; "
      "border-radius:12px; }"
      "QLabel { color:#1C202C; }"
      "QPushButton { padding:8px 18px; border-radius:6px; font-size:13px; }"));
  toast->setObjectName(QStringLiteral("toast"));
  auto* layout = new QVBoxLayout(toast);
  layout->setContentsMargins(18, 14, 18, 14);
  auto* title = new QLabel(
      QStringLiteral("<span style=\"font-size:15px; font-weight:bold; "
                     "color:#2F5BEA;\">先月のまとめができました</span>"),
      toast);
  auto* sub = new QLabel(
      QStringLiteral("先月、打った文字や使った言葉をふり返れます。"), toast);
  sub->setWordWrap(true);
  layout->addWidget(title);
  layout->addWidget(sub);
  auto* row = new QHBoxLayout();
  auto* open = new QPushButton(QStringLiteral("見る"), toast);
  open->setStyleSheet(QStringLiteral(
      "background:#2F5BEA; color:white; font-weight:bold;"));
  auto* later = new QPushButton(QStringLiteral("あとで"), toast);
  row->addWidget(open);
  row->addWidget(later);
  row->addStretch(1);
  layout->addLayout(row);
  toast->setFixedWidth(340);
  toast->adjustSize();
  if (QScreen* screen = QGuiApplication::primaryScreen()) {
    const QRect area = screen->availableGeometry();
    toast->move(area.right() - toast->width() - 16,
                area.bottom() - toast->height() - 16);
  }
  bool open_clicked = false;
  bool closed = false;
  QObject::connect(open, &QPushButton::clicked, toast, [&]() {
    open_clicked = true;
    closed = true;
    QApplication::quit();
  });
  QObject::connect(later, &QPushButton::clicked, toast, [&closed]() {
    closed = true;
    QApplication::quit();
  });
  // Shown for 30 seconds in all. While a full-screen app is in front the
  // toast stays hidden and the time does not run; after waiting 2 hours it
  // gives up (the recap can still be opened from the settings).
  constexpr int kCheckMs = 1000;
  constexpr int kShowMs = 30 * 1000;
  constexpr int kGiveUpMs = 2 * 60 * 60 * 1000;
  int shown_ms = 0;
  int waited_ms = 0;
  QTimer watch;
  const auto check = [&]() {
    if (closed) return;
    if (SakiyomiFullScreenAppActive()) {
      if (toast->isVisible()) toast->hide();
      waited_ms += kCheckMs;
      if (waited_ms >= kGiveUpMs) {
        closed = true;
        QApplication::quit();
      }
      return;
    }
    if (!toast->isVisible()) {
      toast->show();
      return;
    }
    shown_ms += kCheckMs;
    if (shown_ms >= kShowMs) {
      closed = true;
      QApplication::quit();
    }
  };
  QObject::connect(&watch, &QTimer::timeout, toast, check);
  QApplication::setQuitOnLastWindowClosed(false);
  watch.start(kCheckMs);
  check();
  QApplication::exec();
  watch.stop();
  toast->hide();
  if (open_clicked) MonthlyRecapDialog::Run(nullptr, /*prefer_previous=*/true);
  delete toast;
  return 0;
}

}  // namespace gui
}  // namespace mozc
