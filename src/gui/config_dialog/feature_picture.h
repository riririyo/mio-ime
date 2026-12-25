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

// The drawing at the top of a settings page: what the feature of the page
// does, seen before anything is read. It follows the settings of the page.

#ifndef MOZC_GUI_CONFIG_DIALOG_FEATURE_PICTURE_H_
#define MOZC_GUI_CONFIG_DIALOG_FEATURE_PICTURE_H_

#include <QString>
#include <QWidget>
#include <functional>

namespace mozc {
namespace gui {

class FeaturePicture : public QWidget {
 public:
  enum class Kind { kTyping, kShelf, kRecap, kHistory };
  // What the settings of the page say now.
  struct State {
    bool on = true;      // the feature itself
    bool gray = true;    // kTyping: the next words in gray
    bool typo = true;    // kTyping: もしかして
    QString key;         // kTyping: the key that takes the gray words
  };
  FeaturePicture(Kind kind, std::function<State()> state, QWidget* parent);

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  const Kind kind_;
  const std::function<State()> state_;
};

}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_FEATURE_PICTURE_H_
