// Copyright 2010-2021, Google Inc.
// All rights reserved.

#include "gui/config_dialog/command_sequence_editor_dialog.h"

#include <algorithm>

#include <QAbstractItemModel>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QListWidgetItem>
#include <QPushButton>
#include <QVBoxLayout>

#include "absl/strings/ascii.h"
#include "absl/strings/str_split.h"
#include "gui/config_dialog/mio_widgets.h"

namespace mozc {
namespace gui {
namespace {

constexpr int kRawCommandRole = Qt::UserRole;

QStringList SplitCommandSequence(const QString& raw_sequence) {
  QStringList result;
  const std::string raw = raw_sequence.toStdString();

  for (absl::string_view token :
       absl::StrSplit(raw, '|', absl::SkipEmpty())) {
    token = absl::StripAsciiWhitespace(token);
    if (!token.empty()) {
      result << QString::fromStdString(std::string(token));
    }
  }

  return result;
}

}  // namespace

CommandSequenceEditorDialog::CommandSequenceEditorDialog(
    const QStringList& raw_commands,
    const QHash<QString, QString>& raw_to_display,
    QWidget* parent)
    : QDialog(parent),
      raw_commands_(raw_commands),
      raw_to_display_(raw_to_display) {
  setWindowTitle(QStringLiteral("キーで行う操作"));

  filter_edit_ = new QLineEdit(this);
  filter_edit_->setPlaceholderText(QStringLiteral("検索"));
  filter_edit_->setAccessibleName(QStringLiteral("操作を検索"));
  filter_edit_->setClearButtonEnabled(true);
  available_list_ = new QListWidget(this);
  sequence_list_ = new QListWidget(this);

  const auto button = [this](const QString& text) {
    auto* push = new QPushButton(text, this);
    // Enter belongs to the button that takes the operations over.
    push->setAutoDefault(false);
    return push;
  };
  QPushButton* add_button = button(QStringLiteral("追加"));
  QPushButton* remove_button = button(QStringLiteral("外す"));
  QPushButton* up_button = button(QStringLiteral("上へ"));
  QPushButton* down_button = button(QStringLiteral("下へ"));
  QPushButton* clear_button = button(QStringLiteral("すべて外す"));

  auto* available_label = new QLabel(QStringLiteral("選べる操作"), this);
  available_label->setBuddy(available_list_);
  auto* sequence_label = new QLabel(QStringLiteral("上から順に行う操作"), this);
  sequence_label->setBuddy(sequence_list_);

  auto* grid = new QGridLayout;
  grid->setHorizontalSpacing(12);
  grid->setVerticalSpacing(8);
  grid->addWidget(available_label, 0, 0);
  grid->addWidget(sequence_label, 0, 2);
  grid->addWidget(filter_edit_, 1, 0);
  grid->addWidget(available_list_, 2, 0);
  grid->addWidget(sequence_list_, 1, 2, 2, 1);
  auto* buttons = new QVBoxLayout;
  buttons->setSpacing(8);
  buttons->addWidget(add_button);
  buttons->addWidget(remove_button);
  buttons->addSpacing(16);
  buttons->addWidget(up_button);
  buttons->addWidget(down_button);
  buttons->addSpacing(16);
  buttons->addWidget(clear_button);
  buttons->addStretch();
  grid->addLayout(buttons, 1, 1, 2, 1);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(2, 1);

  QDialogButtonBox* button_box =
      new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                           this);
  auto* root_layout = new QVBoxLayout(this);
  root_layout->setContentsMargins(20, 16, 20, 16);
  root_layout->setSpacing(16);
  root_layout->addLayout(grid);
  root_layout->addWidget(button_box);
  mio::DressWindow(this, QStringLiteral("決定"));

  const auto update_buttons = [=, this]() {
    const int row = sequence_list_->currentRow();
    const int count = sequence_list_->count();
    add_button->setEnabled(available_list_->currentItem() != nullptr);
    remove_button->setEnabled(row >= 0);
    up_button->setEnabled(row > 0);
    down_button->setEnabled(row >= 0 && row + 1 < count);
    clear_button->setEnabled(count > 0);
    button_box->button(QDialogButtonBox::Ok)->setEnabled(count > 0);
  };
  connect(available_list_, &QListWidget::currentRowChanged, this,
          update_buttons);
  connect(sequence_list_, &QListWidget::currentRowChanged, this,
          update_buttons);
  connect(sequence_list_->model(), &QAbstractItemModel::rowsInserted, this,
          update_buttons);
  connect(sequence_list_->model(), &QAbstractItemModel::rowsRemoved, this,
          update_buttons);
  connect(sequence_list_->model(), &QAbstractItemModel::modelReset, this,
          update_buttons);

  connect(filter_edit_, &QLineEdit::textChanged,
          this, [this]() { UpdateAvailableFilter(); });
  connect(add_button, &QPushButton::clicked,
          this, [this]() { AddSelectedCommand(); });
  connect(remove_button, &QPushButton::clicked,
          this, [this]() { RemoveSelectedCommand(); });
  connect(up_button, &QPushButton::clicked,
          this, [this]() { MoveSelectedCommandUp(); });
  connect(down_button, &QPushButton::clicked,
          this, [this]() { MoveSelectedCommandDown(); });
  connect(clear_button, &QPushButton::clicked,
          this, [this]() { ClearSequence(); });
  connect(available_list_, &QListWidget::itemDoubleClicked,
          this, [this](QListWidgetItem*) { AddSelectedCommand(); });
  connect(sequence_list_, &QListWidget::itemDoubleClicked,
          this, [this](QListWidgetItem* item) {
            if (item == nullptr) return;
            const QString raw = item->data(kRawCommandRole).toString();
            if (!raw.startsWith(QStringLiteral("Delay("))) {
              RemoveSelectedCommand();  // Preserve existing double-click UX.
              return;
            }
            bool valid = false;
            const int old_ms = raw.mid(6, raw.size() - 7).toInt(&valid);
            if (!valid) return;
            const int ms = AskDelay(old_ms);
            if (ms >= 0) {
              const QString updated = QStringLiteral("Delay(%1)").arg(ms);
              item->setData(kRawCommandRole, updated);
              item->setText(DisplayNameForRawCommand(updated));
            }
          });
  connect(button_box, &QDialogButtonBox::accepted, this, [this]() {
    for (int i = 0; i < sequence_list_->count(); ++i) {
      const QString raw =
          sequence_list_->item(i)->data(kRawCommandRole).toString();
      if ((raw == QStringLiteral("RevertZenzToMozc") ||
           raw == QStringLiteral("BlockVisibleZenzCorrection")) &&
          sequence_list_->count() != 1) {
        mio::Say(this, windowTitle(),
                 QStringLiteral("「%1」は、ほかの操作と一緒に使えません。")
                     .arg(sequence_list_->item(i)->text()));
        return;
      }
      if ((i == 0 && raw.startsWith(QStringLiteral("Delay("))) ||
          (i + 1 < sequence_list_->count() &&
           (raw == QStringLiteral("ForceZenzLiveCorrection") ||
            raw == QStringLiteral("ForceZenzLiveCorrectionWithoutFeedback")))) {
        mio::Say(this, windowTitle(),
                 i == 0 && raw.startsWith(QStringLiteral("Delay("))
                     ? QStringLiteral("「待つ」は最初に置けません。")
                     : QStringLiteral("「%1」は最後に置いてください。")
                           .arg(sequence_list_->item(i)->text()));
        return;
      }
    }
    accept();
  });
  connect(button_box, &QDialogButtonBox::rejected,
          this, &QDialog::reject);

  PopulateAvailableCommands();
  update_buttons();
  resize(720, 480);
}

void CommandSequenceEditorDialog::SetCommandSequence(
    const QString& raw_sequence) {
  sequence_list_->clear();

  for (const QString& raw_command : SplitCommandSequence(raw_sequence)) {
    AddSequenceCommand(raw_command);
  }
}

QString CommandSequenceEditorDialog::command_sequence() const {
  QStringList raw_commands;
  for (int i = 0; i < sequence_list_->count(); ++i) {
    const QListWidgetItem* item = sequence_list_->item(i);
    raw_commands << item->data(kRawCommandRole).toString();
  }
  return raw_commands.join("|");
}

QString CommandSequenceEditorDialog::display_text() const {
  QStringList display_commands;
  for (int i = 0; i < sequence_list_->count(); ++i) {
    display_commands << sequence_list_->item(i)->text();
  }
  return display_commands.join(QString::fromUtf8(" → "));
}

void CommandSequenceEditorDialog::PopulateAvailableCommands() {
  available_list_->clear();

  for (const QString& raw_command : raw_commands_) {
    QListWidgetItem* item =
        new QListWidgetItem(DisplayNameForRawCommand(raw_command),
                            available_list_);
    item->setData(kRawCommandRole, raw_command);
  }

  UpdateAvailableFilter();
}

void CommandSequenceEditorDialog::AddSelectedCommand() {
  QListWidgetItem* item = available_list_->currentItem();
  if (item == nullptr) {
    return;
  }

  QString raw = item->data(kRawCommandRole).toString();
  if (raw == QStringLiteral("Delay")) {
    if (sequence_list_->count() == 0) {
      // The first command determines the keymap's initial input state.
      // Delay is deliberately only a continuation step.
      mio::Say(this, windowTitle(),
               QStringLiteral("「待つ」は最初に置けません。"));
      return;
    }
    const int ms = AskDelay(700);
    if (ms < 0) return;
    raw = QStringLiteral("Delay(%1)").arg(ms);
  }
  AddSequenceCommand(raw);
}

int CommandSequenceEditorDialog::AskDelay(int ms) {
  bool ok = false;
  const QString text =
      mio::Ask(this, QStringLiteral("待つ"),
               QStringLiteral("待つ時間（ミリ秒、5000 まで）"),
               QString::number(ms), QStringLiteral("決定"));
  const int answer = text.trimmed().toInt(&ok);
  return ok ? std::clamp(answer, 0, 5000) : -1;
}

void CommandSequenceEditorDialog::RemoveSelectedCommand() {
  const int row = sequence_list_->currentRow();
  if (row < 0) {
    return;
  }

  delete sequence_list_->takeItem(row);

  if (sequence_list_->count() > 0) {
    sequence_list_->setCurrentRow(std::min(row, sequence_list_->count() - 1));
  }
}

void CommandSequenceEditorDialog::MoveSelectedCommandUp() {
  const int row = sequence_list_->currentRow();
  if (row <= 0) {
    return;
  }

  QListWidgetItem* item = sequence_list_->takeItem(row);
  sequence_list_->insertItem(row - 1, item);
  sequence_list_->setCurrentRow(row - 1);
}

void CommandSequenceEditorDialog::MoveSelectedCommandDown() {
  const int row = sequence_list_->currentRow();
  if (row < 0 || row + 1 >= sequence_list_->count()) {
    return;
  }

  QListWidgetItem* item = sequence_list_->takeItem(row);
  sequence_list_->insertItem(row + 1, item);
  sequence_list_->setCurrentRow(row + 1);
}

void CommandSequenceEditorDialog::ClearSequence() {
  sequence_list_->clear();
}

void CommandSequenceEditorDialog::UpdateAvailableFilter() {
  const QString filter = filter_edit_->text();

  for (int i = 0; i < available_list_->count(); ++i) {
    QListWidgetItem* item = available_list_->item(i);
    const QString raw = item->data(kRawCommandRole).toString();
    const QString display = item->text();

    const bool matched =
        filter.isEmpty() ||
        raw.contains(filter, Qt::CaseInsensitive) ||
        display.contains(filter, Qt::CaseInsensitive);

    item->setHidden(!matched);
  }
}

QString CommandSequenceEditorDialog::DisplayNameForRawCommand(
    const QString& raw_command) const {
  const auto it = raw_to_display_.find(raw_command);
  if (it != raw_to_display_.end()) {
    return it.value();
  }
  if (raw_command == QStringLiteral("Delay")) {
    return QStringLiteral("待つ");
  }
  if (raw_command.startsWith(QStringLiteral("Delay(")) &&
      raw_command.endsWith(QLatin1Char(')'))) {
    return QStringLiteral("%1 ミリ秒待つ")
        .arg(raw_command.mid(6, raw_command.size() - 7));
  }
  return raw_command;
}

void CommandSequenceEditorDialog::AddSequenceCommand(
    const QString& raw_command) {
  QListWidgetItem* item =
      new QListWidgetItem(DisplayNameForRawCommand(raw_command),
                          sequence_list_);
  item->setData(kRawCommandRole, raw_command);
}

}  // namespace gui
}  // namespace mozc
