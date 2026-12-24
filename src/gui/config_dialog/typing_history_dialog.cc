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
#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QElapsedTimer>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QString>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTextOption>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "absl/time/civil_time.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "base/clock.h"
#include "client/client.h"
#include "client/client_interface.h"
#include "gui/config_dialog/feature_picture.h"
#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "session/typing_history.h"

namespace mozc {
namespace gui {
namespace {

using ::mozc::session::TypingHistory;
using ::mozc::session::TypingHistoryEntry;
using ::mozc::session::TypingHistoryLog;

// A new burst starts when the application or the day changes or nothing
// happened for this long.
constexpr int64_t kGroupGapMs = 60 * 1000;
// Entries added to the list at a time.
constexpr size_t kPage = 400;

constexpr int kKindRole = Qt::UserRole + 1;    // Kind
constexpr int kStartRole = Qt::UserRole + 2;   // entry: start_ms
constexpr int kTextRole = Qt::UserRole + 3;    // entry: the whole text
constexpr int kSideRole = Qt::UserRole + 4;    // burst: the time
constexpr int kDeletedRole = Qt::UserRole + 5;  // entry: was deleted
enum Kind { kDay = 1, kBurst = 2, kEntry = 3, kNothing = 4 };

// Qt is built without its time zone support. Mozc's clock gives the local
// zone (absl::LocalTimeZone() is not used on Windows).
QString TimeText(int64_t ms) {
  return QString::fromStdString(absl::FormatTime(
      "%H:%M", absl::FromUnixMillis(ms), Clock::GetTimeZone()));
}

absl::CivilDay DayOf(int64_t ms) {
  return absl::ToCivilDay(absl::FromUnixMillis(ms), Clock::GetTimeZone());
}

// "今日　12月22日（火）"
QString DayText(absl::CivilDay day, absl::CivilDay today) {
  static const char* const kDays[] = {"月", "火", "水", "木", "金", "土", "日"};
  const QString date =
      QStringLiteral("%1月%2日（%3）")
          .arg(day.month())
          .arg(day.day())
          .arg(QString::fromUtf8(
              kDays[static_cast<int>(absl::GetWeekday(day))]));
  if (day == today) return QStringLiteral("今日　") + date;
  if (day == today - 1) return QStringLiteral("昨日　") + date;
  return date;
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

// ---- the list ----

constexpr int kListSide = 16;
constexpr int kTimeWidth = 56;
constexpr int kTextLeft = kListSide + kTimeWidth;
constexpr int kMostLines = 12;
constexpr int kLine = 22;

// Draws a day, a burst (time and application) or an entry. An entry wraps;
// under the pointer it shows コピー and 消す.
class RecordDelegate : public QStyledItemDelegate {
 public:
  explicit RecordDelegate(QListWidget* list)
      : QStyledItemDelegate(list), list_(list) {}

  enum class Part { kNone, kCopy, kDelete };

  QSize sizeHint(const QStyleOptionViewItem&,
                 const QModelIndex& index) const override {
    const int width = list_->viewport()->width();
    switch (index.data(kKindRole).toInt()) {
      case kDay:
        return QSize(width, index.row() == 0 ? 44 : 56);
      case kBurst:
        return QSize(width, 34);
      case kEntry:
        break;
      default:
        return QSize(width, 120);
    }
    QTextLayout layout;
    const int lines =
        Lay(&layout, index.data(Qt::DisplayRole).toString(), width);
    return QSize(width, lines * kLine + 6);
  }

  void paint(QPainter* p, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    const mio::Theme& t = mio::CurrentTheme();
    const QRect r = option.rect;
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    const QString text = index.data(Qt::DisplayRole).toString();
    switch (index.data(kKindRole).toInt()) {
      case kDay: {
        if (index.row() > 0) {
          p->fillRect(QRect(r.left(), r.top() + 6, r.width(), 1), t.line);
        }
        p->setPen(t.ink);
        p->setFont(mio::Font(14, QFont::DemiBold));
        p->drawText(QRect(r.left() + kListSide, r.bottom() - 34,
                          r.width() - 2 * kListSide, 28),
                    Qt::AlignLeft | Qt::AlignVCenter, text);
        break;
      }
      case kBurst:
        p->setFont(mio::Font(12));
        p->setPen(t.sub);
        p->drawText(QRect(r.left() + kListSide, r.top() + 10, kTimeWidth, 20),
                    Qt::AlignLeft | Qt::AlignVCenter,
                    index.data(kSideRole).toString());
        p->setFont(mio::Font(12, QFont::DemiBold));
        p->setPen(t.accent);
        p->drawText(QRect(r.left() + kTextLeft, r.top() + 10,
                          r.width() - kTextLeft - kListSide, 20),
                    Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(
                        text, Qt::ElideRight,
                        r.width() - kTextLeft - kListSide));
        break;
      case kEntry:
        PaintEntry(p, option, index, text);
        break;
      default:
        p->setPen(t.sub);
        p->setFont(mio::Font(14));
        p->drawText(r, Qt::AlignCenter, text);
        break;
    }
    p->restore();
  }

  // Which of the two words at the right end of the entry is at |pos|.
  Part At(const QRect& r, const QPoint& pos) const {
    if (CopyRect(r).contains(pos)) return Part::kCopy;
    if (DeleteRect(r).contains(pos)) return Part::kDelete;
    return Part::kNone;
  }

  // Only its length was recorded: there is nothing to copy.
  static bool IsPassword(const QString& text) {
    return !text.isEmpty() && text.count(QChar(0xFF0A)) == text.size();
  }

  // "コピーしました" on the entry that began at |start_ms| (0: none).
  void SetCopied(int64_t start_ms) { copied_ = start_ms; }
  int64_t copied() const { return copied_; }

 private:
  // "コピー" stands where the copy mark is while the mouse is elsewhere: a
  // press on the mark copies, also a quick one. "消す" is left of it.
  static QRect CopyRect(const QRect& r) {
    return QRect(r.right() - kListSide - 48, r.top() + 2, 52, 24);
  }
  static QRect DeleteRect(const QRect& r) {
    return QRect(CopyRect(r).left() - 52, r.top() + 2, 44, 24);
  }

  // Breaks |text| into lines; returns how many are drawn.
  static int Lay(QTextLayout* layout, const QString& text, int width) {
    layout->setText(text);
    layout->setFont(mio::Font(14));
    QTextOption wrap;
    wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout->setTextOption(wrap);
    layout->beginLayout();
    int lines = 0;
    const int room = std::max(80, width - kTextLeft - kListSide - 24);
    while (lines < kMostLines) {
      QTextLine line = layout->createLine();
      if (!line.isValid()) break;
      line.setLineWidth(room);
      line.setPosition(QPointF(0, lines * kLine));
      ++lines;
    }
    layout->endLayout();
    return std::max(1, lines);
  }

  void PaintEntry(QPainter* p, const QStyleOptionViewItem& option,
                  const QModelIndex& index, const QString& text) const {
    const mio::Theme& t = mio::CurrentTheme();
    const QRect r = option.rect;
    const bool over = option.state.testFlag(QStyle::State_MouseOver);
    const bool chosen = option.state.testFlag(QStyle::State_Selected);
    const bool gone = index.data(kDeletedRole).toBool();
    const bool copied =
        copied_ != 0 && index.data(kStartRole).toLongLong() == copied_;
    QColor ground = t.card;
    if (over) ground = t.hover;
    if (chosen) ground = t.accent_soft;
    if (over || chosen) {
      p->setPen(Qt::NoPen);
      p->setBrush(ground);
      p->drawRoundedRect(QRectF(r).adjusted(kTextLeft - 8, 0, -8, 0), 5, 5);
    }
    QTextLayout layout;
    const int lines = Lay(&layout, text, r.width());
    QFont font = mio::Font(14);
    font.setStrikeOut(gone);
    layout.setFont(font);
    const QFontMetrics m(font);
    p->setPen(gone ? t.danger : t.ink);
    const QPointF at(r.left() + kTextLeft,
                     r.top() + 3 + (kLine - m.height()) / 2.0);
    for (int i = 0; i < lines && i < layout.lineCount(); ++i) {
      const QTextLine line = layout.lineAt(i);
      const bool cut = i + 1 == kMostLines &&
                       line.textStart() + line.textLength() < text.size();
      if (!cut) {
        line.draw(p, at);
        continue;
      }
      p->setFont(font);
      p->drawText(QPointF(at.x(), at.y() + line.y() + m.ascent()),
                  m.elidedText(text.mid(line.textStart()), Qt::ElideRight,
                               static_cast<int>(line.width())));
    }
    if (!over && !chosen && !copied) {
      if (IsPassword(text)) {
        if (lines == 1) {
          p->setFont(mio::Font(12));
          p->setPen(t.sub);
          p->drawText(QPointF(at.x() + layout.lineAt(0).naturalTextWidth() + 12,
                              at.y() + m.ascent()),
                      QStringLiteral("パスワード"));
        }
        return;
      }
      // A press on the line copies it.
      const QPointF mark(r.right() - kListSide - 9, r.top() + 9);
      p->setPen(QPen(t.faint, 1.2));
      p->setBrush(Qt::NoBrush);
      p->drawRoundedRect(QRectF(mark.x() - 3, mark.y() - 3, 8, 9), 1.5, 1.5);
      p->setBrush(t.card);
      p->drawRoundedRect(QRectF(mark.x(), mark.y(), 8, 9), 1.5, 1.5);
      return;
    }
    // The words lie on the text: its end fades out under them.
    const QRect del = DeleteRect(r);
    const QRect copy = CopyRect(r);
    p->setFont(mio::Font(12, QFont::DemiBold));
    const QString done = QStringLiteral("コピーしました");
    const int from = copied ? r.right() - kListSide -
                                  p->fontMetrics().horizontalAdvance(done)
                            : del.left();
    QLinearGradient fade(from - 28, 0, from - 4, 0);
    QColor clear = ground;
    clear.setAlpha(0);
    fade.setColorAt(0, clear);
    fade.setColorAt(1, ground);
    p->fillRect(QRect(from - 28, r.top() + 3, r.right() - 12 - from + 28,
                      kLine),
                fade);
    if (copied) {
      p->setPen(t.accent);
      p->drawText(QRect(from, r.top() + 2, 120, 24),
                  Qt::AlignLeft | Qt::AlignVCenter, done);
      return;
    }
    const QPoint mouse =
        list_->viewport()->mapFromGlobal(QCursor::pos());
    const auto word = [&](const QRect& where, const QString& s,
                          const QColor& color) {
      QFont f = mio::Font(12, QFont::DemiBold);
      f.setUnderline(over && where.contains(mouse));
      p->setFont(f);
      p->setPen(color);
      p->drawText(where, Qt::AlignCenter, s);
    };
    if (!IsPassword(text)) word(copy, QStringLiteral("コピー"), t.accent);
    word(del, QStringLiteral("消す"), t.danger);
  }

  QListWidget* const list_;
  int64_t copied_ = 0;
};

QLabel* MakeLabel(const QString& text, const char* role, QWidget* parent) {
  auto* label = new QLabel(text, parent);
  label->setProperty("role", role);
  label->setTextFormat(Qt::RichText);
  label->setWordWrap(true);
  return label;
}

}  // namespace

TypingHistoryDialog::TypingHistoryDialog(QWidget* parent)
    : QDialog(parent), client_(client::ClientFactory::NewClient()) {
  setWindowTitle(QStringLiteral("モジレコ"));
  mio::FollowTheme(this, [this]() { setStyleSheet(mio::WindowStyle()); });
  setMinimumSize(480, 420);
  resize(680, std::min(680, screen()->availableGeometry().height() - 60));
  shown_most_ = kPage;

  client_->CheckVersionOrRestartServer();
  config::Config config;
  if (client_->GetConfig(&config)) {
    enabled_ = config.run_with_you_typing_history();
    minutes_ = config.run_with_you_typing_history_minutes();
    excluded_ = SplitApps(config.run_with_you_typing_history_exclude_apps());
  }

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(24, 20, 24, 20);
  layout->setSpacing(16);
  pages_ = new QStackedWidget(this);
  pages_->addWidget(BuildRecords());
  pages_->addWidget(BuildOff());
  layout->addWidget(pages_, 1);

  auto* buttons = new QHBoxLayout();
  buttons->setSpacing(8);
  clear_button_ = new QPushButton(QStringLiteral("すべて消す…"), this);
  mio::SetKind(clear_button_, mio::Kind::kDanger);
  tell_ = new QLabel(this);
  tell_->setProperty("role", "sub");
  buttons->addWidget(clear_button_);
  buttons->addWidget(tell_);
  // For a line that was just deleted. The line leaves the record when this
  // button goes, or when the window closes.
  undo_ = new QPushButton(QStringLiteral("元に戻す"), this);
  mio::SetKind(undo_, mio::Kind::kPlain);
  QSizePolicy keep = undo_->sizePolicy();
  keep.setRetainSizeWhenHidden(true);
  undo_->setSizePolicy(keep);
  undo_->hide();
  buttons->addWidget(undo_);
  buttons->addStretch(1);
  QObject::connect(undo_, &QPushButton::clicked, this,
                   [this]() { UndoDelete(); });
  layout->addLayout(buttons);
  QObject::connect(clear_button_, &QPushButton::clicked, this,
                   [this]() { ClearHistory(); });
  tell_timer_ = new QTimer(this);
  tell_timer_->setSingleShot(true);
  QObject::connect(tell_timer_, &QTimer::timeout, this, [this]() {
    tell_->clear();
    FinishDelete();
    static_cast<RecordDelegate*>(list_->itemDelegate())->SetCopied(0);
    list_->viewport()->update();
  });

  // The server writes the file shortly after typing stops; look again every
  // two seconds while the window is open.
  timer_ = new QTimer(this);
  timer_->setInterval(2000);
  QObject::connect(timer_, &QTimer::timeout, this,
                   [this]() { Refresh(false); });
  timer_->start();
  Refresh(true);
}

TypingHistoryDialog::~TypingHistoryDialog() { FinishDelete(); }

QWidget* TypingHistoryDialog::BuildRecords() {
  auto* page = new QWidget(this);
  auto* column = new QVBoxLayout(page);
  column->setContentsMargins(0, 0, 0, 0);
  column->setSpacing(0);
  auto* top = new QHBoxLayout();
  top->setSpacing(8);
  status_ = new QLabel(page);
  status_->setProperty("role", "title");
  top->addWidget(status_);
  top->addWidget(mio::MakeInfoMark(
      QStringLiteral("暗号化して端末内に保存し、外部には送信しません。"
                     "古いものから順に消えます。"),
      page));
  top->addStretch(1);
  column->addLayout(top);
  column->addSpacing(14);

  auto* row = new QHBoxLayout();
  row->setSpacing(8);
  search_ = new QLineEdit(page);
  search_->setPlaceholderText(QStringLiteral("記録の中を検索"));
  search_->setAccessibleName(QStringLiteral("記録の中を検索"));
  search_->setClearButtonEnabled(true);
  app_filter_ = new mio::Select(page);
  app_filter_->setAccessibleName(QStringLiteral("アプリで絞り込む"));
  app_filter_->setMaximumWidth(200);
  app_filter_->addItem(QStringLiteral("すべてのアプリ"), QString());
  exclude_button_ = new QPushButton(page);
  mio::SetKind(exclude_button_, mio::Kind::kPlain);
  row->addWidget(search_, 1);
  row->addWidget(app_filter_);
  row->addWidget(exclude_button_);
  column->addLayout(row);
  column->addSpacing(10);
  list_ = new QListWidget(page);
  list_->setItemDelegate(new RecordDelegate(list_));
  list_->setSelectionMode(QAbstractItemView::SingleSelection);
  list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  // Always there: the lines would break anew each time it comes and goes.
  list_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
  QObject::connect(list_->verticalScrollBar(), &QScrollBar::rangeChanged, this,
                   [this](int, int) { MarkScrollBar(); });
  list_->setResizeMode(QListView::Adjust);
  list_->verticalScrollBar()->setSingleStep(24);
  list_->setMouseTracking(true);
  list_->viewport()->installEventFilter(this);
  list_->installEventFilter(this);
  list_->setAccessibleName(QStringLiteral("記録"));
  column->addWidget(list_, 1);

  QObject::connect(exclude_button_, &QPushButton::clicked, this,
                   [this]() { EditExcluded(); });
  const auto again = [this]() {
    shown_most_ = kPage;
    Rebuild();
    list_->scrollToTop();
  };
  QObject::connect(search_, &QLineEdit::textChanged, this,
                   [again](const QString&) { again(); });
  QObject::connect(app_filter_,
                   QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                   [again](int) { again(); });
  QObject::connect(list_->verticalScrollBar(), &QScrollBar::valueChanged, this,
                   [this](int value) {
                     const QScrollBar* bar = list_->verticalScrollBar();
                     if (!more_ || value < bar->maximum() - bar->pageStep()) {
                       return;
                     }
                     more_ = false;  // once per page
                     QTimer::singleShot(0, this, [this]() {
                       shown_most_ += kPage;
                       Rebuild();
                     });
                   });
  return page;
}

QWidget* TypingHistoryDialog::BuildOff() {
  auto* page = new QWidget(this);
  auto* column = new QVBoxLayout(page);
  column->setContentsMargins(0, 0, 0, 0);
  column->setSpacing(6);
  column->addWidget(new FeaturePicture(
      FeaturePicture::Kind::kHistory,
      []() { return FeaturePicture::State(); }, page));
  column->addSpacing(14);
  column->addWidget(
      MakeLabel(QStringLiteral("モジレコはオフです"), "title", page));
  column->addWidget(MakeLabel(
      QStringLiteral("オンにすると、打った文字と消した文字を記録し、あとから"
                     "見返せます。記録は暗号化して端末内に保存し、外部には"
                     "送信しません。"),
      "", page));
  column->addSpacing(14);
  auto* turn_on = new QPushButton(QStringLiteral("モジレコをオンにする"), page);
  mio::SetKind(turn_on, mio::Kind::kPrimary);
  column->addWidget(turn_on, 0, Qt::AlignLeft);
  column->addStretch(1);
  QObject::connect(turn_on, &QPushButton::clicked, this,
                   [this]() { TurnOn(); });
  return page;
}

// static
void TypingHistoryDialog::Run(QWidget* parent) {
  TypingHistoryDialog dialog(parent);
  dialog.exec();
}

void TypingHistoryDialog::Tell(const QString& text, int ms) {
  tell_->setText(text);
  tell_timer_->start(ms);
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
  const std::deque<TypingHistoryEntry>& entries = log.entries();

  // Forget deletions that the file already reflects.
  std::set<int64_t> present;
  for (const TypingHistoryEntry& e : entries) present.insert(e.start_ms);
  for (auto it = deleted_starts_.begin(); it != deleted_starts_.end();) {
    it = present.count(*it) ? std::next(it) : deleted_starts_.erase(it);
  }

  const bool was_off = pages_->currentIndex() == 1;
  pages_->setCurrentIndex(enabled_ ? 0 : 1);
  // Only as high as its few words while it is off; room for the list, around
  // the same middle, once it is turned on.
  if (!enabled_ && !isVisible()) {
    resize(640, 340);
  } else if (enabled_ && was_off) {
    const QRect room = screen()->availableGeometry();
    const QSize size(680, std::min(680, room.height() - 60));
    move(pos().x() - (size.width() - width()) / 2,
         std::max(room.top() + 8,
                  pos().y() - (size.height() - height()) / 2));
    resize(size);
  }
  clear_button_->setVisible(enabled_);
  status_->setText(QStringLiteral("直近%1に打った文字")
                       .arg(RetentionText(log.retention_minutes())));
  ShowExcludedCount();

  // The application filter keeps its choice; the list of apps is refreshed.
  const QString chosen = app_filter_->currentData().toString();
  {
    const QSignalBlocker blocker(app_filter_);
    app_filter_->clear();
    app_filter_->addItem(QStringLiteral("すべてのアプリ"), QString());
    std::set<std::string> apps;
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
      const std::string app = NormalizeApp(it->app);
      if (!app.empty() && apps.insert(app).second) {
        seen_apps_.insert(app);
        app_filter_->addItem(mio::AppName(it->app), QString::fromStdString(app));
      }
    }
    const int index = app_filter_->findData(chosen);
    app_filter_->setCurrentIndex(index < 0 ? 0 : index);
    app_filter_->updateGeometry();
  }
  const std::string wanted = app_filter_->currentData().toString().toStdString();
  const QString needle = search_->text().trimmed();

  // What stands at the top of the view stays there when new text comes in
  // above it.
  const int old_value = list_->verticalScrollBar()->value();
  int64_t anchor = 0;
  int anchor_y = 0;
  if (old_value > 0) {
    for (int y = 4; y < list_->viewport()->height(); y += 12) {
      const QListWidgetItem* item = list_->itemAt(kTextLeft + 4, y);
      if (item != nullptr && item->data(kKindRole).toInt() == kEntry) {
        anchor = item->data(kStartRole).toLongLong();
        anchor_y = list_->visualItemRect(item).top();
        break;
      }
    }
  }
  const QListWidgetItem* current = list_->currentItem();
  const int64_t chosen_start =
      current != nullptr ? current->data(kStartRole).toLongLong() : 0;

  const QSignalBlocker blocker(list_->verticalScrollBar());
  list_->setUpdatesEnabled(false);
  list_->clear();
  const auto add = [this](Kind kind, const QString& text) {
    auto* item = new QListWidgetItem(text, list_);
    item->setData(kKindRole, kind);
    item->setFlags(kind == kEntry ? Qt::ItemIsEnabled | Qt::ItemIsSelectable
                                  : Qt::NoItemFlags);
    return item;
  };
  QListWidgetItem* anchor_item = nullptr;
  QListWidgetItem* chosen_item = nullptr;
  const absl::CivilDay today =
      absl::ToCivilDay(Clock::GetAbslTime(), Clock::GetTimeZone());
  std::vector<const TypingHistoryEntry*> burst;  // newest first
  bool any_day = false;
  absl::CivilDay day;
  size_t shown = 0;
  const auto flush = [&]() {
    if (burst.empty()) return;
    const TypingHistoryEntry& first = *burst.back();
    const absl::CivilDay its_day = DayOf(first.start_ms);
    if (!any_day || its_day != day) {
      add(kDay, DayText(its_day, today));
      any_day = true;
      day = its_day;
    }
    auto* head = add(kBurst, first.app.empty()
                                 ? QStringLiteral("アプリ名なし")
                                 : mio::AppName(first.app));
    head->setData(kSideRole, TimeText(first.start_ms));
    for (auto it = burst.rbegin(); it != burst.rend(); ++it) {
      const TypingHistoryEntry& e = **it;
      QString text = QString::fromStdString(e.text);
      const QString whole = text;
      text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
      text.replace(QChar('\r'), QChar('\n'));
      text.replace(QChar('\t'), QChar(' '));
      // QTextLayout breaks a line only at this one.
      text.replace(QChar('\n'), QChar(QChar::LineSeparator));
      auto* item = add(kEntry, text);
      item->setData(kStartRole, static_cast<qlonglong>(e.start_ms));
      item->setData(kTextRole, whole);
      item->setData(kDeletedRole, e.deleted);
      item->setData(Qt::AccessibleTextRole,
                    e.deleted ? QStringLiteral("消した文字：") + whole : whole);
      if (e.start_ms == anchor) anchor_item = item;
      if (e.start_ms == chosen_start) chosen_item = item;
    }
    burst.clear();
  };
  more_ = false;
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    const TypingHistoryEntry& entry = *it;
    if (deleted_starts_.count(entry.start_ms)) continue;
    if (!wanted.empty() && NormalizeApp(entry.app) != wanted) continue;
    if (!needle.isEmpty() &&
        !QString::fromStdString(entry.text)
             .contains(needle, Qt::CaseInsensitive)) {
      continue;
    }
    if (!burst.empty() &&
        (entry.app != burst.back()->app ||
         burst.back()->start_ms - entry.last_ms > kGroupGapMs ||
         DayOf(entry.start_ms) != DayOf(burst.back()->start_ms))) {
      flush();
      if (shown >= shown_most_) {
        more_ = true;
        break;
      }
    }
    burst.push_back(&entry);
    ++shown;
  }
  flush();
  if (shown == 0) {
    add(kNothing, needle.isEmpty() && wanted.empty()
                      ? QStringLiteral("まだ記録はありません。文字を入力すると、"
                                       "ここに並びます。")
                      : QStringLiteral("見つかりませんでした。"));
  }
  if (chosen_item != nullptr) list_->setCurrentItem(chosen_item);
  list_->setUpdatesEnabled(true);
  if (old_value > 0) {
    list_->doItemsLayout();
    if (anchor_item != nullptr) {
      list_->verticalScrollBar()->setValue(
          list_->verticalScrollBar()->value() +
          list_->visualItemRect(anchor_item).top() - anchor_y);
    } else {
      list_->verticalScrollBar()->setValue(old_value);
    }
  }
  clear_button_->setEnabled(!log.empty());
  MarkScrollBar();
}

void TypingHistoryDialog::MarkScrollBar() {
  // Its place stays, but nothing to pull is shown when all lines fit.
  QScrollBar* bar = list_->verticalScrollBar();
  const bool idle = bar->maximum() <= 0;
  if (bar->property("idle").toBool() == idle) return;
  bar->setProperty("idle", idle);
  bar->style()->unpolish(bar);
  bar->style()->polish(bar);
}

bool TypingHistoryDialog::eventFilter(QObject* object, QEvent* event) {
  if (list_ != nullptr && object == list_->viewport()) {
    if (event->type() == QEvent::MouseMove) {
      const auto* mouse = static_cast<QMouseEvent*>(event);
      const QListWidgetItem* item = list_->itemAt(mouse->position().toPoint());
      const bool entry =
          item != nullptr && item->data(kKindRole).toInt() == kEntry;
      list_->viewport()->setCursor(entry ? Qt::PointingHandCursor
                                         : Qt::ArrowCursor);
      if (entry) list_->viewport()->update(list_->visualItemRect(item));
      const int64_t start_ms =
          entry ? item->data(kStartRole).toLongLong() : 0;
      if (start_ms != over_start_) {
        over_start_ = start_ms;
        over_since_.start();
      }
    } else if (event->type() == QEvent::Leave) {
      over_start_ = 0;
    } else if (event->type() == QEvent::MouseButtonPress ||
               event->type() == QEvent::MouseButtonDblClick) {
      const auto* mouse = static_cast<QMouseEvent*>(event);
      pressed_start_ = 0;
      const QPoint pos = mouse->position().toPoint();
      const QListWidgetItem* item = list_->itemAt(pos);
      // The second click of a double click on "消す" is on the next line.
      again_ = deleted_since_.isValid() && deleted_since_.elapsed() < kAgainMs;
      if (again_) return true;
      if (mouse->button() == Qt::LeftButton && item != nullptr &&
          item->data(kKindRole).toInt() == kEntry) {
        const auto* look = static_cast<RecordDelegate*>(list_->itemDelegate());
        pressed_start_ = item->data(kStartRole).toLongLong();
        pressed_delete_ = CanSeeDelete(item) &&
                          look->At(list_->visualItemRect(item), pos) ==
                              RecordDelegate::Part::kDelete;
      }
    } else if (event->type() == QEvent::MouseButtonRelease) {
      if (std::exchange(again_, false)) return true;
      const auto* mouse = static_cast<QMouseEvent*>(event);
      const QPoint pos = mouse->position().toPoint();
      QListWidgetItem* item = list_->itemAt(pos);
      // Let go on another line: nothing.
      if (mouse->button() == Qt::LeftButton && item != nullptr &&
          item->data(kKindRole).toInt() == kEntry &&
          item->data(kStartRole).toLongLong() ==
              std::exchange(pressed_start_, 0)) {
        if (!pressed_delete_) {
          Copy(item);
        } else {
          const auto* look =
              static_cast<RecordDelegate*>(list_->itemDelegate());
          if (look->At(list_->visualItemRect(item), pos) ==
              RecordDelegate::Part::kDelete) {
            Delete(item);
            return true;  // the item is gone
          }
        }
      }
    }
  } else if (object == list_ && event->type() == QEvent::KeyPress) {
    const auto* key = static_cast<QKeyEvent*>(event);
    QListWidgetItem* item = list_->currentItem();
    if (item != nullptr && item->data(kKindRole).toInt() == kEntry) {
      if (key->key() == Qt::Key_Delete) {
        // The keyboard goes on from the next line, or the one before.
        const int row = list_->row(item);
        const auto entry_from = [this](int at, int step) -> QListWidgetItem* {
          for (; at >= 0 && at < list_->count(); at += step) {
            QListWidgetItem* other = list_->item(at);
            if (other->data(kKindRole).toInt() == kEntry) return other;
          }
          return nullptr;
        };
        QListWidgetItem* neighbor = entry_from(row + 1, 1);
        if (neighbor == nullptr) neighbor = entry_from(row - 1, -1);
        if (neighbor != nullptr) list_->setCurrentItem(neighbor);
        Delete(item);
        return true;
      }
      if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
          key->matches(QKeySequence::Copy)) {
        Copy(item);
        return true;
      }
    }
    if (key->matches(QKeySequence::Undo) && waiting_delete_ != 0) {
      UndoDelete();
      return true;
    }
  }
  return QDialog::eventFilter(object, event);
}

bool TypingHistoryDialog::CanSeeDelete(const QListWidgetItem* item) const {
  if (item->data(kKindRole).toInt() != kEntry) return false;
  const int64_t start_ms = item->data(kStartRole).toLongLong();
  // "コピーしました" stands there now.
  if (static_cast<RecordDelegate*>(list_->itemDelegate())->copied() ==
      start_ms) {
    return false;
  }
  // The words come with the mouse, or stay on the chosen line. A finger and a
  // quick click come before them, and a line that moved up under the mouse is
  // not the one that was meant.
  return item == list_->currentItem() ||
         (over_start_ == start_ms && over_since_.isValid() &&
          over_since_.elapsed() >= kSeenMs);
}

void TypingHistoryDialog::Copy(QListWidgetItem* item) {
  if (RecordDelegate::IsPassword(item->data(kTextRole).toString())) return;
  FinishDelete();
  QGuiApplication::clipboard()->setText(item->data(kTextRole).toString());
  static_cast<RecordDelegate*>(list_->itemDelegate())
      ->SetCopied(item->data(kStartRole).toLongLong());
  list_->viewport()->update();
  tell_->clear();
  tell_timer_->start(kTellMs);
}

void TypingHistoryDialog::Delete(QListWidgetItem* item) {
  FinishDelete();
  waiting_delete_ = item->data(kStartRole).toLongLong();
  deleted_starts_.insert(waiting_delete_);
  static_cast<RecordDelegate*>(list_->itemDelegate())->SetCopied(0);
  over_start_ = 0;
  deleted_since_.start();
  Rebuild();
  Tell(QStringLiteral("1件消しました"), kUndoMs);
  undo_->show();
}

void TypingHistoryDialog::UndoDelete() {
  deleted_starts_.erase(std::exchange(waiting_delete_, 0));
  undo_->hide();
  tell_->clear();
  tell_timer_->stop();
  Rebuild();
  list_->setFocus();
}

void TypingHistoryDialog::FinishDelete() {
  const int64_t start_ms = std::exchange(waiting_delete_, 0);
  undo_->hide();
  if (start_ms == 0) return;
  commands::SessionCommand command;
  command.set_type(commands::SessionCommand::RECORD_TYPING_HISTORY);
  command.set_typing_history_delete_start_ms(start_ms);
  commands::Output output;
  if (!client_->SendCommand(command, &output)) {
    // The server is not running: the file is the only copy.
    TypingHistory::DeleteEntryInFile(start_ms);
  }
}

void TypingHistoryDialog::ClearHistory() {
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("モジレコの記録をすべて消しますか？"),
                    QStringLiteral("元に戻せません。"),
                    QStringLiteral("すべて消す"))) {
    return;
  }
  commands::SessionCommand command;
  command.set_type(commands::SessionCommand::RECORD_TYPING_HISTORY);
  command.set_typing_history_clear(true);
  commands::Output output;
  if (!client_->SendCommand(command, &output)) {
    // The server is not running: the file is the only copy.
    TypingHistory::DeleteFiles();
  }
  waiting_delete_ = 0;
  undo_->hide();
  last_data_.clear();
  deleted_starts_.clear();
  Rebuild();
  Tell(QStringLiteral("すべて消しました"));
}

void TypingHistoryDialog::TurnOn() {
  const bool saved = SaveThroughServer(client_.get(), [](config::Config* c) {
    c->set_run_with_you_typing_history(true);
  });
  if (!saved) {
    mio::Say(
        this, windowTitle(),
        QStringLiteral("オンにできませんでした。少し待ってから、もう一度"
                       "押してください。"));
    return;
  }
  enabled_ = true;
  Rebuild();
  Tell(QStringLiteral("モジレコをオンにしました"));
}

// ---- 記録しないアプリ ----

void TypingHistoryDialog::ShowExcludedCount() {
  exclude_button_->setText(
      excluded_.empty()
          ? QStringLiteral("記録しないアプリ…")
          : QStringLiteral("記録しないアプリ（%1）…").arg(excluded_.size()));
}

void TypingHistoryDialog::EditExcluded() {
  QDialog dialog(this);
  dialog.setWindowTitle(QStringLiteral("記録しないアプリ"));
  auto* layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(24, 20, 24, 20);
  layout->setSpacing(12);
  layout->addWidget(MakeLabel(
      QStringLiteral("オンにしたアプリの文字は、モジレコ、コピー棚、月末まとめ"
                     "に残しません。<br><b>これまでの記録も消えます。</b>"),
      "", &dialog));
  auto* area = new QScrollArea(&dialog);
  area->setWidgetResizable(true);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto* inner = new QWidget;
  inner->setObjectName(QStringLiteral("page"));
  auto* column = new QVBoxLayout(inner);
  column->setContentsMargins(0, 0, 0, 0);
  auto* card = new mio::Card(inner);
  column->addWidget(card);
  column->addStretch(1);
  area->setWidget(inner);
  const auto add_row = [this, card](const std::string& app) {
    const QString name = mio::AppName(app);
    const QString file = QString::fromStdString(app);
    auto* control = new mio::Switch(name, card);
    control->setChecked(std::find(excluded_.begin(), excluded_.end(), app) !=
                        excluded_.end());
    card->Add(new mio::Row(
        name.toHtmlEscaped(),
        name.compare(file, Qt::CaseInsensitive) == 0 ? QString()
                                                     : file.toHtmlEscaped(),
        control, card));
    QObject::connect(
        control, &QCheckBox::toggled, this, [this, app, control](bool on) {
          const std::vector<std::string> before = excluded_;
          const auto it = std::find(excluded_.begin(), excluded_.end(), app);
          if (on && it == excluded_.end()) excluded_.push_back(app);
          if (!on && it != excluded_.end()) excluded_.erase(it);
          if (SaveExcluded()) return;
          excluded_ = before;
          const QSignalBlocker blocker(control);
          control->setChecked(!on);
          control->update();
        });
  };
  std::vector<std::string> apps = excluded_;
  for (const std::string& app : seen_apps_) {
    if (std::find(apps.begin(), apps.end(), app) == apps.end()) {
      apps.push_back(app);
    }
  }
  for (const std::string& app : apps) add_row(app);
  card->setVisible(!apps.empty());

  auto* add_line = new QHBoxLayout();
  add_line->setSpacing(8);
  auto* name = new QLineEdit(&dialog);
  name->setPlaceholderText(QStringLiteral("一覧にないアプリ（例：keepass.exe）"));
  name->setAccessibleName(QStringLiteral("追加するアプリの名前"));
  auto* add = new QPushButton(QStringLiteral("追加"), &dialog);
  mio::SetKind(add, mio::Kind::kPlain);
  add->setEnabled(false);
  add_line->addWidget(name, 1);
  add_line->addWidget(add);
  // Above the list: it stays in place while the list grows.
  layout->addLayout(add_line);
  layout->addWidget(area, 1);
  QObject::connect(name, &QLineEdit::textChanged, add,
                   [add](const QString& text) {
                     add->setEnabled(!text.trimmed().isEmpty());
                   });
  const auto add_typed = [this, name, card, area, inner, &apps, add_row]() {
    const std::vector<std::string> before = excluded_;
    std::vector<std::string> fresh;
    for (const std::string& app : SplitApps(name->text().toStdString())) {
      if (std::find(excluded_.begin(), excluded_.end(), app) ==
          excluded_.end()) {
        excluded_.push_back(app);
        fresh.push_back(app);
      }
    }
    if (fresh.empty()) {
      name->clear();
      return;
    }
    if (!SaveExcluded()) {
      excluded_ = before;
      return;
    }
    name->clear();
    for (const std::string& app : fresh) {
      if (std::find(apps.begin(), apps.end(), app) == apps.end()) {
        apps.push_back(app);
        add_row(app);
        continue;
      }
      // Already in the list, switched off until now.
      for (auto* box : card->findChildren<QCheckBox*>()) {
        if (box->accessibleName() == mio::AppName(app)) box->setChecked(true);
      }
    }
    card->setVisible(true);
    QTimer::singleShot(0, area, [area]() {
      area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
    });
  };
  QObject::connect(add, &QPushButton::clicked, &dialog, add_typed);
  QObject::connect(name, &QLineEdit::returnPressed, &dialog, add_typed);

  dialog.resize(540, std::min(520, 176 + 58 * static_cast<int>(apps.size())));
  dialog.exec();
  Refresh(true);
}

bool TypingHistoryDialog::SaveExcluded() {
  std::string joined;
  for (const std::string& app : excluded_) {
    if (!joined.empty()) joined += ", ";
    joined += app;
  }
  if (SaveThroughServer(client_.get(), [&joined](config::Config* c) {
        c->set_run_with_you_typing_history_exclude_apps(joined);
      })) {
    ShowExcludedCount();
    return true;
  }
  mio::Say(
      this, windowTitle(),
      QStringLiteral("記録しないアプリを保存できませんでした。少し待って"
                     "から、もう一度お試しください。"));
  return false;
}

}  // namespace gui
}  // namespace mozc
