// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

#include "gui/config_dialog/mio_style.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QProxyStyle>
#include <QPushButton>
#include <QRadioButton>
#include <QStyle>
#include <QStyleOption>
#include <QTableWidget>
#include <QVariant>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <string>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif  // NOMINMAX
#include <windows.h>
#endif  // _WIN32

namespace mozc {
namespace gui {
namespace mio {
namespace {

constexpr double kPi = 3.14159265358979323846;

Theme MakeTheme(bool dark) {
  Theme t;
  t.dark = dark;
  if (dark) {
    t.paper = QColor(0x1A, 0x1D, 0x22);
    t.card = QColor(0x24, 0x28, 0x2F);
    t.line = QColor(0x3A, 0x40, 0x4B);
    t.ink = QColor(0xF0, 0xF2, 0xF5);
    t.sub = QColor(0xAC, 0xB4, 0xC0);
    t.faint = QColor(0x70, 0x78, 0x85);
    t.control = QColor(0x9A, 0xA3, 0xB1);
    t.hover = QColor(0x2C, 0x31, 0x3A);
    t.nav = QColor(0x2B, 0x30, 0x39);
    t.nav_hover = QColor(0x24, 0x28, 0x30);
    t.accent = QColor(0x9A, 0xB0, 0xFF);
    t.accent_fill = QColor(0x3F, 0x66, 0xE8);
    t.accent_soft = QColor(0x29, 0x34, 0x55);
    t.danger = QColor(0xFF, 0xA3, 0x99);
    t.danger_soft = QColor(0x46, 0x2B, 0x2B);
  } else {
    // A cool gray, as of water; the blue is the only strong color.
    t.paper = QColor(0xF3, 0xF5, 0xF8);
    t.card = QColor(0xFF, 0xFF, 0xFF);
    t.line = QColor(0xD9, 0xDF, 0xE7);
    t.ink = QColor(0x1A, 0x1F, 0x27);
    t.sub = QColor(0x57, 0x61, 0x70);
    t.faint = QColor(0x9A, 0xA3, 0xB0);
    t.control = QColor(0x76, 0x80, 0x90);
    t.hover = QColor(0xF3, 0xF5, 0xF9);
    t.nav = QColor(0xE2, 0xE7, 0xEF);
    t.nav_hover = QColor(0xEA, 0xEE, 0xF4);
    t.accent = QColor(0x2F, 0x5B, 0xEA);
    t.accent_fill = QColor(0x2F, 0x5B, 0xEA);
    t.accent_soft = QColor(0xE6, 0xEC, 0xFD);
    t.danger = QColor(0xB3, 0x26, 0x1E);
    t.danger_soft = QColor(0xFB, 0xE9, 0xE7);
  }
  return t;
}

QString Name(const QColor& c) { return c.name(QColor::HexRgb); }

}  // namespace

const Theme& CurrentTheme() {
  static const Theme light = MakeTheme(false);
  static const Theme dark = MakeTheme(true);
  return QApplication::palette().color(QPalette::Window).lightness() < 128
             ? dark
             : light;
}

QFont Font(int px, int weight) {
  QFont f;
  f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Yu Gothic UI"),
                 QStringLiteral("Meiryo UI"), QStringLiteral("Noto Sans JP"),
                 QStringLiteral("Noto Sans CJK JP")});
  f.setPixelSize(px);
  f.setWeight(static_cast<QFont::Weight>(weight));
  return f;
}

QString WindowStyle() {
  const Theme& t = CurrentTheme();
  QString s = QStringLiteral(
      "QDialog, QMainWindow, QScrollArea, #page { background:@paper; "
      "border:0; }"
      "QDialogButtonBox { button-layout:3; }"
      "QMenu { background:@card; border:1px solid @line; padding:4px; }"
      "QMenu::item { padding:6px 20px 6px 12px; border-radius:4px; }"
      "QMenu::item:selected { background:@soft; }"
      "QMenu::item:disabled { color:@faint; }"
      "QMenu::separator { height:1px; background:@line; margin:4px 8px; }"
      "QPushButton::menu-indicator { subcontrol-position:right center; "
      "right:10px; }"
      "QSplitter::handle { background:transparent; }"
      "QWidget { color:@ink; font-family:'Segoe UI','Yu Gothic UI','Meiryo UI',"
      "'Noto Sans JP','Noto Sans CJK JP'; font-size:14px; }"
      "QLabel { background:transparent; }"
      "QLabel[role=\"title\"] { font-size:20px; font-weight:600; }"
      "QLabel[role=\"heading\"] { font-weight:600; }"
      "QLabel[role=\"sub\"] { color:@sub; font-size:12px; }"
      "QLabel:disabled, QLabel[role=\"sub\"]:disabled { color:@faint; }"
      "QFrame#hair { background:@line; border:0; }"
      "*[card=\"true\"], QFrame#card { background:@card; border:1px solid @line; "
      "border-radius:8px; }"
      "QPushButton { background:@card; color:@ink; border:1px solid @line; "
      "border-radius:6px; padding:0 16px; min-height:32px; outline:0; }"
      "QPushButton:hover { border-color:@accent; }"
      "QPushButton:pressed { background:@soft; }"
      "QPushButton:disabled { color:@sub; background:transparent; }"
      "QPushButton[kind=\"primary\"] { background:@fill; color:white; "
      "border:1px solid @fill; font-weight:600; }"
      "QPushButton[kind=\"primary\"]:hover { background:@fillhover; }"
      "QPushButton[kind=\"primary\"]:disabled { background:@line; "
      "border-color:@line; color:@sub; }"
      // Only words, flush with the text above them.
      "QPushButton[kind=\"quiet\"], QPushButton[kind=\"danger\"] { "
      "background:transparent; border:0; padding:0; min-height:32px; "
      "text-align:left; color:@sub; }"
      "QPushButton[kind=\"quiet\"]:hover { color:@ink; "
      "text-decoration:underline; }"
      "QPushButton[kind=\"danger\"] { color:@danger; }"
      "QPushButton[kind=\"danger\"]:hover { text-decoration:underline; }"
      "QPushButton[kind=\"danger\"]:disabled { color:@faint; "
      "text-decoration:none; }"
      // A word that can stand in the picture of 月末まとめ (state "in").
      "QPushButton[kind=\"pill\"] { border-radius:14px; min-height:26px; "
      "padding:0 11px; background:@card; color:@ink; "
      "border:1px solid @line; font-size:13px; }"
      "QPushButton[kind=\"pill\"][state=\"in\"] { background:@soft; "
      "border-color:@accent; color:@accent; }"
      "QPushButton[kind=\"pill\"]:hover { border-color:@accent; }"
      // The buttons of the older pages, some of them narrow.
      // Pages inside a page.
      "QScrollArea > QWidget > QWidget, QStackedWidget, "
      "QStackedWidget > QWidget { background:transparent; }"
      "QTabBar { background:transparent; }"
      "QTabBar::tab { background:transparent; color:@sub; border:0; "
      "border-bottom:2px solid transparent; padding:6px 2px; "
      "margin-right:20px; }"
      "QTabBar::tab:hover { color:@ink; }"
      "QTabBar::tab:selected { color:@ink; "
      "border-bottom-color:@accent; }"
      // Rings only for people who move with the keyboard (see ThemeWatch).
      "*[keys=\"true\"] QPushButton:focus { border:2px solid @accent; "
      "padding:0 15px; min-height:30px; }"
      "*[keys=\"true\"] QPushButton[kind=\"primary\"]:focus { "
      "border:2px solid @ink; }"
      "*[keys=\"true\"] QPushButton[kind=\"quiet\"]:focus, "
      "*[keys=\"true\"] QPushButton[kind=\"danger\"]:focus { border:0; "
      "padding:0; min-height:32px; text-decoration:underline; }"
      "*[keys=\"true\"] QPushButton[kind=\"pill\"]:focus { "
      "border:2px solid @accent; padding:0 10px; min-height:24px; }"
      "QPushButton[kind=\"step\"] { padding:0; min-height:30px; "
      "font-size:16px; color:@sub; }"
      "QPushButton[kind=\"step\"]:disabled { color:@faint; }"
      "QSpinBox[step=\"true\"] { background:@card; border:1px solid @line; "
      "border-radius:6px; padding:0; selection-background-color:@fill; "
      "selection-color:white; }"
      "QSpinBox[step=\"true\"]:focus { border-color:@accent; }"
      "*[card=\"true\"] QScrollArea { background:transparent; }"
      "QSpinBox { selection-background-color:@fill; selection-color:white; }"
      "QSpinBox:disabled, QLineEdit:disabled { color:@faint; }"
      "QComboBox QAbstractItemView { background:@card; color:@ink; "
      "border:1px solid @line; outline:0; padding:4px; "
      "selection-background-color:@soft; selection-color:@ink; }"
      "QComboBox QAbstractItemView::item { min-height:30px; "
      "padding:0 8px; }"
      "QTableWidget { background:transparent; border:0; outline:0; "
      "gridline-color:@line; "
      "selection-background-color:@soft; selection-color:@ink; }"
      "QTableWidget::item { padding:0 8px; border:0; }"
      "QTableWidget::item:selected { background:@soft; color:@ink; }"
      // A table to write in shows its cell only while it is being used.
      "QTableWidget[form=\"true\"]::item { "
      "border-bottom:1px solid @line; }"
      "QTableWidget[form=\"true\"]::item:selected { background:transparent; }"
      "QTableWidget[form=\"true\"]::item:focus { background:@soft; }"
      "QTableWidget QLineEdit { border:2px solid @accent; border-radius:0; "
      "padding:0 1px; min-height:0; }"
      // The tables of a window of their own, on a white ground.
      "QTableWidget[sheet=\"true\"] { background:@card; "
      "border:1px solid @line; border-radius:8px; }"
      "QTableWidget[sheet=\"true\"]::item { "
      "border-bottom:1px solid @line; }"
      "QHeaderView { background:transparent; }"
      "QHeaderView::section { background:@card; color:@sub; "
      "font-size:12px; border:0; border-bottom:1px solid @line; "
      "padding:6px 11px; }"
      "QTableCornerButton::section { background:@card; border:0; }"
      "QLineEdit { background:@card; border:1px solid @line; "
      "border-radius:6px; padding:0 10px; min-height:32px; "
      "selection-background-color:@fill; selection-color:white; }"
      "QLineEdit:focus { border-color:@accent; }"
      "QPlainTextEdit, QTextBrowser { background:@card; color:@ink; "
      "border:1px solid @line; border-radius:6px; padding:8px 6px; }"
      "QPlainTextEdit:focus, QTextBrowser:focus { border-color:@accent; }"
      "QListWidget { background:@card; border:1px solid @line; "
      "border-radius:8px; outline:0; }"
      "QListWidget::item { padding:7px 10px; border:0; }"
      "QListWidget::item:selected { background:@soft; color:@accent; }"
      "QListWidget::item:hover:!selected { background:@hover; }"
      "QMessageBox QLabel#qt_msgbox_label, "
      "QMessageBox QLabel#qt_msgbox_informativelabel { min-width:320px; }"
      "QScrollBar:vertical { background:transparent; width:12px; margin:2px; }"
      "QScrollBar::handle:vertical { background:@thumb; border-radius:4px; "
      "min-height:32px; }"
      "QScrollBar::handle:vertical:hover { background:@sub; }"
      "QScrollBar[idle=\"true\"]::handle:vertical { "
      "background:transparent; }"
      "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { "
      "height:0; }"
      "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { "
      "background:transparent; }"
      "QToolTip { color:@ink; background:@card; border:1px solid @line; }");
  const auto put = [&s](const char* key, const QColor& c) {
    s.replace(QLatin1String(key), Name(c));
  };
  // Longer names first ("@accent" before anything that starts with it).
  put("@fillhover", t.accent_fill.darker(115));
  put("@fill", t.accent_fill);
  put("@accent", t.accent);
  put("@soft", t.accent_soft);
  put("@dsoft", t.danger_soft);
  put("@danger", t.danger);
  put("@paper", t.paper);
  put("@card", t.card);
  put("@line", t.line);
  put("@ink", t.ink);
  put("@sub", t.sub);
  put("@hover", t.dark ? t.hover : QColor(0xE7, 0xEB, 0xF1));
  put("@faint", t.faint);
  put("@thumb", t.dark ? QColor(0x55, 0x5D, 0x6A) : QColor(0xC2, 0xC9, 0xD4));
  return s;
}

namespace {
// Qt sends ApplicationPaletteChange to every widget when the theme of Windows
// changes. Also marks the window (property "keys") once the focus was moved
// with the keyboard; the style sheet draws focus rings only then.
class ThemeWatch : public QObject {
 public:
  ThemeWatch(QWidget* window, std::function<void()> restyle)
      : QObject(window),
        dark_(CurrentTheme().dark),
        restyle_(std::move(restyle)) {
    window->installEventFilter(this);
    QObject::connect(qApp, &QApplication::focusChanged, this,
                     [this, window](QWidget*, QWidget* now) {
                       if (now == nullptr || !window->isAncestorOf(now)) return;
                       const bool keys = now->window()->testAttribute(
                           Qt::WA_KeyboardFocusChange);
                       if (window->property("keys").toBool() == keys) return;
                       window->setProperty("keys", keys);
                       // The rules for "keys" are read again.
                       window->setStyleSheet(window->styleSheet());
                     });
  }

 protected:
  bool eventFilter(QObject* object, QEvent* event) override {
    if (event->type() == QEvent::ApplicationPaletteChange &&
        CurrentTheme().dark != dark_) {
      dark_ = CurrentTheme().dark;
      restyle_();
      for (QLabel* label : object->findChildren<QLabel*>()) {
        const QString html = label->property("html").toString();
        if (!html.isEmpty()) SetColorText(label, html);
      }
    }
    return QObject::eventFilter(object, event);
  }

 private:
  bool dark_;
  std::function<void()> restyle_;
};

// Fusion, with the outlines, corners and blue of mio.
class ControlStyle : public QProxyStyle {
 public:
  ControlStyle() : QProxyStyle(QStringLiteral("fusion")) {}

  int pixelMetric(PixelMetric metric, const QStyleOption* option,
                  const QWidget* widget) const override {
    switch (metric) {
      case PM_IndicatorWidth:
      case PM_IndicatorHeight:
      case PM_ExclusiveIndicatorWidth:
      case PM_ExclusiveIndicatorHeight:
        return 18;
      case PM_CheckBoxLabelSpacing:
      case PM_RadioButtonLabelSpacing:
        return 8;
      default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
  }

  void drawPrimitive(PrimitiveElement element, const QStyleOption* option,
                     QPainter* p, const QWidget* widget) const override {
    const Theme& t = CurrentTheme();
    const bool enabled = option->state & State_Enabled;
    const bool on = option->state & State_On;
    const bool over = enabled && (option->state & State_MouseOver);
    if (element == PE_IndicatorCheckBox ||
        element == PE_IndicatorItemViewItemCheck ||
        element == PE_IndicatorRadioButton) {
      const bool round = element == PE_IndicatorRadioButton;
      const QRectF box = QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5);
      const double r = round ? box.height() / 2 : 4;
      p->save();
      p->setRenderHint(QPainter::Antialiasing, true);
      const QColor fill = !enabled ? t.line : t.accent_fill;
      p->setPen(QPen(on ? fill : !enabled ? t.line : over ? t.accent
                                                          : t.control,
                     1));
      p->setBrush(on ? fill : t.card);
      p->drawRoundedRect(box, r, r);
      if (on) {
        const QColor mark = enabled ? QColor(Qt::white) : t.faint;
        if (round) {
          p->setPen(Qt::NoPen);
          p->setBrush(mark);
          p->drawEllipse(box.center(), 3.5, 3.5);
        } else {
          p->setPen(QPen(mark, 1.8, Qt::SolidLine, Qt::RoundCap,
                         Qt::RoundJoin));
          p->setBrush(Qt::NoBrush);
          QPainterPath tick;
          tick.moveTo(box.center() + QPointF(-4, 0.2));
          tick.lineTo(box.center() + QPointF(-1.2, 3));
          tick.lineTo(box.center() + QPointF(4.2, -3));
          p->drawPath(tick);
        }
      }
      p->restore();
      return;
    }
    QProxyStyle::drawPrimitive(element, option, p, widget);
  }

  QRect subControlRect(ComplexControl control, const QStyleOptionComplex* option,
                       SubControl part, const QWidget* widget) const override {
    QRect r = QProxyStyle::subControlRect(control, option, part, widget);
    if (control == CC_ComboBox && part == SC_ComboBoxEditField) {
      r = option->rect.adjusted(9, 1, -28, -1);
    } else if (control == CC_SpinBox) {
      const QRect all = option->rect;
      const int half = all.height() / 2;
      if (part == SC_SpinBoxUp) {
        r = QRect(all.right() - 24, all.top() + 1, 24, half - 1);
      } else if (part == SC_SpinBoxDown) {
        r = QRect(all.right() - 24, all.top() + half, 24, half - 1);
      } else if (part == SC_SpinBoxEditField) {
        r = all.adjusted(9, 2, -26, -2);
      }
    }
    return r;
  }

  QSize sizeFromContents(ContentsType type, const QStyleOption* option,
                         const QSize& contents,
                         const QWidget* widget) const override {
    QSize size = QProxyStyle::sizeFromContents(type, option, contents, widget);
    if (type == CT_ComboBox || type == CT_SpinBox) {
      size += QSize(14, 0);
      size.setHeight(std::max(size.height(), 30));
    }
    return size;
  }

  void drawComplexControl(ComplexControl control,
                          const QStyleOptionComplex* option, QPainter* p,
                          const QWidget* widget) const override {
    const auto* spin = qstyleoption_cast<const QStyleOptionSpinBox*>(option);
    if (control == CC_SpinBox && spin != nullptr) {
      const Theme& t = CurrentTheme();
      const bool enabled = option->state & State_Enabled;
      p->save();
      p->setRenderHint(QPainter::Antialiasing, true);
      p->setPen(QPen(enabled && (option->state & (State_MouseOver | State_HasFocus))
                         ? t.accent
                         : t.line,
                     1));
      p->setBrush(t.card);
      p->drawRoundedRect(QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5),
                         6, 6);
      p->restore();
      if (spin->buttonSymbols == QAbstractSpinBox::NoButtons) return;
      for (const bool up : {true, false}) {
        const QRectF r = subControlRect(
            CC_SpinBox, option, up ? SC_SpinBoxUp : SC_SpinBoxDown, widget);
        const bool can =
            enabled && (spin->stepEnabled & (up ? QAbstractSpinBox::StepUpEnabled
                                                : QAbstractSpinBox::StepDownEnabled));
        Arrow(p, r.center() + QPointF(-1, up ? 1.5 : -1.5), 3.5, up,
              can ? t.sub : t.faint);
      }
      return;
    }
    const auto* combo = qstyleoption_cast<const QStyleOptionComboBox*>(option);
    if (control != CC_ComboBox || combo == nullptr || combo->editable) {
      QProxyStyle::drawComplexControl(control, option, p, widget);
      return;
    }
    const Theme& t = CurrentTheme();
    const bool enabled = option->state & State_Enabled;
    const bool ring = enabled && (option->state & (State_MouseOver | State_HasFocus));
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(ring ? t.accent : t.line, 1));
    p->setBrush(t.card);
    p->drawRoundedRect(QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5), 6,
                       6);
    p->restore();
    Arrow(p, QPointF(option->rect.right() - 15.5, option->rect.center().y() + 1),
          4.5, false, enabled ? t.sub : t.faint);
  }

 private:
  static void Arrow(QPainter* p, const QPointF& center, double half, bool up,
                    const QColor& color) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    const double d = (up ? -1 : 1) * half / 2;
    QPainterPath path;
    path.moveTo(center + QPointF(-half, -d));
    path.lineTo(center + QPointF(0, d));
    path.lineTo(center + QPointF(half, -d));
    p->drawPath(path);
    p->restore();
  }
};

class EnterFilter : public QObject {
 protected:
  bool eventFilter(QObject* object, QEvent* event) override {
    if (event->type() == QEvent::KeyPress) {
      const auto* key = static_cast<QKeyEvent*>(event);
      if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
        // A held key presses once.
        if (!key->isAutoRepeat()) static_cast<QPushButton*>(object)->click();
        return true;
      }
    }
    return QObject::eventFilter(object, event);
  }
};
}  // namespace

void UseControlStyle(QWidget* parent) {
  static auto* style = new ControlStyle;
  for (QWidget* w : parent->findChildren<QWidget*>()) {
    auto* combo = qobject_cast<QComboBox*>(w);
    const bool check = qobject_cast<QCheckBox*>(w) != nullptr;
    const bool radio = qobject_cast<QRadioButton*>(w) != nullptr;
    const bool spin = qobject_cast<QAbstractSpinBox*>(w) != nullptr;
    // For the check boxes in its cells.
    const bool table = qobject_cast<QTableWidget*>(w) != nullptr;
    if (combo == nullptr && !check && !radio && !spin && !table) continue;
    w->setStyle(style);
    if (combo != nullptr || spin) w->setMinimumHeight(30);
    if (spin) {
      w->setMinimumWidth(std::max(w->minimumWidth(), 72));
      w->setMaximumWidth(std::max(w->maximumWidth(), w->minimumWidth()));
      // The field is drawn by the style; the text in it has no ground.
      if (auto* text = w->findChild<QLineEdit*>()) {
        text->setStyleSheet(QStringLiteral(
            "background:transparent; border:0; padding:0; min-height:0;"));
      }
    }
  }
}

void SetColorText(QLabel* label, const QString& html) {
  const Theme& t = CurrentTheme();
  label->setProperty("html", html);
  QString text = html;
  text.replace(QStringLiteral("@sub"), t.sub.name());
  text.replace(QStringLiteral("@danger"), t.danger.name());
  label->setText(text);
}

void PressWithEnter(QPushButton* button) {
  static auto* filter = new EnterFilter;
  button->setAutoDefault(false);
  button->installEventFilter(filter);
}

void FollowTheme(QWidget* window, std::function<void()> restyle) {
  restyle();
  new ThemeWatch(window, std::move(restyle));
}

void SetKind(QPushButton* button, Kind kind) {
  const char* name = "";
  switch (kind) {
    case Kind::kPrimary:
      name = "primary";
      break;
    case Kind::kQuiet:
      name = "quiet";
      break;
    case Kind::kDanger:
      name = "danger";
      break;
    case Kind::kPlain:
      break;
  }
  button->setProperty("kind", QString::fromLatin1(name));
  PressWithEnter(button);
  button->setCursor(Qt::PointingHandCursor);
}

void DrawStreams(QPainter* painter, const QRectF& rect, const QColor& color,
                 int lines, double phase, double width) {
  if (lines <= 0 || rect.isEmpty()) return;
  painter->save();
  painter->setClipRect(rect, Qt::IntersectClip);
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setBrush(Qt::NoBrush);
  const double w = rect.width();
  const double h = rect.height();
  const double turn = 2 * kPi * phase;
  constexpr int kSteps = 72;
  for (int i = 0; i < lines; ++i) {
    const double u = lines == 1 ? 0.5 : static_cast<double>(i) / (lines - 1);
    QPainterPath path;
    for (int k = 0; k <= kSteps; ++k) {
      const double x = static_cast<double>(k) / kSteps;
      // The lines share one course; the channel narrows and widens, and each
      // line trails the one above it a little.
      const double course = 0.16 * std::sin(2 * kPi * x * 0.9 + 0.6 + turn) +
                            0.07 * std::sin(2 * kPi * x * 2.1 + 1.9 + turn);
      const double spread =
          0.62 + 0.26 * std::sin(2 * kPi * x * 0.7 + 2.4 + turn);
      const double y = 0.5 + course + (u - 0.5) * spread +
                       0.018 * std::sin(2 * kPi * (x * 1.6 + u * 0.8) + turn);
      const QPointF p(rect.left() + x * w, rect.top() + y * h);
      if (k == 0) {
        path.moveTo(p);
      } else {
        path.lineTo(p);
      }
    }
    QColor c = color;
    // Stronger in the middle of the channel.
    c.setAlphaF(color.alphaF() * (0.35 + 0.65 * std::sin(kPi * u)));
    painter->setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->drawPath(path);
  }
  painter->restore();
}

void DrawMark(QPainter* painter, const QRectF& rect) {
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setPen(Qt::NoPen);
  const double u = rect.width() / 64.0;
  const auto r = [&](double x, double y, double w, double h) {
    return QRectF(rect.left() + x * u, rect.top() + y * u, w * u, h * u);
  };
  painter->setBrush(QColor(0x2F, 0x5B, 0xEA));
  painter->drawRoundedRect(r(2, 2, 60, 60), 14 * u, 14 * u);
  painter->setBrush(Qt::white);
  painter->drawRoundedRect(r(16, 16, 6, 32), 3 * u, 3 * u);
  painter->setBrush(QColor(255, 255, 255, 115));
  painter->drawRoundedRect(r(27, 27, 22, 10), 5 * u, 5 * u);
  painter->restore();
}

void DrawKey(QPainter* painter, const QRectF& rect, const QString& text,
             double pressed, const QString& note) {
  const Theme& t = CurrentTheme();
  const auto mix = [pressed](const QColor& up, const QColor& down) {
    const auto one = [pressed](double a, double b) {
      return a + (b - a) * pressed;
    };
    return QColor::fromRgbF(one(up.redF(), down.redF()),
                            one(up.greenF(), down.greenF()),
                            one(up.blueF(), down.blueF()));
  };
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setPen(Qt::NoPen);
  // The side of the key, darker than both the key and the ground.
  painter->setBrush(t.dark ? QColor(0x12, 0x15, 0x1A) : QColor(0xB4, 0xC1, 0xE8));
  painter->drawRoundedRect(rect.translated(0, 2), 6, 6);
  const QRectF face = rect.translated(0, 2 * pressed);
  painter->setPen(QPen(
      mix(t.dark ? t.line : QColor(0xC9, 0xD3, 0xEF), t.accent_fill), 1));
  painter->setBrush(mix(t.card, t.accent_fill));
  painter->drawRoundedRect(face.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
  painter->setPen(pressed > 0.4 ? QColor(Qt::white) : t.sub);
  painter->setFont(Font(text.size() > 1 ? 13 : 15, QFont::DemiBold));
  if (note.isEmpty()) {
    painter->drawText(face, Qt::AlignCenter, text);
  } else {
    painter->drawText(face.adjusted(0, 7, 0, -face.height() / 2),
                      Qt::AlignCenter, text);
    painter->setPen(pressed > 0.4 ? QColor(Qt::white) : t.ink);
    painter->setFont(Font(12));
    painter->drawText(face.adjusted(0, face.height() / 2, 0, -5),
                      Qt::AlignCenter, note);
  }
  painter->restore();
}

void DrawFitted(QPainter* painter, const QRectF& rect, int flags,
                const QString& text, QFont font, int min_px) {
  int px = font.pixelSize();
  while (px > min_px &&
         QFontMetricsF(font).horizontalAdvance(text) > rect.width()) {
    font.setPixelSize(--px);
  }
  painter->setFont(font);
  painter->drawText(rect, flags,
                    QFontMetricsF(font).elidedText(text, Qt::ElideRight,
                                                   rect.width()));
}

QString AppName(const std::string& exe) {
  QString name = QString::fromStdString(exe);
  const int slash =
      std::max(name.lastIndexOf(QChar('\\')), name.lastIndexOf(QChar('/')));
  if (slash >= 0) name = name.mid(slash + 1);
  if (name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
    name.chop(4);
  }
  static constexpr struct {
    const char* exe;
    const char* shown;
  } kKnown[] = {
      {"acrobat", "Acrobat"},
      {"applicationframehost", "Windows のアプリ"},
      {"brave", "Brave"},
      {"chrome", "Chrome"},
      {"claude", "Claude"},
      {"cmd", "コマンドプロンプト"},
      {"code", "VS Code"},
      {"cursor", "Cursor"},
      {"devenv", "Visual Studio"},
      {"discord", "Discord"},
      {"excel", "Excel"},
      {"explorer", "エクスプローラー"},
      {"firefox", "Firefox"},
      {"line", "LINE"},
      {"ms-teams", "Teams"},
      {"msedge", "Edge"},
      {"notepad", "メモ帳"},
      {"notion", "Notion"},
      {"obsidian", "Obsidian"},
      {"olk", "Outlook"},
      {"onenote", "OneNote"},
      {"outlook", "Outlook"},
      {"powerpnt", "PowerPoint"},
      {"powershell", "PowerShell"},
      {"searchhost", "Windows の検索"},
      {"slack", "Slack"},
      {"spotify", "Spotify"},
      {"steam", "Steam"},
      {"teams", "Teams"},
      {"windowsterminal", "ターミナル"},
      {"winword", "Word"},
      {"zoom", "Zoom"},
  };
  const QString lower = name.toLower();
  for (const auto& known : kKnown) {
    if (lower == QLatin1String(known.exe)) {
      return QString::fromUtf8(known.shown);
    }
  }
  return name;
}

bool AnimationsWanted() {
#ifdef _WIN32
  BOOL on = TRUE;
  if (::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) {
    return on != FALSE;
  }
#endif  // _WIN32
  return true;
}

FlowLayout::FlowLayout(QWidget* parent, int spacing) : QLayout(parent) {
  setContentsMargins(0, 0, 0, 0);
  setSpacing(spacing);
}

FlowLayout::~FlowLayout() {
  while (!items_.isEmpty()) delete items_.takeFirst();
}

void FlowLayout::addItem(QLayoutItem* item) { items_.append(item); }

int FlowLayout::count() const { return static_cast<int>(items_.size()); }

QLayoutItem* FlowLayout::itemAt(int index) const {
  return index >= 0 && index < items_.size() ? items_.at(index) : nullptr;
}

QLayoutItem* FlowLayout::takeAt(int index) {
  return index >= 0 && index < items_.size() ? items_.takeAt(index) : nullptr;
}

Qt::Orientations FlowLayout::expandingDirections() const { return {}; }

bool FlowLayout::hasHeightForWidth() const { return true; }

int FlowLayout::heightForWidth(int width) const {
  return Arrange(QRect(0, 0, width, 0), false);
}

QSize FlowLayout::minimumSize() const {
  QSize size;
  for (const QLayoutItem* item : items_) {
    size = size.expandedTo(item->minimumSize());
  }
  return size;
}

QSize FlowLayout::sizeHint() const { return minimumSize(); }

void FlowLayout::setGeometry(const QRect& rect) {
  QLayout::setGeometry(rect);
  Arrange(rect, true);
}

int FlowLayout::Arrange(const QRect& rect, bool apply) const {
  int x = rect.x();
  int y = rect.y();
  int row = 0;
  for (QLayoutItem* item : items_) {
    const QSize size = item->sizeHint();
    if (x > rect.x() && x + size.width() > rect.right() + 1) {
      x = rect.x();
      y += row + spacing();
      row = 0;
    }
    if (apply) item->setGeometry(QRect(QPoint(x, y), size));
    x += size.width() + spacing();
    row = std::max(row, size.height());
  }
  return y + row - rect.y();
}

}  // namespace mio
}  // namespace gui
}  // namespace mozc
