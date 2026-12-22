// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

// mio: the parts the windows of mio are made of: a switch, a drop-down list,
// a number with - and +, and cards with one setting per row (the layout of
// the Windows 11 settings: name and one line on the left, control on the
// right). Colors and text sizes come from mio_style.h.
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
#include <QScrollArea>
#include <QSpinBox>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>
#include <utility>
#include <vector>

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

// "-  20  +" around |box|.
QWidget* MakeStepper(QSpinBox* box, QWidget* parent);

// The arrow that opens and closes a part of a card.
class Chevron : public QAbstractButton {
 public:
  explicit Chevron(const QString& name, QWidget* parent);
  QSize sizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;
};

// One setting: name, one line about it, control. A click anywhere on the row
// flips the switch.
class Row : public QWidget {
 public:
  // |control| may be null.
  Row(const QString& name, const QString& note, QWidget* control,
      QWidget* parent);
  // Under another setting: moved to the right.
  Row* Indent();
  // Another control, left of the ones that are there.
  Row* Add(QWidget* control);
  // A wide control under the text (a line edit).
  Row* AddBelow(QWidget* control);
  QLabel* note() const { return note_; }

 protected:
  void mouseReleaseEvent(QMouseEvent* event) override;
  void enterEvent(QEnterEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void changeEvent(QEvent* event) override;

 private:
  QAbstractButton* press_ = nullptr;
  QHBoxLayout* line_ = nullptr;
  QVBoxLayout* text_ = nullptr;
  QLabel* note_ = nullptr;
  bool hover_ = false;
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

 private:
  Card(QWidget* parent, bool framed);
  QVBoxLayout* rows_ = nullptr;
  Chevron* chevron_ = nullptr;
};

// The headings of a long page as a row of words above it. The word of the part
// that is in view is marked; a press scrolls there.
class Contents : public QWidget {
 public:
  Contents(QScrollArea* area, QWidget* parent);
  void Add(const QString& name, QWidget* heading);

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  void Mark();

  QScrollArea* const area_;
  std::vector<std::pair<QAbstractButton*, QWidget*>> parts_;
  // Set by a press until the person scrolls: the last parts may be too short
  // to reach the top.
  int pressed_ = -1;
  Tween* glide_ = nullptr;
  int to_ = 0;  // where the glide has just put the page
};

// Water without words, for a page that has nothing to show yet.
class Water : public QWidget {
 public:
  explicit Water(QWidget* parent) : QWidget(parent) {}

 protected:
  void paintEvent(QPaintEvent* event) override;
};

// A heading above a card, with an optional quiet line under it.
QWidget* MakeHeading(const QString& name, const QString& note,
                     QWidget* parent);

// Asks before something is deleted: the question, what is lost, and two
// buttons that say what they do. 「やめる」 is the default. True for |act|.
bool Confirm(QWidget* parent, const QString& title, const QString& question,
             const QString& note, const QString& act);

}  // namespace mio
}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_MIO_WIDGETS_H_
