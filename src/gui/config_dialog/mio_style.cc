// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

#include "gui/config_dialog/mio_style.h"

#include <QApplication>
#include <QEvent>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QPushButton>
#include <QStyle>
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
      "QDialog, QScrollArea, #page { background:@paper; border:0; }"
      "QWidget { color:@ink; font-family:'Segoe UI','Yu Gothic UI','Meiryo UI',"
      "'Noto Sans JP','Noto Sans CJK JP'; font-size:14px; }"
      "QLabel { background:transparent; }"
      "QLabel[role=\"title\"] { font-size:20px; font-weight:600; }"
      "QLabel[role=\"heading\"] { font-weight:600; }"
      "QLabel[role=\"sub\"] { color:@sub; font-size:12px; }"
      "QLabel:disabled, QLabel[role=\"sub\"]:disabled { color:@faint; }"
      "QFrame#hair { background:@line; border:0; }"
      "QFrame#card { background:@card; border:1px solid @line; "
      "border-radius:8px; }"
      "QPushButton { background:@card; color:@ink; border:1px solid @line; "
      "border-radius:6px; padding:0 16px; min-height:32px; }"
      "QPushButton:hover { border-color:@accent; }"
      "QPushButton:pressed { background:@soft; }"
      "QPushButton:focus { border:2px solid @accent; padding:0 15px; "
      "min-height:30px; }"
      "QPushButton:disabled { color:@sub; background:transparent; }"
      "QPushButton[kind=\"primary\"] { background:@fill; color:white; "
      "border:1px solid @fill; font-weight:600; }"
      "QPushButton[kind=\"primary\"]:hover { background:@fillhover; }"
      "QPushButton[kind=\"primary\"]:focus { border:2px solid @ink; }"
      "QPushButton[kind=\"primary\"]:disabled { background:@line; "
      "border-color:@line; color:@sub; }"
      "QPushButton[kind=\"quiet\"] { background:transparent; "
      "border-color:transparent; color:@sub; padding:0 8px; }"
      "QPushButton[kind=\"quiet\"]:hover { color:@ink; "
      "background:@hover; }"
      "QPushButton[kind=\"danger\"] { background:transparent; "
      "border-color:transparent; color:@danger; padding:0 8px; }"
      "QPushButton[kind=\"danger\"]:hover { background:@dsoft; }"
      "QPushButton[kind=\"danger\"]:disabled { color:@sub; }"
      // A word that can be taken out of the picture of 月末まとめ: in the
      // picture, next in line, taken out.
      "QPushButton[kind=\"pill\"] { border-radius:14px; min-height:26px; "
      "padding:0 11px; background:@card; color:@ink; "
      "border:1px solid @line; font-size:13px; }"
      "QPushButton[kind=\"pill\"][state=\"in\"] { background:@soft; "
      "border-color:@soft; }"
      "QPushButton[kind=\"pill\"][state=\"out\"] { background:transparent; "
      "color:@sub; border-style:dashed; text-decoration:line-through; }"
      "QPushButton[kind=\"pill\"]:hover, "
      "QPushButton[kind=\"pill\"]:focus { border:1px solid @accent; "
      "padding:0 11px; min-height:26px; }"
      "QPushButton[kind=\"step\"] { padding:0; min-height:30px; "
      "font-size:16px; color:@sub; }"
      "QPushButton[kind=\"step\"]:disabled { color:@faint; }"
      "QSpinBox { background:@card; border:1px solid @line; "
      "border-radius:6px; padding:0; selection-background-color:@fill; "
      "selection-color:white; }"
      "QSpinBox:focus { border-color:@accent; }"
      "QSpinBox:disabled, QLineEdit:disabled { color:@faint; }"
      "QComboBox QAbstractItemView { background:@card; color:@ink; "
      "border:1px solid @line; outline:0; padding:4px; "
      "selection-background-color:@soft; selection-color:@ink; }"
      "QComboBox QAbstractItemView::item { min-height:30px; "
      "padding:0 8px; }"
      "QTableWidget { background:@card; border:1px solid @line; "
      "border-radius:8px; gridline-color:@line; "
      "selection-background-color:@soft; selection-color:@ink; }"
      "QHeaderView { background:transparent; }"
      "QHeaderView::section { background:@paper; color:@sub; "
      "font-size:12px; border:0; border-bottom:1px solid @line; "
      "padding:6px 8px; }"
      "QTableCornerButton::section { background:@paper; border:0; }"
      "QLineEdit { background:@card; border:1px solid @line; "
      "border-radius:6px; padding:0 10px; min-height:32px; "
      "selection-background-color:@fill; selection-color:white; }"
      "QLineEdit:focus { border-color:@accent; }"
      "QListWidget { background:@card; border:1px solid @line; "
      "border-radius:8px; outline:0; }"
      "QScrollBar:vertical { background:transparent; width:12px; margin:2px; }"
      "QScrollBar::handle:vertical { background:@thumb; border-radius:4px; "
      "min-height:32px; }"
      "QScrollBar::handle:vertical:hover { background:@sub; }"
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
// changes.
class ThemeWatch : public QObject {
 public:
  ThemeWatch(QWidget* window, std::function<void()> restyle)
      : QObject(window),
        dark_(CurrentTheme().dark),
        restyle_(std::move(restyle)) {
    window->installEventFilter(this);
  }

 protected:
  bool eventFilter(QObject* object, QEvent* event) override {
    if (event->type() == QEvent::ApplicationPaletteChange &&
        CurrentTheme().dark != dark_) {
      dark_ = CurrentTheme().dark;
      restyle_();
    }
    return QObject::eventFilter(object, event);
  }

 private:
  bool dark_;
  std::function<void()> restyle_;
};
}  // namespace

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
  button->setAutoDefault(false);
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
             bool pressed) {
  const Theme& t = CurrentTheme();
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);
  const double drop = pressed ? 0.0 : 2.0;
  const QRectF face = rect.translated(0, pressed ? 2 : 0);
  if (!pressed) {
    painter->setPen(Qt::NoPen);
    painter->setBrush(t.line);
    painter->drawRoundedRect(rect.translated(0, drop), 6, 6);
  }
  painter->setPen(QPen(pressed ? t.accent_fill : t.line, 1));
  painter->setBrush(pressed ? t.accent_fill : t.card);
  painter->drawRoundedRect(face.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
  painter->setPen(pressed ? QColor(Qt::white) : t.sub);
  painter->setFont(Font(text.size() > 1 ? 12 : 14, QFont::DemiBold));
  painter->drawText(face, Qt::AlignCenter, text);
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
