// Shows the real settings window (config_dialog.cc, real protobuf settings)
// with a stand-in for the converter, and saves pictures of the mio tab.
//   settings_preview OUT_DIR [dark] [WxH]     pictures
//   settings_preview --show [dark]            stays open (for xvfb / a person)
//   settings_preview --save                   turns every switch of the mio tab
//       once, presses 適用 and prints the setting that changed
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStyleFactory>
#include <QTimer>
#include <QTranslator>
#include <google/protobuf/text_format.h>
#include <unistd.h>
#include <functional>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include "client/client.h"
#include "client/client_interface.h"
#include "gui/config_dialog/config_dialog.h"
#include "gui/config_dialog/mio_widgets.h"
#include "gui/config_dialog/paste_learn_dialog.h"
#include "../preview_palette.h"

namespace mozc::client {
// What a new installation starts with (ApplyMozkeyProductDefaults).
config::Config& Stored() {
  static auto* c = [] {
    auto* n = new config::Config;
    n->set_session_keymap(config::Config::MSIME);
    n->set_use_live_conversion(true);
    n->set_show_live_conversion_ruby_window(true);
    n->set_show_candidate_window_on_initial_conversion(true);
    return n;
  }();
  return *c;
}
class Fake : public ClientInterface {
 public:
  void SetIPCClientFactory(IPCClientFactoryInterface*) override {}
  void SetServerLauncher(std::unique_ptr<ServerLauncherInterface>) override {}
  bool IsValidRunLevel() const override { return true; }
  bool EnsureConnection() override { return true; }
  bool EnsureSession() override { return true; }
  bool CheckVersionOrRestartServer() override { return true; }
  bool SendKeyWithContext(const commands::KeyEvent&, const commands::Context&, commands::Output*) override { return false; }
  bool TestSendKeyWithContext(const commands::KeyEvent&, const commands::Context&, commands::Output*) override { return false; }
  bool SendCommandWithContext(const commands::SessionCommand&, const commands::Context&, commands::Output*) override { return false; }
  bool IsDirectModeCommand(const commands::KeyEvent&) const override { return false; }
  bool GetConfig(config::Config* c) override { *c = Stored(); return true; }
  bool SetConfig(const config::Config& c) override { Stored() = c; return true; }
  commands::Output::ConfigUpdateResult CompareAndSetConfig(const config::Config&, const config::Config& n, config::Config* out) override { Stored() = n; if (out) *out = n; return commands::Output::CONFIG_UPDATE_SUCCESS; }
  bool ClearUserHistory() override { return true; }
  bool ClearUserPrediction() override { return true; }
  bool ClearUnusedUserPrediction() override { return true; }
  bool Shutdown() override { return true; }
  bool SyncData() override { return true; }
  bool Reload() override { return true; }
  bool Cleanup() override { return true; }
  void Reset() override {}
  bool PingServer() const override { return true; }
  bool NoOperation() override { return true; }
  void EnableCascadingWindow(bool) override {}
  void set_timeout(absl::Duration) override {}
  void set_suppress_error_dialog(bool) override {}
  void set_client_capability(const commands::Capability&) override {}
  bool LaunchTool(absl::string_view, absl::string_view) override { return true; }
  bool LaunchToolWithProtoBuf(const commands::Output&) override { return true; }
  bool OpenBrowser(absl::string_view) override { return true; }
};
std::unique_ptr<ClientInterface> ClientFactory::NewClient() { return std::make_unique<Fake>(); }
}  // namespace mozc::client

int main(int argc, char** argv) {
  bool dark = false, show = false;
  bool save = false;
  QString out;
  QSize size;
  for (int i = 1; i < argc; ++i) {
    const QString a = QString::fromUtf8(argv[i]);
    if (a == "dark") dark = true;
    else if (a == "--show") show = true;
    else if (a == "--save") save = true;
    else if (a.contains('x') && a.section('x', 0, 0).toInt() > 0) size = QSize(a.section('x', 0, 0).toInt(), a.section('x', 1, 1).toInt());
    else out = a;
  }
  QApplication::setStyle(QStyleFactory::create("fusion"));
  QApplication app(argc, argv);
  PreviewPalette(&app, dark);
  QTranslator ja;
  // MIO_EN: the words of a Windows that is not Japanese.
  if (!getenv("MIO_EN") && ja.load(QStringLiteral(MIO_SRC "/gui/config_dialog/config_dialog_ja.qm"))) app.installTranslator(&ja);
  mozc::gui::ConfigDialog d;
  // What only the Windows version shows and hides.
  for (const char* w : {"launchAdministrationDialogButton", "administrationLabel", "dictionaryPreloadingAndUACLabel", "IMEHotKeyDisabledCheckBox"}) d.findChild<QWidget*>(w)->show();
  d.findChild<QWidget*>("launchAdministrationDialogButton")->setEnabled(true);
  for (const char* w : {"miscStartupWidget", "miscLoggingWidget"}) d.findChild<QWidget*>(w)->hide();
  auto* area = d.findChild<QScrollArea*>("sakiyomiScrollArea");
  auto* nav = d.findChild<QWidget*>("nav");
  d.resize(size.isValid() ? size : QSize(920, 680));  // the size on a usual screen
  // MIO_WIDE: one page has a part of this width.
  if (const char* wide = getenv("MIO_WIDE")) {
    d.findChild<QWidget*>("conversionStatusAppearanceGroupBox")->setMinimumWidth(atoi(wide));
  }
  d.show();
  // MIO_PASTE: the small window behind 「文章を貼る…」.
  if (getenv("MIO_PASTE")) {
    d.hide();
    mozc::gui::PasteLearnDialog p(nullptr);
    if (show) _exit(p.exec());
    p.show();
    for (int k = 0; k < 6; ++k) QApplication::processEvents();
    p.grab().save(QString("%1/paste%2.png").arg(out).arg(dark ? "-dark" : ""));
    _exit(0);
  }
  // MIO_WIDTHS: how wide each page wants to be, and how wide it is.
  // Every list of fonts gets a long name, as on a PC with many fonts.
  if (getenv("MIO_WIDTHS")) {
    for (QComboBox* c : d.findChildren<QComboBox*>()) {
      if (c->count() > 20) c->addItem(QStringLiteral("Microsoft Sans Serif Extended Condensed Semibold Display Variable"));
    }
    for (int k = 0; k < 6; ++k) QApplication::processEvents();
    for (QAbstractButton* b : nav->findChildren<QAbstractButton*>()) {
      b->click();
      for (int k = 0; k < 6; ++k) QApplication::processEvents();
      for (QScrollArea* a : d.findChildren<QScrollArea*>()) {
        if (!a->isVisible() || a->widget() == nullptr) continue;
        std::printf("%-16s %-32s wants %d  shown %d  right edge %d of %d\n", qPrintable(b->text()), qPrintable(a->objectName()), a->widget()->minimumSizeHint().width(), a->viewport()->width(), a->mapTo(&d, QPoint(a->width(), 0)).x(), d.width());
      }
    }
    std::fflush(stdout);
    _exit(0);
  }
  if (const char* page = getenv("MIO_PAGE")) nav->findChildren<QAbstractButton*>()[atoi(page) - 1]->click();
  // Prints what gets the focus, for walking through with Tab.
  if (getenv("MIO_FOCUS")) QObject::connect(&app, &QApplication::focusChanged, [](QWidget*, QWidget* w) {
    if (w == nullptr) return;
    std::fprintf(stderr, "focus: %s %s [%s]\n", w->metaObject()->className(), qPrintable(w->objectName()), qPrintable(w->accessibleName()));
  });
  // MIO_SWITCH: the theme changes while the window is open.
  if (getenv("MIO_SWITCH")) QTimer::singleShot(2500, [&] { PreviewPalette(&app, !dark); });
  // The stand-ins leave some of the clean-up at the end out: go without it.
  if (show) _exit(app.exec());
  if (save) {
    QPushButton* apply = d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply);
    const auto lines = [] {
      std::string t; google::protobuf::TextFormat::PrintToString(mozc::client::Stored(), &t);
      return QString::fromStdString(t).split('\n', Qt::SkipEmptyParts);
    };
    const auto try_it = [&](const QString& name, const std::function<void()>& change) {
      const QStringList before = lines();
      change();
      const bool could = apply->isEnabled();
      apply->click();
      QStringList now = lines();
      for (const QString& l : before) now.removeOne(l);
      std::printf("%s -> %s%s\n", qPrintable(name), qPrintable(now.join(", ")), could ? "" : "  (適用 is off)");
    };
    try_it("(first)", [] {});
    for (auto* b : area->widget()->findChildren<QCheckBox*>()) {
      try_it(b->accessibleName() + (b->isEnabled() ? "" : " [off]"), [b] { b->toggle(); });
      try_it("   back", [b] { b->toggle(); });
    }
    for (auto* c : area->widget()->findChildren<QComboBox*>()) try_it("[" + c->accessibleName() + "] " + c->itemText(c->count() - 1), [c] { c->setCurrentIndex(c->count() - 1); });
    for (auto* c : area->widget()->findChildren<QSpinBox*>()) try_it("[" + c->accessibleName() + "] 7", [c] { c->setValue(7); });
    for (auto* c : area->widget()->findChildren<QLineEdit*>()) if (!qobject_cast<QSpinBox*>(c->parentWidget())) try_it("[" + c->accessibleName() + "] a.exe", [c] { c->setText("a.exe"); });
    std::fflush(nullptr);
    _exit(0);
  }
  const QString sfx = dark ? "-dark" : "";
  QTimer::singleShot(200, [&] {
    const auto settle = [] { for (int k = 0; k < 6; ++k) QApplication::processEvents(); };
    // Every page as the window shows it, then the pages of mio in full length
    // with everything open.
    int n = 0;
    const auto items = nav->findChildren<QAbstractButton*>();
    for (auto* item : items) {
      item->click();
      settle();
      d.grab().save(QString("%1/settings-%2%3.png").arg(out).arg(++n, 2, 10, QChar('0')).arg(sfx));
    }
    for (auto* b : area->widget()->findChildren<QAbstractButton*>()) if (dynamic_cast<mozc::gui::mio::Chevron*>(b)) b->click();
    n = 0;
    for (auto* item : items) {
      item->click();
      settle();
      ++n;
      for (auto* a : d.findChildren<QScrollArea*>()) {
        if (!a->isVisible() || a->widget() == nullptr || a->widget()->height() <= a->viewport()->height()) continue;
        a->widget()->grab().save(QString("%1/full-%2%3.png").arg(out).arg(n, 2, 10, QChar('0')).arg(sfx));
        break;
      }
    }
    app.quit();
  });
  app.exec();
  std::fflush(nullptr);
  _exit(0);  // skips the static destructors of the left-out parts
}
