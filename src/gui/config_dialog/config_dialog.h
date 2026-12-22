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

#ifndef MOZC_GUI_CONFIG_DIALOG_CONFIG_DIALOG_H_
#define MOZC_GUI_CONFIG_DIALOG_CONFIG_DIALOG_H_

#include <QObject>
#include <QByteArray>
#include <QStringList>
#include <QTimer>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <cstdint>

#include "client/client_interface.h"
#include "gui/config_dialog/ui_config_dialog.h"
#include "protocol/config.pb.h"

namespace mozc {
namespace gui {

namespace mio {
class Nav;
}  // namespace mio

class ConfigDialog : public QDialog, private Ui::ConfigDialog {
  Q_OBJECT;

 public:
  ConfigDialog();

  // sakiyomi: shows the sakiyomi tab scrolled to the "自分の情報" table and
  // puts the cursor there (language bar item "自分の情報"; also sent to a
  // dialog that is already open, see config_dialog_libmain.cc).
  void ShowMyInfoField();
  void BuildShell();
  void ShowPage(int page);

  // Methods defined in the 'slots' section (Qt's extension) will be processed
  // by Qt's moc tool (moc.exe on Windows). Unfortunately, preprocessor macros
  // defined for C/C++ are not automatically passed into the moc tool.
  // For example, you need to call the moc tool with '-D' option as
  // 'moc -DENABLE_FOOBER ...' to make the moc tool aware of the ENABLE_FOOBER
  // macro. http://developer.qt.nokia.com/doc/qt-4.8/moc.html
  // So basically we must not use any #ifdef macro in slot declarations.
  // Otherwise, methods enclosed by "ifdef ENABLE_FOOBER" will be simply ignored
  // by the moc tool and |QObject::connect| against these methods results in
  // failure. See b/5935351 about how we found this issue.
 protected slots:
  virtual void clicked(QAbstractButton *button);
  virtual void ClearUserHistory();
  virtual void ClearUserPrediction();
  virtual void ClearUnusedUserPrediction();
  virtual void EditZenzFeedback();
  virtual void EditUserDictionary();
  virtual void InspectDictionaryCosts();
  virtual void EditKeymap();
  virtual void EditRomanTable();
  virtual void EditEnglishInputExceptions();
  virtual void ResetToDefaults();
  virtual void SelectInputModeSetting(int index);
  virtual void SelectLiveConversionSetting(int state);
  virtual void SelectZenzLiveCorrectionSetting(int state);
  virtual void SelectZenzDeferredPresentationSetting(int state);
  virtual void SelectZenzRightContextSetting(int state);
  virtual void SelectZenzFeedbackReuseSetting(int state);
  virtual void SelectZenzFeedbackAutoBlockSetting(int state);
  virtual void SelectAutoConversionSetting(int state);
  virtual void SelectDirectCommitSetting(int state);
  virtual void SelectSuggestionSetting(int state);
  virtual void SelectPreeditColor();
  virtual void SelectRendererAppearanceColor();
  virtual void SelectRendererShadowDirectionPreset();
  virtual void LoadRendererLightAppearance();
  virtual void LoadRendererDarkAppearance();
  virtual void LoadRendererCandidateAppearance();
  virtual void ResetRendererAppearanceControls();
  virtual void UpdateRendererAppearanceControls();
  virtual void LaunchAdministrationDialog();
  virtual void SetMozkeyAsDefaultIme();
  virtual void RestorePreviousDefaultImeSetting();
  virtual void EnableApplyButton();

 protected:
  bool eventFilter(QObject *obj, QEvent *event) override;
  // sakiyomi: when the dialog becomes active again, it takes over what the
  // copy shelf's menu or the モジレコ window changed meanwhile.
  void changeEvent(QEvent *event) override;
  void showEvent(QShowEvent *event) override;

 private:
  bool GetConfig(config::Config *config);
  commands::Output::ConfigUpdateResult SetConfig(
      const config::Config& config, config::Config* committed);
  void ConvertToProto(config::Config *config) const;
  void InitializeRendererAppearanceControls();
  void UpdateConversionStatusPreview();
  void InitializeWindowsImeIconStyleControls();
  void ConvertRendererAppearanceFromProto(const config::Config &config);
  void ConvertRendererAppearanceToProto(config::Config *config) const;
  void ConvertFromProto(const config::Config &config);
  bool Update();
  void Reload();
  void UpdateDependentControls();
  void RecordCurrentStateAsApplied();
  bool IsModified() const;
  // Run with you: my_info.tsv in the user profile folder.
  void LoadRunWithYouFiles();
  void SaveRunWithYouFiles() const;
  // Grays out what "入力を助ける機能" stops when it is off.
  void UpdateRunWithYouDependents();
  // Other sakiyomi windows change a few settings while this dialog is open
  // (the copy shelf's tray / handle menu: "コピー棚を使う"; the モジレコ
  // window: the recording and "記録しないアプリ"). Reads the server's
  // settings; when only those fields differ from what the dialog read, the
  // fields the person did not change here follow the server (controls,
  // `to_save` when given, and the snapshot used for the next save). Returns
  // false when anything else changed too.
  bool AdoptOutsideChanges(config::Config* to_save);
  // "読みが空の行があります": a row of 自分の情報 with a value and no
  // reading. Selects it and returns false.
  bool CheckMyInfoReadings();

  QWidget* conversion_status_preview_ = nullptr;
  // The settings-only controls are added to the existing Dictionary tab.
  QCheckBox* external_dictionary_enabled_ = nullptr;
  QLabel* external_dictionary_summary_ = nullptr;
  // Run with you: continuation candidates on/off and the first category.
  // "入力を助ける機能" (= run_with_you_continuation).
  QCheckBox* rwy_master_ = nullptr;
  // What the switch at the top grays out.
  std::vector<QWidget*> rwy_dependents_;
  // Rows that also follow the setting they stand under.
  QWidget* rwy_inline_key_row_ = nullptr;
  std::vector<QWidget*> rwy_number_rows_;
  std::vector<QWidget*> rwy_shelf_rows_;
  QWidget* rwy_tab_ = nullptr;
  QScrollArea* rwy_scroll_ = nullptr;
  // The parts of the mio page: each is a page of the list at the left.
  struct RwyPart {
    QString name;
    QString note;
    int first = 0;  // place in rwy_page_layout_
  };
  std::vector<RwyPart> rwy_parts_;
  int rwy_my_info_part_ = 0;
  mio::Nav* nav_ = nullptr;
  std::vector<QWidget*> old_tabs_;
  QLabel* page_title_ = nullptr;
  QLabel* page_note_ = nullptr;
  QCheckBox* rwy_app_learning_ = nullptr;
  QCheckBox* rwy_english_ = nullptr;
  QCheckBox* rwy_learn_notice_ = nullptr;
  QCheckBox* rwy_my_info_ = nullptr;
  QCheckBox* rwy_number_format_ = nullptr;
  QCheckBox* rwy_typo_ = nullptr;
  QCheckBox* rwy_typo_fix_ = nullptr;
  QCheckBox* rwy_copy_shelf_ = nullptr;
  QCheckBox* rwy_copy_shelf_downloads_ = nullptr;
  QCheckBox* rwy_copy_shelf_stay_closed_ = nullptr;
  QCheckBox* rwy_copy_shelf_search_ = nullptr;
  QCheckBox* rwy_copy_shelf_screen_text_ = nullptr;
  QCheckBox* rwy_copy_shelf_multi_paste_ = nullptr;
  QCheckBox* rwy_copy_shelf_templates_ = nullptr;
  QCheckBox* rwy_monthly_recap_ = nullptr;
  QComboBox* rwy_copy_shelf_seconds_ = nullptr;
  QCheckBox* rwy_typing_history_ = nullptr;
  QComboBox* rwy_typing_history_minutes_ = nullptr;
  QLineEdit* rwy_typing_history_exclude_ = nullptr;
  QCheckBox* rwy_rewrite_menu_ = nullptr;
  QCheckBox* rwy_kana_helpers_ = nullptr;
  QCheckBox* rwy_zenz_topic_ = nullptr;
  bool width_fitted_ = false;
  QCheckBox* rwy_small_lm_ = nullptr;
  QLabel* rwy_small_lm_status_ = nullptr;
  QPushButton* rwy_small_lm_download_ = nullptr;
  QCheckBox* rwy_inline_ = nullptr;
  QComboBox* rwy_inline_accept_ = nullptr;
  QCheckBox* rwy_number_fullwidth_ = nullptr;
  QCheckBox* rwy_number_comma_ = nullptr;
  QSpinBox* rwy_copy_size_ = nullptr;
  QTableWidget* my_info_table_ = nullptr;
  QWidget* rwy_page_ = nullptr;
  QVBoxLayout* rwy_page_layout_ = nullptr;
  std::vector<config::Config::ExternalDictionarySourceOptions>
      external_dictionary_sources_;
  std::unique_ptr<client::ClientInterface> client_;
  std::string custom_keymap_table_;
  std::string custom_roman_table_;
  std::vector<config::Config::EnglishInputException> english_input_exceptions_;
  std::string roman_table_preset_id_;
  void RefreshRomanPresetUi();
  void SelectRomanPreset(int index);
  // Only populated by a successful GET_CONFIG or conditional save response.
  // Never modified by editors, defaults, or UI conversion.
  std::optional<config::Config> server_config_snapshot_;
  // Editable base, including fields not represented by GUI controls.
  config::Config base_config_;
  config::Config last_applied_config_;
  bool initial_ime_hot_key_disabled_;
  bool initial_startup_enabled_;
  bool suppress_apply_button_update_;
  // 自分の情報 was edited and not saved yet.
  bool my_info_changed_ = false;
  int initial_preedit_method_;
  bool initial_use_keyboard_to_change_preedit_method_;
  bool initial_use_mode_indicator_;
  int initial_windows_ime_icon_style_;

  bool initial_use_custom_preedit_text_color_;
  uint32_t initial_preedit_text_color_;
  bool initial_use_custom_preedit_background_color_;
  uint32_t initial_preedit_background_color_;
  bool initial_use_custom_preedit_underline_color_;
  uint32_t initial_preedit_underline_color_;

  bool initial_use_custom_preedit_target_text_color_;
  uint32_t initial_preedit_target_text_color_;
  bool initial_use_custom_preedit_target_background_color_;
  uint32_t initial_preedit_target_background_color_;
  bool initial_use_custom_preedit_target_underline_color_;
  uint32_t initial_preedit_target_underline_color_;

  bool initial_use_custom_zenz_live_correction_text_color_;
  uint32_t initial_zenz_live_correction_text_color_;
  bool initial_use_custom_zenz_live_correction_background_color_;
  uint32_t initial_zenz_live_correction_background_color_;
  bool initial_use_custom_zenz_live_correction_underline_color_;
  uint32_t initial_zenz_live_correction_underline_color_;

  std::map<QString, config::Config::SessionKeymap>
      keymapname_sessionkeymap_map_;
};

}  // namespace gui
}  // namespace mozc
#endif  // MOZC_GUI_CONFIG_DIALOG_CONFIG_DIALOG_H_
