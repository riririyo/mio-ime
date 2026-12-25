// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

// mio: the parts the windows of mio are made of: a switch, a drop-down list,
// a number with - and +, and cards with one setting per row (the layout of
// the Windows 11 settings: name on the left, control on the right, and what
// few people need to read in a tip). Colors and text sizes come from
// mio_style.h.
//
// Plain widgets; no Q_OBJECT (only lambdas are connected). Switch and Select
// are a QCheckBox and a QComboBox, so code that reads and writes settings
// does not need to know about them.

#ifndef MOZC_GUI_CONFIG_DIALOG_MIO_WIDGETS_H_
#define MOZC_GUI_CONFIG_DIALOG_MIO_WIDGETS_H_

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

class QHBoxLayout;
class QMessageBox;
class QTimer;

namespace mozc {
namespace gui {
namespace mio {

// Runs a value from one number to another, fast at first and slow at the end.
// The Qt that mio ships is built without QVariantAnimation (build_qt.py).
class Tween : public QObject {
 public:
  Tween(QObject* parent, int msec, std::function<void(double)> on_value);
  void Start(double from, double to);
  void Stop();
  bool running() const;

 private:
  const int msec_;
  const std::function<void(double)> on_value_;
  QTimer* timer_ = nullptr;
  QElapsedTimer clock_;
  double from_ = 0.0;
  double to_ = 0.0;
};

// An on / off switch. |name| is read by screen readers, not drawn.
class Switch : public QCheckBox {
 public:
  explicit Switch(const QString& name, QWidget* parent = nullptr);
  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 protected:
  bool hitButton(const QPoint& pos) const override;
  void paintEvent(QPaintEvent* event) override;

 private:
  Tween* slide_ = nullptr;
  double knob_ = 0.0;  // 0 off, 1 on
};

// A drop-down list with the same corners and height as the buttons.
class Select : public QComboBox {
 public:
  explicit Select(QWidget* parent = nullptr);
  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;
  void showPopup() override;
};

// "-  20  +" around |box|, as wide as its longest value.
QWidget* MakeStepper(QSpinBox* box, QWidget* parent);

// Opens the color dialog; shows the color. The color is its property "rgb"
// (SetColor), its text only for screen readers and the tip.
class Swatch : public QPushButton {
 public:
  explicit Swatch(const QString& name, QWidget* parent = nullptr);
  void SetColor(uint32_t rgb);
  uint32_t color() const;
  QSize sizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;
};

// The arrow that opens and closes a part of a card.
class Chevron : public QAbstractButton {
 public:
  explicit Chevron(const QString& name, QWidget* parent);
  QSize sizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;
};

// One setting: name and control, with a line below the name only for what has
// to be read before the control is used. A click anywhere on the row flips the
// switch.
class Row : public QWidget {
 public:
  // |control| may be null.
  Row(const QString& name, const QString& note, QWidget* control,
      QWidget* parent);
  // What is good to know but not needed: a small mark after the name, and the
  // text when the pointer rests on the row or the keyboard comes to it.
  Row* Tip(const QString& text);
  // What it does, by an example, before the control.
  Row* Example(const QString& text);
  // Under another setting: moved to the right.
  Row* Indent();
  // Another control, left of the ones that are there.
  Row* Add(QWidget* control);
  // A wide control under the text (a line edit).
  Row* AddBelow(QWidget* control);
  QLabel* note() const { return note_; }
  // A thin line above it.
  void SetLine(bool on) { line_above_ = on; }

 protected:
  void mouseReleaseEvent(QMouseEvent* event) override;
  void enterEvent(QEnterEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void changeEvent(QEvent* event) override;
  bool event(QEvent* event) override;
  bool eventFilter(QObject* object, QEvent* event) override;

 private:
  void PlaceMark();

  QAbstractButton* press_ = nullptr;
  QLabel* title_ = nullptr;
  QWidget* mark_ = nullptr;
  QHBoxLayout* line_ = nullptr;
  QVBoxLayout* text_ = nullptr;
  QLabel* note_ = nullptr;
  bool hover_ = false;
  bool line_above_ = false;
};

// A white card; rows are divided by thin lines.
class Card : public QFrame {
 public:
  explicit Card(QWidget* parent);
  // Returns |row|.
  Row* Add(Row* row);
  // A row that opens and closes; what is added to the returned card (it has
  // no frame of its own) shows only while it is open.
  Card* AddMore(const QString& name, const QString& note);
  // Opens the part that |AddMore| returned.
  void SetOpen(bool open);
  // That part together with the row that opens it, to show or hide both.
  QWidget* opener() const { return parentWidget(); }

 private:
  Card(QWidget* parent, bool framed);
  QVBoxLayout* rows_ = nullptr;
  Chevron* chevron_ = nullptr;
};

// The list of pages at the left of a window (as in the Windows 11 settings).
// Up and Down move through it.
class Nav : public QWidget {
 public:
  explicit Nav(QWidget* parent);
  // Pages are counted from 0 in the order they are added.
  void Add(const QString& name);
  // Room between the pages before and after.
  void AddGap();
  void Select(int page);
  void FocusPage();
  int page() const { return page_; }
  std::function<void(int)> on_select;

 protected:
  void keyPressEvent(QKeyEvent* event) override;

 private:
  class Item;

  std::vector<Item*> items_;
  int page_ = -1;
};

// Keeps the place of the scroll bar, so that nothing moves sideways when it
// comes and goes, and shows no bar while there is nothing to pull.
void SteadyScrollBar(QScrollArea* area);

// Keeps |w|, the first widget in its parent, in sight at the top of |area|
// while the rest of the parent scrolls by below it.
void KeepInSight(QWidget* w, QScrollArea* area);

// The small mark with what is good to know but not needed.
QWidget* MakeInfoMark(const QString& text, QWidget* parent);

// A heading above a card.
QLabel* MakeHeading(const QString& name, QWidget* parent,
                    const QString& tip = QString());

// Asks before something is deleted: the question, what is lost, and two
// buttons that say what they do. 「やめる」 is the default. True for |act|.
bool Confirm(QWidget* parent, const QString& title, const QString& question,
             const QString& note, const QString& act);
// Tells one thing that has to be known now.
void Say(QWidget* parent, const QString& title, const QString& text);
// The look of the two above, for a message with other buttons.
void DressMessage(QMessageBox* box);
// Asks for one line of text. Empty when it was called off.
QString Ask(QWidget* parent, const QString& title, const QString& label,
            const QString& text, const QString& act);

// The look of mio for a window that was made from standard parts: tables
// without a grid, standard buttons in words. |act| is what the button for
// "OK" does; it is the filled one.
void DressWindow(QWidget* window, const QString& act = QString());

}  // namespace mio
}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_MIO_WIDGETS_H_
