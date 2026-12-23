// Pictures of the other windows of mozc_tool, real sources with stand-ins:
//   tools_preview OUT_DIR NAME [dark]
// NAME: dictionary find import word quick admin post error keymap roman
//       bindkey bindmode external
#include <QApplication>
#include <QDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QStyleFactory>
#include <QTableWidget>
#include <QTimer>
#include <QTranslator>
#include <unistd.h>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include "../preview_palette.h"
#include "base/config_file_stream.h"
#include "base/util.h"
#include "config/config_handler.h"
#include "config/external_dictionary_config.h"
#include "data_manager/pos_list_provider.h"
#include "dictionary/user_dictionary_storage.h"
#include "dictionary/user_dictionary_util.h"
#include "dictionary/user_pos.h"
#include "fake_client.h"
#include "gui/administration_dialog/administration_dialog.h"
#include "gui/base/setup_util.h"
#include "gui/base/external_dictionary_settings_dialog.h"
#include "gui/config_dialog/command_sequence_editor_dialog.h"
#include "gui/config_dialog/keybinding_editor.h"
#include "gui/config_dialog/keymap_editor.h"
#include "gui/config_dialog/roman_table_editor.h"
#include "absl/flags/declare.h"
#include "absl/flags/flag.h"
#include "gui/dictionary_cost_inspector/dictionary_cost_dialog.h"
#include "gui/dictionary_cost_inspector/query_client.h"
#include "gui/dictionary_tool/dictionary_tool.h"
#include "gui/dictionary_tool/import_dialog.h"
#include "gui/error_message_dialog/error_message_dialog.h"
#include "gui/post_install_dialog/post_install_dialog.h"
#include "gui/word_register_dialog/word_register_dialog.h"

namespace mozc {
PosListProvider::PosListProvider() {
  pos_list_ = {"名詞", "短縮よみ", "サジェストのみ", "固有名詞", "人名", "姓", "名", "組織", "地名", "名詞サ変", "形容詞", "副詞", "顔文字", "記号"};
  pos_list_default_index_ = 0;
}
std::vector<std::string> PosListProvider::GetPosList() const { return pos_list_; }
int PosListProvider::GetPosListDefaultIndex() const { return pos_list_default_index_; }
namespace dictionary {
absl::string_view UserPos::GetStringPosType(user_dictionary::UserDictionary::PosType t) { static const PosListProvider p; static const auto l = p.GetPosList(); return l[t % l.size()]; }
user_dictionary::UserDictionary::PosType UserPos::ToPosType(absl::string_view) { return user_dictionary::UserDictionary::NOUN; }
}  // namespace dictionary
namespace user_dictionary {
bool IsValidReading(absl::string_view) { return true; }
bool SanitizeEntry(UserDictionary::Entry*) { return true; }
std::string NormalizeReading(absl::string_view s) { return std::string(s); }
}
// The dictionaries of the pictures: in memory only.
class ProcessMutex {};
UserDictionaryStorage::UserDictionaryStorage() {
  const struct { const char *key, *value, *note; } words[] = {{"かいぎしりょう", "会議資料", ""}, {"さっぽろしや", "札幌支社", "北一条"}, {"めあど", "taro.yamada@example.com", ""}, {"ほくだいまえ", "北大前", "待ち合わせ"}, {"じゅうしょ", "北海道札幌市中央区", ""}};
  auto* d = proto_.add_dictionaries();
  d->set_id(1);
  d->set_name("ユーザー辞書 1");
  for (const auto& w : words) { auto* e = d->add_entries(); e->set_key(w.key); e->set_value(w.value); e->set_comment(w.note); e->set_pos(user_dictionary::UserDictionary::NOUN); }
  d = proto_.add_dictionaries();
  d->set_id(2);
  d->set_name("仕事");
}
UserDictionaryStorage::~UserDictionaryStorage() = default;
absl::Status UserDictionaryStorage::Exists() const { return absl::OkStatus(); }
absl::Status UserDictionaryStorage::Load() { return absl::OkStatus(); }
absl::Status UserDictionaryStorage::Save() const { return absl::OkStatus(); }
bool UserDictionaryStorage::Lock() { return true; }
bool UserDictionaryStorage::UnLock() { return true; }
UserDictionaryStorage::UserDictionary* UserDictionaryStorage::GetUserDictionary(uint64_t id) { for (auto& d : *proto_.mutable_dictionaries()) if (d.id() == id) return &d; return nullptr; }
bool Util::ChopReturns(std::string* s) { const size_t n = s->size(); while (!s->empty() && (s->back() == '\n' || s->back() == '\r')) s->pop_back(); return s->size() != n; }
void Util::LowerString(std::string* s) { for (char& c : *s) c = std::tolower(static_cast<unsigned char>(c)); }
char32_t Util::Utf8ToCodepoint(const char* b, const char*, size_t* n) { *n = 1; return static_cast<unsigned char>(*b); }
std::string ConfigFileStream::GetFileName(absl::string_view) { return ""; }
size_t UserDictionaryStorage::max_dictionary_size() { return 100; }
size_t UserDictionaryStorage::max_entry_size() { return 1000000; }
absl::Status UserDictionaryStorage::DeleteDictionary(uint64_t) { return absl::OkStatus(); }
absl::Status UserDictionaryStorage::RenameDictionary(uint64_t, absl::string_view) { return absl::OkStatus(); }
absl::Status UserDictionaryStorage::ExportDictionary(uint64_t, absl::string_view) const { return absl::OkStatus(); }
absl::StatusOr<uint64_t> UserDictionaryStorage::CreateDictionary(absl::string_view name) { auto* d = proto_.add_dictionaries(); d->set_id(proto_.dictionaries_size()); d->set_name(std::string(name)); return d->id(); }
absl::string_view Util::StripUtf8Bom(absl::string_view s) { return s; }
namespace gui {
SetupUtil::SetupUtil() {}
bool SetupUtil::LockUserDictionary() { return true; }
void SetupUtil::SetDefaultProperty(uint32_t) {}
}
}  // namespace mozc

namespace mozc::config { Config::SessionKeymap ConfigHandler::GetDefaultKeyMap() { return Config::MSIME; } }

namespace mozc { bool Util::IsValidUtf8(absl::string_view) { return true; } }
namespace mozc::gui::cost_inspector {
QueryOutcome QueryRunningMozkey(absl::string_view, uint32_t, absl::Duration) {
  QueryOutcome o;
  o.status = getenv("MIO_ERROR") ? QueryStatus::kServerUnavailable : QueryStatus::kOk;
  for (const auto& [w, c] : {std::pair{"橋", 4210}, {"端", 5120}, {"箸", 5383}, {"HASHI", 9000}}) {
    auto* e = o.result.add_entries(); e->set_reading("はし"); e->set_value(w); e->set_cost(c); e->set_source(c == 9000 ? commands::DictionaryCostEntry::USER : commands::DictionaryCostEntry::SYSTEM);
  }
  return o;
}
}  // namespace mozc::gui::cost_inspector

ABSL_DECLARE_FLAG(std::string, error_type);

#include "checks.h"

int main(int argc, char** argv) {
  const QString out = QString::fromUtf8(argv[1]);
  const std::string name = argc > 2 ? argv[2] : "dictionary";
  const bool dark = argc > 3 && std::string(argv[3]) == "dark";
  QApplication::setStyle(QStyleFactory::create("fusion"));
  QApplication app(argc, argv);
  PreviewPalette(&app, dark);
  for (const char* f : {"base/tr", "config_dialog/keymap", "post_install_dialog/post_install_dialog"}) {
    auto* t = new QTranslator(&app);
    if (t->load(QStringLiteral(MIO_SRC "/gui/") + f + "_ja.qm")) app.installTranslator(t);
  }
  if (name == "check") _exit(RunChecks());
  int n = 0;
  const auto shoot = [&] {
    for (QWidget* w : QApplication::topLevelWidgets()) {
      if (!w->isVisible() || w->width() < 40) continue;
      w->grab().save(QString("%1/%2%3%4.png").arg(out, name.c_str()).arg(n++ ? QString::number(n) : QString()).arg(dark ? "-dark" : ""));
      std::printf("%s %dx%d %s\n", name.c_str(), w->width(), w->height(), qPrintable(w->windowTitle()));
    }
    std::fflush(stdout);
    _exit(0);
  };
  // NAME press TEXT...: the window behind these buttons and menu items.
  if (argc > 4 && std::string(argv[3]) == "press") {
    for (int i = 4; i < argc; ++i) QTimer::singleShot(200 * (i - 3), [&, i] {
      const QString text = QString::fromUtf8(argv[i]);
      if (text == "dark") return PreviewPalette(&app, true);
      for (QWidget* top : QApplication::topLevelWidgets()) {
        if (QApplication::activeModalWidget() && top != QApplication::activeModalWidget()) continue;
        for (auto* b : top->findChildren<QAbstractButton*>()) if (b->text() == text) return b->click();
        for (auto* a : top->findChildren<QAction*>()) if (a->text() == text) return a->trigger();
      }
      std::printf("nothing says %s\n", argv[i]);
    });
    QTimer::singleShot(200 * (argc - 2), [&] {
      QWidget* top = QApplication::activeModalWidget();
      if (top == nullptr) for (QWidget* w : QApplication::topLevelWidgets()) if (w->isVisible()) top = w;
      top->grab().save(QString("%1/press-%2.png").arg(out, name.c_str()));
      std::printf("%s\n", qPrintable(top->windowTitle()));
      std::fflush(stdout);
      _exit(0);
    });
  } else
  // NAME walk: what Tab comes to, one after the other.
  if (argc > 3 && std::string(argv[3]) == "walk") {
    QTimer::singleShot(400, [&] {
      QWidget* top = QApplication::activeModalWidget() ? QApplication::activeModalWidget() : QApplication::activeWindow();
      if (top == nullptr) for (QWidget* w : QApplication::topLevelWidgets()) if (w->isVisible()) top = w;
      top->activateWindow();
      const auto name_of = [](QWidget* w) {
        if (w == nullptr) return QString("-");
        QString t = w->accessibleName();
        if (t.isEmpty()) if (auto* b = qobject_cast<QAbstractButton*>(w)) t = b->text();
        if (t.isEmpty()) for (auto* l : w->window()->findChildren<QLabel*>()) if (l->buddy() == w) t = l->text();
        return QString("%1[%2]").arg(w->metaObject()->className(), t.isEmpty() ? "NO NAME" : t);
      };
      QStringList seen;
      seen << name_of(QApplication::focusWidget());
      for (int i = 0; i < 30; ++i) {
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier, "\t");
        QWidget* f = QApplication::focusWidget();
        QApplication::sendEvent(f ? f : top, &down);
        const QString now = name_of(QApplication::focusWidget());
        if (seen.contains(now) && i > 2) { seen << "(again " + now + ")"; break; }
        seen << now;
      }
      std::printf("%s: %s\n", name.c_str(), qPrintable(seen.join(" > ")));
      std::fflush(stdout);
      _exit(0);
    });
  } else
  QTimer::singleShot(400, shoot);
  using namespace mozc::gui;
  if (name == "dictionary" || name == "find" || name == "import") {
    auto* d = new DictionaryTool;
    d->show();
    if (name == "find") d->findChild<QLineEdit*>()->setText(QStringLiteral("さっぽろ"));
    if (name == "import") d->findChild<ImportDialog*>()->ExecInCreateMode();
  } else if (name == "word" || name == "quick") {
    if (name == "quick") qputenv("RUN_WITH_YOU_QUICK_WORD", "1");
    (new WordRegisterDialog)->show();
  } else if (name == "admin") {
    (new AdministrationDialog)->show();
  } else if (name == "post") {
    (new PostInstallDialog)->show();
  } else if (name == "error") {
    absl::SetFlag(&FLAGS_error_type, "server_timeout");
    ErrorMessageDialog::Show();
  } else if (name == "keymap") {
    std::string t;
    KeyMapEditorDialog::Show(nullptr, "status\tkey\tcommand\nComposition\tCtrl a\tMoveCursorToBeginning\nComposition\tBackspace\tBackspace\nConversion\tEnter\tCommit\nPrecomposition\tCtrl Space\tToggle\n", &t);
  } else if (name == "roman") {
    std::string t, id;
    mozc::config::Config c;
    { auto* e = c.add_user_roman_table_presets(); e->set_id("x1"); e->set_name("ゲーム用"); e->set_table("a\tあ\n"); }
    RomanTableEditorDialog::Show(nullptr, "a\tあ\ni\tい\nkya\tきゃ\nkk\tっ\tk\n", "", &c, &t, &id);
  } else if (name == "bindkey") {
    (new KeyBindingEditor(nullptr, nullptr))->show();
  } else if (name == "bindmode") {
    auto* d = new CommandSequenceEditorDialog({"Commit", "Convert", "Cancel"}, {{"Commit", "確定"}, {"Convert", "変換"}, {"Cancel", "キャンセル"}});
    d->SetCommandSequence("Convert|Commit");
    d->show();
  } else if (name == "cost") {
    auto* d = new cost_inspector::DictionaryCostDialog;
    d->findChild<QLineEdit*>()->setText(QStringLiteral("はし"));
    d->show();
    d->findChild<QPushButton*>()->click();
  } else if (name == "external") {
    bool on = true;
    auto sources = mozc::config::GetExternalDictionarySources(mozc::config::Config());
    if (argc > 3) for (const char* f : {"/etc/hostname", "C:/仕事/製品一覧.tsv"}) sources.emplace_back().set_path(f);
    ExternalDictionarySettingsDialog::Edit(nullptr, &on, &sources);
  }
  return app.exec();
}
