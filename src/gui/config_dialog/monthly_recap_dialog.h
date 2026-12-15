// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// sakiyomi 月末まとめ: the small window "今月のまとめができました" (toast), the
// recap window and the picture (PNG, 1080x1350) that can be saved and shared.
// The data part is in session/monthly_recap.h (tested on Linux); this file is
// only the windows. The picture holds only aggregates: the month, the number
// of characters, the shares of the top applications, and the top words and
// phrases that the user has not hidden.

#ifndef MOZC_GUI_CONFIG_DIALOG_MONTHLY_RECAP_DIALOG_H_
#define MOZC_GUI_CONFIG_DIALOG_MONTHLY_RECAP_DIALOG_H_

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QWidget>
#include <memory>
#include <set>
#include <string>

#include "client/client_interface.h"
#include "session/monthly_recap.h"

namespace mozc {
namespace gui {

// Plain widgets built in code; no Q_OBJECT (only lambdas are connected).
class MonthlyRecapDialog : public QDialog {
 public:
  MonthlyRecapDialog(QWidget* parent, bool prefer_previous);
  ~MonthlyRecapDialog() override;

  static void Run(QWidget* parent, bool prefer_previous);
  // "まとめに使ったデータを消す": asks first. Returns true when deleted.
  static bool ClearData(QWidget* parent, client::ClientInterface* client);
  // The picture for |data|; words / phrases in |hidden| are left out.
  static QImage RenderImage(const session::RecapData& data,
                            const std::set<std::string>& hidden);

 private:
  void Reload();
  void SaveImage();

  QComboBox* month_ = nullptr;
  QLabel* summary_ = nullptr;
  QLabel* apps_ = nullptr;
  QListWidget* words_ = nullptr;
  QListWidget* phrases_ = nullptr;
  QLabel* empty_ = nullptr;
  QPushButton* save_ = nullptr;
  QPushButton* clear_ = nullptr;
  QPushButton* close_ = nullptr;
  std::unique_ptr<client::ClientInterface> client_;
  session::RecapData current_;
  bool has_current_ = false;
};

// The small always-on-top window at the bottom right. Returns the exit code.
int RunMonthlyRecapToast(QWidget* parent);

}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_MONTHLY_RECAP_DIALOG_H_
