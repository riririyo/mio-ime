// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

#include "gui/config_dialog/mio_widgets.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeyEvent>
#include <QLineEdit>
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
#include <QTableWidget>
#include <QTimer>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>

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

// ---- Tween ----

Tween::Tween(QObject* parent, int msec, std::function<void(double)> on_value)
    : QObject(parent), msec_(msec), on_value_(std::move(on_value)) {
  timer_ = new QTimer(this);
  timer_->setTimerType(Qt::PreciseTimer);
  timer_->setInterval(15);
  QObject::connect(timer_, &QTimer::timeout, this, [this]() {
    const double t = std::min(1.0, static_cast<double>(clock_.elapsed()) / msec_);
    const double rest = 1 - t;
    // The last value is reported while running() is still true.
    on_value_(from_ + (to_ - from_) * (1 - rest * rest * rest));
    if (t >= 1) timer_->stop();
  });
}

void Tween::Start(double from, double to) {
  from_ = from;
  to_ = to;
  clock_.start();
  timer_->start();
}

void Tween::Stop() { timer_->stop(); }

bool Tween::running() const { return timer_->isActive(); }

// ---- Switch ----

Switch::Switch(const QString& name, QWidget* parent) : QCheckBox(parent) {
  setAccessibleName(name);
  setCursor(Qt::PointingHandCursor);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  slide_ = new Tween(this, 140, [this](double value) {
    knob_ = value;
    update();
  });
  QObject::connect(this, &QCheckBox::toggled, this, [this](bool on) {
    slide_->Stop();
    const double to = on ? 1.0 : 0.0;
    // Settings that are read in while the window opens do not move.
    if (!isVisible() || !AnimationsWanted()) {
      knob_ = to;
      update();
      return;
    }
    slide_->Start(knob_, to);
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
  // A value that was set with the signals blocked counts too.
  if (!slide_->running()) knob_ = isChecked() ? 1.0 : 0.0;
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
  return QSize(std::clamp(w + 12 + 32, 96, 260), kControlHeight);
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
  box->setProperty("step", true);
  box->setButtonSymbols(QAbstractSpinBox::NoButtons);
  box->setAlignment(Qt::AlignCenter);
  const QFontMetrics metrics(Font(14));
  int widest = metrics.horizontalAdvance(box->specialValueText());
  for (const int value : {box->minimum(), box->maximum()}) {
    widest = std::max(widest, metrics.horizontalAdvance(
                                  box->prefix() + QString::number(value) +
                                  box->suffix()));
  }
  box->setFixedSize(std::max(52, widest + 20), kControlHeight);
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

// ---- Swatch ----

Swatch::Swatch(const QString& name, QWidget* parent) : QPushButton(parent) {
  setAccessibleName(name);
  PressWithEnter(this);
  setCursor(Qt::PointingHandCursor);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void Swatch::SetColor(uint32_t rgb) {
  setProperty("rgb", rgb);
  const QString code =
      QStringLiteral("#%1").arg(rgb, 6, 16, QLatin1Char('0')).toUpper();
  setToolTip(code);
  setAccessibleDescription(code);
  update();
}

uint32_t Swatch::color() const { return property("rgb").toUInt(); }

QSize Swatch::sizeHint() const { return QSize(48, 28); }

void Swatch::paintEvent(QPaintEvent*) {
  const Theme& t = CurrentTheme();
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRectF box = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
  if (!isEnabled()) p.setOpacity(0.35);
  p.setPen(QPen(isEnabled() && underMouse() ? t.accent : t.control, 1));
  p.setBrush(QColor::fromRgb(0xFF000000u | color()));
  p.drawRoundedRect(box, 4, 4);
  if (ShowFocus(this)) {
    p.setPen(QPen(t.accent, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75), 6, 6);
  }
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

namespace {
// "i" in a circle: there is a tip.
class InfoMark : public QWidget {
 public:
  explicit InfoMark(QWidget* parent) : QWidget(parent) { setFixedSize(16, 16); }

 protected:
  void paintEvent(QPaintEvent*) override {
    const Theme& t = CurrentTheme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor color = isEnabled() ? t.control : t.faint;
    p.setPen(QPen(color, 1.2));
    p.drawEllipse(QRectF(1.6, 1.6, 12.8, 12.8));
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QPointF(8, 5.2), 0.95, 0.95);
    p.drawRoundedRect(QRectF(7.3, 7.1, 1.4, 4.4), 0.7, 0.7);
  }
};
}  // namespace

Row::Row(const QString& name, const QString& note, QWidget* control,
         QWidget* parent)
    : QWidget(parent) {
  auto* all = new QVBoxLayout(this);
  all->setContentsMargins(kSide, 8, kSide, 8);
  all->setSpacing(8);
  line_ = new QHBoxLayout();
  line_->setSpacing(8);
  all->addLayout(line_);
  text_ = new QVBoxLayout();
  text_->setSpacing(2);
  title_ = new QLabel(name, this);
  title_->setWordWrap(true);
  text_->addWidget(title_);
  title_->setVisible(!name.isEmpty());
  if (!note.isEmpty()) {
    note_ = new QLabel(note, this);
    note_->setProperty("role", "sub");
    note_->setWordWrap(true);
    text_->addWidget(note_);
  }
  line_->addLayout(text_, 1);
  line_->addSpacing(8);
  setMinimumHeight(48);
  if (control != nullptr) {
    control->setParent(this);
    line_->addWidget(control, 0, Qt::AlignVCenter);
  }
  if (auto* box = dynamic_cast<Switch*>(control)) {
    press_ = box;
    // The switch itself, not its focus ring, ends where the buttons end.
    all->setContentsMargins(kSide, 8, kSide - 3, 8);
  } else if (auto* chevron = dynamic_cast<Chevron*>(control)) {
    press_ = chevron;
  }
  if (press_ != nullptr) setCursor(Qt::PointingHandCursor);
}

Row* Row::Tip(const QString& text) {
  setToolTip(text);
  mark_ = new InfoMark(this);
  PlaceMark();
  // Screen readers, and people who move with the keyboard.
  for (QWidget* w : findChildren<QWidget*>()) {
    if (w->focusPolicy() == Qt::NoFocus) continue;
    w->setAccessibleDescription(text);
    w->installEventFilter(this);
  }
  return this;
}

Row* Row::Example(const QString& text) {
  auto* example = new QLabel(text, this);
  example->setProperty("role", "sub");
  example->setContentsMargins(0, 0, 8, 0);
  return Add(example);
}

void Row::PlaceMark() {
  if (mark_ == nullptr) return;
  const QFontMetrics metrics(title_->font());
  const QRect words = metrics.boundingRect(
      QRect(0, 0, title_->width(), 1000), Qt::TextWordWrap, title_->text());
  mark_->move(title_->x() + std::min(words.width() + 6, title_->width() - 16),
              title_->y() + (title_->height() - mark_->height()) / 2 + 1);
}

bool Row::event(QEvent* event) {
  const bool done = QWidget::event(event);
  if (event->type() == QEvent::LayoutRequest ||
      event->type() == QEvent::Resize || event->type() == QEvent::Show) {
    PlaceMark();
  }
  return done;
}

bool Row::eventFilter(QObject* object, QEvent* event) {
  if (event->type() == QEvent::FocusIn) {
    const auto reason = static_cast<QFocusEvent*>(event)->reason();
    if (reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason) {
      auto* control = static_cast<QWidget*>(object);
      QTimer::singleShot(600, control, [this, control]() {
        if (!control->hasFocus()) return;
        QToolTip::showText(
            title_->mapToGlobal(QPoint(0, title_->height() - 8)), toolTip(),
            this);
      });
    }
  }
  return QWidget::eventFilter(object, event);
}

Row* Row::Indent() {
  const int right = layout()->contentsMargins().right();
  layout()->setContentsMargins(kSide + 20, 6, right, 6);
  setMinimumHeight(44);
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
  QPainter p(this);
  if (line_above_) p.fillRect(0, 0, width(), 1, CurrentTheme().line);
  if (!hover_ || press_ == nullptr || !press_->isEnabled()) return;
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
  row->SetLine(rows_->count() > 0 || chevron_ != nullptr);
  rows_->addWidget(row);
  if (chevron_ != nullptr) row->Indent();
  return row;
}

Card* Card::AddMore(const QString& name, const QString& note) {
  auto* both = new QWidget(this);
  auto* column = new QVBoxLayout(both);
  column->setContentsMargins(0, 0, 0, 0);
  column->setSpacing(0);
  auto* chevron = new Chevron(name, both);
  auto* row = new Row(name, note, chevron, both);
  row->SetLine(rows_->count() > 0);
  column->addWidget(row);
  auto* inner = new Card(both, false);
  inner->chevron_ = chevron;
  inner->setVisible(false);
  column->addWidget(inner);
  rows_->addWidget(both);
  QObject::connect(chevron, &QAbstractButton::toggled, inner,
                   &QWidget::setVisible);
  return inner;
}

void Card::SetOpen(bool open) {
  if (chevron_ != nullptr) chevron_->setChecked(open);
}

// ---- Nav ----

class Nav::Item : public QAbstractButton {
 public:
  Item(const QString& name, QWidget* parent) : QAbstractButton(parent) {
    setText(name);
    setAccessibleName(name);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(34);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }
  QSize sizeHint() const override {
    return QSize(QFontMetrics(font()).horizontalAdvance(text()) + 28, 34);
  }

 protected:
  void keyPressEvent(QKeyEvent* event) override {
    // Up and Down are for the list (Nav::keyPressEvent).
    if (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down) {
      event->ignore();
      return;
    }
    QAbstractButton::keyPressEvent(event);
  }
  void paintEvent(QPaintEvent*) override {
    const Theme& t = CurrentTheme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = QRectF(rect()).adjusted(0, 1, 0, -1);
    if (isChecked() || underMouse()) {
      p.setPen(Qt::NoPen);
      p.setBrush(isChecked() ? t.accent_soft : t.nav_hover);
      p.drawRoundedRect(box, 5, 5);
    }
    if (ShowFocus(this)) {
      p.setPen(QPen(t.accent, 1.5));
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(box.adjusted(1, 1, -1, -1), 5, 5);
    }
    p.setPen(isChecked() ? t.accent : t.ink);
    p.drawText(rect().adjusted(12, 0, -6, 0), Qt::AlignLeft | Qt::AlignVCenter,
               text());
  }
};

Nav::Nav(QWidget* parent) : QWidget(parent) {
  auto* column = new QVBoxLayout(this);
  column->setContentsMargins(0, 0, 0, 0);
  column->setSpacing(1);
  column->addStretch(1);
}

void Nav::Add(const QString& name) {
  auto* item = new Item(name, this);
  const int page = static_cast<int>(items_.size());
  items_.push_back(item);
  auto* column = static_cast<QVBoxLayout*>(layout());
  column->insertWidget(column->count() - 1, item);
  QObject::connect(item, &QAbstractButton::clicked, this,
                   [this, page]() { Select(page); });
}

void Nav::AddGap() {
  auto* column = static_cast<QVBoxLayout*>(layout());
  column->insertSpacing(column->count() - 1, 12);
}

void Nav::Select(int page) {
  if (page < 0 || page >= static_cast<int>(items_.size())) return;
  for (size_t i = 0; i < items_.size(); ++i) {
    items_[i]->setChecked(static_cast<int>(i) == page);
    // Tab stops at the chosen page only, as in a list.
    items_[i]->setFocusPolicy(static_cast<int>(i) == page ? Qt::StrongFocus
                                                          : Qt::ClickFocus);
  }
  for (QWidget* w = parentWidget(); w != nullptr; w = w->parentWidget()) {
    if (auto* area = qobject_cast<QScrollArea*>(w)) {
      area->ensureWidgetVisible(items_[page], 0, 8);
      break;
    }
  }
  if (page == page_) return;
  page_ = page;
  if (on_select) on_select(page);
}

void Nav::FocusPage() {
  if (page_ >= 0) items_[page_]->setFocus();
}

void Nav::keyPressEvent(QKeyEvent* event) {
  const int step = event->key() == Qt::Key_Down  ? 1
                   : event->key() == Qt::Key_Up ? -1
                                                : 0;
  const int to = page_ + step;
  if (step == 0 || to < 0 || to >= static_cast<int>(items_.size())) {
    QWidget::keyPressEvent(event);
    return;
  }
  Select(to);
  items_[to]->setFocus(Qt::TabFocusReason);
}

// ---- Scrolling ----

void SteadyScrollBar(QScrollArea* area) {
  QScrollBar* bar = area->verticalScrollBar();
  area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
  // Tab goes to the controls inside, not to the area around them.
  area->setFocusPolicy(Qt::NoFocus);
  const auto mark = [bar]() {
    const bool idle = bar->maximum() <= 0;
    if (bar->property("idle").toBool() == idle) return;
    bar->setProperty("idle", idle);
    bar->style()->unpolish(bar);
    bar->style()->polish(bar);
  };
  QObject::connect(bar, &QScrollBar::rangeChanged, bar,
                   [mark](int, int) { mark(); });
  mark();
}

namespace {
// Repeats |change| when the widget it watches gets another size.
class OnResize : public QObject {
 public:
  OnResize(QWidget* w, std::function<void()> change)
      : QObject(w), change_(std::move(change)) {
    w->installEventFilter(this);
  }

 protected:
  bool eventFilter(QObject* o, QEvent* event) override {
    if (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
        event->type() == QEvent::LayoutRequest) {
      QTimer::singleShot(0, this, change_);
    }
    return QObject::eventFilter(o, event);
  }

 private:
  std::function<void()> change_;
};
}  // namespace

void KeepInSight(QWidget* w, QScrollArea* area) {
  QWidget* around = w->parentWidget();
  const auto place = [w, around, area]() {
    if (!w->isVisible() || around->layout() == nullptr) return;
    const int home = around->layout()->contentsMargins().top();
    const int top =
        around->mapFrom(area->viewport(), QPoint(0, 0)).y();
    const int last = around->height() - w->height() - home;
    w->move(w->x(), std::clamp(top, home, std::max(home, last)));
    w->raise();
  };
  QObject::connect(area->verticalScrollBar(), &QScrollBar::valueChanged, w,
                   [place](int) { place(); });
  new OnResize(around, place);
}

// ---- Heading ----

QWidget* MakeInfoMark(const QString& text, QWidget* parent) {
  auto* mark = new InfoMark(parent);
  mark->setToolTip(text);
  mark->setAccessibleName(text);
  return mark;
}

QLabel* MakeHeading(const QString& name, QWidget* parent, const QString& tip) {
  auto* title = new QLabel(name, parent);
  title->setProperty("role", "heading");
  title->setContentsMargins(2, 20, 2, 4);
  if (tip.isEmpty()) return title;
  title->setToolTip(tip);
  title->setAccessibleDescription(tip);
  auto* mark = new InfoMark(title);
  new OnResize(title, [title, mark]() {
    const QRect inside = title->contentsRect();
    mark->move(inside.x() + title->fontMetrics().horizontalAdvance(
                                title->text()) + 8,
               inside.y() + (inside.height() - mark->height()) / 2 + 1);
  });
  return title;
}

// ---- Messages ----

void DressMessage(QMessageBox* box) {
  box->setTextFormat(Qt::RichText);
  // Qt leaves the room of an icon at the left.
  box->layout()->setContentsMargins(0, 18, 20, 16);
  FollowTheme(box, [box]() { box->setStyleSheet(WindowStyle()); });
  for (QAbstractButton* button : box->buttons()) {
    auto* push = static_cast<QPushButton*>(button);
    push->setIcon(QIcon());
    SetKind(push, Kind::kPlain);
  }
}

bool Confirm(QWidget* parent, const QString& title, const QString& question,
             const QString& note, const QString& act) {
  QMessageBox box(parent);
  box.setWindowTitle(title);
  box.setText(QStringLiteral("<b>%1</b>").arg(question.toHtmlEscaped()));
  box.setInformativeText(note);
  QPushButton* yes = box.addButton(act, QMessageBox::AcceptRole);
  QPushButton* no =
      box.addButton(QStringLiteral("やめる"), QMessageBox::RejectRole);
  box.setDefaultButton(no);
  box.setEscapeButton(no);
  DressMessage(&box);
  box.exec();
  return box.clickedButton() == yes;
}

void Say(QWidget* parent, const QString& title, const QString& text) {
  QMessageBox box(parent);
  box.setWindowTitle(title);
  box.setText(text.toHtmlEscaped().replace(QLatin1Char('\n'),
                                           QStringLiteral("<br>")));
  box.setDefaultButton(
      box.addButton(QStringLiteral("閉じる"), QMessageBox::RejectRole));
  DressMessage(&box);
  box.exec();
}

QString Ask(QWidget* parent, const QString& title, const QString& label,
            const QString& text, const QString& act) {
  QDialog window(parent, Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                             Qt::WindowCloseButtonHint);
  window.setWindowTitle(title);
  auto* column = new QVBoxLayout(&window);
  column->setContentsMargins(20, 16, 20, 16);
  column->setSpacing(6);
  auto* name = new QLabel(label, &window);
  auto* line = new QLineEdit(text, &window);
  name->setBuddy(line);
  line->setMinimumWidth(320);
  line->selectAll();
  auto* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &window);
  column->addWidget(name);
  column->addWidget(line);
  column->addSpacing(12);
  column->addWidget(buttons);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &window,
                   &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &window,
                   &QDialog::reject);
  QPushButton* ok = buttons->button(QDialogButtonBox::Ok);
  const auto check = [ok, line]() {
    ok->setEnabled(!line->text().trimmed().isEmpty());
  };
  QObject::connect(line, &QLineEdit::textChanged, &window, check);
  DressWindow(&window, act);
  check();
  return window.exec() == QDialog::Accepted ? line->text() : QString();
}

void DressWindow(QWidget* window, const QString& act) {
  for (QPushButton* button : window->findChildren<QPushButton*>()) {
    if (!button->property("kind").isValid()) SetKind(button, Kind::kPlain);
    button->setIcon(QIcon());
  }
  for (QDialogButtonBox* box : window->findChildren<QDialogButtonBox*>()) {
    if (QPushButton* ok = box->button(QDialogButtonBox::Ok)) {
      if (!act.isEmpty()) ok->setText(act);
      SetKind(ok, Kind::kPrimary);
      ok->setMinimumWidth(96);
      ok->setDefault(true);
    }
    if (QPushButton* cancel = box->button(QDialogButtonBox::Cancel)) {
      cancel->setText(QStringLiteral("キャンセル"));
    }
    if (QPushButton* close = box->button(QDialogButtonBox::Close)) {
      close->setText(QStringLiteral("閉じる"));
    }
  }
  for (QTableWidget* table : window->findChildren<QTableWidget*>()) {
    table->setShowGrid(false);
    table->setAlternatingRowColors(false);
    table->setProperty("sheet", true);
    // Tab goes on to the next control; the arrows move in the table.
    table->setTabKeyNavigation(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(34);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft |
                                                   Qt::AlignVCenter);
    table->horizontalHeader()->setHighlightSections(false);
  }
  // Last: the kinds of the buttons are read when the style is set.
  FollowTheme(window, [window]() { window->setStyleSheet(WindowStyle()); });
  UseControlStyle(window);
}

}  // namespace mio
}  // namespace gui
}  // namespace mozc
