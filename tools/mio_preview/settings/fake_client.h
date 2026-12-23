// The converter connection of the previews: keeps the settings in memory.
#ifndef MIO_PREVIEW_FAKE_CLIENT_H_
#define MIO_PREVIEW_FAKE_CLIENT_H_
#include <memory>
#include "client/client.h"
#include "client/client_interface.h"
namespace mozc::client {
// What a new installation starts with (ApplyMozkeyProductDefaults).
config::Config& Stored() {
  static auto* c = [] {
    auto* n = new config::Config;
    n->set_session_keymap(config::Config::MSIME);
    n->set_use_live_conversion(true);
    for (const auto& w : {std::pair{"github", "GitHub"}, {"iphone", "iPhone"}, {"javascript", "JavaScript"}}) {
      auto* e = n->add_english_input_exceptions(); e->set_input(w.first); e->set_preferred(w.second); e->set_enabled(true);
    }
    n->set_show_live_conversion_ruby_window(true);
    n->set_show_candidate_window_on_initial_conversion(true);
    n->set_use_zenz_live_correction(true);
    n->set_use_zenz_feedback_recording(true);
    n->set_use_zenz_feedback_reuse(true);
    n->set_use_zenz_mozc_history_learning(true);
    n->set_use_zenz_auto_block_rejected_correction(true);
    n->set_use_zenz_live_correction_right_context(true);
    n->set_use_realtime_conversion(false);
    n->set_suggestions_size(5);
    n->set_use_custom_preedit_underline_color(true);
    n->set_preedit_underline_color(0x30dcc8);
    n->set_use_custom_preedit_target_underline_color(true);
    n->set_preedit_target_underline_color(0xc1a5ab);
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
#endif
