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

#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointF>
#include <QPushButton>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif  // NOMINMAX
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#endif  // _WIN32

#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"
#include "session/first_run_welcome.h"

namespace mozc {
namespace gui {
namespace {

using mio::CurrentTheme;
using mio::Theme;

constexpr int kWidth = 640;
constexpr int kStageHeight = 272;  // The picture, up to the edges of the window
constexpr int kSide = 32;          // The text and the buttons below it
constexpr int kTickMs = 33;

QColor Mix(const QColor& a, const QColor& b, double part) {
  return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * part,
                          a.greenF() + (b.greenF() - a.greenF()) * part,
                          a.blueF() + (b.blueF() - a.blueF()) * part);
}

// 0 before |from|, 1 after |from| + |length|, eased in between.
double Ease(int t, int from, int length) {
  const double x =
      std::clamp(static_cast<double>(t - from) / length, 0.0, 1.0);
  return x * x * (3 - 2 * x);
}

// The ground of every picture: pale blue, the streams low in it so that they
// do not run behind the small keys.
void PaintGround(QPainter* p, const QRectF& rect, int t) {
  const Theme& th = CurrentTheme();
  QLinearGradient ground(rect.topLeft(), rect.bottomLeft());
  ground.setColorAt(0, th.dark ? Mix(th.accent_soft, th.paper, 0.45)
                               : Mix(th.accent_soft, th.card, 0.25));
  ground.setColorAt(1, th.dark ? th.accent_soft
                               : Mix(th.accent_soft, th.accent, 0.12));
  p->fillRect(rect, ground);
  QColor water = th.accent;
  water.setAlphaF(th.dark ? 0.24 : 0.22);
  mio::DrawStreams(p, rect.adjusted(0, rect.height() * 0.30, 0, 24), water, 8,
                   (t % 24000) / 24000.0);
}

// A white sheet lying a little above the ground.
void PaintSheet(QPainter* p, const QRectF& rect, double radius) {
  const Theme& th = CurrentTheme();
  p->setPen(Qt::NoPen);
  for (int i = 6; i >= 1; --i) {
    QColor shade = th.dark ? QColor(Qt::black) : QColor(0x1B, 0x2A, 0x5C);
    shade.setAlphaF(th.dark ? 0.07 : 0.018);
    p->setBrush(shade);
    p->drawRoundedRect(rect.adjusted(-i, 3 - i, i, 3 + i), radius + i,
                       radius + i);
  }
  p->setPen(QPen(th.dark ? th.line : Mix(th.line, th.accent, 0.08), 1));
  p->setBrush(th.card);
  p->drawRoundedRect(rect, radius, radius);
}

// The moving picture at the top of a page: what the keys do, shown in a small
// text field with the keys under it. It is a drawing of the behavior, not a
// live input. |property("t")| (milliseconds) holds it at one moment (used to
// take pictures of it).
class Stage : public QWidget {
 public:
  enum class Scene { kAuto, kGray, kTypo };

  Stage(Scene scene, QWidget* parent) : QWidget(parent), scene_(scene) {
    setObjectName(QStringLiteral("stage"));
    setFixedHeight(kStageHeight);
    moving_ = mio::AnimationsWanted();
    timer_ = new QTimer(this);
    timer_->setInterval(kTickMs);
    QObject::connect(timer_, &QTimer::timeout, this, [this]() { update(); });
  }

 protected:
  void showEvent(QShowEvent* event) override {
    QWidget::showEvent(event);
    clock_.restart();
    if (moving_) timer_->start();
  }
  void hideEvent(QHideEvent* event) override {
    QWidget::hideEvent(event);
    timer_->stop();
  }

 public:
  // From the first moment again.
  void Restart() { clock_.restart(); }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    int t = moving_ ? static_cast<int>(clock_.elapsed()) : kStill;
    if (property("t").isValid()) t = property("t").toInt();
    PaintGround(&p, rect(), t);
    switch (scene_) {
      case Scene::kAuto:
        PaintAuto(&p, t);
        break;
      case Scene::kGray:
        PaintGray(&p, t);
        break;
      case Scene::kTypo:
        PaintTypo(&p, t);
        break;
    }
  }

 private:
  // A moment late in the loop, when the result is on the screen.
  static constexpr int kStill = 4200;

  // A small window of any application, with the line that is being written.
  static constexpr double kBar = 26;
  QRectF Field() const {
    return QRectF((width() - 440) / 2.0 + 0.5, 28.5, 440, 104);
  }

  // The text field. |solid| is finished text, |open| still underlined, |gray|
  // the suggestion after the cursor. Returns the x where |open| starts.
  // |shown| fades the text (not the field) at the end of the loop.
  double PaintField(QPainter* p, const QString& solid, const QString& open,
                    const QString& gray, bool caret, double shown) const {
    const Theme& th = CurrentTheme();
    const QRectF f = Field();
    PaintSheet(p, f, 8);
    p->setPen(th.sub);
    p->setFont(mio::Font(12));
    p->drawText(QRectF(f.left() + 14, f.top() + 1, 200, kBar),
                Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("メモ"));
    // Minimize, maximize, close.
    p->setPen(QPen(th.sub, 1));
    p->setBrush(Qt::NoBrush);
    const double by = std::floor(f.top() + kBar / 2) + 0.5;
    const double bx = f.right() - 20;
    p->drawLine(QPointF(bx - 56, by), QPointF(bx - 48, by));
    p->drawRect(QRectF(bx - 28, by - 4, 8, 8));
    p->drawLine(QPointF(bx, by - 4), QPointF(bx + 8, by + 4));
    p->drawLine(QPointF(bx + 8, by - 4), QPointF(bx, by + 4));
    p->setPen(QPen(th.line, 1));
    p->drawLine(QPointF(f.left() + 1, f.top() + kBar),
                QPointF(f.right() - 1, f.top() + kBar));
    const QFont font = mio::Font(30);
    p->setFont(font);
    const QFontMetricsF m(font);
    const double base =
        (f.top() + kBar + f.bottom()) / 2 + (m.ascent() - m.descent()) / 2;
    double x = f.left() + 22;
    p->setOpacity(shown);
    const auto put = [&](const QString& s, const QColor& c) {
      p->setPen(c);
      p->drawText(QPointF(x, base), s);
      x += m.horizontalAdvance(s);
    };
    put(solid, th.ink);
    const double start = x;
    put(open, th.ink);
    if (!open.isEmpty()) {
      p->setPen(QPen(th.accent, 2));
      p->drawLine(QPointF(start, base + 8), QPointF(x - 1, base + 8));
    }
    p->setOpacity(1);
    if (caret) {
      p->setPen(QPen(th.ink, 1.5));
      p->drawLine(QPointF(x + 1.5, base - m.ascent() * 0.82),
                  QPointF(x + 1.5, base + m.descent() * 0.5));
    }
    if (!gray.isEmpty()) {
      x += 4;
      QColor c = th.sub;
      c.setAlphaF(0.75);
      p->setOpacity(shown);
      put(gray, c);
      p->setOpacity(1);
    }
    return start;
  }

  static bool CaretOn(int t) { return (t / 530) % 2 == 0; }
  // How far down a key is that was pressed at |at|: down quickly, up slowly.
  static double Down(int t, int at, int hold) {
    return Ease(t, at, 80) * (1 - Ease(t, at + hold, 200));
  }
  // 1, then down to 0 in the last moments before |end|.
  static double Fade(int t, int end) { return 1 - Ease(t, end - 320, 280); }

  // Typing "kyouhaame"; Space is never pressed.
  void PaintAuto(QPainter* p, int t) const {
    const Theme& th = CurrentTheme();
    static const char* const kKeys[] = {"K", "Y", "O", "U", "H",
                                        "A", "A", "M", "E"};
    static const char* const kShown[] = {"",       "k",       "ky",
                                         "きょ",   "今日",    "今日h",
                                         "今日は", "今日はあ", "今日はあm",
                                         "今日は雨"};
    constexpr int kFirst = 700;
    constexpr int kStep = 230;
    constexpr int kCount = 9;
    constexpr int kEnter = kFirst + kStep * kCount + 700;
    constexpr int kEnd = kEnter + 3400;
    t %= kEnd;
    const int typed =
        t < kFirst ? 0 : std::min(kCount, (t - kFirst) / kStep + 1);
    const bool done = t >= kEnter;
    const QString text = QString::fromUtf8(kShown[typed]);
    PaintField(p, done ? text : QString(), done ? QString() : text, QString(),
               typed > 0 && typed < kCount ? true : CaretOn(t),
               Fade(t, kEnd));
    // The letters, then the key that stays up.
    constexpr double kKeySize = 36;
    constexpr double kGap = 7;
    const double left = (width() - (kCount * (kKeySize + kGap) - kGap)) / 2.0;
    for (int i = 0; i < kCount; ++i) {
      const int at = kFirst + i * kStep;
      mio::DrawKey(p, QRectF(left + i * (kKeySize + kGap), 158, kKeySize,
                             kKeySize),
                   QString::fromLatin1(kKeys[i]), Down(t, at, 110));
    }
    const QRectF space((width() - 240) / 2.0, 204, 240, 36);
    mio::DrawKey(p, space, QStringLiteral("Space"), 0);
    p->setPen(th.accent);
    p->setFont(mio::Font(20, QFont::DemiBold));
    p->drawText(QRectF(space.right() + 16, 204, 120, 36),
                Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("0回"));
  }

  // 今日は + Space -> gray いい天気, Enter takes both.
  void PaintGray(QPainter* p, int t) const {
    constexpr int kSpace = 1100;
    constexpr int kEnter = 3000;
    constexpr int kEnd = kEnter + 3200;
    t %= kEnd;
    const bool converted = t >= kSpace;
    const bool done = t >= kEnter;
    const QString word =
        converted ? QStringLiteral("今日は") : QStringLiteral("きょうは");
    if (done) {
      PaintField(p, QStringLiteral("今日はいい天気"), QString(), QString(),
                 CaretOn(t), Fade(t, kEnd));
    } else {
      PaintField(p, QString(), word,
                 t >= kSpace + 250 ? QStringLiteral("いい天気") : QString(),
                 CaretOn(t), 1);
    }
    PaintTwoKeys(p, QStringLiteral("変換"), Down(t, kSpace, 190),
                 QStringLiteral("続きも入力"),
                 Down(t, kEnter, 190));
  }

  void PaintTwoKeys(QPainter* p, const QString& first, double first_down,
                    const QString& second, double second_down) const {
    const double mid = width() / 2.0;
    mio::DrawKey(p, QRectF(mid - 212, 172, 200, 56), QStringLiteral("Space"),
                 first_down, first);
    mio::DrawKey(p, QRectF(mid + 12, 172, 200, 56), QStringLiteral("Enter"),
                 second_down, second);
  }

  // saiyop: 「もしかして」 最初, taken with one Space.
  void PaintTypo(QPainter* p, int t) const {
    const Theme& th = CurrentTheme();
    static const char* const kShown[] = {"",     "s",     "さ",  "さい",
                                         "さいy", "さいよ", "さいよp"};
    constexpr int kFirst = 500;
    constexpr int kStep = 210;
    constexpr int kCount = 6;
    constexpr int kList = kFirst + kStep * kCount + 200;
    constexpr int kSpace = kList + 1500;
    constexpr int kEnd = kSpace + 3200;
    t %= kEnd;
    const int typed =
        t < kFirst ? 0 : std::min(kCount, (t - kFirst) / kStep + 1);
    const bool fixed = t >= kSpace;
    const double x = PaintField(
        p, QString(),
        fixed ? QStringLiteral("最初") : QString::fromUtf8(kShown[typed]),
        QString(), CaretOn(t) || (typed > 0 && typed < kCount),
        Fade(t, kEnd));
    const double shown = Ease(t, kList, 160) * (1 - Ease(t, kSpace, 160));
    if (shown > 0) {
      p->save();
      p->setOpacity(shown);
      const QRectF list(x - 12, Field().bottom() - 6, 248, 46);
      PaintSheet(p, list, 6);
      p->setPen(Qt::NoPen);
      p->setBrush(th.accent);
      p->drawRoundedRect(QRectF(list.left() + 6, list.top() + 12, 3, 22), 1.5,
                         1.5);
      p->setPen(th.ink);
      p->setFont(mio::Font(20));
      p->drawText(list.adjusted(20, 0, -14, 0),
                  Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("最初"));
      p->setPen(th.accent);
      p->setFont(mio::Font(14, QFont::DemiBold));
      p->drawText(list.adjusted(20, 0, -14, 0),
                  Qt::AlignRight | Qt::AlignVCenter,
                  QStringLiteral("もしかして"));
      p->restore();
    }
    mio::DrawKey(p, QRectF((width() - 240) / 2.0, 200, 240, 40),
                 QStringLiteral("Space"), Down(t, kSpace, 190));
  }

  const Scene scene_;
  bool moving_ = true;
  QTimer* timer_ = nullptr;
  QElapsedTimer clock_;
};

// One of the three tools on the last page: a small drawing, a name, a line.
class ToolCard : public QWidget {
 public:
  enum class Tool { kShelf, kHistory, kRecap };
  ToolCard(Tool tool, const QString& name, const QString& text,
           QWidget* parent)
      : QWidget(parent), tool_(tool), name_(name), text_(text) {
    setFixedSize(kToolWidth + 16, kToolHeight + 16);  // Room for the shadow
    setAccessibleName(name);
    setAccessibleDescription(text);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    const Theme& th = CurrentTheme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF all = QRectF(rect()).adjusted(8.5, 6.5, -8.5, -10.5);
    PaintSheet(&p, all, 8);
    const QRectF art(all.left(), all.top() + 4, all.width(), 108);
    switch (tool_) {
      case Tool::kShelf:
        PaintShelf(&p, art);
        break;
      case Tool::kHistory:
        PaintHistory(&p, art);
        break;
      case Tool::kRecap:
        PaintRecap(&p, art);
        break;
    }
    p.setPen(th.ink);
    p.setFont(mio::Font(15, QFont::DemiBold));
    p.drawText(QRectF(all.left() + 16, all.top() + 118, all.width() - 32, 24),
               Qt::AlignLeft | Qt::AlignVCenter, name_);
    p.setPen(th.sub);
    p.setFont(mio::Font(12));
    p.drawText(QRectF(all.left() + 16, all.top() + 146, all.width() - 30, 54),
               Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text_);
  }

 public:
  static constexpr int kToolWidth = 180;
  static constexpr int kToolHeight = 208;

 private:
  static void Slip(QPainter* p, const QRectF& r, const QString& text) {
    const Theme& th = CurrentTheme();
    p->setPen(QPen(th.line, 1));
    p->setBrush(th.dark ? th.hover : th.paper);
    p->drawRoundedRect(r, 4, 4);
    p->setPen(th.ink);
    p->setFont(mio::Font(12));
    p->drawText(r.adjusted(8, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter,
                text);
  }

  void PaintShelf(QPainter* p, const QRectF& a) const {
    const Theme& th = CurrentTheme();
    // The shelf: its handle at the edge of the screen, two cards.
    const double w = std::min(104.0, a.width() - 34);
    const double x = a.right() - w - 14;
    p->setPen(Qt::NoPen);
    p->setBrush(th.accent_fill);
    p->drawRoundedRect(QRectF(a.right() - 7, a.top() + 16, 4, 34), 2, 2);
    Slip(p, QRectF(x, a.top() + 10, w, 22), QStringLiteral("見積もり.pdf"));
    Slip(p, QRectF(x, a.top() + 36, w, 22), QStringLiteral("060-0000"));
    // One card on its way to another application, clear of the shelf.
    p->save();
    p->translate(a.left() + 16, a.top() + 74);
    p->rotate(-4);
    Slip(p, QRectF(0, 0, 88, 22), QStringLiteral("ありがとう！"));
    p->restore();
    const QPointF tip(a.left() + 96, a.top() + 80);
    QPainterPath arrow;
    arrow.moveTo(tip);
    for (const QPointF& d :
         {QPointF(0, 15), QPointF(3.6, 11.6), QPointF(6.2, 17.2),
          QPointF(8.6, 16.1), QPointF(6.1, 10.7), QPointF(10.8, 10.5)}) {
      arrow.lineTo(tip + d);
    }
    arrow.closeSubpath();
    p->setPen(QPen(th.dark ? QColor(0x1A, 0x1D, 0x22) : QColor(Qt::white), 2.5,
                   Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(arrow);
    p->setPen(Qt::NoPen);
    p->setBrush(th.ink);
    p->drawPath(arrow);
  }

  void PaintHistory(QPainter* p, const QRectF& a) const {
    const Theme& th = CurrentTheme();
    const double x = a.left() + 16;
    p->setFont(mio::Font(12));
    const QFontMetricsF m(p->font());
    const char* const times[] = {"14:02", "14:02", "14:03"};
    const char* const texts[] = {"会議は", "2時", "3時から"};
    for (int i = 0; i < 3; ++i) {
      const double y = a.top() + 14 + i * 27;
      p->setPen(th.sub);
      p->drawText(QRectF(x, y, 44, 20), Qt::AlignLeft | Qt::AlignVCenter,
                  QString::fromLatin1(times[i]));
      const QString s = QString::fromUtf8(texts[i]);
      const bool gone = i == 1;
      p->setPen(gone ? th.danger : th.ink);
      p->drawText(QRectF(x + 46, y, 90, 20),
                  Qt::AlignLeft | Qt::AlignVCenter, s);
      if (gone) {
        p->setPen(QPen(th.danger, 1.5));
        p->drawLine(QPointF(x + 44, y + 10),
                    QPointF(x + 48 + m.horizontalAdvance(s), y + 10));
      }
    }
  }

  void PaintRecap(QPainter* p, const QRectF& a) const {
    const Theme& th = CurrentTheme();
    p->setPen(th.accent);
    p->setFont(mio::Font(24, QFont::Bold));
    p->drawText(QRectF(a.left() + 16, a.top() + 8, a.width() - 32, 34),
                Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("84,213"));
    p->setPen(Qt::NoPen);
    const double full = a.width() - 32;
    const double parts[] = {1.0, 0.62, 0.36};
    for (int i = 0; i < 3; ++i) {
      QColor c = th.accent;
      c.setAlphaF(1.0 - i * 0.3);
      p->setBrush(c);
      p->drawRoundedRect(
          QRectF(a.left() + 16, a.top() + 50 + i * 15, full * parts[i], 8), 4,
          4);
    }
  }

  const Tool tool_;
  const QString name_;
  const QString text_;
};

// The three tools side by side on the same ground.
class Tools : public QWidget {
 public:
  explicit Tools(QWidget* parent) : QWidget(parent) {
    setFixedHeight(kStageHeight);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    row->addStretch(1);
    const auto add = [this, row](ToolCard::Tool tool, const QString& name,
                                 const QString& text) {
      row->addWidget(new ToolCard(tool, name, text, this));
    };
    add(ToolCard::Tool::kShelf, QStringLiteral("コピー棚"),
        QStringLiteral("コピーしたものが画面の端に並びます。"
                       "ドラッグで貼り付けます。"));
    add(ToolCard::Tool::kHistory, QStringLiteral("モジレコ"),
        QStringLiteral("打った文字と消した文字を、あとから見返せます。"
                       "はじめはオフです。"));
    add(ToolCard::Tool::kRecap, QStringLiteral("月末まとめ"),
        QStringLiteral("その月に打った文字の数と、よく使った言葉を"
                       "まとめます。"));
    row->addStretch(1);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    PaintGround(&p, rect(), 9000);
  }
};

// Where you are in the tour. The long mark glides to the new place.
class Dots : public QWidget {
 public:
  explicit Dots(int count, QWidget* parent) : QWidget(parent), count_(count) {
    setFixedSize(84, 16);
    glide_ = new mio::Tween(this, 240, [this](double at) {
      at_ = at;
      update();
    });
  }
  void MoveTo(int page) {
    if (isVisible() && mio::AnimationsWanted()) {
      glide_->Start(at_, page);
    } else {
      glide_->Stop();
      at_ = page;
      update();
    }
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    const Theme& th = CurrentTheme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    double x = (width() - (count_ * 16 + 4)) / 2.0;
    for (int i = 0; i < count_; ++i) {
      const double here = std::max(0.0, 1 - std::abs(at_ - i));
      p.setBrush(Mix(th.dark ? Mix(th.line, th.control, 0.5) : th.line, th.accent, here));
      p.drawRoundedRect(QRectF(x, 4, 8 + 12 * here, 8), 4, 4);
      x += 16 + 12 * here;
    }
  }

 private:
  const int count_;
  double at_ = 0;
  mio::Tween* glide_ = nullptr;
};

// Lies over the pages for a moment while one gives way to the next: the
// picture fades over, the words come in from the side one goes to.
class Turn : public QWidget {
 public:
  explicit Turn(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hide();
    tween_ = new mio::Tween(this, 260, [this](double x) {
      x_ = x;
      if (x >= 1) {
        hide();
        if (then_) then_();
      } else {
        update();
      }
    });
  }
  void Start(const QPixmap& from, const QPixmap& to, int direction,
             std::function<void()> then) {
    from_ = from;
    to_ = to;
    direction_ = direction;
    then_ = std::move(then);
    x_ = 0;
    show();
    raise();
    tween_->Start(0, 1);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.drawPixmap(0, 0, from_);
    p.setClipRect(0, 0, width(), kStageHeight);
    p.setOpacity(x_);
    p.drawPixmap(0, 0, to_);
    p.setClipRect(0, kStageHeight, width(), height() - kStageHeight);
    p.setOpacity(1);
    p.fillRect(rect(), CurrentTheme().card);
    p.setOpacity(std::max(0.0, 1 - 2.5 * x_));
    p.drawPixmap(QPointF(-12.0 * direction_ * x_, 0), from_);
    p.setOpacity(x_);
    p.drawPixmap(QPointF(20.0 * direction_ * (1 - x_), 0), to_);
  }

 private:
  QPixmap from_;
  QPixmap to_;
  int direction_ = 1;
  double x_ = 0;
  std::function<void()> then_;
  mio::Tween* tween_ = nullptr;
};

QWidget* MakePage(QWidget* picture, const QString& title, const QString& body,
                  QWidget* parent) {
  auto* page = new QWidget(parent);
  page->setObjectName(QStringLiteral("page"));
  auto* layout = new QVBoxLayout(page);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  picture->setParent(page);
  layout->addWidget(picture);
  layout->addSpacing(22);
  auto* head = new QLabel(title, page);
  head->setProperty("role", "title");
  head->setWordWrap(true);
  head->setContentsMargins(kSide, 0, kSide, 0);
  layout->addWidget(head);
  layout->addSpacing(8);
  auto* text = new QLabel(page);
  text->setTextFormat(Qt::RichText);
  mio::SetColorText(text, body);
  text->setWordWrap(true);
  text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  text->setContentsMargins(kSide, 0, kSide, 0);
  layout->addWidget(text);
  layout->addStretch(1);
  return page;
}

QString Paragraphs(const QStringList& lines) {
  QString html;
  for (const QString& line : lines) {
    // A fixed height: a percentage follows the line height of the font, which
    // is much larger in some Japanese fonts.
    html += QStringLiteral("<p style=\"margin:0 0 6px 0; line-height:22px; "
                           "-qt-line-height-type:fixed;\">%1</p>")
                .arg(line);
  }
  return html;
}

QString Sub(const QString& text) {
  return QStringLiteral("<span style=\"color:@sub;\">%1</span>").arg(text);
}

}  // namespace

bool SakiyomiFullScreenAppActive() {
#ifdef _WIN32
  QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
  if (FAILED(::SHQueryUserNotificationState(&state))) return false;
  return state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN ||
         state == QUNS_PRESENTATION_MODE;
#else   // _WIN32
  return false;
#endif  // _WIN32
}

WelcomeDialog::WelcomeDialog(QWidget* parent) : QDialog(parent) {
  setWindowTitle(QStringLiteral("mio はじめに"));
  // On white, not on the gray of the windows with cards.
  mio::FollowTheme(this, [this]() {
    setStyleSheet(mio::WindowStyle() +
                  QStringLiteral("QDialog, #page { background:%1; }")
                      .arg(CurrentTheme().card.name()));
  });
  setFixedSize(kWidth, 500);
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 24);
  layout->setSpacing(8);

  pages_ = new QStackedWidget(this);
  pages_->addWidget(MakePage(
      new Stage(Stage::Scene::kAuto, this),
      QStringLiteral("打つだけで漢字に変わります"),
      Paragraphs(
          {QStringLiteral("Space を押さなくても、入力に合わせて自動で変換します。"
                          "<b>Enter</b> で確定します。"),
           Sub(QStringLiteral("前の文と、最近入力した話題も変換の手がかりに"
                              "します。"))}),
      this));
  pages_->addWidget(MakePage(
      new Stage(Stage::Scene::kGray, this),
      QStringLiteral("続きの言葉をグレーで表示します"),
      Paragraphs(
          {QStringLiteral("変換したあと、続きを予測できたときに表示します。"
                          "<b>Enter</b> でまとめて入力します。"),
           Sub(QStringLiteral("不要なときは、そのまま次を入力すると消えます。"
                              "入力するキーは設定で変えられます。"))}),
      this));
  pages_->addWidget(MakePage(
      new Stage(Stage::Scene::kTypo, this),
      QStringLiteral("打ち間違いは「もしかして」で直せます"),
      Paragraphs(
          {QStringLiteral("候補に「もしかして」が出たら、<b>Space</b> を1回押すと"
                          "直ります。"),
           Sub(QStringLiteral("違う漢字になったときは <b>Space</b> でほかの候補、"
                              "ひらがなに戻すときは <b>F6</b> を押します。"))}),
      this));
  pages_->addWidget(MakePage(
      new Tools(this), QStringLiteral("コピーや入力の記録も、あとから使えます"),
      Paragraphs(
          {QStringLiteral("入力した文字は<b>端末内で処理</b>し、外部には"
                          "送信しません。どの機能もオフにできます。"),
           Sub(QStringLiteral("右下の「あ」を右クリックすると、いつでも"
                              "開けます。更新の確認もここからできます。"))}),
      this));
  layout->addWidget(pages_, 1);

  // Three columns, the outer ones equally wide: the dots stay in the middle
  // of the window.
  auto* row = new QGridLayout();
  row->setContentsMargins(kSide, 0, kSide, 0);
  row->setHorizontalSpacing(8);
  skip_ = new QPushButton(QStringLiteral("とばす"), this);
  mio::SetKind(skip_, mio::Kind::kQuiet);
  dots_ = new Dots(pages_->count(), this);
  back_ = new QPushButton(QStringLiteral("戻る"), this);
  mio::SetKind(back_, mio::Kind::kPlain);
  next_ = new QPushButton(QStringLiteral("次へ"), this);
  mio::SetKind(next_, mio::Kind::kPrimary);
  for (QPushButton* b : {back_, next_}) b->setMinimumWidth(92);
  auto* right = new QHBoxLayout();
  right->setSpacing(8);
  right->addStretch(1);
  right->addWidget(back_);
  right->addWidget(next_);
  row->addWidget(skip_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
  row->addWidget(dots_, 0, 1, Qt::AlignCenter);
  row->addLayout(right, 0, 2);
  row->setColumnMinimumWidth(0, 200);
  row->setColumnMinimumWidth(2, 200);
  row->setColumnStretch(0, 1);
  row->setColumnStretch(2, 1);
  layout->addLayout(row);

  QObject::connect(skip_, &QPushButton::clicked, this, [this]() { reject(); });
  QObject::connect(back_, &QPushButton::clicked, this, [this]() {
    Go(pages_->currentIndex() - 1);
  });
  QObject::connect(next_, &QPushButton::clicked, this, [this]() {
    if (pages_->currentIndex() + 1 >= pages_->count()) {
      accept();
    } else {
      Go(pages_->currentIndex() + 1);
    }
  });
  turn_ = new Turn(this);
  turn_->setGeometry(0, 0, kWidth, 500);
  Go(0);
}

WelcomeDialog::~WelcomeDialog() = default;

// static
void WelcomeDialog::Run(QWidget* parent) {
  WelcomeDialog dialog(parent);
  // Opened from the menu: the tour has been seen, so the automatic one after
  // installing is not needed any more.
  session::FirstRunWelcome::MarkShown();
  dialog.exec();
}

// static
int WelcomeDialog::RunFirstTime() {
  // Started by the IME after installing. Like every sakiyomi notice, the tour
  // stays on top but does not take the keyboard away from the app the user is
  // typing in, and it waits while a full-screen app (a game, a slide show) is
  // in front. The marker is written only once the tour is really on the
  // screen, so a tour that never appeared is offered again later.
  QApplication::setQuitOnLastWindowClosed(false);
  WelcomeDialog dialog(nullptr);
  dialog.setWindowFlag(Qt::WindowStaysOnTopHint, true);
  dialog.setAttribute(Qt::WA_ShowWithoutActivating, true);
  bool marked = false;
  bool closed = false;
  int waited_seconds = 0;
  constexpr int kCheckSeconds = 2;
  constexpr int kGiveUpSeconds = 4 * 60 * 60;
  QTimer timer;
  const auto check = [&]() {
    if (closed) return;
    if (SakiyomiFullScreenAppActive()) {
      if (dialog.isVisible()) dialog.hide();
      waited_seconds += kCheckSeconds;
      if (!marked && waited_seconds >= kGiveUpSeconds) QApplication::quit();
      return;
    }
    if (!dialog.isVisible()) dialog.show();
    if (!marked) marked = session::FirstRunWelcome::MarkShown();
  };
  QObject::connect(&timer, &QTimer::timeout, &dialog, check);
  QObject::connect(&dialog, &QDialog::finished, &dialog, [&closed]() {
    closed = true;
    QApplication::quit();
  });
  timer.start(kCheckSeconds * 1000);
  check();
  return QApplication::exec();
}

void WelcomeDialog::Go(int page) {
  const int count = pages_->count();
  if (page < 0 || page >= count) return;
  const int from = pages_->currentIndex();
  const bool turn = isVisible() && page != from && mio::AnimationsWanted();
  const QPixmap before = turn ? pages_->grab() : QPixmap();
  pages_->setCurrentIndex(page);
  if (turn) {
    turn_->setGeometry(pages_->geometry());
    static_cast<Turn*>(turn_)->Start(
        before, pages_->grab(), page > from ? 1 : -1, [this]() {
          // The new picture stood still at its first moment until now.
          if (auto* stage = pages_->currentWidget()->findChild<QWidget*>(
                  QStringLiteral("stage"))) {
            static_cast<Stage*>(stage)->Restart();
          }
        });
  }
  static_cast<Dots*>(dots_)->MoveTo(page);
  dots_->setAccessibleName(
      QStringLiteral("%1 / %2").arg(page + 1).arg(count));
  const bool last = page + 1 == count;
  // Hidden but still taking its place, so that the buttons do not move.
  for (QPushButton* b : {back_, skip_}) {
    QSizePolicy policy = b->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    b->setSizePolicy(policy);
  }
  back_->setVisible(page > 0);
  skip_->setVisible(!last);
  next_->setText(last ? QStringLiteral("はじめる") : QStringLiteral("次へ"));
  // Enter and Space always go forward, also on the last page, where hiding
  // とばす would otherwise hand the focus to 戻る.
  next_->setDefault(true);
  next_->setFocus();
}

}  // namespace gui
}  // namespace mozc
