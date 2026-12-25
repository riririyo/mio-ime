// Copyright 2026 Mozkey contributors.
// SPDX-License-Identifier: BSD-3-Clause
#include "gui/dictionary_cost_inspector/dictionary_cost_dialog.h"

#include <QAbstractItemView>
#include <QByteArray>
#include <QCloseEvent>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QString>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QThread>
#include <QVBoxLayout>
#include <QWidget>
#include <Qt>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "absl/time/time.h"
#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"
#include "gui/dictionary_cost_inspector/cost_model.h"
#include "gui/dictionary_cost_inspector/query_client.h"
#include "protocol/commands.pb.h"

namespace mozc::gui::cost_inspector {

// The worker never touches widgets. QThread::finished is delivered to the
// dialog's event loop; result_ is only read after the thread has finished.
class LookupThread final : public QThread {
 public:
  LookupThread(std::string reading, uint32_t max_entries)
      : reading_(std::move(reading)), max_entries_(max_entries) {}

  bool ok() const { return status_ == QueryStatus::kOk; }
  QueryStatus status() const { return status_; }
  const commands::DictionaryCostLookupResult& result() const { return result_; }

 protected:
  void run() override {
    // No server lifecycle operations: no launch, restart or shutdown.
    const QueryOutcome outcome =
        QueryRunningMozkey(reading_, max_entries_, absl::Seconds(5));
    status_ = outcome.status;
    if (outcome.ok()) result_ = outcome.result;
  }

 private:
  const std::string reading_;
  const uint32_t max_entries_;
  commands::DictionaryCostLookupResult result_;
  QueryStatus status_ = QueryStatus::kInvalidTarget;
};

namespace {

// As many words of each dictionary as one answer can hold.
constexpr uint32_t kMaxEntries = 256;

enum { kWord, kCost, kDictionary, kColumnCount };

QString ErrorForStatus(QueryStatus status) {
  switch (status) {
    case QueryStatus::kOk:
      return QString();
    case QueryStatus::kInvalidInput:
      return QStringLiteral("よみを確認してください。");
    case QueryStatus::kServerUnavailable:
    case QueryStatus::kInvalidTarget:
      return QStringLiteral(
          "変換の本体が動いていません。文字を入力してから、もう一度検索して"
          "ください。");
    case QueryStatus::kPeerMismatch:
    case QueryStatus::kServerRejected:
      return QStringLiteral(
          "mio が更新の途中です。PC を再起動してから検索してください。");
    case QueryStatus::kTransportError:
    case QueryStatus::kMalformedResponse:
      return QStringLiteral(
          "検索できませんでした。少し待ってから、もう一度検索してください。");
    case QueryStatus::kUnsupportedPlatform:
      return QStringLiteral("この PC では検索できません。");
  }
  return QString();
}

QTableWidgetItem* Cell(const QString& text) {
  auto* item = new QTableWidgetItem(text);
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  return item;
}

QTableWidgetItem* NumericCell(qint64 value) {
  auto* item = new QTableWidgetItem;
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  item->setData(Qt::DisplayRole, value);
  return item;
}

}  // namespace

DictionaryCostDialog::DictionaryCostDialog(QWidget* parent)
    : QDialog(parent) {
  setWindowTitle(QStringLiteral("言葉の優先度"));
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(16, 16, 16, 16);
  layout->setSpacing(12);
  auto* controls = new QHBoxLayout;
  controls->setSpacing(8);
  auto* label = new QLabel(QStringLiteral("よみ"), this);
  reading_ = new QLineEdit(this);
  reading_->setPlaceholderText(QStringLiteral("はし"));
  label->setBuddy(reading_);
  search_ = new QPushButton(QStringLiteral("検索"), this);
  mio::SetKind(search_, mio::Kind::kPrimary);
  controls->addWidget(label);
  controls->addWidget(reading_, 1);
  controls->addWidget(search_);
  layout->addLayout(controls);

  table_ = new QTableWidget(0, kColumnCount, this);
  table_->setAccessibleName(windowTitle());
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("言葉"), QStringLiteral("優先度（小さいほど先）"),
       QStringLiteral("辞書")});
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSortingEnabled(true);
  table_->horizontalHeader()->setSectionResizeMode(kWord, QHeaderView::Stretch);
  table_->setColumnWidth(kCost, 180);
  table_->setColumnWidth(kDictionary, 140);
  table_->horizontalHeaderItem(kCost)->setToolTip(QStringLiteral(
      "候補の順番は、前後の言葉や学習でも変わります。"));
  layout->addWidget(table_, 1);
  status_ = new QLabel(table_);
  status_->setProperty("role", "sub");
  status_->move(20, 52);
  status_->hide();
  more_ = new QLabel(
      QStringLiteral("言葉が多いため、一部だけを表示しています。"), this);
  more_->setProperty("role", "sub");
  more_->hide();
  layout->addWidget(more_);

  connect(search_, &QPushButton::clicked, this, [this] { Search(); });
  connect(reading_, &QLineEdit::returnPressed, this, [this] { Search(); });
  mio::DressWindow(this);
  resize(640, 520);
  reading_->setFocus();
}

void DictionaryCostDialog::Tell(const QString& text) {
  status_->setText(text);
  status_->adjustSize();
  status_->setVisible(!text.isEmpty());
}

DictionaryCostDialog::~DictionaryCostDialog() {
  // Never destroy a running QThread. The bounded IPC timeout normally makes
  // this wait short, and closeEvent prevents ordinary dismissal while busy.
  if (active_) {
    active_->wait();
    delete active_;
  }
}

void DictionaryCostDialog::closeEvent(QCloseEvent* event) {
  if (active_ && active_->isRunning()) {
    Tell(QStringLiteral("検索しています…"));
    event->ignore();
    return;
  }
  QDialog::closeEvent(event);
}

void DictionaryCostDialog::SetBusy(bool value) {
  search_->setEnabled(!value);
  reading_->setEnabled(!value);
}

void DictionaryCostDialog::Search() {
  if (active_) return;
  const QString source = reading_->text();
  const QByteArray utf8 = source.toUtf8();
  const std::string bytes(utf8.constData(), static_cast<size_t>(utf8.size()));
  if (QString::fromUtf8(utf8) != source || !ValidReading(bytes, kMaxEntries)) {
    table_->setRowCount(0);
    Tell(QStringLiteral("よみを入力してください。"));
    return;
  }
  table_->setRowCount(0);  // Never display stale data after a new request.
  more_->hide();
  Tell(QStringLiteral("検索しています…"));
  SetBusy(true);
  const uint64_t gen = ++generation_;
  auto* thread = new LookupThread(bytes, kMaxEntries);
  active_ = thread;
  connect(thread, &QThread::finished, this,
          [this, thread, gen] { OnFinished(thread, gen); });
  connect(thread, &QThread::finished, thread, &QObject::deleteLater);
  thread->start();
}

void DictionaryCostDialog::OnFinished(LookupThread* thread, uint64_t generation) {
  if (!active_ || active_ != thread || generation != generation_) return;
  SetBusy(false);
  active_ = nullptr;
  if (!thread->ok()) {
    table_->setRowCount(0);
    Tell(ErrorForStatus(thread->status()));
    return;
  }
  FillTable(*thread);
}

void DictionaryCostDialog::FillTable(const LookupThread& thread) {
  const auto& result = thread.result();
  const auto rows = CopyRows(result);
  table_->setSortingEnabled(false);
  table_->setRowCount(static_cast<int>(rows.size()));
  for (size_t i = 0; i < rows.size(); ++i) {
    const auto& row = rows[i];
    const int r = static_cast<int>(i);
    auto* word = Cell(QString::fromStdString(row.value));
    word->setToolTip(QStringLiteral("左文脈ID %1、右文脈ID %2、属性 %3")
                         .arg(row.lid).arg(row.rid).arg(row.attributes));
    table_->setItem(r, kWord, word);
    table_->setItem(r, kCost, NumericCell(row.cost));
    table_->setItem(
        r, kDictionary,
        Cell(row.source == commands::DictionaryCostEntry::USER
                 ? QStringLiteral("登録した単語")
                 : QStringLiteral("mio の辞書")));
  }
  table_->setSortingEnabled(true);
  table_->sortItems(kCost);
  Tell(rows.empty() ? QStringLiteral("見つかりませんでした") : QString());
  more_->setVisible(result.system_truncated() || result.user_truncated());
}

}  // namespace mozc::gui::cost_inspector
