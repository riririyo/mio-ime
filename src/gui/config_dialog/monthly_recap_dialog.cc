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
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "absl/time/time.h"
#include "base/clock.h"
#include "client/client.h"
#include "client/client_interface.h"
#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"
#include "gui/config_dialog/welcome_dialog.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "session/monthly_recap.h"

namespace mozc {
namespace gui {
namespace {

using ::mozc::session::MonthlyRecap;
using ::mozc::session::RecapData;

constexpr int kImageW = 1080;
constexpr int kImageH = 1350;
constexpr double kPi = 3.14159265358979323846;
// What the picture has room for.
constexpr size_t kPictureWords = 5;
constexpr size_t kPicturePhrases = 2;
// What can be taken out of it.
constexpr size_t kListedWords = 12;
constexpr size_t kListedPhrases = 5;

// "2026-11" -> "2026年11月"
QString MonthText(const std::string& month) {
  const QString m = QString::fromStdString(month);
  const QStringList parts = m.split('-');
  if (parts.size() != 2) return m;
  return QStringLiteral("%1年%2月").arg(parts[0]).arg(parts[1].toInt());
}

std::string CalendarMonth() {
  return absl::FormatTime("%Y-%m", Clock::GetAbslTime(), Clock::GetTimeZone());
}

QString Number(int64_t n) {
  return QLocale(QLocale::Japanese).toString(static_cast<qlonglong>(n));
}

QString BooksText(int64_t chars) {
  const double books = RecapData::Paperbacks(chars);
  return books < 0.1 ? QStringLiteral("文庫本 0.1冊分未満")
                     : QStringLiteral("文庫本 約%1冊分").arg(books, 0, 'f', 1);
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

// "+1,234" / "−56" / "±0"
QString Signed(int64_t n) {
  if (n == 0) return QStringLiteral("±0");
  return (n > 0 ? QStringLiteral("+") : QString(QChar(0x2212))) +
         Number(n > 0 ? n : -n);
}

int Percent(int64_t part, int64_t total) {
  return total <= 0 ? 0
                    : static_cast<int>(100.0 * static_cast<double>(part) /
                                           static_cast<double>(total) +
                                       0.5);
}

struct Stream {
  QString name;
  double share = 0;  // 0 to 1
  QColor color;
};

// The applications of the month as one river: every stream is as wide as its
// share. The course is the one of mio's "stream" pattern.
void DrawRiver(QPainter* p, const QRectF& r, const std::vector<Stream>& all) {
  constexpr int kSteps = 180;
  const double gap = 5;
  const auto edge = [&](double u, double x) {
    const double course = 0.13 * std::sin(2 * kPi * x * 0.9 + 0.6) +
                          0.05 * std::sin(2 * kPi * x * 2.1 + 1.9);
    const double spread = 0.66 + 0.10 * std::sin(2 * kPi * x * 0.7 + 2.4);
    return r.top() + r.height() * (0.5 + course + (u - 0.5) * spread);
  };
  p->save();
  p->setPen(Qt::NoPen);
  double from = 0;
  for (const Stream& s : all) {
    const double to = std::min(1.0, from + s.share);
    QPainterPath path;
    for (int k = 0; k <= kSteps; ++k) {
      const double x = static_cast<double>(k) / kSteps;
      const QPointF at(r.left() + x * r.width(), edge(from, x) + gap / 2);
      k == 0 ? path.moveTo(at) : path.lineTo(at);
    }
    for (int k = kSteps; k >= 0; --k) {
      const double x = static_cast<double>(k) / kSteps;
      path.lineTo(r.left() + x * r.width(),
                  std::max(edge(from, x) + gap / 2 + 2,
                           edge(to, x) - gap / 2));
    }
    path.closeSubpath();
    p->setBrush(s.color);
    p->drawPath(path);
    // Fine lines along the wide streams, as in the pattern of the windows.
    const int lines = static_cast<int>((to - from) * 12);
    for (int i = 1; i <= lines; ++i) {
      const double u = from + (to - from) * i / (lines + 1);
      QPainterPath fine;
      for (int k = 0; k <= kSteps; ++k) {
        const double x = static_cast<double>(k) / kSteps;
        const QPointF at(r.left() + x * r.width(),
                         edge(u, x) + 3 * std::sin(2 * kPi * (x * 1.6 + u * 5)));
        k == 0 ? fine.moveTo(at) : fine.lineTo(at);
      }
      p->strokePath(fine, QPen(QColor(0x2F, 0x5B, 0xEA, 70), 2));
    }
    from = to;
  }
  p->restore();
}

std::vector<Stream> Streams(const RecapData& data) {
  // On the blue ground, from the strongest to the faintest.
  static const QColor kColors[] = {
      QColor(0xFF, 0xFF, 0xFF), QColor(0xBC, 0xCC, 0xFF),
      QColor(0x8E, 0xA8, 0xFF), QColor(0x6A, 0x8B, 0xF8)};
  std::vector<Stream> out;
  if (data.chars() <= 0) return out;
  double rest = 1.0;
  for (const auto& a : data.TopApps(std::size(kColors))) {
    const double share =
        std::min(rest, static_cast<double>(a.second) / data.chars());
    if (share < 0.01) break;
    out.push_back({mio::AppName(a.first), share, kColors[out.size()]});
    rest -= share;
  }
  // The other applications: a stream without a name.
  if (rest > 0.01) out.push_back({QString(), rest, QColor(0x4A, 0x70, 0xEF)});
  return out;
}

// The words / phrases that go into the picture.
std::vector<RecapData::Counted> Shown(
    const std::vector<RecapData::Counted>& all,
    const std::set<std::string>& hidden, size_t most) {
  std::vector<RecapData::Counted> out;
  for (const auto& w : all) {
    if (out.size() >= most) break;
    if (!hidden.count(w.first)) out.push_back(w);
  }
  return out;
}

}  // namespace

// static
QImage MonthlyRecapDialog::RenderImage(const RecapData& data,
                                       const std::set<std::string>& hidden,
                                       const RecapData* before,
                                       std::vector<Place>* places) {
  if (places != nullptr) places->clear();
  QImage image(kImageW, kImageH, QImage::Format_RGB32);
  image.fill(QColor(0x2F, 0x5B, 0xEA));
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);
  const QColor white(255, 255, 255);
  const QColor soft(0xD5, 0xDF, 0xFF);
  // Sizes for a phone, where the picture is a third as wide: nothing below
  // 36 (12 there).
  constexpr int kMargin = 72;
  constexpr int kWide = kImageW - 2 * kMargin;
  constexpr int kLeft = Qt::AlignLeft | Qt::AlignVCenter;
  constexpr int kRight = Qt::AlignRight | Qt::AlignVCenter;

  // Which month, whose picture.
  p.setPen(white);
  p.setFont(mio::Font(46, QFont::DemiBold));
  p.drawText(QRectF(kMargin, 60, kWide, 60), kLeft,
             MonthText(data.month()));
  p.setPen(soft);
  p.setFont(mio::Font(42, QFont::DemiBold));
  p.drawText(QRectF(kMargin, 60, kWide, 60), kRight, QStringLiteral("mio"));

  // The number.
  p.setFont(mio::Font(40));
  p.drawText(QRectF(kMargin, 138, kWide, 54), kLeft,
             QStringLiteral("打った文字"));
  {
    const QString number = Number(data.chars());
    QFont font = mio::Font(236, QFont::Bold);
    const QFont unit = mio::Font(72, QFont::DemiBold);
    const double unit_w =
        QFontMetricsF(unit).horizontalAdvance(QStringLiteral("字"));
    int px = 236;
    while (px > 90 && QFontMetricsF(font).horizontalAdvance(number) + 16 +
                              unit_w > kWide) {
      font.setPixelSize(px -= 4);
    }
    const double base = 406;
    const QFontMetricsF m(font);
    p.setPen(white);
    p.setFont(font);
    // The first digit starts at the margin, not its side bearing.
    const double x = kMargin - m.leftBearing(number.at(0));
    p.drawText(QPointF(x, base), number);
    p.setFont(unit);
    p.drawText(QPointF(x + m.horizontalAdvance(number) + 16, base),
               QStringLiteral("字"));
  }
  p.setPen(white);
  p.setFont(mio::Font(44, QFont::DemiBold));
  p.drawText(QRectF(kMargin, 450, kWide, 60), kLeft, BooksText(data.chars()));
  // Only against the calendar month just before, and only for a month that
  // is over.
  if (before != nullptr && before->month() == MonthBefore(data.month()) &&
      before->chars() > 0 && data.month() != CalendarMonth()) {
    const RecapData::Comparison c = data.CompareWith(*before);
    p.drawText(QRectF(kMargin, 450, kWide, 60), kRight,
               QStringLiteral("前の月より %1%").arg(Signed(c.percent)));
  }

  // The river of applications and its legend.
  const std::vector<Stream> streams = Streams(data);
  DrawRiver(&p, QRectF(0, 526, kImageW, 246), streams);
  {
    const QFont name_font = mio::Font(36, QFont::DemiBold);
    const QFontMetricsF m(name_font);
    double x = kMargin;
    for (const Stream& s : streams) {
      if (s.name.isEmpty()) continue;
      const QString text = QStringLiteral("%1 %2%")
                               .arg(s.name)
                               .arg(static_cast<int>(s.share * 100 + 0.5));
      const double w = 38 + m.horizontalAdvance(text);
      if (x + w > kMargin + kWide) break;
      p.setPen(Qt::NoPen);
      p.setBrush(s.color);
      p.drawRoundedRect(QRectF(x, 802, 26, 26), 6, 6);
      p.setPen(white);
      p.setFont(name_font);
      p.drawText(QRectF(x + 38, 788, w, 54), kLeft, text);
      x += w + 34;
    }
  }

  // Left: the words. Right: the phrases and the keys saved.
  constexpr double kTop = 876;
  constexpr double kRow = 74;
  constexpr double kSplit = 632;
  const auto caption = [&](double x, double y, const QString& text) {
    p.setPen(soft);
    p.setFont(mio::Font(36));
    p.drawText(QRectF(x, y, 460, 50), kLeft, text);
  };
  // A |count| of 0 is not written.
  const auto entry = [&](const QRectF& r, const QString& text, int64_t count,
                         const std::string& key, int px) {
    double times_w = 0;
    if (count > 0) {
      p.setFont(mio::Font(36));
      const QString times = QStringLiteral("%1回").arg(Number(count));
      times_w = p.fontMetrics().horizontalAdvance(times) + 22;
      p.setPen(soft);
      p.drawText(r, kRight, times);
    }
    p.setPen(white);
    mio::DrawFitted(&p, r.adjusted(0, 0, -times_w, 0), kLeft, text,
                    mio::Font(px, QFont::DemiBold), 34);
    if (places != nullptr) places->push_back({r, key});
  };
  const auto all_words = data.TopWords(kListedWords);
  const auto words = Shown(all_words, hidden, kPictureWords);
  // Nothing at all when the person took every word out.
  if (all_words.empty() || !words.empty()) {
    caption(kMargin, kTop, QStringLiteral("よく使った言葉"));
  }
  double y = kTop + 56;
  for (const auto& w : words) {
    entry(QRectF(kMargin, y, kSplit - kMargin - 64, kRow),
          QString::fromStdString(w.first), w.second, w.first, 54);
    y += kRow;
  }
  if (all_words.empty()) {
    p.setPen(white);
    p.setFont(mio::Font(44));
    p.drawText(QRectF(kMargin, y, 440, kRow), kLeft,
               QStringLiteral("まだありません"));
  }

  constexpr double kRightW = kMargin + kWide - kSplit;
  const auto phrases =
      Shown(data.TopPhrases(kListedPhrases), hidden, kPicturePhrases);
  y = kTop;
  if (!phrases.empty()) {
    caption(kSplit, y, QStringLiteral("口ぐせ"));
    y += 56;
    for (const auto& h : phrases) {
      entry(QRectF(kSplit, y, kRightW, kRow), QString::fromStdString(h.first),
            0, h.first, 46);
      y += kRow;
    }
    y += 30;
  }
  caption(kSplit, y, QStringLiteral("減らせたキー入力"));
  p.setPen(white);
  mio::DrawFitted(&p, QRectF(kSplit, y + 52, kRightW, 104), kLeft,
                  QStringLiteral("%1回").arg(Number(data.keys_saved())),
                  mio::Font(84, QFont::Bold), 40);
  p.end();
  return image;
}

// static
void MonthlyRecapDialog::PaintBanner(QPainter* p, const QRectF& rect) {
  const std::vector<RecapData> months = MonthlyRecap::StoredMonths();
  const bool own = !months.empty() && months.front().chars() > 0;
  std::vector<Stream> streams;
  if (own) {
    streams = Streams(months.front());
  } else {
    streams = {{QString(), 0.46, QColor(0xFF, 0xFF, 0xFF)},
               {QString(), 0.26, QColor(0xBC, 0xCC, 0xFF)},
               {QString(), 0.15, QColor(0x8E, 0xA8, 0xFF)},
               {QString(), 0.13, QColor(0x4A, 0x70, 0xEF)}};
  }
  // As in the picture itself: the number, the river under it.
  p->save();
  p->scale(0.5, 0.5);
  DrawRiver(p, QRectF(0, 2 * 66, rect.width() * 2, 2 * 82), streams);
  p->restore();
  const QString number =
      Number(own ? months.front().chars() : int64_t{84213});
  const QFont font = mio::Font(52, QFont::Bold);
  const QFontMetricsF m(font);
  p->setPen(Qt::white);
  p->setFont(font);
  const double x = 22 - m.leftBearing(number.at(0));
  p->drawText(QPointF(x, 62), number);
  p->setFont(mio::Font(18, QFont::DemiBold));
  p->drawText(QPointF(x + m.horizontalAdvance(number) + 6, 62),
              QStringLiteral("字"));
  p->setFont(mio::Font(14, QFont::DemiBold));
  p->drawText(QRectF(24, 40, rect.width() - 48, 26),
              Qt::AlignRight | Qt::AlignVCenter,
              own ? QStringLiteral("%1に打った文字")
                        .arg(MonthText(months.front().month()))
                  : QStringLiteral("例：1か月に打った文字"));
}

// static
bool MonthlyRecapDialog::ClearData(QWidget* parent,
                                   client::ClientInterface* client) {
  if (!mio::Confirm(
          parent, QStringLiteral("月末まとめ"),
          QStringLiteral("まとめに使ったデータをすべて消しますか？"),
          QStringLiteral("今月ここまでの集計と、過去の月のまとめが消えます。"
                         "元に戻せません。"),
          QStringLiteral("すべて消す"))) {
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

// ---- the window ----

// The picture as it will be saved, scaled. A press on a word takes it out.
class MonthlyRecapDialog::Picture : public QWidget {
 public:
  explicit Picture(QWidget* parent) : QWidget(parent) {
    // The window needs 150 more than the picture: smaller on a low screen.
    const QScreen* screen = QGuiApplication::primaryScreen();
    const int room =
        screen == nullptr ? 670 : screen->availableGeometry().height();
    const int height = std::clamp(room - 150, 400, 520);
    setFixedSize(height * kImageW / kImageH, height);
    setMouseTracking(true);
    setAccessibleName(QStringLiteral("保存する画像"));
  }

  void Set(QImage image, std::vector<Place> places) {
    image_ = std::move(image);
    places_ = std::move(places);
    scaled_ = QImage();
    over_ = -1;
    update();
  }
  std::function<void(const std::string&)> on_press;

 protected:
  void paintEvent(QPaintEvent*) override {
    if (image_.isNull()) return;
    const double ratio = devicePixelRatioF();
    const QSize size(static_cast<int>(std::ceil(width() * ratio)),
                     static_cast<int>(std::ceil(height() * ratio)));
    if (scaled_.size() != size) {
      scaled_ = image_.scaled(size, Qt::IgnoreAspectRatio,
                              Qt::SmoothTransformation);
      scaled_.setDevicePixelRatio(ratio);
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath round;
    round.addRoundedRect(QRectF(rect()), 8, 8);
    p.setClipPath(round);
    p.drawImage(QPointF(0, 0), scaled_);
    if (over_ >= 0) {
      p.setPen(QPen(Qt::white, 1.25));
      p.setBrush(QColor(255, 255, 255, 38));
      p.drawRoundedRect(OnScreen(places_[over_].rect).adjusted(-5, 0, 5, 0), 5,
                        5);
    }
  }
  void mouseMoveEvent(QMouseEvent* event) override {
    const int now = At(event->position());
    if (now == over_) return;
    over_ = now;
    if (now >= 0) {
      setCursor(Qt::PointingHandCursor);
      setToolTip(QStringLiteral("押すと、画像から外れます"));
    } else {
      unsetCursor();
      setToolTip(QString());
    }
    update();
  }
  void leaveEvent(QEvent*) override {
    if (over_ < 0) return;
    over_ = -1;
    update();
  }
  void mouseReleaseEvent(QMouseEvent* event) override {
    const int at = At(event->position());
    if (event->button() == Qt::LeftButton && at >= 0 && on_press) {
      const std::string text = places_[at].text;  // Set() replaces places_
      on_press(text);
    }
  }

 private:
  QRectF OnScreen(const QRectF& r) const {
    const double k = static_cast<double>(width()) / kImageW;
    return QRectF(r.left() * k, r.top() * k, r.width() * k, r.height() * k);
  }
  int At(const QPointF& pos) const {
    for (size_t i = 0; i < places_.size(); ++i) {
      if (OnScreen(places_[i].rect).contains(pos)) return static_cast<int>(i);
    }
    return -1;
  }

  QImage image_;
  QImage scaled_;
  std::vector<Place> places_;
  int over_ = -1;
};

namespace {

QLabel* MakeLabel(const QString& text, const char* role, QWidget* parent) {
  auto* label = new QLabel(text, parent);
  label->setProperty("role", role);
  label->setTextFormat(Qt::RichText);
  label->setWordWrap(true);
  return label;
}

// The share of the most used applications, now over the month before.
class Shares : public QWidget {
 public:
  Shares(std::vector<RecapData::AppShare> apps, QWidget* parent)
      : QWidget(parent), apps_(std::move(apps)) {
    if (apps_.size() > 3) apps_.resize(3);
    setFixedHeight(static_cast<int>(apps_.size()) * kLine);
    QStringList words;
    for (const auto& a : apps_) {
      words << QStringLiteral("%1 %2%から%3%")
                   .arg(mio::AppName(a.app))
                   .arg(a.before_percent)
                   .arg(a.now_percent);
    }
    setAccessibleName(words.join(QStringLiteral("、")));
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    const mio::Theme& t = mio::CurrentTheme();
    QPainter p(this);
    p.setFont(mio::Font(13));
    constexpr double kName = 104;
    constexpr double kValue = 92;
    const double room = width() - kName - kValue;
    int most = 1;
    for (const auto& a : apps_) {
      most = std::max({most, a.now_percent, a.before_percent});
    }
    for (size_t i = 0; i < apps_.size(); ++i) {
      const auto& a = apps_[i];
      const double y = static_cast<double>(i) * kLine;
      p.setPen(t.ink);
      p.drawText(QRectF(0, y, kName - 10, kLine),
                 Qt::AlignLeft | Qt::AlignVCenter,
                 p.fontMetrics().elidedText(mio::AppName(a.app), Qt::ElideRight,
                                            static_cast<int>(kName) - 10));
      p.fillRect(QRectF(kName, y + 6, room * a.now_percent / most, 8),
                 t.accent_fill);
      p.fillRect(QRectF(kName, y + 16, room * a.before_percent / most, 4),
                 t.dark ? t.control : QColor(0xBC, 0xCC, 0xFF));
      p.drawText(QRectF(width() - kValue, y, kValue, kLine),
                 Qt::AlignRight | Qt::AlignVCenter,
                 QStringLiteral("%1% → %2%")
                     .arg(a.before_percent)
                     .arg(a.now_percent));
    }
  }

 private:
  static constexpr int kLine = 27;
  std::vector<RecapData::AppShare> apps_;
};

void Empty(QWidget* holder) {
  if (QLayout* layout = holder->layout()) {
    while (QLayoutItem* item = layout->takeAt(0)) {
      if (QWidget* w = item->widget()) {
        w->hide();
        w->deleteLater();
      }
      if (QLayout* inner = item->layout()) {
        while (QLayoutItem* sub = inner->takeAt(0)) {
          if (QWidget* w = sub->widget()) {
            w->hide();
            w->deleteLater();
          }
          delete sub;
        }
      }
      delete item;
    }
  }
}

}  // namespace

MonthlyRecapDialog::MonthlyRecapDialog(QWidget* parent, bool prefer_previous)
    : QDialog(parent),
      client_(client::ClientFactory::NewClient()),
      this_month_(CalendarMonth()) {
  setWindowTitle(QStringLiteral("月末まとめ"));
  mio::FollowTheme(this, [this]() { setStyleSheet(mio::WindowStyle()); });
  months_ = MonthlyRecap::StoredMonths();
  auto* layout = new QVBoxLayout(this);
  // At the right, a scroll bar's width is part of the column.
  layout->setContentsMargins(24, 24, months_.empty() ? 24 : 12, 20);
  layout->setSpacing(20);
  layout->setSizeConstraint(QLayout::SetFixedSize);

  if (months_.empty()) {
    layout->addWidget(BuildEmpty());
  } else {
    layout->addWidget(BuildRecap());
  }

  if (months_.empty()) return;
  auto* buttons = new QHBoxLayout();
  buttons->setSpacing(8);
  clear_ = new QPushButton(QStringLiteral("データを消す…"), this);
  mio::SetKind(clear_, mio::Kind::kDanger);
  save_ = new QPushButton(QStringLiteral("画像を保存…"), this);
  mio::SetKind(save_, mio::Kind::kPrimary);
  save_->setDefault(true);
  buttons->addWidget(clear_);
  buttons->addStretch(1);
  buttons->addWidget(save_);
  buttons->setContentsMargins(0, 0, 12, 0);
  layout->addLayout(buttons);

  // The months: the one in progress, the finished ones, newest first.
  int prefer = 0;
  for (size_t i = 0; i < months_.size(); ++i) {
    const std::string& m = months_[i].month();
    month_->addItem(m == this_month_
                        ? QStringLiteral("%1（途中）").arg(MonthText(m))
                        : MonthText(m),
                    static_cast<int>(i));
  }
  if (prefer_previous && months_.size() > 1 &&
      months_[0].month() == this_month_) {
    prefer = 1;
  }
  month_->setCurrentIndex(prefer);
  QObject::connect(month_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                   this, [this](int) { Reload(); });
  QObject::connect(save_, &QPushButton::clicked, this,
                   [this]() { SaveImage(); });
  QObject::connect(clear_, &QPushButton::clicked, this, [this]() {
    if (ClearData(this, client_.get())) reject();
  });
  picture_->on_press = [this](const std::string& text) { Toggle(text); };
  Reload();
  save_->setFocus();
}

MonthlyRecapDialog::~MonthlyRecapDialog() = default;

QWidget* MonthlyRecapDialog::BuildRecap() {
  auto* page = new QWidget(this);
  auto* both = new QHBoxLayout(page);
  both->setContentsMargins(0, 0, 0, 0);
  both->setSpacing(24);
  picture_ = new Picture(page);
  both->addWidget(picture_, 0, Qt::AlignTop);

  // It scrolls only when long words or a low screen leave too little room.
  auto* area = new QScrollArea(page);
  area->setFrameShape(QFrame::NoFrame);
  area->setFocusPolicy(Qt::NoFocus);
  area->setWidgetResizable(true);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  area->setFixedSize(380, picture_->height());
  auto* side = new QWidget(area);
  side->setObjectName(QStringLiteral("page"));
  area->setWidget(side);
  auto* column = new QVBoxLayout(side);
  column->setContentsMargins(0, 0, 12, 0);
  column->setSpacing(8);
  month_ = new mio::Select(side);
  month_->setAccessibleName(QStringLiteral("見る月"));
  column->addWidget(month_);
  column->addSpacing(8);
  const auto heading = [side](const QString& text, const QString& most) {
    return MakeLabel(QStringLiteral("%1<span style=\"font-weight:400; "
                                    "font-size:12px\">　%2</span>")
                         .arg(text, most),
                     "heading", side);
  };
  column->addWidget(heading(QStringLiteral("画像に出す言葉"),
                            QStringLiteral("5つまで")));
  words_ = new QWidget(side);
  new mio::FlowLayout(words_, 6);
  column->addWidget(words_);
  column->addSpacing(4);
  phrases_title_ = heading(QStringLiteral("画像に出す口ぐせ"),
                           QStringLiteral("2つまで"));
  column->addWidget(phrases_title_);
  phrases_ = new QWidget(side);
  new mio::FlowLayout(phrases_, 6);
  column->addWidget(phrases_);
  column->addStretch(1);
  numbers_ = new QWidget(side);
  auto* rows = new QVBoxLayout(numbers_);
  rows->setContentsMargins(0, 0, 0, 0);
  rows->setSpacing(6);
  column->addWidget(numbers_);
  both->addWidget(area);
  return page;
}

QWidget* MonthlyRecapDialog::BuildEmpty() {
  config::Config config;
  const bool off = client_->GetConfig(&config) &&
                   !config.run_with_you_monthly_recap();
  auto* page = new QWidget(this);
  auto* column = new QVBoxLayout(page);
  column->setContentsMargins(0, 0, 0, 0);
  column->setSpacing(6);
  column->addWidget(MakeLabel(off ? QStringLiteral("月末まとめはオフです")
                                  : QStringLiteral("まとめは、まだありません"),
                              "title", page));
  column->addWidget(MakeLabel(
      off ? QStringLiteral("設定の「月末まとめ」で「月末まとめを作る」をオンに"
                           "すると、打った文字の数や、よく使った言葉を"
                           "まとめます。")
          : QStringLiteral("文字を入力すると、打った数や、よく使った言葉が"
                           "ここにまとまります。月が変わると、その月の"
                           "まとめができます。"),
      "", page));
  return page;
}

// static
void MonthlyRecapDialog::Run(QWidget* parent, bool prefer_previous) {
  MonthlyRecapDialog dialog(parent, prefer_previous);
  dialog.exec();
}

void MonthlyRecapDialog::Reload() {
  const size_t index = static_cast<size_t>(month_->currentData().toInt());
  current_ = months_[index];
  // The most used ones to begin with, never one that was taken out.
  picked_.clear();
  const auto pick = [this](const std::vector<RecapData::Counted>& all,
                           size_t most) {
    for (const auto& w : Shown(all, taken_out_, most)) picked_.insert(w.first);
  };
  pick(current_.TopWords(kListedWords), kPictureWords);
  pick(current_.TopPhrases(kListedPhrases), kPicturePhrases);
  before_ = index + 1 < months_.size() ? &months_[index + 1] : nullptr;

  // One line per number, with the difference to the month before.
  Empty(numbers_);
  auto* rows = static_cast<QVBoxLayout*>(numbers_->layout());
  const auto add = [this, rows](const QString& name, const QString& value) {
    auto* line = new QHBoxLayout();
    line->setSpacing(12);
    auto* left = new QLabel(name, numbers_);
    left->setProperty("role", "sub");
    auto* right = new QLabel(value, numbers_);
    right->setTextFormat(Qt::RichText);
    right->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    right->setWordWrap(true);
    line->addWidget(left, 0, Qt::AlignTop);
    line->addWidget(right, 1);
    rows->addLayout(line);
  };
  if (before_ != nullptr && before_->chars() > 0) {
    const RecapData::Comparison c = current_.CompareWith(*before_);
    rows->addWidget(MakeLabel(
        QStringLiteral("%1と比べて").arg(MonthText(before_->month())),
        "heading", numbers_));
    if (!c.apps.empty()) rows->addWidget(new Shares(c.apps, numbers_));
    QStringList fresh;
    for (const std::string& w : c.new_words) {
      if (fresh.size() >= 3) break;
      fresh << QString::fromStdString(w).toHtmlEscaped();
    }
    if (!fresh.isEmpty()) {
      add(QStringLiteral("新しく増えた言葉"),
          QStringLiteral("<b>%1</b>").arg(fresh.join(QStringLiteral("、"))));
    }
  }
  add(QStringLiteral("続きの言葉を選んだ回数"),
      QStringLiteral("<b>%1回</b>").arg(Number(current_.next_word_picks())));
  Redraw();
}

void MonthlyRecapDialog::Redraw() {
  std::vector<Place> places;
  QImage image = RenderImage(current_, LeftOut(), before_, &places);
  picture_->Set(std::move(image), std::move(places));

  const auto fill = [this](QWidget* holder,
                           const std::vector<RecapData::Counted>& all) {
    QList<QPushButton*> pills = holder->findChildren<QPushButton*>(
        QString(), Qt::FindDirectChildrenOnly);
    // The same words as before: only their state changes, so nothing jumps
    // and the keyboard stays where it is.
    bool same = pills.size() == static_cast<qsizetype>(all.size());
    for (qsizetype i = 0; same && i < pills.size(); ++i) {
      same = pills[i]->property("word").toString().toStdString() ==
             all[static_cast<size_t>(i)].first;
    }
    if (!same) {
      for (QPushButton* old : pills) delete old;
      pills.clear();
      for (const auto& w : all) {
        auto* pill = new QPushButton(QString::fromStdString(w.first), holder);
        pill->setProperty("word", QString::fromStdString(w.first));
        pill->setProperty("kind", "pill");
        mio::PressWithEnter(pill);
        pill->setCursor(Qt::PointingHandCursor);
        pill->setToolTip(QStringLiteral("%1回").arg(Number(w.second)));
        const std::string text = w.first;
        QObject::connect(pill, &QPushButton::clicked, this,
                         [this, text]() { Toggle(text); });
        holder->layout()->addWidget(pill);
        pill->show();
        pills.append(pill);
      }
    }
    for (qsizetype i = 0; i < pills.size(); ++i) {
      const std::string& word = all[static_cast<size_t>(i)].first;
      const bool in = picked_.count(word) > 0;
      const QString state = in ? QStringLiteral("in") : QStringLiteral("out");
      if (pills[i]->property("state").toString() == state) continue;
      pills[i]->setProperty("state", state);
      pills[i]->setAccessibleDescription(
          in ? QStringLiteral("画像に出ています")
             : QStringLiteral("画像には出ていません"));
      pills[i]->style()->unpolish(pills[i]);
      pills[i]->style()->polish(pills[i]);
    }
    holder->setVisible(!all.empty());
  };
  fill(words_, current_.TopWords(kListedWords));
  const auto phrases = current_.TopPhrases(kListedPhrases);
  fill(phrases_, phrases);
  phrases_title_->setVisible(!phrases.empty());
  // Tab goes down the window: the month, the words, then the buttons.
  QWidget* last = month_;
  const auto then = [&last](QWidget* next) {
    QWidget::setTabOrder(last, next);
    last = next;
  };
  for (QWidget* holder : {words_, phrases_}) {
    for (QPushButton* pill : holder->findChildren<QPushButton*>(
             QString(), Qt::FindDirectChildrenOnly)) {
      then(pill);
    }
  }
  then(clear_);
  then(save_);
}

void MonthlyRecapDialog::Toggle(const std::string& text) {
  if (picked_.erase(text) > 0) {
    taken_out_.insert(text);
    Redraw();
    return;
  }
  // When the picture is full, the least used one makes room.
  const auto put = [this, &text](const std::vector<RecapData::Counted>& all,
                                 size_t most) {
    const std::string* least = nullptr;
    size_t count = 0;
    bool listed = false;
    for (const auto& w : all) {
      if (w.first == text) listed = true;
      if (picked_.count(w.first) == 0) continue;
      ++count;
      least = &w.first;
    }
    if (listed && least != nullptr && count >= most) picked_.erase(*least);
  };
  put(current_.TopWords(kListedWords), kPictureWords);
  put(current_.TopPhrases(kListedPhrases), kPicturePhrases);
  picked_.insert(text);
  taken_out_.erase(text);
  Redraw();
}

std::set<std::string> MonthlyRecapDialog::LeftOut() const {
  std::set<std::string> out;
  for (const auto& all : {current_.TopWords(kListedWords),
                          current_.TopPhrases(kListedPhrases)}) {
    for (const auto& w : all) {
      if (picked_.count(w.first) == 0) out.insert(w.first);
    }
  }
  return out;
}

void MonthlyRecapDialog::SaveImage() {
  const QString default_name =
      QStringLiteral("mio-まとめ-%1.png")
          .arg(QString::fromStdString(current_.month()));
  // Without a folder Windows may start in the folder of mio itself.
  const QString folder =
      QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
  const QString path = QFileDialog::getSaveFileName(
      this, QStringLiteral("画像を保存"),
      folder.isEmpty() ? default_name : QDir(folder).filePath(default_name),
      QStringLiteral("PNG (*.png)"));
  if (path.isEmpty()) return;
  if (RenderImage(current_, LeftOut(), before_).save(path, "PNG")) {
    QMessageBox box(QMessageBox::Information, windowTitle(),
                    QStringLiteral("画像を保存しました。\n%1")
                        .arg(QDir::toNativeSeparators(path)),
                    QMessageBox::NoButton, this);
    QPushButton* open = box.addButton(QStringLiteral("フォルダを開く"),
                                      QMessageBox::ActionRole);
    box.setDefaultButton(box.addButton(QStringLiteral("閉じる"),
                                       QMessageBox::RejectRole));
    box.exec();
    if (box.clickedButton() == open) {
      QDesktopServices::openUrl(
          QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    }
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
  toast->setObjectName(QStringLiteral("toast"));
  // The border is painted by the frame inside; the window itself has no
  // rounded corners of its own to leave black.
  toast->setAttribute(Qt::WA_StyledBackground, true);
  mio::FollowTheme(toast, [toast]() {
    const mio::Theme& t = mio::CurrentTheme();
    toast->setStyleSheet(mio::WindowStyle() +
                         QStringLiteral("QWidget#toast { background:%1; "
                                        "border:1px solid %2; }")
                             .arg(t.card.name(), t.line.name()));
  });
  auto* layout = new QVBoxLayout(toast);
  layout->setContentsMargins(20, 18, 20, 18);
  layout->setSpacing(4);
  auto* title =
      new QLabel(QStringLiteral("先月のまとめができました"), toast);
  title->setProperty("role", "heading");
  auto* sub = new QLabel(
      QStringLiteral("打った文字の数と、よく使った言葉を見られます。"), toast);
  sub->setProperty("role", "sub");
  sub->setWordWrap(true);
  layout->addWidget(title);
  layout->addWidget(sub);
  layout->addSpacing(10);
  auto* row = new QHBoxLayout();
  row->setSpacing(8);
  auto* open = new QPushButton(QStringLiteral("見る"), toast);
  mio::SetKind(open, mio::Kind::kPrimary);
  auto* later = new QPushButton(QStringLiteral("あとで"), toast);
  mio::SetKind(later, mio::Kind::kPlain);
  for (QPushButton* b : {open, later}) {
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    row->addWidget(b);
  }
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
