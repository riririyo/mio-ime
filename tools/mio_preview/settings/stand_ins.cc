// What the settings window needs from files that do not build with the
// system's abseil.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "base/file_util.h"
#include "base/system_util.h"
#include "base/util.h"
#include "base/vlog.h"
#include "config/config_handler.h"
namespace mozc {
absl::StatusOr<std::string> FileUtil::GetContents(absl::string_view p, std::ios_base::openmode) { std::ifstream f(std::string(p), std::ios::binary); if (!f) return absl::NotFoundError(""); std::stringstream s; s << f.rdbuf(); return s.str(); }
absl::Status FileUtil::SetContents(absl::string_view p, absl::string_view c, std::ios_base::openmode) { std::ofstream(std::string(p), std::ios::binary) << c; return absl::OkStatus(); }
absl::Status FileUtil::UnlinkIfExists(absl::string_view p) { remove(std::string(p).c_str()); return absl::OkStatus(); }
absl::Status FileUtil::FileExists(absl::string_view p) { return std::ifstream(std::string(p)) ? absl::OkStatus() : absl::NotFoundError(""); }
absl::Status FileUtil::AtomicRename(absl::string_view a, absl::string_view b) { rename(std::string(a).c_str(), std::string(b).c_str()); return absl::OkStatus(); }
std::string FileUtil::JoinPath(absl::Span<const absl::string_view> v) { std::string s; for (auto x : v) { if (!s.empty()) s += "/"; s += std::string(x); } return s; }
}  // namespace mozc
#include "renderer/renderer_style_handler.h"
namespace mozc::renderer {
void RendererStyleHandler::GetDefaultRendererStyle(RendererStyle*) {}
void RendererStyleHandler::ApplyCandidateWindowTheme(bool, RendererStyle*) {}
void RendererStyleHandler::ApplyCandidateWindowSize(uint32_t, RendererStyle*) {}
void RendererStyleHandler::ApplyCandidateRubyFont(const std::string&, RendererStyle*) {}
}
#include "base/config_file_stream.h"
#include "base/process.h"
#include "gui/config_dialog/combobox_delegate.h"
#include "config/roman_table_presets.h"
#include "session/first_run_welcome.h"
#include "base/version.h"
namespace mozc {
std::string Version::GetMozkeyReleaseVersion() { return "1.2.23"; }
namespace internal { int GetVLogLevel() { return 0; } }
size_t Util::CharsLen(absl::string_view s) { size_t n = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n; return n; }
// The tables that come with mio (system://ms-ime.tsv, romanji-hiragana.tsv).
std::unique_ptr<std::istream> ConfigFileStream::Open(absl::string_view name, std::ios_base::openmode) {
  const std::string file = std::string(name.substr(name.rfind('/') + 1));
  for (const char* dir : {"/data/keymap/", "/data/preedit/"}) {
    auto f = std::make_unique<std::ifstream>(MIO_SRC + (dir + file));
    if (*f) return f;
  }
  return nullptr;
}
bool Process::OpenBrowser(absl::string_view) { return true; }
bool Process::SpawnMozcProcess(absl::string_view, absl::string_view, size_t*) { return true; }
namespace session { bool FirstRunWelcome::MarkShown() { return true; } }
namespace config {
Config ConfigHandler::GetProductDefaultConfig() { return Config(); }
void ConfigHandler::GetDefaultConfig(Config* c) {
  const struct { const char* g; int p, v; } k[] = {{"ア",1,1},{"A",1,0},{"0",1,0},{"(){}[]",1,0},{".,",1,0},{"。、",1,1},{"・「」",1,0},{"\"'",1,0},{":;",1,0},{"#%&@$^_|`\\",1,0},{"~",1,0},{"<>=+-/*",1,0},{"?!",1,0}};
  for (const auto& x : k) { auto* r = c->add_character_form_rules(); r->set_group(x.g); r->set_preedit_character_form((Config::CharacterForm)x.p); r->set_conversion_character_form((Config::CharacterForm)x.v); }
}
bool ConfigHandler::RequiresDisplayRefresh(const Config&, const Config&) { return false; }
absl::string_view ResolveRomanTablePreset(const Config&, absl::string_view) { return ""; }
}
}  // namespace mozc
namespace mozc {
absl::Status FileUtil::CreateDirectory(absl::string_view) { return absl::OkStatus(); }
absl::Status FileUtil::DirectoryExists(absl::string_view) { return absl::OkStatus(); }
namespace config { const std::vector<Config::EnglishInputException>& ConfigHandler::RecommendedEnglishInputExceptions() { static const auto* v = new std::vector<Config::EnglishInputException>; return *v; } }
}
// The records of corrections: in memory, with a few to look at.
#include "session/zenz_feedback_store.h"
namespace mozc::session {
namespace {
std::vector<ZenzFeedbackEntry>& Records() {
  const auto e = [](const char* k, const char* v, int a, int r, const char* why, bool hard, bool blocked, bool off) {
    ZenzFeedbackEntry x; x.key = k; x.value = v; x.accepted_count = a; x.rejected_count = r; x.reason = why; x.hard_rejected = hard; x.auto_blocked = blocked; x.reuse_excluded = off; return x; };
  static auto* all = new std::vector<ZenzFeedbackEntry>{
      e("きょうのかいぎはさんじからです", "今日の会議は3時からです", 6, 0, "feedback_preferred", false, false, false),
      e("しりょうをついかしました", "資料を追加しました", 3, 1, "feedback_preferred", false, false, false),
      e("きしゃがきしゃできしゃした", "記者が汽車で帰社した", 1, 4, "feedback_reject_count_dominant", false, false, false),
      e("こうえんでこうえんをきく", "公園で講演を聞く", 0, 5, "feedback_auto_blocked", false, true, false),
      e("はしをわたるまえにかくにん", "箸を渡る前に確認", 0, 1, "feedback_hard_rejected", true, false, false),
      e("かいとう", "解凍", 2, 0, "feedback_neutral", false, false, true)};
  return *all;
}
}  // namespace
std::vector<ZenzFeedbackEntry> ZenzFeedbackStore::ListEntries(const ZenzFeedbackReusePolicy&) const { return getenv("MIO_EMPTY") ? std::vector<ZenzFeedbackEntry>() : Records(); }
bool ZenzFeedbackStore::ExportToFile(absl::string_view) const { return true; }
bool ZenzFeedbackStore::ImportFromFile(absl::string_view, ZenzFeedbackImportMode) { return true; }
bool ZenzFeedbackStore::DeleteEntry(absl::string_view k, absl::string_view, absl::string_view) { std::erase_if(Records(), [&](auto& e) { return e.key == k; }); return true; }
bool ZenzFeedbackStore::ClearAll() { Records().clear(); return true; }
bool ZenzFeedbackStore::RecordManualBlock(absl::string_view k, absl::string_view, absl::string_view) { for (auto& e : Records()) if (e.key == k) e.hard_rejected = true; return true; }
}  // namespace mozc::session
