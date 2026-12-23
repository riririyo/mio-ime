// What the settings window needs from files that do not build with the
// system's abseil.
#include <cstdio>
#include <cstdlib>
#include <fstream>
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
std::unique_ptr<std::istream> ConfigFileStream::Open(absl::string_view, std::ios_base::openmode) { return nullptr; }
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
