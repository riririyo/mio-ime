// Copyright 2026 Mozkey contributors.
#include "gui/base/external_dictionary_settings_dialog.h"

#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"

namespace mozc::gui {
namespace {
constexpr size_t kMaxSources = 32;

QString FromUtf8(const std::string& value) {
  return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::string ToUtf8(const QString& value) {
  return value.toUtf8().toStdString();
}
using SourceOptions = config::ExternalDictionarySourceOptions;

int SingleSelectedRow(const QTableWidget* table) {
  const auto rows = table->selectionModel()->selectedRows();
  return rows.size() == 1 ? rows.front().row() : -1;
}

void SelectOnlyRow(QTableWidget* table, int row) {
  table->setCurrentCell(row, 0, QItemSelectionModel::ClearAndSelect |
                                    QItemSelectionModel::Rows);
}

// Handle file URLs rather than the item model's default drag/drop format.
// Never negotiate MoveAction: registration must not move a source file.
class ExternalDictionaryDropTable final : public QTableWidget {
 public:
  ExternalDictionaryDropTable(
      QWidget* parent, std::function<void(const QStringList&)> add_files)
      : QTableWidget(parent), add_files_(std::move(add_files)) {
    setDragDropMode(QAbstractItemView::DropOnly);
    setDragEnabled(false);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    setDropIndicatorShown(false);
  }

 protected:
  void dragEnterEvent(QDragEnterEvent* event) override { AcceptFiles(event); }
  void dragMoveEvent(QDragMoveEvent* event) override { AcceptFiles(event); }

  void dropEvent(QDropEvent* event) override {
    if (!AcceptFiles(event)) return;
    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls()) {
      if (url.isLocalFile() && !url.toLocalFile().isEmpty()) {
        paths.append(url.toLocalFile());
      }
    }
    add_files_(paths);
  }

 private:
  static bool AcceptFiles(QDropEvent* event) {
    if (event->possibleActions().testFlag(Qt::CopyAction) &&
        event->mimeData()->hasUrls()) {
      const auto urls = event->mimeData()->urls();
      for (const QUrl& url : urls) {
        if (url.isLocalFile() && !url.toLocalFile().isEmpty()) {
          event->setDropAction(Qt::CopyAction);
          event->accept();
          return true;
        }
      }
    }
    event->ignore();
    return false;
  }

  std::function<void(const QStringList&)> add_files_;
};

// How to write such a file, and what comes of it.
void ShowHelp(QWidget* parent) {
  QDialog dialog(parent);
  dialog.setWindowTitle(QStringLiteral("辞書ファイルの書き方"));
  auto* root = new QVBoxLayout(&dialog);
  root->setContentsMargins(16, 16, 16, 16);
  root->setSpacing(12);
  auto* text = new QTextEdit(&dialog);
  text->setReadOnly(true);
  text->setTabChangesFocus(true);
  text->setAccessibleName(dialog.windowTitle());
  text->setHtml(QStringLiteral(
      "<p><b>書き方</b></p>"
      "<p>1行に「よみ」と「候補」をタブで区切って書き、文字コードを UTF-8 に"
      "して保存します。空の行と、# で始まる行は読み飛ばします。</p>"
      "<table cellpadding='4'>"
      "<tr><td>せいひんえー</td><td>ABC-1234</td></tr>"
      "<tr><td>せいひんえー</td><td>ABC-1234（在庫あり）</td></tr>"
      "<tr><td>めーる</td><td>いつもお世話になっております。</td></tr>"
      "<tr><td>ぎっと</td><td>git status</td></tr>"
      "</table>"
      "<p>同じ「よみ」を何行も書くと、候補が順に並びます。</p>"
      "<p><b>候補が出るとき</b></p>"
      "<p>「よみ」を入力して変換すると、いつもの候補に加わります。先頭の候補は"
      "変わりません。「先頭が同じよみでも出す」にすると、「せいひん」と入力した"
      "ときも「せいひんえー」の候補が出ます（3文字以上、10個まで）。</p>"
      "<p><b>ファイルを書き換えたとき</b></p>"
      "<p>自動で読み直します。ほかのプログラムが作るファイルも使えます。"
      "読めないときは、最後に読めた内容を使い続けます。</p>"
      "<p><b>使える大きさ</b></p>"
      "<p>ファイルは 32 個まで、1つ 16 MB・20 万行まで、同じ「よみ」の候補は"
      " 64 個までです。</p>"));
  root->addWidget(text);
  auto* close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
  QObject::connect(close, &QDialogButtonBox::rejected, &dialog,
                   &QDialog::reject);
  root->addWidget(close);
  mio::DressWindow(&dialog);
  dialog.resize(640, 680);
  dialog.exec();
}
}  // namespace

bool ExternalDictionarySettingsDialog::Edit(
    QWidget* parent, bool* enabled, std::vector<config::ExternalDictionarySourceOptions>* sources) {
  if (enabled == nullptr || sources == nullptr) return false;
  ExternalDictionarySettingsDialog dialog(parent, *enabled, *sources);
  if (dialog.exec() != QDialog::Accepted) return false;
  return dialog.CollectAndValidate(enabled, sources);
}

ExternalDictionarySettingsDialog::ExternalDictionarySettingsDialog(
    QWidget* parent, bool enabled, const std::vector<config::ExternalDictionarySourceOptions>& sources)
    : QDialog(parent), sources_(sources) {
  setWindowTitle(QStringLiteral("ほかの辞書ファイル"));
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(16, 16, 16, 16);
  root->setSpacing(12);

  const QString use = QStringLiteral("ほかの辞書ファイルを使う");
  auto* card = new mio::Card(this);
  enabled_checkbox_ = new mio::Switch(use, card);
  enabled_checkbox_->setChecked(enabled);
  card->Add(new mio::Row(use, QString(), enabled_checkbox_, card));
  root->addWidget(card);

  auto* bar = new QHBoxLayout();
  bar->setSpacing(8);
  auto* add = new QPushButton(QStringLiteral("ファイルを追加…"), this);
  edit_button_ = new QPushButton(QStringLiteral("変更…"), this);
  remove_button_ = new QPushButton(QStringLiteral("外す"), this);
  up_button_ = new QPushButton(QStringLiteral("上へ"), this);
  down_button_ = new QPushButton(QStringLiteral("下へ"), this);
  auto* help = new QPushButton(QStringLiteral("書き方"), this);
  for (auto* button :
       {add, edit_button_, remove_button_, up_button_, down_button_, help}) {
    button->setAutoDefault(false);
  }
  bar->addWidget(add);
  bar->addWidget(edit_button_);
  bar->addWidget(remove_button_);
  bar->addWidget(up_button_);
  bar->addWidget(down_button_);
  bar->addStretch(1);
  bar->addWidget(help);
  root->addLayout(bar);

  table_ = new ExternalDictionaryDropTable(
      this, [this](const QStringList& files) { AddFilePaths(files); });
  table_->setAccessibleName(windowTitle());
  table_->setColumnCount(3);
  // The last column is for files that cannot be read.
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("名前"), QStringLiteral("候補が出るとき"), QString()});
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  table_->setContextMenuPolicy(Qt::CustomContextMenu);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  auto* header = table_->horizontalHeader();
  header->setStretchLastSection(false);
  header->setSectionResizeMode(0, QHeaderView::Stretch);
  header->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  root->addWidget(table_, 1);

  empty_ = new QLabel(QStringLiteral("ここに TSV ファイルをドロップしても"
                                     "追加できます。"),
                      table_);
  empty_->setProperty("role", "sub");
  empty_->setAttribute(Qt::WA_TransparentForMouseEvents);
  empty_->move(20, 52);

  auto* footer = new QDialogButtonBox(QDialogButtonBox::Ok |
                                       QDialogButtonBox::Cancel, this);
  root->addWidget(footer);
  connect(help, &QPushButton::clicked, this, [this] { ShowHelp(this); });

  connect(add, &QPushButton::clicked, this, [this] { AddFiles(); });
  connect(edit_button_, &QPushButton::clicked, this, [this] { EditSelected(); });
  connect(table_, &QTableWidget::cellDoubleClicked, this,
          [this](int, int) { EditSelected(); });
  connect(remove_button_, &QPushButton::clicked, this, [this] { RemoveSelected(); });
  connect(table_, &QWidget::customContextMenuRequested, this,
          [this](const QPoint& pos) {
            const QModelIndex index = table_->indexAt(pos);
            if (!index.isValid()) return;
            // Preserve a multi-selection when opening its context menu.
            if (!table_->selectionModel()->isSelected(index)) {
              SelectOnlyRow(table_, index.row());
            }
            const auto count = table_->selectionModel()->selectedRows().size();
            if (count == 0) return;
            QMenu menu(this);
            const int row = SingleSelectedRow(table_);
            QAction* copy =
                row < 0 ? nullptr
                        : menu.addAction(
                              QStringLiteral("ファイルの場所をコピー"));
            QAction* remove = menu.addAction(
                count == 1 ? QStringLiteral("外す")
                           : QStringLiteral("%1 個を外す").arg(count));
            const QAction* chosen =
                menu.exec(table_->viewport()->mapToGlobal(pos));
            if (chosen == nullptr) return;
            if (chosen == remove) {
              RemoveSelected();
            } else if (chosen == copy) {
              QGuiApplication::clipboard()->setText(
                  FromUtf8(sources_[row].path()));
            }
          });
  connect(up_button_, &QPushButton::clicked, this, [this] { MoveSelected(-1); });
  connect(down_button_, &QPushButton::clicked, this, [this] { MoveSelected(1); });
  connect(table_, &QTableWidget::itemSelectionChanged,
          this, [this] { UpdateSelectionActions(); });
  connect(footer, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(footer, &QDialogButtonBox::accepted, this, [this] {
    if (enabled_checkbox_->isChecked() && sources_.empty()) {
      mio::Say(this, windowTitle(),
               QStringLiteral("使うファイルを追加してください。"));
      return;
    }
    accept();
  });
  mio::DressWindow(this, QStringLiteral("決定"));
  resize(760, 520);
  RefreshRows();
}

void ExternalDictionarySettingsDialog::RefreshRows() {
  const int previous = table_->currentRow();
  const QSignalBlocker blocker(table_);
  table_->setRowCount(static_cast<int>(sources_.size()));
  for (size_t i = 0; i < sources_.size(); ++i) {
    const auto& source = sources_[i];
    const QString path = FromUtf8(source.path());
    const QString name = source.display_name().empty()
                             ? QFileInfo(path).fileName()
                             : FromUtf8(source.display_name());
    auto* item = new QTableWidgetItem(name.isEmpty() ? path : name);
    item->setToolTip(path);
    table_->setItem(static_cast<int>(i), 0, item);
    table_->setItem(static_cast<int>(i), 1, new QTableWidgetItem(
        source.match_mode() == SourceOptions::EXACT_AND_PREFIX
            ? QStringLiteral("先頭が同じよみでも出す")
            : QStringLiteral("よみが同じときだけ")));
    const QFileInfo info(path);
    const QString state = info.isFile() && info.isReadable()
        ? QString() : QStringLiteral("ファイルを読めません");
    auto* note = new QTableWidgetItem(state);
    note->setForeground(mio::CurrentTheme().danger);
    table_->setItem(static_cast<int>(i), 2, note);
  }
  if (!sources_.empty()) {
    SelectOnlyRow(table_, std::max(0, std::min(
        previous, static_cast<int>(sources_.size()) - 1)));
  }
  empty_->setVisible(sources_.empty());
  UpdateSelectionActions();
}

void ExternalDictionarySettingsDialog::UpdateSelectionActions() {
  const auto rows = table_->selectionModel()->selectedRows();
  const int row = rows.size() == 1 ? rows.front().row() : -1;
  const bool selected = row >= 0 && row < static_cast<int>(sources_.size());
  edit_button_->setEnabled(selected);
  remove_button_->setEnabled(!rows.isEmpty());
  up_button_->setEnabled(selected && row > 0);
  down_button_->setEnabled(selected && row + 1 < static_cast<int>(sources_.size()));
}

void ExternalDictionarySettingsDialog::AddFiles() {
  const QStringList files = QFileDialog::getOpenFileNames(
      this, QStringLiteral("辞書ファイルを追加"), QString(),
      QStringLiteral("TSV ファイル (*.tsv);;すべてのファイル (*)"));
  AddFilePaths(files);
}

void ExternalDictionarySettingsDialog::AddFilePaths(const QStringList& files) {
  bool limit_reached = false;
  bool added = false;
  for (const QString& file : files) {
    if (file.isEmpty()) continue;
    const QFileInfo info(file);
    if (!info.isFile()) continue;
    const QString absolute_path = QDir::cleanPath(info.absoluteFilePath());
    const std::string path = ToUtf8(absolute_path);
    if (std::any_of(sources_.begin(), sources_.end(),
                    [&path, &info](const auto& source) {
                      if (source.path() == path) return true;
                      const QFileInfo existing(FromUtf8(source.path()));
                      return existing.isFile() && existing == info;
                    })) {
      continue;
    }
    if (sources_.size() >= kMaxSources) {
      limit_reached = true;
      break;
    }
    sources_.emplace_back().set_path(path);
    added = true;
  }
  if (added) RefreshRows();
  if (limit_reached) {
    mio::Say(this, windowTitle(),
             QStringLiteral("追加できるファイルは 32 個までです。"));
  }
}

void ExternalDictionarySettingsDialog::EditSelected() {
  const int row = SingleSelectedRow(table_);
  if (row < 0 || row >= static_cast<int>(sources_.size())) return;
  auto& source = sources_[row];
  QDialog dialog(this);
  dialog.setWindowTitle(QStringLiteral("辞書ファイルの変更"));
  auto* layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(20, 16, 20, 16);
  layout->setSpacing(6);
  auto* name_label = new QLabel(QStringLiteral("名前"), &dialog);
  auto* name = new QLineEdit(FromUtf8(source.display_name()), &dialog);
  name->setPlaceholderText(QFileInfo(FromUtf8(source.path())).fileName());
  name->setMinimumWidth(360);
  name_label->setBuddy(name);
  auto* mode_label = new QLabel(QStringLiteral("候補が出るとき"), &dialog);
  auto* mode = new QComboBox(&dialog);
  mode->addItems({QStringLiteral("よみが同じときだけ"),
                  QStringLiteral("先頭が同じよみでも出す（3文字以上）")});
  mode->setCurrentIndex(
      source.match_mode() == SourceOptions::EXACT_AND_PREFIX ? 1 : 0);
  mode_label->setBuddy(mode);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                       QDialogButtonBox::Cancel, &dialog);
  layout->addWidget(name_label);
  layout->addWidget(name);
  layout->addSpacing(8);
  layout->addWidget(mode_label);
  layout->addWidget(mode);
  layout->addSpacing(12);
  layout->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  mio::DressWindow(&dialog, QStringLiteral("決定"));
  if (dialog.exec() != QDialog::Accepted) return;
  source.set_display_name(ToUtf8(name->text().trimmed()));
  source.set_match_mode(mode->currentIndex() == 1
                            ? SourceOptions::EXACT_AND_PREFIX : SourceOptions::EXACT);
  RefreshRows();
}

void ExternalDictionarySettingsDialog::RemoveSelected() {
  std::vector<int> rows;
  const auto selected = table_->selectionModel()->selectedRows();
  for (const QModelIndex& index : selected) {
    const int row = index.row();
    if (row < 0 || row >= static_cast<int>(sources_.size())) return;
    rows.push_back(row);
  }
  if (rows.empty()) return;
  // Erase from the end so earlier row indices remain valid.
  std::sort(rows.begin(), rows.end(), std::greater<int>());
  for (const int row : rows) {
    sources_.erase(sources_.begin() + row);
  }
  RefreshRows();
}

void ExternalDictionarySettingsDialog::MoveSelected(int direction) {
  const int row = SingleSelectedRow(table_);
  const int target = row + direction;
  if (row < 0 || target < 0 || target >= static_cast<int>(sources_.size())) return;
  std::swap(sources_[row], sources_[target]);
  RefreshRows();
  SelectOnlyRow(table_, target);
}

bool ExternalDictionarySettingsDialog::CollectAndValidate(
    bool* enabled, std::vector<config::ExternalDictionarySourceOptions>* sources) {
  if (enabled == nullptr || sources == nullptr) return false;
  *enabled = enabled_checkbox_->isChecked();
  *sources = sources_;
  return true;
}
}  // namespace mozc::gui
