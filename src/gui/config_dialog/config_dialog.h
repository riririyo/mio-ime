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

#include <QDialog>
#include <QObject>
#include <QString>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QVBoxLayout;
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <cstdint>

#include "client/client_interface.h"
#include "protocol/config.pb.h"

namespace mozc {
namespace gui {

class CharacterFormEditor;

namespace mio {
class Card;
class Nav;
class Swatch;
}  // namespace mio

class ConfigDialog : public QDialog {
  Q_OBJECT;

 public:
  ConfigDialog();

  // Opens the page 自分の情報 and puts the cursor in its table (language bar
  // item 自分の情報; also sent to a dialog that is already open, see
  // config_dialog_libmain.cc).
  void ShowMyInfoField();

 protected:
  bool eventFilter(QObject *obj, QEvent *event) override;
  // sakiyomi: when the dialog becomes active again, it takes over what the
  // copy shelf's menu or the モジレコ window changed meanwhile.
  void changeEvent(QEvent *event) override;
  void showEvent(QShowEvent *event) override;

 private:
  // The pages (config_dialog_pages.cc; 見た目 is in config_dialog.cc).
  void BuildWindow();
  void BuildInputPage();
  void BuildMyInfoPage();
  void BuildCopyShelfPage();
  void BuildRecapPage();
  void BuildTypingHistoryPage();
  void BuildKeysPage();
  void BuildConversionPage();
  void BuildDictionaryPage();
  void BuildLearningPage();
  void BuildAppearancePage();
  void BuildAboutPage();
  QWidget* BuildWindowLook(QWidget* parent, int index, QScrollArea* area);
  void BuildStatusLook(QVBoxLayout* rows);
  void ShowPage(int page);
  // A page in the list at the left; what it holds goes into the layout.
  QVBoxLayout* StartPage(const QString& name);
  mio::Card* AddCard(QVBoxLayout* rows, const QString& heading = QString());
  // Asked again after every change (UpdateDependentControls).
  void EnableWhen(QWidget* widget, std::function<bool()> when);
  void ShowWhen(QWidget* widget, std::function<bool()> when);
  mio::Swatch* MakeSwatch(QWidget* parent, const QString& id,
                          const QString& name);

  void ClearUserHistory();
  void ClearUserPrediction();
  void ClearUnusedUserPrediction();
  void ClearPastedPhrases();
  void SayNotRunning();
  void EditZenzFeedback();
  void EditExternalDictionaries();
  void ShowExternalDictionaryCount();
  void InspectDictionaryCosts();
  void EditKeymap();
  void EditRomanTable();
  void EditEnglishInputExceptions();
  void ResetToDefaults();
  void ResetRendererAppearanceControls();
  void ResetModeIndicatorControls();
  void SetModeIndicatorStyle(
      const config::Config::WindowsModeIndicatorCustomStyle& style);
  void SetConversionStatusStyle(
      const config::Config::ConversionStatusIndicatorStyle& style);
  void LaunchAdministrationDialog();
  void SetMozkeyAsDefaultIme();
  void RestorePreviousDefaultImeSetting();
  // A control was changed by the person.
  void SettingChanged();
  void EnableApplyButton();

  bool GetConfig(config::Config *config);
  commands::Output::ConfigUpdateResult SetConfig(
      const config::Config& config, config::Config* committed);
  void ConvertToProto(config::Config *config) const;
  void UpdateConversionStatusPreview();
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

  struct Dependent {
    QWidget* widget;
    std::function<bool()> when;
  };
  std::vector<Dependent> enabled_when_;
  std::vector<Dependent> shown_when_;
  std::vector<QWidget*> previews_;
  QWidget* conversion_status_preview_ = nullptr;

  mio::Nav* nav_ = nullptr;
  QStackedWidget* pages_ = nullptr;
  std::vector<QString> page_names_;
  int my_info_page_ = 0;
  int about_page_ = 0;
  QLabel* page_title_ = nullptr;
  QPushButton* reset_button_ = nullptr;
  QPushButton* save_button_ = nullptr;
  QPushButton* cancel_button_ = nullptr;
  QPushButton* apply_button_ = nullptr;

  // The other settings, with the names they had in Mozc.
  QComboBox* inputModeComboBox = nullptr;
  QComboBox* punctuationsSettingComboBox = nullptr;
  QComboBox* symbolsSettingComboBox = nullptr;
  QComboBox* spaceCharacterFormComboBox = nullptr;
  QComboBox* selectionShortcutModeComboBox = nullptr;
  QComboBox* numpadCharacterFormComboBox = nullptr;
  QComboBox* keymapSettingComboBox = nullptr;
  QComboBox* romanTablePresetComboBox = nullptr;
  QComboBox* historyLearningLevelComboBox = nullptr;
  QComboBox* shiftKeyModeSwitchComboBox = nullptr;
  QComboBox* modeIndicatorThemeComboBox = nullptr;
  QPushButton* editKeymapButton = nullptr;
  QPushButton* editRomanTableButton = nullptr;
  QCheckBox* deleteLearningOnCommitUndoCheckBox = nullptr;
  QCheckBox* enableEnglishExceptionsCheckBox = nullptr;
  QCheckBox* localUsageDictionaryCheckBox = nullptr;
  QCheckBox* singleKanjiConversionCheckBox = nullptr;
  QCheckBox* symbolConversionCheckBox = nullptr;
  QCheckBox* emoticonConversionCheckBox = nullptr;
  QCheckBox* t13nConversionCheckBox = nullptr;
  QCheckBox* zipcodeConversionCheckBox = nullptr;
  QCheckBox* spellingCorrectionCheckBox = nullptr;
  QCheckBox* calculatorCheckBox = nullptr;
  QCheckBox* numberConversionCheckBox = nullptr;
  QCheckBox* dateConversionCheckBox = nullptr;
  QCheckBox* emojiConversionCheckBox = nullptr;
  QCheckBox* autoSwitchCompositionMode = nullptr;
  QCheckBox* showCandidateWindowOnInitialConversionCheckBox = nullptr;
  QCheckBox* liveConversionCheckBox = nullptr;
  QCheckBox* showLiveConversionRubyWindow = nullptr;
  QCheckBox* useAutoConversion = nullptr;
  QCheckBox* kutenCheckBox = nullptr;
  QCheckBox* toutenCheckBox = nullptr;
  QCheckBox* questionMarkCheckBox = nullptr;
  QCheckBox* exclamationMarkCheckBox = nullptr;
  QCheckBox* useDirectCommit = nullptr;
  QCheckBox* directCommitKutenCheckBox = nullptr;
  QCheckBox* directCommitToutenCheckBox = nullptr;
  QCheckBox* directCommitQuestionMarkCheckBox = nullptr;
  QCheckBox* directCommitExclamationMarkCheckBox = nullptr;
  QCheckBox* directCommitOpenParenthesisCheckBox = nullptr;
  QCheckBox* directCommitCloseParenthesisCheckBox = nullptr;
  QCheckBox* directCommitOpenBracketCheckBox = nullptr;
  QCheckBox* directCommitCloseBracketCheckBox = nullptr;
  QCheckBox* directCommitMiddleDotCheckBox = nullptr;
  QCheckBox* useModeIndicator = nullptr;
  QCheckBox* zenzLiveCorrectionCheckBox = nullptr;
  QCheckBox* zenzDeferLiveConversionDisplayCheckBox = nullptr;
  QCheckBox* zenzStrictReadingPreservationCheckBox = nullptr;
  QCheckBox* zenzSuppressEmojiChangesCheckBox = nullptr;
  QCheckBox* zenzLiveCorrectionRightContextCheckBox = nullptr;
  QCheckBox* zenzMozcHistoryLearningCheckBox = nullptr;
  QCheckBox* zenzFeedbackRecordingCheckBox = nullptr;
  QCheckBox* zenzFeedbackReuseCheckBox = nullptr;
  QCheckBox* zenzFeedbackAutoBlockCheckBox = nullptr;
  QCheckBox* zenzFeedbackMinKeyLengthCheckBox = nullptr;
  QCheckBox* dimPendingRomanInputCheckBox = nullptr;
  QCheckBox* inputPreeditTextColorCheckBox = nullptr;
  QCheckBox* inputPreeditBackgroundColorCheckBox = nullptr;
  QCheckBox* inputPreeditUnderlineColorCheckBox = nullptr;
  QCheckBox* targetPreeditTextColorCheckBox = nullptr;
  QCheckBox* targetPreeditBackgroundColorCheckBox = nullptr;
  QCheckBox* targetPreeditUnderlineColorCheckBox = nullptr;
  QCheckBox* zenzPreeditTextColorCheckBox = nullptr;
  QCheckBox* zenzPreeditBackgroundColorCheckBox = nullptr;
  QCheckBox* zenzPreeditUnderlineColorCheckBox = nullptr;
  QCheckBox* historySuggestCheckBox = nullptr;
  QCheckBox* dictionarySuggestCheckBox = nullptr;
  QCheckBox* realtimeConversionCheckBox = nullptr;
  QCheckBox* incognitoModeCheckBox = nullptr;
  QCheckBox* presentationModeCheckBox = nullptr;
  QCheckBox* IMEHotKeyDisabledCheckBox = nullptr;
  QSpinBox* liveConversionDelaySpinBox = nullptr;
  QSpinBox* liveConversionMinKeyLengthSpinBox = nullptr;
  QSpinBox* zenzLiveCorrectionDelaySpinBox = nullptr;
  QSpinBox* zenzLiveCorrectionMinKeyLengthSpinBox = nullptr;
  QSpinBox* zenzDeferredPresentationTimeoutSpinBox = nullptr;
  QSpinBox* zenzLiveCorrectionRightContextLengthSpinBox = nullptr;
  QSpinBox* zenzFeedbackAutoBlockRejectThresholdSpinBox = nullptr;
  QSpinBox* zenzFeedbackAutoBlockMinimumRejectPercentageSpinBox = nullptr;
  QSpinBox* zenzFeedbackMinKeyLengthSpinBox = nullptr;
  QSpinBox* pendingRomanDimnessSpinBox = nullptr;
  QSpinBox* suggestionsSizeSpinBox = nullptr;
  QLineEdit* zenzLiveCorrectionProfileLineEdit = nullptr;
  QLineEdit* zenzLiveCorrectionTopicLineEdit = nullptr;
  QLineEdit* zenzLiveCorrectionStyleLineEdit = nullptr;
  QLineEdit* zenzLiveCorrectionSettingsLineEdit = nullptr;
  mio::Swatch* inputPreeditTextColorButton = nullptr;
  mio::Swatch* inputPreeditBackgroundColorButton = nullptr;
  mio::Swatch* inputPreeditUnderlineColorButton = nullptr;
  mio::Swatch* targetPreeditTextColorButton = nullptr;
  mio::Swatch* targetPreeditBackgroundColorButton = nullptr;
  mio::Swatch* targetPreeditUnderlineColorButton = nullptr;
  mio::Swatch* zenzPreeditTextColorButton = nullptr;
  mio::Swatch* zenzPreeditBackgroundColorButton = nullptr;
  mio::Swatch* zenzPreeditUnderlineColorButton = nullptr;
  CharacterFormEditor* characterFormEditor = nullptr;
  QCheckBox* external_dictionary_enabled_ = nullptr;
  QLabel* external_dictionary_summary_ = nullptr;
  // "入力の補助を使う" (= run_with_you_continuation).
  QCheckBox* rwy_master_ = nullptr;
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
  QCheckBox* rwy_copy_shelf_click_only_ = nullptr;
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
  QCheckBox* rwy_inline_ = nullptr;
  QComboBox* rwy_inline_accept_ = nullptr;
  QCheckBox* rwy_number_fullwidth_ = nullptr;
  QCheckBox* rwy_number_comma_ = nullptr;
  QSpinBox* rwy_copy_size_ = nullptr;
  QTableWidget* my_info_table_ = nullptr;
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
};

}  // namespace gui
}  // namespace mozc
#endif  // MOZC_GUI_CONFIG_DIALOG_CONFIG_DIALOG_H_
