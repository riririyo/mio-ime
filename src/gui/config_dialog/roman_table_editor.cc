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

#include "gui/config_dialog/roman_table_editor.h"

#include <QEvent>
#include <QDir>
#include <QKeyEvent>
#include <QIODevice>
#include <QFile>
#include <QDialog>
#include <QFileInfo>
#include <QHash>
#include <QVector>
#include <QBrush>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QComboBox>
#include <QListWidget>
#include <QListWidgetItem>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QAbstractItemModel>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMenu>
#include <QTableWidgetItem>
#include <QtGui>
#include <istream>
#include <sstream>
#include <memory>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/strings/str_split.h"
#include "base/config_file_stream.h"
#include "config/roman_table_presets.h"
#include "gui/config_dialog/roman_table_rules.h"
#include "base/util.h"
#include "base/vlog.h"
#include "gui/base/table_util.h"
#include "gui/config_dialog/generic_table_editor.h"
#include "gui/config_dialog/mio_widgets.h"

namespace mozc {
namespace gui {
namespace {
constexpr char kRomanTableFile[] = "system://romanji-hiragana.tsv";
constexpr char kDisplayAmbiguousResult[] = "DisplayAmbiguousResult";

bool SplitDisplayAmbiguousResultAttribute(const std::string &attributes,
                                          std::string *remaining_attributes) {
  CHECK(remaining_attributes);
  remaining_attributes->clear();

  bool found = false;
  for (absl::string_view token : absl::StrSplit(attributes, ' ', absl::SkipEmpty())) {
    if (token == kDisplayAmbiguousResult) {
      found = true;
      continue;
    }
    if (!remaining_attributes->empty()) {
      remaining_attributes->push_back(' ');
    }
    remaining_attributes->append(token.data(), token.size());
  }

  return found;
}

std::string BuildAttributes(const std::string &remaining_attributes,
                            bool display_ambiguous_result) {
  std::string attributes = remaining_attributes;
  if (display_ambiguous_result) {
    if (!attributes.empty()) {
      attributes.push_back(' ');
    }
    attributes += kDisplayAmbiguousResult;
  }
  return attributes;
}

QTableWidgetItem *CreateDisplayAmbiguousResultItem(
    bool checked, const std::string &remaining_attributes) {
  auto *item = new QTableWidgetItem();
  item->setFlags((item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEnabled |
                  Qt::ItemIsSelectable) &
                  ~Qt::ItemIsEditable);
  item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
  item->setData(Qt::UserRole, QString::fromStdString(remaining_attributes));
  return item;
}

std::vector<roman_table_rules::Rule> CollectEditorRules(
    QTableWidget *widget) {
  std::vector<roman_table_rules::Rule> rules;
  rules.reserve(widget->rowCount());
  for (int i = 0; i < widget->rowCount(); ++i) {
    const QTableWidgetItem *attribute_item = widget->item(i, 3);
    const bool show_partial = attribute_item != nullptr &&
                              attribute_item->checkState() == Qt::Checked;
    const std::string other_attributes = attribute_item == nullptr
        ? std::string()
        : attribute_item->data(Qt::UserRole).toString().toStdString();
    rules.push_back({
        TableUtil::SafeGetItemText(widget, i, 0).toStdString(),
        TableUtil::SafeGetItemText(widget, i, 1).toStdString(),
        TableUtil::SafeGetItemText(widget, i, 2).toStdString(),
        BuildAttributes(other_attributes, show_partial),
    });
  }
  return rules;
}
}  // namespace

RomanTableEditorDialog::RomanTableEditorDialog(QWidget *parent)
    : GenericTableEditorDialog(parent, 4, QStringLiteral("ローマ字の表")),
      default_table_requested_(false),
      loading_table_(false) {
  QMenu *menu = mutable_edit_menu();
  connect(menu->addAction(QStringLiteral("ファイルから読み込む…")),
          &QAction::triggered, this, [this]() { ReplaceFromFile(); });
  connect(menu->addAction(QStringLiteral("ファイルに書き出す…")),
          &QAction::triggered, this, [this]() { Export(); });
  menu->addSeparator();
  connect(menu->addAction(QStringLiteral("保存した表の管理…")),
          &QAction::triggered, this, [this]() { ManagePersonalPresets(); });
  connect(menu->addAction(QStringLiteral("配列の作者とライセンス")),
          &QAction::triggered, this, [this]() { ShowPresetLicenses(this); });

  auto *table_widget = mutable_table_widget();
  table_widget->setHorizontalHeaderLabels(
      {QStringLiteral("入力"), QStringLiteral("出力"),
       QStringLiteral("次の入力"), QStringLiteral("途中でも表示")});
  table_widget->horizontalHeaderItem(2)->setToolTip(QStringLiteral(
      "出力したあとに残す文字です。例：「kk」は「っ」を出して「k」を残します。"));
  table_widget->horizontalHeaderItem(3)->setToolTip(QStringLiteral(
      "もっと長い入力の途中でも、この行の出力を先に表示します。"));

  // Romaji table is an ordered list of conversion rules.  Sorting changes the
  // serialized rule order and can change actual input behavior.
  table_widget->setSortingEnabled(false);
  auto *header = table_widget->horizontalHeader();
  header->setSortIndicatorShown(false);
  header->setSectionResizeMode(QHeaderView::Interactive);
  header->setSectionsMovable(false);
  table_widget->setColumnWidth(0, 190);
  table_widget->setColumnWidth(1, 190);
  table_widget->setColumnWidth(2, 160);
  table_widget->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
  connect(table_widget, &QTableWidget::itemChanged, this,
          &RomanTableEditorDialog::MarkRomanTableEdited);

  // Which table it is, above the table itself.
  auto *mode_row = new QHBoxLayout;
  mode_row->setSpacing(8);
  auto *mode_label = new QLabel(QStringLiteral("入力方式"), this);
  preset_selector_ = new QComboBox(this);
  preset_selector_->setMinimumWidth(240);
  mode_label->setBuddy(preset_selector_);
  overwrite_preset_button_ =
      new QPushButton(QStringLiteral("上書き保存"), this);
  save_preset_button_ =
      new QPushButton(QStringLiteral("名前を付けて保存…"), this);
  unsaved_ = new QLabel(QStringLiteral("変更はまだ保存されていません"), this);
  unsaved_->setProperty("role", "sub");
  mode_row->addWidget(mode_label);
  mode_row->addSpacing(4);
  mode_row->addWidget(preset_selector_);
  mode_row->addWidget(save_preset_button_);
  mode_row->addWidget(overwrite_preset_button_);
  mode_row->addWidget(unsaved_);
  mode_row->addStretch(1);
  column()->insertLayout(0, mode_row);
  connect(preset_selector_, &QComboBox::currentIndexChanged, this,
          &RomanTableEditorDialog::SelectPresetInEditor);

  // Search navigates the original rows. It never sorts, filters or mutates
  // rules, so inserting below a selected match has an unambiguous position.
  search_input_ = new QLineEdit(this);
  QLineEdit *search_input = search_input_;
  search_input->installEventFilter(this);
  search_input->setPlaceholderText(QStringLiteral("検索"));
  search_input->setAccessibleName(QStringLiteral("表を検索"));
  search_input->setClearButtonEnabled(true);
  search_input->setFixedWidth(170);
  auto *search_scope = new QComboBox(this);
  search_scope->setAccessibleName(QStringLiteral("検索する列"));
  search_scope->addItems({QStringLiteral("入力と出力"),
                          QStringLiteral("入力だけ"),
                          QStringLiteral("出力だけ")});
  auto *search_previous = new QPushButton(QStringLiteral("前へ"), this);
  auto *search_next = new QPushButton(QStringLiteral("次へ"), this);
  search_next_button_ = search_next;
  auto *search_status = new QLabel(this);
  search_status->setProperty("role", "sub");
  search_status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  search_status->setMinimumWidth(92);
  bar()->addWidget(search_status);
  bar()->addWidget(search_input);
  bar()->addWidget(search_scope);
  bar()->addWidget(search_previous);
  bar()->addWidget(search_next);

  // Search is a navigation aid, not a row styling or data-edit operation.
  // Outline only the current result, across all columns. Other matches keep
  // their ordinary alternating-row appearance.
  class SearchOutlineDelegate final : public QStyledItemDelegate {
   public:
    SearchOutlineDelegate(QTableWidget *table, QLineEdit *input,
                          QComboBox *scope)
        : QStyledItemDelegate(table), table_(table), input_(input),
          scope_(scope) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
      const QString needle = input_->text();
      if (needle.isEmpty() || index.row() != table_->currentRow()) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
      }
      const int scope = scope_->currentIndex();
      const bool input_match = scope != 2 &&
          TableUtil::SafeGetItemText(table_, index.row(), 0).contains(
              needle, Qt::CaseInsensitive);
      const bool output_match = scope != 1 &&
          TableUtil::SafeGetItemText(table_, index.row(), 1).contains(
              needle, Qt::CaseInsensitive);
      if (!input_match && !output_match) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
      }
      // The input cell remains selected for Edit/Remove semantics, but its
      // ordinary selection fill is not painted while the search outline is
      // visible. This retains the user's preferred uncluttered appearance.
      QStyleOptionViewItem plain(option);
      plain.state &= ~QStyle::State_Selected;
      QStyledItemDelegate::paint(painter, plain, index);

      QColor accent = option.palette.color(QPalette::Highlight);
      if (option.palette.color(QPalette::Base).lightness() < 128) {
        accent = accent.lighter(200);  // Visible on dark themes too.
      }
      painter->save();
      QPen pen(accent);
      pen.setWidth(2);
      pen.setCosmetic(true);
      painter->setPen(pen);
      const QRect r = option.rect;
      // Horizontal borders from every cell join into a whole-row frame.
      painter->drawLine(r.left(), r.top() + 1, r.right(), r.top() + 1);
      painter->drawLine(r.left(), r.bottom() - 1, r.right(), r.bottom() - 1);
      if (index.column() == 0) {
        painter->drawLine(r.left() + 1, r.top() + 1,
                          r.left() + 1, r.bottom() - 1);
      }
      if (index.column() == table_->columnCount() - 1) {
        painter->drawLine(r.right() - 1, r.top() + 1,
                          r.right() - 1, r.bottom() - 1);
      }
      painter->restore();
    }

   private:
    QTableWidget *table_;
    QLineEdit *input_;
    QComboBox *scope_;
  };
  table_widget->setItemDelegate(
      new SearchOutlineDelegate(table_widget, search_input, search_scope));

  // Only input and output columns are inspected. The user can see every
  // untouched row and its original neighbours at all times.
  const auto find_search_matches =
      [table_widget, search_input, search_scope]() -> QVector<int> {
    QVector<int> matched;
    const QString needle = search_input->text();
    if (needle.isEmpty()) return matched;
    const int scope = search_scope->currentIndex();
    for (int row = 0; row < table_widget->rowCount(); ++row) {
      const bool input_matches = scope != 2 &&
          TableUtil::SafeGetItemText(table_widget, row, 0).contains(
              needle, Qt::CaseInsensitive);
      const bool output_matches = scope != 1 &&
          TableUtil::SafeGetItemText(table_widget, row, 1).contains(
              needle, Qt::CaseInsensitive);
      if (input_matches || output_matches) matched.push_back(row);
    }
    return matched;
  };
  const auto select_search_row = [table_widget](int row) {
    // The input cell must be genuinely selected for Remove selected entries.
    // SearchOutlineDelegate hides only its selection fill, not its semantics.
    table_widget->setCurrentCell(row, 0,
                                 QItemSelectionModel::ClearAndSelect);
    if (QTableWidgetItem *item = table_widget->item(row, 0)) {
      table_widget->scrollToItem(item, QAbstractItemView::PositionAtCenter);
    }
  };
  const auto update_search_status =
      [this, search_input, search_status, search_previous, search_next,
       table_widget, find_search_matches]() {
    const QVector<int> matches = find_search_matches();
    const bool have_matches = !matches.isEmpty();
    search_previous->setEnabled(have_matches);
    search_next->setEnabled(have_matches);
    if (search_input->text().isEmpty()) {
      search_status->clear();
    } else if (!have_matches) {
      search_status->setText(QStringLiteral("見つかりません"));
    } else {
      const int index = matches.indexOf(table_widget->currentRow());
      search_status->setText(index < 0
          ? QStringLiteral("%1 件").arg(matches.size())
          : QStringLiteral("%1 / %2 件").arg(index + 1).arg(matches.size()));
    }
  };
  const auto select_first_search_match =
      [find_search_matches, select_search_row, update_search_status]() {
    const QVector<int> matches = find_search_matches();
    if (!matches.isEmpty()) select_search_row(matches.front());
    update_search_status();
  };
  const auto move_search_match =
      [table_widget, find_search_matches, select_search_row,
       update_search_status](int delta) {
    const QVector<int> matches = find_search_matches();
    if (matches.isEmpty()) {
      update_search_status();
      return;
    }
    const int selected_index = matches.indexOf(table_widget->currentRow());
    int target_index = delta > 0 ? 0 : matches.size() - 1;
    if (selected_index >= 0) {
      target_index = (selected_index + delta + matches.size()) % matches.size();
    }
    select_search_row(matches.at(target_index));
    update_search_status();
  };
  QObject::connect(search_input, &QLineEdit::textChanged, this,
                   [select_first_search_match, table_widget](const QString &) {
                     select_first_search_match();
                     table_widget->viewport()->update();
                   });
  QObject::connect(search_scope,
                   QOverload<int>::of(&QComboBox::currentIndexChanged),
                   this, [select_first_search_match, table_widget](int) {
                     select_first_search_match();
                     table_widget->viewport()->update();
                   });
  QObject::connect(search_previous, &QPushButton::clicked, this,
                   [move_search_match]() { move_search_match(-1); });
  QObject::connect(search_next, &QPushButton::clicked, this,
                   [move_search_match]() { move_search_match(1); });
  QObject::connect(table_widget, &QTableWidget::currentCellChanged, this,
                   [update_search_status, table_widget](int, int, int, int) {
                     update_search_status();
                     table_widget->viewport()->update();
                   });
  QObject::connect(table_widget, &QTableWidget::itemChanged, this,
                   [update_search_status](QTableWidgetItem *) {
                     update_search_status();
                   });
  // Inserting/removing a row returns to normal editing state. The existing
  // insertion code retains responsibility for selecting the new row.
  QObject::connect(table_widget->model(), &QAbstractItemModel::rowsInserted,
                   this, [search_input](const QModelIndex &, int, int) {
                     search_input->clear();
                   });
  QObject::connect(table_widget->model(), &QAbstractItemModel::rowsRemoved,
                   this, [search_input](const QModelIndex &, int, int) {
                     search_input->clear();
                   });
  update_search_status();

  QObject::connect(save_preset_button_, &QPushButton::clicked,
                   this, &RomanTableEditorDialog::SaveCurrentAsPreset);
  QObject::connect(overwrite_preset_button_, &QPushButton::clicked,
                   this, &RomanTableEditorDialog::OverwriteCurrentPersonalPreset);
  const auto on_structure_changed = [this]() {
    if (loading_table_) return;
    default_table_requested_ = false;
    if (preset_id_.rfind("user:", 0) != 0) {
      preset_id_.clear();
      preset_snapshot_.clear();
    }
    RefreshPresetState();
  };
  QObject::connect(table_widget->model(), &QAbstractItemModel::rowsRemoved,
                   this, on_structure_changed);
  QObject::connect(table_widget->model(), &QAbstractItemModel::rowsInserted,
                   this, on_structure_changed);
  RefreshPresetState();
  mio::DressWindow(this, QStringLiteral("この表を使う"));
  setMinimumSize(860, 460);
  resize(920, 640);
  UpdateMenuStatus();
}

std::string RomanTableEditorDialog::GetDefaultRomanTable() {
  std::unique_ptr<std::istream> ifs(
      ConfigFileStream::LegacyOpen(kRomanTableFile));
  CHECK(ifs.get() != nullptr);  // should never happen
  std::string line, result;
  while (std::getline(*ifs, line)) {
    if (line.empty()) {
      continue;
    }
    Util::ChopReturns(&line);
    std::vector<std::string> fields =
        absl::StrSplit(line, '\t', absl::AllowEmpty());
    if (fields.size() < 2) {
      MOZC_VLOG(3) << "field size < 2";
      continue;
    }
    result += fields[0];
    result += '\t';
    result += fields[1];
    if (fields.size() >= 3) {
      result += '\t';
      result += fields[2];
    }
    if (fields.size() >= 4) {
      result += '\t';
      result += fields[3];
    }
    result += '\n';
  }
  return result;
}

bool RomanTableEditorDialog::LoadFromStream(std::istream *is) {
  CHECK(is);
  // Validate all rows *before* modifying the QTableWidget. A malformed or
  // overlong import leaves the previously edited table completely intact.
  const roman_table_rules::ParseResult parsed =
      roman_table_rules::Parse(*is, max_entry_size());
  if (!parsed.ok()) {
    QString message;
    switch (parsed.error) {
      case roman_table_rules::ParseError::kInvalidRule:
        message = QStringLiteral("%1 行目を読み取れないため、読み込みませんでした。")
                      .arg(static_cast<qulonglong>(parsed.error_line));
        break;
      case roman_table_rules::ParseError::kTooManyRules:
        message = QStringLiteral("行は %1 までです。")
                      .arg(max_entry_size());
        break;
      case roman_table_rules::ParseError::kNoRules:
        message = QStringLiteral("ローマ字の表が入っていないファイルです。");
        break;
      case roman_table_rules::ParseError::kIoError:
        message = QStringLiteral("ファイルを読み込めませんでした。");
        break;
      case roman_table_rules::ParseError::kNone:
        break;
    }
    mio::Say(this, windowTitle(), message);
    return false;
  }

  const bool was_loading_table = loading_table_;
  loading_table_ = true;
  QTableWidget *widget = mutable_table_widget();
  widget->setRowCount(0);
  widget->verticalHeader()->hide();
  for (int row = 0; row < static_cast<int>(parsed.rules.size()); ++row) {
    const roman_table_rules::Rule &rule = parsed.rules[row];
    std::string remaining_attributes;
    const bool display_ambiguous_result =
        SplitDisplayAmbiguousResultAttribute(rule.attributes,
                                             &remaining_attributes);
    widget->insertRow(row);
    widget->setItem(row, 0,
        new QTableWidgetItem(QString::fromStdString(rule.input)));
    widget->setItem(row, 1,
        new QTableWidgetItem(QString::fromStdString(rule.output)));
    widget->setItem(row, 2,
        new QTableWidgetItem(QString::fromStdString(rule.pending)));
    widget->setItem(row, 3, CreateDisplayAmbiguousResultItem(
        display_ambiguous_result, remaining_attributes));
  }
  loading_table_ = was_loading_table;
  if (importing_table_) import_loaded_ = true;
  UpdateMenuStatus();
  return true;
}

bool RomanTableEditorDialog::LoadDefaultRomanTable() {
  std::unique_ptr<std::istream> ifs(
      ConfigFileStream::LegacyOpen(kRomanTableFile));
  CHECK(ifs);  // should never happen
  CHECK(LoadFromStream(ifs.get()));
  default_table_requested_ = true;
  preset_id_.clear();
  preset_snapshot_.clear();
  RefreshPresetState();
  return true;
}

bool RomanTableEditorDialog::Update() {
  QTableWidget *widget = mutable_table_widget();
  const std::vector<roman_table_rules::Rule> rules = CollectEditorRules(widget);
  if (rules.empty()) {
    mio::Say(this, windowTitle(), QStringLiteral("表に行がありません。"));
    return false;
  }
  // Never silently discard unfinished rows or overwrite the last good
  // serialized snapshot with an empty or partial table.
  for (int row = 0; row < static_cast<int>(rules.size()); ++row) {
    if (!roman_table_rules::IsValidRule(rules[row])) {
      widget->setCurrentCell(row, 0);
      if (QTableWidgetItem *item = widget->item(row, 0)) {
        widget->scrollToItem(item);
      }
      mio::Say(this, windowTitle(),
               QStringLiteral("%1 行目に「入力」と、「出力」か「次の入力」を"
                              "書いてください。")
                   .arg(row + 1));
      return false;
    }
  }
  bool contains_capital = false;
  for (const roman_table_rules::Rule &rule : rules) {
    std::string lower = rule.input;
    Util::LowerString(&lower);
    if (lower != rule.input) {
      contains_capital = true;
      break;
    }
  }
  *mutable_table() = roman_table_rules::Serialize(rules);
  if (contains_capital) {
    mio::Say(this, windowTitle(),
             QStringLiteral("「入力」に大文字があるため、Shift を押して英字に"
                            "切り替える機能は働かなくなります。"));
  }
  return true;
}

bool RomanTableEditorDialog::InsertRow(int row) {
  if (!GenericTableEditorDialog::InsertRow(row)) {
    return false;
  }
  // The fourth column is a checkable item with hidden rule attributes, not an
  // ordinary text cell.
  QTableWidget *table = mutable_table_widget();
  delete table->takeItem(row, 3);
  table->setItem(row, 3,
                 CreateDisplayAmbiguousResultItem(false, std::string()));
  default_table_requested_ = false;
  return true;
}

void RomanTableEditorDialog::ReplaceFromFile() {
  if (mutable_table_widget()->rowCount() > 0 &&
      !mio::Confirm(this, windowTitle(),
                    QStringLiteral("今の表と入れ替えますか？"), QString(),
                    QStringLiteral("入れ替える"))) {
    return;
  }
  importing_table_ = true;
  import_loaded_ = false;
  ImportCurrentRomanTable();
  importing_table_ = false;
  if (import_loaded_) {
    default_table_requested_ = false;
    preset_id_.clear();
    RefreshPresetState();
  }
}

void RomanTableEditorDialog::ImportCurrentRomanTable() {
  const QString filename = QFileDialog::getOpenFileName(
      this, QStringLiteral("ファイルから読み込む"), QDir::homePath());
  if (filename.isEmpty()) return;
  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ファイルを読み込めませんでした。"));
    return;
  }
  if (file.size() >= 100 * 1024) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ファイルが大きすぎます。100 KB までのファイルを"
                            "選んでください。"));
    return;
  }
  const QByteArray bytes = file.readAll();
  if (file.error() != QFile::NoError) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ファイルを読み込めませんでした。"));
    return;
  }
  if (bytes.contains('\0') || QString::fromUtf8(bytes).toUtf8() != bytes) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ファイルの文字コードを UTF-8 にしてください。"));
    return;
  }
  std::istringstream stream(std::string(bytes.constData(), bytes.size()));
  LoadFromStream(&stream);  // Detailed parse error is displayed once.
}

void RomanTableEditorDialog::MarkRomanTableEdited(QTableWidgetItem *item) {
  (void)item;
  if (loading_table_) {
    return;
  }
  default_table_requested_ = false;
  if (preset_id_.rfind("user:", 0) != 0) {
    preset_id_.clear();
    preset_snapshot_.clear();
  }
  RefreshPresetState();
}

bool RomanTableEditorDialog::eventFilter(QObject *obj, QEvent *event) {
  if (obj == search_input_ && event->type() == QEvent::KeyPress) {
    const auto *key = static_cast<QKeyEvent *>(event);
    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
      // Prevent the dialog's default OK button from accepting the window.
      // Enter is an explicit search-next action only while this field is
      // focused. A disabled Next button means a harmless no-op.
      if (search_next_button_ != nullptr && search_next_button_->isEnabled()) {
        search_next_button_->click();
      }
      return true;
    }
  }
  return GenericTableEditorDialog::eventFilter(obj, event);
}

// static
void RomanTableEditorDialog::ShowPresetLicenses(QWidget *parent) {
  struct Notice {
    const char *name;
    const char *resource;
    const char *url;
  };
  constexpr Notice kNotices[] = {
      {"Simplified-AZIK", ":/roman_table_presets/simplified_azik.LICENSE",
       "https://github.com/yuru7/Simplified-AZIK"},
      {"新月配列", ":/roman_table_presets/shingetsu.LICENSE",
       "https://github.com/nagamine-git/shingetsu-layout"},
      {"せおと配列 / せおと配列 Plus", ":/roman_table_presets/seoto.LICENSE",
       "https://github.com/koyasi777/seoto-romaji-table"},
      {"せおと配列 / せおと配列 Plus（Mozc から作られた部分）",
       ":/roman_table_presets/seoto.BSD-LICENSE",
       "https://koyasi777.com/seoto/"},
  };
  const QString title = QStringLiteral("配列の作者とライセンス");
  QString details;
  for (const auto &notice : kNotices) {
    QFile file(QString::fromLatin1(notice.resource));
    if (!file.open(QIODevice::ReadOnly)) {
      mio::Say(parent, title,
               QStringLiteral("ライセンスを読み込めませんでした。"));
      return;
    }
    if (!details.isEmpty()) details += QStringLiteral("\n\n");
    details += QString::fromUtf8(notice.name) + QLatin1Char('\n') +
               QString::fromLatin1(notice.url) + QStringLiteral("\n\n") +
               QString::fromUtf8(file.readAll());
  }

  QDialog dialog(parent);
  dialog.setWindowTitle(title);
  auto *layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(16, 16, 16, 16);
  layout->setSpacing(12);
  auto *text = new QPlainTextEdit(&dialog);
  text->setReadOnly(true);
  text->setAccessibleName(title);
  text->setPlainText(details);
  layout->addWidget(text);
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                   &QDialog::reject);
  layout->addWidget(buttons);
  mio::DressWindow(&dialog);
  dialog.resize(720, 520);
  dialog.exec();
}

namespace {
constexpr int kPersonalPresetLimit = 16;
constexpr int kPersonalPresetMaxBytes = 64 * 1024;
constexpr int kPersonalPresetTotalBytes = 256 * 1024;

bool ConfirmDuplicates(QWidget *parent) {
  return mio::Confirm(
      parent, parent->windowTitle(),
      QStringLiteral("同じ「入力」の行があります。このまま保存しますか？"),
      QString(), QStringLiteral("保存"));
}

bool CheckPersonalTable(const QByteArray &bytes, QString *message,
                        bool *duplicates) {
  *duplicates = false;
  if (bytes.isEmpty() || bytes.size() > kPersonalPresetMaxBytes ||
      bytes.contains('\0') || QString::fromUtf8(bytes).toUtf8() != bytes) {
    *message = QStringLiteral("表の中身を読み取れません。");
    return false;
  }
  std::istringstream stream(std::string(bytes.constData(), bytes.size()));
  const roman_table_rules::ParseResult parsed =
      roman_table_rules::Parse(stream, 4000);
  if (!parsed.ok()) {
    if (parsed.error == roman_table_rules::ParseError::kInvalidRule) {
      *message = QStringLiteral("%1 行目を読み取れません。")
                     .arg(static_cast<qulonglong>(parsed.error_line));
    } else if (parsed.error == roman_table_rules::ParseError::kTooManyRules) {
      *message = QStringLiteral("保存できる表は 4000 行までです。");
    } else if (parsed.error == roman_table_rules::ParseError::kNoRules) {
      *message = QStringLiteral("表に行がありません。");
    } else {
      *message = QStringLiteral("表の中身を読み取れません。");
    }
    return false;
  }
  *duplicates = roman_table_rules::HasConflictingInputKeys(parsed.rules);
  return true;
}
}  // namespace

void RomanTableEditorDialog::SelectPresetInEditor(int index) {
  if (preset_selector_ == nullptr || index < 0) return;
  const QString selected = preset_selector_->itemData(index).toString();
  const QString current = default_table_requested_
      ? QStringLiteral("default")
      : (preset_id_.empty() ? QStringLiteral("custom")
                            : QString::fromStdString(preset_id_));
  if (selected == current) return;

  if (selected == QStringLiteral("custom")) {
    // Detach from the built-in/personal snapshot, retaining all visible rules.
    if (!Update()) {
      RefreshPresetState();
      return;
    }
    default_table_requested_ = false;
    preset_id_.clear();
    preset_snapshot_.clear();
    RefreshPresetState();
    return;
  }

  // Only replacing the rules requires confirmation. Switching to Custom above
  // never drops a single rule.
  if (mutable_table_widget()->rowCount() > 0 &&
      !mio::Confirm(this, windowTitle(),
                    QStringLiteral("今の表と入れ替えますか？"),
                    IsUserPresetDirty()
                        ? QStringLiteral("保存していない変更は消えます。")
                        : QString(),
                    QStringLiteral("入れ替える"))) {
    RefreshPresetState();
    return;
  }
  if (selected == QStringLiteral("default")) {
    LoadDefaultRomanTable();
    RefreshPresetState();
    return;
  }

  const std::string id = selected.toStdString();
  const absl::string_view preset =
      config::ResolveRomanTablePreset(personal_presets_, id);
  if (preset.empty()) {
    mio::Say(this, windowTitle(), QStringLiteral("この入力方式は使えません。"));
    RefreshPresetState();
    return;
  }
  const std::string rules(preset.data(), preset.size());
  if (!LoadFromString(rules) || !Update()) {
    mio::Say(this, windowTitle(),
             QStringLiteral("表を読み込めませんでした。"));
    RefreshPresetState();
    return;
  }
  preset_id_ = id;
  preset_snapshot_ = table();
  default_table_requested_ = false;
  RefreshPresetState();
}

bool RomanTableEditorDialog::IsUserPresetDirty() {
  if (default_table_requested_ || preset_id_.rfind("user:", 0) != 0) {
    return false;
  }
  const std::vector<roman_table_rules::Rule> rules =
      CollectEditorRules(mutable_table_widget());
  // A newly inserted incomplete row must still mark the preset as modified;
  // it cannot be serialized or persisted until the user completes it.
  for (const auto &rule : rules) {
    if (!roman_table_rules::IsValidRule(rule)) return true;
  }
  return roman_table_rules::Serialize(rules) != preset_snapshot_;
}

void RomanTableEditorDialog::OverwriteCurrentPersonalPreset() {
  if (!IsUserPresetDirty()) return;
  const std::string id = preset_id_.substr(5);
  int index = -1;
  for (int i = 0; i < personal_presets_.user_roman_table_presets_size(); ++i) {
    if (personal_presets_.user_roman_table_presets(i).id() == id) {
      index = i;
      break;
    }
  }
  if (index < 0 || !Update()) {
    RefreshPresetState();
    return;
  }
  const QByteArray bytes(table().data(), static_cast<int>(table().size()));
  QString error;
  bool duplicates = false;
  if (!CheckPersonalTable(bytes, &error, &duplicates)) {
    mio::Say(this, windowTitle(), error);
    return;
  }
  if (duplicates && !ConfirmDuplicates(this)) return;
  int total_bytes = bytes.size();
  for (int i = 0; i < personal_presets_.user_roman_table_presets_size(); ++i) {
    if (i != index) {
      total_bytes += static_cast<int>(
          personal_presets_.user_roman_table_presets(i).table().size());
    }
  }
  if (total_bytes > kPersonalPresetTotalBytes) {
    mio::Say(this, windowTitle(),
             QStringLiteral("保存できる量を超えます。使わない表を消して"
                            "ください。"));
    return;
  }
  const QString name = QString::fromStdString(
      personal_presets_.user_roman_table_presets(index).name());
  if (!mio::Confirm(this, windowTitle(),
                    QStringLiteral("「%1」に上書きしますか？").arg(name),
                    QString(), QStringLiteral("上書き"))) {
    return;
  }
  personal_presets_.mutable_user_roman_table_presets(index)->set_table(
      bytes.constData(), bytes.size());
  preset_snapshot_ = table();
  default_table_requested_ = false;
  RefreshPresetState();
}

void RomanTableEditorDialog::RefreshPresetState() {
  if (preset_selector_ != nullptr) {
    QSignalBlocker blocker(preset_selector_);
    preset_selector_->clear();
    preset_selector_->addItem(QStringLiteral("標準のローマ字"),
                              QStringLiteral("default"));
    preset_selector_->addItem(QStringLiteral("Simplified-AZIK"),
                              QStringLiteral("simplified_azik"));
    preset_selector_->addItem(QString::fromUtf8("新月配列"),
                              QStringLiteral("shingetsu"));
    preset_selector_->addItem(QString::fromUtf8("せおと配列"),
                              QStringLiteral("seoto"));
    preset_selector_->addItem(QString::fromUtf8("せおと配列 Plus"),
                              QStringLiteral("seoto_plus"));
    preset_selector_->insertSeparator(preset_selector_->count());
    preset_selector_->addItem(QStringLiteral("カスタム"), QStringLiteral("custom"));
    if (personal_presets_.user_roman_table_presets_size() > 0) {
      preset_selector_->insertSeparator(preset_selector_->count());
    }
    for (const auto &entry : personal_presets_.user_roman_table_presets()) {
      const QString label = QString::fromStdString(entry.name());
      preset_selector_->addItem(label,
          QString::fromStdString("user:" + entry.id()));
    }
    const QString id = default_table_requested_
        ? QStringLiteral("default")
        : (preset_id_.empty() ? QStringLiteral("custom")
                              : QString::fromStdString(preset_id_));
    const int selected_index = preset_selector_->findData(id);
    preset_selector_->setCurrentIndex(selected_index >= 0 ? selected_index :
        preset_selector_->findData(QStringLiteral("custom")));
  }
  // What is not saved is lost when another table is chosen.
  const bool dirty = IsUserPresetDirty();
  unsaved_->setVisible(dirty);
  save_preset_button_->setEnabled(
      mutable_table_widget()->rowCount() > 0 &&
      personal_presets_.user_roman_table_presets_size() < kPersonalPresetLimit);
  overwrite_preset_button_->setVisible(dirty);
}

bool RomanTableEditorDialog::CreatePersonalPreset(
    const QString &name, const QByteArray &tsv) {
  QString error;
  bool duplicates = false;
  if (!CheckPersonalTable(tsv, &error, &duplicates)) {
    mio::Say(this, windowTitle(), error);
    return false;
  }
  if (duplicates && !ConfirmDuplicates(this)) return false;
  const QString clean = name.trimmed();
  if (clean.isEmpty() || clean.size() > 64) {
    mio::Say(this, windowTitle(), QStringLiteral("名前は 64 文字までです。"));
    return false;
  }
  if (personal_presets_.user_roman_table_presets_size() >= kPersonalPresetLimit) {
    mio::Say(this, windowTitle(),
             QStringLiteral("保存できる量を超えます。使わない表を消して"
                            "ください。"));
    return false;
  }
  int size = tsv.size();
  for (const auto &preset : personal_presets_.user_roman_table_presets()) {
    size += static_cast<int>(preset.table().size());
    if (QString::fromStdString(preset.name()).compare(
            clean, Qt::CaseInsensitive) == 0) {
      mio::Say(this, windowTitle(), QStringLiteral("同じ名前の表があります。"));
      return false;
    }
  }
  if (size > kPersonalPresetTotalBytes) {
    mio::Say(this, windowTitle(),
             QStringLiteral("保存できる量を超えます。使わない表を消して"
                            "ください。"));
    return false;
  }
  const std::string id =
      QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
  auto *entry = personal_presets_.add_user_roman_table_presets();
  entry->set_id(id);
  entry->set_name(clean.toStdString());
  entry->set_table(tsv.constData(), tsv.size());
  // The caller has already validated the table and the editor always stores
  // an exact text snapshot, never a truncated or inferred table.
  if (!LoadFromString(entry->table()) || !Update()) {
    personal_presets_.mutable_user_roman_table_presets()->RemoveLast();
    mio::Say(this, windowTitle(),
             QStringLiteral("表を読み込めませんでした。"));
    return false;
  }
  preset_id_ = "user:" + id;
  preset_snapshot_ = table();
  default_table_requested_ = false;
  RefreshPresetState();
  return true;
}

void RomanTableEditorDialog::SaveCurrentAsPreset() {
  if (!Update()) return;
  const QByteArray bytes(table().data(), table().size());
  const QString name =
      mio::Ask(this, QStringLiteral("名前を付けて保存"),
               QStringLiteral("表の名前"), QString(), QStringLiteral("保存"));
  if (name.isEmpty()) return;
  CreatePersonalPreset(name, bytes);
}

void RomanTableEditorDialog::ManagePersonalPresets() {
  // This is a second transaction nested inside the Roman table editor's
  // transaction. No personal-preset changes are committed on Cancel.
  config::Config staged = personal_presets_;
  QDialog manager(this);
  manager.setWindowTitle(QStringLiteral("保存した表"));
  manager.resize(560, 400);

  auto *root = new QVBoxLayout(&manager);
  root->setContentsMargins(16, 16, 16, 16);
  root->setSpacing(16);
  auto *content = new QHBoxLayout();
  auto *items = new QListWidget(&manager);
  items->setSelectionMode(QAbstractItemView::SingleSelection);
  items->setAccessibleName(manager.windowTitle());
  content->addWidget(items, 1);

  auto *actions = new QVBoxLayout();
  actions->setSpacing(8);
  auto *add = new QPushButton(QStringLiteral("ファイルから追加…"), &manager);
  auto *rename = new QPushButton(QStringLiteral("名前を変える…"), &manager);
  auto *export_file = new QPushButton(QStringLiteral("ファイルに書き出す…"), &manager);
  auto *remove = new QPushButton(QStringLiteral("消す"), &manager);
  for (QPushButton *button : {add, rename, export_file, remove}) {
    button->setAutoDefault(false);
    actions->addWidget(button);
  }
  actions->addStretch();
  content->addLayout(actions);
  root->addLayout(content, 1);

  auto *buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &manager);
  root->addWidget(buttons);
  QObject::connect(buttons, &QDialogButtonBox::accepted,
                   &manager, &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected,
                   &manager, &QDialog::reject);

  const auto selected_index = [&]() -> int {
    const QListWidgetItem *item = items->currentItem();
    if (!item) return -1;
    const std::string id = item->data(Qt::UserRole).toString().toStdString();
    for (int i = 0; i < staged.user_roman_table_presets_size(); ++i) {
      if (staged.user_roman_table_presets(i).id() == id) return i;
    }
    return -1;
  };
  const auto update_selection = [&]() {
    const int index = selected_index();
    const bool has_selection = index >= 0;
    rename->setEnabled(has_selection);
    export_file->setEnabled(has_selection);
    remove->setEnabled(has_selection);
    add->setEnabled(staged.user_roman_table_presets_size() < kPersonalPresetLimit);
  };
  const auto repopulate = [&](const QString &preferred_id) {
    QSignalBlocker blocker(items);
    items->clear();
    int target = -1;
    for (const auto &entry : staged.user_roman_table_presets()) {
      auto *item =
          new QListWidgetItem(QString::fromStdString(entry.name()), items);
      const QString id = QString::fromStdString(entry.id());
      item->setData(Qt::UserRole, id);
      if (id == preferred_id) target = items->count() - 1;
    }
    if (target < 0 && items->count() > 0) target = 0;
    if (target >= 0) items->setCurrentRow(target);
    update_selection();
  };
  QObject::connect(items, &QListWidget::itemSelectionChanged,
                   &manager, update_selection);
  repopulate(QString());

  QObject::connect(add, &QPushButton::clicked, &manager, [&]() {
    const QString filename = QFileDialog::getOpenFileName(
        &manager, QStringLiteral("ファイルから追加"), QDir::homePath(),
        QStringLiteral("テキスト (*.txt *.tsv);;すべてのファイル (*)"));
    if (filename.isEmpty()) return;
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly) ||
        file.size() > kPersonalPresetMaxBytes) {
      mio::Say(&manager, manager.windowTitle(),
               QStringLiteral("ファイルを読み込めませんでした。"));
      return;
    }
    const QByteArray bytes = file.readAll();
    QString error;
    bool duplicates = false;
    if (!CheckPersonalTable(bytes, &error, &duplicates)) {
      mio::Say(&manager, manager.windowTitle(), error);
      return;
    }
    if (duplicates && !ConfirmDuplicates(&manager)) return;
    const QString name =
        mio::Ask(&manager, QStringLiteral("ファイルから追加"),
                 QStringLiteral("表の名前"), QFileInfo(filename).baseName(),
                 QStringLiteral("追加"))
            .trimmed();
    if (name.isEmpty()) return;
    if (name.size() > 64) {
      mio::Say(&manager, manager.windowTitle(),
               QStringLiteral("名前は 64 文字までです。"));
      return;
    }
    int used = bytes.size();
    for (const auto &entry : staged.user_roman_table_presets()) {
      if (QString::fromStdString(entry.name()).compare(
              name, Qt::CaseInsensitive) == 0) {
        mio::Say(&manager, manager.windowTitle(),
                 QStringLiteral("同じ名前の表があります。"));
        return;
      }
      used += static_cast<int>(entry.table().size());
    }
    if (staged.user_roman_table_presets_size() >= kPersonalPresetLimit ||
        used > kPersonalPresetTotalBytes) {
      mio::Say(&manager, manager.windowTitle(),
               QStringLiteral("保存できる量を超えます。使わない表を消して"
                              "ください。"));
      return;
    }
    const std::string id =
        QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    auto *entry = staged.add_user_roman_table_presets();
    entry->set_id(id);
    entry->set_name(name.toStdString());
    entry->set_table(bytes.constData(), bytes.size());
    repopulate(QString::fromStdString(id));
  });

  QObject::connect(rename, &QPushButton::clicked, &manager, [&]() {
    const int index = selected_index();
    if (index < 0) return;
    const auto &entry = staged.user_roman_table_presets(index);
    const QString old_name = QString::fromStdString(entry.name());
    const QString id = QString::fromStdString(entry.id());
    const QString name =
        mio::Ask(&manager, QStringLiteral("名前を変える"),
                 QStringLiteral("表の名前"), old_name, QStringLiteral("変える"))
            .trimmed();
    if (name.isEmpty()) return;
    if (name.size() > 64) {
      mio::Say(&manager, manager.windowTitle(),
               QStringLiteral("名前は 64 文字までです。"));
      return;
    }
    for (int i = 0; i < staged.user_roman_table_presets_size(); ++i) {
      if (i == index) continue;
      if (QString::fromStdString(
              staged.user_roman_table_presets(i).name()).compare(
                  name, Qt::CaseInsensitive) == 0) {
        mio::Say(&manager, manager.windowTitle(),
                 QStringLiteral("同じ名前の表があります。"));
        return;
      }
    }
    staged.mutable_user_roman_table_presets(index)->set_name(name.toStdString());
    repopulate(id);
  });

  QObject::connect(export_file, &QPushButton::clicked, &manager, [&]() {
    const int index = selected_index();
    if (index < 0) return;
    const auto &entry = staged.user_roman_table_presets(index);
    const QString filename = QFileDialog::getSaveFileName(
        &manager, QStringLiteral("ファイルに書き出す"),
        QString::fromStdString(entry.name()) + QStringLiteral(".txt"),
        QStringLiteral("テキスト (*.txt *.tsv);;すべてのファイル (*)"));
    if (filename.isEmpty()) return;
    QSaveFile file(filename);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(entry.table().data(), entry.table().size()) !=
            static_cast<qint64>(entry.table().size()) || !file.commit()) {
      mio::Say(&manager, manager.windowTitle(),
               QStringLiteral("ファイルに書き出せませんでした。"));
    }
  });

  QObject::connect(remove, &QPushButton::clicked, &manager, [&]() {
    const int index = selected_index();
    if (index < 0) return;
    const auto &entry = staged.user_roman_table_presets(index);
    const QString name = QString::fromStdString(entry.name());
    if (!mio::Confirm(&manager, manager.windowTitle(),
                      QStringLiteral("「%1」を消しますか？").arg(name),
                      QString(), QStringLiteral("消す"))) {
      return;
    }
    staged.mutable_user_roman_table_presets()->DeleteSubrange(index, 1);
    repopulate(QString());
  });

  mio::DressWindow(&manager, QStringLiteral("変更を保存"));
  if (manager.exec() != QDialog::Accepted) return;
  // A deleted active preset falls back to Custom. Its visible rules remain.
  if (preset_id_.rfind("user:", 0) == 0) {
    bool found = false;
    for (const auto &entry : staged.user_roman_table_presets()) {
      if ("user:" + entry.id() == preset_id_) {
        found = true;
        break;
      }
    }
    if (!found) {
      preset_id_.clear();
      preset_snapshot_.clear();
      default_table_requested_ = false;
    }
  }
  personal_presets_.mutable_user_roman_table_presets()->CopyFrom(
      staged.user_roman_table_presets());
  RefreshPresetState();
}

// static
bool RomanTableEditorDialog::Show(QWidget *parent,
                                  const std::string &current_roman_table,
                                  const std::string &current_preset_id,
                                  config::Config *preset_library,
                                  std::string *new_roman_table,
                                  std::string *new_preset_id) {
  CHECK(preset_library);
  RomanTableEditorDialog window(parent);
  window.personal_presets_ = *preset_library;

  if (current_roman_table.empty()) {
    window.LoadDefaultRomanTable();
  } else {
    window.LoadFromString(current_roman_table);
    // The config loader already replaced the snapshot with the currently
    // bundled preset. Retain its ID if no table content is changed.
    if (!current_preset_id.empty() && window.Update()) {
      window.preset_id_ = current_preset_id;
      window.preset_snapshot_ = window.table();
    }
  }

  window.RefreshPresetState();
  const bool result = (QDialog::Accepted == window.exec());
  if (result) {
    preset_library->mutable_user_roman_table_presets()->CopyFrom(
        window.personal_presets_.user_roman_table_presets());
  }
  new_roman_table->clear();
  new_preset_id->clear();

  if (result && !window.default_table_requested_ &&
      (!window.preset_id_.empty() ||
       window.table() != window.GetDefaultRomanTable())) {
    *new_roman_table = window.table();
    // Import, deletion, resetting, checkbox edits and manual row changes
    // all become custom whenever their resulting table differs.
    if (!window.preset_id_.empty() &&
        window.table() == window.preset_snapshot_) {
      *new_preset_id = window.preset_id_;
    }
  }
  return result;
}
}  // namespace gui
}  // namespace mozc
