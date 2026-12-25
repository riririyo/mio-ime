// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// mio 月末まとめ: the small window "先月のまとめができました" (toast), the
// recap window and the picture (PNG, 1080x1350) that can be saved and shared.
// The window shows that picture as it will be saved; pressing a word, in the
// picture or in the list beside it, takes the word out.
// The data part is in session/monthly_recap.h (tested on Linux); this file is
// only the windows. The picture holds only aggregates: the month, the number
// of characters, the shares of the top applications, and the top words and
// phrases that the user has not hidden.

#ifndef MOZC_GUI_CONFIG_DIALOG_MONTHLY_RECAP_DIALOG_H_
#define MOZC_GUI_CONFIG_DIALOG_MONTHLY_RECAP_DIALOG_H_

#include <QComboBox>
#include <QDialog>
#include <QImage>
#include <QLabel>
#include <QPushButton>
#include <QRectF>
#include <QStackedWidget>
#include <QWidget>
#include <memory>
#include <set>
#include <string>
#include <vector>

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
  // A word or phrase and where it stands in the picture.
  struct Place {
    QRectF rect;
    std::string text;
  };
  // The picture for |data|; words / phrases in |hidden| are left out and the
  // next ones move up. |before| (may be null) is the month just before, for
  // the 「前の月より」 line. |places| (may be null) receives where the words
  // and phrases were drawn.
  static QImage RenderImage(const session::RecapData& data,
                            const std::set<std::string>& hidden,
                            const session::RecapData* before = nullptr,
                            std::vector<Place>* places = nullptr);
  // The newest month in a wide picture (an example while there is none).
  static void PaintBanner(QPainter* p, const QRectF& rect);
  // The same with an example number and no words.
  static void PaintSample(QPainter* p, const QRectF& rect);

 private:
  class Picture;

  QWidget* BuildRecap();
  QWidget* BuildEmpty();
  void Reload();
  void Redraw();
  void Toggle(const std::string& text);
  std::set<std::string> LeftOut() const;
  void SaveImage();

  QStackedWidget* pages_ = nullptr;
  QComboBox* month_ = nullptr;
  Picture* picture_ = nullptr;
  QWidget* words_ = nullptr;
  QWidget* phrases_ = nullptr;
  QLabel* phrases_title_ = nullptr;
  QWidget* numbers_ = nullptr;
  QPushButton* save_ = nullptr;
  QPushButton* clear_ = nullptr;
  std::unique_ptr<client::ClientInterface> client_;
  session::RecapData current_;
  // The words and phrases in the picture, and the ones that the person took
  // out of it (kept when another month is chosen).
  std::set<std::string> picked_;
  std::set<std::string> taken_out_;
  // Every stored month, newest first (the combo box holds the index).
  std::vector<session::RecapData> months_;
  // The month before |current_| in |months_|, if any.
  const session::RecapData* before_ = nullptr;
  std::string this_month_;  // by the calendar ("2026-12")
};

// The small always-on-top window at the bottom right. Returns the exit code.
int RunMonthlyRecapToast(QWidget* parent);

}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_MONTHLY_RECAP_DIALOG_H_
