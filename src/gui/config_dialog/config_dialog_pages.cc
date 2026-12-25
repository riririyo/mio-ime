// Copyright 2026 mio contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.

// mio: the pages of the settings window. This file makes the controls and
// puts them in rows; config_dialog.cc reads and writes the settings. The page
// 見た目 is in config_dialog.cc, next to its previews.
//
// Pages follow what a person wants to change, not where the setting comes
// from. A row is a name and a control. Text below the name is only for what
// has to be known before the control is used; the rest is a tip. What few
// people change is in a part that opens.

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStackedWidget>
#include <QString>
#include <QStringList>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/const.h"
#include "base/file_util.h"
#include "base/process.h"
#include "base/run_level.h"
#include "base/sakiyomi_process_names.h"
#include "base/sakiyomi_urls.h"
#include "base/system_util.h"
#include "base/version.h"
#include "client/client.h"
#include "gui/config_dialog/character_form_editor.h"
#include "gui/config_dialog/config_dialog.h"
#include "gui/config_dialog/feature_picture.h"
#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"
#include "gui/config_dialog/monthly_recap_dialog.h"
#include "gui/config_dialog/paste_learn_dialog.h"
#include "gui/config_dialog/typing_history_dialog.h"

#ifdef _WIN32
// clang-format off
#include <windows.h>
#include <QApplication>
#include <QIcon>
#include <QStyle>
// clang-format on
#endif  // _WIN32

namespace mozc {
namespace gui {
namespace {

QPushButton* MakeButton(const QString& text, QWidget* parent,
                        const QString& spoken = QString()) {
  auto* button = new QPushButton(text, parent);
  mio::SetKind(button, mio::Kind::kPlain);
  if (!spoken.isEmpty()) button->setAccessibleName(spoken);
  return button;
}

mio::Row* AddButton(mio::Card* card, const QString& name, QPushButton* button) {
  return card->Add(new mio::Row(name, QString(), button, card));
}

mio::Row* AddSwitch(mio::Card* card, const QString& name, QCheckBox** box,
                    const QString& note = QString()) {
  auto* control = new mio::Switch(name, card);
  *box = control;
  return card->Add(new mio::Row(name, note, control, card));
}

mio::Row* AddSelect(mio::Card* card, const QString& name, QComboBox** box,
                    std::initializer_list<const char*> items) {
  auto* control = new mio::Select(card);
  for (const char* item : items) control->addItem(QString::fromUtf8(item));
  control->setAccessibleName(name);
  *box = control;
  return card->Add(new mio::Row(name, QString(), control, card));
}

mio::Row* AddNumber(mio::Card* card, const QString& name, QSpinBox** box,
                    int least, int most, int step, const char* unit,
                    const char* at_least = "") {
  auto* control = new QSpinBox(card);
  control->setRange(least, most);
  control->setSingleStep(step);
  control->setSuffix(QString::fromUtf8(unit));
  control->setSpecialValueText(QString::fromUtf8(at_least));
  control->setAccessibleName(name);
  *box = control;
  return card->Add(
      new mio::Row(name, QString(), mio::MakeStepper(control, card), card));
}

mio::Row* AddText(mio::Card* card, const QString& name, QLineEdit** box,
                  const QString& example) {
  auto* control = new QLineEdit(card);
  control->setPlaceholderText(example);
  control->setAccessibleName(name);
  *box = control;
  return card->Add(new mio::Row(name, QString(), nullptr, card))
      ->AddBelow(control);
}

// Check boxes side by side, for the marks and the kinds of candidates.
struct Choice {
  const char* name;
  QCheckBox** box;
};
QWidget* MakeChoices(QWidget* parent, std::initializer_list<Choice> choices,
                     int spacing) {
  auto* holder = new QWidget(parent);
  auto* flow = new mio::FlowLayout(holder, spacing);
  for (const Choice& choice : choices) {
    *choice.box = new QCheckBox(QString::fromUtf8(choice.name), holder);
    flow->addWidget(*choice.box);
  }
  QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
  policy.setHeightForWidth(true);
  holder->setSizePolicy(policy);
  return holder;
}

// A table to write in, in a card. Every row shows at once: a table that
// scrolls inside a page that scrolls stops the wheel.
QTableWidget* MakeForm(QWidget* parent, const QStringList& columns) {
  auto* table = new QTableWidget(parent);
  table->setColumnCount(static_cast<int>(columns.size()));
  table->setHorizontalHeaderLabels(columns);
  table->horizontalHeader()->setHighlightSections(false);
  table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft |
                                                 Qt::AlignVCenter);
  table->verticalHeader()->setVisible(false);
  table->verticalHeader()->setDefaultSectionSize(36);
  table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  // One click on a cell is enough to write in it. Tab goes on to the next
  // control; Enter goes down to the next row (ConfigDialog::eventFilter).
  table->setProperty("form", true);
  table->setShowGrid(false);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setTabKeyNavigation(false);
  return table;
}

}  // namespace

// ---- The window ----

QVBoxLayout* ConfigDialog::StartPage(const QString& name) {
  auto* area = new QScrollArea(pages_);
  area->setFrameShape(QFrame::NoFrame);
  area->setWidgetResizable(true);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto* page = new QWidget(area);
  page->setObjectName(QStringLiteral("page"));
  auto* rows = new QVBoxLayout(page);
  rows->setContentsMargins(0, 0, 12, 24);
  rows->setSpacing(6);
  area->setWidget(page);
  mio::SteadyScrollBar(area);
  pages_->addWidget(area);
  nav_->Add(name);
  page_names_.push_back(name);
  return rows;
}

mio::Card* ConfigDialog::AddCard(QVBoxLayout* rows, const QString& heading) {
  QWidget* page = rows->parentWidget();
  if (!heading.isEmpty()) rows->addWidget(mio::MakeHeading(heading, page));
  auto* card = new mio::Card(page);
  rows->addWidget(card);
  return card;
}

void ConfigDialog::EnableWhen(QWidget* widget, std::function<bool()> when) {
  enabled_when_.push_back({widget, std::move(when)});
}

void ConfigDialog::ShowWhen(QWidget* widget, std::function<bool()> when) {
  shown_when_.push_back({widget, std::move(when)});
}

void ConfigDialog::BuildWindow() {
  auto* shell = new QWidget(this);
  shell->setObjectName(QStringLiteral("page"));
  shell->setAttribute(Qt::WA_StyledBackground, true);
  auto* whole = new QVBoxLayout(this);
  whole->setContentsMargins(0, 0, 0, 0);
  whole->addWidget(shell);
  auto* column = new QVBoxLayout(shell);
  column->setContentsMargins(0, 0, 0, 0);
  column->setSpacing(0);
  auto* body = new QHBoxLayout();
  body->setSpacing(0);
  column->addLayout(body, 1);

  // It scrolls only where the window is lower than the list.
  auto* list = new QScrollArea(shell);
  list->setFixedWidth(184);
  list->setFrameShape(QFrame::NoFrame);
  list->setFocusPolicy(Qt::NoFocus);
  list->setWidgetResizable(true);
  list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  nav_ = new mio::Nav(list);
  nav_->setObjectName(QStringLiteral("nav"));
  nav_->setContentsMargins(12, 16, 0, 8);
  list->setWidget(nav_);
  body->addWidget(list);

  auto* content = new QVBoxLayout();
  content->setContentsMargins(20, 18, 0, 0);
  content->setSpacing(0);
  body->addLayout(content, 1);
  page_title_ = new QLabel(shell);
  page_title_->setProperty("role", "title");
  content->addWidget(page_title_);
  content->addSpacing(14);
  pages_ = new QStackedWidget(shell);
  content->addWidget(pages_, 1);

  auto* line = new QFrame(shell);
  line->setObjectName(QStringLiteral("hair"));
  line->setFixedHeight(1);
  column->addWidget(line);
  auto* footer = new QHBoxLayout();
  footer->setContentsMargins(24, 12, 24, 12);
  footer->setSpacing(8);
  column->addLayout(footer);
  reset_button_ = new QPushButton(QStringLiteral("すべて初期値に戻す…"), shell);
  mio::SetKind(reset_button_, mio::Kind::kQuiet);
  save_button_ = new QPushButton(QStringLiteral("保存して閉じる"), shell);
  mio::SetKind(save_button_, mio::Kind::kPrimary);
  cancel_button_ = MakeButton(QStringLiteral("キャンセル"), shell);
  apply_button_ = MakeButton(QStringLiteral("適用"), shell);
  footer->addWidget(reset_button_);
  footer->addStretch(1);
  for (QPushButton* button : {save_button_, cancel_button_, apply_button_}) {
    button->setMinimumWidth(96);
    footer->addWidget(button);
  }

  BuildInputPage();
  BuildMyInfoPage();
  BuildCopyShelfPage();
  BuildRecapPage();
  BuildTypingHistoryPage();
  nav_->AddGap();
  BuildKeysPage();
  BuildConversionPage();
  BuildDictionaryPage();
  BuildLearningPage();
  BuildAppearancePage();
  about_page_ = static_cast<int>(page_names_.size());
  BuildAboutPage();
  for (int i = 0; i < pages_->count(); ++i) {
    QWidget* page = static_cast<QScrollArea*>(pages_->widget(i))->widget();
    static_cast<QVBoxLayout*>(page->layout())->addStretch(1);
    // The check boxes that are not switches.
    mio::UseControlStyle(page);
  }

  nav_->on_select = [this](int page) { ShowPage(page); };
  // Watched at the window: a widget below it hears of a new palette late or
  // not at all once it has a style sheet of its own.
  mio::FollowTheme(this,
                   [shell]() { shell->setStyleSheet(mio::WindowStyle()); });
  nav_->Select(0);
}

void ConfigDialog::ShowPage(int page) {
  page_title_->setText(page_names_[page]);
  pages_->setCurrentIndex(page);
  static_cast<QScrollArea*>(pages_->widget(page))
      ->verticalScrollBar()
      ->setValue(0);
}

// ---- 入力の補助 ----

void ConfigDialog::BuildInputPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("入力の補助"));
  auto* picture = new FeaturePicture(
      FeaturePicture::Kind::kTyping,
      [this]() {
        FeaturePicture::State state;
        state.on = rwy_master_->isChecked();
        state.gray = rwy_inline_->isChecked();
        state.typo = rwy_typo_->isChecked();
        state.key = rwy_inline_accept_->currentText().section(
            QStringLiteral("（"), 0, 0);
        return state;
      },
      rows->parentWidget());
  rows->addWidget(picture);
  rows->addSpacing(6);
  previews_.push_back(picture);
  // The switch for all input helpers. It is the setting
  // run_with_you_continuation: the server gates every helper with it; each
  // helper keeps its own setting, so switching this on again brings back what
  // was on. The rows it stops are grayed out.
  mio::Card* card = AddCard(rows);
  AddSwitch(card, QStringLiteral("入力の補助を使う"), &rwy_master_)
      ->Tip(QStringLiteral(
          "オフにすると、このページの機能と「自分の情報」が止まり、通常の"
          "変換だけになります。設定は残ります。"));
  const auto on = [this]() { return rwy_master_->isChecked(); };

  // Next words after a commit, and the gray text inside the input field.
  card = AddCard(rows, QStringLiteral("続きの言葉"));
  EnableWhen(AddSwitch(card, QStringLiteral("続きをグレーの文字で出す"),
                       &rwy_inline_)
                 ->Tip(QStringLiteral(
                     "スペースで変換したあとに出ます。下で選んだキーを押すと"
                     "入ります。使わないときは、そのまま次を入力すると"
                     "消えます。")),
             on);
  EnableWhen(AddSelect(card, QStringLiteral("グレーの文字を入れるキー"),
                       &rwy_inline_accept_, {"Enter", "Tab", "→（右矢印）"})
                 ->Indent(),
             [this]() {
               return rwy_master_->isChecked() && rwy_inline_->isChecked();
             });
  // Teach it from text the user wrote before (paste_learn_dialog.h).
  auto* paste_learn = MakeButton(QStringLiteral("文章を貼る…"), card);
  connect(paste_learn, &QPushButton::clicked, this,
          [this]() { PasteLearnDialog::Run(this); });
  AddButton(card, QStringLiteral("前に書いた文章から言い回しを覚える"),
            paste_learn);

  card = AddCard(rows, QStringLiteral("変換"));
  EnableWhen(AddSwitch(card, QStringLiteral("打ち間違いに「もしかして」を出す"),
                       &rwy_typo_)
                 ->Example(QStringLiteral("saiyop → 採用")),
             on);
  EnableWhen(AddSwitch(card, QStringLiteral("よくある打ち間違いを自動で直す"),
                       &rwy_typo_fix_)
                 ->Example(QStringLiteral(
                     "ありがとうごさいます → ありがとうございます"))
                 ->Tip(QStringLiteral(
                     "直後の Backspace で元に戻せます。")),
             on);
  EnableWhen(AddSwitch(card,
                       QStringLiteral("同じ読みの言葉を、話題に合わせて選ぶ"),
                       &rwy_zenz_topic_)
                 ->Tip(QStringLiteral(
                     "ここ30分に入力した言葉を手がかりにします。")),
             on);
  EnableWhen(
      AddSwitch(card, QStringLiteral("アプリごとに変換を覚える"),
                &rwy_app_learning_)
          ->Example(QStringLiteral("Slack では伊藤、Discord では伊東")),
      on);
  EnableWhen(AddSwitch(card, QStringLiteral("英単語も候補に出す"),
                       &rwy_english_),
             on);
  EnableWhen(
      AddSwitch(card, QStringLiteral("選んだ文の書き換え案を出す"),
                &rwy_rewrite_menu_)
          ->Tip(QStringLiteral("文を選んで変換キーを押すと、ていねい・くだけた・"
                               "短く などの案が出ます。")),
      on);
  EnableWhen(
      AddSwitch(card, QStringLiteral("ひらがなで書く言葉は、ひらがなを先に出す"),
                &rwy_kana_helpers_)
          ->Example(QStringLiteral("こと、とき、〜てください")),
      on);
  EnableWhen(AddSwitch(card, QStringLiteral("変換を覚えたときに知らせる"),
                       &rwy_learn_notice_),
             on);

  card = AddCard(rows, QStringLiteral("数字"));
  EnableWhen(AddSwitch(card, QStringLiteral("数字の書き方をそろえる"),
                       &rwy_number_format_),
             on);
  const auto numbers = [this]() {
    return rwy_master_->isChecked() && rwy_number_format_->isChecked();
  };
  EnableWhen(AddSwitch(card, QStringLiteral("1桁は全角、2桁以上は半角にする"),
                       &rwy_number_fullwidth_)
                 ->Indent(),
             numbers);
  EnableWhen(
      AddSwitch(card, QStringLiteral("カンマ付きも候補に出す"),
                &rwy_number_comma_)
          ->Example(QStringLiteral("25,000"))
          ->Tip(QStringLiteral("年・電話番号・郵便番号・型番には"
                               "出しません。"))
          ->Indent(),
      numbers);
  // Habits learned per application (number_style_learned.tsv): the switches
  // above are the base; the learned style wins in that application.
  QStringList learned;
  const auto contents = FileUtil::GetContents(FileUtil::JoinPath(
      SystemUtil::GetUserProfileDirectory(), "number_style_learned.tsv"));
  if (contents.ok()) {
    size_t pos = 0;
    const std::string& text = *contents;
    while (pos < text.size()) {
      size_t eol = text.find('\n', pos);
      if (eol == std::string::npos) eol = text.size();
      const std::string line = text.substr(pos, eol - pos);
      pos = eol + 1;
      if (line.empty() || line[0] == '#') continue;
      const size_t t1 = line.find('\t');
      const size_t t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
      if (t2 == std::string::npos) continue;
      // The comma (the first number) is no longer learned (it is never put
      // first), so an old comma entry is not shown.
      const int full = std::atoi(line.substr(t2 + 1).c_str());
      if (full < 3 && full > -3) continue;
      learned << QStringLiteral("%1は%2").arg(
          mio::AppName(line.substr(0, t1)),
          full > 0 ? QStringLiteral("全角") : QStringLiteral("半角"));
    }
  }
  // Only when there is something to tell.
  if (!learned.isEmpty()) {
    EnableWhen(
        card->Add(new mio::Row(QStringLiteral("アプリごとに覚えた1桁の書き方"),
                               learned.join(QStringLiteral("、")), nullptr,
                               card))
            ->Indent(),
        numbers);
  }

  card = AddCard(rows, QStringLiteral("コピーした文"));
  EnableWhen(AddNumber(card,
                       QStringLiteral("「こぴー」と入力したとき、候補に出す数"),
                       &rwy_copy_size_, 0, 100, 1, " 件", "出さない"),
             on);
}

// ---- 自分の情報 ----

void ConfigDialog::BuildMyInfoPage() {
  my_info_page_ = static_cast<int>(page_names_.size());
  QVBoxLayout* rows = StartPage(QStringLiteral("自分の情報"));
  mio::Card* card = AddCard(rows);
  EnableWhen(AddSwitch(card,
                       QStringLiteral("読みを入力したときに、内容を候補に出す"),
                       &rwy_my_info_),
             [this]() { return rwy_master_->isChecked(); });
  rows->addSpacing(6);
  my_info_table_ = MakeForm(
      rows->parentWidget(), {QStringLiteral("項目"),
                             QStringLiteral("読み（「,」で区切る）"),
                             QStringLiteral("内容")});
  // What is written most comes right after its name.
  QHeaderView* columns = my_info_table_->horizontalHeader();
  columns->moveSection(2, 1);
  columns->setMaximumSectionSize(300);
  columns->setSectionResizeMode(QHeaderView::ResizeToContents);
  columns->setSectionResizeMode(2, QHeaderView::Stretch);
  my_info_table_->setAccessibleName(QStringLiteral("自分の情報"));
  my_info_table_->installEventFilter(this);
  connect(my_info_table_, &QTableWidget::cellClicked, this,
          [this](int row, int column) {
            my_info_table_->editItem(my_info_table_->item(row, column));
          });
  auto* frame = new QFrame(rows->parentWidget());
  frame->setObjectName(QStringLiteral("card"));
  auto* frame_layout = new QVBoxLayout(frame);
  frame_layout->setContentsMargins(1, 4, 1, 4);
  frame_layout->addWidget(my_info_table_);
  rows->addWidget(frame);
  LoadRunWithYouFiles();
}

// ---- コピー棚 ----

// A handle at a screen edge and a shelf of what was just copied. The shelf
// process (mozc_broker.exe --mode=copy_shelf) is told when this changes. Not
// stopped by the switch of 入力の補助.
void ConfigDialog::BuildCopyShelfPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("コピー棚"));
  auto* picture = new FeaturePicture(
      FeaturePicture::Kind::kShelf,
      [this]() {
        FeaturePicture::State state;
        state.on = rwy_copy_shelf_->isChecked();
        return state;
      },
      rows->parentWidget());
  rows->addWidget(picture);
  rows->addSpacing(6);
  previews_.push_back(picture);
  mio::Card* card = AddCard(rows);
  AddSwitch(card, QStringLiteral("コピー棚を使う"), &rwy_copy_shelf_,
            QStringLiteral("コピーした文字・ファイル・画像が、画面の端に"
                           "並びます。画鋲で留めたもの以外は保存しません。"));
  const auto on = [this]() { return rwy_copy_shelf_->isChecked(); };

  card = AddCard(rows, QStringLiteral("棚の開き方"));
  // Also on the shelf's right-click menu (AdoptOutsideChanges).
  EnableWhen(AddSwitch(card, QStringLiteral("コピーしても棚を開かない"),
                       &rwy_copy_shelf_stay_closed_)
                 ->Tip(QStringLiteral(
                     "画面の端の取っ手をクリックすると開きます。")),
             on);
  EnableWhen(AddSwitch(card,
                       QStringLiteral("マウスが触れただけでは棚を開かない"),
                       &rwy_copy_shelf_click_only_)
                 ->Tip(QStringLiteral(
                     "画面の端の取っ手をクリックすると開きます。")),
             on);
  EnableWhen(AddSelect(card, QStringLiteral("コピーしたあと、開いている時間"),
                       &rwy_copy_shelf_seconds_, {}),
             [this]() {
               return rwy_copy_shelf_->isChecked() &&
                      !rwy_copy_shelf_stay_closed_->isChecked();
             });
  rwy_copy_shelf_seconds_->addItem(QStringLiteral("30秒"), 30);
  rwy_copy_shelf_seconds_->addItem(QStringLiteral("60秒"), 60);
  rwy_copy_shelf_seconds_->addItem(QStringLiteral("3分"), 180);
  rwy_copy_shelf_seconds_->addItem(QStringLiteral("閉じるまで"), 0);

  // Off hides that part of the shelf.
  card = AddCard(rows, QStringLiteral("棚でできること"));
  EnableWhen(AddSwitch(card, QStringLiteral("棚の中を検索する"),
                       &rwy_copy_shelf_search_)
                 ->Example(QStringLiteral("画像の中の文字も探せます")),
             on);
  EnableWhen(
      AddSwitch(card, QStringLiteral("画面から文字を取る"),
                &rwy_copy_shelf_screen_text_)
          ->Example(QStringLiteral("ドラッグで囲んだ所の文字が棚に入ります")),
      on);
  EnableWhen(AddSwitch(card, QStringLiteral("まとめて貼る"),
                       &rwy_copy_shelf_multi_paste_)
                 ->Example(QStringLiteral("左の丸で選んだ順に貼り付けます")),
             on);
  EnableWhen(
      AddSwitch(card, QStringLiteral("定型文"), &rwy_copy_shelf_templates_)
          ->Example(QStringLiteral("右クリックで登録し、何度でも使えます"))
          ->Tip(QStringLiteral("項目の右クリックで定型文にできます。{名前} と"
                               "書いた所は、使うときに入力します。")),
      on);
  EnableWhen(AddSwitch(card,
                       QStringLiteral("ダウンロードしたファイルも棚に入れる"),
                       &rwy_copy_shelf_downloads_),
             on);
}

// ---- 月末まとめ ----

void ConfigDialog::BuildRecapPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("月末まとめ"));
  auto* picture = new FeaturePicture(
      FeaturePicture::Kind::kRecap,
      [this]() {
        FeaturePicture::State state;
        state.on = rwy_monthly_recap_->isChecked();
        return state;
      },
      rows->parentWidget());
  rows->addWidget(picture);
  rows->addSpacing(6);
  previews_.push_back(picture);
  mio::Card* card = AddCard(rows);
  AddSwitch(card, QStringLiteral("月末まとめを作る"), &rwy_monthly_recap_,
            QStringLiteral("打った文字の数や、よく使った言葉を月ごとに"
                           "まとめます。文章そのものは残しません。"));
  // Its data is deleted in the window that shows it.
  auto* open = MakeButton(QStringLiteral("開く…"), card,
                          QStringLiteral("これまでのまとめを開く"));
  AddButton(card, QStringLiteral("これまでのまとめ"), open);
  connect(open, &QPushButton::clicked, this, [this]() {
    MonthlyRecapDialog::Run(this, /*prefer_previous=*/true);
  });
}

// ---- モジレコ ----

// What was typed and deleted (typing_history_dialog.h). Off by default; the
// server writes its file only while this is on and deletes it when it is
// turned off.
void ConfigDialog::BuildTypingHistoryPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("モジレコ"));
  auto* picture = new FeaturePicture(
      FeaturePicture::Kind::kHistory,
      [this]() {
        FeaturePicture::State state;
        state.on = rwy_typing_history_->isChecked();
        return state;
      },
      rows->parentWidget());
  rows->addWidget(picture);
  rows->addSpacing(6);
  previews_.push_back(picture);
  mio::Card* card = AddCard(rows);
  AddSwitch(card, QStringLiteral("モジレコを使う"), &rwy_typing_history_,
            QStringLiteral("打った文字と消した文字を記録します。パスワードは"
                           "＊で隠します。オフにすると、記録は消えます。"));
  AddSelect(card, QStringLiteral("記録を残す時間"),
            &rwy_typing_history_minutes_, {});
  rwy_typing_history_minutes_->addItem(QStringLiteral("30分"), 30);
  rwy_typing_history_minutes_->addItem(QStringLiteral("1時間"), 60);
  rwy_typing_history_minutes_->addItem(QStringLiteral("24時間"), 1440);
  rwy_typing_history_minutes_->addItem(QStringLiteral("3日"), 4320);
  rwy_typing_history_minutes_->addItem(QStringLiteral("7日"), 10080);
  rwy_typing_history_minutes_->addItem(QStringLiteral("30日"), 43200);
  auto* open = MakeButton(QStringLiteral("開く…"), card,
                          QStringLiteral("これまでの記録を開く"));
  AddButton(card, QStringLiteral("これまでの記録"), open);
  connect(open, &QPushButton::clicked, this, [this]() {
    TypingHistoryDialog::Run(this);
    // The window can switch the recording on and change the list.
    AdoptOutsideChanges(nullptr);
  });
  AddText(card, QStringLiteral("記録しないアプリ"),
          &rwy_typing_history_exclude_,
          QStringLiteral("例：keepass.exe, bank.exe"))
      ->Tip(QStringLiteral("月末まとめとコピー棚にも使います。"));
}

// ---- キーと文字 ----

void ConfigDialog::BuildKeysPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("キーと文字"));
  mio::Card* card = AddCard(rows, QString());
  AddSelect(card, QStringLiteral("入力の方式"), &inputModeComboBox,
            {"ローマ字入力", "かな入力", "ローマ字入力（切り替え可）",
             "かな入力（切り替え可）"});
  AddSelect(card, QStringLiteral("キーの割り当て"), &keymapSettingComboBox,
            {"カスタム", "ATOK", "MS-IME", "ことえり"})
      ->Add(editKeymapButton =
                MakeButton(QStringLiteral("編集…"), card,
                           QStringLiteral("キーの割り当てを編集")));
  const auto romaji = [this]() {
    return inputModeComboBox->currentIndex() % 2 == 0;
  };
  EnableWhen(AddSelect(card, QStringLiteral("ローマ字のつづり"),
                       &romanTablePresetComboBox, {})
                 ->Add(editRomanTableButton =
                           MakeButton(QStringLiteral("編集…"), card,
                                      QStringLiteral("ローマ字のつづりを編集"))),
             romaji);
  AddSelect(card, QStringLiteral("Shift を押しながらの入力"),
            &shiftKeyModeSwitchComboBox, {"変えない", "英数字", "カタカナ"});
  AddSelect(card, QStringLiteral("候補を選ぶキー"),
            &selectionShortcutModeComboBox, {"なし", "1〜9", "A〜L"});
  AddSwitch(card, QStringLiteral("URL を入力し始めたら、半角英数にする"),
            &autoSwitchCompositionMode)
      ->Example(QStringLiteral("http、www."));

  card = AddCard(rows, QStringLiteral("文字"));
  AddSelect(card, QStringLiteral("句読点"), &punctuationsSettingComboBox,
            {"、。", "，．", "、．", "，。"});
  AddSelect(card, QStringLiteral("記号"), &symbolsSettingComboBox,
            {"「」・", "[]／", "「」／", "[]・"});
  AddSelect(card, QStringLiteral("スペース"), &spaceCharacterFormComboBox,
            {"入力モードに合わせる", "全角", "半角"});
  AddSelect(card, QStringLiteral("テンキー"), &numpadCharacterFormComboBox,
            {"入力モードに合わせる", "全角", "半角", "半角ですぐに確定"});
  AddSwitch(card, QStringLiteral("句読点や記号を打つと、すぐに確定する"),
            &useDirectCommit)
      ->Tip(QStringLiteral(
          "「変換」の「句読点を打つと変換する」とは、どちらかを選べます。"));
  auto* marks = new mio::Row(
      QStringLiteral("すぐに確定する記号"), QString(),
      nullptr, card);
  marks->AddBelow(MakeChoices(
      marks,
      {{"。", &directCommitKutenCheckBox},
       {"、", &directCommitToutenCheckBox},
       {"？", &directCommitQuestionMarkCheckBox},
       {"！", &directCommitExclamationMarkCheckBox},
       {"（", &directCommitOpenParenthesisCheckBox},
       {"）", &directCommitCloseParenthesisCheckBox},
       {"「", &directCommitOpenBracketCheckBox},
       {"」", &directCommitCloseBracketCheckBox},
       {"・", &directCommitMiddleDotCheckBox}},
      20));
  ShowWhen(card->Add(marks)->Indent(),
           [this]() { return useDirectCommit->isChecked(); });
  mio::Card* more =
      card->AddMore(QStringLiteral("文字の種類ごとの半角・全角"), QString());
  characterFormEditor = new CharacterFormEditor(more);
  characterFormEditor->on_change = [this]() { SettingChanged(); };
  more->Add(new mio::Row(QString(), QString(), nullptr, more))
      ->AddBelow(characterFormEditor);
}

// ---- 変換 ----

void ConfigDialog::BuildConversionPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("変換"));
  mio::Card* card = AddCard(rows);
  AddSwitch(card, QStringLiteral("入力しながら自動で変換する（ライブ変換）"),
            &liveConversionCheckBox);
  const auto live = [this]() { return liveConversionCheckBox->isChecked(); };
  ShowWhen(AddSwitch(card, QStringLiteral("読みを上に表示する"),
                     &showLiveConversionRubyWindow)
               ->Indent(),
           live);
  ShowWhen(AddNumber(card, QStringLiteral("変換を始める文字数"),
                     &liveConversionMinKeyLengthSpinBox, 1, 20, 1, " 文字")
               ->Tip(QStringLiteral("少なくすると早く変換しますが、1文字の助詞が"
                                    "漢字になりやすくなります。"))
               ->Indent(),
           live);
  ShowWhen(AddNumber(card, QStringLiteral("変換を始めるまでの時間"),
                     &liveConversionDelaySpinBox, 0, 1000, 10, " ミリ秒",
                     "すぐ")
               ->Indent(),
           live);
  AddSwitch(card, QStringLiteral("句読点を打つと変換する"), &useAutoConversion)
      ->Tip(QStringLiteral("オンにすると、ライブ変換はオフになります。"));
  auto* marks = new mio::Row(QStringLiteral("変換する句読点"), QString(),
                             nullptr, card);
  marks->AddBelow(MakeChoices(marks,
                              {{"。", &kutenCheckBox},
                               {"、", &toutenCheckBox},
                               {"？", &questionMarkCheckBox},
                               {"！", &exclamationMarkCheckBox}},
                              20));
  ShowWhen(card->Add(marks)->Indent(),
           [this]() { return useAutoConversion->isChecked(); });
  EnableWhen(
      AddSwitch(card, QStringLiteral("最初の変換で候補の一覧を開く"),
                &showCandidateWindowOnInitialConversionCheckBox)
          ->Tip(QStringLiteral("ライブ変換がオフのときに使えます。")),
      [this]() { return !liveConversionCheckBox->isChecked(); });

  // The correction by the language model (Zenz) of what live conversion shows.
  card = AddCard(rows, QStringLiteral("文脈に合わせた補正"));
  EnableWhen(
      AddSwitch(card, QStringLiteral("前後の文に合わせて変換を直す"),
                &zenzLiveCorrectionCheckBox)
          ->Tip(QStringLiteral("ライブ変換がオンのときに働きます。端末内で"
                               "処理します。")),
      live);
  const auto corrects = [this]() {
    return liveConversionCheckBox->isChecked() &&
           zenzLiveCorrectionCheckBox->isChecked();
  };
  AddSwitch(card, QStringLiteral("カーソルの後ろの文も手がかりにする"),
            &zenzLiveCorrectionRightContextCheckBox)
      ->Tip(QStringLiteral("後ろの文を読み取れるアプリで働きます。"));
  AddSwitch(card, QStringLiteral("絵文字には変えない"),
            &zenzSuppressEmojiChangesCheckBox);
  mio::Card* more = card->AddMore(QStringLiteral("補正の細かい設定"), QString());
  EnableWhen(AddNumber(more, QStringLiteral("補正を始める文字数"),
                       &zenzLiveCorrectionMinKeyLengthSpinBox, 2, 20, 1,
                       " 文字"),
             corrects);
  EnableWhen(AddNumber(more, QStringLiteral("補正を始めるまでの時間"),
                       &zenzLiveCorrectionDelaySpinBox, 0, 5000, 50, " ミリ秒",
                       "すぐ"),
             corrects);
  EnableWhen(AddSwitch(more,
                       QStringLiteral("補正が済むまで、変換の結果を出さない"),
                       &zenzDeferLiveConversionDisplayCheckBox),
             corrects);
  EnableWhen(AddNumber(more, QStringLiteral("補正を待つ時間"),
                       &zenzDeferredPresentationTimeoutSpinBox, 50, 3000, 50,
                       " ミリ秒"),
             [this, corrects]() {
               return corrects() &&
                      zenzDeferLiveConversionDisplayCheckBox->isChecked();
             });
  EnableWhen(AddNumber(more, QStringLiteral("カーソルの後ろの文を読む長さ"),
                       &zenzLiveCorrectionRightContextLengthSpinBox, 0, 128, 1,
                       " 文字", "読まない"),
             [this]() {
               return zenzLiveCorrectionRightContextCheckBox->isChecked();
             });
  AddSwitch(more, QStringLiteral("読みが変わる補正を使わない"),
            &zenzStrictReadingPreservationCheckBox)
      ->Tip(QStringLiteral("試験中の機能です。"));
  more = card->AddMore(QStringLiteral("補正に伝えること"), QString());
  AddText(more, QStringLiteral("書く人"), &zenzLiveCorrectionProfileLineEdit,
          QStringLiteral("例：技術文書を書く人"));
  AddText(more, QStringLiteral("話題"), &zenzLiveCorrectionTopicLineEdit,
          QStringLiteral("例：会計"));
  AddText(more, QStringLiteral("文体"), &zenzLiveCorrectionStyleLineEdit,
          QStringLiteral("例：ビジネス"));
  AddText(more, QStringLiteral("優先すること"),
          &zenzLiveCorrectionSettingsLineEdit,
          QStringLiteral("例：専門用語を優先"));
  for (QLineEdit* line :
       {zenzLiveCorrectionProfileLineEdit, zenzLiveCorrectionTopicLineEdit,
        zenzLiveCorrectionStyleLineEdit, zenzLiveCorrectionSettingsLineEdit}) {
    line->setMaxLength(128);
  }

  // What shows while typing, before the space bar is pressed.
  card = AddCard(rows, QStringLiteral("入力中に出る候補"));
  AddSwitch(card, QStringLiteral("前に入力した言葉を出す"),
            &historySuggestCheckBox);
  AddSwitch(card, QStringLiteral("辞書の言葉を出す"),
            &dictionarySuggestCheckBox);
  AddSwitch(card, QStringLiteral("変換の結果を出す"),
            &realtimeConversionCheckBox);
  AddNumber(card, QStringLiteral("出す数"), &suggestionsSizeSpinBox, 1, 9, 1,
            " 件");
  EnableWhen(AddSwitch(card, QStringLiteral("一時的にすべて出さない"),
                       &presentationModeCheckBox)
                 ->Tip(QStringLiteral("画面を人に見せるときに使えます。")),
             [this]() {
               return historySuggestCheckBox->isChecked() ||
                      dictionarySuggestCheckBox->isChecked() ||
                      realtimeConversionCheckBox->isChecked();
             });

  card = AddCard(rows, QStringLiteral("候補に加えるもの"));
  AddSwitch(card, QStringLiteral("漢字1文字"), &singleKanjiConversionCheckBox)
      ->Example(QStringLiteral("とう → 塔、党、糖"));
  AddSwitch(card, QStringLiteral("英単語（カタカナ語から）"),
            &t13nConversionCheckBox)
      ->Example(QStringLiteral("にゅーす → NEWS"));
  AddSwitch(card, QStringLiteral("記号"), &symbolConversionCheckBox)
      ->Example(QStringLiteral("こめ → ※"));
  AddSwitch(card, QStringLiteral("絵文字"), &emojiConversionCheckBox);
  AddSwitch(card, QStringLiteral("顔文字"), &emoticonConversionCheckBox)
      ->Example(QStringLiteral("にこにこ → (^^)"));
  AddSwitch(card, QStringLiteral("日付と時刻"), &dateConversionCheckBox)
      ->Example(QStringLiteral("きょう → 今日の日付"));
  AddSwitch(card, QStringLiteral("数字のいろいろな書き方"),
            &numberConversionCheckBox)
      ->Example(QStringLiteral("12 → 十二、Ⅻ、⑫"));
  AddSwitch(card, QStringLiteral("計算の答え"), &calculatorCheckBox)
      ->Example(QStringLiteral("3+5= → 8"));
  AddSwitch(card, QStringLiteral("郵便番号の住所"),
            &zipcodeConversionCheckBox)
      ->Example(QStringLiteral("100-0001 → 東京都千代田区千代田"));
  AddSwitch(card, QStringLiteral("間違えやすい読みの正しい言葉"),
            &spellingCorrectionCheckBox)
      ->Example(QStringLiteral("ふいんき → 雰囲気"));
}

// ---- 辞書 ----

void ConfigDialog::BuildDictionaryPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("辞書"));
  mio::Card* card = AddCard(rows);
  auto* words = MakeButton(QStringLiteral("一覧を開く…"), card);
  auto* add_word = MakeButton(QStringLiteral("単語を登録…"), card);
  AddButton(card, QStringLiteral("登録した単語"), words)
      ->Tip(QStringLiteral("候補から消した言葉も、一覧の「非表示候補」から"
                           "元に戻せます。"))
      ->Add(add_word);
  connect(words, &QPushButton::clicked, this,
          [this]() { client_->LaunchTool("dictionary_tool", ""); });
  connect(add_word, &QPushButton::clicked, this, []() {
    Process::SpawnMozcProcess(kMozcTool,
                              "--mode=word_register_dialog --quick=true");
  });
  auto* english = MakeButton(QStringLiteral("編集…"), card,
                             QStringLiteral("英語の表記を編集"));
  AddSwitch(card, QStringLiteral("英語を決まった表記にする"),
            &enableEnglishExceptionsCheckBox)
      ->Example(QStringLiteral("github → GitHub"))
      ->Add(english);
  connect(english, &QPushButton::clicked, this,
          [this]() { EditEnglishInputExceptions(); });
  AddSwitch(card, QStringLiteral("同音異義語の意味を候補の横に出す"),
            &localUsageDictionaryCheckBox);
  // The external overlay is not user_dictionary.db.
  auto* files = MakeButton(QStringLiteral("ファイルを選ぶ…"), card);
  AddSwitch(card, QStringLiteral("ほかの辞書ファイルを使う"),
            &external_dictionary_enabled_)
      ->Tip(QStringLiteral("タブ区切り（TSV）のファイルを使えます。"))
      ->Add(files)
      ->Add(external_dictionary_summary_ = new QLabel(card));
  external_dictionary_summary_->setProperty("role", "sub");
  connect(files, &QPushButton::clicked, this,
          [this]() { EditExternalDictionaries(); });
#ifndef __linux__
  // The query needs a transport that Linux does not have.
  auto* inspect = MakeButton(QStringLiteral("開く…"), card,
                             QStringLiteral("言葉の優先度を調べる画面を開く"));
  AddButton(card, QStringLiteral("言葉の優先度を調べる"), inspect);
  connect(inspect, &QPushButton::clicked, this,
          [this]() { InspectDictionaryCosts(); });
#endif  // !__linux__
}

// ---- 学習と履歴 ----

void ConfigDialog::BuildLearningPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("学習と履歴"));
  mio::Card* card = AddCard(rows);
  AddSelect(card, QStringLiteral("変換の学習"), &historyLearningLevelComboBox,
            {"する", "新しくは覚えない", "しない"});
  AddSwitch(card, QStringLiteral("確定を取り消したら、学習も取り消す"),
            &deleteLearningOnCommitUndoCheckBox);
  AddSwitch(card, QStringLiteral("学習と履歴を一時的に止める"),
            &incognitoModeCheckBox)
      ->Tip(QStringLiteral("登録した単語も、止めている間は候補に出ません。"));

  // What was accepted or refused of 文脈に合わせた補正.
  card = AddCard(rows, QStringLiteral("補正の学習"));
  AddSwitch(card, QStringLiteral("使った補正と、使わなかった補正を記録する"),
            &zenzFeedbackRecordingCheckBox);
  AddSwitch(card, QStringLiteral("記録を次の補正に使う"),
            &zenzFeedbackReuseCheckBox);
  AddSwitch(card, QStringLiteral("確定した補正を、変換の学習にも加える"),
            &zenzMozcHistoryLearningCheckBox);
  mio::Card* more =
      card->AddMore(QStringLiteral("使わない補正を止める条件"), QString());
  const auto reuses = [this]() {
    return zenzFeedbackReuseCheckBox->isChecked();
  };
  EnableWhen(AddSwitch(more, QStringLiteral("使わなかった補正を出さない"),
                       &zenzFeedbackAutoBlockCheckBox),
             reuses);
  const auto blocks = [this]() {
    return zenzFeedbackReuseCheckBox->isChecked() &&
           zenzFeedbackAutoBlockCheckBox->isChecked();
  };
  EnableWhen(AddNumber(more, QStringLiteral("使わなかった回数"),
                       &zenzFeedbackAutoBlockRejectThresholdSpinBox, 1, 999, 1,
                       " 回以上"),
             blocks);
  EnableWhen(AddNumber(more, QStringLiteral("使わなかった割合"),
                       &zenzFeedbackAutoBlockMinimumRejectPercentageSpinBox, 1,
                       100, 1, " % 以上"),
             blocks);
  EnableWhen(AddSwitch(more, QStringLiteral("短い読みには記録を使わない"),
                       &zenzFeedbackMinKeyLengthCheckBox),
             reuses);
  EnableWhen(AddNumber(more, QStringLiteral("記録を使う読みの長さ"),
                       &zenzFeedbackMinKeyLengthSpinBox, 1, 20, 1,
                       " 文字以上"),
             [this]() {
               return zenzFeedbackReuseCheckBox->isChecked() &&
                      zenzFeedbackMinKeyLengthCheckBox->isChecked();
             });
  auto* records = MakeButton(QStringLiteral("開く…"), card,
                             QStringLiteral("補正の記録を開く"));
  AddButton(card, QStringLiteral("補正の記録"), records);
  connect(records, &QPushButton::clicked, this,
          [this]() { EditZenzFeedback(); });

  // They stay usable while the features are off: they only delete.
  card = AddCard(rows, QStringLiteral("覚えた内容を消す"));
  const auto add_delete = [card](const QString& name) {
    auto* button = MakeButton(QStringLiteral("消す…"), card,
                              QStringLiteral("%1を消す").arg(name));
    mio::SetKind(button, mio::Kind::kDanger);
    AddButton(card, name, button);
    return button;
  };
  connect(add_delete(QStringLiteral("変換の学習")), &QPushButton::clicked, this,
          [this]() { ClearUserHistory(); });
  QPushButton* history = add_delete(QStringLiteral("入力した言葉の履歴"));
  auto* unused = MakeButton(QStringLiteral("使っていない分だけ消す…"), card);
  mio::SetKind(unused, mio::Kind::kDanger);
  static_cast<mio::Row*>(history->parentWidget())->Add(unused);
  connect(history, &QPushButton::clicked, this,
          [this]() { ClearUserPrediction(); });
  connect(unused, &QPushButton::clicked, this,
          [this]() { ClearUnusedUserPrediction(); });
  const auto reset_file = [this](const char* file_name, const QString& question,
                                 const QString& act) {
    if (!mio::Confirm(this, windowTitle(), question,
                      QStringLiteral("元に戻せません。"), act)) {
      return;
    }
    FileUtil::UnlinkIfExists(
        FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(), file_name))
        .IgnoreError();
  };
  connect(add_delete(QStringLiteral("続きの言葉の学習")), &QPushButton::clicked,
          this, [reset_file]() {
            reset_file("continuation_learned.tsv",
                       QStringLiteral("続きの言葉の学習を消しますか？"),
                       QStringLiteral("消す"));
          });
  connect(add_delete(QStringLiteral("貼って覚えさせた言い回し")),
          &QPushButton::clicked, this, [this]() { ClearPastedPhrases(); });
  // Words hidden before 「この候補を出さない」 was taken out stay hidden until
  // they are brought back here: only when there are any.
  if (FileUtil::FileExists(
          FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                             "continuation_suppress.tsv"))
          .ok()) {
    auto* bring_back = MakeButton(QStringLiteral("元に戻す…"), card);
    AddButton(card, QStringLiteral("続きに出さないと決めた言葉"), bring_back);
    connect(bring_back, &QPushButton::clicked, this, [reset_file]() {
      reset_file("continuation_suppress.tsv",
                 QStringLiteral("出さないと決めた言葉を、また出しますか？"),
                 QStringLiteral("また出す"));
    });
  }
}

// ---- mio について ----

void ConfigDialog::BuildAboutPage() {
  QVBoxLayout* rows = StartPage(QStringLiteral("mio について"));
  mio::Card* card = AddCard(rows);
  // The update runs in its own small window (mozc_tool --mode=update_check);
  // this button only shows whether that window is still working, from the
  // mutexes it holds (base/sakiyomi_process_names.h). The timer runs only
  // while it works.
  auto* update_button = MakeButton(QStringLiteral("更新を確認"), card);
  QString version =
      QString::fromStdString(Version::GetMozkeyReleaseVersion());
  if (version.startsWith(QLatin1Char('v'))) version.remove(0, 1);
  AddButton(card, QStringLiteral("バージョン %1").arg(version), update_button);
  // 0: no update window, 1: checking, 2: downloading / installing.
  const auto update_state = []() -> int {
#ifdef _WIN32
    if (HANDLE h = ::OpenMutexW(
            SYNCHRONIZE, FALSE,
            sakiyomi_process_names::kUpdateInstallingMutexName)) {
      ::CloseHandle(h);
      return 2;
    }
    if (HANDLE h =
            ::OpenMutexW(SYNCHRONIZE, FALSE,
                         sakiyomi_process_names::kUpdateRunningMutexName)) {
      ::CloseHandle(h);
      return 1;
    }
#endif  // _WIN32
    return 0;
  };
  auto* update_timer = new QTimer(this);
  update_timer->setInterval(1000);
  // Seconds since the press without seeing the window yet (it takes a moment
  // to start).
  auto starting = std::make_shared<int>(-1);
  const auto refresh = [update_button, update_timer, update_state,
                        starting]() {
    const int state = update_state();
    if (state == 0 && *starting >= 0 && *starting < 20) {
      ++*starting;
      return;
    }
    *starting = -1;
    if (state == 0) {
      update_button->setText(QStringLiteral("更新を確認"));
      update_button->setEnabled(true);
      update_timer->stop();
      return;
    }
    update_button->setText(state == 2 ? QStringLiteral("更新しています…")
                                      : QStringLiteral("確認しています…"));
    update_button->setEnabled(false);
  };
  connect(update_timer, &QTimer::timeout, this, refresh);
  connect(update_button, &QPushButton::clicked, this,
          [update_button, update_timer, starting]() {
            update_button->setText(QStringLiteral("確認しています…"));
            update_button->setEnabled(false);
            *starting = 0;
            Process::SpawnMozcProcess(kMozcTool, "--mode=update_check");
            update_timer->start();
          });
  // The longest of its texts, so that nothing moves.
  update_button->setMinimumWidth(152);
  if (update_state() != 0) {
    refresh();
    update_timer->start();
  }
  auto* welcome = MakeButton(QStringLiteral("開く…"), card,
                             QStringLiteral("はじめにを開く"));
  AddButton(card, QStringLiteral("はじめに"), welcome);
  connect(welcome, &QPushButton::clicked, this, []() {
    Process::SpawnMozcProcess(kMozcTool, "--mode=welcome");
  });
  const auto add_page = [this, card](const QString& name, const QString& text,
                                     std::function<std::string()> address) {
    auto* button = MakeButton(text, card, name);
    AddButton(card, name, button);
    connect(button, &QPushButton::clicked, this,
            [address]() { Process::OpenBrowser(address()); });
    return button;
  };
  add_page(QStringLiteral("ヘルプと、問題の報告"), QStringLiteral("GitHub を開く"),
           []() { return std::string(sakiyomi_urls::kRepositoryUrl); });
  add_page(QStringLiteral("もとになったソフトとライセンス"),
           QStringLiteral("表示"), []() {
             return FileUtil::JoinPath(SystemUtil::GetDocumentDirectory(),
                                       "credits_en.html");
           });

  card = AddCard(rows, QStringLiteral("Windows での設定"));
  auto* set_default = MakeButton(QStringLiteral("mio を既定にする…"), card);
  auto* restore_default = MakeButton(QStringLiteral("元に戻す…"), card,
                                     QStringLiteral("既定の日本語入力を元に戻す"));
  AddButton(card, QStringLiteral("既定の日本語入力"), restore_default)
      ->Add(set_default);
  connect(set_default, &QPushButton::clicked, this,
          [this]() { SetMozkeyAsDefaultIme(); });
  connect(restore_default, &QPushButton::clicked, this,
          [this]() { RestorePreviousDefaultImeSetting(); });
  AddSwitch(card, QStringLiteral("Ctrl+Shift で日本語入力を切り替えない"),
            &IMEHotKeyDisabledCheckBox);
  auto* admin = MakeButton(QStringLiteral("開く…"), card,
                           QStringLiteral("管理者の設定を開く"));
  AddButton(card, QStringLiteral("管理者の設定"), admin)
      ->Tip(QStringLiteral("辞書をメモリに読み込んでおくかどうかと、管理者の"
                           "確認画面で使うかどうかを決めます。"));
  connect(admin, &QPushButton::clicked, this,
          [this]() { LaunchAdministrationDialog(); });
#ifdef _WIN32
  if (!RunLevel::IsElevatedByUAC()) {
    admin->setIcon(
        QApplication::style()->standardIcon(QStyle::SP_VistaShield));
  }
#endif  // _WIN32
}

}  // namespace gui
}  // namespace mozc
