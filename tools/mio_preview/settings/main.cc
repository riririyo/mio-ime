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
#include <QTabWidget>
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
#include "../preview_palette.h"

namespace mozc::client {
config::Config& Stored() { static auto* c = new config::Config; return *c; }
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
  if (ja.load(QStringLiteral(MIO_SRC "/gui/config_dialog/config_dialog_ja.qm"))) app.installTranslator(&ja);
  mozc::gui::ConfigDialog d;
  auto* tabs = d.findChild<QTabWidget*>("configDialogTabWidget");
  auto* area = d.findChild<QScrollArea*>("sakiyomiScrollArea");
  tabs->setCurrentWidget(area->parentWidget());
  if (size.isValid()) d.resize(size);
  d.show();
  if (show) return app.exec();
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
    d.grab().save(out + "/settings" + sfx + ".png");
    // The whole page in one picture, closed and with every part open.
    const auto page = [&](const QString& name) {
      for (int k = 0; k < 6; ++k) QApplication::processEvents();
      area->widget()->grab().save(out + "/" + name + sfx + ".png");
    };
    page("settings-page");
    for (auto* b : area->widget()->findChildren<QAbstractButton*>()) if (dynamic_cast<mozc::gui::mio::Chevron*>(b)) b->click();
    page("settings-open");
    for (auto* b : area->widget()->findChildren<QCheckBox*>()) if (b->accessibleName() == QStringLiteral("入力を助ける機能") || b->accessibleName() == QStringLiteral("コピー棚を使う")) b->click();
    page("settings-stopped");
    app.quit();
  });
  app.exec();
  std::fflush(nullptr);
  _exit(0);  // skips the static destructors of the left-out parts
}
