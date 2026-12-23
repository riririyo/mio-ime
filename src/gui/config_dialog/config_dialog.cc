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

// Qt component of configure dialog for Mozc
#include "gui/config_dialog/config_dialog.h"

#include <QAbstractItemView>
#include <QAction>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QByteArray>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFont>
#include <QCheckBox>
#include <QClipboard>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <cstdlib>

#include <QLabel>
#include <QPainter>
#include <QPen>
#include <QPainterPath>
#include <QPaintEvent>
#include <QFontMetrics>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabBar>
#include <QTimer>
#include <QPlainTextEdit>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QVariant>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <istream>
#include <iterator>
#include <map>
#include <set>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <utility>

#ifdef _WIN32
#include <msctf.h>
#include <objbase.h>
#endif  // _WIN32

#include <QColor>
#include <QColorDialog>
#include <QScrollArea>
#include <QScrollBar>
#include <QPoint>
#include <QEvent>
#include <QScreen>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/string_view.h"
#include "base/config_file_stream.h"
#include "base/file_util.h"
#include "base/system_util.h"
#include "base/const.h"
#include "base/hash.h"
#include "base/process.h"
#include "base/sakiyomi_process_names.h"
#include "base/sakiyomi_urls.h"
#include "base/small_lm_model.h"
#include "client/client.h"
#include "composer/english_input_exceptions.h"
#include "config/config_handler.h"
#include "config/external_dictionary_config.h"
#include "config/roman_table_presets.h"
#include "gui/base/util.h"
#include "gui/base/external_dictionary_settings_dialog.h"
#include "gui/config_dialog/character_form_editor.h"
#include "gui/config_dialog/keymap_editor.h"
#include "gui/config_dialog/paste_learn_dialog.h"
#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"
#include "gui/config_dialog/monthly_recap_dialog.h"
#include "gui/config_dialog/typing_history_dialog.h"
#include "gui/config_dialog/roman_table_editor.h"
#include "protocol/config.pb.h"
#include "renderer/conversion_status_indicator.h"
#include "renderer/renderer_color_theme.h"
#include "renderer/renderer_style_handler.h"
#include "session/keymap.h"
#include "session/zenz_feedback_store.h"

#if defined(__ANDROID__) || defined(__wasm__)
#error "This platform is not supported."
#endif  // __ANDROID__ || __wasm__

#ifdef _WIN32
// clang-format off
#include <shellapi.h>
#include <windows.h>
// clang-format on

#include "base/run_level.h"
#include "gui/base/win_util.h"
#include "win32/base/imm_util.h"
#include "win32/copy_shelf/copy_shelf_ipc.h"
#endif  // _WIN32


namespace {
template <typename T>
void Connect(const QList<T *> &objects, const char *signal,
             const QObject *receiver, const char *slot) {
  for (typename QList<T *>::const_iterator itr = objects.begin();
       itr != objects.end(); ++itr) {
    QObject::connect(*itr, signal, receiver, slot);
  }
}

QAbstractScrollArea *FindAncestorScrollArea(QWidget *widget) {
  for (QWidget *parent = widget->parentWidget(); parent != nullptr;
       parent = parent->parentWidget()) {
    if (QAbstractScrollArea *scroll_area =
            qobject_cast<QAbstractScrollArea *>(parent)) {
      // One that shows everything has nothing to scroll: on to the page.
      const QScrollBar *bar = scroll_area->verticalScrollBar();
      if (bar->maximum() <= bar->minimum()) continue;
      return scroll_area;
    }
  }
  return nullptr;
}

void ForwardWheelEventToScrollArea(QWidget *source, QWheelEvent *event) {
  QAbstractScrollArea *scroll_area = FindAncestorScrollArea(source);
  if (scroll_area == nullptr) {
    return;
  }

  QWidget *viewport = scroll_area->viewport();
  const QPointF viewport_position =
      viewport->mapFromGlobal(event->globalPosition().toPoint());
  QWheelEvent forwarded_event(
      viewport_position, event->globalPosition(), event->pixelDelta(),
      event->angleDelta(), event->buttons(), event->modifiers(), event->phase(),
      event->inverted(), Qt::MouseEventNotSynthesized,
      event->pointingDevice());
  QCoreApplication::sendEvent(viewport, &forwarded_event);
}

int FindComboBoxItemByData(QComboBox *combo_box, const QString &data) {
  if (combo_box == nullptr) {
    return -1;
  }

  for (int i = 0; i < combo_box->count(); ++i) {
    if (combo_box->itemData(i).toString().compare(
            data, Qt::CaseInsensitive) == 0) {
      return i;
    }
  }

  return -1;
}

void AddComboBoxFontItemIfMissing(QComboBox *combo_box,
                                  const QString &font_name) {
  if (combo_box == nullptr || font_name.isEmpty()) {
    return;
  }

  if (FindComboBoxItemByData(combo_box, font_name) < 0) {
    combo_box->addItem(font_name, font_name);
  }
}

void SetComboBoxCurrentFontNameOrAdd(QComboBox *combo_box,
                                     const QString &font_name) {
  if (combo_box == nullptr) {
    return;
  }

  if (font_name.isEmpty()) {
    const int default_index = FindComboBoxItemByData(combo_box, QString());
    if (default_index >= 0) {
      combo_box->setCurrentIndex(default_index);
    }
    return;
  }

  int index = FindComboBoxItemByData(combo_box, font_name);
  if (index < 0) {
    combo_box->addItem(font_name, font_name);
    index = combo_box->count() - 1;
  }

  combo_box->setCurrentIndex(index);
}

bool FontFamilyExists(const QStringList &families, const QString &family) {
  return families.contains(family, Qt::CaseInsensitive);
}

void FillFontList(QComboBox *combo_box) {
  if (combo_box == nullptr) {
    return;
  }

  combo_box->clear();

  // Empty data means the platform/default font.
  combo_box->addItem(
      QStringLiteral("標準"),
      QString());

  QFontDatabase font_database;
  const QStringList all_families = font_database.families();
  const QStringList japanese_families =
      font_database.families(QFontDatabase::Japanese);

  QStringList font_families;

  for (const QString &family : japanese_families) {
    // Skip vertical font aliases such as "@Yu Gothic".
    if (family.startsWith(QLatin1Char('@'))) {
      continue;
    }
    if (!FontFamilyExists(font_families, family)) {
      font_families.append(family);
    }
  }

  // Some Japanese UI fonts may not be returned by the Japanese writing-system
  // query on every environment.  Add known useful families if they exist, then
  // sort the final list so users can find fonts by name.
  const QStringList supplemental_families = {
      QString::fromUtf8("BIZ UDPGothic"),
      QString::fromUtf8("BIZ UDGothic"),
      QString::fromUtf8("Meiryo"),
      QString::fromUtf8("Meiryo UI"),
      QString::fromUtf8("MS Gothic"),
      QString::fromUtf8("MS PGothic"),
      QString::fromUtf8("Noto Sans CJK JP"),
      QString::fromUtf8("Noto Sans JP"),
      QString::fromUtf8("Yu Gothic"),
      QString::fromUtf8("Yu Gothic UI"),
  };

  for (const QString &family : supplemental_families) {
    if (FontFamilyExists(all_families, family) &&
        !FontFamilyExists(font_families, family)) {
      font_families.append(family);
    }
  }

  font_families.sort(Qt::CaseInsensitive);

  for (const QString &family : font_families) {
    AddComboBoxFontItemIfMissing(combo_box, family);
  }

  combo_box->setCurrentIndex(0);
}

}  // namespace

namespace mozc {
namespace gui {

namespace {
#ifdef _WIN32
void NotifyDisplayAttributeUpdate();
#endif  // _WIN32
}  // namespace

ConfigDialog::ConfigDialog()
    : client_(client::ClientFactory::NewClient()),
      initial_ime_hot_key_disabled_(false),
      initial_startup_enabled_(false),
      suppress_apply_button_update_(true),
      initial_preedit_method_(0),
      initial_use_keyboard_to_change_preedit_method_(false),
      initial_use_mode_indicator_(true),
      initial_windows_ime_icon_style_(
          static_cast<int>(config::Config::WINDOWS_IME_ICON_DEFAULT)) {
  Qt::WindowFlags flags = windowFlags();
  flags &= ~Qt::WindowContextHelpButtonHint;
  setWindowFlags(flags);
  setWindowModality(Qt::NonModal);
  setWindowTitle(QStringLiteral("%1 の設定").arg(GuiUtil::ProductName()));
  BuildWindow();

  // Two ways to convert at 。 and 、, and live conversion: one at a time.
  const auto turn_off = [this](QCheckBox* on, QCheckBox* off) {
    connect(on, &QCheckBox::toggled, off, [off](bool checked) {
      if (checked) off->setChecked(false);
    });
  };
  turn_off(liveConversionCheckBox, useAutoConversion);
  turn_off(useAutoConversion, liveConversionCheckBox);
  turn_off(useAutoConversion, useDirectCommit);
  turn_off(useDirectCommit, useAutoConversion);
  connect(romanTablePresetComboBox,
          QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &ConfigDialog::SelectRomanPreset);
  connect(editKeymapButton, &QPushButton::clicked, this,
          [this]() { EditKeymap(); });
  connect(editRomanTableButton, &QPushButton::clicked, this,
          [this]() { EditRomanTable(); });
  connect(my_info_table_, &QTableWidget::itemChanged, this,
          [this](QTableWidgetItem*) {
            my_info_changed_ = true;  // Kept in a file of its own.
            EnableApplyButton();
          });
  for (QCheckBox* box : findChildren<QCheckBox*>()) {
    connect(box, &QCheckBox::toggled, this, [this](bool) { SettingChanged(); });
  }
  for (QComboBox* box : findChildren<QComboBox*>()) {
    connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { SettingChanged(); });
  }
  for (QSpinBox* box : findChildren<QSpinBox*>()) {
    connect(box, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) { SettingChanged(); });
  }
  for (QLineEdit* line : findChildren<QLineEdit*>()) {
    connect(line, &QLineEdit::textChanged, this,
            [this](const QString&) { EnableApplyButton(); });
  }
  connect(save_button_, &QPushButton::clicked, this, [this]() {
    if (Update()) close();
  });
  connect(apply_button_, &QPushButton::clicked, this, [this]() { Update(); });
  connect(cancel_button_, &QPushButton::clicked, this, [this]() { close(); });
  connect(reset_button_, &QPushButton::clicked, this,
          [this]() { ResetToDefaults(); });

  // Prevent mouse-wheel and trackpad scrolling from silently changing
  // combo-box and spin-box values anywhere in this dialog.  Install the
  // filter on the application so controls created later by item delegates are
  // covered too.
  if (QCoreApplication *application = QCoreApplication::instance()) {
    application->installEventFilter(this);
  }

  Reload();
#ifdef _WIN32
  IMEHotKeyDisabledCheckBox->setChecked(WinUtil::GetIMEHotKeyDisabled());
#endif  // _WIN32

  // "mozc_tool --mode=config_dialog --config_tab=...": my_info (language bar
  // item 自分の情報) and about (mio について).
  {
    const QString wanted_tab = qEnvironmentVariable("RUN_WITH_YOU_CONFIG_TAB");
    if (wanted_tab == QStringLiteral("my_info")) {
      QTimer::singleShot(0, this, [this]() { ShowMyInfoField(); });
    } else if (wanted_tab == QStringLiteral("about")) {
      nav_->Select(about_page_);
    }
  }

  // Wide enough for the list and the cards, but never larger than the screen.
  setMinimumSize(800, 420);
  QSize size(920, 680);
  if (const QScreen* screen = QGuiApplication::primaryScreen()) {
    const QRect available = screen->availableGeometry();
    size = QSize(std::min(size.width(), available.width() - 48),
                 std::min(size.height(), available.height() - 72));
  }
  resize(size.expandedTo(minimumSize()));
  nav_->FocusPage();
  RecordCurrentStateAsApplied();
  suppress_apply_button_update_ = false;
  EnableApplyButton();
}

commands::Output::ConfigUpdateResult ConfigDialog::SetConfig(
    const config::Config& config, config::Config* committed) {
  if (!server_config_snapshot_) {
    return commands::Output::CONFIG_UPDATE_UNKNOWN;
  }
  if (!client_->CheckVersionOrRestartServer()) {
    return commands::Output::CONFIG_UPDATE_FAILED;
  }
  return client_->CompareAndSetConfig(*server_config_snapshot_, config,
                                      committed);
}

bool ConfigDialog::GetConfig(config::Config *config) {
  if (!client_->CheckVersionOrRestartServer()) {
    LOG(ERROR) << "CheckVersionOrRestartServer failed";
    return false;
  }

  if (!client_->GetConfig(config)) {
    LOG(ERROR) << "GetConfig failed";
    return false;
  }

  return true;
}

void ConfigDialog::Reload() {
  config::Config config;
  if (!GetConfig(&config)) {
    server_config_snapshot_.reset();
    mio::Say(this, windowTitle(),
             QStringLiteral("設定を読み込めませんでした。変換の本体が動いて"
                            "いない可能性があります。少し待ってから、もう一度"
                            "開いてください。"));
  } else {
    server_config_snapshot_ = config;
  }

  const bool was_suppressed = suppress_apply_button_update_;
  suppress_apply_button_update_ = true;
  ConvertFromProto(config);
  UpdateDependentControls();
  suppress_apply_button_update_ = was_suppressed;
  initial_preedit_method_ = static_cast<int>(config.preedit_method());
  initial_use_keyboard_to_change_preedit_method_ =
      config.use_keyboard_to_change_preedit_method();
  initial_use_mode_indicator_ = config.use_mode_indicator();
  initial_windows_ime_icon_style_ =
      static_cast<int>(config.windows_ime_icon_style());

  initial_use_custom_preedit_text_color_ =
      config.use_custom_preedit_text_color();
  initial_preedit_text_color_ = config.preedit_text_color();

  initial_use_custom_preedit_background_color_ =
      config.use_custom_preedit_background_color();
  initial_preedit_background_color_ = config.preedit_background_color();

  initial_use_custom_preedit_underline_color_ =
      config.use_custom_preedit_underline_color();
  initial_preedit_underline_color_ = config.preedit_underline_color();

  initial_use_custom_preedit_target_text_color_ =
      config.use_custom_preedit_target_text_color();
  initial_preedit_target_text_color_ = config.preedit_target_text_color();

  initial_use_custom_preedit_target_background_color_ =
      config.use_custom_preedit_target_background_color();
  initial_preedit_target_background_color_ =
      config.preedit_target_background_color();

  initial_use_custom_preedit_target_underline_color_ =
      config.use_custom_preedit_target_underline_color();
  initial_preedit_target_underline_color_ =
      config.preedit_target_underline_color();

  initial_use_custom_zenz_live_correction_text_color_ =
      config.use_custom_zenz_live_correction_text_color();
  initial_zenz_live_correction_text_color_ =
      config.zenz_live_correction_text_color();
  initial_use_custom_zenz_live_correction_background_color_ =
      config.use_custom_zenz_live_correction_background_color();
  initial_zenz_live_correction_background_color_ =
      config.zenz_live_correction_background_color();
  initial_use_custom_zenz_live_correction_underline_color_ =
      config.use_custom_zenz_live_correction_underline_color();
  initial_zenz_live_correction_underline_color_ =
      config.zenz_live_correction_underline_color();
}

#ifdef _WIN32
namespace {
// Forward declarations for Windows TSF profile icon update.  Definitions are
// placed near other local helpers below.
bool IsTsfProfileIconCurrent(config::Config::WindowsImeIconStyle style);
bool ApplyTsfProfileIconStyle(config::Config::WindowsImeIconStyle style,
                              bool* refresh_succeeded);
bool RefreshTsfProfileIcon();
}  // namespace
#endif  // _WIN32

bool ConfigDialog::Update() {
  if (!CheckMyInfoReadings()) return false;
  SaveRunWithYouFiles();
  my_info_changed_ = false;
  config::Config config;
  ConvertToProto(&config);
  if (config.enable_external_dictionary() &&
      config.external_dictionary_paths_size() == 0) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ほかの辞書ファイルを使うには、「辞書」でファイルを"
                            "選んでください。"));
    return false;
  }

  if (config.session_keymap() == config::Config::CUSTOM &&
      config.custom_keymap_table().empty()) {
    mio::Say(this, windowTitle(),
             QStringLiteral("キーの割り当てを「カスタム」にするときは、「編集…」"
                            "で割り当てを決めてください。"));
    return false;
  }

  // The immutable server snapshot is independent of staged editor state.
  // Compare and save in a single server operation, not two IPC requests.
  config::Config committed;
  auto result = SetConfig(config, &committed);
  if (result == commands::Output::CONFIG_UPDATE_CONFLICT &&
      AdoptOutsideChanges(&config)) {
    // Only the copy shelf's menu or the モジレコ window changed something
    // meanwhile: keep that (unless it was changed here too) and save again.
    result = SetConfig(config, &committed);
  }
  if (result == commands::Output::CONFIG_UPDATE_CONFLICT) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ほかの画面で設定が変わったため、保存していません。"
                            "この画面を開き直してください。"));
    return false;
  }
  if (result == commands::Output::CONFIG_UPDATE_UNKNOWN) {
    server_config_snapshot_.reset();
    mio::Say(this, windowTitle(),
             QStringLiteral("保存できたかどうかを確認できませんでした。この画面を"
                            "開き直してください。"));
    return false;
  }
  if (result != commands::Output::CONFIG_UPDATE_SUCCESS) {
    mio::Say(this, windowTitle(), QStringLiteral("設定を保存できませんでした。"));
    return false;
  }

  // Always adopt the exact server snapshot. Rebuild controls only if the
  // server actually corrected values, not for metadata or zero verbose level.
  const bool refresh_display =
      config::ConfigHandler::RequiresDisplayRefresh(config, committed);
  server_config_snapshot_ = committed;
  base_config_ = committed;
  config = std::move(committed);
  if (refresh_display) {
    const bool was_suppressed = suppress_apply_button_update_;
    suppress_apply_button_update_ = true;
    ConvertFromProto(config);
    UpdateDependentControls();
    suppress_apply_button_update_ = was_suppressed;
  }

  const bool preedit_setting_changed =
      (initial_preedit_method_ != static_cast<int>(config.preedit_method())) ||
      (initial_use_keyboard_to_change_preedit_method_ !=
       config.use_keyboard_to_change_preedit_method());

  const bool use_mode_indicator_changed =
      (initial_use_mode_indicator_ != config.use_mode_indicator());

#ifdef _WIN32
  const bool windows_ime_icon_style_changed =
      (initial_windows_ime_icon_style_ !=
       static_cast<int>(config.windows_ime_icon_style()));
  const bool windows_ime_icon_registry_mismatch =
      !IsTsfProfileIconCurrent(config.windows_ime_icon_style());
#endif  // _WIN32

  const bool preedit_display_color_changed =
      initial_use_custom_preedit_text_color_ !=
          config.use_custom_preedit_text_color() ||
      initial_preedit_text_color_ != config.preedit_text_color() ||
      initial_use_custom_preedit_background_color_ !=
          config.use_custom_preedit_background_color() ||
      initial_preedit_background_color_ !=
          config.preedit_background_color() ||
      initial_use_custom_preedit_underline_color_ !=
          config.use_custom_preedit_underline_color() ||
      initial_preedit_underline_color_ !=
          config.preedit_underline_color() ||
      initial_use_custom_preedit_target_text_color_ !=
          config.use_custom_preedit_target_text_color() ||
      initial_preedit_target_text_color_ !=
          config.preedit_target_text_color() ||
      initial_use_custom_preedit_target_background_color_ !=
          config.use_custom_preedit_target_background_color() ||
      initial_preedit_target_background_color_ !=
          config.preedit_target_background_color() ||
      initial_use_custom_preedit_target_underline_color_ !=
          config.use_custom_preedit_target_underline_color() ||
      initial_preedit_target_underline_color_ !=
          config.preedit_target_underline_color() ||
      initial_use_custom_zenz_live_correction_text_color_ !=
          config.use_custom_zenz_live_correction_text_color() ||
      initial_zenz_live_correction_text_color_ !=
          config.zenz_live_correction_text_color() ||
      initial_use_custom_zenz_live_correction_background_color_ !=
          config.use_custom_zenz_live_correction_background_color() ||
      initial_zenz_live_correction_background_color_ !=
          config.zenz_live_correction_background_color() ||
      initial_use_custom_zenz_live_correction_underline_color_ !=
          config.use_custom_zenz_live_correction_underline_color() ||
      initial_zenz_live_correction_underline_color_ !=
          config.zenz_live_correction_underline_color();

#ifdef _WIN32
  // Everything the person has to know after saving, in one message.
  QStringList notes;
  if (preedit_setting_changed || use_mode_indicator_changed) {
    notes << QStringLiteral("「%1」は、これから開くアプリで変わります。")
                 .arg(preedit_setting_changed
                          ? QStringLiteral("入力の方式")
                          : QStringLiteral("入力モードの表示"));
    initial_preedit_method_ = static_cast<int>(config.preedit_method());
    initial_use_keyboard_to_change_preedit_method_ =
        config.use_keyboard_to_change_preedit_method();
    initial_use_mode_indicator_ = config.use_mode_indicator();
  }
  if (windows_ime_icon_style_changed || windows_ime_icon_registry_mismatch) {
    notes << (ApplyTsfProfileIconStyle(config.windows_ime_icon_style(), nullptr)
                  ? QStringLiteral("アイコンがすぐに変わらない場合は、Windows を"
                                   "再起動してください。")
                  : QStringLiteral("アイコンを変えられませんでした。変えるには、"
                                   "もう一度「適用」を押し、管理者の確認で"
                                   "「はい」を選んでください。"));
    initial_windows_ime_icon_style_ =
        static_cast<int>(config.windows_ime_icon_style());
  }
  if (!notes.isEmpty()) {
    mio::Say(this, windowTitle(), notes.join(QLatin1Char('\n')));
  }

  if (preedit_display_color_changed) {
    NotifyDisplayAttributeUpdate();

    initial_use_custom_preedit_text_color_ =
        config.use_custom_preedit_text_color();
    initial_preedit_text_color_ = config.preedit_text_color();

    initial_use_custom_preedit_background_color_ =
        config.use_custom_preedit_background_color();
    initial_preedit_background_color_ = config.preedit_background_color();

    initial_use_custom_preedit_underline_color_ =
        config.use_custom_preedit_underline_color();
    initial_preedit_underline_color_ = config.preedit_underline_color();

    initial_use_custom_preedit_target_text_color_ =
        config.use_custom_preedit_target_text_color();
    initial_preedit_target_text_color_ = config.preedit_target_text_color();

    initial_use_custom_preedit_target_background_color_ =
        config.use_custom_preedit_target_background_color();
    initial_preedit_target_background_color_ =
        config.preedit_target_background_color();

    initial_use_custom_preedit_target_underline_color_ =
        config.use_custom_preedit_target_underline_color();
    initial_preedit_target_underline_color_ =
        config.preedit_target_underline_color();

    initial_use_custom_zenz_live_correction_text_color_ =
        config.use_custom_zenz_live_correction_text_color();
    initial_zenz_live_correction_text_color_ =
        config.zenz_live_correction_text_color();
    initial_use_custom_zenz_live_correction_background_color_ =
        config.use_custom_zenz_live_correction_background_color();
    initial_zenz_live_correction_background_color_ =
        config.zenz_live_correction_background_color();
    initial_use_custom_zenz_live_correction_underline_color_ =
        config.use_custom_zenz_live_correction_underline_color();
    initial_zenz_live_correction_underline_color_ =
        config.zenz_live_correction_underline_color();
  }
#endif  // _WIN32

#ifdef _WIN32
  // The copy shelf reads the settings again; it is
  // started here when it was just turned on.
  win32::copy_shelf::NotifySettingsChanged(config.run_with_you_copy_shelf());
#endif  // _WIN32

#ifdef _WIN32
  // SetIMEHotKeyDisabled already checks the current registry value.
  if (!WinUtil::SetIMEHotKeyDisabled(IMEHotKeyDisabledCheckBox->isChecked())) {
    LOG(ERROR) << "Failed to update IME HotKey status";
    // Config is already committed. Keep the OS operation retryable without
    // treating the committed config as pending edits.
    ConvertToProto(&last_applied_config_);
    initial_ime_hot_key_disabled_ = WinUtil::GetIMEHotKeyDisabled();
    EnableApplyButton();
    mio::Say(this, windowTitle(),
             QStringLiteral("Ctrl+Shift の設定だけ、Windows に反映できません"
                            "でした。もう一度「適用」を押してください。"));
    return false;
  }
#endif  // _WIN32


  RecordCurrentStateAsApplied();
  EnableApplyButton();

  return true;
}

#define SET_COMBOBOX(combobox, enumname, field)                    \
  do {                                                             \
    (combobox)->setCurrentIndex(static_cast<int>(config.field())); \
  } while (0)

#define SET_CHECKBOX(checkbox, field)       \
  do {                                      \
    (checkbox)->setChecked(config.field()); \
  } while (0)

#define GET_COMBOBOX(combobox, enumname, field)                              \
  do {                                                                       \
    config->set_##field(                                                     \
        static_cast<config::Config_##enumname>((combobox)->currentIndex())); \
  } while (0)

#define GET_CHECKBOX(checkbox, field)             \
  do {                                            \
    config->set_##field((checkbox)->isChecked()); \
  } while (0)

namespace {

static constexpr int kPreeditMethodSize = 2;

constexpr uint32_t kDefaultPendingRomanDimnessPercent = 85;
constexpr uint32_t kMinPendingRomanDimnessPercent = 0;
constexpr uint32_t kMaxPendingRomanDimnessPercent = 100;

constexpr uint32_t kDefaultLiveConversionDelayMsec = 228;
constexpr uint32_t kMaxLiveConversionDelayMsec = 1000;
constexpr uint32_t kDefaultLiveConversionMinKeyLength = 2;
constexpr uint32_t kMinLiveConversionMinKeyLength = 1;
constexpr uint32_t kMaxLiveConversionMinKeyLength = 20;
constexpr uint32_t kDefaultZenzLiveCorrectionDelayMsec = 700;
constexpr uint32_t kMaxZenzLiveCorrectionDelayMsec = 5000;
constexpr uint32_t kDefaultZenzDeferredPresentationTimeoutMsec = 250;
constexpr uint32_t kMinZenzDeferredPresentationTimeoutMsec = 50;
constexpr uint32_t kMaxZenzDeferredPresentationTimeoutMsec = 3000;
constexpr uint32_t kDefaultZenzLiveCorrectionMinKeyLength = 2;
constexpr uint32_t kMinZenzLiveCorrectionMinKeyLength = 2;
constexpr uint32_t kMaxZenzLiveCorrectionMinKeyLength = 20;
constexpr uint32_t kMaxZenzLiveCorrectionRightContextLength = 128;
constexpr uint32_t kDefaultZenzAutoBlockMinimumRejectCount = 1;
constexpr uint32_t kMinZenzAutoBlockMinimumRejectCount = 1;
constexpr uint32_t kMaxZenzAutoBlockMinimumRejectCount = 999;
constexpr uint32_t kDefaultZenzAutoBlockMinimumRejectPercentage = 50;
constexpr uint32_t kMinZenzAutoBlockMinimumRejectPercentage = 1;
constexpr uint32_t kMaxZenzAutoBlockMinimumRejectPercentage = 100;

constexpr uint32_t kDefaultInputPreeditTextColor = 0xff5000;
constexpr uint32_t kDefaultInputPreeditBackgroundColor = 0xffffcc;
constexpr uint32_t kDefaultInputPreeditUnderlineColor = 0x30dcc8;

constexpr uint32_t kDefaultTargetPreeditTextColor = 0x000000;
constexpr uint32_t kDefaultTargetPreeditBackgroundColor = 0xddeeff;
constexpr uint32_t kDefaultTargetPreeditUnderlineColor = 0xc1a5ab;

constexpr uint32_t kDefaultZenzPreeditTextColor = 0x000000;
constexpr uint32_t kDefaultZenzPreeditBackgroundColor = 0xddeeff;
constexpr uint32_t kDefaultZenzPreeditUnderlineColor = 0xc4dc6c;

const config::Config::WindowsModeIndicatorCustomStyle&
GetDefaultModeIndicatorCustomStyle() {
  static const config::Config::WindowsModeIndicatorCustomStyle style;
  return style;
}

// BalloonImage uses a direct 2-D Gaussian convolution. Keep the custom
// indicator blur range close to its 4 px default to avoid disproportionate
// redraw cost, especially on high-DPI displays.
constexpr int kMaxModeIndicatorShadowBlur = 6;

constexpr int kDefaultRendererFontWeight = 400;
constexpr int kMinRendererFontWeight = 100;
constexpr int kMaxRendererFontWeight = 900;
constexpr int kRendererFontWeightStep = 100;

QColor RgbHexToQColor(const uint32_t rgb) {
  return QColor((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff);
}

uint32_t QColorToRgbHex(const QColor &color) {
  return (static_cast<uint32_t>(color.red()) << 16) |
         (static_cast<uint32_t>(color.green()) << 8) |
         static_cast<uint32_t>(color.blue());
}

void SetColorButton(QPushButton* button, const uint32_t rgb) {
  static_cast<mio::Swatch*>(button)->SetColor(rgb);
}

uint32_t GetColorButtonRgb(const QPushButton *button,
                           const uint32_t default_rgb) {
  if (button == nullptr) {
    return default_rgb;
  }

  const QVariant value = button->property("rgb");
  if (!value.isValid()) {
    return default_rgb;
  }

  return value.toUInt();
}

struct CandidateWindowPaletteDefaults {
  uint32_t background_color;
  uint32_t text_color;
  uint32_t selected_background_color;
  uint32_t selected_border_color;
  uint32_t border_color;
  uint32_t shortcut_text_color;
  uint32_t shortcut_background_color;
  uint32_t description_text_color;
  uint32_t footer_text_color;
  uint32_t footer_background_color;
  uint32_t footer_border_color;
  uint32_t scrollbar_background_color;
  uint32_t scrollbar_indicator_color;
};

struct RubyWindowPaletteDefaults {
  uint32_t background_color;
  uint32_t text_color;
  uint32_t border_color;
};

constexpr CandidateWindowPaletteDefaults kLightCandidatePalette = {
    0xffffff, 0x000000, 0xd1eaff, 0x7facdd, 0x969696,
    0x777777, 0xf3f4ff, 0x888888, 0x4c4c4c, 0xffffff,
    0x606060, 0xe0e0e0, 0x7590b8};

constexpr CandidateWindowPaletteDefaults kDarkCandidatePalette = {
    0x181b20, 0xe6edf3, 0x242b34, 0x3f4b59, 0x323840,
    0x96a0aa, 0x181b20, 0x8b949e, 0xb7c0c9, 0x161a1f,
    0x2a3037, 0x1d2228, 0x4b5766};

constexpr RubyWindowPaletteDefaults kLightRubyPalette = {
    0xffffff, 0x000000, 0x969696};
constexpr RubyWindowPaletteDefaults kDarkRubyPalette = {
    0x181b20, 0xe6edf3, 0x323840};

constexpr const char* kCandidatePaletteButtonNames[] = {
    "BackgroundColorButton", "TextColorButton", "SelectedBackgroundColorButton",
    "SelectedBorderColorButton", "BorderColorButton", "ShortcutTextColorButton",
    "ShortcutBackgroundColorButton", "DescriptionTextColorButton",
    "FooterTextColorButton", "FooterBackgroundColorButton",
    "FooterBorderColorButton", "ScrollbarBackgroundColorButton",
    "ScrollbarIndicatorColorButton"};

constexpr const char* kRubyPaletteButtonNames[] = {
    "BackgroundColorButton", "TextColorButton", "BorderColorButton"};

QComboBox* FindComboBox(const QObject* parent, const char* name) {
  return parent->findChild<QComboBox*>(QString::fromLatin1(name));
}

QSpinBox* FindSpinBox(const QObject* parent, const char* name) {
  return parent->findChild<QSpinBox*>(QString::fromLatin1(name));
}
int NormalizeRendererFontWeight(uint32_t weight) {
  const uint32_t clamped_weight =
      std::clamp(weight, static_cast<uint32_t>(kMinRendererFontWeight),
                 static_cast<uint32_t>(kMaxRendererFontWeight));
  const int clamped = static_cast<int>(clamped_weight);
  return ((clamped + kRendererFontWeightStep / 2) /
          kRendererFontWeightStep) *
         kRendererFontWeightStep;
}

void InitializeRendererFontWeightComboBox(QComboBox* combo) {
  if (combo == nullptr) {
    return;
  }
  combo->addItem(QStringLiteral("いちばん細い"), 100);
  combo->addItem(QStringLiteral("とても細い"), 200);
  combo->addItem(QStringLiteral("細い"), 300);
  combo->addItem(QStringLiteral("標準"), 400);
  combo->addItem(QStringLiteral("やや太い"), 500);
  combo->addItem(QStringLiteral("少し太い"), 600);
  combo->addItem(QStringLiteral("太い"), 700);
  combo->addItem(QStringLiteral("とても太い"), 800);
  combo->addItem(QStringLiteral("いちばん太い"), 900);
  const int default_index = combo->findData(kDefaultRendererFontWeight);
  combo->setCurrentIndex(default_index >= 0 ? default_index : 0);
}

QPushButton* FindButton(const QObject* parent, const QString& name) {
  return parent->findChild<QPushButton*>(name);
}

void SetComboCurrentData(QComboBox* combo, int value) {
  if (combo == nullptr) {
    return;
  }
  const int index = combo->findData(value);
  combo->setCurrentIndex(index >= 0 ? index : 0);
}

int GetComboCurrentData(const QComboBox* combo, int default_value) {
  if (combo == nullptr) {
    return default_value;
  }
  const QVariant data = combo->currentData();
  return data.isValid() ? data.toInt() : default_value;
}

void SetCandidatePaletteButtons(QObject* parent, const QString& prefix,
                                const CandidateWindowPaletteDefaults& palette) {
  const uint32_t values[] = {
      palette.background_color,
      palette.text_color,
      palette.selected_background_color,
      palette.selected_border_color,
      palette.border_color,
      palette.shortcut_text_color,
      palette.shortcut_background_color,
      palette.description_text_color,
      palette.footer_text_color,
      palette.footer_background_color,
      palette.footer_border_color,
      palette.scrollbar_background_color,
      palette.scrollbar_indicator_color,
  };
  for (size_t i = 0; i < std::size(kCandidatePaletteButtonNames); ++i) {
    SetColorButton(FindButton(parent, prefix + kCandidatePaletteButtonNames[i]),
                   values[i]);
  }
}

CandidateWindowPaletteDefaults GetCandidatePaletteButtons(
    const QObject* parent, const QString& prefix,
    const CandidateWindowPaletteDefaults& defaults) {
  CandidateWindowPaletteDefaults palette = defaults;
  uint32_t* values[] = {
      &palette.background_color,
      &palette.text_color,
      &palette.selected_background_color,
      &palette.selected_border_color,
      &palette.border_color,
      &palette.shortcut_text_color,
      &palette.shortcut_background_color,
      &palette.description_text_color,
      &palette.footer_text_color,
      &palette.footer_background_color,
      &palette.footer_border_color,
      &palette.scrollbar_background_color,
      &palette.scrollbar_indicator_color,
  };
  for (size_t i = 0; i < std::size(kCandidatePaletteButtonNames); ++i) {
    *values[i] = GetColorButtonRgb(
        FindButton(parent, prefix + kCandidatePaletteButtonNames[i]),
        *values[i]);
  }
  return palette;
}


void SetRubyPaletteButtons(QObject* parent, const QString& prefix,
                           const RubyWindowPaletteDefaults& palette) {
  const uint32_t values[] = {palette.background_color, palette.text_color,
                             palette.border_color};
  for (size_t i = 0; i < std::size(kRubyPaletteButtonNames); ++i) {
    SetColorButton(FindButton(parent, prefix + kRubyPaletteButtonNames[i]),
                   values[i]);
  }
}

RubyWindowPaletteDefaults GetRubyPaletteButtons(
    const QObject* parent, const QString& prefix,
    const RubyWindowPaletteDefaults& defaults) {
  RubyWindowPaletteDefaults palette = defaults;
  uint32_t* values[] = {&palette.background_color, &palette.text_color,
                        &palette.border_color};
  for (size_t i = 0; i < std::size(kRubyPaletteButtonNames); ++i) {
    *values[i] = GetColorButtonRgb(
        FindButton(parent, prefix + kRubyPaletteButtonNames[i]), *values[i]);
  }
  return palette;
}

void SetCandidatePaletteButtonsFromProto(
    QObject* parent, const QString& prefix,
    const config::Config::CandidateWindowColorPalette& proto) {
  SetCandidatePaletteButtons(
      parent, prefix,
      {proto.background_color(), proto.text_color(),
       proto.selected_background_color(), proto.selected_border_color(),
       proto.border_color(), proto.shortcut_text_color(),
       proto.shortcut_background_color(), proto.description_text_color(),
       proto.footer_text_color(), proto.footer_background_color(),
       proto.footer_border_color(), proto.scrollbar_background_color(),
       proto.scrollbar_indicator_color()});
}

void SetRubyPaletteButtonsFromProto(
    QObject* parent, const QString& prefix,
    const config::Config::RubyWindowColorPalette& proto) {
  SetRubyPaletteButtons(parent, prefix,
                        {proto.background_color(), proto.text_color(),
                         proto.border_color()});
}

void SaveCandidatePaletteToProto(
    const QObject* parent, const QString& prefix,
    config::Config::CandidateWindowColorPalette* proto) {
  const CandidateWindowPaletteDefaults palette =
      GetCandidatePaletteButtons(parent, prefix, kLightCandidatePalette);
  proto->set_background_color(palette.background_color);
  proto->set_text_color(palette.text_color);
  proto->set_selected_background_color(palette.selected_background_color);
  proto->set_selected_border_color(palette.selected_border_color);
  proto->set_border_color(palette.border_color);
  proto->set_shortcut_text_color(palette.shortcut_text_color);
  proto->set_shortcut_background_color(palette.shortcut_background_color);
  proto->set_description_text_color(palette.description_text_color);
  proto->set_footer_text_color(palette.footer_text_color);
  proto->set_footer_background_color(palette.footer_background_color);
  proto->set_footer_border_color(palette.footer_border_color);
  proto->set_scrollbar_background_color(palette.scrollbar_background_color);
  proto->set_scrollbar_indicator_color(palette.scrollbar_indicator_color);
}

void SaveRubyPaletteToProto(const QObject* parent, const QString& prefix,
                            config::Config::RubyWindowColorPalette* proto) {
  const RubyWindowPaletteDefaults palette =
      GetRubyPaletteButtons(parent, prefix, kLightRubyPalette);
  proto->set_background_color(palette.background_color);
  proto->set_text_color(palette.text_color);
  proto->set_border_color(palette.border_color);
}

QString ToQString(absl::string_view s) {
  return QString::fromUtf8(s.data(), static_cast<int>(s.size()));
}

QString FeedbackReasonLabel(absl::string_view reason) {
  if (reason == "feedback_preferred") {
    return QString::fromUtf8("優先スコアあり");
  }
  if (reason == "feedback_hard_rejected") {
    return QString::fromUtf8("手動ブロック中");
  }
  if (reason == "feedback_auto_blocked") {
    return QString::fromUtf8("自動ブロック中");
  }
  if (reason == "feedback_reject_count_dominant") {
    return QString::fromUtf8("却下数優勢");
  }
  if (reason == "feedback_rejected" || reason == "feedback_downgraded") {
    return QString::fromUtf8("却下スコアあり");
  }
  return QString::fromUtf8("中立");
}

void SetTableItem(QTableWidget* table,
                  int row,
                  int column,
                  const QString& text) {
  QTableWidgetItem* item = new QTableWidgetItem(text);
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  table->setItem(row, column, item);
}

void ShowJapaneseInformation(QWidget* parent,
                             const QString& title,
                             const QString& text) {
  QMessageBox message_box(parent);
  message_box.setWindowTitle(title);
  message_box.setIcon(QMessageBox::Information);
  message_box.setText(text);

  QPushButton* ok_button =
      message_box.addButton(QString::fromUtf8("OK"),
                            QMessageBox::AcceptRole);
  message_box.setDefaultButton(ok_button);
  message_box.exec();
}

void ShowJapaneseLongInformation(QWidget* parent,
                                 const QString& title,
                                 const QString& text) {
  QDialog dialog(parent);
  dialog.setWindowTitle(title);
  dialog.setModal(true);

  QVBoxLayout* root_layout = new QVBoxLayout(&dialog);

  QPlainTextEdit* text_view = new QPlainTextEdit(&dialog);
  text_view->setPlainText(text);
  text_view->setReadOnly(true);
  text_view->setFrameShape(QFrame::NoFrame);
  text_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  text_view->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  text_view->setLineWrapMode(QPlainTextEdit::WidgetWidth);
  root_layout->addWidget(text_view, 1);

  QDialogButtonBox* button_box =
      new QDialogButtonBox(QDialogButtonBox::Ok, &dialog);
  if (QPushButton* ok_button = button_box->button(QDialogButtonBox::Ok)) {
    ok_button->setText(QString::fromUtf8("OK"));
    ok_button->setDefault(true);
  }
  QObject::connect(button_box, &QDialogButtonBox::accepted,
                   &dialog, &QDialog::accept);
  root_layout->addWidget(button_box);

  int dialog_width = 960;
  int dialog_height = 720;
  QScreen* screen = parent != nullptr ? parent->screen() : nullptr;
  if (screen != nullptr) {
    const QRect available = screen->availableGeometry();
    constexpr int kScreenMargin = 64;
    dialog_width = std::min(
        dialog_width, std::max(1, available.width() - kScreenMargin));
    dialog_height = std::min(
        dialog_height, std::max(1, available.height() - kScreenMargin));
    dialog.setMaximumSize(
        std::max(1, available.width() - kScreenMargin),
        std::max(1, available.height() - kScreenMargin));
  }

  dialog.resize(dialog_width, dialog_height);
  if (screen != nullptr) {
    const QRect available = screen->availableGeometry();
    dialog.move(
        available.left() + (available.width() - dialog.width()) / 2,
        available.top() + (available.height() - dialog.height()) / 2);
  }
  dialog.exec();
}

void ShowJapaneseCritical(QWidget* parent,
                          const QString& title,
                          const QString& text) {
  QMessageBox message_box(parent);
  message_box.setWindowTitle(title);
  message_box.setIcon(QMessageBox::Critical);
  message_box.setText(text);

  QPushButton* ok_button =
      message_box.addButton(QString::fromUtf8("OK"),
                            QMessageBox::AcceptRole);
  message_box.setDefaultButton(ok_button);
  message_box.exec();
}

#ifdef _WIN32
int RunPowerShellScript(const std::wstring& script) {
  const std::wstring parameters =
      L"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -Command \"" +
      script + L"\"";

  SHELLEXECUTEINFOW execute_info = {};
  execute_info.cbSize = sizeof(execute_info);
  execute_info.fMask = SEE_MASK_NOCLOSEPROCESS;
  execute_info.lpVerb = L"open";
  execute_info.lpFile = L"powershell.exe";
  execute_info.lpParameters = parameters.c_str();
  execute_info.nShow = SW_HIDE;

  if (!::ShellExecuteExW(&execute_info) ||
      execute_info.hProcess == nullptr) {
    return -1;
  }

  ::WaitForSingleObject(execute_info.hProcess, INFINITE);

  DWORD exit_code = 1;
  if (!::GetExitCodeProcess(execute_info.hProcess, &exit_code)) {
    ::CloseHandle(execute_info.hProcess);
    return -1;
  }

  ::CloseHandle(execute_info.hProcess);
  return static_cast<int>(exit_code);
}

std::wstring BuildSetDefaultImeScript(const std::wstring& mozkey_input_tip) {
  return std::wstring(
             L"$ErrorActionPreference='Stop';"
             L"$path='HKCU:\\Software\\Mozkey\\DefaultImeOverrideBackup';"

             // Read the current Windows default input method override.
             L"$current=Get-WinDefaultInputMethodOverride;"
             L"$currentTip='';"
             L"if ($null -ne $current -and "
             L"    -not [string]::IsNullOrWhiteSpace($current.InputMethodTip)) {"
             L"  $currentTip=[string]$current.InputMethodTip;"
             L"};"
             L"$mozkeyInputTip='") +
         mozkey_input_tip +
         std::wstring(
             L"';"

             // Do not overwrite an active backup.  This preserves the
             // original restore point even if the user presses the button
             // multiple times.
             L"$backupActive=0;"
             L"if (Test-Path $path) {"
             L"  $backup=Get-ItemProperty -Path $path;"
             L"  if ($backup.BackupActive -eq 1) { $backupActive=1 }"
             L"};"

             L"$alreadyMozkey=($currentTip -eq $mozkeyInputTip);"
             L"$list=Get-WinUserLanguageList;"
             L"$ja=@($list | Where-Object { $_.LanguageTag -eq 'ja' });"
             L"if ($ja.Count -ne 1) { throw 'Expected one Japanese language'; };"
             L"$currentTips=@($ja[0].InputMethodTips);"
             L"$alreadyFirst=($currentTips.Count -gt 0 -and "
             L"  $currentTips[0] -ieq $mozkeyInputTip);"
             L"$needsBackup=(-not $alreadyMozkey -or -not $alreadyFirst);"
             // Reject a missing or duplicated target before creating a
             // historical restore point.
             L"$matchingTips=@($currentTips | Where-Object { $_ -ieq $mozkeyInputTip });"
             L"if ($matchingTips.Count -ne 1) {"
             L"  throw 'Mozkey InputTip missing/duplicate';"
             L"};"
             // Reject malformed active backups before any persistent change.
             L"if ($backupActive -eq 1) {"
             L"  if ($null -eq $backup.WasEmpty -or"
             L"      [string]::IsNullOrWhiteSpace($backup.JapaneseInputMethodTips)) {"
             L"    throw 'Incomplete active default IME restore point';"
             L"  };"
             L"  $wasEmpty=[int]$backup.WasEmpty;"
             L"  if (($wasEmpty -ne 0 -and $wasEmpty -ne 1) -or"
             L"      ($wasEmpty -eq 0 -and"
             L"       [string]::IsNullOrWhiteSpace($backup.InputTip)) -or"
             L"      ($wasEmpty -eq 1 -and"
             L"       -not [string]::IsNullOrWhiteSpace($backup.InputTip))) {"
             L"    throw 'Invalid active default IME restore point';"
             L"  };"
             L"};"
             // An inactive key may contain an interrupted older backup.
             // Never overwrite it without explicit user inspection.
             L"if ((Test-Path -LiteralPath $path) -and $backupActive -ne 1) {"
             L"  throw 'Incomplete default IME restore point exists';"
             L"};"

             // Keep the first restore point, but never skip repairing an
             // already-selected override: it may not match the active TSF.
             // Back up even if override=Mozkey when this operation
             // will change Japanese IME ordering.
             L"if ($backupActive -ne 1 -and $needsBackup) {"
             L"if (!(Test-Path $path)) {"
             L"  New-Item -Path $path -Force | Out-Null;"
             L"};"

             // Save the current Windows default input method override.
             L"if ([string]::IsNullOrWhiteSpace($currentTip)) {"
             L"  New-ItemProperty -Path $path -Name WasEmpty -PropertyType DWord "
             L"    -Value 1 -Force | Out-Null;"
             L"  Remove-ItemProperty -Path $path -Name InputTip "
             L"    -ErrorAction SilentlyContinue;"
             L"} else {"
             L"  New-ItemProperty -Path $path -Name WasEmpty -PropertyType DWord "
             L"    -Value 0 -Force | Out-Null;"
             L"  New-ItemProperty -Path $path -Name InputTip -PropertyType String "
             L"    -Value $currentTip -Force | Out-Null;"
             L"};"

             // Save the current ja InputMethodTips order because
             // Set-WinDefaultInputMethodOverride may reorder the list.
             L"$list=Get-WinUserLanguageList;"
             L"$ja=$list | Where-Object { $_.LanguageTag -eq 'ja' } | "
             L"  Select-Object -First 1;"
             L"if ($null -ne $ja) {"
             L"  $tips=@($ja.InputMethodTips) -join '|';"
             L"  New-ItemProperty -Path $path -Name JapaneseInputMethodTips "
             L"    -PropertyType String -Value $tips -Force | Out-Null;"
             L"};"

             L"New-ItemProperty -Path $path -Name BackupActive "
             L"  -PropertyType DWord -Value 1 -Force | Out-Null;"
             // This phase only stores the historical restore point.
             // Persistent changes happen in BuildFinalizeDefaultImeScript,
             // which can roll back its own in-memory pre-attempt snapshot.
             L"};");
}

// A single PowerShell process owns the persistent changes and can restore
// its pre-attempt state if any write or verification fails. In particular,
// the historical Restore-button snapshot is never used as a transaction.
std::wstring BuildFinalizeDefaultImeScript(
    const std::wstring& mozkey_input_tip) {
  return std::wstring(
             L"$ErrorActionPreference='Stop';"
             L"$target='") + mozkey_input_tip +
         std::wstring(
             L"';"
             L"$originalOverride=Get-WinDefaultInputMethodOverride;"
             L"$originalTip='';"
             L"if ($null -ne $originalOverride) {"
             L"  $originalTip=[string]$originalOverride.InputMethodTip;"
             L"};"
             L"$list=Get-WinUserLanguageList;"
             L"$ja=@($list | Where-Object { $_.LanguageTag -eq 'ja' });"
             L"if ($ja.Count -ne 1) { throw 'Expected one Japanese language'; };"
             L"$tips=@($ja[0].InputMethodTips);"
             L"$matchingTips=@($tips | Where-Object { $_ -ieq $target });"
             L"if ($matchingTips.Count -ne 1) {"
             L"  throw 'Mozkey InputTip missing/duplicate';"
             L"};"
             L"$expected=@($target) + @($tips | Where-Object { $_ -ine $target });"
             // Include other-language flags, not just their TIP sequences.
             L"function OtherState($langs) {"
             L"  return (@($langs | Where-Object { $_.LanguageTag -ne 'ja' } | "
             L"    ForEach-Object {"
             L"      $_.LanguageTag + ':' + [string]$_.Autocorrect + ':' + "
             L"      [string]$_.Handwriting + ':' + "
             L"      [string]$_.Spellchecking + ':' + "
             L"      (@($_.InputMethodTips) -join '|')"
             L"    }) -join ';;');"
             L"};"
             L"$otherBefore=OtherState $list;"
             L"$languageOrderBefore=@($list | ForEach-Object { $_.LanguageTag }) -join '|';"
             L"$jaFlagsBefore=([string]$ja[0].Autocorrect + ':' + "
             L"[string]$ja[0].Handwriting + ':' + "
             L"[string]$ja[0].Spellchecking);"
             L"try {"
             L"  if (($tips -join '|') -ine ($expected -join '|')) {"
             L"    $ja[0].InputMethodTips.Clear();"
             L"    foreach ($tip in $expected) {"
             L"      $ja[0].InputMethodTips.Add($tip) | Out-Null;"
             L"    };"
             L"    $defaultImeWriteStarted=$true;"
             L"    Set-WinUserLanguageList -LanguageList $list -Force;"
             L"  };"
             L"  $defaultImeWriteStarted=$true;"
             L"  Set-WinDefaultInputMethodOverride -InputTip $target;"
             L"  $verify=Get-WinDefaultInputMethodOverride;"
             L"  if ($null -eq $verify -or $verify.InputMethodTip -ine $target) {"
             L"    throw 'Override verification failed';"
             L"  };"
             L"  $after=Get-WinUserLanguageList;"
             L"  $afterJa=@($after | Where-Object { $_.LanguageTag -eq 'ja' });"
             L"  if ($afterJa.Count -ne 1 -or"
             L"      (@($afterJa[0].InputMethodTips) -join '|') -ine "
             L"      ($expected -join '|')) {"
             L"    throw 'Japanese IME order verification failed';"
             L"  };"
             L"  if ((OtherState $after) -cne $otherBefore -or"
             L"      (@($after | ForEach-Object { $_.LanguageTag }) -join '|')"
             L"      -cne $languageOrderBefore) {"
             L"    throw 'Other user languages changed';"
             L"  };"
             L"  $jaFlagsAfter=([string]$afterJa[0].Autocorrect + ':' + "
             L"    [string]$afterJa[0].Handwriting + ':' + "
             L"    [string]$afterJa[0].Spellchecking);"
             L"  if ($jaFlagsAfter -cne $jaFlagsBefore) {"
             L"    throw 'Japanese language flags changed';"
             L"  };"
             L"} catch {"
             L"  $failure=[string]$_.Exception.Message;"
             L"  try {"
             L"    $restore=Get-WinUserLanguageList;"
             L"    $restoreJa=@($restore | Where-Object { $_.LanguageTag -eq 'ja' });"
             L"    if ($restoreJa.Count -ne 1) {"
             L"      throw 'Cannot locate Japanese language for rollback';"
             L"    };"
             L"    $restoreFlags=([string]$restoreJa[0].Autocorrect + ':' + "
             L"      [string]$restoreJa[0].Handwriting + ':' + "
             L"      [string]$restoreJa[0].Spellchecking);"
             L"    if ((@($restoreJa[0].InputMethodTips) -join '|') -ine "
             L"        ($tips -join '|') -or"
             L"        (OtherState $restore) -cne $otherBefore -or"
             L"        (@($restore | ForEach-Object { $_.LanguageTag })"
             L"          -join '|') -cne $languageOrderBefore -or"
             L"        $restoreFlags -cne $jaFlagsBefore) {"
             // Use the pre-attempt language objects, not the mutated OS state.
             L"      $ja[0].InputMethodTips.Clear();"
             L"      foreach ($tip in $tips) {"
             L"        $ja[0].InputMethodTips.Add($tip) | Out-Null;"
             L"      };"
             L"      Set-WinUserLanguageList -LanguageList $list -Force;"
             L"    };"
             L"    if ([string]::IsNullOrWhiteSpace($originalTip)) {"
             L"      Set-WinDefaultInputMethodOverride;"
             L"    } else {"
             L"      Set-WinDefaultInputMethodOverride -InputTip $originalTip;"
             L"    };"
             L"    $backOverride=Get-WinDefaultInputMethodOverride;"
             L"    $backTip='';"
             L"    if ($null -ne $backOverride) {"
             L"      $backTip=[string]$backOverride.InputMethodTip;"
             L"    };"
             L"    if ($backTip -ine $originalTip) {"
             L"      throw 'Override rollback verification failed';"
             L"    };"
             L"    $back=Get-WinUserLanguageList;"
             L"    $backJa=@($back | Where-Object { $_.LanguageTag -eq 'ja' });"
             L"    if ($backJa.Count -ne 1 -or"
             L"        (@($backJa[0].InputMethodTips) -join '|') -ine"
             L"        ($tips -join '|') -or"
             L"        (OtherState $back) -cne $otherBefore -or"
             L"        (@($back | ForEach-Object { $_.LanguageTag }) -join '|')"
             L"          -cne $languageOrderBefore) {"
             L"      throw 'Language rollback verification failed';"
             L"    };"
             L"    $backFlags=([string]$backJa[0].Autocorrect + ':' + "
             L"      [string]$backJa[0].Handwriting + ':' + "
             L"      [string]$backJa[0].Spellchecking);"
             L"    if ($backFlags -cne $jaFlagsBefore) {"
             L"      throw 'Japanese flags rollback verification failed';"
             L"    };"
             L"  } catch {"
             L"    throw ('SET_FAILED_ROLLBACK_FAILED: ' + $failure +"
             L"           '; rollback: ' + $_.Exception.Message);"
             L"  };"
             L"  $defaultImeRollbackVerified=$true;"
             L"  throw ('SET_FAILED_ROLLBACK_VERIFIED: ' + $failure);"
             L"};");
}

// Keep backup creation and persistent settings in the same PowerShell
// invocation. A new restore point is discarded only if no persistent write
// occurred or a write failure's rollback was verified. Pre-existing points
// are never discarded here.
std::wstring BuildSafeSetDefaultImeScript(
    const std::wstring& mozkey_input_tip) {
  return std::wstring(
             L"$ErrorActionPreference='Stop';"
             L"$backupPath='HKCU:\\Software\\Mozkey\\DefaultImeOverrideBackup';"
             L"$backupExisted=Test-Path -LiteralPath $backupPath;"
             L"$defaultImeWriteStarted=$false;"
             L"$defaultImeRollbackVerified=$false;"
             L"try {") +
         BuildSetDefaultImeScript(mozkey_input_tip) +
         BuildFinalizeDefaultImeScript(mozkey_input_tip) +
         std::wstring(
             L"} catch {"
             L"  $failure=[string]$_.Exception.Message;"
             L"  if (-not $backupExisted -and"
             L"      (-not $defaultImeWriteStarted -or"
             L"       $defaultImeRollbackVerified) -and"
             L"      (Test-Path -LiteralPath $backupPath)) {"
             L"    try {"
             L"      Remove-Item -LiteralPath $backupPath -Recurse -Force"
             L"        -ErrorAction Stop;"
             L"    } catch {"
             L"      throw ('SET_BACKUP_CLEANUP_FAILED: ' + $failure +"
             L"        '; cleanup: ' + $_.Exception.Message);"
             L"    };"
             L"  };"
             L"  throw;"
             L"};");
}

std::wstring BuildRestoreDefaultImeScript() {
  // Preflight rejects malformed/stale restore points before any write.
  // The restore-point key is consumed only after all settings are verified.
  // If a write fails, restore the pre-attempt state instead of assuming the
  // historical backup is an appropriate transaction rollback target.
  return
      L"$ErrorActionPreference='Stop';"
      L"$path='HKCU:\\Software\\Mozkey\\DefaultImeOverrideBackup';"
      L"if (!(Test-Path -LiteralPath $path)) { exit 2; };"
      L"$backup=Get-ItemProperty -LiteralPath $path;"
      L"if ($backup.BackupActive -ne 1) { exit 2; };"
      L"if ($null -eq $backup.WasEmpty) { throw 'Invalid restore point: WasEmpty missing'; };"
      L"$wasEmpty=[int]$backup.WasEmpty;"
      L"if ($wasEmpty -ne 0 -and $wasEmpty -ne 1) { throw 'Invalid restore point: WasEmpty'; };"
      L"$savedOverride=[string]$backup.InputTip;"
      L"if ($wasEmpty -eq 0 -and [string]::IsNullOrWhiteSpace($savedOverride)) { throw 'Invalid restore point: missing override'; };"
      L"if ($wasEmpty -eq 1 -and -not [string]::IsNullOrWhiteSpace($savedOverride)) { throw 'Invalid restore point: unexpected override'; };"
      L"$savedString=[string]$backup.JapaneseInputMethodTips;"
      L"if ([string]::IsNullOrWhiteSpace($savedString)) { throw 'Invalid restore point: Japanese IME order missing'; };"
      L"$saved=@($savedString -split '\\|');"
      L"if (@($saved | Where-Object { [string]::IsNullOrWhiteSpace($_) }).Count -ne 0) { throw 'Invalid restore point: empty input tip'; };"
      L"if (@($saved | Sort-Object -Unique).Count -ne $saved.Count) { throw 'Invalid restore point: duplicate input tip'; };"
      L"$beforeOverride=Get-WinDefaultInputMethodOverride;"
      L"$beforeTip='';"
      L"if ($null -ne $beforeOverride) { $beforeTip=[string]$beforeOverride.InputMethodTip; };"
      L"$list=Get-WinUserLanguageList;"
      L"$ja=@($list | Where-Object { $_.LanguageTag -eq 'ja' });"
      L"if ($ja.Count -ne 1) { throw 'Restore requires exactly one Japanese language'; };"
      L"$beforeTips=@();"
      L"foreach ($tip in $ja[0].InputMethodTips) { $beforeTips += [string]$tip; };"
      L"if ($beforeTips.Count -ne $saved.Count -or (@($beforeTips | Sort-Object) -join '|') -ine (@($saved | Sort-Object) -join '|')) { throw 'Japanese IME set changed since backup; restore refused'; };"
      L"function LanguageState($languages) {"
      L"$records=@();"
      L"foreach ($language in $languages) {"
      L"$tips=@();"
      L"foreach ($tip in $language.InputMethodTips) { $tips += [string]$tip; };"
      L"$records += ([string]$language.LanguageTag + ':' + [string]$language.Autocorrect + ':' + [string]$language.Handwriting + ':' + [string]$language.Spellchecking + ':' + ($tips -join '|'));"
      L"};"
      L"return ($records -join ';;');"
      L"};"
      L"function ReadOverrideTip() {"
      L"$current=Get-WinDefaultInputMethodOverride;"
      L"if ($null -eq $current) { return ''; };"
      L"return [string]$current.InputMethodTip;"
      L"};"
      L"function BackupSignature($point) {"
      L"return ([string]$point.BackupActive + ':' + [string]$point.WasEmpty + ':' + [string]$point.InputTip + ':' + [string]$point.JapaneseInputMethodTips);"
      L"};"
      L"$backupSignature=BackupSignature $backup;"
      L"$beforeSignature=LanguageState $list;"
      L"$writeStarted=$false;"
      L"try {"
      L"if (($beforeTips -join '|') -ine ($saved -join '|')) {"
      L"$ja[0].InputMethodTips.Clear();"
      L"foreach ($tip in $saved) { $ja[0].InputMethodTips.Add($tip) | Out-Null; };"
      L"$writeStarted=$true;"
      L"Set-WinUserLanguageList -LanguageList $list -Force;"
      L"};"
      L"$expectedSignature=LanguageState $list;"
      L"$writeStarted=$true;"
      L"if ($wasEmpty -eq 1) { Set-WinDefaultInputMethodOverride; }"
      L"else { Set-WinDefaultInputMethodOverride -InputTip $savedOverride; };"
      L"$targetTip='';"
      L"if ($wasEmpty -eq 0) { $targetTip=$savedOverride; };"
      L"if ((ReadOverrideTip) -ine $targetTip) { throw 'Restore override verification failed'; };"
      L"if ((LanguageState (Get-WinUserLanguageList)) -cne $expectedSignature) { throw 'Restore language settings verification failed'; };"
      L"if (!(Test-Path -LiteralPath $path)) { throw 'Restore point disappeared'; };"
      L"if ((BackupSignature (Get-ItemProperty -LiteralPath $path)) -cne $backupSignature) { throw 'Restore point changed concurrently'; };"
      L"} catch {"
      L"$failure=[string]$_.Exception.Message;"
      L"if (-not $writeStarted) { throw ('RESTORE_PREFLIGHT_FAILED: ' + $failure); };"
      L"try {"
      L"$ja[0].InputMethodTips.Clear();"
      L"foreach ($tip in $beforeTips) { $ja[0].InputMethodTips.Add($tip) | Out-Null; };"
      L"if ((LanguageState (Get-WinUserLanguageList)) -cne $beforeSignature) { Set-WinUserLanguageList -LanguageList $list -Force; };"
      L"if ($beforeTip -eq '') { Set-WinDefaultInputMethodOverride; }"
      L"else { Set-WinDefaultInputMethodOverride -InputTip $beforeTip; };"
      L"if ((ReadOverrideTip) -ine $beforeTip -or (LanguageState (Get-WinUserLanguageList)) -cne $beforeSignature) { throw 'Rollback verification failed'; };"
      L"} catch {"
      L"throw ('RESTORE_FAILED_ROLLBACK_FAILED: ' + $failure + '; rollback: ' + $_.Exception.Message);"
      L"};"
      L"throw ('RESTORE_FAILED_ROLLBACK_VERIFIED: ' + $failure);"
      L"};"
      L"try { Remove-Item -LiteralPath $path -Recurse -Force -ErrorAction Stop; }"
      L"catch { exit 3; };";
}
#endif  // _WIN32

void ShowZenzFeedbackManagementDialog(QWidget* parent,
                                      const config::Config& current_config) {
  QDialog dialog(parent);
  dialog.setWindowTitle(QString::fromUtf8("Zenz フィードバック学習データの管理"));
  dialog.resize(760, 440);

  session::ZenzFeedbackStore store;

  session::ZenzFeedbackReusePolicy reuse_policy;
  reuse_policy.minimum_key_length_enabled =
      current_config.use_zenz_feedback_min_key_length();
  reuse_policy.minimum_key_length = std::clamp<uint32_t>(
      current_config.zenz_feedback_min_key_length(), 1, 20);
  reuse_policy.auto_block_policy.enabled =
      current_config.use_zenz_auto_block_rejected_correction();
  reuse_policy.auto_block_policy.minimum_reject_count =
      static_cast<int>(current_config.zenz_auto_block_reject_threshold());
  reuse_policy.auto_block_policy.minimum_reject_percentage =
      static_cast<int>(current_config.zenz_auto_block_minimum_reject_percentage());

  QVBoxLayout* root_layout = new QVBoxLayout(&dialog);

  QWidget* description_widget = new QWidget(&dialog);
  QHBoxLayout* description_layout = new QHBoxLayout(description_widget);
  description_layout->setContentsMargins(0, 0, 0, 0);
  description_layout->setSpacing(8);

  QLabel* description_label = new QLabel(
      QString::fromUtf8(
          "Zenz 補正の採用・却下・手動ブロックの記録を管理します。"
          "記録は次回以降の候補順位や自動ブロックの判定に使われます。"
          "通常の変換履歴とは別に保存されています。"),
      &dialog);
  description_label->setWordWrap(true);

  QPushButton* details_button =
      new QPushButton(QString::fromUtf8("詳しく..."), &dialog);
  details_button->setFixedWidth(84);
  details_button->setToolTip(QString::fromUtf8(
      "状態ラベル、フィードバック学習の記録条件、通常の変換履歴との違いを表示します"));

  description_layout->addWidget(description_label, 1);
  description_layout->addWidget(details_button, 0, Qt::AlignTop);
  root_layout->addWidget(description_widget);

  QObject::connect(details_button, &QPushButton::clicked,
                   &dialog, [&]() {
                     ShowJapaneseLongInformation(
                         &dialog, dialog.windowTitle(),
                         QString::fromUtf8(
                             "【この画面で扱うデータ】\n"
                             "この画面で扱うのは、Zenz が検証・採用ポリシーを通過した"
                             "読み全体、補正後の候補、文脈クラス、採用/却下の記録です。"
                             "表示された Zenz 補正だけでなく、自動ブロック中に内部で"
                             "生成された同じ補正も、最終確定との比較対象になります。\n\n"
                             "フィードバック学習データは full-sequence 単位です。"
                             "単語や文節ごとの学習ではなく、同じ読み全体、同じ文脈クラス、"
                             "同じ補正結果の組み合わせごとに集計します。"
                             "左文脈そのものは保存せず、empty / japanese_only / "
                             "mixed_japanese_ascii / sensitive_like などの"
                             "非可逆な文脈クラスだけを保存します。\n\n"
                             "【いつ採用として記録されるか】\n"
                             "Zenz 補正が表示され、その補正結果を Enter や"
                             "句読点・記号の単打確定などでそのまま確定した場合、"
                             "採用候補として一時保留されます。"
                             "その後、次の実テキスト入力までに Backspace / Escape / "
                             "Revert / Undo などで取り消されなかった場合だけ、"
                             "採用として保存されます。"
                             "また、表示された Zenz 補正を通常変換へ戻した後、または"
                             "自動ブロック中の hidden Zenz 補正に対して、同じ読み全体を"
                             "最終的に同じ値で確定した場合も採用として記録されます。"
                             "hidden match は Zenz feedback の統計だけを更新し、通常の変換"
                             "履歴への追加学習は行いません。\n\n"
                             "【いつ却下として記録されるか】\n"
                             "Zenz 補正が表示された後に Space や候補移動などで"
                             "通常変換へ戻り、最終的に Zenz 補正とは異なる値で"
                             "確定された場合、その Zenz 補正は却下として保存されます。"
                             "自動ブロック中も、hidden Zenz 補正と同じ読み全体を"
                             "異なる値で確定した場合は却下として記録されます。"
                             "これは通常候補を削除する命令ではなく、次回以降の"
                             "候補順位や自動ブロック判定を調整するための"
                             "弱いマイナス信号です。\n\n"
                             "【記録されない操作】\n"
                             "対応する visible / hidden Zenz 観測がない通常変換、通常候補の"
                             "選択、通常変換の確定は、この画面のフィードバック学習スコアには"
                             "影響しません。hidden Zenz の読みより入力が伸びた場合も、"
                             "別の full-sequence として扱い、その古い観測は数えません。"
                             "また、Zenz が通常の変換と同じ値を返した場合、"
                             "出力検証や採用ポリシーで不採用になった場合、"
                             "password / privacy gate で止められた場合も、"
                             "表示済み Zenz 補正としては扱われません。\n\n"
                             "【状態ラベルの意味】\n"
                             "優先スコアあり: 採用・却下を重み付きで見た結果、"
                             "この Zenz 補正を優先候補や保存済み feedback による即時補正として"
                             "再利用できる状態です。\n"
                             "却下スコアあり: 却下履歴により順位を下げる信号があります。"
                             "ただし、手動ブロックや自動ブロックではありません。\n"
                             "却下数優勢: 同じ読み全体・同じ文脈クラス・同じ補正結果で、"
                             "通常却下回数が採用回数を上回っています。"
                             "この場合、auto-block が OFF でも、Zenz feedback による"
                             "優先候補や保存済み feedback による即時補正としては使いません。"
                             "ただし hard block ではないため、Zenz が新しく同じ補正を"
                             "返すこと自体や、通常の候補を消すことはありません。\n"
                             "自動ブロック中: auto-block が ON で、同じ exact 文脈クラスの"
                             "通常却下回数が最低拒否回数以上、かつ拒否割合が最低拒否割合以上"
                             "です。拒否割合は 通常却下 / (採用 + 通常却下) で計算します。"
                             "TSV に hard reject を固定保存するのではなく、現在の設定と"
                             "観測履歴から動的に判定し、hidden match が増えて割合が下がれば"
                             "自動解除されます。\n"
                             "手動ブロック中: この画面で明示的にブロックされた状態です。"
                             "解除したい場合は、該当エントリを削除して必要に応じて"
                             "再学習してください。\n"
                             "中立: 優先にもブロックにも使うだけの有効な信号がない状態です。\n\n"
                             "【短い読みの自動 feedback 制限】\n"
                             "既定では7文字未満の読みは採用・却下履歴を集計しますが、"
                             "保存済み補正の優先・即時適用・自動ブロックには使いません。"
                             "手動ブロックだけは文字数に関係なく有効です。"
                             "対象外かどうかは現在の設定から動的に決まります。\n\n"
                             "【通常の変換履歴との違い】\n"
                             "Zenz の結果を確定した場合、条件によっては通常の変換履歴にも"
                             "反映されます。また、安全に判断できる場合は、直前の通常の"
                             "ライブ変換文節列へ逆投影し、文節列全体を通常変換履歴に近い形で"
                             "反映します。このとき、Zenz が実際に直した文節だけを"
                             "強い選択履歴として扱います。\n\n"
                             "そのため、この画面でフィードバック学習データを削除しても、"
                             "通常の変換履歴にすでに反映された内容は削除されません。"
                             "通常の変換履歴を消したい場合は、設定画面の「辞書」のページにある"
                             "学習履歴のクリアを使用してください。"));
                   });

  QHBoxLayout* search_layout = new QHBoxLayout;
  QLabel* search_label = new QLabel(QString::fromUtf8("検索:"), &dialog);
  QLineEdit* search_edit = new QLineEdit(&dialog);
  search_edit->setPlaceholderText(
      QString::fromUtf8("読み、候補、文脈クラスで絞り込み"));
  search_layout->addWidget(search_label);
  search_layout->addWidget(search_edit);
  root_layout->addLayout(search_layout);

  QTableWidget* table = new QTableWidget(&dialog);
  table->setColumnCount(8);
  table->setHorizontalHeaderLabels(QStringList()
                                   << QString::fromUtf8("読み")
                                   << QString::fromUtf8("候補")
                                   << QString::fromUtf8("文脈クラス")
                                   << QString::fromUtf8("採用")
                                   << QString::fromUtf8("却下")
                                   << QString::fromUtf8("拒否割合")
                                   << QString::fromUtf8("状態")
                                   << QString::fromUtf8("feedback適用"));
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->horizontalHeader()->setStretchLastSection(true);
  root_layout->addWidget(table);

  QLabel* status_label = new QLabel(&dialog);
  root_layout->addWidget(status_label);

  QHBoxLayout* button_layout = new QHBoxLayout;
  QPushButton* import_button =
      new QPushButton(QString::fromUtf8("インポート..."), &dialog);
  QPushButton* export_button =
      new QPushButton(QString::fromUtf8("エクスポート..."), &dialog);
  QPushButton* block_button =
      new QPushButton(QString::fromUtf8("この補正をブロック"), &dialog);
  block_button->setToolTip(QString::fromUtf8(
      "選択した Zenz 補正を今後の補正や候補順位に使われにくくします"));
  QPushButton* delete_button =
      new QPushButton(QString::fromUtf8("選択項目を削除"), &dialog);
  QPushButton* clear_button =
      new QPushButton(QString::fromUtf8("すべて削除"), &dialog);
  QDialogButtonBox* close_buttons =
      new QDialogButtonBox(QDialogButtonBox::Close, &dialog);

  if (QPushButton* close_button =
          close_buttons->button(QDialogButtonBox::Close)) {
    close_button->setText(QString::fromUtf8("閉じる"));
  }

  button_layout->addWidget(import_button);
  button_layout->addWidget(export_button);
  button_layout->addWidget(block_button);
  button_layout->addWidget(delete_button);
  button_layout->addWidget(clear_button);
  button_layout->addStretch();
  button_layout->addWidget(close_buttons);
  root_layout->addLayout(button_layout);

  auto selected_row_is_hard_rejected = [&]() -> bool {
    const int row = table->currentRow();
    if (row < 0) {
      return false;
    }
    QTableWidgetItem* reason_item = table->item(row, 6);
    if (reason_item == nullptr) {
      return false;
    }
    return reason_item->data(Qt::UserRole).toString() ==
           QStringLiteral("feedback_hard_rejected");
  };

  auto update_selection_buttons = [&]() {
    const bool has_selected_row = table->currentRow() >= 0;
    delete_button->setEnabled(has_selected_row);

    if (!has_selected_row) {
      block_button->setText(QString::fromUtf8("この補正をブロック"));
      block_button->setEnabled(false);
      block_button->setToolTip(QString::fromUtf8(
          "選択した Zenz 補正を今後の補正や候補順位に使われにくくします"));
      return;
    }

    if (selected_row_is_hard_rejected()) {
      block_button->setText(QString::fromUtf8("ブロック済み"));
      block_button->setEnabled(false);
      block_button->setToolTip(QString::fromUtf8(
          "この Zenz 補正はすでにブロックされています。"
          "解除する場合は「選択項目を削除」を使用します"));
      return;
    }

    block_button->setText(QString::fromUtf8("この補正をブロック"));
    block_button->setEnabled(true);
    block_button->setToolTip(QString::fromUtf8(
        "選択した Zenz 補正を今後の補正や候補順位に使われにくくします"));
  };

  auto reload_table = [&]() {
    const QString filter = search_edit->text();
    const std::vector<session::ZenzFeedbackEntry> entries =
        store.ListEntries(reuse_policy);

    table->setRowCount(0);

    int visible_count = 0;
    for (const session::ZenzFeedbackEntry& entry : entries) {
      const QString key = ToQString(entry.key);
      const QString value = ToQString(entry.value);
      const QString context_class = ToQString(entry.context_class);

      if (!filter.isEmpty() &&
          !key.contains(filter, Qt::CaseInsensitive) &&
          !value.contains(filter, Qt::CaseInsensitive) &&
          !context_class.contains(filter, Qt::CaseInsensitive)) {
        continue;
      }

      const int row = table->rowCount();
      table->insertRow(row);

      SetTableItem(table, row, 0, key);
      SetTableItem(table, row, 1, value);
      SetTableItem(table, row, 2, context_class);
      SetTableItem(table, row, 3, QString::number(entry.accepted_count));
      SetTableItem(table, row, 4, QString::number(entry.rejected_count));
      SetTableItem(
          table, row, 5,
          entry.hard_rejected
              ? QString::fromUtf8("-")
              : QString::fromUtf8("%1 %")
                    .arg(entry.auto_block_reject_percentage));
      QString feedback_status = FeedbackReasonLabel(entry.reason);
      if (entry.reuse_excluded && entry.auto_blocked) {
        feedback_status = QString::fromUtf8("自動ブロック条件成立");
      }
      SetTableItem(table, row, 6, feedback_status);
      SetTableItem(
          table, row, 7,
          entry.hard_rejected
              ? QString::fromUtf8("手動ブロック有効")
              : entry.reuse_excluded
                    ? QString::fromUtf8("対象外（記録のみ）")
                    : QString::fromUtf8("有効"));
      if (entry.reuse_excluded) {
        table->item(row, 0)->setToolTip(QString::fromUtf8(
            "短い読みのため自動 feedback 適用対象外。記録・集計は継続します。"));
      }

      table->item(row, 0)->setData(Qt::UserRole, key);
      table->item(row, 1)->setData(Qt::UserRole, value);
      table->item(row, 2)->setData(Qt::UserRole, context_class);
      table->item(row, 6)->setData(Qt::UserRole, ToQString(entry.reason));

      ++visible_count;
    }

    table->resizeColumnsToContents();

    const QString auto_block_status =
        reuse_policy.auto_block_policy.enabled
            ? QString::fromUtf8(
                  " / 自動ブロック条件 最低拒否 %1 回 / %2 %")
                  .arg(reuse_policy.auto_block_policy.minimum_reject_count)
                  .arg(reuse_policy.auto_block_policy.minimum_reject_percentage)
            : QString::fromUtf8(" / 自動ブロック OFF");
    const QString min_key_status =
        reuse_policy.minimum_key_length_enabled
            ? QString::fromUtf8(" / 自動feedback %1文字以上")
                  .arg(reuse_policy.minimum_key_length)
            : QString::fromUtf8(" / 読み文字数制限 OFF");
    status_label->setText(
        QString::fromUtf8("表示 %1 件 / 全 %2 件%3%4")
            .arg(visible_count)
            .arg(static_cast<int>(entries.size()))
            .arg(auto_block_status)
            .arg(min_key_status));

    export_button->setEnabled(!entries.empty());
    clear_button->setEnabled(!entries.empty());
    update_selection_buttons();
  };

  QObject::connect(table, &QTableWidget::itemSelectionChanged,
                   &dialog, [&]() {
                     update_selection_buttons();
                   });

  QObject::connect(search_edit, &QLineEdit::textChanged,
                   &dialog, [&](const QString&) {
                     reload_table();
                   });

  QObject::connect(close_buttons, &QDialogButtonBox::rejected,
                   &dialog, &QDialog::reject);

  QObject::connect(export_button, &QPushButton::clicked,
                   &dialog, [&]() {
                     const QString path = QFileDialog::getSaveFileName(
                         &dialog,
                         QString::fromUtf8("フィードバック学習データをエクスポート"),
                         QStringLiteral("zenz_feedback.tsv"),
                         QString::fromUtf8(
                             "TSV ファイル (*.tsv);;すべてのファイル (*)"));
                     if (path.isEmpty()) {
                       return;
                     }

                     if (!store.ExportToFile(path.toUtf8().toStdString())) {
                       ShowJapaneseCritical(
                           &dialog, dialog.windowTitle(),
                           QString::fromUtf8(
                               "フィードバック学習データをエクスポートできませんでした。"));
                       return;
                     }

                     ShowJapaneseInformation(
                         &dialog, dialog.windowTitle(),
                         QString::fromUtf8(
                             "フィードバック学習データをエクスポートしました。"));
                   });

  QObject::connect(import_button, &QPushButton::clicked,
                   &dialog, [&]() {
                     const QString path = QFileDialog::getOpenFileName(
                         &dialog,
                         QString::fromUtf8("フィードバック学習データをインポート"),
                         QString(),
                         QString::fromUtf8(
                             "TSV ファイル (*.tsv);;すべてのファイル (*)"));
                     if (path.isEmpty()) {
                       return;
                     }

                     QMessageBox message_box(&dialog);
                     message_box.setWindowTitle(dialog.windowTitle());
                     message_box.setIcon(QMessageBox::Question);
                     message_box.setText(
                         QString::fromUtf8("フィードバック学習データをインポートします。"));
                     message_box.setInformativeText(
                         QString::fromUtf8(
                             "既存のフィードバック学習データに追加しますか？\n\n"
                             "「追加」: 既存データに追加\n"
                             "「置き換え」: 既存データを削除してから取り込み\n"
                             "「キャンセル」: 中止"));

                     QPushButton* append_button =
                         message_box.addButton(QString::fromUtf8("追加"),
                                               QMessageBox::AcceptRole);
                     QPushButton* replace_button =
                         message_box.addButton(QString::fromUtf8("置き換え"),
                                               QMessageBox::DestructiveRole);
                     QPushButton* cancel_button =
                         message_box.addButton(QString::fromUtf8("キャンセル"),
                                               QMessageBox::RejectRole);

                     message_box.setDefaultButton(append_button);
                     message_box.exec();

                     if (message_box.clickedButton() == cancel_button) {
                       return;
                     }

                     const session::ZenzFeedbackImportMode import_mode =
                         message_box.clickedButton() == replace_button
                             ? session::ZenzFeedbackImportMode::kReplace
                             : session::ZenzFeedbackImportMode::kAppend;

                     if (!store.ImportFromFile(path.toUtf8().toStdString(),
                                               import_mode)) {
                       ShowJapaneseCritical(
                           &dialog, dialog.windowTitle(),
                           QString::fromUtf8(
                               "フィードバック学習データをインポートできませんでした。\n"
                               "ファイル形式が壊れているか、未対応の行が含まれています。"));
                       return;
                     }

                     reload_table();

                     ShowJapaneseInformation(
                         &dialog, dialog.windowTitle(),
                         QString::fromUtf8(
                             "フィードバック学習データをインポートしました。"));
                   });

  QObject::connect(block_button, &QPushButton::clicked,
                   &dialog, [&]() {
                     const int row = table->currentRow();
                     if (row < 0 || selected_row_is_hard_rejected()) {
                       return;
                     }

                     QTableWidgetItem* key_item = table->item(row, 0);
                     QTableWidgetItem* value_item = table->item(row, 1);
                     QTableWidgetItem* context_item = table->item(row, 2);
                     if (key_item == nullptr ||
                         value_item == nullptr ||
                         context_item == nullptr) {
                       return;
                     }

                     const QString key =
                         key_item->data(Qt::UserRole).toString();
                     const QString value =
                         value_item->data(Qt::UserRole).toString();
                     const QString context_class =
                         context_item->data(Qt::UserRole).toString();

                     QMessageBox message_box(&dialog);
                     message_box.setWindowTitle(dialog.windowTitle());
                     message_box.setIcon(QMessageBox::Warning);
                     message_box.setText(
                         QString::fromUtf8("選択した Zenz 補正をブロックしますか？"));
                     message_box.setInformativeText(
                         QString::fromUtf8(
                             "同じ読みと候補の組み合わせは、今後の Zenz 補正や"
                             "候補順位に使われにくくなります。\n\n"
                             "解除したい場合は、この学習エントリを削除してから"
                             "必要に応じて再学習してください。\n\n"
                             "読み: %1\n候補: %2\n文脈クラス: %3")
                             .arg(key, value, context_class));

                     QPushButton* block_confirm_button =
                         message_box.addButton(QString::fromUtf8("ブロック"),
                                               QMessageBox::DestructiveRole);
                     QPushButton* cancel_button =
                         message_box.addButton(QString::fromUtf8("キャンセル"),
                                               QMessageBox::RejectRole);

                     message_box.setDefaultButton(cancel_button);
                     message_box.exec();

                     if (message_box.clickedButton() != block_confirm_button) {
                       return;
                     }

                     if (!store.RecordManualBlock(
                             key.toUtf8().constData(),
                             context_class.toUtf8().constData(),
                             value.toUtf8().constData())) {
                       ShowJapaneseCritical(
                           &dialog, dialog.windowTitle(),
                           QString::fromUtf8(
                               "Zenz 補正のブロックを保存できませんでした。"));
                       return;
                     }

                     reload_table();

                     ShowJapaneseInformation(
                         &dialog, dialog.windowTitle(),
                         QString::fromUtf8(
                             "選択した Zenz 補正をブロックしました。"));
                   });

  QObject::connect(delete_button, &QPushButton::clicked,
                   &dialog, [&]() {
                     const int row = table->currentRow();
                     if (row < 0) {
                       return;
                     }

                     QTableWidgetItem* key_item = table->item(row, 0);
                     QTableWidgetItem* value_item = table->item(row, 1);
                     QTableWidgetItem* context_item = table->item(row, 2);
                     if (key_item == nullptr ||
                         value_item == nullptr ||
                         context_item == nullptr) {
                       return;
                     }

                     const QString key =
                         key_item->data(Qt::UserRole).toString();
                     const QString value =
                         value_item->data(Qt::UserRole).toString();
                     const QString context_class =
                         context_item->data(Qt::UserRole).toString();

                     QMessageBox message_box(&dialog);
                     message_box.setWindowTitle(dialog.windowTitle());
                     message_box.setIcon(QMessageBox::Warning);
                     message_box.setText(
                         QString::fromUtf8("選択したフィードバック学習エントリを削除しますか？"));
                     message_box.setInformativeText(
                         QString::fromUtf8("読み: %1\n候補: %2\n文脈クラス: %3")
                             .arg(key, value, context_class));

                     QPushButton* delete_confirm_button =
                         message_box.addButton(QString::fromUtf8("削除"),
                                               QMessageBox::DestructiveRole);
                     QPushButton* cancel_button =
                         message_box.addButton(QString::fromUtf8("キャンセル"),
                                               QMessageBox::RejectRole);

                     message_box.setDefaultButton(cancel_button);
                     message_box.exec();

                     if (message_box.clickedButton() != delete_confirm_button) {
                       return;
                     }

                     if (!store.DeleteEntry(
                             key.toUtf8().constData(),
                             context_class.toUtf8().constData(),
                             value.toUtf8().constData())) {
                       ShowJapaneseCritical(
                           &dialog, dialog.windowTitle(),
                           QString::fromUtf8(
                               "フィードバック学習エントリを削除できませんでした。"));
                       return;
                     }

                     reload_table();
                   });

  QObject::connect(clear_button, &QPushButton::clicked,
                   &dialog, [&]() {
                     QMessageBox message_box(&dialog);
                     message_box.setWindowTitle(dialog.windowTitle());
                     message_box.setIcon(QMessageBox::Warning);
                     message_box.setText(
                         QString::fromUtf8("フィードバック学習データをすべて削除しますか？"));
                     message_box.setInformativeText(
                         QString::fromUtf8(
                             "この操作は元に戻せません。\n"
                             "通常の変換履歴に追加学習した内容は削除されません。"));

                     QPushButton* clear_confirm_button =
                         message_box.addButton(QString::fromUtf8("すべて削除"),
                                              QMessageBox::DestructiveRole);
                     QPushButton* cancel_button =
                         message_box.addButton(QString::fromUtf8("キャンセル"),
                                               QMessageBox::RejectRole);

                     message_box.setDefaultButton(cancel_button);
                     message_box.exec();

                     if (message_box.clickedButton() != clear_confirm_button) {
                       return;
                     }

                     if (!store.ClearAll()) {
                       ShowJapaneseCritical(
                           &dialog, dialog.windowTitle(),
                           QString::fromUtf8(
                               "フィードバック学習データを削除できませんでした。"));
                       return;
                     }

                     reload_table();
                   });

  reload_table();
  dialog.exec();
}

#ifdef _WIN32
void NotifyDisplayAttributeUpdate() {
  HRESULT coinit_result = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool should_uninitialize =
      (coinit_result == S_OK || coinit_result == S_FALSE);

  if (SUCCEEDED(coinit_result) || coinit_result == RPC_E_CHANGED_MODE) {
    ITfDisplayAttributeMgr *display_attribute_mgr = nullptr;
    const HRESULT hr = ::CoCreateInstance(
        CLSID_TF_DisplayAttributeMgr, nullptr, CLSCTX_INPROC_SERVER,
        IID_ITfDisplayAttributeMgr,
        reinterpret_cast<void **>(&display_attribute_mgr));

    if (SUCCEEDED(hr) && display_attribute_mgr != nullptr) {
      display_attribute_mgr->OnUpdateInfo();
      display_attribute_mgr->Release();
    }
  }

  if (should_uninitialize) {
    ::CoUninitialize();
  }
}
#endif  // _WIN32

void SetComboboxForPreeditMethod(const config::Config &config,
                                 QComboBox *combobox) {
  int index = static_cast<int>(config.preedit_method());
#ifdef _WIN32
  if (config.use_keyboard_to_change_preedit_method()) {
    index += kPreeditMethodSize;
  }
#endif  // _WIN32
  combobox->setCurrentIndex(index);
}

void GetComboboxForPreeditMethod(const QComboBox *combobox,
                                 config::Config *config) {
  int index = combobox->currentIndex();
  if (index >= kPreeditMethodSize) {
    // |use_keyboard_to_change_preedit_method| should be true and
    // |index| should be adjusted to smaller than kPreeditMethodSize.
    config->set_preedit_method(
        static_cast<config::Config_PreeditMethod>(index - kPreeditMethodSize));
    config->set_use_keyboard_to_change_preedit_method(true);
  } else {
    config->set_preedit_method(
        static_cast<config::Config_PreeditMethod>(index));
    config->set_use_keyboard_to_change_preedit_method(false);
  }
}
#ifdef _WIN32

constexpr int kTsfProfileIconIndexDefault = 0;

// These values are TSF language profile icon indices in mozc_tip*.dll, not
// resource IDs.  With the current tip_resource.rc order, IDI_IMM32 is exposed
// as index 0, the black/white monochrome icons are indices 15 and 16, and the
// static high-contrast variant that preserves the black icon silhouette is
// expected at index 17.  Validate the built DLL whenever this list changes.
// Keep these values in sync with resource-order validation
// whenever the TIP icon resource list is changed.
constexpr int kTsfProfileIconIndexSimpleBlack = 15;
constexpr int kTsfProfileIconIndexSimpleWhite = 16;
constexpr int kTsfProfileIconIndexSimpleHighContrast = 17;

constexpr wchar_t kTsfProfileSubKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\"
    L"{10A67BC8-22FA-4A59-90DC-2546652C56BF}\\"
    L"LanguageProfile\\0x00000411\\"
    L"{186F700C-71CF-43FE-A00E-AACB1D9E6D3D}";

bool EndsWithCaseInsensitive(const std::wstring& text,
                             const std::wstring& suffix) {
  if (text.size() < suffix.size()) {
    return false;
  }
  return ::CompareStringOrdinal(
             text.c_str() + text.size() - suffix.size(),
             static_cast<int>(suffix.size()), suffix.c_str(),
             static_cast<int>(suffix.size()), TRUE) == CSTR_EQUAL;
}

int GetTsfProfileIconIndexForImeIconStyle(
    config::Config::WindowsImeIconStyle style) {
  switch (style) {
    case config::Config::WINDOWS_IME_ICON_MONOCHROME_BLACK:
      return kTsfProfileIconIndexSimpleBlack;
    case config::Config::WINDOWS_IME_ICON_MONOCHROME_WHITE:
      return kTsfProfileIconIndexSimpleWhite;
    case config::Config::WINDOWS_IME_ICON_MONOCHROME_HIGH_CONTRAST:
      return kTsfProfileIconIndexSimpleHighContrast;
    case config::Config::WINDOWS_IME_ICON_DEFAULT:
    default:
      return kTsfProfileIconIndexDefault;
  }
}

bool ReadTsfProfileIconState(std::wstring* icon_file,
                             DWORD* icon_index) {
  using RegGetValueWFunction = LSTATUS(WINAPI *)(HKEY, LPCWSTR, LPCWSTR,
                                                 DWORD, LPDWORD, PVOID,
                                                 LPDWORD);

  HMODULE advapi32 = ::LoadLibraryW(L"Advapi32.dll");
  if (advapi32 == nullptr) {
    return false;
  }

  const auto reg_get_value = reinterpret_cast<RegGetValueWFunction>(
      ::GetProcAddress(advapi32, "RegGetValueW"));
  if (reg_get_value == nullptr) {
    ::FreeLibrary(advapi32);
    return false;
  }

  DWORD current_icon_index = 0;
  DWORD icon_index_size = sizeof(current_icon_index);
  const LSTATUS icon_index_status = reg_get_value(
      HKEY_LOCAL_MACHINE, kTsfProfileSubKey, L"IconIndex",
      RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr,
      &current_icon_index, &icon_index_size);

  std::vector<wchar_t> icon_file_buffer(32768);
  DWORD icon_file_size = static_cast<DWORD>(
      icon_file_buffer.size() * sizeof(wchar_t));
  const LSTATUS icon_file_status = reg_get_value(
      HKEY_LOCAL_MACHINE, kTsfProfileSubKey, L"IconFile",
      RRF_RT_ANY | RRF_NOEXPAND | RRF_SUBKEY_WOW6464KEY, nullptr,
      icon_file_buffer.data(), &icon_file_size);

  ::FreeLibrary(advapi32);

  if (icon_index_status != ERROR_SUCCESS ||
      icon_file_status != ERROR_SUCCESS) {
    return false;
  }

  *icon_index = current_icon_index;
  *icon_file = icon_file_buffer.data();
  return true;
}

bool IsTsfProfileIconCurrent(config::Config::WindowsImeIconStyle style) {
  std::wstring icon_file;
  DWORD icon_index = 0;
  if (!ReadTsfProfileIconState(&icon_file, &icon_index)) {
    return false;
  }

  return icon_index ==
             static_cast<DWORD>(GetTsfProfileIconIndexForImeIconStyle(style)) &&
         EndsWithCaseInsensitive(icon_file, L"\\mozc_tip32.dll");
}

const wchar_t* GetTsfProfileIconStyleFlagValue(
    config::Config::WindowsImeIconStyle style) {
  switch (style) {
    case config::Config::WINDOWS_IME_ICON_MONOCHROME_BLACK:
      return L"monochrome_black";
    case config::Config::WINDOWS_IME_ICON_MONOCHROME_WHITE:
      return L"monochrome_white";
    case config::Config::WINDOWS_IME_ICON_MONOCHROME_HIGH_CONTRAST:
      return L"monochrome_high_contrast";
    case config::Config::WINDOWS_IME_ICON_DEFAULT:
    default:
      return L"default";
  }
}

std::wstring GetCurrentExecutablePath() {
  std::vector<wchar_t> buffer(MAX_PATH);
  for (;;) {
    const DWORD length = ::GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0) {
      return std::wstring();
    }
    if (length < buffer.size() - 1) {
      return std::wstring(buffer.data(), length);
    }
    buffer.resize(buffer.size() * 2);
  }
}

std::wstring GetMozcToolExecutablePath() {
  const std::wstring current_executable = GetCurrentExecutablePath();
  if (current_executable.empty()) {
    return std::wstring();
  }

  constexpr wchar_t kMozcToolFileName[] = L"mozc_tool.exe";
  const size_t separator = current_executable.find_last_of(L"\\/");
  const std::wstring current_file_name =
      separator == std::wstring::npos
          ? current_executable
          : current_executable.substr(separator + 1);

  if (::CompareStringOrdinal(
          current_file_name.c_str(),
          static_cast<int>(current_file_name.size()),
          kMozcToolFileName,
          static_cast<int>(std::char_traits<wchar_t>::length(kMozcToolFileName)),
          TRUE) == CSTR_EQUAL) {
    return current_executable;
  }

  if (separator == std::wstring::npos) {
    LOG(ERROR) << "Cannot resolve mozc_tool.exe path from current executable";
    return std::wstring();
  }

  const std::wstring current_dir = current_executable.substr(0, separator);
  const std::wstring mozc_tool = current_dir + L"\\mozc_tool.exe";
  const DWORD attributes = ::GetFileAttributesW(mozc_tool.c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES &&
      (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    return mozc_tool;
  }

  LOG(ERROR) << "mozc_tool.exe is not found next to current executable";
  return std::wstring();
}

bool LaunchElevatedTsfProfileIconUpdate(
    config::Config::WindowsImeIconStyle style) {
  const std::wstring executable_path = GetMozcToolExecutablePath();
  if (executable_path.empty()) {
    return false;
  }

  const std::wstring parameters =
      L"--mode=tsf_profile_icon_style_update --windows_ime_icon_style=" +
      std::wstring(GetTsfProfileIconStyleFlagValue(style));

  SHELLEXECUTEINFOW execute_info = {};
  execute_info.cbSize = sizeof(execute_info);
  execute_info.fMask = SEE_MASK_NOCLOSEPROCESS;
  execute_info.lpVerb = L"runas";
  execute_info.lpFile = executable_path.c_str();
  execute_info.lpParameters = parameters.c_str();
  execute_info.nShow = SW_SHOWNORMAL;

  if (!::ShellExecuteExW(&execute_info) ||
      execute_info.hProcess == nullptr) {
    return false;
  }

  ::WaitForSingleObject(execute_info.hProcess, INFINITE);

  DWORD exit_code = 1;
  const bool got_exit_code =
      ::GetExitCodeProcess(execute_info.hProcess, &exit_code);
  ::CloseHandle(execute_info.hProcess);

  return got_exit_code && exit_code == 0;
}

bool ApplyTsfProfileIconStyle(config::Config::WindowsImeIconStyle style,
                              bool* refresh_succeeded) {
  if (refresh_succeeded != nullptr) {
    *refresh_succeeded = false;
  }

  if (!IsTsfProfileIconCurrent(style) &&
      !LaunchElevatedTsfProfileIconUpdate(style)) {
    return false;
  }

  const bool refreshed = RefreshTsfProfileIcon();
  if (refresh_succeeded != nullptr) {
    *refresh_succeeded = refreshed;
  }
  return true;
}

bool ActivateMozkeyTsfProfile(ITfInputProcessorProfileMgr* profile_mgr,
                             const CLSID& mozc_tip_guid,
                             const GUID& mozc_profile_guid,
                             DWORD sleep_msec) {
  if (profile_mgr == nullptr) {
    return false;
  }

  const HRESULT hr = profile_mgr->ActivateProfile(
      TF_PROFILETYPE_INPUTPROCESSOR, 0x0411, mozc_tip_guid,
      mozc_profile_guid, nullptr, TF_IPPMF_FORSESSION);
  ::Sleep(sleep_msec);
  return SUCCEEDED(hr);
}

bool RefreshTsfProfileIconViaInstalledInputProcessorProfile(
    ITfInputProcessorProfileMgr* profile_mgr,
    const CLSID& mozc_tip_guid,
    const GUID& mozc_profile_guid) {
  if (profile_mgr == nullptr) {
    return false;
  }

  IEnumTfInputProcessorProfiles* profiles = nullptr;
  const HRESULT enum_hr = profile_mgr->EnumProfiles(0x0411, &profiles);
  if (FAILED(enum_hr) || profiles == nullptr) {
    return false;
  }

  bool result = false;
  for (;;) {
    TF_INPUTPROCESSORPROFILE profile = {};
    ULONG fetched = 0;
    const HRESULT next_hr = profiles->Next(1, &profile, &fetched);
    if (next_hr != S_OK || fetched != 1) {
      break;
    }

    if (profile.dwProfileType != TF_PROFILETYPE_INPUTPROCESSOR ||
        profile.langid != 0x0411) {
      continue;
    }

    if (::IsEqualGUID(profile.clsid, mozc_tip_guid) &&
        ::IsEqualGUID(profile.guidProfile, mozc_profile_guid)) {
      continue;
    }

    const HRESULT other_hr = profile_mgr->ActivateProfile(
        TF_PROFILETYPE_INPUTPROCESSOR, profile.langid, profile.clsid,
        profile.guidProfile, nullptr, TF_IPPMF_FORSESSION);
    if (FAILED(other_hr)) {
      continue;
    }

    ::Sleep(700);
    if (ActivateMozkeyTsfProfile(profile_mgr, mozc_tip_guid,
                                 mozc_profile_guid, 500)) {
      result = true;
      break;
    }
  }

  profiles->Release();
  return result;
}

bool RefreshTsfProfileIconViaTemporaryKeyboardLayout(
    ITfInputProcessorProfileMgr* profile_mgr,
    const CLSID& mozc_tip_guid,
    const GUID& mozc_profile_guid) {
  if (profile_mgr == nullptr) {
    return false;
  }

  constexpr DWORD kLoadKeyboardFlags =
      KLF_SUBSTITUTE_OK | KLF_NOTELLSHELL;
  const HKL hkl = ::LoadKeyboardLayoutW(L"00000409", kLoadKeyboardFlags);

  CLSID null_clsid = CLSID_NULL;
  GUID null_guid = GUID_NULL;

  HRESULT keyboard_hr = E_FAIL;
  if (hkl != nullptr) {
    keyboard_hr = profile_mgr->ActivateProfile(
        TF_PROFILETYPE_KEYBOARDLAYOUT, 0x0409, null_clsid, null_guid,
        hkl, TF_IPPMF_FORSESSION);
  }

  ::Sleep(500);
  const bool mozc_activated = ActivateMozkeyTsfProfile(
      profile_mgr, mozc_tip_guid, mozc_profile_guid, 300);

  bool unloaded = true;
  if (hkl != nullptr) {
    unloaded = ::UnloadKeyboardLayout(hkl) != FALSE;
  }

  return SUCCEEDED(keyboard_hr) && mozc_activated && unloaded;
}

bool RefreshTsfProfileIcon() {
  HRESULT coinit_result = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool should_uninitialize =
      (coinit_result == S_OK || coinit_result == S_FALSE);

  bool result = false;
  if (SUCCEEDED(coinit_result) || coinit_result == RPC_E_CHANGED_MODE) {
    ITfInputProcessorProfileMgr* profile_mgr = nullptr;
    const HRESULT create_hr = ::CoCreateInstance(
        CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
        IID_ITfInputProcessorProfileMgr,
        reinterpret_cast<void**>(&profile_mgr));

    if (SUCCEEDED(create_hr) && profile_mgr != nullptr) {
      CLSID mozc_tip_guid = {};
      GUID mozc_profile_guid = {};
      const HRESULT clsid_hr = ::CLSIDFromString(
          L"{10A67BC8-22FA-4A59-90DC-2546652C56BF}", &mozc_tip_guid);
      const HRESULT profile_guid_hr = ::CLSIDFromString(
          L"{186F700C-71CF-43FE-A00E-AACB1D9E6D3D}", &mozc_profile_guid);

      if (SUCCEEDED(clsid_hr) && SUCCEEDED(profile_guid_hr)) {
        result = RefreshTsfProfileIconViaInstalledInputProcessorProfile(
                     profile_mgr, mozc_tip_guid, mozc_profile_guid) ||
                 RefreshTsfProfileIconViaTemporaryKeyboardLayout(
                     profile_mgr, mozc_tip_guid, mozc_profile_guid);
      }

      profile_mgr->Release();
    }
  }

  if (should_uninitialize) {
    ::CoUninitialize();
  }

  return result;
}

#endif  // _WIN32
}  // namespace

// TODO(taku)
// Actually ConvertFromProto and ConvertToProto are almost the same.
// The difference only SET_ and GET_. We would like to unify the twos.
namespace {
// Presets own the entire style, except the enabled state.  Default font and
// automatic placement are intentional parts of each preset.
config::Config::ConversionStatusIndicatorStyle ConversionStatusPreset(int preset) {
  config::Config::ConversionStatusIndicatorStyle style;
  if (preset == 1) {
    style.set_shape(config::Config::CONVERSION_STATUS_CIRCLE);
    style.set_label(config::Config::CONVERSION_STATUS_COLOR_ONLY);
    style.set_height(14);
    style.set_opacity_percent(90);
    style.set_shadow_size(0);
    style.set_shadow_opacity_percent(0);
    style.set_shadow_distance(0);
  } else if (preset == 2) {
    style.set_width(84);
    style.set_height(27);
    style.set_font_size(13);
  }
  return style;
}

// Compare logical values, not SerializeAsString(): proto2 field presence is
// different for freshly created defaults and settings saved by the UI.
bool SameConversionStatusStyle(
    const config::Config::ConversionStatusIndicatorStyle& a,
    const config::Config::ConversionStatusIndicatorStyle& b) {
  return a.shape() == b.shape() && a.label() == b.label() &&
         a.placement() == b.placement() &&
         a.mozc_color() == b.mozc_color() &&
         a.zenz_pending_color() == b.zenz_pending_color() &&
         a.zenz_color() == b.zenz_color() &&
         a.reading_color() == b.reading_color() &&
         a.text_color() == b.text_color() &&
         a.border_color() == b.border_color() &&
         a.width() == b.width() && a.height() == b.height() &&
         a.font_size() == b.font_size() &&
         a.font_family() == b.font_family() &&
         a.corner_radius() == b.corner_radius() &&
         a.border_width() == b.border_width() &&
         a.opacity_percent() == b.opacity_percent() &&
         a.shadow_size() == b.shadow_size() &&
         a.shadow_opacity_percent() == b.shadow_opacity_percent() &&
         a.shadow_angle_degrees() == b.shadow_angle_degrees() &&
         a.shadow_distance() == b.shadow_distance() &&
         a.offset_x() == b.offset_x() && a.offset_y() == b.offset_y() &&
         a.gap() == b.gap();
}

class ConversionStatusPreviewWidget final : public QWidget {
 public:
  explicit ConversionStatusPreviewWidget(QWidget* parent) : QWidget(parent) {
    setFixedHeight(56);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAutoFillBackground(false);
  }
  void Configure(const config::Config::ConversionStatusIndicatorStyle& style) {
    style_.CopyFrom(style);
    update();
  }

 protected:
  void resizeEvent(QResizeEvent* event) override {
    QWidget::resizeEvent(event);
    const int desired = width() < 520 ? 104 : 56;
    if (height() != desired) setFixedHeight(desired);
  }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // Four independent status samples.  At narrow widths, flow into two rows.
    // Neither the host application's preedit nor ruby affects this preview.
    const int columns = width() < 520 ? 2 : 4;
    const int rows = 4 / columns;
    const double cell_width = static_cast<double>(width()) / columns;
    const double cell_height = static_cast<double>(height()) / rows;
    const char* words[4] = {"入力中", "変換", "補正中", "補正済み"};
    const char* symbols[4] = {"あ", "変", "…", "直"};
    const uint32_t colors[4] = {
        style_.reading_color(), style_.mozc_color(),
        style_.zenz_pending_color(), style_.zenz_color()};
    const auto shape = style_.shape();
    const auto mode = shape == config::Config::CONVERSION_STATUS_CIRCLE &&
                              style_.label() == config::Config::CONVERSION_STATUS_FULL_LABEL
                          ? config::Config::CONVERSION_STATUS_SYMBOL : style_.label();
    QFont label_font = font();
    if (!style_.font_family().empty()) {
      label_font.setFamily(QString::fromStdString(style_.font_family()));
    }
    label_font.setPointSize(std::clamp(static_cast<int>(style_.font_size()), 8, 24));
    label_font.setWeight(QFont::Medium);
    const QFontMetrics metrics(label_font);
    const int h = std::clamp(static_cast<int>(style_.height()), 12, 100);
    const int stroke = std::clamp(static_cast<int>(style_.border_width()), 0, 5);
    const int rgb_text = static_cast<int>(style_.text_color());
    const QColor foreground((rgb_text >> 16) & 255, (rgb_text >> 8) & 255,
                            rgb_text & 255);
    const int shadow_size = std::clamp(static_cast<int>(style_.shadow_size()), 0, 15);
    const int shadow_alpha = std::clamp(static_cast<int>(style_.shadow_opacity_percent()), 0, 100);
    const double angle = style_.shadow_angle_degrees() * 3.141592653589793 / 180.0;
    const double distance = style_.shadow_distance();
    const QPointF shadow_shift(std::cos(angle) * distance,
                               std::sin(angle) * distance);
    for (int state = 0; state < 4; ++state) {
      const int col = state % columns;
      const int row = state / columns;
      const QRectF cell(col * cell_width, row * cell_height, cell_width,
                        cell_height);
      p.save();
      p.setClipRect(cell.adjusted(1, 1, -1, -1));
      const QString title = mode == config::Config::CONVERSION_STATUS_COLOR_ONLY
          ? QString() : QString::fromUtf8(
                mode == config::Config::CONVERSION_STATUS_SYMBOL ? symbols[state] : words[state]);
      int w = std::clamp(static_cast<int>(style_.width()), 12, 240);
      if (shape == config::Config::CONVERSION_STATUS_CIRCLE) {
        w = h;
      } else if (!title.isEmpty()) {
        w = std::max(w, metrics.horizontalAdvance(title) + 28);
      }
      // Scale only when a user-selected chip exceeds its cell.  This keeps
      // four large custom labels visible instead of clipping them.
      const double zoom = std::min({1.0,
          (cell.width() - 14) / (w + shadow_size + std::abs(shadow_shift.x()) + 2.0),
          (cell.height() - 6) / (h + shadow_size + std::abs(shadow_shift.y()) + 2.0)});
      p.translate(cell.center().x(), cell.center().y());
      p.scale(std::max(0.1, zoom), std::max(0.1, zoom));
      QRectF chip(-w / 2.0, -h / 2.0, w, h);
      const int radius = shape == config::Config::CONVERSION_STATUS_CIRCLE ||
                                 shape == config::Config::CONVERSION_STATUS_PILL
          ? h / 2 : std::clamp(static_cast<int>(style_.corner_radius()), 0, h / 2);
      if (shadow_size > 0 && shadow_alpha > 0) {
        for (int i = shadow_size; i > 0; --i) {
          QColor shadow(0, 0, 0,
              std::clamp(shadow_alpha * (shadow_size - i + 1) /
                        (shadow_size * 2), 0, 80));
          p.setPen(Qt::NoPen);
          p.setBrush(shadow);
          p.drawRoundedRect(chip.adjusted(-i / 2.0, -i / 2.0,
                                          i / 2.0, i / 2.0).translated(shadow_shift),
                            radius + i / 2.0, radius + i / 2.0);
        }
      }
      p.save();
      p.setOpacity(std::clamp(style_.opacity_percent(), 20u, 100u) / 100.0);
      const uint32_t rgb = colors[state];
      const QColor base((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
      p.setBrush(base);
      if (stroke > 0) {
        const uint32_t border = style_.border_color();
        p.setPen(QPen(QColor((border >> 16) & 255, (border >> 8) & 255,
                             border & 255), stroke));
      } else {
        p.setPen(Qt::NoPen);
      }
      p.drawRoundedRect(chip, radius, radius);
      if (!title.isEmpty()) {
        QRectF label_rect = chip;
        if (shape != config::Config::CONVERSION_STATUS_CIRCLE &&
            mode == config::Config::CONVERSION_STATUS_FULL_LABEL) {
          p.setPen(Qt::NoPen);
          QColor dot = foreground;
          dot.setAlpha(215);
          p.setBrush(dot);
          p.drawEllipse(QPointF(chip.left() + 12, chip.center().y()), 2.5, 2.5);
          label_rect.adjust(17, 0, -3, 0);
        }
        p.setPen(foreground);
        p.setFont(label_font);
        p.drawText(label_rect, Qt::AlignCenter, title);
      }
      p.restore();
      p.restore();
    }
  }

 private:
  config::Config::ConversionStatusIndicatorStyle style_;
};
// Keep the standard palette constants in one place: the live preview and
// "Load light/dark colors" actions must use exactly the same values.
// These are the palettes used by renderer/win32/indicator_window.cc.
struct ModeIndicatorPalette {
  uint32_t background;
  uint32_t border;
  uint32_t shadow;
  uint32_t text;
};

constexpr ModeIndicatorPalette kModeIndicatorLightPalettes[3] = {
    {0xf5f8fc, 0x5c7491, 0x788291, 0x1c2634},
    {0xebfcf8, 0x24968c, 0x69918a, 0x124e48},
    {0xf4f4ff, 0x626cd7, 0x78789b, 0x303469},
};
constexpr ModeIndicatorPalette kModeIndicatorDarkPalettes[3] = {
    {0x1e2634, 0x6082aa, 0x000000, 0xebf2fa},
    {0x14403d, 0x46beb4, 0x000000, 0xf5ffff},
    {0x2a2c46, 0x7e87f5, 0x000000, 0xf5f5ff},
};

// Read the editor controls directly so that the preview includes unsaved
// changes. The real overlay uses BalloonImage/GDI; this is a Qt approximation
// with the same theme colors, nominal geometry and mode labels.
class ModeIndicatorPreviewWidget final : public QWidget {
 public:
  ModeIndicatorPreviewWidget(QWidget* settings, QWidget* parent)
      : QWidget(parent), settings_(settings) {
    setFixedHeight(64);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAutoFillBackground(false);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    const auto& defaults = GetDefaultModeIndicatorCustomStyle();
    auto spin = [this](const char* name, int fallback) {
      const auto* widget = settings_->findChild<QSpinBox*>(name);
      return widget != nullptr ? widget->value() : fallback;
    };
    auto color = [this](const char* name, uint32_t fallback) {
      return GetColorButtonRgb(settings_->findChild<QPushButton*>(name),
                               fallback);
    };
    const auto* theme_combo =
        settings_->findChild<QComboBox*>("modeIndicatorThemeComboBox");
    const int theme = theme_combo != nullptr
        ? theme_combo->currentData().toInt()
        : static_cast<int>(config::Config::WINDOWS_MODE_INDICATOR_THEME_SYSTEM);
    const bool custom = theme ==
        static_cast<int>(config::Config::WINDOWS_MODE_INDICATOR_THEME_CUSTOM);
    const bool dark = renderer::ResolveWindowsModeIndicatorTheme(
        static_cast<config::Config::WindowsModeIndicatorTheme>(theme),
        renderer::GetSystemColorTheme()) == renderer::SystemColorTheme::kDark;

    const ModeIndicatorPalette custom_colors[3] = {
        {color("modeIndicatorAsciiBackgroundColorButton", defaults.ascii_background_color()),
         color("modeIndicatorAsciiBorderColorButton", defaults.ascii_border_color()),
         color("modeIndicatorAsciiShadowColorButton", defaults.ascii_shadow_color()),
         color("modeIndicatorAsciiTextColorButton", defaults.ascii_text_color())},
        {color("modeIndicatorHiraganaBackgroundColorButton", defaults.hiragana_background_color()),
         color("modeIndicatorHiraganaBorderColorButton", defaults.hiragana_border_color()),
         color("modeIndicatorHiraganaShadowColorButton", defaults.hiragana_shadow_color()),
         color("modeIndicatorHiraganaTextColorButton", defaults.hiragana_text_color())},
        {color("modeIndicatorKatakanaBackgroundColorButton", defaults.katakana_background_color()),
         color("modeIndicatorKatakanaBorderColorButton", defaults.katakana_border_color()),
         color("modeIndicatorKatakanaShadowColorButton", defaults.katakana_shadow_color()),
         color("modeIndicatorKatakanaTextColorButton", defaults.katakana_text_color())},
    };
    const ModeIndicatorPalette* palettes = custom ? custom_colors
        : (dark ? kModeIndicatorDarkPalettes : kModeIndicatorLightPalettes);
    const int chip_width = custom
        ? spin("modeIndicatorWidthSpinBox", defaults.width()) : 36;
    const int chip_height = custom
        ? spin("modeIndicatorHeightSpinBox", defaults.height()) : 28;
    const int corner = custom
        ? spin("modeIndicatorCornerRadiusSpinBox", defaults.corner_radius()) : 8;
    const int label_size = custom
        ? spin("modeIndicatorLabelSizeSpinBox", defaults.label_size()) : 12;
    const int border = custom
        ? spin("modeIndicatorBorderThicknessSpinBox", defaults.border_thickness()) : 1;
    const int blur = custom
        ? spin("modeIndicatorShadowBlurSpinBox", defaults.shadow_blur()) : 4;
    const int opacity = custom
        ? spin("modeIndicatorShadowOpacitySpinBox", defaults.shadow_opacity_percent())
        : (dark ? 25 : 22);
    const int shadow_x = custom
        ? spin("modeIndicatorShadowOffsetXSpinBox", defaults.shadow_offset_x()) : 0;
    const int shadow_y = custom
        ? spin("modeIndicatorShadowOffsetYSpinBox", defaults.shadow_offset_y()) : 1;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const double cell_width = width() / 3.0;
    const QString glyphs[3] = {
        QStringLiteral("A"), QString::fromUtf8("あ"), QString::fromUtf8("ア")};
    QFont glyph_font = font();
    glyph_font.setPointSize(std::clamp(label_size, 8, 32));

    for (int i = 0; i < 3; ++i) {
      const QRectF cell(i * cell_width, 0, cell_width, height());
      painter.save();
      painter.setClipRect(cell.adjusted(2, 2, -2, -2));
      const double shadow_extent = blur * 2.0 +
          std::max(std::abs(shadow_x), std::abs(shadow_y));
      const double scale = std::clamp(std::min(
          (cell.width() - 18.0) / (chip_width + shadow_extent + 6.0),
          (cell.height() - 6.0) / (chip_height + shadow_extent + 6.0)),
          0.1, 1.0);
      painter.translate(cell.center().x(), cell.center().y());
      painter.scale(scale, scale);
      const QRectF chip(-chip_width / 2.0, -chip_height / 2.0,
                        chip_width, chip_height);
      const double radius = std::clamp(static_cast<double>(corner), 0.0,
                                       std::min(chip.width(), chip.height()) / 2.0);
      for (int spread = blur; spread > 0 && opacity > 0; --spread) {
        QColor shade = RgbHexToQColor(palettes[i].shadow);
        shade.setAlpha(std::clamp(opacity * (blur - spread + 1) * 255 /
                                  (blur * 100 * 2), 0, 255));
        painter.setPen(Qt::NoPen);
        painter.setBrush(shade);
        painter.drawRoundedRect(
            chip.adjusted(-spread, -spread, spread, spread)
                .translated(shadow_x, shadow_y),
            radius + spread, radius + spread);
      }
      painter.setBrush(RgbHexToQColor(palettes[i].background));
      painter.setPen(border > 0
                         ? QPen(RgbHexToQColor(palettes[i].border), border)
                         : QPen(Qt::NoPen));
      painter.drawRoundedRect(chip, radius, radius);
      painter.setPen(RgbHexToQColor(palettes[i].text));
      painter.setFont(glyph_font);
      painter.drawText(chip, Qt::AlignCenter | Qt::TextSingleLine, glyphs[i]);
      painter.restore();
    }
  }

 private:
  QWidget* settings_;
};

// A settings-only approximation of the renderer output.  This never creates
// a renderer window or writes to ConfigHandler: it reads the unsaved Qt widgets.
class RendererWindowAppearancePreview final : public QWidget {
 public:
  enum class Kind { kCandidate, kSuggestion, kRuby };

  RendererWindowAppearancePreview(QWidget* settings, Kind kind, QWidget* parent)
      : QWidget(parent), settings_(settings), kind_(kind) {
    setFixedHeight(170);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // Covers the settings that scroll under it.
    painter.fillRect(rect(), mio::CurrentTheme().paper);

    auto get_value = [this](const QString& name, int fallback) {
      const QSpinBox* control = settings_->findChild<QSpinBox*>(name);
      return control ? control->value() : fallback;
    };
    auto get_theme = [this](const char* name) {
      return static_cast<config::Config::RendererWindowColorTheme>(
          GetComboCurrentData(FindComboBox(settings_, name),
                              config::Config::RENDERER_WINDOW_COLOR_AUTO));
    };

    const auto system_theme = renderer::GetSystemColorTheme();
    const auto candidate_theme = renderer::ResolveRendererWindowColorTheme(
        get_theme("candidateWindowColorThemeComboBox"), system_theme);
    const auto target_theme = kind_ == Kind::kCandidate
        ? candidate_theme
        : renderer::ResolveDependentRendererWindowColorTheme(
              get_theme(kind_ == Kind::kSuggestion
                            ? "suggestWindowColorThemeComboBox"
                            : "rubyWindowColorThemeComboBox"),
              candidate_theme, system_theme);
    const bool dark = target_theme ==
        config::Config::RENDERER_WINDOW_COLOR_DARK;
    const QString candidate_prefix = QStringLiteral("candidateWindow");
    const auto candidate_palette =
        candidate_theme == config::Config::RENDERER_WINDOW_COLOR_CUSTOM
            ? GetCandidatePaletteButtons(settings_, candidate_prefix,
                                         kLightCandidatePalette)
            : (candidate_theme == config::Config::RENDERER_WINDOW_COLOR_DARK
                   ? kDarkCandidatePalette : kLightCandidatePalette);

    const bool follows_candidate = kind_ != Kind::kCandidate &&
        get_theme(kind_ == Kind::kSuggestion
                      ? "suggestWindowColorThemeComboBox"
                      : "rubyWindowColorThemeComboBox") ==
            config::Config::RENDERER_WINDOW_COLOR_FOLLOW_CANDIDATE;
    CandidateWindowPaletteDefaults candidate_like =
        dark ? kDarkCandidatePalette : kLightCandidatePalette;
    if (kind_ == Kind::kCandidate || follows_candidate) {
      candidate_like = candidate_palette;
    } else if (target_theme == config::Config::RENDERER_WINDOW_COLOR_CUSTOM &&
               kind_ == Kind::kSuggestion) {
      candidate_like = GetCandidatePaletteButtons(
          settings_, QStringLiteral("suggestWindow"), kLightCandidatePalette);
    }
    RubyWindowPaletteDefaults ruby =
        dark ? kDarkRubyPalette : kLightRubyPalette;
    if (follows_candidate) {
      ruby = {candidate_palette.background_color,
              candidate_palette.text_color, candidate_palette.border_color};
    } else if (kind_ == Kind::kRuby &&
               target_theme == config::Config::RENDERER_WINDOW_COLOR_CUSTOM) {
      ruby = GetRubyPaletteButtons(settings_, QStringLiteral("rubyWindow"),
                                   kLightRubyPalette);
    }

    const QString prefix = kind_ == Kind::kCandidate
        ? QStringLiteral("candidateWindow")
        : (kind_ == Kind::kSuggestion
               ? QStringLiteral("suggestWindow")
               : QStringLiteral("rubyWindow"));
    const int size_percent = get_value(prefix + "SizePercentSpinBox", 100);
    const int corner = get_value(prefix + "CornerRadiusSpinBox",
                                 kind_ == Kind::kRuby ? 9 : 6);
    const int opacity = get_value(prefix + "OpacityPercentSpinBox",
                                  kind_ == Kind::kRuby ? 90 : 100);
    const int spread = get_value(prefix + "ShadowSizeSpinBox", 5);
    const int shadow_opacity = get_value(
        prefix + "ShadowOpacityPercentSpinBox", kind_ == Kind::kRuby ? 8 : 10);
    const int distance = get_value(prefix + "ShadowDistanceSpinBox",
                                   kind_ == Kind::kRuby ? 3 : 6);
    const int angle = get_value(prefix + "ShadowAngleDegreesSpinBox", 45);
    int font_weight = 400;
    if (const auto* combo = FindComboBox(
            settings_, (prefix + "FontWeightComboBox").toLatin1().constData())) {
      font_weight = GetComboCurrentData(combo, 400);
    }

    QFont text_font = font();
    const char* font_picker = kind_ == Kind::kCandidate
        ? "candidateWindowFontNameComboBox"
        : (kind_ == Kind::kSuggestion
               ? "suggestWindowFontNameComboBox"
               : "rubyWindowFontNameComboBox");
    if (const QComboBox* font_combo = FindComboBox(settings_, font_picker)) {
      const QString family = font_combo->currentData().toString();
      if (!family.isEmpty()) {
        text_font.setFamily(family);
      }
    }
    text_font.setWeight(static_cast<QFont::Weight>(
        std::clamp(font_weight, 100, 900)));
    const double size_factor = size_percent / 100.0;
    text_font.setPointSizeF(kind_ == Kind::kRuby
        ? std::clamp(13.0 * size_factor, 10.4, 26.0)
        : std::clamp(10.0 * size_factor, 8.0, 18.0));

    // The real Windows ruby window sizes itself to the measured reading text
    // plus horizontal/vertical padding, rather than using a fixed 225x60 box.
    // A short reading makes the representative live-conversion overlay clear.
    const QString ruby_reading = QStringLiteral("きょうは");
    const QString ruby_composition = QStringLiteral("今日は");
    const QFontMetricsF ruby_metrics(text_font);
    // Native ruby spacing uses 144 DPI as its design baseline. Qt measures
    // here in logical pixels, so normalize the spacing for the preview.
    const double ruby_dpi_factor =
        std::clamp(logicalDpiX() / 144.0, 0.5, 2.0);
    const double ruby_pad_x =
        get_value("rubyWindowHorizontalPaddingSpinBox", 14) *
        size_factor * ruby_dpi_factor;
    const double ruby_pad_y =
        get_value("rubyWindowVerticalPaddingSpinBox", 6) *
        size_factor * ruby_dpi_factor;
    const double target_width = kind_ == Kind::kRuby
        ? ruby_metrics.horizontalAdvance(ruby_reading) + 2 * ruby_pad_x
        : 275.0 * size_factor;
    const double target_height = kind_ == Kind::kRuby
        ? ruby_metrics.height() + 2 * ruby_pad_y
        : 107.0 * size_factor;
    const double available_width = std::max(80, width() - 58);
    const double scale = std::min({1.20, available_width / target_width,
                                   (kind_ == Kind::kRuby ? 100.0 : 130.0) /
                                       target_height});
    painter.save();
    painter.translate(width() / 2.0, height() / 2.0);
    painter.scale(scale, scale);
    const QRectF window(-target_width / 2, -target_height / 2,
                        target_width, target_height);
    const double radius = std::clamp<double>(corner, 0.0, 24.0);
    const double radians = angle * 3.141592653589793 / 180.0;
    const double dx = std::cos(radians) * distance;
    const double dy = std::sin(radians) * distance;
    // A lightweight approximate shadow, kept separate from production GDI.
    for (int i = std::min(spread, 16); i >= 1; --i) {
      QColor shade = Qt::black;
      shade.setAlpha(std::clamp(shadow_opacity * 255 /
                                    (100 * std::max(1, std::min(spread, 16))),
                                0, 255));
      painter.setPen(Qt::NoPen);
      painter.setBrush(shade);
      painter.drawRoundedRect(window.adjusted(-i, -i, i, i).translated(dx, dy),
                              radius + i, radius + i);
    }
    painter.setOpacity(opacity / 100.0);
    const QColor background = RgbHexToQColor(
        kind_ == Kind::kRuby ? ruby.background_color
                             : candidate_like.background_color);
    const QColor border = RgbHexToQColor(
        kind_ == Kind::kRuby ? ruby.border_color
                             : candidate_like.border_color);
    const QColor foreground = RgbHexToQColor(
        kind_ == Kind::kRuby ? ruby.text_color
                             : candidate_like.text_color);
    painter.setPen(QPen(border, 1));
    painter.setBrush(background);
    painter.drawRoundedRect(window, radius, radius);

    QPainterPath clip;
    clip.addRoundedRect(window.adjusted(1, 1, -1, -1), radius, radius);
    painter.setClipPath(clip);
    painter.setFont(text_font);
    if (kind_ == Kind::kRuby) {
      const QRectF ruby_text = window.adjusted(
          ruby_pad_x, ruby_pad_y, -ruby_pad_x, -ruby_pad_y);
      painter.setPen(foreground);
      painter.drawText(ruby_text, Qt::AlignCenter | Qt::TextSingleLine,
                       ruby_reading);
      painter.setClipping(false);
      painter.setOpacity(1.0);
      painter.setPen(mio::CurrentTheme().ink);
      // The reading overlay floats above the composition text. The gap is
      // the configured distance from the real composition, not inner padding.
      const double gap = get_value("rubyWindowCompositionGapSpinBox", 4) *
                         size_factor * ruby_dpi_factor;
      QFont composition_font = font();
      composition_font.setPointSizeF(12.0);
      painter.setFont(composition_font);
      const QFontMetricsF composition_metrics(composition_font);
      painter.drawText(QRectF(window.center().x() -
                                  composition_metrics.horizontalAdvance(
                                      ruby_composition) / 2.0,
                              window.bottom() + gap,
                              composition_metrics.horizontalAdvance(
                                  ruby_composition),
                              composition_metrics.height()),
                       Qt::AlignCenter | Qt::TextSingleLine,
                       ruby_composition);
    } else {
      const QString candidates[] = {
          QStringLiteral("今日はいい天気です"),
          QStringLiteral("今日もいい天気です"),
          QStringLiteral("今日は良い天気")};
      const double row_height = (window.height() - 31) / 3.0;
      for (int i = 0; i < 3; ++i) {
        const QRectF row(window.left() + 5,
                         window.top() + 2 + row_height * i,
                         window.width() - 10, row_height);
        if (i == 0) {
          painter.setPen(QPen(RgbHexToQColor(
              candidate_like.selected_border_color), 1));
          painter.setBrush(RgbHexToQColor(
              candidate_like.selected_background_color));
          painter.drawRoundedRect(row, 3, 3);
        }
        const QRectF shortcut(row.left() + 2, row.top() + 2, 24, row.height() - 4);
        painter.fillRect(shortcut, RgbHexToQColor(
            candidate_like.shortcut_background_color));
        painter.setFont(text_font);
        painter.setPen(RgbHexToQColor(candidate_like.shortcut_text_color));
        painter.drawText(shortcut, Qt::AlignCenter,
                         QString::number(i + 1));
        painter.setPen(foreground);
        painter.drawText(row.adjusted(32, 0, -4, 0),
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                         candidates[i]);
      }
      const QRectF footer(window.left() + 1, window.bottom() - 27,
                          window.width() - 2, 26);
      painter.fillRect(footer, RgbHexToQColor(
          candidate_like.footer_background_color));
      painter.setPen(QPen(RgbHexToQColor(
          candidate_like.footer_border_color), 1));
      painter.drawLine(footer.topLeft(), footer.topRight());
      painter.setPen(RgbHexToQColor(candidate_like.footer_text_color));
      QFont footer_font = text_font;
      footer_font.setPointSizeF(std::max(8.0, text_font.pointSizeF() - 1.0));
      painter.setFont(footer_font);
      painter.drawText(footer.adjusted(9, 0, -8, 0),
                       Qt::AlignVCenter | Qt::AlignRight,
                       kind_ == Kind::kCandidate
                           ? QStringLiteral("1 / 3")
                           : QStringLiteral("予測候補"));
      const QRectF track(window.right() - 8, window.top() + 4,
                         4, window.height() - 36);
      painter.fillRect(track, RgbHexToQColor(
          candidate_like.scrollbar_background_color));
      painter.fillRect(QRectF(track.left(), track.top(), 4, track.height() / 2),
                       RgbHexToQColor(candidate_like.scrollbar_indicator_color));
    }
    painter.restore();
  }

 private:
  QWidget* settings_;
  Kind kind_;
};
}  // namespace

void ConfigDialog::UpdateConversionStatusPreview() {
  config::Config config;
  ConvertRendererAppearanceToProto(&config);
  const auto& style = config.conversion_status_indicator_style();
  static_cast<ConversionStatusPreviewWidget*>(conversion_status_preview_)
      ->Configure(style);
  int matching = -1;
  for (int i = 0; i < 3; ++i) {
    if (SameConversionStatusStyle(style, ConversionStatusPreset(i))) {
      matching = i;
      break;
    }
  }
  // 自分で決めた形 is in the list only while it is what is used: choosing it
  // would change nothing.
  QComboBox* preset = FindComboBox(this, "conversionStatusPresetComboBox");
  const QSignalBlocker block(preset);
  const int own = preset->findData(-1);
  if (matching < 0 && own < 0) {
    preset->addItem(QStringLiteral("自分で決めた形"), -1);
  } else if (matching >= 0 && own >= 0) {
    preset->removeItem(own);
  }
  SetComboCurrentData(preset, matching);
}

// ---- 見た目 ----

namespace {
// A name and what is right of it, two pairs in a row.
class Pairs {
 public:
  explicit Pairs(QWidget* parent) : holder_(new QWidget(parent)) {
    grid_ = new QGridLayout(holder_);
    grid_->setContentsMargins(0, 0, 0, 4);
    grid_->setHorizontalSpacing(12);
    grid_->setVerticalSpacing(8);
    grid_->setColumnStretch(0, 1);
    grid_->setColumnMinimumWidth(2, 12);
    grid_->setColumnStretch(3, 1);
  }
  QWidget* holder() const { return holder_; }
  void Add(const QString& name, QWidget* control) {
    const int row = count_ / 2;
    const int column = count_ % 2 * 3;
    grid_->addWidget(new QLabel(name, holder_), row, column);
    grid_->addWidget(control, row, column + 1, Qt::AlignRight);
    ++count_;
  }

 private:
  QWidget* holder_;
  QGridLayout* grid_;
  int count_ = 0;
};

struct NumberField {
  const char* id;
  const char* name;
  int least;
  int most;
  const char* unit;
};
struct ColorField {
  const char* id;
  const char* name;
};

QSpinBox* MakeNumber(QWidget* parent, const NumberField& field) {
  auto* box = new QSpinBox(parent);
  box->setObjectName(QString::fromLatin1(field.id));
  box->setRange(field.least, field.most);
  box->setSuffix(QString::fromUtf8(field.unit));
  box->setAccessibleName(QString::fromUtf8(field.name));
  return box;
}

void AddNumbers(mio::Card* card, const QString& prefix,
                std::initializer_list<NumberField> fields) {
  auto* row = new mio::Row(QString(), QString(), nullptr, card);
  Pairs pairs(row);
  for (const NumberField& field : fields) {
    QSpinBox* box = MakeNumber(row, field);
    box->setObjectName(prefix + QString::fromLatin1(field.id));
    pairs.Add(QString::fromUtf8(field.name), mio::MakeStepper(box, row));
  }
  row->AddBelow(pairs.holder());
  card->Add(row);
}

mio::Select* MakeSelect(QWidget* parent, const QString& id,
                        const QString& name) {
  auto* box = new mio::Select(parent);
  box->setObjectName(id);
  box->setAccessibleName(name);
  return box;
}

mio::Row* AddRow(mio::Card* card, const QString& name, QWidget* control) {
  return card->Add(new mio::Row(name, QString(), control, card));
}

// A heading with a button at its right end.
QPushButton* AddHeadingButton(QVBoxLayout* rows, const QString& heading,
                              const QString& text, const QString& spoken) {
  QWidget* page = rows->parentWidget();
  auto* line = new QHBoxLayout();
  line->addWidget(mio::MakeHeading(heading, page), 1);
  auto* button = new QPushButton(text, page);
  button->setAccessibleName(spoken);
  mio::SetKind(button, mio::Kind::kQuiet);
  line->addWidget(button, 0, Qt::AlignBottom);
  rows->addLayout(line);
  return button;
}

struct ModeColors {
  const char* mode;
  const char* name;
};
constexpr ModeColors kIndicatorModes[] = {
    {"Ascii", "英数"}, {"Hiragana", "ひらがな"}, {"Katakana", "カタカナ"}};
constexpr ColorField kIndicatorColors[] = {
    {"Background", "背景"}, {"Border", "枠"}, {"Text", "文字"}, {"Shadow", "影"}};

void SetModeIndicatorColors(QObject* parent,
                            const ModeIndicatorPalette (&colors)[3]) {
  for (int i = 0; i < 3; ++i) {
    const uint32_t values[] = {colors[i].background, colors[i].border,
                               colors[i].text, colors[i].shadow};
    for (int k = 0; k < 4; ++k) {
      SetColorButton(
          FindButton(parent, QStringLiteral("modeIndicator%1%2ColorButton")
                               .arg(QLatin1String(kIndicatorModes[i].mode),
                                    QLatin1String(kIndicatorColors[k].id))),
          values[k]);
    }
  }
}

}  // namespace

mio::Swatch* ConfigDialog::MakeSwatch(QWidget* parent, const QString& id,
                                      const QString& name) {
  auto* swatch = new mio::Swatch(name, parent);
  swatch->setObjectName(id);
  connect(swatch, &QPushButton::clicked, this, [this, swatch, name]() {
    const QColor color =
        QColorDialog::getColor(RgbHexToQColor(swatch->color()), this, name);
    if (!color.isValid()) return;
    swatch->SetColor(QColorToRgbHex(color));
    SettingChanged();
  });
  return swatch;
}

// The three windows with the same settings: the list of candidates, the
// candidates while typing and the reading over live conversion. What they
// look like stays in sight above their settings.
QWidget* ConfigDialog::BuildWindowLook(QWidget* parent, int index,
                                       QScrollArea* area) {
  constexpr const char* kPrefixes[] = {"candidateWindow", "suggestWindow",
                                       "rubyWindow"};
  const QString prefix = QString::fromLatin1(kPrefixes[index]);
  auto* page = new QWidget(parent);
  auto* rows = new QVBoxLayout(page);
  rows->setContentsMargins(0, 12, 0, 0);
  rows->setSpacing(8);
  auto* preview = new RendererWindowAppearancePreview(
      this, static_cast<RendererWindowAppearancePreview::Kind>(index), page);
  preview->setAccessibleName(QStringLiteral("表示例"));
  rows->addWidget(preview);
  previews_.push_back(preview);
  mio::KeepInSight(preview, area);

  auto* card = new mio::Card(page);
  rows->addWidget(card);
  auto* theme = MakeSelect(card, prefix + QStringLiteral("ColorThemeComboBox"),
                           QStringLiteral("配色"));
  if (index != 0) {
    theme->addItem(QStringLiteral("候補の一覧と同じ"),
                   static_cast<int>(
                       config::Config::RENDERER_WINDOW_COLOR_FOLLOW_CANDIDATE));
  }
  theme->addItem(QStringLiteral("Windows に合わせる"),
                 static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_AUTO));
  theme->addItem(QStringLiteral("明るい"),
                 static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_LIGHT));
  theme->addItem(QStringLiteral("暗い"),
                 static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_DARK));
  const int custom =
      static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_CUSTOM);
  theme->addItem(QStringLiteral("自分で決める"), custom);
  AddRow(card, QStringLiteral("配色"), theme);

  // The colors, only while they are used.
  auto* colors = new mio::Row(QString(), QString(), nullptr, card);
  {
    Pairs pairs(colors);
    if (index == 2) {
      const char* names[] = {"背景", "文字", "枠"};
      for (size_t i = 0; i < std::size(kRubyPaletteButtonNames); ++i) {
        const QString name = QString::fromUtf8(names[i]);
        pairs.Add(name, MakeSwatch(colors, prefix + kRubyPaletteButtonNames[i],
                                   name));
      }
    } else {
      const char* names[] = {"背景",           "文字",
                             "選んだ候補の背景", "選んだ候補の枠",
                             "枠",             "番号の文字",
                             "番号の背景",     "説明の文字",
                             "下の欄の文字",   "下の欄の背景",
                             "下の欄の線",     "スクロールバーの背景",
                             "スクロールバーのつまみ"};
      for (size_t i = 0; i < std::size(kCandidatePaletteButtonNames); ++i) {
        const QString name = QString::fromUtf8(names[i]);
        pairs.Add(name,
                  MakeSwatch(colors, prefix + kCandidatePaletteButtonNames[i],
                             name));
      }
    }
    colors->AddBelow(pairs.holder());
  }
  const auto is_custom = [theme, custom]() {
    return theme->currentData().toInt() == custom;
  };
  ShowWhen(card->Add(colors)->Indent(), is_custom);
  auto* start = new mio::Row(QStringLiteral("用意した配色から始める"),
                             QString(), nullptr, card);
  const auto add_palette = [this, start, prefix, index](
                               const QString& text, int palette) {
    auto* button = new QPushButton(text, start);
    mio::SetKind(button, mio::Kind::kPlain);
    start->Add(button);
    connect(button, &QPushButton::clicked, this, [this, prefix, index,
                                                  palette]() {
      const CandidateWindowPaletteDefaults colors =
          palette == 2 ? GetCandidatePaletteButtons(
                             this, QStringLiteral("candidateWindow"),
                             kLightCandidatePalette)
                       : (palette == 1 ? kDarkCandidatePalette
                                       : kLightCandidatePalette);
      if (index != 2) {
        SetCandidatePaletteButtons(this, prefix, colors);
      } else if (palette == 2) {
        SetRubyPaletteButtons(this, prefix,
                              {colors.background_color, colors.text_color,
                               colors.border_color});
      } else {
        SetRubyPaletteButtons(
            this, prefix, palette == 1 ? kDarkRubyPalette : kLightRubyPalette);
      }
      SettingChanged();
    });
  };
  // The last one added is the first from the left.
  if (index != 0) add_palette(QStringLiteral("候補の一覧と同じ"), 2);
  add_palette(QStringLiteral("暗い"), 1);
  add_palette(QStringLiteral("明るい"), 0);
  ShowWhen(card->Add(start)->Indent(), is_custom);

  auto* size = MakeNumber(card, {"", "大きさ", 80, 300, " %"});
  size->setObjectName(prefix + QStringLiteral("SizePercentSpinBox"));
  AddRow(card, QStringLiteral("大きさ"), mio::MakeStepper(size, card));
  constexpr const char* kFontNames[] = {"candidateWindowFontNameComboBox",
                                        "suggestWindowFontNameComboBox",
                                        "rubyWindowFontNameComboBox"};
  auto* font = MakeSelect(card, QString::fromLatin1(kFontNames[index]),
                          QStringLiteral("フォント"));
  FillFontList(font);
  AddRow(card, QStringLiteral("フォント"), font);
  auto* weight = MakeSelect(card, prefix + QStringLiteral("FontWeightComboBox"),
                            QStringLiteral("文字の太さ"));
  InitializeRendererFontWeightComboBox(weight);
  AddRow(card, QStringLiteral("文字の太さ"), weight);

  if (index == 2) {
    auto* place =
        MakeSelect(card, QStringLiteral("rubyWindowPlacementModeComboBox"),
                   QStringLiteral("出す場所"));
    place->addItem(QStringLiteral("入力している文字の上"),
                   static_cast<int>(config::Config::RUBY_WINDOW_FOLLOW_PREEDIT));
    const int fixed = static_cast<int>(config::Config::RUBY_WINDOW_FIXED_SCREEN);
    place->addItem(QStringLiteral("画面の決まった場所"), fixed);
    AddRow(card, QStringLiteral("出す場所"), place);
    auto* where = new mio::Row(QString(), QString(), nullptr, card);
    Pairs pairs(where);
    for (const NumberField& field :
         {NumberField{"rubyWindowFixedXPercentSpinBox", "左から", 0, 100, " %"},
          NumberField{"rubyWindowFixedYPercentSpinBox", "上から", 0, 100, " %"},
          NumberField{"rubyWindowFixedOffsetXSpinBox", "横にずらす", -400, 400,
                      " px"},
          NumberField{"rubyWindowFixedOffsetYSpinBox", "縦にずらす", -400, 400,
                      " px"},
          NumberField{"rubyWindowFixedWrapWidthPercentSpinBox", "最大の幅", 40,
                      100, " %"}}) {
      pairs.Add(QString::fromUtf8(field.name),
                mio::MakeStepper(MakeNumber(where, field), where));
    }
    where->AddBelow(pairs.holder());
    ShowWhen(card->Add(where)->Indent(), [place, fixed]() {
      return place->currentData().toInt() == fixed;
    });
  }

  mio::Card* more = card->AddMore(QStringLiteral("角・影・余白"), QString());
  if (index == 2) {
    AddNumbers(more, prefix,
               {{"HorizontalPaddingSpinBox", "左右の余白", 0, 40, " px"},
                {"VerticalPaddingSpinBox", "上下の余白", 0, 24, " px"},
                {"CompositionGapSpinBox", "入力文字との間", 0, 32, " px"}});
  }
  AddNumbers(more, prefix,
             {{"CornerRadiusSpinBox", "角の丸み", 0, 24, " px"},
              {"OpacityPercentSpinBox", "不透明度", 20, 100, " %"},
              {"ShadowSizeSpinBox", "影の広がり", 0, 96, " px"},
              {"ShadowOpacityPercentSpinBox", "影の濃さ", 0, 100, " %"},
              {"ShadowDistanceSpinBox", "影の距離", 0, 96, " px"},
              {"ShadowAngleDegreesSpinBox", "影の向き", 0, 359, "°"}});
  rows->addStretch(1);
  return page;
}

void ConfigDialog::BuildAppearancePage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("見た目"));
  QWidget* page = rows->parentWidget();
  auto* area = static_cast<QScrollArea*>(pages_->widget(pages_->count() - 1));

  // The heading of the first section: the tabs name it.
  auto* line = new QHBoxLayout();
  auto* tabs = new QTabBar(page);
  tabs->setDrawBase(false);
  tabs->setExpanding(false);
  tabs->setAccessibleName(QStringLiteral("表示の種類"));
  line->addWidget(tabs, 1);
  auto* reset_windows =
      new QPushButton(QStringLiteral("初期値に戻す"), page);
  reset_windows->setAccessibleName(
      QStringLiteral("候補の一覧・入力中に出る候補・読みの見た目を初期値に戻す"));
  mio::SetKind(reset_windows, mio::Kind::kQuiet);
  line->addWidget(reset_windows);
  connect(reset_windows, &QPushButton::clicked, this,
          [this]() { ResetRendererAppearanceControls(); });
  rows->addLayout(line);
  std::vector<QWidget*> looks;
  const char* names[] = {"候補の一覧", "入力中に出る候補", "読み"};
  for (int i = 0; i < 3; ++i) {
    tabs->addTab(QString::fromUtf8(names[i]));
    looks.push_back(BuildWindowLook(page, i, area));
    looks.back()->setVisible(i == 0);
    rows->addWidget(looks.back());
  }
  connect(tabs, &QTabBar::currentChanged, page, [looks](int chosen) {
    for (int i = 0; i < 3; ++i) looks[i]->setVisible(i == chosen);
  });

  // The text being typed. Windows draws it, where the application lets it.
  rows->addWidget(mio::MakeHeading(
      QStringLiteral("入力中の文字の色"), page,
      QStringLiteral("Chrome や Edge など、アプリによっては反映されません。")));
  auto* card = new mio::Card(page);
  rows->addWidget(card);
  {
    auto* row = new mio::Row(QString(), QString(), nullptr, card);
    auto* table = new QWidget(row);
    auto* grid = new QGridLayout(table);
    grid->setContentsMargins(0, 0, 0, 4);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(0, 1);
    const char* columns[] = {"文字", "背景", "下線"};
    for (int i = 0; i < 3; ++i) {
      auto* name = new QLabel(QString::fromUtf8(columns[i]), table);
      name->setProperty("role", "sub");
      grid->addWidget(name, 0, 1 + 2 * i, 1, 2);
      grid->setColumnMinimumWidth(1 + 2 * i, 24);
      grid->setColumnMinimumWidth(2 + 2 * i, 72);
    }
    struct Line {
      const char* name;
      QCheckBox** use[3];
      mio::Swatch** color[3];
    };
    const Line lines[] = {
        {"変換する前",
         {&inputPreeditTextColorCheckBox, &inputPreeditBackgroundColorCheckBox,
          &inputPreeditUnderlineColorCheckBox},
         {&inputPreeditTextColorButton, &inputPreeditBackgroundColorButton,
          &inputPreeditUnderlineColorButton}},
        {"変換している所",
         {&targetPreeditTextColorCheckBox, &targetPreeditBackgroundColorCheckBox,
          &targetPreeditUnderlineColorCheckBox},
         {&targetPreeditTextColorButton, &targetPreeditBackgroundColorButton,
          &targetPreeditUnderlineColorButton}},
        {"文脈に合わせて直した所",
         {&zenzPreeditTextColorCheckBox, &zenzPreeditBackgroundColorCheckBox,
          &zenzPreeditUnderlineColorCheckBox},
         {&zenzPreeditTextColorButton, &zenzPreeditBackgroundColorButton,
          &zenzPreeditUnderlineColorButton}}};
    for (int i = 0; i < 3; ++i) {
      const QString line_name = QString::fromUtf8(lines[i].name);
      grid->addWidget(new QLabel(line_name, table), 1 + i, 0);
      for (int k = 0; k < 3; ++k) {
        const QString name = QStringLiteral("%1の%2の色").arg(
            line_name, QString::fromUtf8(columns[k]));
        auto* use = new QCheckBox(table);
        use->setAccessibleName(QStringLiteral("%1を変える").arg(name));
        *lines[i].use[k] = use;
        mio::Swatch* color = MakeSwatch(table, QString(), name);
        *lines[i].color[k] = color;
        grid->addWidget(use, 1 + i, 1 + 2 * k);
        grid->addWidget(color, 1 + i, 2 + 2 * k, Qt::AlignLeft);
        EnableWhen(color, [use]() { return use->isChecked(); });
      }
    }
    row->AddBelow(table);
    card->Add(row);
  }
  {
    auto* dim = new mio::Switch(
        QStringLiteral("確定する前のローマ字を薄くする"), card);
    dimPendingRomanInputCheckBox = dim;
    AddRow(card, QStringLiteral("確定する前のローマ字を薄くする"), dim);
    pendingRomanDimnessSpinBox = MakeNumber(card, {"", "薄さ", 0, 100, " %"});
    ShowWhen(AddRow(card, QStringLiteral("薄さ"),
                    mio::MakeStepper(pendingRomanDimnessSpinBox, card))
                 ->Indent(),
             [dim]() { return dim->isChecked(); });
  }

  // あ / A / ア next to the cursor when the mode changes.
  QPushButton* reset_indicator = AddHeadingButton(
      rows, QStringLiteral("入力モードの表示"), QStringLiteral("初期値に戻す"),
      QStringLiteral("入力モードの表示を初期値に戻す"));
  connect(reset_indicator, &QPushButton::clicked, this,
          [this]() { ResetModeIndicatorControls(); });
  card = new mio::Card(page);
  rows->addWidget(card);
  {
    auto* use = new mio::Switch(
        QStringLiteral("モードを切り替えたとき、カーソルの近くに出す"), card);
    useModeIndicator = use;
    AddRow(card, QStringLiteral("モードを切り替えたとき、カーソルの近くに出す"),
           use);
    const auto shown = [use]() { return use->isChecked(); };
    auto* preview = new ModeIndicatorPreviewWidget(this, card);
    preview->setAccessibleName(QStringLiteral("表示例"));
    previews_.push_back(preview);
    ShowWhen(card->Add(new mio::Row(QString(), QString(), nullptr, card))
                 ->AddBelow(preview),
             shown);
    auto* theme = MakeSelect(card, QStringLiteral("modeIndicatorThemeComboBox"),
                             QStringLiteral("配色"));
    modeIndicatorThemeComboBox = theme;
    theme->addItem(
        QStringLiteral("Windows に合わせる"),
        static_cast<int>(config::Config::WINDOWS_MODE_INDICATOR_THEME_SYSTEM));
    theme->addItem(
        QStringLiteral("暗い"),
        static_cast<int>(config::Config::WINDOWS_MODE_INDICATOR_THEME_DARK));
    theme->addItem(
        QStringLiteral("明るい"),
        static_cast<int>(config::Config::WINDOWS_MODE_INDICATOR_THEME_LIGHT));
    const int custom =
        static_cast<int>(config::Config::WINDOWS_MODE_INDICATOR_THEME_CUSTOM);
    theme->addItem(QStringLiteral("自分で決める"), custom);
    ShowWhen(AddRow(card, QStringLiteral("配色"), theme), shown);
    const auto own = [use, theme, custom]() {
      return use->isChecked() && theme->currentData().toInt() == custom;
    };

    auto* colors = new mio::Row(QString(), QString(), nullptr, card);
    auto* table = new QWidget(colors);
    auto* grid = new QGridLayout(table);
    grid->setContentsMargins(0, 0, 0, 4);
    grid->setSpacing(8);
    grid->setColumnStretch(0, 1);
    for (int k = 0; k < 4; ++k) {
      auto* name = new QLabel(QString::fromUtf8(kIndicatorColors[k].name), table);
      name->setProperty("role", "sub");
      grid->addWidget(name, 0, 1 + k);
      grid->setColumnMinimumWidth(1 + k, 72);
    }
    for (int i = 0; i < 3; ++i) {
      const QString mode = QString::fromUtf8(kIndicatorModes[i].name);
      grid->addWidget(new QLabel(mode, table), 1 + i, 0);
      for (int k = 0; k < 4; ++k) {
        grid->addWidget(
            MakeSwatch(table,
                       QStringLiteral("modeIndicator%1%2ColorButton")
                           .arg(QLatin1String(kIndicatorModes[i].mode),
                                QLatin1String(kIndicatorColors[k].id)),
                       QStringLiteral("%1の%2の色").arg(
                           mode, QString::fromUtf8(kIndicatorColors[k].name))),
            1 + i, 1 + k, Qt::AlignLeft);
      }
    }
    colors->AddBelow(table);
    ShowWhen(card->Add(colors)->Indent(), own);
    auto* start = new mio::Row(QStringLiteral("用意した配色から始める"),
                               QString(), nullptr, card);
    for (const bool dark : {true, false}) {
      auto* button = new QPushButton(
          dark ? QStringLiteral("暗い") : QStringLiteral("明るい"), start);
      mio::SetKind(button, mio::Kind::kPlain);
      start->Add(button);
      connect(button, &QPushButton::clicked, this, [this, dark]() {
        SetModeIndicatorColors(this, dark ? kModeIndicatorDarkPalettes
                                    : kModeIndicatorLightPalettes);
        SettingChanged();
      });
    }
    ShowWhen(card->Add(start)->Indent(), own);
    mio::Card* more =
        card->AddMore(QStringLiteral("大きさ・角・影"), QString());
    ShowWhen(more->opener(), own);
    AddNumbers(more, QStringLiteral("modeIndicator"),
               {{"WidthSpinBox", "幅", 20, 96, " px"},
                {"HeightSpinBox", "高さ", 20, 96, " px"},
                {"LabelSizeSpinBox", "文字の大きさ", 8, 32, " pt"},
                {"CornerRadiusSpinBox", "角の丸み", 0, 32, " px"},
                {"BorderThicknessSpinBox", "枠の太さ", 0, 6, " px"},
                {"ShadowBlurSpinBox", "影のぼかし", 0,
                 kMaxModeIndicatorShadowBlur, " px"},
                {"ShadowOpacitySpinBox", "影の濃さ", 0, 100, " %"},
                {"ShadowOffsetXSpinBox", "影を横にずらす", -24, 24, " px"},
                {"ShadowOffsetYSpinBox", "影を縦にずらす", -24, 24, " px"}});
  }

  BuildStatusLook(rows);

  // Next to あ on the task bar.
  rows->addWidget(mio::MakeHeading(QStringLiteral("アイコン"), page));
  card = new mio::Card(page);
  rows->addWidget(card);
  auto* icon = MakeSelect(card, QStringLiteral("windowsImeIconStyleComboBox"),
                          QStringLiteral("タスクバーのアイコン"));
  icon->addItem(QStringLiteral("標準"),
                static_cast<int>(config::Config::WINDOWS_IME_ICON_DEFAULT));
  icon->addItem(
      QStringLiteral("白黒（Windows に合わせる）"),
      static_cast<int>(
          config::Config::WINDOWS_IME_ICON_MONOCHROME_HIGH_CONTRAST));
  icon->addItem(QStringLiteral("黒"),
                static_cast<int>(
                    config::Config::WINDOWS_IME_ICON_MONOCHROME_BLACK));
  icon->addItem(QStringLiteral("白"),
                static_cast<int>(
                    config::Config::WINDOWS_IME_ICON_MONOCHROME_WHITE));
  AddRow(card, QStringLiteral("タスクバーのアイコン"), icon)
      ->Tip(QStringLiteral(
          "変えるときに、管理者の確認が出ることがあります。すぐに変わらない"
          "場合は、Windows を再起動してください。"));
}

// The small label near the text that says how it was converted.
void ConfigDialog::BuildStatusLook(QVBoxLayout* rows) {
  QWidget* page = rows->parentWidget();
  rows->addWidget(mio::MakeHeading(QStringLiteral("変換の状態の表示"), page));
  auto* card = new mio::Card(page);
  rows->addWidget(card);
  auto* use = new mio::Switch(QStringLiteral("入力中の文字の近くに出す"), card);
  use->setObjectName(QStringLiteral("conversionStatusEnabledCheckBox"));
  AddRow(card, QStringLiteral("入力中の文字の近くに出す"), use);
  const auto shown = [use]() { return use->isChecked(); };
  auto* preview = new ConversionStatusPreviewWidget(card);
  preview->setAccessibleName(QStringLiteral("表示例"));
  conversion_status_preview_ = preview;
  ShowWhen(card->Add(new mio::Row(QString(), QString(), nullptr, card))
               ->AddBelow(preview),
           shown);

  // A ready-made look applies at once; any change after it is 自分で決めた形.
  auto* preset =
      MakeSelect(card, QStringLiteral("conversionStatusPresetComboBox"),
                 QStringLiteral("見た目"));
  preset->addItem(QStringLiteral("標準"), 0);
  preset->addItem(QStringLiteral("小さい丸"), 1);
  preset->addItem(QStringLiteral("大きめ"), 2);
  ShowWhen(AddRow(card, QStringLiteral("見た目"), preset), shown);
  connect(preset, QOverload<int>::of(&QComboBox::activated), this,
          [this, preset](int) {
            const int chosen = preset->currentData().toInt();
            if (chosen >= 0) {
              suppress_apply_button_update_ = true;
              SetConversionStatusStyle(ConversionStatusPreset(chosen));
              suppress_apply_button_update_ = false;
            }
            SettingChanged();
          });
  auto* placement =
      MakeSelect(card, QStringLiteral("conversionStatusPlacementComboBox"),
                 QStringLiteral("出す場所"));
  placement->addItem(QStringLiteral("自動"),
                     static_cast<int>(config::Config::CONVERSION_STATUS_AUTO));
  placement->addItem(
      QStringLiteral("読みの横"),
      static_cast<int>(config::Config::CONVERSION_STATUS_RUBY_SIDE));
  placement->addItem(
      QStringLiteral("読みの上"),
      static_cast<int>(config::Config::CONVERSION_STATUS_RUBY_ABOVE));
  placement->addItem(
      QStringLiteral("入力中の文字の上"),
      static_cast<int>(config::Config::CONVERSION_STATUS_PREEDIT_ABOVE));
  placement->addItem(
      QStringLiteral("入力中の文字の下"),
      static_cast<int>(config::Config::CONVERSION_STATUS_PREEDIT_BELOW));
  ShowWhen(AddRow(card, QStringLiteral("出す場所"), placement)
               ->Tip(QStringLiteral("「自動」のほかは、その場所に空きがない"
                                    "ときは出ません。")),
           shown);

  mio::Card* more = card->AddMore(QStringLiteral("形・文字・色"), QString());
  ShowWhen(more->opener(), shown);
  auto* shape = MakeSelect(more, QStringLiteral("conversionStatusShapeComboBox"),
                           QStringLiteral("形"));
  shape->addItem(QStringLiteral("横長の丸"),
                 static_cast<int>(config::Config::CONVERSION_STATUS_PILL));
  shape->addItem(QStringLiteral("丸"),
                 static_cast<int>(config::Config::CONVERSION_STATUS_CIRCLE));
  shape->addItem(
      QStringLiteral("四角"),
      static_cast<int>(config::Config::CONVERSION_STATUS_ROUNDED_RECT));
  AddRow(more, QStringLiteral("形"), shape);
  auto* label = MakeSelect(more, QStringLiteral("conversionStatusLabelComboBox"),
                           QStringLiteral("中に出すもの"));
  label->addItem(
      QStringLiteral("言葉"),
      static_cast<int>(config::Config::CONVERSION_STATUS_FULL_LABEL));
  label->addItem(QStringLiteral("1文字"),
                 static_cast<int>(config::Config::CONVERSION_STATUS_SYMBOL));
  label->addItem(
      QStringLiteral("色だけ"),
      static_cast<int>(config::Config::CONVERSION_STATUS_COLOR_ONLY));
  AddRow(more, QStringLiteral("中に出すもの"), label);
  auto* font = MakeSelect(more, QStringLiteral("conversionStatusFontComboBox"),
                          QStringLiteral("フォント"));
  FillFontList(font);
  AddRow(more, QStringLiteral("フォント"), font);
  auto* colors = new mio::Row(QString(), QString(), nullptr, more);
  Pairs pairs(colors);
  for (const ColorField& field :
       {ColorField{"conversionStatusReadingColorButton", "入力中の色"},
        ColorField{"conversionStatusMozcColorButton", "変換した所の色"},
        ColorField{"conversionStatusPendingColorButton", "補正中の色"},
        ColorField{"conversionStatusZenzColorButton", "補正した所の色"},
        ColorField{"conversionStatusTextColorButton", "文字の色"},
        ColorField{"conversionStatusBorderColorButton", "枠の色"}}) {
    const QString name = QString::fromUtf8(field.name);
    pairs.Add(name, MakeSwatch(colors, QString::fromLatin1(field.id), name));
  }
  colors->AddBelow(pairs.holder());
  more->Add(colors);
  more = card->AddMore(QStringLiteral("大きさ・影・位置"), QString());
  ShowWhen(more->opener(), shown);
  AddNumbers(more, QStringLiteral("conversionStatus"),
             {{"WidthSpinBox", "最小の幅", 12, 240, " px"},
              {"HeightSpinBox", "高さ", 12, 100, " px"},
              {"FontSizeSpinBox", "文字の大きさ", 8, 24, " pt"},
              {"OpacitySpinBox", "不透明度", 20, 100, " %"},
              {"CornerSpinBox", "角の丸み", 0, 50, " px"},
              {"BorderWidthSpinBox", "枠の太さ", 0, 5, " px"},
              {"ShadowSizeSpinBox", "影のぼかし", 0, 24, " px"},
              {"ShadowOpacitySpinBox", "影の濃さ", 0, 100, " %"},
              {"ShadowDistanceSpinBox", "影の距離", 0, 24, " px"},
              {"ShadowAngleSpinBox", "影の向き", 0, 359, "°"},
              {"OffsetXSpinBox", "横にずらす", -100, 100, " px"},
              {"OffsetYSpinBox", "縦にずらす", -100, 100, " px"},
              {"GapSpinBox", "文字との間", 0, 60, " px"}});
}

void ConfigDialog::SetConversionStatusStyle(
    const config::Config::ConversionStatusIndicatorStyle& style) {
  SetComboCurrentData(FindComboBox(this, "conversionStatusShapeComboBox"),
                      static_cast<int>(style.shape()));
  SetComboCurrentData(FindComboBox(this, "conversionStatusLabelComboBox"),
                      static_cast<int>(style.label()));
  SetComboCurrentData(FindComboBox(this, "conversionStatusPlacementComboBox"),
                      static_cast<int>(style.placement()));
  SetComboBoxCurrentFontNameOrAdd(
      FindComboBox(this, "conversionStatusFontComboBox"),
      QString::fromStdString(style.font_family()));
  const struct {
    const char* id;
    int value;
  } numbers[] = {
      {"conversionStatusWidthSpinBox", static_cast<int>(style.width())},
      {"conversionStatusHeightSpinBox", static_cast<int>(style.height())},
      {"conversionStatusFontSizeSpinBox", static_cast<int>(style.font_size())},
      {"conversionStatusCornerSpinBox",
       static_cast<int>(style.corner_radius())},
      {"conversionStatusBorderWidthSpinBox",
       static_cast<int>(style.border_width())},
      {"conversionStatusOpacitySpinBox",
       static_cast<int>(style.opacity_percent())},
      {"conversionStatusShadowSizeSpinBox",
       static_cast<int>(style.shadow_size())},
      {"conversionStatusShadowOpacitySpinBox",
       static_cast<int>(style.shadow_opacity_percent())},
      {"conversionStatusShadowAngleSpinBox",
       static_cast<int>(style.shadow_angle_degrees())},
      {"conversionStatusShadowDistanceSpinBox",
       static_cast<int>(style.shadow_distance())},
      {"conversionStatusOffsetXSpinBox", static_cast<int>(style.offset_x())},
      {"conversionStatusOffsetYSpinBox", static_cast<int>(style.offset_y())},
      {"conversionStatusGapSpinBox", static_cast<int>(style.gap())},
  };
  for (const auto& number : numbers) {
    FindSpinBox(this, number.id)->setValue(number.value);
  }
  const struct {
    const char* id;
    uint32_t rgb;
  } colors[] = {
      {"conversionStatusMozcColorButton", style.mozc_color()},
      {"conversionStatusPendingColorButton", style.zenz_pending_color()},
      {"conversionStatusZenzColorButton", style.zenz_color()},
      {"conversionStatusReadingColorButton", style.reading_color()},
      {"conversionStatusTextColorButton", style.text_color()},
      {"conversionStatusBorderColorButton", style.border_color()},
  };
  for (const auto& color : colors) {
    SetColorButton(FindButton(this, QString::fromLatin1(color.id)), color.rgb);
  }
}

void ConfigDialog::SetModeIndicatorStyle(
    const config::Config::WindowsModeIndicatorCustomStyle& style) {
  const ModeIndicatorPalette colors[3] = {
       {style.ascii_background_color(), style.ascii_border_color(),
        style.ascii_shadow_color(), style.ascii_text_color()},
       {style.hiragana_background_color(), style.hiragana_border_color(),
        style.hiragana_shadow_color(), style.hiragana_text_color()},
       {style.katakana_background_color(), style.katakana_border_color(),
        style.katakana_shadow_color(), style.katakana_text_color()}};
  SetModeIndicatorColors(this, colors);
  const struct {
    const char* id;
    int value;
  } numbers[] = {
      {"modeIndicatorWidthSpinBox", static_cast<int>(style.width())},
      {"modeIndicatorHeightSpinBox", static_cast<int>(style.height())},
      {"modeIndicatorCornerRadiusSpinBox",
       static_cast<int>(style.corner_radius())},
      {"modeIndicatorLabelSizeSpinBox", static_cast<int>(style.label_size())},
      {"modeIndicatorBorderThicknessSpinBox",
       static_cast<int>(style.border_thickness())},
      {"modeIndicatorShadowBlurSpinBox", static_cast<int>(style.shadow_blur())},
      {"modeIndicatorShadowOpacitySpinBox",
       static_cast<int>(style.shadow_opacity_percent())},
      {"modeIndicatorShadowOffsetXSpinBox", style.shadow_offset_x()},
      {"modeIndicatorShadowOffsetYSpinBox", style.shadow_offset_y()},
  };
  for (const auto& number : numbers) {
    FindSpinBox(this, number.id)->setValue(number.value);
  }
}

void ConfigDialog::ResetModeIndicatorControls() {
  SetModeIndicatorStyle(GetDefaultModeIndicatorCustomStyle());
  SetComboCurrentData(
      modeIndicatorThemeComboBox,
      static_cast<int>(config::Config::WINDOWS_MODE_INDICATOR_THEME_SYSTEM));
  SettingChanged();
}

void ConfigDialog::ConvertFromProto(const config::Config &config) {
  // Loading settings is not a user toggle. Resolve conflicting legacy values
  // explicitly, then refresh dependent controls after all values are loaded.
  const QSignalBlocker block_live_conversion(liveConversionCheckBox);
  const QSignalBlocker block_auto_conversion(useAutoConversion);
  const QSignalBlocker block_direct_commit(useDirectCommit);
  base_config_ = config;
  // tab1
  SetComboboxForPreeditMethod(config, inputModeComboBox);
  SET_COMBOBOX(punctuationsSettingComboBox, PunctuationMethod,
               punctuation_method);
  SET_COMBOBOX(symbolsSettingComboBox, SymbolMethod, symbol_method);
  SET_COMBOBOX(spaceCharacterFormComboBox, FundamentalCharacterForm,
               space_character_form);
  SET_COMBOBOX(selectionShortcutModeComboBox, SelectionShortcut,
               selection_shortcut);
  SET_COMBOBOX(numpadCharacterFormComboBox, NumpadCharacterForm,
               numpad_character_form);
  SET_COMBOBOX(keymapSettingComboBox, SessionKeymap, session_keymap);

  custom_keymap_table_ = config.custom_keymap_table();
  custom_roman_table_ = config.custom_roman_table();
  roman_table_preset_id_ = config.roman_table_preset_id();
  RefreshRomanPresetUi();

  // tab2
  SET_COMBOBOX(historyLearningLevelComboBox, HistoryLearningLevel,
               history_learning_level);
  // Invert only the UI. The persisted field and its default remain unchanged,
  // so existing user choices retain their semantics without a migration.
  deleteLearningOnCommitUndoCheckBox->setChecked(
      !config.preserve_learning_on_commit_undo());
  SET_CHECKBOX(singleKanjiConversionCheckBox, use_single_kanji_conversion);
  SET_CHECKBOX(symbolConversionCheckBox, use_symbol_conversion);
  SET_CHECKBOX(emoticonConversionCheckBox, use_emoticon_conversion);
  SET_CHECKBOX(dateConversionCheckBox, use_date_conversion);
  SET_CHECKBOX(emojiConversionCheckBox, use_emoji_conversion);
  SET_CHECKBOX(numberConversionCheckBox, use_number_conversion);
  SET_CHECKBOX(calculatorCheckBox, use_calculator);
  SET_CHECKBOX(t13nConversionCheckBox, use_t13n_conversion);
  SET_CHECKBOX(zipcodeConversionCheckBox, use_zip_code_conversion);
  SET_CHECKBOX(spellingCorrectionCheckBox, use_spelling_correction);
  external_dictionary_enabled_->setChecked(config.enable_external_dictionary());
  // The master switch is the inverted "next word" setting (see the tab).
  rwy_master_->setChecked(config.run_with_you_continuation());
  rwy_app_learning_->setChecked(config.run_with_you_app_learning());
  rwy_english_->setChecked(config.run_with_you_english_candidates());
  rwy_learn_notice_->setChecked(config.run_with_you_learn_notice());
  rwy_number_format_->setChecked(config.run_with_you_number_format());
  rwy_typo_->setChecked(config.run_with_you_typo_suggest());
  rwy_typo_fix_->setChecked(config.run_with_you_typo_fix());
  rwy_typing_history_->setChecked(config.run_with_you_typing_history());
  rwy_copy_shelf_->setChecked(config.run_with_you_copy_shelf());
  rwy_copy_shelf_downloads_->setChecked(
      config.run_with_you_copy_shelf_downloads());
  rwy_copy_shelf_stay_closed_->setChecked(
      config.run_with_you_copy_shelf_stay_closed());
  rwy_copy_shelf_search_->setChecked(config.run_with_you_copy_shelf_search());
  rwy_copy_shelf_screen_text_->setChecked(
      config.run_with_you_copy_shelf_screen_text());
  rwy_copy_shelf_multi_paste_->setChecked(
      config.run_with_you_copy_shelf_multi_paste());
  rwy_copy_shelf_templates_->setChecked(
      config.run_with_you_copy_shelf_templates());
  rwy_monthly_recap_->setChecked(config.run_with_you_monthly_recap());
  rwy_typing_history_exclude_->setText(QString::fromStdString(
      config.run_with_you_typing_history_exclude_apps()));
  {
    int index = rwy_copy_shelf_seconds_->findData(
        static_cast<int>(config.run_with_you_copy_shelf_seconds()));
    if (index < 0) index = rwy_copy_shelf_seconds_->findData(30);
    rwy_copy_shelf_seconds_->setCurrentIndex(index);
  }
  {
    const uint32_t minutes = config.run_with_you_typing_history_minutes();
    int index = rwy_typing_history_minutes_->findData(static_cast<int>(minutes));
    if (index < 0) index = rwy_typing_history_minutes_->findData(1440);
    rwy_typing_history_minutes_->setCurrentIndex(index);
  }
  rwy_rewrite_menu_->setChecked(config.run_with_you_rewrite_menu());
  rwy_kana_helpers_->setChecked(config.run_with_you_kana_helpers());
  rwy_zenz_topic_->setChecked(config.run_with_you_zenz_topic());
  rwy_inline_->setChecked(config.run_with_you_inline_completion());
  rwy_inline_accept_->setCurrentIndex(
      static_cast<int>(config.run_with_you_inline_accept_key()));
  rwy_number_fullwidth_->setChecked(config.run_with_you_number_fullwidth());
  rwy_number_comma_->setChecked(config.run_with_you_number_comma());
  rwy_my_info_->setChecked(config.run_with_you_my_info());
  rwy_copy_size_->setValue(static_cast<int>(config.run_with_you_copy_history_size()));
  external_dictionary_sources_ = config::GetExternalDictionarySources(config);
  ShowExternalDictionaryCount();

  // InfoListConfig
  localUsageDictionaryCheckBox->setChecked(
      config.information_list_config().use_local_usage_dictionary());

  // tab3
  SET_CHECKBOX(autoSwitchCompositionMode, auto_switch_composition_mode);
  SET_CHECKBOX(enableEnglishExceptionsCheckBox,
               enable_english_input_exceptions);
  english_input_exceptions_.clear();
  for (const auto& entry : config.english_input_exceptions()) {
    english_input_exceptions_.push_back(entry);
  }

  liveConversionCheckBox->setChecked(config.use_live_conversion() &&
                                     !config.use_auto_conversion());
  SET_CHECKBOX(showCandidateWindowOnInitialConversionCheckBox,
               show_candidate_window_on_initial_conversion);

  const uint32_t live_conversion_delay_msec =
      config.has_live_conversion_delay_msec()
          ? config.live_conversion_delay_msec()
          : kDefaultLiveConversionDelayMsec;
  liveConversionDelaySpinBox->setValue(
      static_cast<int>(
          std::clamp(live_conversion_delay_msec,
                     0u,
                     kMaxLiveConversionDelayMsec)));

  const uint32_t live_conversion_min_key_length =
      config.has_live_conversion_min_key_length()
          ? config.live_conversion_min_key_length()
          : kDefaultLiveConversionMinKeyLength;
  liveConversionMinKeyLengthSpinBox->setValue(
      static_cast<int>(
          std::clamp(live_conversion_min_key_length,
                     kMinLiveConversionMinKeyLength,
                     kMaxLiveConversionMinKeyLength)));

  SET_CHECKBOX(showLiveConversionRubyWindow,
               show_live_conversion_ruby_window);

  SET_CHECKBOX(zenzLiveCorrectionCheckBox, use_zenz_live_correction);
  SET_CHECKBOX(zenzStrictReadingPreservationCheckBox,
               use_zenz_strict_reading_preservation);
  // Invert only the UI: the persisted field remains an opt-in for emoji changes.
  zenzSuppressEmojiChangesCheckBox->setChecked(
      !config.allow_zenz_emoji_changes());
  SET_CHECKBOX(zenzDeferLiveConversionDisplayCheckBox,
               defer_live_conversion_display_until_zenz_result);

  const uint32_t zenz_live_correction_delay_msec =
      config.has_zenz_live_correction_delay_msec()
          ? config.zenz_live_correction_delay_msec()
          : kDefaultZenzLiveCorrectionDelayMsec;
  zenzLiveCorrectionDelaySpinBox->setValue(
      static_cast<int>(
          std::clamp(zenz_live_correction_delay_msec,
                     0u,
                     kMaxZenzLiveCorrectionDelayMsec)));

  const uint32_t zenz_deferred_presentation_timeout_msec =
      config.has_zenz_deferred_presentation_timeout_msec()
          ? config.zenz_deferred_presentation_timeout_msec()
          : kDefaultZenzDeferredPresentationTimeoutMsec;
  zenzDeferredPresentationTimeoutSpinBox->setValue(
      static_cast<int>(
          std::clamp(zenz_deferred_presentation_timeout_msec,
                     kMinZenzDeferredPresentationTimeoutMsec,
                     kMaxZenzDeferredPresentationTimeoutMsec)));

  const uint32_t zenz_live_correction_min_key_length =
      config.has_zenz_live_correction_min_key_length()
          ? config.zenz_live_correction_min_key_length()
          : kDefaultZenzLiveCorrectionMinKeyLength;
  zenzLiveCorrectionMinKeyLengthSpinBox->setValue(
      static_cast<int>(
          std::clamp(zenz_live_correction_min_key_length,
                     kMinZenzLiveCorrectionMinKeyLength,
                     kMaxZenzLiveCorrectionMinKeyLength)));

  zenzLiveCorrectionProfileLineEdit->setText(
      ToQString(config.zenz_live_correction_profile()));
  zenzLiveCorrectionTopicLineEdit->setText(
      ToQString(config.zenz_live_correction_topic()));
  zenzLiveCorrectionStyleLineEdit->setText(
      ToQString(config.zenz_live_correction_style()));
  zenzLiveCorrectionSettingsLineEdit->setText(
      ToQString(config.zenz_live_correction_settings()));

  SET_CHECKBOX(zenzLiveCorrectionRightContextCheckBox,
               use_zenz_live_correction_right_context);
  const uint32_t zenz_live_correction_right_context_length =
      config.zenz_live_correction_right_context_length();
  zenzLiveCorrectionRightContextLengthSpinBox->setValue(
      static_cast<int>(
          std::clamp(zenz_live_correction_right_context_length,
                     0u,
                     kMaxZenzLiveCorrectionRightContextLength)));

  SET_CHECKBOX(zenzFeedbackRecordingCheckBox, use_zenz_feedback_recording);
  SET_CHECKBOX(zenzFeedbackReuseCheckBox, use_zenz_feedback_reuse);
  SET_CHECKBOX(zenzMozcHistoryLearningCheckBox,
               use_zenz_mozc_history_learning);
  SET_CHECKBOX(zenzFeedbackMinKeyLengthCheckBox,
               use_zenz_feedback_min_key_length);
  zenzFeedbackMinKeyLengthSpinBox->setValue(static_cast<int>(
      std::clamp<uint32_t>(config.zenz_feedback_min_key_length(), 1, 20)));

  SET_CHECKBOX(zenzFeedbackAutoBlockCheckBox,
               use_zenz_auto_block_rejected_correction);
  const uint32_t zenz_auto_block_minimum_reject_count =
      config.has_zenz_auto_block_reject_threshold()
          ? config.zenz_auto_block_reject_threshold()
          : kDefaultZenzAutoBlockMinimumRejectCount;
  zenzFeedbackAutoBlockRejectThresholdSpinBox->setValue(
      static_cast<int>(
          std::clamp(zenz_auto_block_minimum_reject_count,
                     kMinZenzAutoBlockMinimumRejectCount,
                     kMaxZenzAutoBlockMinimumRejectCount)));
  const uint32_t zenz_auto_block_minimum_reject_percentage =
      config.has_zenz_auto_block_minimum_reject_percentage()
          ? config.zenz_auto_block_minimum_reject_percentage()
          : kDefaultZenzAutoBlockMinimumRejectPercentage;
  zenzFeedbackAutoBlockMinimumRejectPercentageSpinBox->setValue(
      static_cast<int>(
          std::clamp(zenz_auto_block_minimum_reject_percentage,
                     kMinZenzAutoBlockMinimumRejectPercentage,
                     kMaxZenzAutoBlockMinimumRejectPercentage)));
  SET_CHECKBOX(useAutoConversion, use_auto_conversion);
  kutenCheckBox->setChecked(config.auto_conversion_key() &
                            config::Config::AUTO_CONVERSION_KUTEN);
  toutenCheckBox->setChecked(config.auto_conversion_key() &
                             config::Config::AUTO_CONVERSION_TOUTEN);
  questionMarkCheckBox->setChecked(
      config.auto_conversion_key() &
      config::Config::AUTO_CONVERSION_QUESTION_MARK);
  exclamationMarkCheckBox->setChecked(
      config.auto_conversion_key() &
      config::Config::AUTO_CONVERSION_EXCLAMATION_MARK);

  useDirectCommit->setChecked(config.use_direct_commit() &&
                              !config.use_auto_conversion());
  directCommitKutenCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_KUTEN);
  directCommitToutenCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_TOUTEN);
  directCommitQuestionMarkCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_QUESTION_MARK);
  directCommitExclamationMarkCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_EXCLAMATION_MARK);
  directCommitOpenParenthesisCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_OPEN_PARENTHESIS);
  directCommitCloseParenthesisCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_CLOSE_PARENTHESIS);
  directCommitOpenBracketCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_OPEN_BRACKET);
  directCommitCloseBracketCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_CLOSE_BRACKET);
  directCommitMiddleDotCheckBox->setChecked(
      config.direct_commit_key() &
      config::Config::DIRECT_COMMIT_MIDDLE_DOT);

  SET_COMBOBOX(shiftKeyModeSwitchComboBox, ShiftKeyModeSwitch,
               shift_key_mode_switch);

  SET_CHECKBOX(useModeIndicator, use_mode_indicator);
  SetComboCurrentData(
      modeIndicatorThemeComboBox,
      static_cast<int>(config.windows_mode_indicator_theme()));
  SetModeIndicatorStyle(config.windows_mode_indicator_custom_style());
  SetComboCurrentData(
      FindComboBox(this, "windowsImeIconStyleComboBox"),
      static_cast<int>(config.windows_ime_icon_style()));

  ConvertRendererAppearanceFromProto(config);

  // New window-specific fonts inherit the original shared font if absent.
  // An explicitly saved empty value selects the system font independently.
  const std::string& legacy_font_name = config.candidate_ruby_font_name();
  SetComboBoxCurrentFontNameOrAdd(
      FindComboBox(this, "candidateWindowFontNameComboBox"),
      QString::fromUtf8((config.has_candidate_window_font_name()
                             ? config.candidate_window_font_name()
                             : legacy_font_name).c_str()));
  if (QComboBox* combo = FindComboBox(this, "suggestWindowFontNameComboBox")) {
    SetComboBoxCurrentFontNameOrAdd(
        combo, QString::fromUtf8((config.has_suggest_window_font_name()
                                     ? config.suggest_window_font_name()
                                     : legacy_font_name).c_str()));
  }
  if (QComboBox* combo = FindComboBox(this, "rubyWindowFontNameComboBox")) {
    SetComboBoxCurrentFontNameOrAdd(
        combo, QString::fromUtf8((config.has_ruby_window_font_name()
                                     ? config.ruby_window_font_name()
                                     : legacy_font_name).c_str()));
  }

  SET_CHECKBOX(dimPendingRomanInputCheckBox, dim_pending_roman_input);
  const uint32_t pending_roman_dimness_percent =
      config.has_pending_roman_dimness_percent()
          ? config.pending_roman_dimness_percent()
          : kDefaultPendingRomanDimnessPercent;
  pendingRomanDimnessSpinBox->setValue(
      static_cast<int>(std::clamp(
          pending_roman_dimness_percent,
          kMinPendingRomanDimnessPercent,
          kMaxPendingRomanDimnessPercent)));

  SET_CHECKBOX(inputPreeditTextColorCheckBox, use_custom_preedit_text_color);
  SetColorButton(inputPreeditTextColorButton, config.preedit_text_color());

  SET_CHECKBOX(inputPreeditBackgroundColorCheckBox,
              use_custom_preedit_background_color);
  SetColorButton(inputPreeditBackgroundColorButton,
                config.preedit_background_color());

  SET_CHECKBOX(inputPreeditUnderlineColorCheckBox,
              use_custom_preedit_underline_color);
  SetColorButton(inputPreeditUnderlineColorButton,
                config.preedit_underline_color());

  SET_CHECKBOX(targetPreeditTextColorCheckBox,
              use_custom_preedit_target_text_color);
  SetColorButton(targetPreeditTextColorButton,
                config.preedit_target_text_color());

  SET_CHECKBOX(targetPreeditBackgroundColorCheckBox,
              use_custom_preedit_target_background_color);
  SetColorButton(targetPreeditBackgroundColorButton,
                config.preedit_target_background_color());

  SET_CHECKBOX(targetPreeditUnderlineColorCheckBox,
              use_custom_preedit_target_underline_color);
  SetColorButton(targetPreeditUnderlineColorButton,
                config.preedit_target_underline_color());

  SET_CHECKBOX(zenzPreeditTextColorCheckBox,
                use_custom_zenz_live_correction_text_color);
  SetColorButton(zenzPreeditTextColorButton,
                 config.zenz_live_correction_text_color());

  SET_CHECKBOX(zenzPreeditBackgroundColorCheckBox,
                use_custom_zenz_live_correction_background_color);
  SetColorButton(zenzPreeditBackgroundColorButton,
                 config.zenz_live_correction_background_color());

  SET_CHECKBOX(zenzPreeditUnderlineColorCheckBox,
                use_custom_zenz_live_correction_underline_color);
  SetColorButton(zenzPreeditUnderlineColorButton,
                 config.zenz_live_correction_underline_color());

  // tab4
  SET_CHECKBOX(historySuggestCheckBox, use_history_suggest);
  SET_CHECKBOX(dictionarySuggestCheckBox, use_dictionary_suggest);
  SET_CHECKBOX(realtimeConversionCheckBox, use_realtime_conversion);

  suggestionsSizeSpinBox->setValue(
      std::clamp<int>(config.suggestions_size(), 1, 9));

  // tab5
  SET_CHECKBOX(incognitoModeCheckBox, incognito_mode);
  SET_CHECKBOX(presentationModeCheckBox, presentation_mode);

  characterFormEditor->Load(config);

}

void ConfigDialog::ConvertToProto(config::Config *config) const {
  *config = base_config_;

  // tab1
  GetComboboxForPreeditMethod(inputModeComboBox, config);
  GET_COMBOBOX(punctuationsSettingComboBox, PunctuationMethod,
               punctuation_method);
  GET_COMBOBOX(symbolsSettingComboBox, SymbolMethod, symbol_method);
  GET_COMBOBOX(spaceCharacterFormComboBox, FundamentalCharacterForm,
               space_character_form);
  GET_COMBOBOX(selectionShortcutModeComboBox, SelectionShortcut,
               selection_shortcut);
  GET_COMBOBOX(numpadCharacterFormComboBox, NumpadCharacterForm,
               numpad_character_form);
  GET_COMBOBOX(keymapSettingComboBox, SessionKeymap, session_keymap);

  config->set_custom_keymap_table(custom_keymap_table_);

  config->clear_custom_roman_table();
  if (!custom_roman_table_.empty()) {
    config->set_custom_roman_table(custom_roman_table_);
  }
  config->clear_roman_table_preset_id();
  config->clear_roman_table_preset_snapshot_hash();
  if (!roman_table_preset_id_.empty() && !custom_roman_table_.empty()) {
    config->set_roman_table_preset_id(roman_table_preset_id_);
    config->set_roman_table_preset_snapshot_hash(
        CityFingerprint(custom_roman_table_));
  }

  // tab2
  GET_COMBOBOX(historyLearningLevelComboBox, HistoryLearningLevel,
               history_learning_level);
  // Keep the original protocol field; the checkbox expresses deletion.
  config->set_preserve_learning_on_commit_undo(
      !deleteLearningOnCommitUndoCheckBox->isChecked());
  GET_CHECKBOX(singleKanjiConversionCheckBox, use_single_kanji_conversion);
  GET_CHECKBOX(symbolConversionCheckBox, use_symbol_conversion);
  GET_CHECKBOX(emoticonConversionCheckBox, use_emoticon_conversion);
  GET_CHECKBOX(dateConversionCheckBox, use_date_conversion);
  GET_CHECKBOX(emojiConversionCheckBox, use_emoji_conversion);
  GET_CHECKBOX(numberConversionCheckBox, use_number_conversion);
  GET_CHECKBOX(calculatorCheckBox, use_calculator);
  GET_CHECKBOX(t13nConversionCheckBox, use_t13n_conversion);
  GET_CHECKBOX(zipcodeConversionCheckBox, use_zip_code_conversion);
  GET_CHECKBOX(spellingCorrectionCheckBox, use_spelling_correction);
  config->set_enable_external_dictionary(
      external_dictionary_enabled_->isChecked());
  config->set_run_with_you_continuation(rwy_master_->isChecked());
  config->set_run_with_you_app_learning(rwy_app_learning_->isChecked());
  config->set_run_with_you_english_candidates(rwy_english_->isChecked());
  config->set_run_with_you_learn_notice(rwy_learn_notice_->isChecked());
  config->set_run_with_you_number_format(rwy_number_format_->isChecked());
  config->set_run_with_you_typo_suggest(rwy_typo_->isChecked());
  config->set_run_with_you_typo_fix(rwy_typo_fix_->isChecked());
  config->set_run_with_you_copy_shelf(rwy_copy_shelf_->isChecked());
  config->set_run_with_you_copy_shelf_downloads(
      rwy_copy_shelf_downloads_->isChecked());
  config->set_run_with_you_copy_shelf_stay_closed(
      rwy_copy_shelf_stay_closed_->isChecked());
  config->set_run_with_you_copy_shelf_search(
      rwy_copy_shelf_search_->isChecked());
  config->set_run_with_you_copy_shelf_screen_text(
      rwy_copy_shelf_screen_text_->isChecked());
  config->set_run_with_you_copy_shelf_multi_paste(
      rwy_copy_shelf_multi_paste_->isChecked());
  config->set_run_with_you_copy_shelf_templates(
      rwy_copy_shelf_templates_->isChecked());
  config->set_run_with_you_monthly_recap(rwy_monthly_recap_->isChecked());
  config->set_run_with_you_typing_history_exclude_apps(
      rwy_typing_history_exclude_->text().toStdString());
  config->set_run_with_you_copy_shelf_seconds(static_cast<uint32_t>(
      rwy_copy_shelf_seconds_->currentData().toInt()));
  config->set_run_with_you_typing_history(rwy_typing_history_->isChecked());
  config->set_run_with_you_typing_history_minutes(static_cast<uint32_t>(
      rwy_typing_history_minutes_->currentData().toInt()));
  config->set_run_with_you_rewrite_menu(rwy_rewrite_menu_->isChecked());
  config->set_run_with_you_kana_helpers(rwy_kana_helpers_->isChecked());
  config->set_run_with_you_zenz_topic(rwy_zenz_topic_->isChecked());
  // Paused: never turned on from the settings.
  config->set_run_with_you_small_lm(false);
  config->set_run_with_you_inline_completion(rwy_inline_->isChecked());
  switch (rwy_inline_accept_->currentIndex()) {
    case 1:
      config->set_run_with_you_inline_accept_key(
          config::Config::INLINE_ACCEPT_TAB);
      break;
    case 2:
      config->set_run_with_you_inline_accept_key(
          config::Config::INLINE_ACCEPT_RIGHT);
      break;
    default:
      config->set_run_with_you_inline_accept_key(
          config::Config::INLINE_ACCEPT_ENTER);
      break;
  }
  config->set_run_with_you_number_fullwidth(rwy_number_fullwidth_->isChecked());
  config->set_run_with_you_number_comma(rwy_number_comma_->isChecked());
  config->set_run_with_you_my_info(rwy_my_info_->isChecked());
  config->set_run_with_you_copy_history_size(
      static_cast<uint32_t>(rwy_copy_size_->value()));
  config::SetExternalDictionarySources(external_dictionary_sources_, config);

  // InformationListConfig
  config->mutable_information_list_config()->set_use_local_usage_dictionary(
      localUsageDictionaryCheckBox->isChecked());

  // tab3
  GET_CHECKBOX(autoSwitchCompositionMode, auto_switch_composition_mode);
  GET_CHECKBOX(enableEnglishExceptionsCheckBox,
               enable_english_input_exceptions);
  config->clear_english_input_exceptions();
  for (const auto& entry : english_input_exceptions_) {
    *config->add_english_input_exceptions() = entry;
  }

  GET_CHECKBOX(liveConversionCheckBox, use_live_conversion);
  GET_CHECKBOX(showCandidateWindowOnInitialConversionCheckBox,
               show_candidate_window_on_initial_conversion);
  config->set_live_conversion_delay_msec(
      static_cast<uint32_t>(liveConversionDelaySpinBox->value()));
  config->set_live_conversion_min_key_length(
      static_cast<uint32_t>(liveConversionMinKeyLengthSpinBox->value()));
  GET_CHECKBOX(showLiveConversionRubyWindow,
               show_live_conversion_ruby_window);

  GET_CHECKBOX(zenzLiveCorrectionCheckBox, use_zenz_live_correction);
  GET_CHECKBOX(zenzStrictReadingPreservationCheckBox,
               use_zenz_strict_reading_preservation);
  config->set_allow_zenz_emoji_changes(
      !zenzSuppressEmojiChangesCheckBox->isChecked());
  GET_CHECKBOX(zenzDeferLiveConversionDisplayCheckBox,
               defer_live_conversion_display_until_zenz_result);
  config->set_zenz_live_correction_delay_msec(
      static_cast<uint32_t>(zenzLiveCorrectionDelaySpinBox->value()));
  config->set_zenz_deferred_presentation_timeout_msec(
      static_cast<uint32_t>(
          zenzDeferredPresentationTimeoutSpinBox->value()));
  config->set_zenz_live_correction_min_key_length(
      static_cast<uint32_t>(
          zenzLiveCorrectionMinKeyLengthSpinBox->value()));
  config->set_zenz_live_correction_profile(
      zenzLiveCorrectionProfileLineEdit->text().toUtf8().constData());
  config->set_zenz_live_correction_topic(
      zenzLiveCorrectionTopicLineEdit->text().toUtf8().constData());
  config->set_zenz_live_correction_style(
      zenzLiveCorrectionStyleLineEdit->text().toUtf8().constData());
  config->set_zenz_live_correction_settings(
      zenzLiveCorrectionSettingsLineEdit->text().toUtf8().constData());
  GET_CHECKBOX(zenzLiveCorrectionRightContextCheckBox,
               use_zenz_live_correction_right_context);
  config->set_zenz_live_correction_right_context_length(
      static_cast<uint32_t>(
          zenzLiveCorrectionRightContextLengthSpinBox->value()));

  GET_CHECKBOX(zenzFeedbackRecordingCheckBox, use_zenz_feedback_recording);
  GET_CHECKBOX(zenzFeedbackReuseCheckBox, use_zenz_feedback_reuse);
  GET_CHECKBOX(zenzMozcHistoryLearningCheckBox,
               use_zenz_mozc_history_learning);
  GET_CHECKBOX(zenzFeedbackMinKeyLengthCheckBox,
               use_zenz_feedback_min_key_length);
  config->set_zenz_feedback_min_key_length(
      static_cast<uint32_t>(zenzFeedbackMinKeyLengthSpinBox->value()));
  GET_CHECKBOX(zenzFeedbackAutoBlockCheckBox,
               use_zenz_auto_block_rejected_correction);
  config->set_zenz_auto_block_reject_threshold(
      static_cast<uint32_t>(
          zenzFeedbackAutoBlockRejectThresholdSpinBox->value()));
  config->set_zenz_auto_block_minimum_reject_percentage(
      static_cast<uint32_t>(
          zenzFeedbackAutoBlockMinimumRejectPercentageSpinBox->value()));

  GET_CHECKBOX(useAutoConversion, use_auto_conversion);
  GET_CHECKBOX(useDirectCommit, use_direct_commit);

  GET_CHECKBOX(useModeIndicator, use_mode_indicator);
  config->set_windows_mode_indicator_theme(
      static_cast<config::Config::WindowsModeIndicatorTheme>(
          GetComboCurrentData(
              modeIndicatorThemeComboBox,
              static_cast<int>(
                  config::Config::WINDOWS_MODE_INDICATOR_THEME_SYSTEM))));

  auto* mode_indicator_style =
      config->mutable_windows_mode_indicator_custom_style();
  mode_indicator_style->set_ascii_background_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorAsciiBackgroundColorButton")),
          GetDefaultModeIndicatorCustomStyle().ascii_background_color()));
  mode_indicator_style->set_ascii_border_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorAsciiBorderColorButton")),
          GetDefaultModeIndicatorCustomStyle().ascii_border_color()));
  mode_indicator_style->set_ascii_text_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorAsciiTextColorButton")),
          GetDefaultModeIndicatorCustomStyle().ascii_text_color()));
  mode_indicator_style->set_ascii_shadow_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorAsciiShadowColorButton")),
          GetDefaultModeIndicatorCustomStyle().ascii_shadow_color()));

  mode_indicator_style->set_hiragana_background_color(
      GetColorButtonRgb(
          FindButton(
              this,
              QStringLiteral("modeIndicatorHiraganaBackgroundColorButton")),
          GetDefaultModeIndicatorCustomStyle().hiragana_background_color()));
  mode_indicator_style->set_hiragana_border_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorHiraganaBorderColorButton")),
          GetDefaultModeIndicatorCustomStyle().hiragana_border_color()));
  mode_indicator_style->set_hiragana_text_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorHiraganaTextColorButton")),
          GetDefaultModeIndicatorCustomStyle().hiragana_text_color()));
  mode_indicator_style->set_hiragana_shadow_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorHiraganaShadowColorButton")),
          GetDefaultModeIndicatorCustomStyle().hiragana_shadow_color()));

  mode_indicator_style->set_katakana_background_color(
      GetColorButtonRgb(
          FindButton(
              this,
              QStringLiteral("modeIndicatorKatakanaBackgroundColorButton")),
          GetDefaultModeIndicatorCustomStyle().katakana_background_color()));
  mode_indicator_style->set_katakana_border_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorKatakanaBorderColorButton")),
          GetDefaultModeIndicatorCustomStyle().katakana_border_color()));
  mode_indicator_style->set_katakana_text_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorKatakanaTextColorButton")),
          GetDefaultModeIndicatorCustomStyle().katakana_text_color()));
  mode_indicator_style->set_katakana_shadow_color(
      GetColorButtonRgb(
          FindButton(this,
                     QStringLiteral("modeIndicatorKatakanaShadowColorButton")),
          GetDefaultModeIndicatorCustomStyle().katakana_shadow_color()));

  const auto spin_value = [&](const char* name, int default_value) {
    const QSpinBox* spin = FindSpinBox(this, name);
    return spin != nullptr ? spin->value() : default_value;
  };
  const auto& default_mode_indicator_style =
      GetDefaultModeIndicatorCustomStyle();
  mode_indicator_style->set_width(static_cast<uint32_t>(spin_value(
      "modeIndicatorWidthSpinBox",
      static_cast<int>(default_mode_indicator_style.width()))));
  mode_indicator_style->set_height(static_cast<uint32_t>(spin_value(
      "modeIndicatorHeightSpinBox",
      static_cast<int>(default_mode_indicator_style.height()))));
  mode_indicator_style->set_corner_radius(static_cast<uint32_t>(spin_value(
      "modeIndicatorCornerRadiusSpinBox",
      static_cast<int>(default_mode_indicator_style.corner_radius()))));
  mode_indicator_style->set_label_size(static_cast<uint32_t>(spin_value(
      "modeIndicatorLabelSizeSpinBox",
      static_cast<int>(default_mode_indicator_style.label_size()))));
  mode_indicator_style->set_border_thickness(static_cast<uint32_t>(spin_value(
      "modeIndicatorBorderThicknessSpinBox",
      static_cast<int>(default_mode_indicator_style.border_thickness()))));
  mode_indicator_style->set_shadow_blur(static_cast<uint32_t>(spin_value(
      "modeIndicatorShadowBlurSpinBox",
      static_cast<int>(default_mode_indicator_style.shadow_blur()))));
  mode_indicator_style->set_shadow_opacity_percent(
      static_cast<uint32_t>(spin_value(
          "modeIndicatorShadowOpacitySpinBox",
          static_cast<int>(
              default_mode_indicator_style.shadow_opacity_percent()))));
  mode_indicator_style->set_shadow_offset_x(
      spin_value("modeIndicatorShadowOffsetXSpinBox",
                 default_mode_indicator_style.shadow_offset_x()));
  mode_indicator_style->set_shadow_offset_y(
      spin_value("modeIndicatorShadowOffsetYSpinBox",
                 default_mode_indicator_style.shadow_offset_y()));
  if (const QComboBox* combo =
          FindComboBox(this, "windowsImeIconStyleComboBox")) {
    config->set_windows_ime_icon_style(
        static_cast<config::Config::WindowsImeIconStyle>(
            GetComboCurrentData(
                combo,
                static_cast<int>(
                    config::Config::WINDOWS_IME_ICON_DEFAULT))));
  }

  ConvertRendererAppearanceToProto(config);

  const auto selected_font = [](const QComboBox* combo) -> std::string {
    return combo == nullptr ? std::string()
                            : combo->currentData().toString().trimmed()
                                  .toUtf8().toStdString();
  };
  const std::string candidate_font =
      selected_font(FindComboBox(this, "candidateWindowFontNameComboBox"));
  const std::string suggest_font = selected_font(
      FindComboBox(this, "suggestWindowFontNameComboBox"));
  const std::string ruby_font = selected_font(
      FindComboBox(this, "rubyWindowFontNameComboBox"));
  // Retain the historical shared field for older Mozkey versions, with the
  // candidate font as its compatibility value.
  if (!candidate_font.empty()) {
    config->set_candidate_ruby_font_name(candidate_font);
  } else {
    config->clear_candidate_ruby_font_name();
  }
  config->set_candidate_window_font_name(candidate_font);
  config->set_suggest_window_font_name(suggest_font);
  config->set_ruby_window_font_name(ruby_font);

  GET_CHECKBOX(dimPendingRomanInputCheckBox, dim_pending_roman_input);
  config->set_pending_roman_dimness_percent(
      static_cast<uint32_t>(pendingRomanDimnessSpinBox->value()));

  GET_CHECKBOX(inputPreeditTextColorCheckBox,
              use_custom_preedit_text_color);
  config->set_preedit_text_color(
      GetColorButtonRgb(inputPreeditTextColorButton,
                        kDefaultInputPreeditTextColor));

  GET_CHECKBOX(inputPreeditBackgroundColorCheckBox,
              use_custom_preedit_background_color);
  config->set_preedit_background_color(
      GetColorButtonRgb(inputPreeditBackgroundColorButton,
                        kDefaultInputPreeditBackgroundColor));

  GET_CHECKBOX(inputPreeditUnderlineColorCheckBox,
              use_custom_preedit_underline_color);
  config->set_preedit_underline_color(
      GetColorButtonRgb(inputPreeditUnderlineColorButton,
                        kDefaultInputPreeditUnderlineColor));

  GET_CHECKBOX(targetPreeditTextColorCheckBox,
              use_custom_preedit_target_text_color);
  config->set_preedit_target_text_color(
      GetColorButtonRgb(targetPreeditTextColorButton,
                        kDefaultTargetPreeditTextColor));

  GET_CHECKBOX(targetPreeditBackgroundColorCheckBox,
              use_custom_preedit_target_background_color);
  config->set_preedit_target_background_color(
      GetColorButtonRgb(targetPreeditBackgroundColorButton,
                        kDefaultTargetPreeditBackgroundColor));

  GET_CHECKBOX(targetPreeditUnderlineColorCheckBox,
              use_custom_preedit_target_underline_color);
  config->set_preedit_target_underline_color(
      GetColorButtonRgb(targetPreeditUnderlineColorButton,
                        kDefaultTargetPreeditUnderlineColor));

  GET_CHECKBOX(zenzPreeditTextColorCheckBox,
                use_custom_zenz_live_correction_text_color);
  config->set_zenz_live_correction_text_color(
      GetColorButtonRgb(zenzPreeditTextColorButton,
                        kDefaultZenzPreeditTextColor));

  GET_CHECKBOX(zenzPreeditBackgroundColorCheckBox,
                use_custom_zenz_live_correction_background_color);
  config->set_zenz_live_correction_background_color(
      GetColorButtonRgb(zenzPreeditBackgroundColorButton,
                        kDefaultZenzPreeditBackgroundColor));

  GET_CHECKBOX(zenzPreeditUnderlineColorCheckBox,
                use_custom_zenz_live_correction_underline_color);
  config->set_zenz_live_correction_underline_color(
      GetColorButtonRgb(zenzPreeditUnderlineColorButton,
                        kDefaultZenzPreeditUnderlineColor));

  uint32_t auto_conversion_key = 0;
  if (kutenCheckBox->isChecked()) {
    auto_conversion_key |= config::Config::AUTO_CONVERSION_KUTEN;
  }
  if (toutenCheckBox->isChecked()) {
    auto_conversion_key |= config::Config::AUTO_CONVERSION_TOUTEN;
  }
  if (questionMarkCheckBox->isChecked()) {
    auto_conversion_key |= config::Config::AUTO_CONVERSION_QUESTION_MARK;
  }
  if (exclamationMarkCheckBox->isChecked()) {
    auto_conversion_key |= config::Config::AUTO_CONVERSION_EXCLAMATION_MARK;
  }
  config->set_auto_conversion_key(auto_conversion_key);

  uint32_t direct_commit_key = 0;
  if (directCommitKutenCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_KUTEN;
  }
  if (directCommitToutenCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_TOUTEN;
  }
  if (directCommitQuestionMarkCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_QUESTION_MARK;
  }
  if (directCommitExclamationMarkCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_EXCLAMATION_MARK;
  }
  if (directCommitOpenParenthesisCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_OPEN_PARENTHESIS;
  }
  if (directCommitCloseParenthesisCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_CLOSE_PARENTHESIS;
  }
  if (directCommitOpenBracketCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_OPEN_BRACKET;
  }
  if (directCommitCloseBracketCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_CLOSE_BRACKET;
  }
  if (directCommitMiddleDotCheckBox->isChecked()) {
    direct_commit_key |= config::Config::DIRECT_COMMIT_MIDDLE_DOT;
  }
  config->set_direct_commit_key(direct_commit_key);

  // Mutual exclusion normalization. Keep the Zenz live correction preference
  // intact: it is only effective when live conversion itself is enabled.
  if (config->use_auto_conversion()) {
    config->set_use_live_conversion(false);
    config->set_use_direct_commit(false);
    config->set_direct_commit_key(0);
  } else if (config->use_direct_commit()) {
    config->set_use_auto_conversion(false);
    config->set_auto_conversion_key(0);
  }

  GET_COMBOBOX(shiftKeyModeSwitchComboBox, ShiftKeyModeSwitch,
               shift_key_mode_switch);

  // tab4
  GET_CHECKBOX(historySuggestCheckBox, use_history_suggest);
  GET_CHECKBOX(dictionarySuggestCheckBox, use_dictionary_suggest);
  GET_CHECKBOX(realtimeConversionCheckBox, use_realtime_conversion);

  config->set_suggestions_size(
      static_cast<uint32_t>(suggestionsSizeSpinBox->value()));

  // tab5
  GET_CHECKBOX(incognitoModeCheckBox, incognito_mode);
  GET_CHECKBOX(presentationModeCheckBox, presentation_mode);

  characterFormEditor->Save(config);
}

#undef SET_COMBOBOX
#undef SET_CHECKBOX
#undef GET_COMBOBOX
#undef GET_CHECKBOX


void ConfigDialog::ConvertRendererAppearanceFromProto(
    const config::Config &config) {
  if (QCheckBox* check = findChild<QCheckBox*>("conversionStatusEnabledCheckBox"))
    check->setChecked(config.show_conversion_status_indicator());
  const auto& status = config.conversion_status_indicator_style();
  SetComboCurrentData(FindComboBox(this, "conversionStatusShapeComboBox"),
                      static_cast<int>(status.shape()));
  SetComboCurrentData(FindComboBox(this, "conversionStatusLabelComboBox"),
                      static_cast<int>(status.label()));
  SetComboCurrentData(FindComboBox(this, "conversionStatusPlacementComboBox"),
                      static_cast<int>(status.placement()));
  SetComboBoxCurrentFontNameOrAdd(
      FindComboBox(this, "conversionStatusFontComboBox"),
      QString::fromStdString(status.font_family()));
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusMozcColorButton"))
    SetColorButton(button, status.mozc_color());
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusPendingColorButton"))
    SetColorButton(button, status.zenz_pending_color());
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusZenzColorButton"))
    SetColorButton(button, status.zenz_color());
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusReadingColorButton"))
    SetColorButton(button, status.reading_color());
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusTextColorButton"))
    SetColorButton(button, status.text_color());
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusBorderColorButton"))
    SetColorButton(button, status.border_color());
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusWidthSpinBox"))
    spin->setValue(static_cast<int>(status.width()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusHeightSpinBox"))
    spin->setValue(static_cast<int>(status.height()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusFontSizeSpinBox"))
    spin->setValue(static_cast<int>(status.font_size()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusCornerSpinBox"))
    spin->setValue(static_cast<int>(status.corner_radius()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusBorderWidthSpinBox"))
    spin->setValue(static_cast<int>(status.border_width()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusOpacitySpinBox"))
    spin->setValue(static_cast<int>(status.opacity_percent()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowSizeSpinBox"))
    spin->setValue(static_cast<int>(status.shadow_size()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowOpacitySpinBox"))
    spin->setValue(static_cast<int>(status.shadow_opacity_percent()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowAngleSpinBox"))
    spin->setValue(static_cast<int>(status.shadow_angle_degrees()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowDistanceSpinBox"))
    spin->setValue(static_cast<int>(status.shadow_distance()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusOffsetXSpinBox"))
    spin->setValue(static_cast<int>(status.offset_x()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusOffsetYSpinBox"))
    spin->setValue(static_cast<int>(status.offset_y()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusGapSpinBox"))
    spin->setValue(static_cast<int>(status.gap()));

  const int candidate_color_theme =
      config.has_candidate_window_color_theme()
          ? static_cast<int>(config.candidate_window_color_theme())
      : config.has_use_dark_mode_candidate_window()
          ? static_cast<int>(config.use_dark_mode_candidate_window()
                                 ? config::Config::RENDERER_WINDOW_COLOR_DARK
                                 : config::Config::RENDERER_WINDOW_COLOR_LIGHT)
          : static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_AUTO);
  SetComboCurrentData(FindComboBox(this, "candidateWindowColorThemeComboBox"),
                      candidate_color_theme);
  SetComboCurrentData(FindComboBox(this, "suggestWindowColorThemeComboBox"),
                      static_cast<int>(config.suggest_window_color_theme()));
  SetComboCurrentData(FindComboBox(this, "rubyWindowColorThemeComboBox"),
                      static_cast<int>(config.ruby_window_color_theme()));

  SetCandidatePaletteButtonsFromProto(
      this, QStringLiteral("candidateWindow"),
      config.candidate_window_custom_color_palette());
  SetCandidatePaletteButtonsFromProto(
      this, QStringLiteral("suggestWindow"),
      config.suggest_window_custom_color_palette());
  SetRubyPaletteButtonsFromProto(this, QStringLiteral("rubyWindow"),
                                 config.ruby_window_custom_color_palette());

  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowSizePercentSpinBox")) {
    spin->setValue(static_cast<int>(
        config.has_candidate_window_size_percent()
            ? config.candidate_window_size_percent()
            : 100));
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowSizePercentSpinBox")) {
    spin->setValue(static_cast<int>(
        config.has_suggest_window_size_percent()
            ? config.suggest_window_size_percent()
            : 100));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowSizePercentSpinBox")) {
    spin->setValue(static_cast<int>(
        config.has_ruby_window_size_percent()
            ? config.ruby_window_size_percent()
            : 100));
  }

  SetComboCurrentData(
      FindComboBox(this, "candidateWindowFontWeightComboBox"),
      NormalizeRendererFontWeight(config.candidate_window_font_weight()));
  SetComboCurrentData(
      FindComboBox(this, "suggestWindowFontWeightComboBox"),
      NormalizeRendererFontWeight(config.suggest_window_font_weight()));
  SetComboCurrentData(
      FindComboBox(this, "rubyWindowFontWeightComboBox"),
      NormalizeRendererFontWeight(config.ruby_window_font_weight()));

  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowCornerRadiusSpinBox")) {
    spin->setValue(static_cast<int>(config.candidate_window_custom_corner_radius()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowCornerRadiusSpinBox")) {
    spin->setValue(static_cast<int>(config.suggest_window_custom_corner_radius()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowCornerRadiusSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_custom_corner_radius()));
  }

  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowOpacityPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.candidate_window_opacity_percent()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowOpacityPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.suggest_window_opacity_percent()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowOpacityPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_opacity_percent()));
  }
  if (QSpinBox* spin =
          FindSpinBox(this, "rubyWindowHorizontalPaddingSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_horizontal_padding()));
  }
  if (QSpinBox* spin =
          FindSpinBox(this, "rubyWindowVerticalPaddingSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_vertical_padding()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowCompositionGapSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_composition_gap()));
  }
  SetComboCurrentData(FindComboBox(this, "rubyWindowPlacementModeComboBox"),
                      static_cast<int>(config.ruby_window_placement_mode()));
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedXPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_fixed_x_percent()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedYPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_fixed_y_percent()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedOffsetXSpinBox")) {
    spin->setValue(config.ruby_window_fixed_offset_x());
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedOffsetYSpinBox")) {
    spin->setValue(config.ruby_window_fixed_offset_y());
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedWrapWidthPercentSpinBox")) {
    spin->setValue(static_cast<int>(
        config.ruby_window_fixed_wrap_width_percent()));
  }

  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowSizeSpinBox")) {
    spin->setValue(static_cast<int>(config.candidate_window_shadow_size()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowOpacityPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.candidate_window_shadow_opacity_percent()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowAngleDegreesSpinBox")) {
    spin->setValue(static_cast<int>(config.candidate_window_shadow_angle_degrees() % 360));
  }
  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowDistanceSpinBox")) {
    spin->setValue(static_cast<int>(config.candidate_window_shadow_distance()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowSizeSpinBox")) {
    spin->setValue(static_cast<int>(config.suggest_window_shadow_size()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowOpacityPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.suggest_window_shadow_opacity_percent()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowAngleDegreesSpinBox")) {
    spin->setValue(static_cast<int>(config.suggest_window_shadow_angle_degrees() % 360));
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowDistanceSpinBox")) {
    spin->setValue(static_cast<int>(config.suggest_window_shadow_distance()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowSizeSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_shadow_size()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowOpacityPercentSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_shadow_opacity_percent()));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowAngleDegreesSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_shadow_angle_degrees() % 360));
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowDistanceSpinBox")) {
    spin->setValue(static_cast<int>(config.ruby_window_shadow_distance()));
  }
}

void ConfigDialog::ConvertRendererAppearanceToProto(
    config::Config *config) const {

  if (const QCheckBox* check = findChild<QCheckBox*>("conversionStatusEnabledCheckBox"))
    config->set_show_conversion_status_indicator(check->isChecked());
  auto* status = config->mutable_conversion_status_indicator_style();
  status->set_shape(static_cast<config::Config::ConversionStatusIndicatorShape>(
      GetComboCurrentData(FindComboBox(this, "conversionStatusShapeComboBox"), 0)));
  status->set_label(static_cast<config::Config::ConversionStatusIndicatorLabel>(
      GetComboCurrentData(FindComboBox(this, "conversionStatusLabelComboBox"), 0)));
  status->set_placement(static_cast<config::Config::ConversionStatusIndicatorPlacement>(
      GetComboCurrentData(FindComboBox(this, "conversionStatusPlacementComboBox"), 0)));
  if (const QComboBox* font = FindComboBox(this, "conversionStatusFontComboBox")) {
    status->set_font_family(font->currentData().toString().toStdString());
  }
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusMozcColorButton"))
    status->set_mozc_color(GetColorButtonRgb(button, status->mozc_color()));
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusPendingColorButton"))
    status->set_zenz_pending_color(GetColorButtonRgb(button, status->zenz_pending_color()));
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusZenzColorButton"))
    status->set_zenz_color(GetColorButtonRgb(button, status->zenz_color()));
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusReadingColorButton"))
    status->set_reading_color(GetColorButtonRgb(button, status->reading_color()));
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusTextColorButton"))
    status->set_text_color(GetColorButtonRgb(button, status->text_color()));
  if (QPushButton* button = findChild<QPushButton*>("conversionStatusBorderColorButton"))
    status->set_border_color(GetColorButtonRgb(button, status->border_color()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusWidthSpinBox"))
    status->set_width(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusHeightSpinBox"))
    status->set_height(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusFontSizeSpinBox"))
    status->set_font_size(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusCornerSpinBox"))
    status->set_corner_radius(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusBorderWidthSpinBox"))
    status->set_border_width(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusOpacitySpinBox"))
    status->set_opacity_percent(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowSizeSpinBox"))
    status->set_shadow_size(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowOpacitySpinBox"))
    status->set_shadow_opacity_percent(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowAngleSpinBox"))
    status->set_shadow_angle_degrees(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusShadowDistanceSpinBox"))
    status->set_shadow_distance(static_cast<uint32_t>(spin->value()));
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusOffsetXSpinBox"))
    status->set_offset_x(spin->value());
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusOffsetYSpinBox"))
    status->set_offset_y(spin->value());
  if (QSpinBox* spin = FindSpinBox(this, "conversionStatusGapSpinBox"))
    status->set_gap(static_cast<uint32_t>(spin->value()));

  const int candidate_color_theme = GetComboCurrentData(
      FindComboBox(this, "candidateWindowColorThemeComboBox"),
      static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_AUTO));
  config->set_candidate_window_color_theme(
      static_cast<config::Config::RendererWindowColorTheme>(
          candidate_color_theme));
  config->set_use_dark_mode_candidate_window(
      candidate_color_theme ==
      static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_DARK));

  config->set_suggest_window_color_theme(
      static_cast<config::Config::RendererWindowColorTheme>(
          GetComboCurrentData(
              FindComboBox(this, "suggestWindowColorThemeComboBox"),
              static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_AUTO))));
  config->set_ruby_window_color_theme(
      static_cast<config::Config::RendererWindowColorTheme>(
          GetComboCurrentData(
              FindComboBox(this, "rubyWindowColorThemeComboBox"),
              static_cast<int>(config::Config::RENDERER_WINDOW_COLOR_AUTO))));

  SaveCandidatePaletteToProto(this, QStringLiteral("candidateWindow"),
                              config->mutable_candidate_window_custom_color_palette());
  SaveCandidatePaletteToProto(this, QStringLiteral("suggestWindow"),
                              config->mutable_suggest_window_custom_color_palette());
  SaveRubyPaletteToProto(this, QStringLiteral("rubyWindow"),
                         config->mutable_ruby_window_custom_color_palette());

  if (const QSpinBox* spin = FindSpinBox(this, "candidateWindowSizePercentSpinBox")) {
    config->set_candidate_window_size_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "suggestWindowSizePercentSpinBox")) {
    config->set_suggest_window_size_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowSizePercentSpinBox")) {
    config->set_ruby_window_size_percent(
        static_cast<uint32_t>(spin->value()));
  }

  config->set_candidate_window_font_weight(static_cast<uint32_t>(
      GetComboCurrentData(FindComboBox(this,
                                       "candidateWindowFontWeightComboBox"),
                          kDefaultRendererFontWeight)));
  config->set_suggest_window_font_weight(static_cast<uint32_t>(
      GetComboCurrentData(FindComboBox(this,
                                       "suggestWindowFontWeightComboBox"),
                          kDefaultRendererFontWeight)));
  config->set_ruby_window_font_weight(static_cast<uint32_t>(
      GetComboCurrentData(FindComboBox(this, "rubyWindowFontWeightComboBox"),
                          kDefaultRendererFontWeight)));

  if (const QSpinBox* spin = FindSpinBox(this, "candidateWindowCornerRadiusSpinBox")) {
    config->set_candidate_window_custom_corner_radius(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "suggestWindowCornerRadiusSpinBox")) {
    config->set_suggest_window_custom_corner_radius(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowCornerRadiusSpinBox")) {
    config->set_ruby_window_custom_corner_radius(
        static_cast<uint32_t>(spin->value()));
  }

  if (const QSpinBox* spin = FindSpinBox(this, "candidateWindowOpacityPercentSpinBox")) {
    config->set_candidate_window_opacity_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "suggestWindowOpacityPercentSpinBox")) {
    config->set_suggest_window_opacity_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowOpacityPercentSpinBox")) {
    config->set_ruby_window_opacity_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin =
          FindSpinBox(this, "rubyWindowHorizontalPaddingSpinBox")) {
    config->set_ruby_window_horizontal_padding(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin =
          FindSpinBox(this, "rubyWindowVerticalPaddingSpinBox")) {
    config->set_ruby_window_vertical_padding(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin =
          FindSpinBox(this, "rubyWindowCompositionGapSpinBox")) {
    config->set_ruby_window_composition_gap(
        static_cast<uint32_t>(spin->value()));
  }
  config->set_ruby_window_placement_mode(
      static_cast<config::Config::RubyWindowPlacementMode>(
          GetComboCurrentData(FindComboBox(this, "rubyWindowPlacementModeComboBox"),
                              config::Config::RUBY_WINDOW_FOLLOW_PREEDIT)));
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedXPercentSpinBox")) {
    config->set_ruby_window_fixed_x_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedYPercentSpinBox")) {
    config->set_ruby_window_fixed_y_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedOffsetXSpinBox")) {
    config->set_ruby_window_fixed_offset_x(spin->value());
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowFixedOffsetYSpinBox")) {
    config->set_ruby_window_fixed_offset_y(spin->value());
  }
  if (const QSpinBox* spin =
          FindSpinBox(this, "rubyWindowFixedWrapWidthPercentSpinBox")) {
    config->set_ruby_window_fixed_wrap_width_percent(
        static_cast<uint32_t>(spin->value()));
  }

  if (const QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowSizeSpinBox")) {
    config->set_candidate_window_shadow_size(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowOpacityPercentSpinBox")) {
    config->set_candidate_window_shadow_opacity_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowAngleDegreesSpinBox")) {
    config->set_candidate_window_shadow_angle_degrees(
        static_cast<uint32_t>(spin->value()) % 360u);
  }
  if (const QSpinBox* spin = FindSpinBox(this, "candidateWindowShadowDistanceSpinBox")) {
    config->set_candidate_window_shadow_distance(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowSizeSpinBox")) {
    config->set_suggest_window_shadow_size(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowOpacityPercentSpinBox")) {
    config->set_suggest_window_shadow_opacity_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowAngleDegreesSpinBox")) {
    config->set_suggest_window_shadow_angle_degrees(
        static_cast<uint32_t>(spin->value()) % 360u);
  }
  if (const QSpinBox* spin = FindSpinBox(this, "suggestWindowShadowDistanceSpinBox")) {
    config->set_suggest_window_shadow_distance(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowSizeSpinBox")) {
    config->set_ruby_window_shadow_size(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowOpacityPercentSpinBox")) {
    config->set_ruby_window_shadow_opacity_percent(
        static_cast<uint32_t>(spin->value()));
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowAngleDegreesSpinBox")) {
    config->set_ruby_window_shadow_angle_degrees(
        static_cast<uint32_t>(spin->value()) % 360u);
  }
  if (const QSpinBox* spin = FindSpinBox(this, "rubyWindowShadowDistanceSpinBox")) {
    config->set_ruby_window_shadow_distance(
        static_cast<uint32_t>(spin->value()));
  }
}

void ConfigDialog::ResetRendererAppearanceControls() {
  SetComboCurrentData(FindComboBox(this, "candidateWindowColorThemeComboBox"),
                      static_cast<int>(
                          config::Config::RENDERER_WINDOW_COLOR_AUTO));
  SetComboCurrentData(FindComboBox(this, "suggestWindowColorThemeComboBox"),
                      static_cast<int>(
                          config::Config::RENDERER_WINDOW_COLOR_AUTO));
  SetComboCurrentData(FindComboBox(this, "rubyWindowColorThemeComboBox"),
                      static_cast<int>(
                          config::Config::RENDERER_WINDOW_COLOR_AUTO));

  SetCandidatePaletteButtons(this, QStringLiteral("candidateWindow"),
                             kLightCandidatePalette);
  SetCandidatePaletteButtons(this, QStringLiteral("suggestWindow"),
                             kLightCandidatePalette);
  SetRubyPaletteButtons(this, QStringLiteral("rubyWindow"), kLightRubyPalette);

  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowSizePercentSpinBox")) {
    spin->setValue(100);
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowSizePercentSpinBox")) {
    spin->setValue(100);
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowSizePercentSpinBox")) {
    spin->setValue(100);
  }

  SetComboCurrentData(FindComboBox(this, "candidateWindowFontWeightComboBox"),
                      kDefaultRendererFontWeight);
  SetComboCurrentData(FindComboBox(this, "suggestWindowFontWeightComboBox"),
                      kDefaultRendererFontWeight);
  SetComboCurrentData(FindComboBox(this, "rubyWindowFontWeightComboBox"),
                      kDefaultRendererFontWeight);

  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowCornerRadiusSpinBox")) {
    spin->setValue(6);
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowCornerRadiusSpinBox")) {
    spin->setValue(6);
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowCornerRadiusSpinBox")) {
    spin->setValue(9);
  }

  if (QSpinBox* spin = FindSpinBox(this, "candidateWindowOpacityPercentSpinBox")) {
    spin->setValue(100);
  }
  if (QSpinBox* spin = FindSpinBox(this, "suggestWindowOpacityPercentSpinBox")) {
    spin->setValue(100);
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowOpacityPercentSpinBox")) {
    spin->setValue(90);
  }
  if (QSpinBox* spin =
          FindSpinBox(this, "rubyWindowHorizontalPaddingSpinBox")) {
    spin->setValue(14);
  }
  if (QSpinBox* spin =
          FindSpinBox(this, "rubyWindowVerticalPaddingSpinBox")) {
    spin->setValue(6);
  }
  if (QSpinBox* spin = FindSpinBox(this, "rubyWindowCompositionGapSpinBox")) {
    spin->setValue(4);
  }
  SetComboCurrentData(FindComboBox(this, "rubyWindowPlacementModeComboBox"),
                      static_cast<int>(config::Config::RUBY_WINDOW_FOLLOW_PREEDIT));
  const struct { const char* name; int value; } ruby_placement_defaults[] = {
      {"rubyWindowFixedXPercentSpinBox", 50},
      {"rubyWindowFixedYPercentSpinBox", 50},
      {"rubyWindowFixedOffsetXSpinBox", 0},
      {"rubyWindowFixedOffsetYSpinBox", 0},
      {"rubyWindowFixedWrapWidthPercentSpinBox", 90},
  };
  for (const auto& field : ruby_placement_defaults) {
    if (QSpinBox* spin = FindSpinBox(this, field.name)) {
      spin->setValue(field.value);
    }
  }

  struct ShadowDefault {
    const char* size_name;
    const char* opacity_name;
    const char* angle_name;
    const char* distance_name;
    int size;
    int opacity;
    int angle;
    int distance;
  };
  const ShadowDefault shadow_defaults[] = {
      {"candidateWindowShadowSizeSpinBox",
       "candidateWindowShadowOpacityPercentSpinBox",
       "candidateWindowShadowAngleDegreesSpinBox",
       "candidateWindowShadowDistanceSpinBox", 5, 10, 45, 6},
      {"suggestWindowShadowSizeSpinBox",
       "suggestWindowShadowOpacityPercentSpinBox",
       "suggestWindowShadowAngleDegreesSpinBox",
       "suggestWindowShadowDistanceSpinBox", 5, 10, 45, 6},
      {"rubyWindowShadowSizeSpinBox",
       "rubyWindowShadowOpacityPercentSpinBox",
       "rubyWindowShadowAngleDegreesSpinBox",
       "rubyWindowShadowDistanceSpinBox", 5, 8, 45, 3},
  };
  for (const ShadowDefault& shadow_default : shadow_defaults) {
    if (QSpinBox* spin = FindSpinBox(this, shadow_default.size_name)) {
      spin->setValue(shadow_default.size);
    }
    if (QSpinBox* spin = FindSpinBox(this, shadow_default.opacity_name)) {
      spin->setValue(shadow_default.opacity);
    }
    if (QSpinBox* spin = FindSpinBox(this, shadow_default.angle_name)) {
      spin->setValue(shadow_default.angle);
    }
    if (QSpinBox* spin = FindSpinBox(this, shadow_default.distance_name)) {
      spin->setValue(shadow_default.distance);
    }
  }

  SetComboBoxCurrentFontNameOrAdd(
      FindComboBox(this, "candidateWindowFontNameComboBox"), QString());
  SetComboBoxCurrentFontNameOrAdd(
      FindComboBox(this, "suggestWindowFontNameComboBox"), QString());
  SetComboBoxCurrentFontNameOrAdd(
      FindComboBox(this, "rubyWindowFontNameComboBox"), QString());
  SettingChanged();
}


void ConfigDialog::ClearUserHistory() {
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("変換の学習を消しますか？"),
                    QStringLiteral("元に戻せません。入力した言葉の履歴と、"
                                   "補正の記録は残ります。"),
                    QStringLiteral("消す"))) {
    return;
  }
  client_->CheckVersionOrRestartServer();
  if (!client_->ClearUserHistory()) SayNotRunning();
}

void ConfigDialog::ClearUserPrediction() {
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("入力した言葉の履歴をすべて消しますか？"),
                    QStringLiteral("元に戻せません。"),
                    QStringLiteral("すべて消す"))) {
    return;
  }
  client_->CheckVersionOrRestartServer();
  if (!client_->ClearUserPrediction()) SayNotRunning();
}

void ConfigDialog::ClearUnusedUserPrediction() {
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("使っていない履歴を消しますか？"),
                    QStringLiteral("入力中に出る候補から一度も選ばなかった"
                                   "言葉を消します。元に戻せません。"),
                    QStringLiteral("消す"))) {
    return;
  }
  client_->CheckVersionOrRestartServer();
  if (!client_->ClearUnusedUserPrediction()) SayNotRunning();
}

// What 「前に書いた文章から言い回しを覚える」 taught: the word pairs (their own
// file) and the phrases, which went into the input history together with
// everything typed, so they can only go with the whole input history.
void ConfigDialog::ClearPastedPhrases() {
  QMessageBox box(this);
  box.setWindowTitle(windowTitle());
  box.setText(QStringLiteral("<b>貼って覚えさせた言い回しを消しますか？</b>"));
  box.setInformativeText(QStringLiteral(
      "言い回しは入力した言葉の履歴といっしょに入っているため、すべて消すと"
      "履歴も消えます。元に戻せません。"));
  QPushButton* pairs_only = box.addButton(
      QStringLiteral("言葉のつながりだけ消す"), QMessageBox::AcceptRole);
  QPushButton* with_history = box.addButton(
      QStringLiteral("履歴もいっしょに消す"), QMessageBox::DestructiveRole);
  QPushButton* cancel =
      box.addButton(QStringLiteral("やめる"), QMessageBox::RejectRole);
  box.setDefaultButton(cancel);
  box.setEscapeButton(cancel);
  mio::DressMessage(&box);
  box.exec();
  if (box.clickedButton() != pairs_only &&
      box.clickedButton() != with_history) {
    return;
  }
  FileUtil::UnlinkIfExists(
      FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                         "continuation_personal.tsv"))
      .IgnoreError();
  if (box.clickedButton() == with_history) {
    client_->CheckVersionOrRestartServer();
    if (!client_->ClearUserPrediction()) SayNotRunning();
  }
}

void ConfigDialog::SayNotRunning() {
  mio::Say(this, windowTitle(),
           QStringLiteral("変換の本体が動いていないため、消せませんでした。"
                          "少し待ってから、もう一度お試しください。"));
}

void ConfigDialog::EditZenzFeedback() {
  ShowZenzFeedbackManagementDialog(this, base_config_);
}

void ConfigDialog::EditExternalDictionaries() {
  bool enabled = external_dictionary_enabled_->isChecked();
  auto sources = external_dictionary_sources_;
  if (!ExternalDictionarySettingsDialog::Edit(this, &enabled, &sources)) {
    return;
  }
  external_dictionary_sources_ = std::move(sources);
  external_dictionary_enabled_->setChecked(enabled);
  ShowExternalDictionaryCount();
  EnableApplyButton();
}

void ConfigDialog::ShowExternalDictionaryCount() {
  const int count = static_cast<int>(external_dictionary_sources_.size());
  external_dictionary_summary_->setText(
      count == 0 ? QString() : QStringLiteral("%1 個のファイル").arg(count));
}

void ConfigDialog::InspectDictionaryCosts() {
  // Launch only. No config mutation, server start, or dictionary write.
  // QueryRunningMozkey() runs in the tool only after explicit user search.
  if (!client_->LaunchTool("dictionary_cost_inspector", "")) {
    mio::Say(this, windowTitle(), QStringLiteral("開けませんでした。"));
  }
}

void ConfigDialog::EditKeymap() {
  std::string current_keymap_table;
  const auto chosen = static_cast<config::Config::SessionKeymap>(
      keymapSettingComboBox->currentIndex());
  if (chosen == config::Config::CUSTOM) {
    current_keymap_table = custom_keymap_table_;
  } else {
    std::unique_ptr<std::istream> ifs(ConfigFileStream::LegacyOpen(
        keymap::KeyMapManager::GetKeyMapFileName(chosen)));
    CHECK(ifs.get() != nullptr);  // should never happen
    std::stringstream buffer;
    buffer << ifs->rdbuf();
    current_keymap_table = buffer.str();
  }
  std::string output;
  if (gui::KeyMapEditorDialog::Show(this, current_keymap_table, &output)) {
    custom_keymap_table_ = output;
    // set keymapSettingComboBox to "Custom keymap"
    keymapSettingComboBox->setCurrentIndex(0);
    EnableApplyButton();
  }
}

namespace {
using EnglishEntry = config::Config::EnglishInputException;
using EnglishRules = composer::EnglishInputExceptions;

// The settings table is hosted by its own QDialog, outside the parent
// ConfigDialog's event filter.  Leave wheel input to the table's scroll area
// instead of silently switching AUTO_ASCII / CANDIDATE_ONLY.
class EnglishBehaviorComboBox final : public QComboBox {
 public:
  using QComboBox::QComboBox;

 protected:
  void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

// Qt::UserRole is the currently managed ID (empty for a custom row).  Keep
// the original system specification separately so that reverting an edit
// within this dialog can restore the system-managed state without ever
// adopting an unrelated custom/imported row automatically.
constexpr int kEnglishOriginalPresetRole = Qt::UserRole + 1;

bool SameEnglishRuleContent(const EnglishEntry& a, const EnglishEntry& b) {
  return a.input() == b.input() && a.preferred() == b.preferred() &&
         a.behavior() == b.behavior() && a.enabled() == b.enabled();
}

void ShowEnglishExceptionsInfo(QWidget* parent) {
  QDialog info(parent);
  info.setWindowTitle(QString::fromUtf8("英字表記辞書について"));
  info.resize(780, 610);
  auto* layout = new QVBoxLayout(&info);
  auto* guidance = new QLabel(QString::fromUtf8(
      "mio の英字表記辞書は、ローマ字入力中の特定の打鍵列を、"
      "ユーザーが指定した英字表記に結びつける機能です。\n\n"
      "英語と日本語のローマ字入力を完全に自動判別する機能ではありません。"
      "人名、一般的な日本語、独自のローマ字テーブルとの衝突もあり得ます。\n\n"
      "［自動英字化］は指定表記を優先し、［候補のみ］は候補として提示します。"
      "短い略語や日本語の途中入力になり得る単語では［候補のみ］が無難です。\n\n"
      "推奨語彙の自動更新を OFF にすると、バージョン更新時に管理語彙は"
      "自動で増減しません。編集・削除したシステム語彙も勝手に元へ戻しません。\n\n"
      "英語表記は多く登録すればよいわけではありません。"
      "日本語のローマ字入力や独自の入力ルールと衝突すると、誤変換が増える"
      "可能性があります。普段よく使う分野の単語を中心に登録してください。\n\n"
      "TSV は UTF-8、4列の input / preferred / mode / enabled。"
      "JSON は schema_version=1 と rules 配列を指定します。"
      "インポートした規則はすべてカスタム語として管理します。"), &info);
  guidance->setWordWrap(true);
  guidance->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(guidance);
  auto* ai_intro = new QLabel(QString::fromUtf8(
      "自分がよく使う分野の英語表記をまとめて登録したい場合は、"
      "AI に辞書ファイルを作らせることもできます。"
      "次のプロンプトをコピーして対象分野を変更し、生成された規則を"
      "確認してからインポートしてください。"), &info);
  ai_intro->setWordWrap(true);
  layout->addWidget(ai_intro);
  auto* prompt = new QPlainTextEdit(&info);
  prompt->setReadOnly(true);
  prompt->setPlainText(QString::fromUtf8(R"MOZKEYAI(
mio の英字表記辞書にインポートできる TSV ファイルを作成してください。
日本語のローマ字入力と英語表記の完全な自動判定はできません。
短い略語・日本語入力の途中と衝突する語は必ず candidate としてください。
UTF-8 TSV、先頭行は次の4列を実際のタブで区切ってください。
input	preferred	mode	enabled
- input: 小文字 ASCII 英字 a-z、2～64文字。重複禁止。
- preferred: 空白を含まない印字可能 ASCII、1～128文字。
- mode: auto または candidate。迷えば candidate。
- enabled: true または false。
- 入力と表記は正式な綴りを確認し、捏造しない。
- Markdown のコードブロックや説明は付けず TSV のみを出力。
- 4096件以下。
例（別々の行です）:
github	GitHub	auto	true
ios	iOS	candidate	true
対象分野: 【普段よく使う分野に書き換える。例：医学、統計、ソフトウェア開発】
必要な語だけを30～100語程度。数合わせで増やさない。
日本語のローマ字入力との衝突が大きい語は登録せず、迷う語は candidate にする。
)MOZKEYAI"));
  // Convert the human-readable escape sequences in the example into tabs.
  prompt->setPlainText(prompt->toPlainText().replace(
      QStringLiteral("\\t"), QStringLiteral("\t")));
  layout->addWidget(prompt);
  auto* controls = new QDialogButtonBox(QDialogButtonBox::Close, &info);
  auto* copy_prompt = controls->addButton(
      QString::fromUtf8("AI用プロンプトをコピー"), QDialogButtonBox::ActionRole);
  QObject::connect(copy_prompt, &QPushButton::clicked, &info,
                   [prompt]() {
    if (auto* clipboard = QGuiApplication::clipboard()) {
      clipboard->setText(prompt->toPlainText());
    }
  });
  QObject::connect(controls, &QDialogButtonBox::rejected,
                   &info, &QDialog::reject);
  layout->addWidget(controls);
  info.exec();
}

// Conservative, editable presets for new profiles and explicit import into
// existing profiles. Avoid common romaji syllables and sentence-like strings.

void UpdateEnglishRowManagement(QTableWidget* table, int row) {
  if (row < 0 || row >= table->rowCount()) return;
  auto* input = table->item(row, 0);
  auto* origin = table->item(row, 4);
  if (!input || !origin) return;
  const QVariantMap original =
      input->data(kEnglishOriginalPresetRole).toMap();
  const QString original_id = original.value(QStringLiteral("id")).toString();
  if (original_id.isEmpty()) return;  // Never adopt ordinary custom rows.
  const auto* preferred = table->item(row, 1);
  const auto* enabled = table->item(row, 3);
  const auto* mode = qobject_cast<QComboBox*>(table->cellWidget(row, 2));
  if (!preferred || !enabled || !mode) return;

  // A user may edit a field and then undo it, even after a table sort.
  const bool matches_original =
      input->text() == original.value(QStringLiteral("input")).toString() &&
      preferred->text() == original.value(QStringLiteral("preferred")).toString() &&
      mode->currentIndex() == original.value(QStringLiteral("mode")).toInt() &&
      (enabled->checkState() == Qt::Checked) ==
          original.value(QStringLiteral("enabled")).toBool();
  bool matches_catalog = false;
  for (const auto& preset :
       config::ConfigHandler::RecommendedEnglishInputExceptions()) {
    if (preset.system_preset_id() != original_id.toStdString()) continue;
    matches_catalog =
        input->text().toStdString() == preset.input() &&
        preferred->text().toStdString() == preset.preferred() &&
        (mode->currentIndex() == 1) ==
            (preset.behavior() == EnglishEntry::CANDIDATE_ONLY) &&
        (enabled->checkState() == Qt::Checked) == preset.enabled();
    break;
  }
  const bool managed = matches_original || matches_catalog;
  const QSignalBlocker blocker(table);
  input->setData(Qt::UserRole, managed ? original_id : QString());
  origin->setText(managed ? QString::fromUtf8("システム")
                          : QString::fromUtf8("カスタム"));
}

void InsertEnglishExceptionRow(QTableWidget* table, const EnglishEntry& rule,
                               int row) {
  table->insertRow(row);
  auto* input_item = new QTableWidgetItem(QString::fromStdString(rule.input()));
  input_item->setData(Qt::UserRole,
                      QString::fromStdString(rule.system_preset_id()));
  if (!rule.system_preset_id().empty()) {
    QVariantMap original;
    original.insert(QStringLiteral("id"),
                    QString::fromStdString(rule.system_preset_id()));
    original.insert(QStringLiteral("input"),
                    QString::fromStdString(rule.input()));
    original.insert(QStringLiteral("preferred"),
                    QString::fromStdString(rule.preferred()));
    original.insert(QStringLiteral("mode"),
                    rule.behavior() == EnglishEntry::CANDIDATE_ONLY ? 1 : 0);
    original.insert(QStringLiteral("enabled"), rule.enabled());
    input_item->setData(kEnglishOriginalPresetRole, original);
  }
  table->setItem(row, 0, input_item);
  table->setItem(row, 1,
                 new QTableWidgetItem(QString::fromStdString(rule.preferred())));
  auto* mode = new EnglishBehaviorComboBox(table);
  mode->addItem(QString::fromUtf8("自動英字化"));
  mode->addItem(QString::fromUtf8("候補のみ"));
  mode->setCurrentIndex(rule.behavior() == EnglishEntry::CANDIDATE_ONLY ? 1 : 0);
  table->setCellWidget(row, 2, mode);
  QObject::connect(mode, QOverload<int>::of(&QComboBox::currentIndexChanged),
                   table, [table, mode](int) {
    for (int i = 0; i < table->rowCount(); ++i) {
      if (table->cellWidget(i, 2) == mode) {
        UpdateEnglishRowManagement(table, i);
        break;
      }
    }
  });
  auto* enabled = new QTableWidgetItem();
  enabled->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
                    Qt::ItemIsUserCheckable);
  enabled->setCheckState(rule.enabled() ? Qt::Checked : Qt::Unchecked);
  table->setItem(row, 3, enabled);
  auto* origin = new QTableWidgetItem(
      QString::fromUtf8(rule.has_system_preset_id() &&
                                !rule.system_preset_id().empty()
                            ? "システム" : "カスタム"));
  origin->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
  table->setItem(row, 4, origin);
}

void AddEnglishExceptionRow(QTableWidget* table, const EnglishEntry& rule) {
  InsertEnglishExceptionRow(table, rule, table->rowCount());
}

// Keep incomplete edits intact when sorting the view. Validation belongs to
// ReadEnglishExceptionRows, at import/export and dialog acceptance only.
struct EnglishTableRowState {
  QString input;
  QString preferred;
  int behavior = 0;
  bool enabled = true;
  QString system_preset_id;
  QVariantMap original_system_preset;
};

std::vector<EnglishTableRowState> CaptureEnglishTableRows(
    QTableWidget* table) {
  std::vector<EnglishTableRowState> rows;
  rows.reserve(table->rowCount());
  for (int row = 0; row < table->rowCount(); ++row) {
    const auto* input = table->item(row, 0);
    const auto* preferred = table->item(row, 1);
    const auto* enabled = table->item(row, 3);
    auto* mode = qobject_cast<QComboBox*>(table->cellWidget(row, 2));
    EnglishTableRowState state;
    if (input) {
      state.input = input->text();
      state.system_preset_id = input->data(Qt::UserRole).toString();
      state.original_system_preset =
          input->data(kEnglishOriginalPresetRole).toMap();
    }
    if (preferred) state.preferred = preferred->text();
    if (mode) state.behavior = mode->currentIndex();
    if (enabled) state.enabled = enabled->checkState() == Qt::Checked;
    rows.push_back(std::move(state));
  }
  return rows;
}

void RestoreEnglishTableRows(QTableWidget* table,
                             const std::vector<EnglishTableRowState>& rows) {
  QSignalBlocker blocker(table);
  table->setRowCount(0);
  for (const auto& state : rows) {
    EnglishEntry rule;
    rule.set_input(state.input.toStdString());
    rule.set_preferred(state.preferred.toStdString());
    rule.set_behavior(state.behavior == 1 ? EnglishEntry::CANDIDATE_ONLY
                                         : EnglishEntry::AUTO_ASCII);
    rule.set_enabled(state.enabled);
    if (!state.system_preset_id.isEmpty()) {
      rule.set_system_preset_id(state.system_preset_id.toStdString());
    }
    AddEnglishExceptionRow(table, rule);
    if (auto* input = table->item(table->rowCount() - 1, 0)) {
      input->setData(kEnglishOriginalPresetRole,
                     state.original_system_preset);
    }
  }
}

std::vector<int> SelectedVisibleEnglishRows(QTableWidget* table) {
  std::vector<int> rows;
  for (const QModelIndex& index : table->selectionModel()->selectedRows()) {
    if (!table->isRowHidden(index.row())) rows.push_back(index.row());
  }
  std::sort(rows.rbegin(), rows.rend());
  rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
  return rows;
}

bool ReadEnglishExceptionRows(QTableWidget* table,
                              std::vector<EnglishEntry>* out,
                              QString* error) {
  out->clear();
  std::map<std::string, int> seen;
  if (table->rowCount() > 4096) {
    *error = QString::fromUtf8("登録数の上限は4096件です。");
    return false;
  }
  for (int row = 0; row < table->rowCount(); ++row) {
    const auto* input = table->item(row, 0);
    const auto* preferred = table->item(row, 1);
    const auto* enabled = table->item(row, 3);
    auto* mode = qobject_cast<QComboBox*>(table->cellWidget(row, 2));
    if (!input || !preferred || !enabled || !mode) {
      *error = QString::fromUtf8("行%1の内容が不完全です。").arg(row + 1);
      return false;
    }
    EnglishEntry rule;
    rule.set_input(input->text().trimmed().toStdString());
    rule.set_preferred(preferred->text().trimmed().toStdString());
    rule.set_behavior(mode->currentIndex() == 1
                          ? EnglishEntry::CANDIDATE_ONLY
                          : EnglishEntry::AUTO_ASCII);
    rule.set_enabled(enabled->checkState() == Qt::Checked);
    const QString preset_id = input->data(Qt::UserRole).toString();
    if (!preset_id.isEmpty()) {
      rule.set_system_preset_id(preset_id.toStdString());
    }
    if (!EnglishRules::IsValidEntry(rule)) {
      *error = QString::fromUtf8(
          "行%1が無効です。入力は小文字a-zの2～64文字、表記は空白を含まないASCIIの1～128文字です。")
                   .arg(row + 1);
      return false;
    }
    if (!seen.emplace(rule.input(), row).second) {
      *error = QString::fromUtf8("入力「%1」が重複しています。")
                   .arg(QString::fromStdString(rule.input()));
      return false;
    }
    out->push_back(std::move(rule));
  }
  return true;
}

bool LoadEnglishExceptionFile(const QByteArray& bytes, bool json,
                              std::vector<EnglishEntry>* out,
                              QString* error) {
  out->clear();
  if (bytes.size() > 2 * 1024 * 1024) {
    *error = QString::fromUtf8("ファイルが2MiBを超えています。");
    return false;
  }
  if (json) {
    QJsonParseError parse_error;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !doc.isObject()) {
      *error = QString::fromUtf8("JSON形式に誤りがあります。");
      return false;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("schema_version")).toInt(-1) != 1 ||
        !root.value(QStringLiteral("rules")).isArray()) {
      *error = QString::fromUtf8("未対応のJSONスキーマです。");
      return false;
    }
    const QJsonArray rules = root.value(QStringLiteral("rules")).toArray();
    for (const QJsonValue value : rules) {
      if (!value.isObject()) {
        *error = QString::fromUtf8("JSONのrulesにはオブジェクトのみ指定できます。");
        return false;
      }
      const QJsonObject obj = value.toObject();
      if (!obj.value(QStringLiteral("input")).isString() ||
          !obj.value(QStringLiteral("preferred")).isString() ||
          !obj.value(QStringLiteral("mode")).isString() ||
          !obj.value(QStringLiteral("enabled")).isBool()) {
        *error = QString::fromUtf8("JSONに必須項目がありません。");
        return false;
      }
      const QString mode = obj.value(QStringLiteral("mode")).toString();
      if (mode != QStringLiteral("auto") &&
          mode != QStringLiteral("candidate")) {
        *error = QString::fromUtf8("不明な動作モードです。");
        return false;
      }
      EnglishEntry rule;
      rule.set_input(obj.value(QStringLiteral("input")).toString().toStdString());
      rule.set_preferred(obj.value(QStringLiteral("preferred")).toString().toStdString());
      rule.set_behavior(mode == QStringLiteral("candidate")
                            ? EnglishEntry::CANDIDATE_ONLY
                            : EnglishEntry::AUTO_ASCII);
      rule.set_enabled(obj.value(QStringLiteral("enabled")).toBool());
      out->push_back(std::move(rule));
    }
  } else {
    QString text = QString::fromUtf8(bytes);
    if (text.startsWith(QChar(0xfeff))) text.remove(0, 1);
    const QStringList lines = text.split(QChar('\n'));
    if (lines.isEmpty() || lines.first().trimmed() !=
          QStringLiteral("input\tpreferred\tmode\tenabled")) {
      *error = QString::fromUtf8("TSVの先頭行は input / preferred / mode / enabled です。");
      return false;
    }
    for (int i = 1; i < lines.size(); ++i) {
      const QString line = lines.at(i).endsWith(QChar('\r'))
                               ? lines.at(i).left(lines.at(i).size() - 1)
                               : lines.at(i);
      if (line.isEmpty()) continue;
      const QStringList fields = line.split(QChar('\t'));
      if (fields.size() != 4 ||
          (fields[2] != QStringLiteral("auto") &&
           fields[2] != QStringLiteral("candidate")) ||
          (fields[3] != QStringLiteral("true") &&
           fields[3] != QStringLiteral("false"))) {
        *error = QString::fromUtf8("TSVの%1行目が不正です。").arg(i + 1);
        return false;
      }
      EnglishEntry rule;
      rule.set_input(fields[0].toStdString());
      rule.set_preferred(fields[1].toStdString());
      rule.set_behavior(fields[2] == QStringLiteral("auto")
                            ? EnglishEntry::AUTO_ASCII
                            : EnglishEntry::CANDIDATE_ONLY);
      rule.set_enabled(fields[3] == QStringLiteral("true"));
      out->push_back(std::move(rule));
    }
  }
  std::map<std::string, bool> seen;
  if (out->size() > 4096) {
    *error = QString::fromUtf8("登録数の上限は4096件です。");
    return false;
  }
  for (const auto& rule : *out) {
    if (!EnglishRules::IsValidEntry(rule) ||
        !seen.emplace(rule.input(), true).second) {
      *error = QString::fromUtf8("無効または重複した登録があります: %1")
                   .arg(QString::fromStdString(rule.input()));
      return false;
    }
  }
  return true;
}

QByteArray ExportEnglishExceptionFile(const std::vector<EnglishEntry>& rows,
                                      bool json) {
  if (json) {
    QJsonArray array;
    for (const auto& rule : rows) {
      QJsonObject item;
      item.insert(QStringLiteral("input"),
                  QString::fromStdString(rule.input()));
      item.insert(QStringLiteral("preferred"),
                  QString::fromStdString(rule.preferred()));
      item.insert(QStringLiteral("mode"),
                  rule.behavior() == EnglishEntry::CANDIDATE_ONLY
                      ? QStringLiteral("candidate") : QStringLiteral("auto"));
      item.insert(QStringLiteral("enabled"), rule.enabled());
      array.append(item);
    }
    QJsonObject root;
    root.insert(QStringLiteral("schema_version"), 1);
    root.insert(QStringLiteral("rules"), array);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
  }
  QByteArray bytes("input\tpreferred\tmode\tenabled\n");
  for (const auto& rule : rows) {
    bytes.append(QByteArray::fromStdString(rule.input()) + '\t' +
                 QByteArray::fromStdString(rule.preferred()) + '\t' +
                 (rule.behavior() == EnglishEntry::CANDIDATE_ONLY
                      ? "candidate" : "auto") + '\t' +
                 (rule.enabled() ? "true" : "false") + '\n');
  }
  return bytes;
}
}  // namespace

void ConfigDialog::EditEnglishInputExceptions() {
  QDialog dialog(this);
  dialog.setWindowTitle(QString::fromUtf8("英字表記辞書の管理"));
  dialog.resize(880, 550);
  auto* layout = new QVBoxLayout(&dialog);
  auto* explanation = new QLabel(
      QString::fromUtf8("登録した小文字の打鍵列に対して優先表記を指定します。"
                        "新規追加は［自動英字化］です。"
                        "後続の英字で別の単語になる場合は［候補のみ］も選べます。"
                        "Ctrl / Shift で複数行選択、列見出しで並び替えができます。"),
      &dialog);
  explanation->setWordWrap(true);
  layout->addWidget(explanation);
  auto* help_row = new QHBoxLayout();
  auto* save_hint = new QLabel(
      QString::fromUtf8("設定を保存するには親画面で［適用］を押してください。"),
      &dialog);
  help_row->addWidget(save_hint, 1);
  auto* details = new QPushButton(QString::fromUtf8("詳しく"), &dialog);
  help_row->addWidget(details);
  layout->addLayout(help_row);
  QObject::connect(details, &QPushButton::clicked, &dialog,
                   [&dialog]() { ShowEnglishExceptionsInfo(&dialog); });
  auto* table = new QTableWidget(0, 5, &dialog);
  table->setHorizontalHeaderLabels({QString::fromUtf8("入力"),
                                    QString::fromUtf8("優先表記"),
                                    QString::fromUtf8("動作"),
                                    QString::fromUtf8("有効"),
                                    QString::fromUtf8("管理区分")});
  table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::ExtendedSelection);
  table->setContextMenuPolicy(Qt::CustomContextMenu);
  for (const auto& entry : english_input_exceptions_) {
    AddEnglishExceptionRow(table, entry);
  }
  auto* search_row = new QHBoxLayout();
  auto* search = new QLineEdit(&dialog);
  search->setPlaceholderText(
      QString::fromUtf8("入力・優先表記を検索（大文字小文字を区別しません）"));
  search->setClearButtonEnabled(true);
  search_row->addWidget(search);
  auto* search_count = new QLabel(&dialog);
  search_row->addWidget(search_count);
  layout->addLayout(search_row);
  layout->addWidget(table);
  auto* auto_update = new QCheckBox(
      QString::fromUtf8("推奨語彙をバージョン更新時に自動更新する"), &dialog);
  auto_update->setChecked(base_config_.auto_update_english_presets());
  auto_update->setToolTip(QString::fromUtf8(
      "システム管理行のみを更新します。自分で変更・削除した規則は復元しません。"));
  layout->addWidget(auto_update);
  auto* buttons = new QHBoxLayout();
  auto* add = new QPushButton(QString::fromUtf8("追加"), &dialog);
  auto* recommended = new QPushButton(
      QString::fromUtf8("推奨語彙を追加"), &dialog);
  auto* reset_system = new QPushButton(
      QString::fromUtf8("推奨語彙を初期状態に戻す"), &dialog);
  auto* reset_all = new QPushButton(
      QString::fromUtf8("英字表記辞書を完全に初期化"), &dialog);
  auto* remove = new QPushButton(QString::fromUtf8("選択行を削除"), &dialog);
  remove->setToolTip(QString::fromUtf8(
      "Ctrl / Shift で複数行を選択できます。Ctrl+A で全行選択できます。"));
  auto* import_button = new QPushButton(QString::fromUtf8("インポート"), &dialog);
  auto* export_button = new QPushButton(QString::fromUtf8("エクスポート"), &dialog);
  for (auto* button : {add, recommended, remove, import_button,
                       export_button}) {
    buttons->addWidget(button);
  }
  layout->addLayout(buttons);
  auto* reset_row = new QHBoxLayout();
  reset_row->addWidget(reset_system);
  reset_row->addWidget(reset_all);
  reset_row->addStretch();
  layout->addLayout(reset_row);
  bool fully_reset = false;
  bool reset_presets = false;
  auto* confirm = new QDialogButtonBox(QDialogButtonBox::Ok |
                                        QDialogButtonBox::Cancel, &dialog);
  layout->addWidget(confirm);

  // Search only hides rows. It never removes them from export or saving.
  const auto refresh_search = [table, search, search_count]() {
    const QString query = search->text().trimmed();
    int visible = 0;
    for (int row = 0; row < table->rowCount(); ++row) {
      const auto* input = table->item(row, 0);
      const auto* preferred = table->item(row, 1);
      const bool match = query.isEmpty() ||
          (input && input->text().contains(query, Qt::CaseInsensitive)) ||
          (preferred &&
           preferred->text().contains(query, Qt::CaseInsensitive));
      table->setRowHidden(row, !match);
      if (match) ++visible;
    }
    search_count->setText(QString::fromUtf8("%1 / %2 件")
                              .arg(visible).arg(table->rowCount()));
  };
  QObject::connect(search, &QLineEdit::textChanged, &dialog,
                   [table, refresh_search](const QString&) {
    table->clearSelection();
    refresh_search();
  });
  QObject::connect(table, &QTableWidget::itemChanged, &dialog,
                   [table, refresh_search](QTableWidgetItem* changed) {
    if (changed && changed->column() != 4) {
      UpdateEnglishRowManagement(table, changed->row());
    }
    refresh_search();
  });

  // Sort by clicking any column heading. Snapshot and recreate complete rows
  // so embedded mode combo boxes remain paired with their text/checkbox data.
  table->horizontalHeader()->setSectionsClickable(true);
  table->horizontalHeader()->setSortIndicatorShown(true);
  table->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
  int sorted_column = -1;
  Qt::SortOrder sorted_order = Qt::AscendingOrder;
  QObject::connect(table->horizontalHeader(), &QHeaderView::sectionClicked,
                   &dialog, [table, refresh_search, &sorted_column,
                             &sorted_order](int column) {
    if (column < 0 || column > 4) return;
    if (sorted_column == column) {
      sorted_order = sorted_order == Qt::AscendingOrder
                         ? Qt::DescendingOrder : Qt::AscendingOrder;
    } else {
      sorted_order = Qt::AscendingOrder;
    }
    sorted_column = column;
    auto rows = CaptureEnglishTableRows(table);
    std::stable_sort(rows.begin(), rows.end(),
                     [column, &sorted_order](const EnglishTableRowState& a,
                                             const EnglishTableRowState& b) {
      int result = 0;
      switch (column) {
        case 0:
          result = QString::compare(a.input, b.input, Qt::CaseInsensitive);
          break;
        case 1:
          result = QString::compare(a.preferred, b.preferred,
                                    Qt::CaseInsensitive);
          break;
        case 2:
          result = a.behavior - b.behavior;
          break;
        case 3:
          result = static_cast<int>(a.enabled) -
                   static_cast<int>(b.enabled);
          break;
        default:
          result = QString::compare(
              a.system_preset_id.isEmpty() ? QStringLiteral("カスタム")
                                            : QStringLiteral("システム"),
              b.system_preset_id.isEmpty() ? QStringLiteral("カスタム")
                                            : QStringLiteral("システム"));
          break;
      }
      return sorted_order == Qt::AscendingOrder ? result < 0 : result > 0;
    });
    RestoreEnglishTableRows(table, rows);
    table->horizontalHeader()->setSortIndicator(column, sorted_order);
    refresh_search();
  });

  const auto insert_row = [table, search, refresh_search,
                           &sorted_column, &dialog](int at) {
    if (table->rowCount() >= 4096) {
      QMessageBox::warning(&dialog, dialog.windowTitle(),
                           QString::fromUtf8("登録数の上限は4096件です。"));
      return;
    }
    EnglishEntry row;
    row.set_input("example");
    row.set_preferred("Example");
    row.set_behavior(EnglishEntry::AUTO_ASCII);
    InsertEnglishExceptionRow(table, row, at);
    // Insertions at an arbitrary position invalidate the displayed sort.
    sorted_column = -1;
    table->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    if (!search->text().isEmpty()) search->clear();
    refresh_search();
    table->setCurrentCell(at, 0);
    table->editItem(table->item(at, 0));
  };
  QObject::connect(add, &QPushButton::clicked, &dialog,
                   [table, insert_row]() { insert_row(table->rowCount()); });
  QObject::connect(recommended, &QPushButton::clicked, &dialog,
                   [table, search, refresh_search, &dialog]() {
    // Do not replace user-defined spellings, modes, or disabled rows.
    // Commit the additions to the outer dialog only after its OK button.
    std::vector<EnglishEntry> existing;
    QString error;
    if (!ReadEnglishExceptionRows(table, &existing, &error)) {
      QMessageBox::warning(&dialog, dialog.windowTitle(), error);
      return;
    }
    int appended = 0;
    for (const auto& preset : config::ConfigHandler::RecommendedEnglishInputExceptions()) {
      if (std::any_of(existing.begin(), existing.end(),
                      [&preset](const EnglishEntry& old) {
                        return old.input() == preset.input();
                      })) {
        continue;
      }
      if (table->rowCount() >= 4096) break;
      AddEnglishExceptionRow(table, preset);
      existing.push_back(preset);
      ++appended;
    }
    if (!search->text().isEmpty()) search->clear();
    refresh_search();
    QMessageBox::information(&dialog, dialog.windowTitle(),
                             QString::fromUtf8("推奨語彙を%1件追加しました。")
                                 .arg(appended));
  });
  // A reset is intentionally explicit; the outer dialog's Apply button is
  // still required before any configuration is persisted.
  const auto replace_rows = [table, search, refresh_search](
      const std::vector<EnglishEntry>& rows) {
    const QSignalBlocker blocker(table);
    table->setRowCount(0);
    for (const auto& row : rows) AddEnglishExceptionRow(table, row);
    search->clear();
    refresh_search();
  };
  QObject::connect(reset_system, &QPushButton::clicked, &dialog,
                   [table, replace_rows, &dialog, &reset_presets]() {
    if (QMessageBox::question(&dialog, dialog.windowTitle(),
        QString::fromUtf8("システム推奨語彙を現在の標準状態に戻します。"
                          "カスタム行は維持します。続行しますか？"),
        QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) return;
    std::vector<EnglishEntry> existing;
    QString error;
    if (!ReadEnglishExceptionRows(table, &existing, &error)) {
      QMessageBox::warning(&dialog, dialog.windowTitle(), error);
      return;
    }
    std::vector<EnglishEntry> kept;
    std::map<std::string, bool> keys;
    for (const auto& row : existing) {
      if (!row.has_system_preset_id() || row.system_preset_id().empty()) {
        kept.push_back(row);
        keys[row.input()] = true;
      }
    }
    for (const auto& row :
         config::ConfigHandler::RecommendedEnglishInputExceptions()) {
      if (keys.emplace(row.input(), true).second) kept.push_back(row);
    }
    replace_rows(kept);
    reset_presets = true;
  });
  QObject::connect(reset_all, &QPushButton::clicked, &dialog,
                   [replace_rows, auto_update, &dialog, &fully_reset]() {
    if (QMessageBox::question(&dialog, dialog.windowTitle(),
        QString::fromUtf8("カスタム行もすべて削除し、英字表記辞書を初期状態に戻します。"
                          "必要に応じて先にエクスポートしてください。続行しますか？"),
        QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) return;
    replace_rows(config::ConfigHandler::RecommendedEnglishInputExceptions());
    auto_update->setChecked(true);
    fully_reset = true;
  });
  const auto remove_selected = [table, refresh_search, &dialog]() {
    const auto rows = SelectedVisibleEnglishRows(table);
    if (rows.empty()) return;
    if (rows.size() > 1 && QMessageBox::question(
            &dialog, dialog.windowTitle(),
            QString::fromUtf8("選択した%1行を削除しますか？")
                .arg(static_cast<int>(rows.size())),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
      return;
    }
    {
      QSignalBlocker blocker(table);
      // Descending indices prevent shifts from deleting the wrong rows.
      for (int row : rows) table->removeRow(row);
    }
    refresh_search();
  };
  QObject::connect(table, &QWidget::customContextMenuRequested, &dialog,
                   [table, insert_row, remove_selected](const QPoint& pos) {
    const int row = table->rowAt(pos.y());
    QMenu menu(table);
    if (row < 0) {
      QAction* append = menu.addAction(QString::fromUtf8("末尾に追加"));
      if (menu.exec(table->viewport()->mapToGlobal(pos)) == append) {
        insert_row(table->rowCount());
      }
      return;
    }
    auto chosen_rows = SelectedVisibleEnglishRows(table);
    if (std::find(chosen_rows.begin(), chosen_rows.end(), row) ==
        chosen_rows.end()) {
      table->clearSelection();
      table->selectRow(row);
      chosen_rows = SelectedVisibleEnglishRows(table);
    }
    QAction* above = menu.addAction(QString::fromUtf8("この行の上に追加"));
    QAction* below = menu.addAction(QString::fromUtf8("この行の下に追加"));
    menu.addSeparator();
    QAction* erase = menu.addAction(
        chosen_rows.size() > 1
            ? QString::fromUtf8("選択した%1行を削除")
                  .arg(static_cast<int>(chosen_rows.size()))
            : QString::fromUtf8("この行を削除"));
    QAction* chosen = menu.exec(table->viewport()->mapToGlobal(pos));
    if (chosen == above) {
      insert_row(row);
    } else if (chosen == below) {
      insert_row(row + 1);
    } else if (chosen == erase) {
      remove_selected();
    }
  });
  QObject::connect(remove, &QPushButton::clicked, &dialog, remove_selected);
  QObject::connect(import_button, &QPushButton::clicked, &dialog,
                   [&dialog, table, search, refresh_search]() {
    const QString path = QFileDialog::getOpenFileName(
        &dialog, QString::fromUtf8("例外規則をインポート"), {},
        QStringLiteral("JSON (*.json);;TSV (*.tsv)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 2 * 1024 * 1024) {
      QMessageBox::warning(&dialog, dialog.windowTitle(),
                           QString::fromUtf8("ファイルを開けないかサイズが大きすぎます。"));
      return;
    }
    std::vector<EnglishEntry> incoming;
    QString error;
    if (!LoadEnglishExceptionFile(file.readAll(),
                                  path.endsWith(QStringLiteral(".json"),
                                                Qt::CaseInsensitive),
                                  &incoming, &error)) {
      QMessageBox::warning(&dialog, dialog.windowTitle(), error);
      return;
    }
    const auto choice = QMessageBox::question(
        &dialog, dialog.windowTitle(),
        QString::fromUtf8("［はい］は入力列が同じ登録を更新し、その他を追加します。"
                          "［いいえ］は全件置換します。"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (choice == QMessageBox::Cancel) return;
    std::vector<EnglishEntry> merged;
    if (choice == QMessageBox::Yes) {
      if (!ReadEnglishExceptionRows(table, &merged, &error)) {
        QMessageBox::warning(&dialog, dialog.windowTitle(), error);
        return;
      }
      for (const auto& entry : incoming) {
        auto it = std::find_if(merged.begin(), merged.end(),
            [&entry](const EnglishEntry& old) {
              return old.input() == entry.input();
            });
        if (it != merged.end()) *it = entry;
        else merged.push_back(entry);
      }
    } else {
      merged = std::move(incoming);
    }
    if (merged.size() > 4096) {
      QMessageBox::warning(&dialog, dialog.windowTitle(),
                           QString::fromUtf8("登録数の上限は4096件です。"));
      return;
    }
    {
      QSignalBlocker blocker(table);
      table->setRowCount(0);
      for (const auto& entry : merged) AddEnglishExceptionRow(table, entry);
    }
    if (!search->text().isEmpty()) search->clear();
    refresh_search();
  });
  QObject::connect(export_button, &QPushButton::clicked, &dialog,
                   [&dialog, table]() {
    std::vector<EnglishEntry> entries;
    QString error;
    if (!ReadEnglishExceptionRows(table, &entries, &error)) {
      QMessageBox::warning(&dialog, dialog.windowTitle(), error);
      return;
    }
    const QString path = QFileDialog::getSaveFileName(
        &dialog, QString::fromUtf8("例外規則をエクスポート"),
        QStringLiteral("english_exceptions.tsv"),
        QStringLiteral("TSV (*.tsv);;JSON (*.json)"));
    if (path.isEmpty()) return;
    const bool json = path.endsWith(QStringLiteral(".json"),
                                    Qt::CaseInsensitive);
    QSaveFile file(path);
    const QByteArray bytes = ExportEnglishExceptionFile(entries, json);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(bytes) != bytes.size() || !file.commit()) {
      file.cancelWriting();
      QMessageBox::warning(&dialog, dialog.windowTitle(),
                           QString::fromUtf8("書き込みに失敗しました。"));
    }
  });
  QObject::connect(confirm, &QDialogButtonBox::rejected,
                   &dialog, &QDialog::reject);
  QObject::connect(confirm, &QDialogButtonBox::accepted, &dialog,
                   [this, table, auto_update, &fully_reset, &reset_presets,
                    &dialog]() {
    std::vector<EnglishEntry> entries;
    QString error;
    if (!ReadEnglishExceptionRows(table, &entries, &error)) {
      QMessageBox::warning(&dialog, dialog.windowTitle(), error);
      return;
    }
    std::map<std::string, EnglishEntry> originals;
    for (const auto& old : english_input_exceptions_) {
      if (!old.system_preset_id().empty()) {
        originals[old.system_preset_id()] = old;
      }
    }
    std::set<std::string> kept_ids;
    for (auto& row : entries) {
      const std::string id = row.system_preset_id();
      if (id.empty()) continue;
      const auto it = originals.find(id);
      bool matches_catalog = false;
      for (const auto& preset :
           config::ConfigHandler::RecommendedEnglishInputExceptions()) {
        if (preset.system_preset_id() != id) continue;
        matches_catalog = SameEnglishRuleContent(row, preset);
        break;
      }
      const bool matches_original =
          it != originals.end() && SameEnglishRuleContent(row, it->second);
      if (!matches_original && !matches_catalog) {
        row.clear_system_preset_id();
        continue;
      }
      kept_ids.insert(id);
    }
    std::set<std::string> suppressed(
        base_config_.suppressed_english_preset_ids().begin(),
        base_config_.suppressed_english_preset_ids().end());
    if (fully_reset) suppressed.clear();
    if (!fully_reset && !reset_presets) {
      std::set<std::string> remaining_inputs;
      for (const auto& row : entries) remaining_inputs.insert(row.input());
      std::set<std::string> official_ids;
      for (const auto& preset :
           config::ConfigHandler::RecommendedEnglishInputExceptions()) {
        official_ids.insert(preset.system_preset_id());
      }
      for (const auto& old : english_input_exceptions_) {
        if (old.system_preset_id().empty() &&
            remaining_inputs.count(old.input()) == 0 &&
            official_ids.count(old.input()) != 0) {
          suppressed.insert(old.input());
        }
      }
    }
    if (reset_presets) {
      for (const auto& preset :
           config::ConfigHandler::RecommendedEnglishInputExceptions()) {
        suppressed.erase(preset.system_preset_id());
      }
    }
    for (const auto& [id, old] : originals) {
      if (kept_ids.find(id) == kept_ids.end() && !reset_presets &&
          !fully_reset) {
        suppressed.insert(id);
      }
    }
    // Explicitly restored managed rows override old tombstones.
    for (const auto& id : kept_ids) suppressed.erase(id);
    base_config_.clear_suppressed_english_preset_ids();
    for (const auto& id : suppressed) {
      base_config_.add_suppressed_english_preset_ids(id);
    }
    base_config_.set_auto_update_english_presets(auto_update->isChecked());
    if (fully_reset) enableEnglishExceptionsCheckBox->setChecked(true);
    english_input_exceptions_ = std::move(entries);
    dialog.accept();
    EnableApplyButton();
  });
  refresh_search();
  dialog.exec();
}

void ConfigDialog::RefreshRomanPresetUi() {
  QSignalBlocker block(romanTablePresetComboBox);
  romanTablePresetComboBox->clear();
  romanTablePresetComboBox->addItem(QStringLiteral("標準"), QStringLiteral("default"));
  romanTablePresetComboBox->addItem(QStringLiteral("Simplified-AZIK"),
                                   QStringLiteral("simplified_azik"));
  romanTablePresetComboBox->addItem(QString::fromUtf8("新月配列"),
                                   QStringLiteral("shingetsu"));
  romanTablePresetComboBox->addItem(QString::fromUtf8("せおと配列"),
                                   QStringLiteral("seoto"));
  romanTablePresetComboBox->addItem(QString::fromUtf8("せおと配列 Plus"),
                                   QStringLiteral("seoto_plus"));
  romanTablePresetComboBox->insertSeparator(romanTablePresetComboBox->count());
  romanTablePresetComboBox->addItem(QStringLiteral("カスタム"), QStringLiteral("custom"));
  if (base_config_.user_roman_table_presets_size() != 0) {
    romanTablePresetComboBox->insertSeparator(romanTablePresetComboBox->count());
  }
  for (const auto &entry : base_config_.user_roman_table_presets()) {
    romanTablePresetComboBox->addItem(QString::fromStdString(entry.name()),
                                     QString::fromStdString("user:" + entry.id()));
  }
  const QString selected = roman_table_preset_id_.empty()
      ? (custom_roman_table_.empty() ? QStringLiteral("default")
                                     : QStringLiteral("custom"))
      : QString::fromStdString(roman_table_preset_id_);
  const int index = romanTablePresetComboBox->findData(selected);
  romanTablePresetComboBox->setCurrentIndex(index >= 0 ? index :
                            romanTablePresetComboBox->findData(QStringLiteral("custom")));

}

void ConfigDialog::SelectRomanPreset(int index) {
  if (index < 0) return;
  const QString selected = romanTablePresetComboBox->itemData(index).toString();
  if (selected == QStringLiteral("custom") && !roman_table_preset_id_.empty()) {
    roman_table_preset_id_.clear();  // Detach, retaining the current snapshot.
  } else if (selected == QStringLiteral("default")) {
    if (roman_table_preset_id_.empty() && custom_roman_table_.empty()) return;
    if (roman_table_preset_id_.empty() && !custom_roman_table_.empty() &&
        !mio::Confirm(this, windowTitle(),
                      QStringLiteral("自分で決めたつづりを置き換えますか？"),
                      QStringLiteral("元に戻せません。"),
                      QStringLiteral("置き換える"))) {
      RefreshRomanPresetUi();
      return;
    }
    roman_table_preset_id_.clear();
    custom_roman_table_.clear();
  } else if (selected != QStringLiteral("custom")) {
    const std::string id = selected.toStdString();
    if (roman_table_preset_id_ == id) return;
    const absl::string_view next =
        config::ResolveRomanTablePreset(base_config_, id);
    if (next.empty()) {
      mio::Say(this, windowTitle(),
               QStringLiteral("このつづりは使えません。"));
      RefreshRomanPresetUi();
      return;
    }
    if (roman_table_preset_id_.empty() && !custom_roman_table_.empty() &&
        !mio::Confirm(this, windowTitle(),
                      QStringLiteral("自分で決めたつづりを置き換えますか？"),
                      QStringLiteral("元に戻せません。"),
                      QStringLiteral("置き換える"))) {
      RefreshRomanPresetUi();
      return;
    }
    roman_table_preset_id_ = id;
    custom_roman_table_.assign(next.data(), next.size());
  } else {
    RefreshRomanPresetUi();
    return;
  }
  RefreshRomanPresetUi();
  EnableApplyButton();
}

void ConfigDialog::EditRomanTable() {
  std::string output;
  std::string preset_id;
  // Personal preset edits are staged inside the modal editor.  Cancel leaves
  // both the input rules and personal library completely unchanged.
  config::Config staged_library = base_config_;
  if (gui::RomanTableEditorDialog::Show(
          this, custom_roman_table_, roman_table_preset_id_, &staged_library,
          &output, &preset_id)) {
    base_config_.mutable_user_roman_table_presets()->CopyFrom(
        staged_library.user_roman_table_presets());
    custom_roman_table_ = output;
    roman_table_preset_id_ = preset_id;
    RefreshRomanPresetUi();
    EnableApplyButton();
  }
}

void ConfigDialog::ResetToDefaults() {
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("すべての設定を初期値に戻しますか？"),
                    QStringLiteral("覚えた内容と履歴、管理者の設定は"
                                   "そのままです。"),
                    QStringLiteral("初期値に戻す"))) {
    return;
  }
  // TODO(taku): remove the dependency to config::ConfigHandler
  // nice to have GET_DEFAULT_CONFIG command
  const bool was_suppressed = suppress_apply_button_update_;
  suppress_apply_button_update_ = true;
  config::Config defaults = config::ConfigHandler::GetProductDefaultConfig();
  for (const auto &item : base_config_.user_roman_table_presets()) {
    *defaults.add_user_roman_table_presets() = item;
  }
  ConvertFromProto(defaults);
  UpdateDependentControls();
  suppress_apply_button_update_ = was_suppressed;
  EnableApplyButton();
}

void ConfigDialog::LaunchAdministrationDialog() {
#ifdef _WIN32
  client_->LaunchTool("administration_dialog", "");
#endif  // _WIN32
}

void ConfigDialog::SetMozkeyAsDefaultIme() {
#ifdef _WIN32
  const std::wstring mozkey_input_tip = mozc::win32::ImeUtil::GetInputTip();
  if (mozkey_input_tip.empty()) {
    mio::Say(this, windowTitle(),
             QStringLiteral("Windows に mio が見つかりません。mio を"
                            "インストールし直してください。"));
    return;
  }
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("mio を既定の日本語入力にしますか？"),
                    QStringLiteral("今の設定は保存され、「元に戻す」で"
                                   "戻せます。"),
                    QStringLiteral("既定にする"))) {
    return;
  }

  // Validate current-session activation before writing any restore point.
  // This may change the active TSF profile, but not the persistent override.
  if (!mozc::win32::ImeUtil::Activate()) {
    mio::Say(this, windowTitle(),
             QStringLiteral("mio に切り替えられないため、Windows の設定は"
                            "変えていません。"));
    return;
  }

  // Save the historical restore point and apply/verify the persistent
  // settings in one PowerShell process. Do not call ImeUtil::SetDefault:
  // its native default changes are not covered by our restore point.
  const int persist_exit_code =
      RunPowerShellScript(BuildSafeSetDefaultImeScript(mozkey_input_tip));
  if (persist_exit_code != 0) {
    mio::Say(this, windowTitle(),
             QStringLiteral("既定の日本語入力を変えられませんでした。変更は"
                            "できるだけ元に戻しましたが、Windows の設定の"
                            "「時刻と言語」で入力方式を確かめてください。"));
    return;
  }

  // The default override and language order are already verified. A TSF
  // activation failure now is a session warning, not a persistent failure.
  mio::Say(this, windowTitle(),
           mozc::win32::ImeUtil::Activate()
               ? QStringLiteral("mio を既定の日本語入力にしました。")
               : QStringLiteral("mio を既定の日本語入力にしました。サインインし"
                                "直すか、Windows を再起動すると変わります。"));
#endif  // _WIN32
}

void ConfigDialog::RestorePreviousDefaultImeSetting() {
#ifdef _WIN32
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("既定の日本語入力を、mio にする前の設定に"
                                   "戻しますか？"),
                    QString(), QStringLiteral("元に戻す"))) {
    return;
  }
  const int exit_code = RunPowerShellScript(BuildRestoreDefaultImeScript());
  QString said;
  if (exit_code == 0 || exit_code == 3) {
    // 3: restored and verified, but the saved restore point stays.
    said = QStringLiteral("元に戻しました。変わらないときは、サインインし直すか、"
                          "Windows を再起動してください。");
  } else if (exit_code == 2) {
    said = QStringLiteral("保存してある前の設定がありません。");
  } else {
    said = QStringLiteral("元に戻せませんでした。Windows の設定の「時刻と言語」で"
                          "入力方式を確かめてください。");
  }
  mio::Say(this, windowTitle(), said);
#endif  // _WIN32
}

// Rows follow the settings they depend on. Those that would mean nothing are
// taken out; those that come back unchanged are grayed.
void ConfigDialog::UpdateDependentControls() {
  for (const Dependent& d : enabled_when_) d.widget->setEnabled(d.when());
  for (const Dependent& d : shown_when_) d.widget->setVisible(d.when());
  UpdateConversionStatusPreview();
  for (QWidget* preview : previews_) preview->update();
}

void ConfigDialog::ShowMyInfoField() {
  if (isMinimized()) showNormal();
  nav_->Select(my_info_page_);
  // After the page is laid out.
  QTimer::singleShot(30, this, [this]() {
    my_info_table_->setFocus(Qt::OtherFocusReason);
    // The first empty value (氏名 when nothing is filled in yet).
    int row = 0;
    for (int r = 0; r < my_info_table_->rowCount(); ++r) {
      const QTableWidgetItem* value = my_info_table_->item(r, 2);
      if (value == nullptr || value->text().trimmed().isEmpty()) {
        row = r;
        break;
      }
    }
    my_info_table_->setCurrentCell(row, 2);
  });
}

// Every page fits the window from side to side. How wide a page has to be is
// known only here: before the window is shown, the look (fonts, paddings) is
// not applied to its parts yet.
void ConfigDialog::showEvent(QShowEvent *event) {
  QDialog::showEvent(event);
  if (event->spontaneous() || width_fitted_) return;
  width_fitted_ = true;
  ensurePolished();
  my_info_table_->setFixedHeight(
      my_info_table_->horizontalHeader()->sizeHint().height() +
      my_info_table_->verticalHeader()->length() + 2);
  int missing = 0;
  const int shown =
      static_cast<QScrollArea *>(pages_->currentWidget())->viewport()->width();
  for (int i = 0; i < pages_->count(); ++i) {
    QWidget *page = static_cast<QScrollArea *>(pages_->widget(i))->widget();
    for (QWidget *w : page->findChildren<QWidget *>()) w->ensurePolished();
    page->layout()->invalidate();
    missing = std::max(missing, page->minimumSizeHint().width() - shown);
  }
  if (missing <= 0) return;
  int wide = width() + missing;
  if (const QScreen *screen = QGuiApplication::primaryScreen()) {
    wide = std::min(wide, screen->availableGeometry().width() - 48);
  }
  if (wide > width()) setMinimumWidth(wide);
}

void ConfigDialog::changeEvent(QEvent* event) {
  QDialog::changeEvent(event);
  if (event->type() == QEvent::ActivationChange && isActiveWindow() &&
      !suppress_apply_button_update_) {
    AdoptOutsideChanges(nullptr);
  }
}

namespace {
// The settings that other sakiyomi windows change by themselves (see
// ConfigDialog::AdoptOutsideChanges), and the metadata the server writes.
void CopyOutsideFields(const config::Config& from, config::Config* to) {
  if (from.has_run_with_you_copy_shelf()) {
    to->set_run_with_you_copy_shelf(from.run_with_you_copy_shelf());
  } else {
    to->clear_run_with_you_copy_shelf();
  }
  if (from.has_run_with_you_copy_shelf_stay_closed()) {
    to->set_run_with_you_copy_shelf_stay_closed(
        from.run_with_you_copy_shelf_stay_closed());
  } else {
    to->clear_run_with_you_copy_shelf_stay_closed();
  }
  if (from.has_run_with_you_typing_history()) {
    to->set_run_with_you_typing_history(from.run_with_you_typing_history());
  } else {
    to->clear_run_with_you_typing_history();
  }
  if (from.has_run_with_you_typing_history_exclude_apps()) {
    to->set_run_with_you_typing_history_exclude_apps(
        from.run_with_you_typing_history_exclude_apps());
  } else {
    to->clear_run_with_you_typing_history_exclude_apps();
  }
  if (from.has_general_config()) {
    *to->mutable_general_config() = from.general_config();
  } else {
    to->clear_general_config();
  }
}
}  // namespace

bool ConfigDialog::AdoptOutsideChanges(config::Config* to_save) {
  if (!server_config_snapshot_ || rwy_copy_shelf_ == nullptr) return false;
  config::Config current;
  if (!client_->GetConfig(&current)) return false;
  const config::Config& snapshot = *server_config_snapshot_;
  if (current.SerializeAsString() == snapshot.SerializeAsString()) {
    return true;
  }
  {
    config::Config normalized = current;
    CopyOutsideFields(snapshot, &normalized);
    if (normalized.SerializeAsString() != snapshot.SerializeAsString()) {
      return false;  // something else changed: the usual conflict message
    }
  }
  // A field the person did not change in this dialog (its control still shows
  // what was last read or applied) follows the server.
  const bool was_suppressed = suppress_apply_button_update_;
  suppress_apply_button_update_ = true;
  if (rwy_copy_shelf_->isChecked() ==
      last_applied_config_.run_with_you_copy_shelf()) {
    rwy_copy_shelf_->setChecked(current.run_with_you_copy_shelf());
    if (to_save != nullptr) {
      to_save->set_run_with_you_copy_shelf(current.run_with_you_copy_shelf());
    }
    last_applied_config_.set_run_with_you_copy_shelf(
        current.run_with_you_copy_shelf());
  }
  if (rwy_copy_shelf_stay_closed_->isChecked() ==
      last_applied_config_.run_with_you_copy_shelf_stay_closed()) {
    rwy_copy_shelf_stay_closed_->setChecked(
        current.run_with_you_copy_shelf_stay_closed());
    if (to_save != nullptr) {
      to_save->set_run_with_you_copy_shelf_stay_closed(
          current.run_with_you_copy_shelf_stay_closed());
    }
    last_applied_config_.set_run_with_you_copy_shelf_stay_closed(
        current.run_with_you_copy_shelf_stay_closed());
  }
  if (rwy_typing_history_->isChecked() ==
      last_applied_config_.run_with_you_typing_history()) {
    rwy_typing_history_->setChecked(current.run_with_you_typing_history());
    if (to_save != nullptr) {
      to_save->set_run_with_you_typing_history(
          current.run_with_you_typing_history());
    }
    last_applied_config_.set_run_with_you_typing_history(
        current.run_with_you_typing_history());
  }
  if (rwy_typing_history_exclude_->text().toStdString() ==
      last_applied_config_.run_with_you_typing_history_exclude_apps()) {
    rwy_typing_history_exclude_->setText(QString::fromStdString(
        current.run_with_you_typing_history_exclude_apps()));
    if (to_save != nullptr) {
      to_save->set_run_with_you_typing_history_exclude_apps(
          current.run_with_you_typing_history_exclude_apps());
    }
    last_applied_config_.set_run_with_you_typing_history_exclude_apps(
        current.run_with_you_typing_history_exclude_apps());
  }
  if (current.has_general_config()) {
    *base_config_.mutable_general_config() = current.general_config();
    *last_applied_config_.mutable_general_config() = current.general_config();
    if (to_save != nullptr) {
      *to_save->mutable_general_config() = current.general_config();
    }
  }
  server_config_snapshot_ = current;
  suppress_apply_button_update_ = was_suppressed;
  EnableApplyButton();
  return true;
}

bool ConfigDialog::CheckMyInfoReadings() {
  for (int r = 0; r < my_info_table_->rowCount(); ++r) {
    const QTableWidgetItem* readings = my_info_table_->item(r, 1);
    const QTableWidgetItem* value = my_info_table_->item(r, 2);
    if (value == nullptr || value->text().trimmed().isEmpty()) continue;
    QString normalized = readings == nullptr ? QString() : readings->text();
    normalized.replace(QStringLiteral("、"), QStringLiteral(","));
    bool any = false;
    for (const QString& reading : normalized.split(QLatin1Char(','))) {
      if (!reading.trimmed().isEmpty()) any = true;
    }
    if (any) continue;
    const QTableWidgetItem* label = my_info_table_->item(r, 0);
    const QString name = label == nullptr || label->text().trimmed().isEmpty()
                             ? QStringLiteral("%1行目").arg(r + 1)
                             : QStringLiteral("「%1」").arg(label->text().trimmed());
    ShowMyInfoField();
    QTimer::singleShot(60, this, [this, r]() {
      my_info_table_->setCurrentCell(r, 1);
    });
    mio::Say(this, windowTitle(),
             QStringLiteral("自分の情報の%1に読みがないため、まだ保存して"
                            "いません。読みを入れてから、もう一度保存して"
                            "ください。")
                 .arg(name));
    return false;
  }
  return true;
}

void ConfigDialog::RecordCurrentStateAsApplied() {
  ConvertToProto(&last_applied_config_);

#ifdef _WIN32
  initial_ime_hot_key_disabled_ = IMEHotKeyDisabledCheckBox->isChecked();
#endif  // _WIN32

}

namespace {
struct MyInfoField {
  const char* label;
  const char* readings;
};
constexpr MyInfoField kMyInfoFields[] = {
    {"氏名", "なまえ,おなまえ,しめい"},
    {"ふりがな", "ふりがな,よみがな,よみ"},
    {"メールアドレス", "めあど,めーる,めーるあどれす,いめーる"},
    {"電話番号", "でんわ,でんわばんごう,けいたい"},
    {"郵便番号", "ゆうびん,ゆうびんばんごう"},
    {"住所", "じゅうしょ,すみ"},
    {"会社名", "かいしゃ,かいしゃめい"},
    {"所属・部署", "しょぞく,ぶしょ"},
    {"URL", "ゆーあーるえる,さいと,ほーむぺーじ"},
};
constexpr int kMyInfoCustomRows = 5;

std::string RwyEscape(const std::string& text) {
  std::string out;
  for (char c : text) {
    if (c == '\t') {
      out += "\\t";
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
    } else if (c == '\\') {
      out += "\\\\";
    } else {
      out += c;
    }
  }
  return out;
}

std::string RwyUnescape(const std::string& text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\\' && i + 1 < text.size()) {
      const char n = text[i + 1];
      if (n == 't') { out += '\t'; ++i; continue; }
      if (n == 'n') { out += '\n'; ++i; continue; }
      if (n == '\\') { out += '\\'; ++i; continue; }
    }
    out += text[i];
  }
  return out;
}
}  // namespace

void ConfigDialog::LoadRunWithYouFiles() {
  // The table: standard fields first, then free rows.
  struct Row {
    QString label, readings, value;
  };
  std::vector<Row> rows;
  for (const MyInfoField& f : kMyInfoFields) {
    rows.push_back({QString::fromUtf8(f.label), QString::fromUtf8(f.readings),
                    QString()});
  }
  std::vector<Row> custom;
  const std::string info_path = FileUtil::JoinPath(
      SystemUtil::GetUserProfileDirectory(), "my_info.tsv");
  const auto info = FileUtil::GetContents(info_path);
  if (info.ok()) {
    // Group the lines (reading, value, label) by (label, value).
    std::vector<std::pair<std::pair<QString, QString>, QStringList>> groups;
    size_t pos = 0;
    const std::string& text = *info;
    while (pos < text.size()) {
      size_t eol = text.find('\n', pos);
      if (eol == std::string::npos) eol = text.size();
      std::string line = text.substr(pos, eol - pos);
      pos = eol + 1;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.empty() || line[0] == '#') continue;
      const size_t t1 = line.find('\t');
      if (t1 == std::string::npos) continue;
      const size_t t2 = line.find('\t', t1 + 1);
      const std::string reading = line.substr(0, t1);
      const std::string value =
          RwyUnescape(line.substr(t1 + 1, t2 == std::string::npos
                                              ? std::string::npos
                                              : t2 - t1 - 1));
      const std::string label =
          t2 == std::string::npos ? std::string() : line.substr(t2 + 1);
      const auto key = std::make_pair(QString::fromUtf8(label),
                                      QString::fromUtf8(value));
      bool found = false;
      for (auto& g : groups) {
        if (g.first == key) {
          g.second.push_back(QString::fromUtf8(reading));
          found = true;
          break;
        }
      }
      if (!found) groups.push_back({key, QStringList{QString::fromUtf8(reading)}});
    }
    for (const auto& g : groups) {
      bool placed = false;
      for (Row& r : rows) {
        if (r.label == g.first.first && r.value.isEmpty()) {
          r.value = g.first.second;
          r.readings = g.second.join(QStringLiteral(","));
          placed = true;
          break;
        }
      }
      if (!placed) {
        custom.push_back({g.first.first, g.second.join(QStringLiteral(",")),
                          g.first.second});
      }
    }
  }
  const int total = static_cast<int>(rows.size()) +
                    std::max<int>(kMyInfoCustomRows,
                                  static_cast<int>(custom.size()) + 1);
  QSignalBlocker blocker(my_info_table_);
  my_info_table_->setRowCount(total);
  int r = 0;
  for (const Row& row : rows) {
    auto* label = new QTableWidgetItem(row.label);
    label->setFlags(label->flags() & ~Qt::ItemIsEditable);
    my_info_table_->setItem(r, 0, label);
    my_info_table_->setItem(r, 1, new QTableWidgetItem(row.readings));
    my_info_table_->setItem(r, 2, new QTableWidgetItem(row.value));
    ++r;
  }
  for (; r < total; ++r) {
    const int i = r - static_cast<int>(rows.size());
    const bool has = i < static_cast<int>(custom.size());
    my_info_table_->setItem(
        r, 0, new QTableWidgetItem(has ? custom[i].label : QString()));
    my_info_table_->setItem(
        r, 1, new QTableWidgetItem(has ? custom[i].readings : QString()));
    my_info_table_->setItem(
        r, 2, new QTableWidgetItem(has ? custom[i].value : QString()));
  }
}

void ConfigDialog::SaveRunWithYouFiles() const {
  // my_info.tsv: reading <TAB> value <TAB> label.
  std::string info =
      "# sakiyomi: my information (reading<TAB>value<TAB>label).\n"
      "# Edit it in the settings dialog. Used only on this PC.\n";
  bool any = false;
  for (int r = 0; r < my_info_table_->rowCount(); ++r) {
    const QTableWidgetItem* label = my_info_table_->item(r, 0);
    const QTableWidgetItem* readings = my_info_table_->item(r, 1);
    const QTableWidgetItem* value = my_info_table_->item(r, 2);
    if (label == nullptr || readings == nullptr || value == nullptr) continue;
    const QString v = value->text().trimmed();
    if (v.isEmpty()) continue;
    const QString normalized =
        QString(readings->text()).replace(QStringLiteral("、"), QStringLiteral(","));
    for (const QString& reading : normalized.split(QLatin1Char(','))) {
      const QString trimmed = reading.trimmed();
      if (trimmed.isEmpty()) continue;
      info += trimmed.toStdString() + "\t" + RwyEscape(v.toStdString()) + "\t" +
              label->text().toStdString() + "\n";
      any = true;
    }
  }
  const std::string info_path = FileUtil::JoinPath(
      SystemUtil::GetUserProfileDirectory(), "my_info.tsv");
  if (any) {
    FileUtil::SetContents(info_path, info).IgnoreError();
  } else {
    FileUtil::UnlinkIfExists(info_path).IgnoreError();
  }
}

bool ConfigDialog::IsModified() const {
  if (my_info_changed_) return true;

  config::Config current_config;
  ConvertToProto(&current_config);

  if (current_config.SerializeAsString() !=
      last_applied_config_.SerializeAsString()) {
    return true;
  }

#ifdef _WIN32
  if (!IsTsfProfileIconCurrent(current_config.windows_ime_icon_style())) {
    return true;
  }

  if (IMEHotKeyDisabledCheckBox->isChecked() !=
      initial_ime_hot_key_disabled_) {
    return true;
  }
#endif  // _WIN32


  return false;
}

void ConfigDialog::SettingChanged() {
  if (suppress_apply_button_update_) return;
  UpdateDependentControls();
  EnableApplyButton();
}

void ConfigDialog::EnableApplyButton() {
  if (suppress_apply_button_update_) {
    return;
  }

  apply_button_->setEnabled(IsModified());
}

bool ConfigDialog::eventFilter(QObject *obj, QEvent *event) {
  if (my_info_table_ != nullptr && obj == my_info_table_) {
    if (event->type() == QEvent::FocusIn &&
        my_info_table_->currentItem() == nullptr) {
      my_info_table_->setCurrentCell(0, 2);
    }
    if (event->type() == QEvent::KeyPress) {
      const int key = static_cast<QKeyEvent*>(event)->key();
      if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        // Not OK, which would close the window in the middle of the table.
        const int row = my_info_table_->currentRow() + 1;
        if (row < my_info_table_->rowCount()) {
          my_info_table_->setCurrentCell(row,
                                         my_info_table_->currentColumn());
        }
        return true;
      }
    }
  }
  if (event->type() == QEvent::Wheel) {
    QWidget *widget = qobject_cast<QWidget *>(obj);
    if (widget != nullptr && isAncestorOf(widget) &&
        (qobject_cast<QComboBox *>(widget) != nullptr ||
         qobject_cast<QAbstractSpinBox *>(widget) != nullptr)) {
      // QComboBox and QAbstractSpinBox normally consume wheel gestures to
      // change their value.  In a settings dialog this is easy to trigger
      // accidentally while scrolling.  Keep the setting unchanged and, when
      // the control lives in a scroll area, forward the same gesture to that
      // scroll area instead.
      ForwardWheelEventToScrollArea(widget,
                                    static_cast<QWheelEvent *>(event));
      return true;
    }
  }

  return QObject::eventFilter(obj, event);
}

}  // namespace gui
}  // namespace mozc
