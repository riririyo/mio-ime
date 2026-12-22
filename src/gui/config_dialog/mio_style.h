// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

// mio: the look shared by the windows mio adds (はじめに, 月末まとめ,
// モジレコ): colors for light and dark themes, text sizes, buttons, the
// "stream" pattern and readable application names.
//
// Sizes follow the Windows type ramp (12 / 14 / 20 / 28 / 40), spacing is in
// steps of 4. Text colors keep a contrast of 4.5:1 or more on their ground.

#ifndef MOZC_GUI_CONFIG_DIALOG_MIO_STYLE_H_
#define MOZC_GUI_CONFIG_DIALOG_MIO_STYLE_H_

#include <QColor>
#include <QFont>
#include <QLabel>
#include <QLayout>
#include <QList>
#include <QRectF>
#include <QString>
#include <functional>
#include <string>

class QPainter;
class QPushButton;
class QWidget;

namespace mozc {
namespace gui {
namespace mio {

struct Theme {
  bool dark = false;
  QColor paper;        // window
  QColor card;         // raised surface
  QColor line;         // hairlines and quiet borders
  QColor ink;          // text
  QColor sub;          // secondary text
  QColor faint;        // text of what cannot be used now
  QColor control;      // outline of a switch that is off (3:1 or more)
  QColor hover;        // under the pointer
  QColor nav;          // the chosen page in the list at the left
  QColor nav_hover;
  QColor accent;       // blue text and marks
  QColor accent_fill;  // blue ground under white text
  QColor accent_soft;  // pale blue ground
  QColor danger;       // deleted text, destructive buttons
  QColor danger_soft;
};

// From the application's palette (Windows light / dark app theme).
const Theme& CurrentTheme();

// |px| in logical pixels.
QFont Font(int px, int weight = QFont::Normal);

// The style sheet of a window. Buttons are chosen with SetKind.
QString WindowStyle();
// Runs |restyle| now and again whenever Windows switches between the light and
// the dark theme while |window| is open.
void FollowTheme(QWidget* window, std::function<void()> restyle);
// Check boxes, radio buttons, drop-down lists and the arrows of number fields
// that were not made with mio_widgets.h, drawn to match them. For every one
// inside |parent|.
void UseControlStyle(QWidget* parent);
enum class Kind { kPrimary, kPlain, kQuiet, kDanger };
void SetKind(QPushButton* button, Kind kind);
// Rich text with colors of the theme in it, written @sub and @danger. It
// changes with the theme when FollowTheme was called for a parent.
void SetColorText(QLabel* label, const QString& html);
// Enter presses the button that has the focus and nothing else. Qt would give
// Enter to the default button of the window (or, with autoDefault, move the
// default around).
void PressWithEnter(QPushButton* button);

// Lines that run side by side like water, clipped to |rect|. |phase| moves
// them (0 to 1 is one full period, so a loop has no jump).
void DrawStreams(QPainter* painter, const QRectF& rect, const QColor& color,
                 int lines, double phase = 0.0, double width = 1.5);
// The product mark: a bar and the text to come, on a blue square.
void DrawMark(QPainter* painter, const QRectF& rect);
// A key cap. |pressed|: 0 up, 1 down and blue. |note|: what it does, below its
// name.
void DrawKey(QPainter* painter, const QRectF& rect, const QString& text,
             double pressed, const QString& note = QString());

// |text| in |font| made smaller until it fits |width|, not below |min_px|;
// then cut with "…".
void DrawFitted(QPainter* painter, const QRectF& rect, int flags,
                const QString& text, QFont font, int min_px);

// "chrome.exe" -> "Chrome", "WINWORD.EXE" -> "Word", "my_tool.exe" ->
// "my_tool". Names that are not known only lose ".exe".
QString AppName(const std::string& exe);

// False when Windows is told not to animate.
bool AnimationsWanted();

// Places widgets in rows, starting a new row when one is full.
class FlowLayout : public QLayout {
 public:
  explicit FlowLayout(QWidget* parent, int spacing = 8);
  ~FlowLayout() override;
  void addItem(QLayoutItem* item) override;
  int count() const override;
  QLayoutItem* itemAt(int index) const override;
  QLayoutItem* takeAt(int index) override;
  Qt::Orientations expandingDirections() const override;
  bool hasHeightForWidth() const override;
  int heightForWidth(int width) const override;
  QSize minimumSize() const override;
  QSize sizeHint() const override;
  void setGeometry(const QRect& rect) override;

 private:
  int Arrange(const QRect& rect, bool apply) const;
  QList<QLayoutItem*> items_;
};

}  // namespace mio
}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_MIO_STYLE_H_
