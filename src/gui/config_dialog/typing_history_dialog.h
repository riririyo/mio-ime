// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// mio: "モジレコ" (打った文字の記録). Shows what was typed and deleted, read
// from the encrypted history file that the IME server writes only while the
// setting is on. The newest burst is on top, under the day it belongs to;
// inside a burst (one application, no pause longer than a minute) the text
// reads in the order it was typed, with what was deleted struck through. A
// click copies an entry; an entry or everything can be deleted. While
// recording is off, a button turns it on. The applications that are never
// recorded are chosen in a small window of its own. The data part is in
// session/typing_history.h (tested on Linux); this file is only the window.

#ifndef MOZC_GUI_CONFIG_DIALOG_TYPING_HISTORY_DIALOG_H_
#define MOZC_GUI_CONFIG_DIALOG_TYPING_HISTORY_DIALOG_H_

#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "client/client_interface.h"

namespace mozc {
namespace gui {

// Plain widgets built in code; no Q_OBJECT (only lambdas are connected).
class TypingHistoryDialog : public QDialog {
 public:
  explicit TypingHistoryDialog(QWidget* parent);
  ~TypingHistoryDialog() override;

  // Opens the window and returns when it is closed.
  static void Run(QWidget* parent);

 protected:
  bool eventFilter(QObject* object, QEvent* event) override;

 private:
  QWidget* BuildRecords();
  QWidget* BuildOff();
  void Refresh(bool force);
  void Rebuild();
  void Copy(QListWidgetItem* item);
  // The line disappears; it is really deleted a little later (FinishDelete),
  // until then 「元に戻す」 brings it back.
  void Delete(QListWidgetItem* item);
  void UndoDelete();
  void FinishDelete();
  // 「消す」 has been on this line long enough to be meant.
  bool CanSeeDelete(const QListWidgetItem* item) const;
  void MarkScrollBar();
  void ClearHistory();
  static constexpr int kTellMs = 2500;
  static constexpr int kUndoMs = 6000;
  static constexpr int kSeenMs = 300;
  static constexpr int kAgainMs = 600;
  void Tell(const QString& text, int ms = kTellMs);
  void TurnOn();
  // 「記録しないアプリ」: the apps of the setting (on) and the apps seen in
  // the record (off), one switch each.
  void EditExcluded();
  bool SaveExcluded();
  void ShowExcludedCount();

  QStackedWidget* pages_ = nullptr;
  QLabel* status_ = nullptr;
  QLabel* tell_ = nullptr;
  QTimer* tell_timer_ = nullptr;
  QPushButton* undo_ = nullptr;
  QLineEdit* search_ = nullptr;
  QComboBox* app_filter_ = nullptr;
  QListWidget* list_ = nullptr;
  QPushButton* exclude_button_ = nullptr;
  QPushButton* clear_button_ = nullptr;
  QTimer* timer_ = nullptr;
  std::unique_ptr<client::ClientInterface> client_;
  std::string last_data_;
  bool has_data_ = false;
  bool enabled_ = false;
  uint32_t minutes_ = 1440;
  // How many entries are in the list; more are added when it is scrolled to
  // the end (a month can hold tens of thousands).
  size_t shown_most_ = 0;
  bool more_ = false;
  // Normalized names ("keepass.exe"), in the order of the setting.
  std::vector<std::string> excluded_;
  std::set<std::string> seen_apps_;
  // Entries deleted in this window; hidden until the file no longer has them.
  std::set<int64_t> deleted_starts_;
  int64_t waiting_delete_ = 0;  // 0: none
  // The line under the mouse, and since when.
  int64_t over_start_ = 0;
  QElapsedTimer over_since_;
  // The line that the mouse button went down on (0: none), and whether on
  // its "消す".
  int64_t pressed_start_ = 0;
  bool pressed_delete_ = false;
  bool again_ = false;
  QElapsedTimer deleted_since_;
};

}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_TYPING_HISTORY_DIALOG_H_
