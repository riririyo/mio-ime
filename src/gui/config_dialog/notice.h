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

// The small window at the bottom right of the screen: the update, the recap of
// last month, 標準変換. A heading, a line or two, a progress line, buttons.

#ifndef MOZC_GUI_CONFIG_DIALOG_NOTICE_H_
#define MOZC_GUI_CONFIG_DIALOG_NOTICE_H_

#include <QPoint>
#include <QString>
#include <QWidget>
#include <functional>
#include <vector>

class QHBoxLayout;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QVBoxLayout;

namespace mozc {
namespace gui {
namespace mio {

class Notice : public QWidget {
 public:
  struct Action {
    QString label;
    std::function<void()> run;
    bool primary = false;
  };
  static constexpr int kNoBar = -2;
  static constexpr int kBusy = -1;  // working, length unknown

  Notice(QWidget* parent, Qt::WindowFlags flags);

  // |bar|: 0 to 100, kBusy or kNoBar. |detail| is behind 詳しく.
  void Show(const QString& title, const QString& body, int bar,
            const std::vector<Action>& actions,
            const QString& detail = QString());
  void SetProgress(const QString& title, int bar);
  // Under the detail, while it is open.
  void SetDetailWidget(QWidget* widget);
  // Fits the height and goes to the corner, unless the person moved it.
  void PutInCorner();

 private:
  class Bar;
  void OpenDetail(bool open);

  QVBoxLayout* column_ = nullptr;
  QLabel* title_ = nullptr;
  QLabel* body_ = nullptr;
  Bar* bar_ = nullptr;
  QPushButton* more_ = nullptr;
  QPlainTextEdit* detail_ = nullptr;
  QWidget* detail_widget_ = nullptr;
  QHBoxLayout* buttons_ = nullptr;
  std::vector<QPushButton*> pressable_;
  QPoint anchored_at_;
  bool anchored_ = false;
};

}  // namespace mio
}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_NOTICE_H_
