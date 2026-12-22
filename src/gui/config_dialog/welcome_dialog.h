// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// sakiyomi "はじめに": a short tour (four pages, about 30 seconds) shown once
// after installing and from the language bar menu. Every page has a skip
// button; the key points are bold and coloured because people skim.

#ifndef MOZC_GUI_CONFIG_DIALOG_WELCOME_DIALOG_H_
#define MOZC_GUI_CONFIG_DIALOG_WELCOME_DIALOG_H_

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

namespace mozc {
namespace gui {

// Plain widgets built in code; no Q_OBJECT (only lambdas are connected).
// True while a full-screen app (a game, a video, a slide show) is in front.
// sakiyomi's own windows (the tour, notices) stay hidden then.
bool SakiyomiFullScreenAppActive();

class WelcomeDialog : public QDialog {
 public:
  explicit WelcomeDialog(QWidget* parent);
  ~WelcomeDialog() override;

  // From the language bar menu: a normal window.
  static void Run(QWidget* parent);
  // Once after installing: on top without taking focus, hidden while a
  // full-screen app is in front. Returns the Qt event loop's exit code.
  static int RunFirstTime();

 private:
  void Go(int page);

  QStackedWidget* pages_ = nullptr;
  QWidget* dots_ = nullptr;
  QWidget* turn_ = nullptr;
  QPushButton* back_ = nullptr;
  QPushButton* next_ = nullptr;
  QPushButton* skip_ = nullptr;
};

}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_WELCOME_DIALOG_H_
