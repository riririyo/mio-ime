// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// sakiyomi: "ドラレコ" (打った文字の履歴). Shows what was typed and deleted,
// newest first, grouped by application and time, read from the encrypted
// history file that the IME server writes only while the setting is on. A
// click on an entry copies it to the clipboard; one entry or everything can
// be deleted. The data part is in session/typing_history.h (tested on Linux);
// this file is only the window.

#ifndef MOZC_GUI_CONFIG_DIALOG_TYPING_HISTORY_DIALOG_H_
#define MOZC_GUI_CONFIG_DIALOG_TYPING_HISTORY_DIALOG_H_

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QWidget>
#include <cstdint>
#include <memory>
#include <set>
#include <string>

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

 private:
  void Refresh(bool force);
  void Rebuild();
  void CopySelected(QListWidgetItem* item);
  void DeleteSelected();
  void ClearHistory();
  void ShowStatus(const QString& text, bool highlight);

  QLabel* status_ = nullptr;
  QLabel* flash_ = nullptr;
  QLineEdit* search_ = nullptr;
  QComboBox* app_filter_ = nullptr;
  QListWidget* list_ = nullptr;
  QPushButton* delete_button_ = nullptr;
  QPushButton* clear_button_ = nullptr;
  QPushButton* close_button_ = nullptr;
  QTimer* timer_ = nullptr;
  std::unique_ptr<client::ClientInterface> client_;
  std::string last_data_;
  bool has_data_ = false;
  bool enabled_ = false;
  uint32_t minutes_ = 1440;
  // Entries deleted in this window; hidden until the file no longer has them.
  std::set<int64_t> deleted_starts_;
};

}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_TYPING_HISTORY_DIALOG_H_
