// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

#include "gui/config_dialog/mio_widgets.h"

#include <QAbstractItemView>
#include <QEasingCurve>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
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
#include <QVariant>
#include <QVariantAnimation>
#include <algorithm>
#include <cstddef>

#include "gui/config_dialog/mio_style.h"

namespace mozc {
namespace gui {
namespace mio {
namespace {

constexpr int kControlHeight = 32;
constexpr int kSwitchWidth = 40;
constexpr int kSwitchHeight = 20;
constexpr int kSide = 16;

void DrawChevron(QPainter* p, const QPointF& center, bool up,
                 const QColor& color) {
  p->setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p->setBrush(Qt::NoBrush);
  const double d = up ? -2.25 : 2.25;
  QPainterPath path;
  path.moveTo(center + QPointF(-4.5, -d));
  path.lineTo(center + QPointF(0, d));
  path.lineTo(center + QPointF(4.5, -d));
  p->drawPath(path);
}

// Keyboard focus only: a ring after every mouse click is noise.
bool ShowFocus(const QWidget* w) {
  return w->hasFocus() && w->window()->testAttribute(Qt::WA_KeyboardFocusChange);
}

}  // namespace

// ---- Switch ----

Switch::Switch(const QString& name, QWidget* parent) : QCheckBox(parent) {
  setAccessibleName(name);
  setCursor(Qt::PointingHandCursor);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  slide_ = new QVariantAnimation(this);
  slide_->setDuration(140);
  slide_->setEasingCurve(QEasingCurve::OutCubic);
  QObject::connect(slide_, &QVariantAnimation::valueChanged, this,
                   [this](const QVariant& v) {
                     knob_ = v.toDouble();
                     update();
                   });
  QObject::connect(this, &QCheckBox::toggled, this, [this](bool on) {
    slide_->stop();
    const double to = on ? 1.0 : 0.0;
    // Settings that are read in while the window opens do not move.
    if (!isVisible() || !AnimationsWanted()) {
      knob_ = to;
      update();
      return;
    }
    slide_->setStartValue(knob_);
    slide_->setEndValue(to);
    slide_->start();
  });
}

QSize Switch::sizeHint() const {
  // 2 px around it for the focus ring.
  return QSize(kSwitchWidth + 6, kSwitchHeight + 6);
}

QSize Switch::minimumSizeHint() const { return sizeHint(); }

bool Switch::hitButton(const QPoint& pos) const {
  return rect().contains(pos);
}

void Switch::paintEvent(QPaintEvent*) {
  const Theme& t = CurrentTheme();
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRectF track((width() - kSwitchWidth) / 2.0,
                     (height() - kSwitchHeight) / 2.0, kSwitchWidth,
                     kSwitchHeight);
  const double r = kSwitchHeight / 2.0;
  QColor on = t.accent_fill;
  QColor edge = t.control;
  QColor off_knob = t.control;
  QColor on_knob = Qt::white;
  if (!isEnabled()) {
    on = t.dark ? QColor(0x4A, 0x50, 0x5B) : QColor(0xC3, 0xCA, 0xD5);
    edge = on;
    off_knob = on;
    on_knob = t.dark ? QColor(0x8B, 0x92, 0x9E) : QColor(0xFF, 0xFF, 0xFF);
  } else if (underMouse()) {
    on = on.darker(t.dark ? 90 : 110);
  }
  // Off: an outline. The blue comes in while the knob slides.
  p.setPen(QPen(edge, 1));
  p.setBrush(t.card);
  p.drawRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), r - 0.5, r - 0.5);
  if (knob_ > 0) {
    p.save();
    p.setOpacity(knob_);
    p.setPen(Qt::NoPen);
    p.setBrush(on);
    p.drawRoundedRect(track, r, r);
    p.restore();
  }
  const double size = isEnabled() && isDown() ? 14 : 12;
  const double x =
      track.left() + r + knob_ * (kSwitchWidth - kSwitchHeight);
  p.setPen(Qt::NoPen);
  p.setBrush(knob_ > 0.5 ? on_knob : off_knob);
  p.drawEllipse(QPointF(x, track.center().y()), size / 2, size / 2);
  if (ShowFocus(this)) {
    p.setPen(QPen(t.ink, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75),
                      height() / 2.0, height() / 2.0);
  }
}

// ---- Select ----

Select::Select(QWidget* parent) : QComboBox(parent) {
  setCursor(Qt::PointingHandCursor);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  setFocusPolicy(Qt::StrongFocus);
}

QSize Select::sizeHint() const {
  const QFontMetrics m(font());
  int w = 0;
  for (int i = 0; i < count(); ++i) {
    w = std::max(w, m.horizontalAdvance(itemText(i)));
  }
  return QSize(std::max(w + 12 + 32, 96), kControlHeight);
}

QSize Select::minimumSizeHint() const {
  return QSize(std::min(sizeHint().width(), 120), kControlHeight);
}

void Select::showPopup() {
  // The list is never narrower than its longest line.
  view()->setMinimumWidth(sizeHint().width());
  QComboBox::showPopup();
}

void Select::paintEvent(QPaintEvent*) {
  const Theme& t = CurrentTheme();
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const bool ring = hasFocus() || underMouse();
  p.setPen(QPen(isEnabled() && ring ? t.accent : t.line, 1));
  p.setBrush(t.card);
  p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
  p.setPen(isEnabled() ? t.ink : t.faint);
  p.setFont(font());
  const QRect text = rect().adjusted(12, 0, -30, 0);
  p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
             p.fontMetrics().elidedText(currentText(), Qt::ElideRight,
                                        text.width()));
  DrawChevron(&p, QPointF(width() - 17, height() / 2.0), false,
              isEnabled() ? t.sub : t.faint);
}

// ---- Stepper ----

QWidget* MakeStepper(QSpinBox* box, QWidget* parent) {
  auto* holder = new QWidget(parent);
  auto* row = new QHBoxLayout(holder);
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(4);
  box->setButtonSymbols(QAbstractSpinBox::NoButtons);
  box->setAlignment(Qt::AlignCenter);
  box->setFixedSize(52, kControlHeight);
  const auto make = [&](const QString& sign, const QString& name) {
    auto* b = new QPushButton(sign, holder);
    b->setProperty("kind", "step");
    b->setAccessibleName(name);
    PressWithEnter(b);
    b->setAutoRepeat(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);  // the arrow keys work in the box
    b->setFixedSize(kControlHeight, kControlHeight);
    return b;
  };
  QPushButton* less =
      make(QString(QChar(0x2212)), QStringLiteral("1つ減らす"));
  QPushButton* more = make(QStringLiteral("+"), QStringLiteral("1つ増やす"));
  row->addWidget(less);
  row->addWidget(box);
  row->addWidget(more);
  QObject::connect(less, &QPushButton::clicked, box, &QSpinBox::stepDown);
  QObject::connect(more, &QPushButton::clicked, box, &QSpinBox::stepUp);
  const auto limits = [less, more, box](int value) {
    less->setEnabled(value > box->minimum());
    more->setEnabled(value < box->maximum());
  };
  QObject::connect(box, QOverload<int>::of(&QSpinBox::valueChanged), holder,
                   limits);
  limits(box->value());
  return holder;
}

// ---- Chevron ----

Chevron::Chevron(const QString& name, QWidget* parent)
    : QAbstractButton(parent) {
  setCheckable(true);
  setAccessibleName(name);
  setCursor(Qt::PointingHandCursor);
  setFocusPolicy(Qt::StrongFocus);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize Chevron::sizeHint() const { return QSize(32, kControlHeight); }

void Chevron::paintEvent(QPaintEvent*) {
  const Theme& t = CurrentTheme();
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  if (ShowFocus(this)) {
    p.setPen(QPen(t.accent, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 6, 6);
  }
  DrawChevron(&p, QRectF(rect()).center(), isChecked(),
              isEnabled() ? t.sub : t.faint);
}

// ---- Row ----

Row::Row(const QString& name, const QString& note, QWidget* control,
         QWidget* parent)
    : QWidget(parent) {
  auto* all = new QVBoxLayout(this);
  all->setContentsMargins(kSide, 10, kSide, 10);
  all->setSpacing(8);
  line_ = new QHBoxLayout();
  line_->setSpacing(8);
  all->addLayout(line_);
  text_ = new QVBoxLayout();
  text_->setSpacing(2);
  auto* title = new QLabel(name, this);
  title->setWordWrap(true);
  text_->addWidget(title);
  if (!note.isEmpty()) {
    note_ = new QLabel(note, this);
    note_->setProperty("role", "sub");
    note_->setTextFormat(Qt::RichText);
    note_->setWordWrap(true);
    text_->addWidget(note_);
  }
  line_->addLayout(text_, 1);
  line_->addSpacing(8);
  setMinimumHeight(52);
  if (control != nullptr) {
    control->setParent(this);
    line_->addWidget(control, 0, Qt::AlignVCenter);
  }
  if (auto* box = dynamic_cast<Switch*>(control)) {
    press_ = box;
    // The switch itself, not its focus ring, ends where the buttons end.
    all->setContentsMargins(kSide, 10, kSide - 3, 10);
  } else if (auto* chevron = dynamic_cast<Chevron*>(control)) {
    press_ = chevron;
  }
  if (press_ != nullptr) setCursor(Qt::PointingHandCursor);
}

Row* Row::Indent() {
  const int right = layout()->contentsMargins().right();
  layout()->setContentsMargins(kSide + 20, 8, right, 8);
  setMinimumHeight(48);
  return this;
}

Row* Row::Add(QWidget* control) {
  control->setParent(this);
  // After the text and the gap.
  line_->insertWidget(2, control, 0, Qt::AlignVCenter);
  return this;
}

Row* Row::AddBelow(QWidget* control) {
  control->setParent(this);
  static_cast<QVBoxLayout*>(layout())->addWidget(control);
  return this;
}

void Row::mouseReleaseEvent(QMouseEvent* event) {
  if (press_ != nullptr && press_->isEnabled() &&
      event->button() == Qt::LeftButton &&
      rect().contains(event->position().toPoint())) {
    press_->click();
    return;
  }
  QWidget::mouseReleaseEvent(event);
}

void Row::enterEvent(QEnterEvent* event) {
  QWidget::enterEvent(event);
  hover_ = true;
  update();
}

void Row::leaveEvent(QEvent* event) {
  QWidget::leaveEvent(event);
  hover_ = false;
  update();
}

void Row::changeEvent(QEvent* event) {
  QWidget::changeEvent(event);
  if (event->type() == QEvent::EnabledChange && press_ != nullptr) {
    setCursor(isEnabled() ? Qt::PointingHandCursor : Qt::ArrowCursor);
  }
}

void Row::paintEvent(QPaintEvent*) {
  if (!hover_ || press_ == nullptr || !press_->isEnabled()) return;
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setPen(Qt::NoPen);
  p.setBrush(CurrentTheme().hover);
  p.drawRoundedRect(QRectF(rect()).adjusted(4, 3, -4, -3), 5, 5);
}

// ---- Card ----

Card::Card(QWidget* parent) : Card(parent, true) {}

Card::Card(QWidget* parent, bool framed) : QFrame(parent) {
  if (framed) setObjectName(QStringLiteral("card"));
  rows_ = new QVBoxLayout(this);
  const int edge = framed ? 1 : 0;
  rows_->setContentsMargins(edge, edge, edge, edge);
  rows_->setSpacing(0);
}

Row* Card::Add(Row* row) {
  // An open part starts with a line of its own.
  if (rows_->count() > 0 && !(chevron_ != nullptr && rows_->count() == 1)) {
    auto* line = new QFrame(this);
    line->setObjectName(QStringLiteral("hair"));
    line->setFixedHeight(1);
    rows_->addWidget(line);
  }
  rows_->addWidget(row);
  if (chevron_ != nullptr) row->Indent();
  return row;
}

Card* Card::AddMore(const QString& name, const QString& note) {
  auto* chevron = new Chevron(name, this);
  Add(new Row(name, note, chevron, this));
  auto* inner = new Card(this, false);
  inner->chevron_ = chevron;
  // The line under the row belongs to the open part.
  auto* line = new QFrame(inner);
  line->setObjectName(QStringLiteral("hair"));
  line->setFixedHeight(1);
  inner->rows_->addWidget(line);
  inner->setVisible(false);
  rows_->addWidget(inner);
  QObject::connect(chevron, &QAbstractButton::toggled, inner,
                   &QWidget::setVisible);
  return inner;
}

void Card::SetOpen(bool open) {
  if (chevron_ != nullptr) chevron_->setChecked(open);
}

// ---- Contents ----

Contents::Contents(QScrollArea* area, QWidget* parent)
    : QWidget(parent), area_(area) {
  auto* row = new QHBoxLayout(this);
  row->setContentsMargins(12, 6, 12, 6);
  row->setSpacing(2);
  row->addStretch(1);
  glide_ = new QVariantAnimation(this);
  glide_->setDuration(220);
  glide_->setEasingCurve(QEasingCurve::OutCubic);
  QObject::connect(glide_, &QVariantAnimation::valueChanged, area_,
                   [this](const QVariant& v) {
                     // Setting the ends of a stopped animation reports a
                     // value too, which would make the page jump.
                     if (!gliding_) return;
                     to_ = v.toInt();
                     area_->verticalScrollBar()->setValue(to_);
                   });
  QObject::connect(glide_, &QVariantAnimation::finished, this,
                   [this]() { gliding_ = false; });
  QObject::connect(area_->verticalScrollBar(), &QScrollBar::valueChanged, this,
                   [this](int value) {
                     // The person scrolls: that goes first.
                     if (!gliding_ || value != to_) {
                       gliding_ = false;
                       glide_->stop();
                       pressed_ = -1;
                     }
                     Mark();
                   });
}

void Contents::Add(const QString& name, QWidget* heading) {
  auto* word = new QPushButton(name, this);
  word->setProperty("kind", "tab");
  word->setCheckable(true);
  PressWithEnter(word);
  word->setCursor(Qt::PointingHandCursor);
  auto* row = static_cast<QHBoxLayout*>(layout());
  row->insertWidget(row->count() - 1, word);
  const int index = static_cast<int>(parts_.size());
  parts_.push_back({word, heading});
  QObject::connect(word, &QPushButton::clicked, this, [this, index]() {
    QScrollBar* bar = area_->verticalScrollBar();
    const int y = parts_[index].second->mapTo(area_->widget(), QPoint()).y();
    // The first part starts at the very top.
    const int to = std::clamp(index == 0 ? 0 : y + 8, 0, bar->maximum());
    gliding_ = false;
    glide_->stop();
    pressed_ = index;
    Mark();
    if (!AnimationsWanted() || to == bar->value()) {
      bar->setValue(to);
      pressed_ = index;
      Mark();
      return;
    }
    glide_->setStartValue(bar->value());
    glide_->setEndValue(to);
    gliding_ = true;
    glide_->start();
  });
  Mark();
}

void Contents::Mark() {
  int now = pressed_;
  if (now < 0) {
    now = 0;
    const int top = area_->verticalScrollBar()->value();
    for (size_t i = 0; i < parts_.size(); ++i) {
      if (parts_[i].second->mapTo(area_->widget(), QPoint()).y() <= top + 60) {
        now = static_cast<int>(i);
      }
    }
    // At the end of the page the last part counts, however short it is.
    const QScrollBar* bar = area_->verticalScrollBar();
    if (!parts_.empty() && bar->maximum() > 0 && top >= bar->maximum()) {
      now = static_cast<int>(parts_.size()) - 1;
    }
  }
  for (size_t i = 0; i < parts_.size(); ++i) {
    parts_[i].first->setChecked(static_cast<int>(i) == now);
  }
}

void Contents::paintEvent(QPaintEvent*) {
  const Theme& t = CurrentTheme();
  QPainter p(this);
  p.fillRect(rect(), t.card);
  p.fillRect(QRect(0, height() - 1, width(), 1), t.line);
}

// ---- Water ----

void Water::paintEvent(QPaintEvent*) {
  const Theme& t = CurrentTheme();
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  QPainterPath round;
  round.addRoundedRect(QRectF(rect()), 8, 8);
  p.setClipPath(round);
  p.fillRect(rect(), t.accent_soft);
  QColor water = t.accent;
  water.setAlphaF(t.dark ? 0.5 : 0.4);
  DrawStreams(&p, QRectF(rect()), water, 9);
}

// ---- Heading ----

QWidget* MakeHeading(const QString& name, const QString& note,
                     QWidget* parent) {
  auto* holder = new QWidget(parent);
  auto* layout = new QVBoxLayout(holder);
  layout->setContentsMargins(2, 20, 2, 2);
  layout->setSpacing(2);
  auto* title = new QLabel(name, holder);
  title->setProperty("role", "heading");
  layout->addWidget(title);
  if (!note.isEmpty()) {
    auto* sub = new QLabel(note, holder);
    sub->setProperty("role", "sub");
    sub->setTextFormat(Qt::RichText);
    sub->setWordWrap(true);
    layout->addWidget(sub);
  }
  return holder;
}

// ---- Confirm ----

bool Confirm(QWidget* parent, const QString& title, const QString& question,
             const QString& note, const QString& act) {
  QMessageBox box(parent);
  box.setWindowTitle(title);
  box.setTextFormat(Qt::RichText);
  box.setText(QStringLiteral("<b>%1</b>").arg(question.toHtmlEscaped()));
  box.setInformativeText(note);
  QPushButton* yes = box.addButton(act, QMessageBox::AcceptRole);
  QPushButton* no =
      box.addButton(QStringLiteral("やめる"), QMessageBox::RejectRole);
  box.setDefaultButton(no);
  box.setEscapeButton(no);
  box.exec();
  return box.clickedButton() == yes;
}

}  // namespace mio
}  // namespace gui
}  // namespace mozc
