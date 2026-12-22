// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

#include "gui/config_dialog/mio_widgets.h"

#include <QAbstractItemView>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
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
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <cstddef>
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
  box->setProperty("step", true);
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
      p.setBrush(isChecked() ? t.nav : t.nav_hover);
      p.drawRoundedRect(box, 5, 5);
    }
    if (isChecked()) {
      p.setPen(Qt::NoPen);
      p.setBrush(t.accent);
      p.drawRoundedRect(QRectF(0, height() / 2.0 - 8, 3, 16), 1.5, 1.5);
    }
    if (ShowFocus(this)) {
      p.setPen(QPen(t.accent, 1.5));
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(box.adjusted(1, 1, -1, -1), 5, 5);
    }
    QFont f = font();
    if (isChecked()) f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.setPen(t.ink);
    p.drawText(rect().adjusted(14, 0, -6, 0), Qt::AlignLeft | Qt::AlignVCenter,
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

void Nav::AddGroup(const QString& name) {
  auto* label = new QLabel(name, this);
  label->setProperty("role", "sub");
  label->setContentsMargins(14, 16, 0, 5);
  auto* column = static_cast<QVBoxLayout*>(layout());
  column->insertWidget(column->count() - 1, label);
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

// ---- DressPage ----

void DressPage(QWidget* page) {
  std::vector<QWidget*> headers;
  for (QFrame* line : page->findChildren<QFrame*>()) {
    if (line->frameShape() != QFrame::HLine) continue;
    line->hide();
    QWidget* header = line->parentWidget();
    for (QLabel* word : header->findChildren<QLabel*>(
             QString(), Qt::FindDirectChildrenOnly)) {
      word->setProperty("role", "heading");
    }
    // The line had pushed everything to the left.
    if (auto* row = qobject_cast<QHBoxLayout*>(header->layout())) {
      row->addStretch(1);
    }
    headers.push_back(header);
  }
  const auto is_header = [&headers](const QWidget* w) {
    return w != nullptr &&
           std::find(headers.begin(), headers.end(), w) != headers.end();
  };
  for (QWidget* header : headers) {
    QWidget* around = header->parentWidget();
    auto* rows = around != nullptr ? qobject_cast<QVBoxLayout*>(around->layout())
                                   : nullptr;
    const int at = rows != nullptr ? rows->indexOf(header) : -1;
    if (header->layout() != nullptr) {
      const int side = at >= 0 ? 2 : 0;
      header->layout()->setContentsMargins(side, 16, side, 6);
    }
    // A heading inside a frame has no frame of its own.
    if (at < 0) continue;
    // Up to the next heading: one frame, or several things that get one.
    std::vector<QLayoutItem*> parts;
    for (int k = at + 1; k < rows->count(); ++k) {
      QLayoutItem* item = rows->itemAt(k);
      if (is_header(item->widget())) break;
      if (item->spacerItem() == nullptr) parts.push_back(item);
    }
    QWidget* group = nullptr;
    if (parts.size() == 1) {
      group = parts[0]->widget();
    } else if (parts.size() > 1) {
      group = new QWidget(around);
      auto* inner = new QVBoxLayout(group);
      inner->setSpacing(8);
      for (QLayoutItem* part : parts) {
        if (QWidget* w = part->widget()) {
          rows->removeWidget(w);
          inner->addWidget(w);
        } else if (QLayout* l = part->layout()) {
          rows->removeItem(l);
          l->setParent(nullptr);
          inner->addLayout(l);
        }
      }
      rows->insertWidget(at + 1, group);
      group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    if (group == nullptr) continue;
    group->setProperty("card", true);
    group->setAttribute(Qt::WA_StyledBackground, true);
    if (group->layout() != nullptr) {
      group->layout()->setContentsMargins(16, 12, 16, 12);
    }
  }
  for (QTabWidget* tabs : page->findChildren<QTabWidget*>()) {
    tabs->setDocumentMode(true);
    tabs->tabBar()->setDrawBase(false);
  }
  for (QPushButton* button : page->findChildren<QPushButton*>()) {
    const bool tiny = button->maximumWidth() < 60 || button->maximumHeight() < 28;
    button->setProperty("kind", tiny ? "tiny" : "small");
    button->setText(button->text().replace(QStringLiteral("..."),
                                           QStringLiteral("…")));
  }
  UseControlStyle(page);
}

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

void ShowWhole(QScrollArea* area) {
  area->setFocusPolicy(Qt::NoFocus);
  area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  const auto fit = [area]() {
    const int height = area->widget()->sizeHint().height();
    if (area->height() != height) area->setFixedHeight(height);
  };
  fit();
  new OnResize(area->widget(), fit);  // The style can change the sizes.
}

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
