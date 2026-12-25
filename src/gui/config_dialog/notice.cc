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

#include "gui/config_dialog/notice.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRectF>
#include <QScreen>
#include <QSizePolicy>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>
#include <vector>

#include "gui/config_dialog/mio_style.h"

namespace mozc {
namespace gui {
namespace mio {
namespace {
constexpr int kWidth = 380;
}  // namespace

class Notice::Bar : public QWidget {
 public:
  explicit Bar(QWidget* parent) : QWidget(parent) {
    setFixedHeight(6);
    timer_ = new QTimer(this);
    QObject::connect(timer_, &QTimer::timeout, this, [this]() {
      phase_ = (phase_ + 3) % 120;
      update();
    });
  }
  void SetValue(int value) {
    value_ = value;
    if (value < 0 && AnimationsWanted()) {
      if (!timer_->isActive()) timer_->start(40);
    } else {
      timer_->stop();
    }
    update();
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    const Theme& t = CurrentTheme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    const QRectF all = rect();
    p.setBrush(t.accent_soft);
    p.drawRoundedRect(all, 3, 3);
    p.setBrush(t.accent_fill);
    QRectF done = all;
    if (value_ >= 0) {
      done.setWidth(all.width() * value_ / 100.0);
    } else {
      const double w = all.width() * 0.3;
      done = QRectF((all.width() + w) * phase_ / 120.0 - w, 0, w, all.height())
                 .intersected(all);
    }
    if (done.width() > 0.5) p.drawRoundedRect(done, 3, 3);
  }

 private:
  int value_ = 0;
  int phase_ = 50;
  QTimer* timer_ = nullptr;
};

Notice::Notice(QWidget* parent, Qt::WindowFlags flags)
    : QWidget(parent, flags) {
  setObjectName(QStringLiteral("notice"));
  setWindowTitle(QStringLiteral("mio"));
  setAttribute(Qt::WA_StyledBackground, true);
  const bool framed = !flags.testFlag(Qt::FramelessWindowHint);
  FollowTheme(this, [this, framed]() {
    const Theme& t = CurrentTheme();
    setStyleSheet(
        WindowStyle() +
        QStringLiteral("QWidget#notice { background:%1; border:%2; }")
            .arg(t.card.name(), framed ? QStringLiteral("0")
                                       : QStringLiteral("1px solid ") +
                                             t.line.name()));
  });
  column_ = new QVBoxLayout(this);
  column_->setContentsMargins(20, 18, 20, 18);
  column_->setSpacing(4);
  title_ = new QLabel(this);
  title_->setProperty("role", "heading");
  title_->setWordWrap(true);
  body_ = new QLabel(this);
  body_->setWordWrap(true);
  bar_ = new Bar(this);
  more_ = new QPushButton(this);
  SetKind(more_, Kind::kQuiet);
  detail_ = new QPlainTextEdit(this);
  detail_->setReadOnly(true);
  detail_->setFixedHeight(88);
  detail_->setAccessibleName(QStringLiteral("詳しく"));
  column_->addWidget(title_);
  column_->addWidget(body_);
  column_->addSpacing(2);
  column_->addWidget(bar_);
  column_->addWidget(more_, 0, Qt::AlignLeft);
  column_->addWidget(detail_);
  buttons_ = new QHBoxLayout();
  buttons_->setContentsMargins(0, 10, 0, 0);
  buttons_->setSpacing(8);
  column_->addLayout(buttons_);
  QObject::connect(more_, &QPushButton::clicked, this, [this]() {
    OpenDetail(!detail_->isVisible());
    PutInCorner();
  });
  OpenDetail(false);
}

void Notice::OpenDetail(bool open) {
  detail_->setVisible(open);
  if (detail_widget_ != nullptr) {
    detail_widget_->setVisible(open &&
                               !detail_widget_->property("unused").toBool());
  }
  more_->setText(open ? QStringLiteral("詳しく ▾") : QStringLiteral("詳しく ▸"));
}

void Notice::SetDetailWidget(QWidget* widget) {
  detail_widget_ = widget;
  widget->setParent(this);
  column_->insertWidget(6, widget, 0, Qt::AlignLeft);
  widget->hide();
}

void Notice::SetProgress(const QString& title, int bar) {
  title_->setText(title);
  bar_->SetValue(bar);
}

void Notice::Show(const QString& title, const QString& body, int bar,
                  const std::vector<Action>& actions, const QString& detail) {
  title_->setText(title);
  body_->setText(body);
  body_->setVisible(!body.isEmpty());
  bar_->setVisible(bar != kNoBar);
  bar_->SetValue(bar == kNoBar ? 0 : bar);
  detail_->setPlainText(detail);
  more_->setVisible(!detail.isEmpty());
  OpenDetail(false);
  for (QPushButton* old : pressable_) {
    buttons_->removeWidget(old);
    old->hide();
    old->deleteLater();
  }
  pressable_.clear();
  buttons_->setContentsMargins(0, actions.empty() ? 0 : 10, 0, 0);
  for (const Action& action : actions) {
    auto* button = new QPushButton(action.label, this);
    SetKind(button, action.primary ? Kind::kPrimary : Kind::kPlain);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // |run| may put other buttons in the place of this one.
    const std::function<void()> run = action.run;
    QObject::connect(button, &QPushButton::clicked, this, [run]() { run(); });
    buttons_->addWidget(button);
    button->show();
    if (action.primary) button->setFocus();
    pressable_.push_back(button);
  }
  PutInCorner();
}

void Notice::PutInCorner() {
  // Lines that wrap: the height follows from the width.
  ensurePolished();
  for (QWidget* w : findChildren<QWidget*>()) w->ensurePolished();
  column_->activate();
  setFixedSize(kWidth, column_->hasHeightForWidth()
                           ? column_->totalHeightForWidth(kWidth)
                           : column_->totalSizeHint().height());
  const QScreen* screen = QGuiApplication::primaryScreen();
  if (screen == nullptr) return;
  // (A few pixels of difference come from the window frame becoming known
  // after the first show; that is not the person moving it.)
  if (anchored_ && (pos() - anchored_at_).manhattanLength() > 40) return;
  const QRect area = screen->availableGeometry();
  const QRect frame = frameGeometry();
  move(area.right() - frame.width() - 16, area.bottom() - frame.height() - 16);
  anchored_at_ = pos();
  anchored_ = true;
}

}  // namespace mio
}  // namespace gui
}  // namespace mozc
