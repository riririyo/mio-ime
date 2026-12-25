// tools check: the old windows used with the keyboard, and what comes out.
#pragma once
#include <QEventLoop>
#include <QHeaderView>
inline int g_bad = 0;
inline void Expect(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "BAD ", what); if (!ok) ++g_bad; }
inline void Key(QWidget* w, int key, const QString& text = {}, Qt::KeyboardModifiers mod = Qt::NoModifier) {
  if (w == nullptr) w = QApplication::activeWindow();
  QKeyEvent down(QEvent::KeyPress, key, mod, text), up(QEvent::KeyRelease, key, mod, text);
  QApplication::sendEvent(w, &down);
  if (QWidget* now = QApplication::focusWidget()) QApplication::sendEvent(now, &up);  // as Windows does
  for (int i = 0; i < 4; ++i) QApplication::processEvents();
}
inline void Later(std::function<void()> f, int ms = 150) { QTimer::singleShot(ms, f); }
inline QWidget* Top() { return QApplication::activeModalWidget(); }
inline QPushButton* Button(QWidget* in, const QString& text) { for (auto* b : in->findChildren<QPushButton*>()) if (b->text() == text) return b; return nullptr; }

inline int RunChecks() {
  using namespace mozc::gui;
  std::string out;
  const std::string keys = "status\tkey\tcommand\nComposition\tCtrl a\tMoveCursorToBeginning\nConversion\tEnter\tCommit\n";
  Later([] { Button(Top(), "このキー設定を使う")->click(); });
  Expect(KeyMapEditorDialog::Show(nullptr, keys, &out) && out == keys, "keys: taken over as they were");
  Later([] {
    auto* t = Top()->findChild<QTableWidget*>();
    t->setFocus(); t->setCurrentCell(0, 0);
    Key(t, Qt::Key_F2);
    auto* c = t->findChild<QComboBox*>();
    Expect(c != nullptr, "keys: F2 opens the list of states");
    if (c) { c->setCurrentIndex(c->findText("変換中")); emit c->activated(c->currentIndex()); }
    for (int i = 0; i < 4; ++i) QApplication::processEvents();
    Expect(t->item(0, 0)->text() == "変換中", "keys: a chosen state is written at once");
    t->setCurrentCell(1, 1);
    Expect(Button(Top(), "消す")->isEnabled(), "keys: 消す works on the chosen row");
    Button(Top(), "消す")->click();
    Expect(t->rowCount() == 1, "keys: row gone");
    Button(Top(), "このキー設定を使う")->click();
  });
  Expect(KeyMapEditorDialog::Show(nullptr, keys, &out) && out == "status\tkey\tcommand\nConversion\tCtrl a\tMoveCursorToBeginning\n", "keys: the changes come out");
  Later([] { Key(Top(), Qt::Key_Escape); });
  Expect(!KeyMapEditorDialog::Show(nullptr, keys, &out) && out.empty(), "keys: Esc keeps the old ones");

  const std::string rules = "a\tあ\nkk\tっ\tk\nkya\tきゃ\t\tDisplayAmbiguousResult\n";
  std::string id; mozc::config::Config c;
  Later([] { Button(Top(), "この表を使う")->click(); });
  Expect(RomanTableEditorDialog::Show(nullptr, rules, "", &c, &out, &id) && out == rules, "romaji: taken over as it was");
  Later([] {
    Button(Top(), "行を追加")->click();
    auto* t = Top()->findChild<QTableWidget*>();
    Expect(t->rowCount() == 4, "romaji: a new row");
    auto* e = t->findChild<QLineEdit*>("qt_spinbox_lineedit"); (void)e;
    t->item(3, 0)->setText("wi"); t->item(3, 1)->setText("うぃ");
    t->item(3, 3)->setCheckState(Qt::Checked);
    Top()->findChild<QTableWidget*>()->setFocus();
    Later([] { Button(Top(), "この表を使う")->click(); });
  });
  Expect(RomanTableEditorDialog::Show(nullptr, rules, "", &c, &out, &id) && out == rules + "wi\tうぃ\t\tDisplayAmbiguousResult\n", "romaji: the new row comes out");
  if (g_bad) std::printf("   got: %s\n", out.c_str());

  KeyBindingEditor key(nullptr, nullptr);
  key.show(); key.activateWindow();
  for (int i = 0; i < 4; ++i) QApplication::processEvents();
  auto* line = key.findChild<QLineEdit*>();
  auto press = [&](QWidget* w) {
    QKeyEvent c1(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier), j1(QEvent::KeyPress, Qt::Key_J, Qt::ControlModifier), j2(QEvent::KeyRelease, Qt::Key_J, Qt::ControlModifier);
    QApplication::sendEvent(w, &c1); QApplication::sendEvent(line, &j1); QApplication::sendEvent(line, &j2);
  };
  press(line);
  Expect(key.GetBinding() == "Ctrl j", "one key: Ctrl+J is taken");
  Expect(QApplication::focusWidget() == Button(&key, "決定"), "one key: then 決定 has the focus");
  Key(Button(&key, "決定"), Qt::Key_F6);
  Expect(key.GetBinding() == "F6", "one key: another key takes its place");
  Key(QApplication::focusWidget(), Qt::Key_Return);
  Expect(!key.isVisible() && key.result() == QDialog::Accepted, "one key: Enter confirms");

  CommandSequenceEditorDialog ops({"Commit", "Convert", "Cancel", "Delay"}, {{"Commit", "確定"}, {"Convert", "変換"}, {"Cancel", "キャンセル"}, {"Delay", "待つ"}});
  ops.show(); ops.activateWindow();
  auto lists = ops.findChildren<QListWidget*>();
  Expect(!Button(&ops, "決定")->isEnabled(), "operations: nothing chosen, nothing to confirm");
  lists[0]->setCurrentRow(1); Button(&ops, "追加")->click();
  lists[0]->setCurrentRow(3);
  Later([] { Top()->findChild<QLineEdit*>()->setText("300"); Button(Top(), "決定")->click(); });
  Button(&ops, "追加")->click();
  lists[0]->setCurrentRow(0); Button(&ops, "追加")->click();
  Expect(ops.command_sequence() == "Convert|Delay(300)|Commit" && ops.display_text() == "変換 → 300 ミリ秒待つ → 確定", "operations: in the order they were added");

  {  // Searching hides words; what is hidden must stay as it is.
    DictionaryTool d;
    d.show(); d.activateWindow();
    auto* t = d.findChild<QTableWidget*>();
    QLineEdit* search = nullptr;
    for (auto* e : d.findChildren<QLineEdit*>()) if (e->accessibleName() == QStringLiteral("単語を検索")) search = e;
    const auto shown = [t] { QStringList l; for (int i = 0; i < t->rowCount(); ++i) if (!t->isRowHidden(i)) l << t->item(i, 1)->text(); l.sort(); return l.join(","); };
    const int all = t->rowCount();
    const auto wait = [] { QEventLoop l; QTimer::singleShot(250, &l, &QEventLoop::quit); l.exec(); };
    search->setText(QStringLiteral("北")); wait();
    const QString hits = shown();
    if (g_bad == 0) std::printf("   hits: %s of %d\n", hits.toUtf8().data(), all);
    Expect(hits == QStringLiteral("北大前,北海道札幌市中央区,札幌支社"), "words: the search looks in the word and the comment");
    emit t->horizontalHeader()->sectionClicked(1);
    Expect(shown() == hits, "words: sorting keeps the same words in view");
    emit t->horizontalHeader()->sectionClicked(1);
    Expect(shown() == hits, "words: and the other way round");
    t->setFocus(); t->selectAll();
    Later([] { Button(Top(), "消す")->click(); });
    Button(&d, "消す")->click();
    Expect(t->rowCount() == all - 3, "words: 消す leaves the hidden words alone");
    search->clear(); wait();
    Expect(shown().contains(QStringLiteral("会議資料")) && shown().contains(QStringLiteral("taro.yamada@example.com")), "words: they come back after the search");
  }
  std::printf("%d bad\n", g_bad);
  std::fflush(stdout);
  return g_bad;
}
