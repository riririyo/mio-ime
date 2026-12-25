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

#include "gui/config_dialog/generic_table_editor.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <cstddef>
#include <istream>
#include <sstream>
#include <string>

#include "absl/container/btree_set.h"
#include "absl/log/check.h"
#include "base/file_stream.h"
#include "gui/config_dialog/mio_widgets.h"

namespace mozc {
namespace gui {
namespace {
constexpr size_t kMaxEntrySize = 10000;
}  // namespace

GenericTableEditorDialog::GenericTableEditorDialog(QWidget *parent,
                                                   size_t column_size,
                                                   const QString &title)
    : QDialog(parent), column_size_(column_size) {
  CHECK_GT(column_size_, 0);
  setWindowTitle(title);
  setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                 Qt::WindowCloseButtonHint);

  column_ = new QVBoxLayout(this);
  column_->setContentsMargins(16, 16, 16, 16);
  column_->setSpacing(12);
  bar_ = new QHBoxLayout;
  bar_->setSpacing(8);
  add_button_ = new QPushButton(QStringLiteral("行を追加"), this);
  remove_button_ = new QPushButton(QStringLiteral("消す"), this);
  auto *menu_button = new QPushButton(QStringLiteral("表の操作"), this);
  edit_menu_ = new QMenu(this);
  menu_button->setMenu(edit_menu_);
  bar_->addWidget(add_button_);
  bar_->addWidget(remove_button_);
  bar_->addWidget(menu_button);
  bar_->addStretch();
  column_->addLayout(bar_);

  table_widget_ = new QTableWidget(this);
  table_widget_->setAccessibleName(title);
  table_widget_->setColumnCount(column_size_);
  column_->addWidget(table_widget_, 1);
  button_box_ = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  column_->addWidget(button_box_);

  connect(add_button_, &QPushButton::clicked, this,
          [this]() { InsertRow(table_widget_->rowCount()); });
  connect(remove_button_, &QPushButton::clicked, this,
          &GenericTableEditorDialog::DeleteSelectedItems);
  connect(button_box_, &QDialogButtonBox::accepted, this, [this]() {
    // A cell that is still being written in is taken over by the table when
    // the focus leaves it.
    button_box_->setFocus(Qt::MouseFocusReason);
    if (Update()) accept();
  });
  connect(button_box_, &QDialogButtonBox::rejected, this, &QDialog::reject);
  table_widget_->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(table_widget_, &QTableWidget::customContextMenuRequested, this,
          &GenericTableEditorDialog::OnContextMenuRequested);
  connect(table_widget_, &QTableWidget::itemSelectionChanged, this,
          [this]() { UpdateMenuStatus(); });

  table_widget_->horizontalHeader()->setStretchLastSection(true);
  table_widget_->horizontalHeader()->setSortIndicatorShown(true);
  // Do not use QAbstractItemView::AllEditTriggers so that user can easily
  // select multiple items. See b/6488800.
  table_widget_->setEditTriggers(QAbstractItemView::EditKeyPressed |
                                 QAbstractItemView::AnyKeyPressed |
                                 QAbstractItemView::DoubleClicked |
                                 QAbstractItemView::SelectedClicked);
  table_widget_->setSortingEnabled(true);
  table_widget_->verticalHeader()->hide();
  table_widget_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  table_widget_->setFocus();
}

const std::string &GenericTableEditorDialog::table() const { return table_; }

std::string *GenericTableEditorDialog::mutable_table() { return &table_; }

bool GenericTableEditorDialog::LoadFromString(const std::string &str) {
  std::istringstream istr(str);
  return LoadFromStream(&istr);
}

void GenericTableEditorDialog::DeleteSelectedItems() {
  absl::btree_set<int> rows;
  const QList<QTableWidgetItem *> selected = table_widget_->selectedItems();
  for (const auto *item : selected) {
    rows.insert(item->row());
  }
  if (rows.empty()) {
    return;
  }

  // Keep the current cursor position after the deletion.
  {
    // remember the last column as user chooses the
    // last rows from top to bottom in general.
    const int cur_col = selected.back()->column();
    const int cur_row = selected.back()->row();
    QTableWidgetItem *cur_item = table_widget_->item(cur_row + 1, cur_col);
    if (cur_item == nullptr) {
      cur_item = table_widget_->item(cur_row - 1, cur_col);
    }

    // select item
    if (cur_item != nullptr) {
      table_widget_->setCurrentItem(cur_item);
    }
  }

  // remove from the bottom
  for (auto rit = rows.rbegin(); rit != rows.rend(); ++rit) {
    table_widget_->removeRow(*rit);
  }

  UpdateMenuStatus();
}

bool GenericTableEditorDialog::InsertRow(int row) {
  if (row < 0 || row > table_widget_->rowCount()) {
    return false;
  }
  if (static_cast<size_t>(table_widget_->rowCount()) >= max_entry_size()) {
    mio::Say(this, windowTitle(),
             QStringLiteral("行は %1 までです。").arg(max_entry_size()));
    return false;
  }

  // It is important to disable auto-sorting before we programmatically edit
  // multiple items. Otherwise, one single edit of cell such as
  //   table_widget_->setItem(row, col, data);
  // will cause auto-sorting and the target row will be moved to different
  // place.
  const bool sorting_enabled = table_widget_->isSortingEnabled();
  if (sorting_enabled) {
    table_widget_->setSortingEnabled(false);
  }

  table_widget_->insertRow(row);
  for (size_t i = 0; i < column_size_; ++i) {
    table_widget_->setItem(row, i, new QTableWidgetItem(QString()));
  }
  QTableWidgetItem *item = table_widget_->item(row, 0);
  if (item != nullptr) {
    table_widget_->setCurrentItem(item);
    table_widget_->scrollToItem(item, QAbstractItemView::PositionAtCenter);
    table_widget_->editItem(item);
  }

  // Restore auto-sorting setting if necessary.
  if (sorting_enabled) {
    // From the usability perspective, auto-sorting should be disabled until
    // a user explicitly enables it again by clicking the table header.
    // To achieve it, set -1 to the |logicalIndex| in setSortIndicator.
    table_widget_->horizontalHeader()->setSortIndicator(-1,
                                                        Qt::AscendingOrder);
    table_widget_->setSortingEnabled(true);
  }

  UpdateMenuStatus();
  return true;
}

void GenericTableEditorDialog::Import() {
  const QString filename = QFileDialog::getOpenFileName(
      this, QStringLiteral("ファイルから読み込む"), QDir::homePath());
  if (filename.isEmpty()) {
    return;
  }

  const qint64 kMaxSize = 100 * 1024;
  if (QFile(filename).size() >= kMaxSize) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ファイルが大きすぎます。100 KB までのファイルを"
                            "選んでください。"));
    return;
  }

  InputFileStream ifs(filename.toStdString());
  if (!LoadFromStream(&ifs)) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ファイルを読み込めませんでした。"));
  }
}

void GenericTableEditorDialog::Export() {
  if (!Update()) {
    return;
  }

  const QString filename = QFileDialog::getSaveFileName(
      this, QStringLiteral("ファイルに書き出す"),
      QDir::homePath() + QDir::separator() + GetDefaultFilename());
  if (filename.isEmpty()) {
    return;
  }

  OutputFileStream ofs(filename.toStdString());
  if (!ofs) {
    mio::Say(this, windowTitle(),
             QStringLiteral("ファイルに書き出せませんでした。"));
    return;
  }

  ofs << table();
}

void GenericTableEditorDialog::OnContextMenuRequested(const QPoint &pos) {
  QTableWidgetItem *item = table_widget_->itemAt(pos);
  if (item == nullptr) {
    return;
  }
  const int row = item->row();
  // Use the row that was right-clicked, not a previously selected row.
  // Preserve multi-selection when clicking one of its selected cells.
  table_widget_->setCurrentItem(item,
                                item->isSelected()
                                    ? QItemSelectionModel::NoUpdate
                                    : QItemSelectionModel::ClearAndSelect);

  QMenu menu(this);
  QAction *edit = nullptr;
  if (table_widget_->selectedItems().size() == 1) {
    edit = menu.addAction(QStringLiteral("書き換える"));
  }
  QAction *above = menu.addAction(QStringLiteral("上に行を入れる"));
  QAction *below = menu.addAction(QStringLiteral("下に行を入れる"));
  menu.addSeparator();
  QAction *remove = menu.addAction(QStringLiteral("行を消す"));

  const QAction *chosen = menu.exec(table_widget_->viewport()->mapToGlobal(pos));
  if (chosen == nullptr) {
    return;
  }
  if (chosen == edit) {
    table_widget_->editItem(item);
  } else if (chosen == above) {
    InsertRow(row);
  } else if (chosen == below) {
    InsertRow(row + 1);
  } else if (chosen == remove) {
    DeleteSelectedItems();
  }
}

size_t GenericTableEditorDialog::max_entry_size() const {
  return kMaxEntrySize;
}

bool GenericTableEditorDialog::LoadFromStream(std::istream *is) { return true; }

bool GenericTableEditorDialog::Update() { return true; }

void GenericTableEditorDialog::UpdateMenuStatus() {
  remove_button_->setEnabled(!table_widget_->selectedItems().isEmpty());
  button_box_->button(QDialogButtonBox::Ok)
      ->setEnabled(table_widget_->rowCount() > 0);
}
}  // namespace gui
}  // namespace mozc
