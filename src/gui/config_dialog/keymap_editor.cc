// Copyright 2010-2021, Google Inc.
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//     * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//     * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//     * Neither the name of Google Inc. nor the names of its
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "gui/config_dialog/keymap_editor.h"

#include <QMenu>
#include <QHeaderView>
#include <QtGui>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/flat_hash_set.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/ascii.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "base/config_file_stream.h"
#include "base/util.h"
#include "base/vlog.h"
#include "composer/key_event_util.h"
#include "composer/key_parser.h"
#include "gui/base/table_util.h"
#include "gui/config_dialog/combobox_delegate.h"
#include "gui/config_dialog/generic_table_editor.h"
#include "gui/config_dialog/keybinding_editor_delegate.h"
#include "gui/config_dialog/mio_widgets.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "session/keymap.h"

#if defined(__ANDROID__) || defined(__wasm__)
#error "This platform is not supported."
#endif  // __ANDROID__ || __wasm__

namespace mozc {
namespace gui {
namespace {

struct ReadyKeyMap {
  config::Config::SessionKeymap keymap;
  const char *name;
};

constexpr ReadyKeyMap kKeyMaps[] = {
    {config::Config::MSIME, "Microsoft IME"},
    {config::Config::ATOK, "ATOK"},
    {config::Config::KOTOERI, "ことえり"},
};

constexpr absl::string_view kKeyMapStatus[] = {
    "DirectInput", "Precomposition", "Composition",
    "Conversion", "LiveConversion", "ZenzConversion", "Suggestion",
    "Prediction",
};

constexpr char kInsertCharacterCommand[] = "InsertCharacter";
constexpr char kDirectMode[] = "DirectInput";
constexpr char kReportBugCommand[] = "ReportBug";
// Old command name
constexpr char kEditInsertCommand[] = "EditInsert";

#if defined(__APPLE__)
constexpr char kIMEOnCommand[] = "IMEOn";
constexpr char kIMEOffCommand[] = "IMEOff";
#endif  // __APPLE__

std::vector<std::string> SplitCommandSequenceForEditor(
    const std::string& command_sequence) {
  std::vector<std::string> result;

  for (absl::string_view token :
       absl::StrSplit(command_sequence, '|', absl::SkipEmpty())) {
    token = absl::StripAsciiWhitespace(token);
    if (!token.empty()) {
      result.push_back(std::string(token));
    }
  }

  return result;
}

QString DisplayCommandSequenceForEditor(
    const std::string& command_sequence,
    const absl::flat_hash_map<std::string, std::string>&
        localized_command_map) {
  QStringList display_commands;

  for (const std::string& raw_command :
       SplitCommandSequenceForEditor(command_sequence)) {
    const auto it = localized_command_map.find(raw_command);
    if (raw_command.starts_with("Delay(") && raw_command.ends_with(")")) {
      display_commands << QStringLiteral("%1 ミリ秒待つ").arg(
          QString::fromStdString(raw_command.substr(6, raw_command.size() - 7)));
    } else {
      display_commands << QString::fromStdString(
          it != localized_command_map.end() ? it->second : raw_command);
    }
  }

  return display_commands.join(QString::fromUtf8(" → "));
}

}  // namespace

// Keymap validator for deciding that input is configurable
class KeyMapEditorDialog::KeyMapValidator {
 public:
  KeyMapValidator() {
    invisible_commands_.insert(kInsertCharacterCommand);
    invisible_commands_.insert(kReportBugCommand);
    // Old command name.
    invisible_commands_.insert(kEditInsertCommand);
#if defined(__APPLE__)
    // On Mac, we cannot customize keybindings for IME ON/OFF
    // So we do not show them.
    // TODO(toshiyuki): remove them after implementing IME ON/OFF for Mac
    invisible_commands_.insert(kIMEOnCommand);
    invisible_commands_.insert(kIMEOffCommand);
#endif  // __APPLE__

    invisible_modifiers_.insert(mozc::commands::KeyEvent::KEY_DOWN);
    invisible_modifiers_.insert(mozc::commands::KeyEvent::KEY_UP);

    invisible_key_events_.insert(mozc::commands::KeyEvent::KANJI);
    invisible_key_events_.insert(mozc::commands::KeyEvent::ON);
    invisible_key_events_.insert(mozc::commands::KeyEvent::OFF);
    invisible_key_events_.insert(mozc::commands::KeyEvent::TEXT_INPUT);
  }

  bool IsVisibleKey(const absl::string_view key) {
    mozc::commands::KeyEvent key_event;
    const bool parse_success = mozc::KeyParser::ParseKey(key, &key_event);
    if (!parse_success) {
      MOZC_VLOG(3) << "key parse failed";
      return false;
    }
    for (size_t i = 0; i < key_event.modifier_keys_size(); ++i) {
      if (invisible_modifiers_.find(key_event.modifier_keys(i)) !=
          invisible_modifiers_.end()) {
        MOZC_VLOG(3) << "invisible modifiers: " << key_event.modifier_keys(i);
        return false;
      }
    }
    if (key_event.has_special_key() &&
        (invisible_key_events_.find(key_event.special_key()) !=
         invisible_key_events_.end())) {
      MOZC_VLOG(3) << "invisible special key: " << key_event.special_key();
      return false;
    }
    return true;
  }

  bool IsVisibleStatus(const absl::string_view status) {
    // no validation for now.
    return true;
  }

  bool IsVisibleCommand(const absl::string_view command) {
    if (invisible_commands_.contains(command)) {
      MOZC_VLOG(3) << "invisible command: " << command;
      return false;
    }
    return true;
  }

  bool IsVisibleCommandSequence(const std::string& command_sequence) {
    const std::vector<std::string> commands =
        SplitCommandSequenceForEditor(command_sequence);
    if (commands.empty()) {
      return false;
    }

    for (const std::string& command : commands) {
      if (!IsVisibleCommand(command)) {
        return false;
      }
    }

    return true;
  }

  // Returns true if the key map entry is valid
  // invalid keymaps are not exported/imported.
  bool IsValidEntry(absl::Span<const std::string> fields) {
    if (fields.size() < 3) {
      return false;
    }

#ifdef NDEBUG
    for (const std::string& command :
         SplitCommandSequenceForEditor(fields[2])) {
      if (command == kReportBugCommand) {
        return false;
      }
    }
#endif  // NDEBUG
    return true;
  }

  // Returns true if the key map entry is configurable and
  // we want to show them.
  bool IsVisibleEntry(absl::Span<const std::string> fields) {
    if (fields.size() < 3) {
      return false;
    }
    const std::string &key = fields[1];
    const std::string &command = fields[2];
    if (!IsVisibleKey(key)) {
      return false;
    }
    if (!IsVisibleCommandSequence(command)) {
      return false;
    }

    return true;
  }

 private:
  absl::flat_hash_set<uint32_t> invisible_modifiers_;
  absl::flat_hash_set<uint32_t> invisible_key_events_;
  absl::flat_hash_set<std::string> invisible_commands_;
};

namespace {

class KeyMapTableLoader {
 public:
  explicit KeyMapTableLoader(KeyMapEditorDialog::KeyMapValidator &validator) {
    absl::flat_hash_set<std::string> commands;

    // get all command names
    absl::flat_hash_set<std::string> command_names;
    mozc::keymap::KeyMapManager manager;
    manager.AppendAvailableCommandNameDirect(command_names);
    manager.AppendAvailableCommandNamePrecomposition(command_names);
    manager.AppendAvailableCommandNameComposition(command_names);
    manager.AppendAvailableCommandNameConversion(command_names);
    manager.AppendAvailableCommandNameZeroQuerySuggestion(command_names);
    manager.AppendAvailableCommandNameSuggestion(command_names);
    manager.AppendAvailableCommandNamePrediction(command_names);
    for (auto it = std::make_move_iterator(command_names.begin());
         it != std::make_move_iterator(command_names.end()); ++it) {
      if (validator.IsVisibleCommand(*it)) {
        commands.insert(*it);  // implied move
      }
    }
    for (const std::string &command : commands) {
      commands_ << QString::fromStdString(command);
    }
    commands_ << QStringLiteral("Delay");

    for (const absl::string_view status : kKeyMapStatus) {
      status_ << QString::fromUtf8(status.data(), status.size());
    }
  }

  const QStringList &status() { return status_; }
  const QStringList &commands() { return commands_; }

 private:
  QStringList status_;
  QStringList commands_;
};

}  // namespace

KeyMapEditorDialog::KeyMapEditorDialog(QWidget *parent)
    : GenericTableEditorDialog(parent, 3, QStringLiteral("キー設定")),
      status_delegate_(std::make_unique<ComboBoxDelegate>()),
      command_sequence_delegate_(std::make_unique<CommandSequenceDelegate>()),
      keybinding_delegate_(std::make_unique<KeyBindingEditorDelegate>()),
      validator_(std::make_unique<KeyMapValidator>()) {
  QMenu *menu = mutable_edit_menu();
  QMenu *presets = menu->addMenu(QStringLiteral("用意されたキー設定にする"));
  for (const auto &preset : kKeyMaps) {
    connect(presets->addAction(QString::fromUtf8(preset.name)),
            &QAction::triggered, this,
            [this, &preset]() { Replace(&preset.keymap); });
  }
  connect(menu->addAction(QStringLiteral("ファイルから読み込む…")),
          &QAction::triggered, this, [this]() { Replace(nullptr); });
  connect(menu->addAction(QStringLiteral("ファイルに書き出す…")),
          &QAction::triggered, this, [this]() { Export(); });

  mutable_table_widget()->setColumnWidth(0, 170);
  mutable_table_widget()->setColumnWidth(1, 190);

  KeyMapTableLoader loader(*validator_);

  // Generate i18n status list
  const QStringList &statuses = loader.status();
  QStringList i18n_statuses;
  for (size_t i = 0; i < statuses.size(); ++i) {
    const QString i18n_status = tr(statuses[i].toStdString().data());
    i18n_statuses.append(i18n_status);
    normalized_status_map_.insert(
        std::make_pair(i18n_status.toStdString(), statuses[i].toStdString()));
  }
  status_delegate_->SetItemList(i18n_statuses);

  // Generate i18n command list.
  const QStringList &commands = loader.commands();
  QStringList raw_commands;
  QHash<QString, QString> raw_to_display_commands;

  for (size_t i = 0; i < commands.size(); ++i) {
    const QString raw_command = commands[i];
    const QString i18n_command =
        raw_command == QLatin1String("Delay")
            ? QStringLiteral("待つ")
            : tr(raw_command.toStdString().data());

    raw_commands.append(raw_command);
    raw_to_display_commands.insert(raw_command, i18n_command);

    normalized_command_map_.insert(
        std::make_pair(i18n_command.toStdString(), raw_command.toStdString()));
    localized_command_map_.insert(
        std::make_pair(raw_command.toStdString(), i18n_command.toStdString()));
  }

  raw_commands.sort();
  command_sequence_delegate_->SetCommandList(raw_commands,
                                             raw_to_display_commands);

  mutable_table_widget()->setItemDelegateForColumn(0, status_delegate_.get());
  mutable_table_widget()->setItemDelegateForColumn(1,
                                                   keybinding_delegate_.get());
  mutable_table_widget()->setItemDelegateForColumn(
      2, command_sequence_delegate_.get());

  CHECK(mutable_table_widget());
  CHECK_EQ(mutable_table_widget()->columnCount(), 3);
  QStringList headers;
  headers << QStringLiteral("状態") << QStringLiteral("キー")
          << QStringLiteral("操作");
  mutable_table_widget()->setHorizontalHeaderLabels(headers);

  mio::DressWindow(this, QStringLiteral("このキー設定を使う"));
  resize(720, 560);

  UpdateMenuStatus();
}

KeyMapEditorDialog::~KeyMapEditorDialog() = default;

bool KeyMapEditorDialog::LoadFromStream(std::istream *is) {
  if (is == nullptr) {
    return false;
  }

  std::string line;
  if (!std::getline(*is, line)) {  // must have 1st line
    return false;
  }

  int row = 0;
  mutable_table_widget()->setRowCount(0);
  mutable_table_widget()->verticalHeader()->hide();

  invisible_keymap_table_.clear();
  direct_mode_commands_.clear();
  while (std::getline(*is, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    Util::ChopReturns(&line);

    std::vector<std::string> fields =
        absl::StrSplit(line, '\t', absl::SkipEmpty());
    if (fields.size() < 3) {
      MOZC_VLOG(3) << "field size < 3";
      continue;
    }

    const std::string &status = fields[0];
    const std::string &key = fields[1];
    const std::string &command = fields[2];

    // don't accept invalid keymap entries.
    if (!validator_->IsValidEntry(fields)) {
      MOZC_VLOG(3) << "invalid entry.";
      continue;
    }

    // don't show invisible (not configurable) keymap entries.
    if (!validator_->IsVisibleEntry(fields)) {
      MOZC_VLOG(3) << "invalid entry to show. add to invisible_keymap_table_";
      absl::StrAppend(&invisible_keymap_table_, status, "\t", key, "\t",
                      command, "\n");
      continue;
    }

    if (status == kDirectMode) {
      direct_mode_commands_.insert(key);
    }

    QTableWidgetItem *status_item = new QTableWidgetItem(tr(status.c_str()));
    QTableWidgetItem *key_item =
        new QTableWidgetItem(QString::fromStdString(key));
    QTableWidgetItem *command_item = new QTableWidgetItem(
        DisplayCommandSequenceForEditor(command, localized_command_map_));
    command_item->setData(Qt::UserRole, QString::fromStdString(command));

    mutable_table_widget()->insertRow(row);
    mutable_table_widget()->setItem(row, 0, status_item);
    mutable_table_widget()->setItem(row, 1, key_item);
    mutable_table_widget()->setItem(row, 2, command_item);
    ++row;
  }

  UpdateMenuStatus();

  return true;
}

bool KeyMapEditorDialog::Update() {
  if (mutable_table_widget()->rowCount() == 0) {
    mio::Say(this, windowTitle(),
             QStringLiteral("キーが1つもありません。"));
    return false;
  }

  absl::flat_hash_set<std::string> new_direct_mode_commands;

  struct ValidatedBinding {
    std::string status;
    std::string key;
    std::string command;
    commands::KeyEvent key_event;
  };
  std::vector<ValidatedBinding> validated_bindings;

  std::string *keymap_table = mutable_table();

  *keymap_table = "status\tkey\tcommand\n";

  for (int i = 0; i < mutable_table_widget()->rowCount(); ++i) {
    const std::string &i18n_status =
        TableUtil::SafeGetItemText(mutable_table_widget(), i, 0).toStdString();
    const std::string &key =
        TableUtil::SafeGetItemText(mutable_table_widget(), i, 1).toStdString();
    std::string command;
    QTableWidgetItem *command_item = mutable_table_widget()->item(i, 2);
    if (command_item != nullptr &&
        command_item->data(Qt::UserRole).isValid() &&
        !command_item->data(Qt::UserRole).toString().isEmpty()) {
      command = command_item->data(Qt::UserRole).toString().toStdString();
    } else {
      const std::string i18n_command =
          TableUtil::SafeGetItemText(mutable_table_widget(), i, 2)
              .toStdString();

      const auto command_it = normalized_command_map_.find(i18n_command);
      if (command_it != normalized_command_map_.end()) {
        command = command_it->second;
      } else {
        command = i18n_command;
      }
    }

    const auto status_it = normalized_status_map_.find(i18n_status);
    if (status_it == normalized_status_map_.end()) {
      LOG(ERROR) << "Unsupported i18n status name: " << i18n_status;
      continue;
    }
    const std::string &status = status_it->second;

    if (!validator_->IsVisibleCommandSequence(command)) {
      LOG(ERROR) << "Unsupported command sequence: " << command;
      continue;
    }

    if (!validator_->IsVisibleKey(key)) {
      mio::Say(this, windowTitle(),
               QStringLiteral("「%1」はキーとして使えません。")
                   .arg(QString::fromStdString(key)));
      return false;
    }

    commands::KeyEvent parsed_key_event;
    if (!KeyParser::ParseKey(key, &parsed_key_event)) {
      mio::Say(this, windowTitle(),
               QStringLiteral("「%1」はキーとして使えません。")
                   .arg(QString::fromStdString(key)));
      return false;
    }

    for (const ValidatedBinding &existing : validated_bindings) {
      if (existing.status != status || existing.command == command) {
        continue;
      }
      if (!KeyEventUtil::KeyBindingPatternsOverlap(existing.key_event,
                                                   parsed_key_event)) {
        continue;
      }

      mio::Say(this, windowTitle(),
               QStringLiteral("「%1」と「%2」は同じキーで動くため、両方は"
                              "使えません。どちらかを消すか、左右のキーを"
                              "分けてください。")
                   .arg(QString::fromStdString(existing.key))
                   .arg(QString::fromStdString(key)));
      return false;
    }

    validated_bindings.push_back(
        ValidatedBinding{status, key, command, parsed_key_event});

    absl::StrAppend(keymap_table, status, "\t", key, "\t", command, "\n");

    if (status == kDirectMode) {
      new_direct_mode_commands.insert(key);
    }
  }
  absl::StrAppend(keymap_table, invisible_keymap_table_);

  if (new_direct_mode_commands != direct_mode_commands_) {
#if defined(_WIN32) || defined(__linux__)
    mio::Say(this, windowTitle(),
             QStringLiteral("「直接入力」のキーは、これから開くアプリで"
                            "使えるようになります。"));
#endif  // _WIN32 || __linux__
    direct_mode_commands_ = std::move(new_direct_mode_commands);
  }

  return true;
}

void KeyMapEditorDialog::Replace(const config::Config::SessionKeymap *keymap) {
  if (mutable_table_widget()->rowCount() > 0 &&
      !mio::Confirm(this, windowTitle(),
                    QStringLiteral("今の表と入れ替えますか？"), QString(),
                    QStringLiteral("入れ替える"))) {
    return;
  }
  if (keymap == nullptr) {
    Import();
    return;
  }
  std::unique_ptr<std::istream> ifs(ConfigFileStream::LegacyOpen(
      keymap::KeyMapManager::GetKeyMapFileName(*keymap)));
  CHECK(ifs.get() != nullptr);  // should never happen
  CHECK(LoadFromStream(ifs.get()));
}

// static
bool KeyMapEditorDialog::Show(QWidget *parent,
                              const std::string &current_keymap,
                              std::string *new_keymap) {
  KeyMapEditorDialog window(parent);
  window.LoadFromString(current_keymap);

  // open modal mode
  const bool result = (QDialog::Accepted == window.exec());
  new_keymap->clear();
  if (result) {
    *new_keymap = window.table();
  }
  return result;
}
}  // namespace gui
}  // namespace mozc
