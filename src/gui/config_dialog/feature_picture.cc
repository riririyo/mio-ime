// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

#include "gui/config_dialog/mio_widgets.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPoint>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <cstddef>

#include "gui/config_dialog/feature_picture.h"

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>
#include <algorithm>
#include <functional>
#include <utility>

#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/monthly_recap_dialog.h"

namespace mozc {
namespace gui {
namespace {

using mio::CurrentTheme;
using mio::Theme;

constexpr int kHeight = 140;
constexpr int kLeft = Qt::AlignLeft | Qt::AlignVCenter;

// A sheet on the blue ground.
void Sheet(QPainter* p, const QRectF& r) {
  p->setPen(Qt::NoPen);
  p->setBrush(CurrentTheme().card);
  p->drawRoundedRect(r, 6, 6);
}

// A key as it is drawn everywhere in mio: a flat cap with its name.
double Key(QPainter* p, double x, double middle, const QString& name) {
  const Theme& t = CurrentTheme();
  p->setFont(mio::Font(12));
  const double w = QFontMetricsF(p->font()).horizontalAdvance(name) + 16;
  const QRectF r(x + 0.5, middle - 11.5, w, 23);
  p->setPen(QPen(t.control, 1));
  p->setBrush(t.card);
  p->drawRoundedRect(r, 4, 4);
  p->setPen(t.ink);
  p->drawText(r, Qt::AlignCenter, name);
  return x + w;
}

// Text on a line; returns where it ends.
double Put(QPainter* p, double x, double middle, const QString& text,
           const QFont& font, const QColor& color, bool underline = false) {
  p->setFont(font);
  p->setPen(color);
  const QFontMetricsF m(font);
  const double w = m.horizontalAdvance(text);
  const double base = middle + (m.ascent() - m.descent()) / 2;
  p->drawText(QPointF(x, base), text);
  if (underline) {
    p->setPen(QPen(CurrentTheme().accent, 2));
    p->drawLine(QPointF(x, base + 7), QPointF(x + w, base + 7));
  }
  return x + w;
}

void PaintTyping(QPainter* p, const QRectF& all,
                 const FeaturePicture::State& state) {
  const Theme& t = CurrentTheme();
  const bool gray = state.on && state.gray;
  const bool typo = state.on && state.typo;
  const double wide = (all.width() - 3 * 20) / 100;
  const QRectF left(20, 24, wide * 58, all.height() - 48);
  const QRectF right(left.right() + 20, 24, wide * 42, left.height());
  Sheet(p, left);
  Sheet(p, right);
  // 今日は, the gray words after the cursor and the key that takes them.
  const QFont big = mio::Font(26);
  double x = Put(p, left.left() + 20, left.center().y(),
                 QStringLiteral("今日は"), big, t.ink, true);
  p->setPen(QPen(t.ink, 1.5));
  p->drawLine(QPointF(x + 2, left.center().y() - 15),
              QPointF(x + 2, left.center().y() + 15));
  if (gray) {
    QColor pale = t.sub;
    pale.setAlphaF(0.75);
    x = Put(p, x + 5, left.center().y(), QStringLiteral("いい天気"), big,
            pale);
    const QFont small = mio::Font(12);
    const QString does = QStringLiteral("で入力");
    const QFontMetricsF m(small);
    // In a narrow window the key says it alone.
    double w =
        m.horizontalAdvance(state.key) + 16 + 6 + m.horizontalAdvance(does);
    const bool words = x + 12 + w <= left.right() - 10;
    if (!words) w = m.horizontalAdvance(state.key) + 16;
    x = Key(p, std::max(x + 12, left.right() - 20 - w), left.center().y(),
            state.key);
    if (words) Put(p, x + 6, left.center().y(), does, small, t.sub);
  }
  // A slip of the fingers, and the word that was meant.
  const double x2 = right.left() + 18;
  const double line = typo ? right.top() + 26 : right.center().y();
  Put(p, x2, line, QStringLiteral("さいよp"), mio::Font(18), t.ink, true);
  if (typo) {
    const QRectF row(right.left() + 8, right.bottom() - 42,
                     right.width() - 16, 34);
    p->setPen(Qt::NoPen);
    p->setBrush(t.accent_soft);
    p->drawRoundedRect(row, 4, 4);
    Put(p, x2, row.center().y(), QStringLiteral("採用"), mio::Font(18), t.ink);
    p->setFont(mio::Font(13));
    p->setPen(t.accent);
    p->drawText(row.adjusted(0, 0, -10, 0), Qt::AlignRight | Qt::AlignVCenter,
                QStringLiteral("もしかして"));
  }
}

void Pin(QPainter* p, const QPointF& at, bool in) {
  const Theme& t = CurrentTheme();
  p->setPen(QPen(in ? t.accent : t.control, 1.4));
  p->setBrush(in ? QBrush(t.accent) : QBrush(Qt::NoBrush));
  p->save();
  p->translate(at);
  p->rotate(40);
  p->drawRoundedRect(QRectF(-3, -7, 6, 6), 1, 1);
  p->drawLine(QPointF(-5, 0), QPointF(5, 0));
  p->drawLine(QPointF(0, 0), QPointF(0, 6));
  p->restore();
}

void PaintShelf(QPainter* p, const QRectF& all) {
  const Theme& t = CurrentTheme();
  // The shelf at the right edge of the screen, and its blue handle.
  const QRectF shelf(all.right() - 268, 14, 248, 92);
  Sheet(p, shelf);
  const QFont small = mio::Font(13);
  const char* const texts[] = {"会議は3時からです。", "見積もり.pdf",
                               "060-0000 札幌市中央区"};
  for (int i = 0; i < 3; ++i) {
    const double y = shelf.top() + 18 + i * 28;
    if (i > 0) {
      p->setPen(QPen(t.line, 1));
      p->drawLine(QPointF(shelf.left() + 14, y - 14.5),
                  QPointF(shelf.right() - 14, y - 14.5));
    }
    Put(p, shelf.left() + 14, y, QString::fromUtf8(texts[i]), small, t.ink);
    Pin(p, QPointF(shelf.right() - 20, y), i == 2);
  }
  p->setPen(Qt::NoPen);
  p->setBrush(t.accent_fill);
  const QRectF handle(shelf.right() - 58, shelf.bottom() + 8, 58, 14);
  p->drawRoundedRect(handle, 7, 7);
  p->setPen(Qt::white);
  p->setFont(mio::Font(10, QFont::DemiBold));
  p->drawText(handle, Qt::AlignCenter, QStringLiteral("3"));
  // One of them dragged into a text that is being written.
  const QRectF mail(20, 24, shelf.left() - 20 - 56, all.height() - 48);
  Sheet(p, mail);
  Put(p, mail.left() + 18, mail.top() + 28, QStringLiteral("送り先は"),
      mio::Font(18), t.ink);
  const QFont body = mio::Font(14);
  const QString address = QStringLiteral("060-0000 札幌市中央区");
  const double w = QFontMetricsF(body).horizontalAdvance(address) + 24;
  const QRectF slip(mail.left() + 14, mail.top() + 50, w, 30);
  p->setPen(QPen(t.accent, 1));
  p->setBrush(t.accent_soft);
  p->drawRoundedRect(slip.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
  Put(p, slip.left() + 12, slip.center().y(), address, body, t.ink);
  const QPointF tip(slip.right() - 8, slip.center().y() + 2);
  QPainterPath arrow;
  arrow.moveTo(tip);
  for (const QPointF& d :
       {QPointF(0, 17), QPointF(4, 13.2), QPointF(7, 19.5), QPointF(9.8, 18.3),
        QPointF(6.9, 12.1), QPointF(12.2, 12)}) {
    arrow.lineTo(tip + d);
  }
  arrow.closeSubpath();
  p->setPen(QPen(t.card, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p->drawPath(arrow);
  p->setPen(Qt::NoPen);
  p->setBrush(t.ink);
  p->drawPath(arrow);
}

void PaintHistory(QPainter* p, const QRectF& all) {
  const Theme& t = CurrentTheme();
  const QRectF sheet(20, 16, all.width() - 40, all.height() - 32);
  Sheet(p, sheet);
  struct Entry {
    const char* time;
    const char* app;
    const char* text;
    bool gone;
  };
  const Entry entries[] = {{"14:02", "メモ帳", "会議は2時からです。", true},
                           {"14:02", "メモ帳", "会議は3時からです。", false},
                           {"14:05", "Chrome", "＊＊＊＊＊＊＊＊", false}};
  for (int i = 0; i < 3; ++i) {
    const Entry& e = entries[i];
    const double y = sheet.top() + 24 + i * 30;
    Put(p, sheet.left() + 18, y, QString::fromUtf8(e.time), mio::Font(13),
        t.sub);
    Put(p, sheet.left() + 74, y, QString::fromUtf8(e.app), mio::Font(13),
        t.sub);
    const double x = sheet.left() + 150;
    const double end = Put(p, x, y, QString::fromUtf8(e.text), mio::Font(17),
                           e.gone ? t.danger : t.ink);
    if (e.gone) {
      p->setPen(QPen(t.danger, 1.5));
      p->drawLine(QPointF(x, y + 1), QPointF(end, y + 1));
    }
  }
}
}  // namespace

FeaturePicture::FeaturePicture(Kind kind, std::function<State()> state,
                               QWidget* parent)
    : QWidget(parent), kind_(kind), state_(std::move(state)) {
  setFixedHeight(kHeight);
}

void FeaturePicture::paintEvent(QPaintEvent*) {
  const Theme& t = CurrentTheme();
  const State state = state_();
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  QPainterPath round;
  round.addRoundedRect(QRectF(rect()), 8, 8);
  p.setClipPath(round);
  // What is off is pale.
  p.fillRect(rect(), t.paper);
  if (!state.on) p.setOpacity(0.55);
  p.fillRect(rect(), kind_ == Kind::kRecap ? QColor(0x2F, 0x5B, 0xEA)
                                           : t.accent_soft);
  switch (kind_) {
    case Kind::kTyping:
      PaintTyping(&p, rect(), state);
      break;
    case Kind::kShelf:
      PaintShelf(&p, rect());
      break;
    case Kind::kRecap:
      MonthlyRecapDialog::PaintBanner(&p, rect());
      break;
    case Kind::kHistory:
      PaintHistory(&p, rect());
      break;
  }
}

}  // namespace gui
}  // namespace mozc
