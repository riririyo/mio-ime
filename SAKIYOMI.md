# sakiyomi

(Formerly "Run with you". Only the shown name changed: the internal
identifiers - CLSID, UpgradeCode, profile folder, setting keys
`run_with_you_*`, file names such as `continuation_learned.tsv`, the tool
folder `tools/run_with_you/` and the repository name - are unchanged, so
existing settings and learned data are kept.)

Mozkey (a fork of Google Mozc with the Zenz context model) with an added
"next word" feature. When you commit a word, the next likely words are already
on the candidate list. This file describes what was added on top of Mozkey.

Everything runs on the PC. The topic memory is RAM only. Nothing is sent
anywhere and the IME never reads other applications' screens: it only uses the
text that Mozc itself received.

## What was added

| Part | Files |
|---|---|
| Topic memory (RAM only, half after 10 min, gone after 30 min) | `src/prediction/topic_memory.{h,cc}` |
| General data: word -> topic words, word -> following words (from Wikipedia ja + dolly-ja, CC BY-SA) | `src/data/continuation/*.inc`, generator `gen_continuation_data.py`, `src/prediction/continuation_data.{h,cc}` |
| Candidate logic (zero-query "next word", topic bonus for kana typing, recording of commits) | `src/prediction/continuation_decoder.{h,cc}` |
| Which application (exe name, browser tab title) -> tone, tone -> endings | `src/prediction/app_tone.{h,cc}`, `src/data/continuation/{app_tone_apps,app_tone_titles,tone_words}.inc`, user file `app_tone_user.tsv` |
| Windows client: exe name, browser caption, InputScope (e-mail / URL / number / telephone) | `src/win32/tip/tip_application_info.{h,cc}`, `tip_surrounding_text.{h,cc}`, `tip_keyevent_handler.cc`; new `Context` fields `application_exe_name`, `foreground_window_title`, `non_prose_input_field` in `src/protocol/commands.proto` |
| Hooks | `zero_query_decoder.cc` (adds up to 4 candidates after a commit), `predictor.cc` (`Finish` records the commit), `dictionary_predictor.cc` (up to 300 cost bonus for topic words while typing kana) |
| Windows defaults | `src/session/session_handler.cc` (zero-query suggestion on), `src/data/keymap/{ms-ime,atok,kotoeri}.tsv` (`ZeroQuerySuggestion` Ctrl+1/2/3 = take the 1st/2nd/3rd) |
| Display name "sakiyomi" (strings only) | `src/win32/tip/tip_resource.rc`, `src/win32/installer/installer_oss_64bit.wxs` |
| Unit tests | `src/prediction/topic_memory_test.cc`, `src/prediction/continuation_decoder_test.cc` |
| Level-up tool (your own AI chat history -> personal table) | `tools/run_with_you/levelup.py` |
| Settings, "never show again", feedback learning | `src/prediction/continuation_user.{h,cc}`, `src/protocol/config.proto` (`run_with_you_continuation`), `src/gui/config_dialog/config_dialog.{h,cc}`, `src/prediction/predictor.cc` (delete-candidate hook) |
| Show / reset what was learned | `tools/run_with_you/show_learned.py` |
| Speed budget test | `src/prediction/continuation_bench_test.cc` |
| CI | `.github/workflows/windows.yaml` (x64 build only; since the fifth round only on `main` and by hand), `.github/workflows/linux-prediction-test.yaml` (prediction tests), the old full workflow is kept in `.github/workflows-disabled/windows-full.yaml` |

### How the candidates are chosen
1. After a commit, the text before the cursor is looked at. Trailing particles
   and punctuation are stripped ("小沢健二の" -> "小沢健二"), and the last
   kanji / katakana / latin word is the anchor.
2. Candidates = the anchor's topic words (weight 1) + words that follow it
   (weight 0.6) + topic words of the last 30 minutes (weight 0.3 x their
   freshness). Only confident ones are shown (see "Quieter, and in your
   hands" below): at most 3 are added, the most confident first; with no
   anchor, at most 2 and only when the topic evidence is strong.
3. A word that is already in the last 300 characters is never offered again, so
   tapping the top candidate again and again cannot loop (tested).
4. While typing kana, candidates equal to a recent topic word or one of its
   topic words get a cost bonus of at most 300 (about a factor 1.8 in
   probability). Zenz / Mozc conversion is otherwise untouched.
5. Not recorded and not suggested in password fields; not recorded in incognito
   mode, with `history_learning_level = NO_HISTORY`, or for results flagged
   `NO_LEARNING`.

### Application-aware candidates (added in the second round)
> Round 10 (2026-12-16, owner's decision): the application no longer changes
> the **tone** of the "next word" list or the order of the rewrite menu
> ("ユーザーがきらい"). What stays: per-application conversion memory, the
> per-application topic memory, and the `off` rows of `app_tone_user.tsv`.
> The tone tables below are still read (for the `off` switch) but no tone is
> applied. See "Round 10" at the end.

The TIP runs inside the application, so it knows the process executable name
(`GetModuleFileNameW`) and, for web browsers only, the caption of the
application's own foreground window. Both go to the Mozc server in the
existing `Context` message. **The caption is only used to pick a tone. It is
never stored, logged or kept in the topic memory.** The IME never looks at
windows of other processes.

1. **Tone per application.** The tone changes which endings / closing phrases
   are added to the next-word candidates (at most 2 of the 4 candidates):

   | Tone | Applications (default table) | Words that go up |
   |---|---|---|
   | polite (ていねい) | `slack.exe`, `ms-teams.exe`, `Teams.exe`, `OUTLOOK.EXE`, `olk.exe`, `WINWORD.EXE`, `POWERPNT.EXE`, `EXCEL.EXE` | よろしくお願いいたします, につきまして, いただけますか, です, ます, ご確認ください ... |
   | casual (くだけた) | `LINE.exe`, `Discord.exe` | だよ, じゃん, w, だね, 笑 ... |
   | instruction (指示文) | `claude.exe`, `ChatGPT.exe` | してください, 教えて, まとめて, 教えてください ... |
   | default (ふつう) | everything else, and browsers without a recognised tab | nothing extra |

   Executable names are matched case-insensitively. Browsers (chrome, msedge,
   firefox, brave, vivaldi, opera, arc, ...) cannot be told apart by the
   executable, so the default applies, except when the tab title has a known
   word: Gmail / Outlook / Slack / Teams / メール -> polite; Discord / LINE /
   Twitter / Instagram / TikTok -> casual; ChatGPT / Claude / Gemini / Copilot
   / Perplexity -> instruction (ASCII words match whole words only).
   After a sentence-final mark (。 ! ?) the closing phrases are used, otherwise
   the "continue the phrase" ones. A tone word typed in the last 20 characters
   is not offered again. Tables: `src/data/continuation/app_tone_apps.inc`,
   `app_tone_titles.inc`, `tone_words.inc`.

2. **Your own settings.** Create `app_tone_user.tsv` in the Mozc user profile
   folder (Windows: `%USERPROFILE%\AppData\LocalLow\Mozc`). It is re-read
   within a minute; delete the file to go back to the defaults. Tab separated,
   `#` starts a comment, your rows win over the built-in ones:
   ```
   # exe name <TAB> tone            (polite / casual / instruction / default,
   app	slack.exe	casual          #  or ていねい / くだけた / 指示 / ふつう)
   app	notepad.exe	ていねい
   # browser tab title keyword <TAB> tone
   title	cybozu	polite
   # extra word for a tone <TAB> score 1..99
   word	casual	それな	80
   ```

3. **Topic memory knows the application.** A committed text is remembered
   together with the executable name (nothing else). A topic from the same
   application counts 1.0, a topic from another application 0.6 (the 10-minute
   half-life, the 30-minute end, RAM only and "not in password fields" are
   unchanged). If either name is unknown the topic counts fully.

4. **Text around the cursor is context.** When the application exposes its
   text (`tip_surrounding_text`), the text before the cursor is used instead of
   only the last committed word: the next-word candidates fit a sentence even
   when the cursor was put in the middle of it, the content words of the
   sentence being written count as a topic (also for the small bonus while
   typing kana), and a word that already follows the cursor is not offered.
   These words are not stored. Applications without surrounding text behave as
   before.

5. **Field types.** No candidates are offered (and nothing is remembered) in
   password, number, telephone, e-mail address and URL fields (TSF
   InputScope). Fields marked private are not remembered either.

### Quieter, and in your hands (third round)
The research notes (`keyboard-psychology.md`) say: a list that is always there
costs attention, people want to be able to say "not this", and the IME must not
make everyone write the same way. What changed:

1. **On / off.** Setting `run_with_you_continuation` (config dialog, Dictionary
   tab, "sakiyomi（続きの予測）"; default on). Off means plain Mozkey: no
   continuation candidates, nothing remembered, no typing boost, and on Windows
   the zero-query suggestion is switched off as well. The setting is also the
   "pause" (switch it off, switch it on later).
2. **Only when confident.** A candidate after a known word needs a score of at
   least 0.5 (a table score of 20; topic-only suggestions keep their 0.35 bar).
   At most 3 candidates (was 4), and at most 1 tone ending (was 2). Words that
   are too short are not offered alone: one character, two characters without
   kanji (a reading of 2 or less, e.g. バス, あ), and particles (の, から,
   について ...). Phrases such as "の音楽" are fine. Tone endings from the
   curated table (です, だよ, w ...) are exempt.
3. **Remove it.** The usual "delete candidate from history" operation
   (Ctrl+Delete in the default keymaps) now also works on a continuation
   candidate: the word is added to `continuation_suppress.tsv` and is never
   offered again (one word per line; delete the line to get it back). It only
   touches words that were really offered a moment ago. Per application: put
   `off<TAB>notepad.exe` in `app_tone_user.tsv`; in that application nothing is
   offered, remembered or boosted. Pause: the setting above.
4. **Small implicit learning.** Right after a commit the offered words are
   remembered for ten minutes. If one of them is committed it gets weight +2
   (and counts as "a word you chose"). If they are not chosen, an "ignored in a
   row" counter grows per (word you just typed, offered word); from the 3rd
   time in a row the weight goes down by 1 each time, and at -2 or below the
   word is not offered after that word any more (4 times in a row). Choosing
   it once resets the counter. One weight unit is 0.1 score points, so
   learning moves the order slowly; nothing is learned in incognito mode,
   password / number / e-mail / URL fields, private fields, with history
   learning off or in an application that is turned off. The result is in
   `continuation_learned.tsv` in the user profile folder (human readable, see
   its header). **Reset: delete the file** (the IME notices within a minute),
   or use the button in the settings dialog, or
   `python3 -I tools/run_with_you/show_learned.py --reset learned`.
   **See what was learned:** `python3 -I tools/run_with_you/show_learned.py`
   prints the chosen words, the lowered ones, the removed ones, the apps that
   are off and the number of commits.
5. **Your words before the common ones.** Words from your personal table
   (`continuation_personal.tsv`) count x1.4, and words you have chosen as
   continuations get +0.1, so a lower-scored word of yours can pass a more
   common one.
6. **(Removed in the fourth round)** The first-category setting was deleted.
7. **Speed.** See "Speed" below.

### What it reads, what it keeps
- It reads only the sentence before the cursor (the application's surrounding
  text when it offers it, otherwise the last committed word), a few words after
  the cursor, the process name of the application, and the last 30 minutes of
  topics. It does not read other windows or other applications.
- The topics live in RAM only (half after 10 minutes, gone after 30). The
  browser tab title only picks a tone and is never stored.
- Nothing leaves the PC.
- What is saved to disk: `continuation_learned.tsv` (counters for words the IME
  itself offered, after known words of its tables, plus the number of commits),
  `continuation_suppress.tsv` (words you removed), and the files you make
  yourself (`app_tone_user.tsv`, `continuation_personal.tsv`; the latter is
  also written by "過去の文章を貼って覚えさせる…", see "Paste your own text"
  below). All are plain text in the Mozc user profile folder. Delete a file to
  reset it.
  The same text is in the settings dialog.
- Viewing "the current topic list" is not built (the topic memory is in the
  server process and there is no query message for it). Design note: add a
  `Output` debug field or a `SEND_COMMAND` that returns `TopicMemory::Topics`
  and show it in `show_learned.py`; keep it off by default because it would
  expose the topics to any local process that can talk to the server.

### Speed
`src/prediction/continuation_bench_test.cc` runs the whole cycle (display,
commit, typing boost) 3000 times with a heavy setup (300 personal rows per
table, 2000 learned rows, 1000 suppressed words, 200 application rows, six
topics, a 120-character context) and fails if the average is above 3 ms; the
numbers are printed as `RWY_BENCH` lines (and copied to the annotations of the
"Prediction tests (Linux)" run). Measured in CI, debug build (`-c dbg`, slower
than the shipped build): 
(run 46933527517, GitHub-hosted Ubuntu runner)

| Step | average | p99 | max |
|---|---|---|---|
| Zero-query display (`Decode`) | 1.54 ms | 2.99 ms | 4.01 ms |
| Typing boost (`TopicBoostWeights`, once per prediction while typing kana) | 1.12 ms | 1.43 ms | 2.04 ms |
| Display + commit (`Decode` + `RecordCommit`) | 1.47 ms | 2.93 ms | 3.20 ms |

This is with the heavy setup above, in a debug build; a normal user (no
300-row personal table) and the release build are faster. It is a few
milliseconds at most, but not "free": the typing boost runs on every prediction
while kana is typed. Caching the topic row lookups per commit would be the next
step if it ever feels slow.

### Gray text inside the input field (inline completion)
Built in the fourth round, stage 3 (see below).

### Personal level-up
```
python3 -I tools/run_with_you/levelup.py conversations.json --out ~/run_with_you_levelup
```
Reads only your own messages that look hand-typed, and writes
`continuation_personal.tsv`. Put it in the Mozc user profile folder (Windows:
`%USERPROFILE%\AppData\LocalLow\Mozc`); the IME reloads it within a minute and
adds its rows to the built-in tables. The script refuses to write inside a git
working tree and `.gitignore` blocks the usual file names. Do not commit
personal data. `--user-dictionary` also writes a Mozc dictionary import file
(needs `fugashi` and `unidic-lite` for the readings).

## Paste your own text (learn from day one)
Settings dialog, "sakiyomi" tab, button "過去の文章を貼って覚えさせる…". It
opens a window with a large text box: paste text you wrote yourself (chat
messages, mails, notes) and press "覚えさせる". sakiyomi then knows your
phrases and your word pairs from the first day instead of after weeks of
typing. Do not paste text that other people wrote.

What happens when you press the button:

1. **Phrases into Mozc's own user history.** The text is split into lines,
   then into phrases at 。．！？!?、，, and spaces. A phrase is kept when it
   has 2 to 40 characters, contains kana or kanji and starts with kana, kanji
   or a latin letter; pieces that look like an URL, an e-mail address or code
   are dropped. Each kanji / katakana word of 2 or more characters (the topic
   memory's word rule) is added once as well. Every entry is sent to the IME
   server with the existing `ADD_USER_HISTORY` command without a reading; the
   server finds the reading by reverse conversion and stores the entry as if
   it had been typed and committed. That is what makes the normal suggestions
   and the gray inline completion offer your phrases while you type. After the
   last entry the history file is written to disk (`SyncData`).
2. **Word pairs into your personal table.** The same pairs as
   `tools/run_with_you/levelup.py` builds (each line counts as one text, a
   pair needs 2 texts) are merged into `continuation_personal.tsv`: existing
   rows stay, the higher score wins, at most 8 words per key and 20,000 rows
   in all. The file is written to `.tmp` first and then renamed, and the IME
   reloads it within a minute.

The window then says how many phrases and word pairs it learned and empties
the text box.

What is stored where: the phrases go into Mozc's user history file (the same
file as everything you type), the word pairs into `continuation_personal.tsv`
in the Mozc user profile folder. **The pasted text itself is not stored**
anywhere, and nothing leaves the PC.

How to undo: the user history is cleared with "サジェスト" tab -> "全入力履歴を削除"
(Mozc's "Clear all history"; note that it clears everything typed, not only the
pasted phrases; "学習履歴のクリア" clears conversion learning, not these
suggestions). The word pairs: delete `continuation_personal.tsv` (this also
removes rows made by `levelup.py`).

Limits:
- At most 3,000 history entries per press (the rest of a long paste is not
  sent; the window says so). The user history keeps about 10,000 entries in
  all, so a very large paste can push out older typing history.
- Nothing is learned when history learning is off, when suggestions from
  history are off, or in incognito mode (the window says so).
- Readings come from reverse conversion, so an unusual name may be stored with
  a wrong reading (and then never offered for the reading you type).
- Cancel stops sending; the word pairs are then not written.

Tests: `src/prediction/personal_text_import_test.cc` (splitting, URL / code
dropping, rows, merging) and `PastedPhraseIsSuggestedWhileTyping` in
`src/session/run_with_you_session_test.cc` (an `ADD_USER_HISTORY` without a
reading, then typing "uchiawaseno" suggests the phrase). **Not verified on a
real PC:** the window itself (layout, progress dialog, the message texts) and
the speed of sending 3,000 entries over IPC.

## Fourth round (real-PC feedback on 67df257)

### Stage 1: bug fixes
1. **Continuation candidates after a commit did not appear.** Cause found in
   the code: with live conversion the commit goes through
   `Session::CommitStringDirectly`, which resets the converter, so there is no
   history, and the application's preceding text was read *before* the key
   that committed, so it did not contain the word just written. The zero-query
   decoder then had nothing to follow. Fix: `Session::just_committed_text_`
   (set in `CommitStringDirectly` and `CommitInternal`) is appended to the
   preceding text for the suggestion that follows the commit
   (`Session::Suggest`). The candidates appear by themselves after the commit;
   no key is needed.
   *Choosing:* Tab, Down and Enter are no longer bound while the list is shown
   (they go to the application as usual); typing a character simply replaces
   the list. Use **Ctrl+1 / Ctrl+2 / Ctrl+3** to take the 1st / 2nd / 3rd
   candidate (`ZeroQuerySuggestion` rows in `ms-ime.tsv`, `atok.tsv`,
   `kotoeri.tsv`; new commands `CommitSuggestion2/3`, `CommitFirstSuggestion`
   for the first). The keys act only while the list is shown.
2. **Language bar "x".** The "x" icon means "IME disabled" (no text field has
   the focus, `document_manager == nullptr`), as in MS-IME. The right-click
   menu used to be switched off in that state, and `TrackPopupMenu` used
   `GetFocus()` as owner, which is null when no window of the thread has the
   focus. Now: the menu is always available (input modes are grayed while
   disabled), a left click shows the menu while disabled, and the owner window
   falls back to the active / foreground window. New menu entries: "Run with
   you の設定", "コピー履歴", "自分の情報（メアドなど）", "単語登録" (the first
   three open the "sakiyomi" tab of the settings dialog:
   `mozc_tool --mode=config_dialog --config_tab=run_with_you`).
3. **First category removed** (setting, data, code, tests;
   `run_with_you_category` is a reserved proto field).
4. **Browser title keywords:** X / Twitter / Instagram / Threads / YouTube /
   TikTok / Discord / Facebook = casual; Slack / Teams / Outlook / Notion /
   Google Docs (ドキュメント, スプレッドシート) / Backlog / Chatwork = polite;
   Claude / ChatGPT / Gemini / Copilot = instruction; endings like "/ X" and
   Japanese spellings are included (`app_tone_titles.inc`). Keywords that start
   or end with a symbol are only boundary-checked on the other side.

**Stage 1 follow-up (the real cause, found while checking stage 1).** The fix
above was necessary but not enough: on Windows the request is a *desktop*
request (no mixed conversion), and the desktop prediction path
(`DictionaryPredictionAggregator::AggregateResultsForDesktop`) never called the
zero-query decoder at all - only the mobile path did. So the continuation
decoder was never reached on Windows, whatever was committed. Now:
- `AggregateResultsForDesktop` returns only the continuation candidates when
  nothing is typed and zero-query suggestion is on
  (`ZeroQueryDecoder::DecodeContinuationOnly`; the mobile suffix / number /
  weekday sources are not used on desktop, they would add "は", "の" noise),
  `DictionaryPredictor` keeps the decoder's order, and `Predictor` puts these
  first and fills the rest with the user history.
- A live-conversion commit (`CommitStringDirectly`) never reaches the
  converter's `Finish()`, so the topic memory and the chosen / ignored
  counters were not updated for the user's main way of typing. The session
  now calls `ContinuationDecoder::RecordDirectCommit` there (skipped when the
  same text was recorded less than 3 s ago by a path that does both).
- Proof in CI (Linux): `session/run_with_you_session_test.cc` runs the real
  session + converter with a desktop request: a converted commit
  ("サッカー" -> ボール / ゴール ...) and a direct live-conversion commit both
  return a SUGGESTION candidate window; switched off, nothing.
- Still only on a real PC: whether the TSF client draws the suggest window
  when there is no composition (same drawing code as the normal suggest
  window, position from the selection instead of the composition).

Known problems of stage 1 (not verified on a real PC): whether the suggest
window is drawn when there is no composition (the code path is the same one
that draws suggestions, but only compiled); Ctrl+1/2/3 can clash with
application shortcuts (browser tab switching) only while the list is visible.

### Stage 2: light helpers (each has its own setting, all in the "sakiyomi" tab)
Rule kept from the user's request: the live conversion and the Zenz correction
are not touched (defaults, delays, speed). Nothing below runs a model, and the
work is done at commit time or is a few table lookups; the only per-keystroke
cost is a hash lookup. Master switch `run_with_you_continuation` turns all of
it off.

| Feature | Where | Setting |
|---|---|---|
| Per-application learning of chosen candidates (live conversion included) | `rewriter/run_with_you_rewriter.cc` (`Rewrite` puts the learned one first, `Finish` learns), `prediction/personal_memory.{h,cc}` (`AppConversionMemory`), file `app_conversion_memory.tsv` | `run_with_you_app_learning` |
| English word candidate (`meeting`, `design`, `review`) | same rewriter, `EnglishWords` + `data/english/words.txt` (see "Typing slips and English words by the dictionary" at the end) | `run_with_you_english_candidates` |
| My information (`めあど`, `でんわ`, `じゅうしょ` ...) | `MyInfo`, file `my_info.tsv` (settings table writes it) | `run_with_you_my_info` |
| Copy history (RAM only; nothing is saved. Until round 15 the shelf's old blue pin also kept texts in `copy_pins.tsv`) | TIP reads the clipboard once per change (`tip_application_info.cc`, `Context.clipboard_text`), server `Session::IngestClipboardText`, candidates by the reading `こぴー` / `ぺーすと`, and one just-copied text after a commit (`ContinuationDecoder::CopiedTextSuggestion`) | `run_with_you_copy_history_size` (default 20, 0 = off) |

Details worth knowing
- **Learning only what the user changed.** The rewriter remembers the
  converter's own first choice for each (application, reading) at display time;
  `Finish` learns a commit only when the user's choice differs from it (a
  return to kana counts double). A result the user accepted is never learned,
  so unfixed text is exactly what the converter produced. A choice is applied
  after it was made twice (once for a return to kana); the latest habit wins
  (older choices halve). Browsers: the key is `chrome.exe#slack` when the tab
  title names a known site (title is compared only, never stored). Unknown
  sites share `chrome.exe`.
- **Not in** password / number / tel / e-mail / URL fields, private fields,
  incognito, history learning off. Max 3000 rows. Delete the file to forget.
- **Clipboard.** Excluded: clipboard formats `ExcludeClipboardContentFromMonitorProcessing`
  and `CanIncludeInClipboardHistory = 0` (set by password managers and
  Windows itself), texts over 500 UTF-16 units, private / password fields. The
  clipboard is read only on a key press and only when
  `GetClipboardSequenceNumber` changed; `OpenClipboard` is never waited for.
- **Learned notice ("覚えました：かのじょ → かのじょ（app）").** The logic is
  done and tested: `AppConversionMemory::Record` reports only the moment a
  choice becomes applicable (repeats are silent), the rewriter keeps the text
  (`RunWithYouRewriter::TakeLearnedNotice`, setting `run_with_you_learn_notice`,
  default on). **The on-screen display is not built.** Reason: the existing
  focus-free windows (`conversion_status_window`, mode indicator) draw only the
  input-mode icon and are driven by the TIP from mode-change events; showing
  arbitrary text there, or in the candidate window footer, needs a new field in
  the server output, a renderer command and layout code that cannot be tried
  without a real Windows PC, and a mistake would touch the typing path the user
  wants unchanged. Next step: add `Output.notice`, fill it from
  `TakeLearnedNotice()` in the session, and draw it in a new small
  `WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW` popup (like the mode indicator) that
  closes by timer after 1.5 s.
- **Number style (setting "数字の自動整形", plus separate rules for width and
  comma).** For a typed number the first candidate follows Japanese writing:
  one digit full-width (`1` → `１`), two or more half-width (`12`), thousands
  commas from four digits (`25000` → `25,000`). No comma for years (1900-2100),
  numbers starting with 0 (phones), after `〒`, `-`, `.`, `/`, `:`, `#`, `_` or a
  Latin letter (decimals, model numbers, URLs, codes). Mozc's own number
  rewriter candidates stay on the list; only the first one changes (the number
  stays first only as far as the converter's own order, nothing else is
  touched). Spreadsheets (`excel.exe`, `scalc.exe`...) default to no comma.
  Learning: when the user commits a different style than the one shown, three
  such corrections in one application flip that rule there (five at most; going
  back takes as many), saved in `number_style_learned.tsv` (delete to forget).
  The notice text is "覚えました：数字はカンマなし（app）". The settings dialog
  shows the learned styles per application; the learned style wins in that
  application, the check boxes are the base elsewhere. Digits are not put into
  the per-reading memory above. Try: type `25000` and Space in Notepad →
  `25,000`; in Excel → `25000`.
- **"もしかして" for typing slips (setting "打ち間違いのとき「もしかして」…").**
  (History: since 2026-12-23 there is no word list any more, see "Typing slips and English words by the dictionary" at
  the end.)
  Example: you meant `さいしょ` but typed `saiyop`; live conversion shows
  `再夜p` and the list gets `最初` (description "もしかして") right after the
  first candidate. **Nothing is replaced and the live conversion result is not
  changed**; at most 2 candidates. Slips that are tolerated: a neighbouring
  QWERTY key, one missing / extra letter, two swapped letters, a stray last
  letter (up to two such slips from 5 letters on); `sh/sy`, `chi/ti`, `tsu/tu`
  typings count as the same. It is offered only when the reading still has a
  Latin letter in it (an unfinished romaji like `p`), when you corrected the
  same slip before, or when the word already appears in the text before the
  cursor / the current topic - so ordinary typing is never decorated.
  Words come from a hand-made list of 244 common and lyric-like words
  (`data/continuation/typo_words.inc`); the Mozc dictionary is not searched
  (Mozc has no desktop typing-correction module to reuse). The check is a few
  thousand character comparisons, only after the commit-free Rewrite step.
  Learning: when you delete a slip, retype and commit a word of the list
  within 3 minutes, the pair (`saiyop` -> `最初`) is kept in `typo_learned.tsv`
  (only list words, max 500 pairs, delete to forget), shown first next time
  and the notice "覚えました：saiyop → 最初（打ち間違い）" is prepared once.
  Not covered: words outside the list, slips of more than two keystrokes.
- **Name shown in the typing-state indicator** (renderer status window and its
  preview in the settings) now reads "sakiyomi" instead of "Mozc"; the
  internal names (`kMozc`, `mozc_color`, process names) are unchanged.
- **Not built:** a viewer for the (RAM-only) copy history in the settings
  dialog; the dialog manages the pinned items. Type `こぴー` to see the list.
- Tests: `prediction/personal_memory_test.cc`, `rewriter/run_with_you_rewriter_test.cc`,
  `continuation_decoder_test.cc` (copied text), all in the Linux CI job.

### Stage 3: gray text inside the input field (inline completion)
> Round 10 replaced these rules: the gray text now shows only after a Space
> conversion, Enter commits both, typing anything drops it. See "Round 10" at
> the end. The rules below are history.

Setting: "打っている途中に、続きを入力欄の中に灰色で先出しする" (default on; since round 9 the heading is "グレーの文字"),
accept key: Enter (default) / Tab / → in the same tab. Field
`run_with_you_inline_completion`, `run_with_you_inline_accept_key`.

Rules (decided by the user) and where they are:
- Only while there is uncommitted text; never after a commit, so a chat
  application gets its Enter as before when nothing is being typed.
- Short: only the next word is gray, never the whole rest of the phrase
  (`NextInlineWord`). Word boundaries come from lining the suggestion's reading
  up with its shown value (`InlineWordStarts`): a kanji / katakana / latin run
  right after hiragana starts a new word, so "今日はいい天気です" after
  "きょうは" shows only "いい". The gray text ends at the first boundary that
  leaves at least 2 kana, and is at most 6 kana (`kInlineMaxShownChars`); a
  word longer than that is not cut, nothing is shown. When no boundary is known
  (the value is all hiragana, or does not line up) the gray text is cut at 6
  kana, never right before a small kana or "ー".
- Only after a pause in typing: new gray text appears when no key came for
  350 ms (`kInlinePauseMsec`), not on every key while typing fast. How: every
  key event that types something counts up a key number and notes the time
  (`Clock`, so tests can move it). When a new gray text could be shown but the
  last key was less than 350 ms ago, the output carries a second, separate
  delayed callback, `Output.inline_completion_callback`
  (`SessionCommand::REFRESH_INLINE_COMPLETION`, delay = what is left of the
  350 ms, at most one per key). The TIP posts it with its existing per-callback
  timers, independently of `Output.callback`, so the live conversion and Zenz
  callbacks keep exactly their own timing. When it comes back and no key came
  in between (same key number), the server sends the output that is on screen
  again (a stored copy; nothing is converted or predicted again) with the gray
  text. A refresh from an older key changes nothing on screen. Any other timer
  output (live conversion, Zenz) that comes 350 ms or more after the last key
  may also show it. The key event itself never shows new gray text (except
  right after Tab, below).
- Typing along the gray text: a matching character makes it shorter at once,
  in the same key event (no pause needed). A character that does not match
  removes it in that same key event, and it does not come back for that
  reading; a new gray text for what is typed now can only appear after the next
  pause. With romaji, an unfinished letter hides the gray text for that one key;
  the letter is checked against the next gray kana (its first letter: "t" for
  "て", "t"/"c" for "ち", a doubled consonant for "っ", `RomajiCouldStart`). A
  letter that cannot start it drops the gray text at once; otherwise it comes
  back, shorter, as soon as the kana is complete.
- Enter (accept key, default): all of the gray text is typed for you (one kana
  at a time through `Session::InsertCharacter`, as kana input would), so it
  becomes ordinary uncommitted text and live conversion / Zenz treat it as
  typed text. A second Enter commits as usual. The accept key → works the same
  way as before.
- Tab: only the next word of the gray text is typed in (up to its first word
  boundary; because the gray text is already one word, this is usually all of
  it). The next word of the same suggestion is then shown in gray at once,
  without waiting for a pause, so pressing Tab again walks the suggestion word
  by word; Enter takes what is gray. Tab works like this whatever the accept
  key setting is; with the setting "Tab", Tab is the one-word key and Enter
  keeps its normal meaning (commit).
- First Backspace: only the gray text goes (the typed text stays), and no
  gray text appears again until the next commit.
- Only when confident (`session/inline_completion.cc`,
  `PickInlineCompletion`): at least 3 typed kana (2 when the completion is
  from the user's own history), no unfinished romaji, a completion among the
  first 3 suggestions, the whole rest of the completion 2 to 10 kana, and when
  two suggestions disagree on the next two kana nothing is shown (unless the
  first is from the user's history).
- No extra work per keystroke: the gray text is taken from the suggestion
  that was computed anyway (the passive suggestion of live conversion is
  built on a cloned context; `NoteInlineCompletionSource` reads its reading).
  The pause refresh only re-sends a stored output; no thread, no busy loop.

Live conversion (decision recorded here): the gray text is a separate
trailing preedit segment (`Preedit.Segment.is_inline_completion`) added
*after* whatever the preedit shows - the live conversion result, a Zenz
correction or plain kana. The live conversion segments, their timing and the
Zenz requests are never changed; the gray text is re-attached to the delayed
live-conversion / Zenz outputs (timer commands) as long as the typed reading
still matches. It is not shown while a conversion / prediction candidate list
is open, when the cursor is not at the end, or for an explicit (Space)
conversion. The gray text is kana; after accepting, live conversion converts
it like typed text.

Windows client (`src/win32/tip`):
- The TIP announces `Capability.inline_completion`; other clients never get
  gray text.
- New display attribute `TipDisplayAttributeInlineCompletion` (system gray
  text, no underline; registered like the others, enumerated as the 5th).
- The cursor stays before the gray text (`Preedit.cursor` is unchanged).
- `Output.inline_completion_callback` (the pause refresh) is posted as one
  more delayed session command, in the key path (`OnOutputReceivedImpl`) and
  in the timer path (`AsyncSessionCommandEditSessionImpl`).
- When the application ends the composition itself (click elsewhere, focus
  change), TSF keeps the composition text in the document; the TIP removes
  the gray tail in `OnCompositionTerminated` (only if the range really ends
  with it, `Output.inline_completion`).
- The renderer windows (reading overlay, indicator) get the preedit without
  the gray text.

Hard parts / not verified on a real PC: how each application paints a
foreground-only display attribute (some ignore TSF colors and would show the
gray text in the normal color - Backspace still removes it); applications
that read the composition string while it is shown (autocomplete boxes,
IME-unaware controls) see the gray text as part of the composition; the
`OnCompositionTerminated` cleanup is only compiled. Tests:
`session/inline_completion_test.cc` (logic: word boundaries, the shorter
cut, romaji letters, keys) and `InlineCompletionSessionTest` in
`session/run_with_you_session_test.cc` (with a fake clock: no gray text while
typing, shown after the pause / by a late timer output, a stale refresh shows
nothing, typing along shortens it, a mismatch clears it in the same key, Tab
takes one word and keeps the rest gray, Enter takes all without committing,
Backspace removes only it, off by setting / without the client capability).
The Windows part of the pause (`PostInlineCompletionCallback` in
`win32/tip/tip_edit_session.cc`) is compiled only on Windows and not tested
here. The evaluation tool (`evaluation/sakiyomi`) sends the refresh after
every key, i.e. it measures the gray text the user would see when pausing at
that point.

### "覚えました" notice on screen
`Output.notice` carries the text prepared during the command
(`prediction::SetLearnedNotice` / `TakeLearnedNotice`, filled by the
rewriter's `Finish`). The renderer shows it in `NoticeWindow`
(`src/renderer/win32/notice_window.{h,cc}`: `WS_EX_NOACTIVATE |
WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW`, never takes the focus, above the text
line, hides itself after 1.5 s). The TIP clears the notice from its copy of
the last output after the first renderer update, so it is shown once.
Setting: "手直しを覚えたとき、短くお知らせする". Only compiled; the position comes
from the composition target / selection.

### Review of stages 1-3 (fourth round)
- Typing path: per keystroke the additions are a few hash / string
  operations (copy history change check in the TIP:
  `GetClipboardSequenceNumber`; rewriter: per-app lookup; typo check: at most
  244 bounded edit distances, only for 4-24 typed letters; gray text: a few
  string comparisons). Files are re-read at most once a minute; learned files
  are written at commit time at most once a minute.
- Conversion results: the defaults of live conversion and Zenz (delay,
  models, results) are unchanged. What can change the first candidate:
  a per-application choice the user made twice, the number style (stage 2,
  each switchable), never the typo suggestions (always after the first).
- Personal data on disk: only in the Mozc user profile folder
  (`SystemUtil::GetUserProfileDirectory()`): `continuation_learned.tsv`,
  `continuation_suppress.tsv`, `app_conversion_memory.tsv`,
  `number_style_learned.tsv`, `typo_learned.tsv`, `my_info.tsv`,
  `copy_shelf_pins.txt` + `copy_shelf_pins/` (the copy shelf's pinned cards,
  round 15), plus the files the user makes. The copy history and the
  topics are RAM only; browser titles are never stored.
- Fixed in the review: a copied text that looks like a password / key /
  token (`LooksLikeSecret`) is never offered by itself after a commit (it
  could otherwise appear in the candidate window on a shared screen); it is
  still listed when the user types "こぴー".

### Stage 4: rewrite menu, quick word register, removing a continuation, kana helpers
Each has its own setting where it changes typing (the "sakiyomi" tab). None of
them runs a model; the live conversion and the Zenz correction are untouched.

**1. Rewrite menu (`run_with_you_rewrite_menu`).** Select a sentence and press
the conversion key (Mozc's reconversion): the candidate window gets rewrite
candidates *in addition to* the usual ones. Rules: `rewriter/sentence_rewrite.{h,cc}`
(std only, unit tested in `sentence_rewrite_test.cc`), glue:
`AddRewriteMenu` in `rewriter/run_with_you_rewriter.cc` (it reads the selected
text from `Composer::source_text`, which `Session::ConvertReverse` sets).
- Styles: ていねいに (plain -> です・ます), くだけて (です・ます -> plain),
  短く (fillers, 冗長表現 such as ～することができます -> ～できます and
  `お忙しいところ恐れ入りますが` -> `恐れ入りますが`; never longer than the input),
  上司へ (polite + 謙譲 table: 拝見・伺う・申す・いたす・存じる・おります;
  when the sentence has an honorific subject such as 部長が / 先生は / お客様が
  the 尊敬 table is used instead: ご覧になる・おっしゃる・いらっしゃる・
  召し上がる・ご＋漢語＋になる; requests become ご確認ください /
  ～ていただけますでしょうか), 同僚へ (polite, keigo toned down), 後輩へ
  (plain with a soft ね / よ).
- The first candidate is the guessed addressee: words in the sentence (部長 ...
  -> 上司へ, さん -> 同僚へ, くん・ちゃん -> 後輩へ), the application's tone
  (polite -> ていねいに or 上司へ, casual -> くだけて, instruction -> 短く),
  business / casual words in the text or in the RAM topic memory, and whether
  the text is already polite. The description says why (`書き換え：上司へ
  （おすすめ・文中の「部長」）`).
- A sentence the rules do not understand is left as typed; a style that gives
  the same text is not offered. Only the last clause of a sentence is
  converted to the other register (the verbs of earlier clauses are not).
  Verb classification is a small rule set (godan / ichidan by the kana before
  る, explicit lists for ambiguous kanji verbs and past forms); unknown verbs
  are skipped, not guessed.
- One segment (a short selection): the rewrites are put before the usual
  candidates. Several segments (a sentence): the segments are merged into one
  so that a whole-sentence rewrite can be committed; the list is rewrites,
  the original text (`元の文`), and the converter's own result. **Limit:** for
  a sentence the per-segment candidates of the converter are not shown while
  a rewrite applies (Esc returns the original text). Turn the menu off in the
  settings if you reconvert whole sentences to fix one word. When no rule
  applies nothing is touched. Rewrite candidates are `NO_LEARNING`.
- AI hook: `rewrite::SetExternalProvider(std::shared_ptr<ExternalProvider>)`.
  The provider's suggestions are put before the rule-based ones; nothing is
  installed by default (stage 5 describes the plan).

**2. Quick word register.** Language bar menu "単語登録" now starts
`mozc_tool --mode=word_register_dialog --quick=true` (`RUN_WITH_YOU_QUICK_WORD`):
the existing word register dialog with only the reading and the word, the
button "登録", part of speech noun, first user dictionary. The detailed tool
is still the menu item "辞書ツール"; the keymap command `LaunchWordRegisterDialog`
(if bound) still opens the normal dialog.

**3. Remove a continuation from the keyboard.** While the "next word" list is
shown, **Ctrl+Delete** adds the *first* candidate to `continuation_suppress.tsv`
and the list is shown again without it (press again for the next one). New
command `SuppressFirstSuggestion` (`ZeroQuerySuggestion` rows in `ms-ime.tsv`,
`atok.tsv`, `kotoeri.tsv`; `Session::SuppressFirstSuggestion`). Only words
that were really offered lately are added. Test:
`RunWithYouSessionTest.SuppressFirstSuggestionRemovesItForGood`.

**4. Hiragana for auxiliary words (`run_with_you_kana_helpers`).** `いい` after
て / ても / で (ていい, てもいい), `ください` after て, and the formal nouns
こと / とき / ところ after a verb or adjective (する, した, ない, ...) get their
hiragana (the reading) as the **first conversion candidate** (rule:
`rewriter/kana_helpers.{h,cc}`; after a noun + の, 彼のこと, the kanji stays).
With live conversion on, the live result is the first candidate of the same
list, so the hiragana goes **second** there and the live output does not
change. The rule runs before the per-application learning, so a candidate the
user picks twice in an application wins from then on.

## Evaluation harness (fifth round, item 1)
Measure before changing anything. Files: `src/evaluation/sakiyomi/`.

| Part | File |
|---|---|
| Eval sentences (300 sentences in 60 short "conversations" of 5, written by hand for this project, BSD like the repo; work / daily topics, Slack / LINE / Outlook / Notepad tone) | `data/eval_conversations.txt` |
| Words, readings, romaji key groups (generated with fugashi + unidic-lite, committed) | `data/eval_set.tsv`, generator `make_eval_set.py` |
| Harness (real engine + session, OSS dictionary, desktop request, live conversion on, Zenz off because no llama-server runs in CI) | `sakiyomi_eval_main.cc`, target `//evaluation/sakiyomi:sakiyomi_eval` |
| Runs every configuration (one process each) and writes markdown | `run_eval.sh`, `make_report.py` |
| CI (every push, Linux, about 10 min with cache) | `.github/workflows/sakiyomi-eval.yaml`: report in the job summary and the artifact `sakiyomi-eval-report` |

Run it yourself (from `src/`, Linux):
```
bazelisk build -c opt //evaluation/sakiyomi:sakiyomi_eval
evaluation/sakiyomi/run_eval.sh report.md            # off cont all all_notopic
evaluation/sakiyomi/run_eval.sh report.md off all    # only some configurations
bazel-bin/evaluation/sakiyomi/sakiyomi_eval --eval_set=evaluation/sakiyomi/data/eval_set.tsv \
  --profile=$(mktemp -d) --config=all --pass=observe --limit=3 --verbose   # one run, every observation
```
The dictionary needs the "daily" UT files (`pwsh tools/dictionary/prepare_daily_dictionary.ps1`,
the CI job does this; if it cannot run, the job switches `data/dictionary_oss/BUILD.bazel`
to the checked-in UT sample and the report says `Dictionary: sample`).

What it does: every sentence of a conversation is typed in romaji key by key, in order
(the text so far is sent as `preceding_text`, the application as `application_exe_name`;
the topic memory is emptied at each new conversation). Each unit (a content word with its
particles / endings) is committed as the target text (live result, or the target from the
conversion list). Passes: **observe** (never takes anything: hit rates of the first 1 / 3
candidates after a commit and after 1, 2, 3, 4+ typed kana; gray text shown / correct;
latency of every `SendKey`), **take** (takes the longest correct candidate among the
first three as soon as one is offered, or accepts correct gray text with Enter:
keystroke saving rate), **chain** (types the first unit of each conversation, then takes
the first "next word" candidate 15 times and counts loops / repeats).
Configurations: `off` (plain Mozkey), `cont` (next word, no gray text), `all` (default),
`all_notopic` (topic memory emptied before every sentence). To add a feature to the
comparison: add a config name in `Evaluator::Init` (set its config / request fields),
a label in `NAMES` in `make_report.py`, and the name to the default list in `run_eval.sh`.

### Baseline (run 47299740706, GitHub-hosted Ubuntu, `-c opt`, daily dictionary)
300 sentences, 1405 units, 10651 romaji keys.

| configuration | after commit top-1 / top-3 % | 1 kana | 2 kana | 3 kana | gray shown (% of kana boundaries) | gray correct | KSR % | key median / p95 ms |
|---|---|---|---|---|---|---|---|---|
| off (plain Mozkey) | 0.0 / 0.0 | 8.1 / 15.9 | 20.8 / 29.0 | 37.0 / 45.3 | 0 | - | 3.6 | 0.08 / 0.69 |
| next word only | 7.0 / 7.4 | 8.4 / 16.8 | 21.3 / 28.8 | 36.8 / 45.3 | 0 | - | 6.6 | 0.08 / 0.85 |
| all on (default) | 7.0 / 7.4 | 7.9 / 17.3 | 21.2 / 29.0 | 37.0 / 45.3 | 1249 (22.5%) | 38.0% | 6.7 | 0.08 / 0.85 |
| all on, no topic memory | 6.9 / 7.4 | 8.3 / 17.6 | 21.4 / 28.6 | 36.9 / 45.3 | 1266 (22.8%) | 37.7% | 6.4 | 0.09 / 0.88 |

Reading the numbers:
- sakiyomi roughly doubles the keystroke saving (3.6% -> 6.7%), almost all of it from the
  "next word" list after a commit (about 335 picks). Hit rates while typing are Mozc's own
  suggestions and barely change.
- The topic memory adds little on this set (6.4 -> 6.7% KSR).
- The gray text is shown at 22.5% of kana boundaries but is right only 38% of the time; in
  the take pass it was accepted only twice because a correct suggestion usually came first.
- Latency: sakiyomi adds about 0.15 ms to the p95 of a key (0.69 -> 0.85 ms); the median is
  unchanged.
- **Chain check found loops.** Taking the first "next word" 15 times gives
  `よろしくお願いいたします|よろしくお願いいたします|につきまして|につきまして|いただけますか|...`
  (557 repeats in 750 steps; the tone endings repeat). The harness takes candidates with
  `SUBMIT_CANDIDATE` and sends the text *before* the commit as context, as a client does
  for the committing command; the "not again within 300 characters" rule apparently does
  not see the word just committed on that path (`Session::just_committed_text_` is set in
  `CommitStringDirectly` / `CommitInternal`). Not fixed yet; check on a real PC whether
  Ctrl+1/2/3 behaves the same.

## How to try it (Windows 10 1809 or later, x64)
1. Download the `Mozc64_x64.msi` artifact of the latest "CI for Windows" run and
   install it (it replaces Mozkey: the product identifiers are unchanged on
   purpose; only the shown name is "sakiyomi").
2. In Notepad, type "おざわけんじの" and convert to "小沢健二の", press Enter.
   The next candidates (アルバム, 音楽活動, 出演, シングル) should appear under
   the cursor. Ctrl+1 / Ctrl+2 / Ctrl+3 takes one; typing goes on as usual.
3. Type "サッカー" and commit, then type "きのうは" ... the topic words
   (ボール, ゴール) can show up; 10 minutes later they are weaker, after 30
   minutes they are gone.
4. Type "ぼ": "ボール" ranks a little higher right after a soccer commit.
5. Tone: in Slack (or Outlook / Teams / Word) type and commit "明日の会議の件",
   and look at the list that appears: polite endings such as
   "よろしくお願いいたします" and "につきまして" are on the list. Do the same
   in LINE or Discord: "だよ", "じゃん", "w" instead. In Claude / ChatGPT
   desktop: "教えて", "してください", "まとめて".
6. Edit the tone: put `app<TAB>slack.exe<TAB>casual` in `app_tone_user.tsv`
   (see above), wait a minute and Slack behaves like LINE.
7. Cursor in the middle: in Notepad write "サッカーの試合でゴールを決めた、"
   and commit some more text, then move the cursor back into that sentence and
   open the candidates: they follow the sentence, not only the last word.
8. In an e-mail address or URL field (for example the address bar of a
   browser) no continuation candidates appear.
9. Switch off: in the sakiyomi settings (Dictionary tab) untick "確定した
   あとに、続きの言葉を先に出す" and apply: after a commit nothing is offered.
10. Remove one candidate: while the list after a commit is shown press
    Ctrl+Delete: the first candidate is never offered again (stage 4). The
    words are in `continuation_suppress.tsv` (one word per line; delete a line
    to get it back).
11. One application off: `off<TAB>notepad.exe` in `app_tone_user.tsv`, wait a
    minute: Notepad shows no continuation candidates, other applications do.
12. Show what was learned: `python3 -I tools/run_with_you/show_learned.py`.
13. Rewrite menu: in Notepad type and commit "部長が資料を見ました。", select it
    and press the conversion key (Space on a selection, or the key bound to
    Reconvert): the first candidate is "部長が資料をご覧になりました。"
    (上司へ, おすすめ). Try "明日は行くよ。" (ていねいに: 行きますよ) and
    "ちょっと確認したいことがあります。" (短く).
14. Quick word register: language bar (bottom right) -> 単語登録: two boxes
    (word, reading) and 登録.
15. Hiragana helpers: type "たべてもいい" and convert: "食べてもいい" with the
    hiragana "いい" (with live conversion off it is first; with live
    conversion on it is the second candidate). "かくにんしてください" ->
    "確認してください".

## Known problems
- **Third round (settings, removal, learning) is not verified on a real
  Windows PC.** The Linux tests cover the logic and files; the settings dialog
  group, the Ctrl+Delete removal of a continuation candidate (it relies on the
  candidate being marked deletable and on the zero-query candidate window
  accepting the key; the keymap binds Ctrl+Delete in the Prediction state),
  and switching the zero-query suggestion on/off from the setting are only
  compiled. "Ignored" is counted when the next commit happens after the list
  was built, so a list that was built but not drawn also counts as ignored.
- The new settings take effect after "Apply" for the server; the files
  (`continuation_learned.tsv`, `continuation_suppress.tsv`, the `off` rows) are
  re-read about once a minute.
- **The application features were not tried on a real Windows PC either.**
  CI builds the installer and the Linux tests cover the logic (tone, topic
  memory per application, surrounding text, user file), but reading the
  executable name and the browser caption inside real applications is only
  compiled, not exercised. Sandboxed / UWP apps may report a host process
  (for example `ApplicationFrameHost.exe`), which gets the default tone.
- Browsers cannot be told apart by the executable name, so a web mail site is
  polite only if the tab title contains a known word (the title depends on the
  site and language). Use `title` rows in `app_tone_user.tsv` for others.
- The tone only reorders / adds endings in the "next word" list; it does not
  change kana conversion.
- **Not verified on a real Windows PC.** The build and the Linux unit tests pass
  in CI, but whether the candidate window is drawn in the "nothing typed yet"
  state, and whether Down / Tab / Enter behave well there, could not be tried.
  The zero-query path was made for Android; upstream notes a Windows problem in
  `Session::DoNothing` (b/8703702). To turn the feature off, remove the
  `#ifdef _WIN32` block in `session_handler.cc`.
- The data is Wikipedia-flavoured. Topic words are sometimes odd, and a chain of
  top candidates drifts away from the topic. Words missing from the 30,000-entry
  table get no topic effect. Only kanji / katakana / latin words are remembered.
- Candidates are not scored by a language model (the browser prototype used
  rinna GPT-2); only table scores are used.
- The display name changed but identifiers (CLSID, UpgradeCode, install
  folders) did not, so it cannot be installed next to Mozkey.
- The old test jobs of Mozkey (`bazelisk test ...`) and the ARM64 / universal
  builds are not run any more; the full workflow is kept in `workflows-disabled`.
  The earlier failures: `build_arm64_w2_predecessor` could not check out a
  commit that is not in this fork (`not our ref ...`); `test` / `test_arm64`
  ended with Bazel exit code 3 (some tests failed; logs could not be downloaded
  without a token, so the failing tests are unknown).

## Idea: a small language model for scoring (not implemented)
Mozkey already ships `llama-server` and the Zenz scorer (`src/zenz_scorer`,
`src/zenz/zenz_wire_protocol.h`: one request over a local socket to a localhost
llama-server). The same mechanism could rank the 4 candidates with a small
Japanese model (for example sarashina2.2-0.5b in GGUF): send "text before the
cursor + candidate" and read the log-probabilities from `/completion`, then add
`w * logprob` to the table score, asynchronously like Zenz live correction so
typing is never blocked, with a 100 ms budget and a fallback to the table score.
Costs: a second resident model (about 0.5 GB RAM) and a new request type in the
wire protocol and the installer. The browser prototype measured a gain mainly for
the 1st to 3rd typed kana (+10 to 13 points), almost none for "no kana typed".

## Stage 5: design notes (not implemented)
How sakiyomi could grow without giving up the rule that the plain IME is light
for everybody. Everything beyond tier (a) is optional, off unless the user turns
it on, and each tier can be removed without touching the lower ones.

### Three tiers
| Tier | What | Cost | Who gets it |
|---|---|---|---|
| (a) Basic | Tables and rules only: Mozc + Zenz as shipped by Mozkey, continuation tables, tone, stage 1-4 rules (this repository today) | a few ms per key, no extra RAM worth naming | everybody, default |
| (b) Small AI | A small model of **100M-150M parameters, int8, 50-150 MB on disk**, run through the `llama.cpp` that Mozkey already ships (`llama-server`, the Zenz scorer path). Jobs: (1) re-rank / veto the gray inline completion before it is shown, (2) re-rank the "next word" candidates, (3) later: second opinion for the rule-based rewrites. | 100-300 MB RAM while loaded, CPU only; asynchronous like Zenz live correction, 100 ms budget, a miss falls back to tier (a) | optional download from the settings; **stops by itself on a slow PC** |
| (c) Consult / high-quality rewriting | Two options, user picks one: (1) a **local larger model (1B-3B, int4/int8) when a usable GPU exists** (VRAM check at start; never loaded without a GPU unless the user insists); (2) a **server** (paid, opt-in) | GBs of RAM/VRAM, seconds per answer | explicit opt-in, per use |

Rules for tier (b):
- Never on the typing path: a request is sent after the typing pauses, the answer is applied only if the text before the cursor still matches (same stale-answer check as Zenz live correction).
- Self-stop: measure the time of the first requests (median of 20). If the median is above the budget (for example 150 ms for a gray-text decision), or the battery saver / low-power mode is on, or free RAM is below a threshold, switch the tier off and show one notice ("小さなAIを止めました。設定でもう一度オンにできます"). Re-check only when the user asks.
- One resident model only. The model file lives in the user profile folder and is deleted with one button. Download is explicit, with size and source shown first.
- Where it plugs in: `rewrite::ExternalProvider` (stage 4) for rewrites, the `PickInlineCompletion` input (stage 3) for gray text, `ContinuationDecoder` scores for next words (the "Idea: a small language model for scoring" section above has the wire-protocol sketch: one request over the local socket, log-probabilities from `/completion`).

Tier (c), server option:
- Only the text the user selected for the consult (for example the sentence in the rewrite menu) is sent, **after a visible confirmation that shows exactly what will be sent and where**. Ordinary typing, the topic memory, the clipboard history, application names and window titles are never sent.
- No account data in the IME: a plain HTTPS request with a per-install random key (stored in the profile folder, deletable) or the user's own API key. Billing is on the server side, the IME only shows the remaining quota it is told.
- Off by default, no background requests, no retries after a failure ("確認できませんでした"), proxy-friendly (system proxy settings), timeouts of a few seconds.
- The same `ExternalProvider` interface is used, so the menu does not care whether the answer came from rules, a local model or the server. A result from the server is marked in the description ("書き換え：上司へ（サーバー）").

### Talk to it by voice (idea)
Local transcription with `whisper.cpp` (a small multilingual model, 75-150 MB; on CPU the `base` or `small` model is enough for short Japanese utterances). Flow: hold a key, speak ("部長に、明日の会議は欠席しますと丁寧に伝えて"), the text is transcribed on the PC, a tier (c) consult turns it into a draft that appears as candidates in the rewrite menu, and nothing is typed into the application until the user chooses one. Audio is never written to disk and never leaves the PC; only the transcribed text may go to tier (c)(2) after the same confirmation. The microphone is opened only while the key is held, with a visible indicator. Not planned before tier (b) works well.

### Privacy boundary
| | Reads | Keeps | Sends |
|---|---|---|---|
| (a) Basic (today) | Text the IME itself receives; sentence before the cursor and a few words after (when the application offers them); executable name; browser tab title (only to pick a tone); clipboard text when the sequence number changed (not password-manager / excluded formats, <= 500 units) | RAM: topics (half after 10 min, gone after 30), copy history. Disk (user profile folder only): learned counters, suppress list, per-application choices, number style, typo pairs, my information, pinned copies, files the user made | Nothing |
| Rewrite menu (stage 4) | The selected text (only when the user reconverts) | Nothing (candidates are `NO_LEARNING`) | Nothing |
| (b) Small AI | Same text as (a) for the decision it makes; no extra sources | Model file; nothing about the text | Nothing (local) |
| (c)(1) Local large model | The selected text / the consult question | Nothing | Nothing (local) |
| (c)(2) Server | The text the user chose to send | Nothing in the IME; the server's policy is stated in the confirmation | Only that text and the random install key; never typing, clipboard history, window titles, application names |
| Update check (stage 6) | Nothing from the user | Nothing | One GET to `api.github.com` (the version question), only when the menu item is pressed |
| Voice (idea) | Microphone while the key is held | No audio on disk | Nothing (local); transcribed text only through (c)(2) with confirmation |

Never read, in any tier: other windows, other processes' text, password / number / telephone / e-mail / URL fields (TSF InputScope), private (incognito) fields.

### What is still open
Needs a real Windows PC (everything in stages 1-4 is compiled and unit-tested on Linux, not exercised):
1. The suggest window with no composition (stage 1): whether it is drawn, its position, Ctrl+1/2/3 and Ctrl+Delete.
2. Gray inline completion (stage 3): how each application paints the display attribute; applications that read the composition string; the `OnCompositionTerminated` cleanup.
3. The "覚えました" notice window (position, 1.5 s timer).
4. Browser tab-title tone and executable name in real applications (UWP host process names).
5. Rewrite menu: that the TSF reconversion of a selection reaches `Session::ConvertReverse`, that the merged sentence segment commits cleanly, that Esc returns the original text, and the quality of the rule-based rewrites on real sentences.
6. Quick word register: that the hidden controls leave a sensible window, and that the server reloads the dictionary.
7. Ctrl+Delete on the zero-query list (stage 4) and Ctrl+Delete in the Prediction state.
8. Hiragana helpers: the segmentation Mozc really produces for "たべてもいい", "ことが", "ときは" (the rule looks at the reading of a segment plus the previous segment's top candidate).
9. Update check and installer launch (stage 6): proxy behaviour, SmartScreen / UAC prompts, the msiexec upgrade of the same product code.
10. Speed on a slow PC; memory with tier (b) (not built).

Known problems / limits:
- The rewrite rules are not a language model. Only the last clause of a sentence is changed to the other register, verbs they do not know are skipped, and a few forms (a past tense with an unlisted kanji verb, `てる`) are left alone. The 上司へ style does not know who the subject is except for the honorific words listed in the code.
- A merged sentence loses the converter's per-segment candidates while a rewrite applies (see stage 4).
- Hiragana helpers look only at one segment and its neighbour; compound uses (こと inside a longer phrase) are not seen.
- The data tables are Wikipedia-flavoured (see above); the Linux CI proves logic, not feel.

## Stage 6: updating without a developer
**Releases.** When the Windows CI `build_x64` job succeeds on `main`, the
`release` job (`.github/workflows/windows.yaml`, `permissions: contents: write`,
the workflow's own `GITHUB_TOKEN`) creates a GitHub release named
`sakiyomi <id>` with the tag `build-<id>` and one asset `sakiyomi.msi`. The id
is `YYYYMMDD-HHMM-<short sha>` (UTC), computed in the build job and written into
`src/base/sakiyomi_build_id.inc` before the build, so the same id is in the
binary and in the tag. The newest 10 builds are kept; older ones and their tags
are removed. Download without logging in:
- latest page: https://github.com/riririyo/run-with-you-ime/releases/latest
- direct file: https://github.com/riririyo/run-with-you-ime/releases/latest/download/sakiyomi.msi

**"更新を確認" (language bar menu, bottom right; since round 9 also a button
on the settings dialog's sakiyomi tab).** Pressing it runs
`mozc_tool --mode=update_check` (`gui/tool/sakiyomi_update_win.cc`; since
round 9 every step is shown in one small Qt window, see "Round 9: update
guidance"). **It never checks by itself.** What happens:
1. One unauthenticated `GET https://api.github.com/repositories/<number>/releases/latest`
   (since mio; see "Updates across the move and a later rename")
   (system proxy settings, 10 s timeouts). Only the version question is sent;
   no text, no settings, no window titles. If it fails (no network, proxy,
   rate limit, anything): "確認できませんでした" and it ends.
2. The tag is compared with the embedded build id (`IsNewer` in
   `base/sakiyomi_update.cc`; a developer build, id `dev`, counts as older than
   every release). Not newer: "いま入っている版が最新です。"
3. Newer: "新しい版があります。" with "今の版 → 新しい版". "ダウンロードして入れる":
   the msi is downloaded to `%TEMP%\sakiyomi-update\sakiyomi.msi` (only from
   the release that this answer names, `IsTrustedRelease`; at most 400 MB), the size and the SHA-256 are
   checked when GitHub gave them, then (after "インストールを始める") sakiyomi's
   programs are stopped and msiexec runs without its own window, elevated.
   "閉じる": nothing is downloaded. (Before round 9: a yes/no message box and
   the standard installer window.)
The logic that can be tested without Windows (build id parsing, the version
comparison, reading the GitHub JSON, the URL check) is in `base/sakiyomi_update.{h,cc}`
with `base/sakiyomi_update_test.cc`. The WinHTTP / msiexec part is compiled in
CI but not exercised there.

**How to update by hand.** Open the latest page above, download `sakiyomi.msi`,
run it. Or use the language bar menu "更新を確認". Settings and learned data
live in the user profile folder and are kept (the product identifiers are the
same, so the msi upgrades in place). Normally no restart is needed; see
"Updating without a restart" below for which applications use the new version
and when.

## Updating without a restart
**Why a restart was asked for.** Every application with a text field loads the
input method DLL (`mozc_tip64.dll`, and `mozc_tip32.dll` in 32-bit
applications). The msi used to install these files directly in the install
folder, so an update had to overwrite files that were in use, and Windows asked
for a restart.

**What changed.** The msi (`win32/installer/installer_oss_64bit.wxs`, x64 build)
now puts the two DLLs in a staging folder, `<install folder>\tip\mozc_tip64.dll`
and `<install folder>\tip\mozc_tip32.dll`. Nothing ever loads these, so the msi
can always replace them. At install time the `RegisterTIP` custom action
(`win32/custom_action/custom_action.cc`) copies each one to a new name in the
install folder itself, `mozc_tip64_<16 hex digits>.dll` and
`mozc_tip32_<16 hex digits>.dll` (the hex is a time stamp, made unique), gives
the copy the permission that sandboxed (AppContainer) applications need, and
registers that copy as the input method. The rest of the install folder is
unchanged.
- Applications that are already open keep the version they loaded until they
  are closed and opened again. Newly opened applications get the new version.
- After a successful install, the `CleanupOldTipFiles` action deletes the older
  copies. A copy that an application still has loaded is marked to be deleted
  at the next reboot instead; Windows Installer is not told about it, so there
  is no restart prompt. The old files simply disappear at some later restart.
- On a real uninstall (not an upgrade) the `RemoveVersionedTipFiles` action
  removes all copies the same way.
The file name rules (making a versioned name, recognising one, choosing which
to delete) are in `base/sakiyomi_tip_files.{h,cc}` with
`base/sakiyomi_tip_files_test.cc`, run in the Linux CI.

**The first update still needs one restart.** A build made before this change
installed `mozc_tip64.dll` directly in the install folder, and its msi owns that
file. Removing it during the upgrade still asks for a restart once. Updates
after that do not.

**Not verified on a real PC yet** (needs Windows): the copy and registration in
the custom action, AppContainer applications (for example Store apps) loading
the copy, and the cleanup after the install. The universal (ARM64) installer
keeps the old layout.

## Sixth round (chain fix, Zenz topic, scrolling)

Eval (run 47315238430, same harness; "all on" vs plain Mozkey): after-commit
top-1 / top-3 7.0 / 7.4, KSR 6.4 % (plain 3.5 %), gray text correct 37 %, key
p95 1.23 ms (plain 0.96 ms in the same run; the baseline run had 0.85 vs 0.69,
so the runners differ between days and the sakiyomi overhead is about 0.2-0.3
ms at p95 in both).

### A. Chain loop (fixed)
Taking the first next-word candidate again and again looped
(よろしくお願いいたします|につきまして|いただけますか|...; 557 repeats in 750
steps in the baseline, 432 in 638 after the first fix attempt, **0 in 350**
now). Causes: (1) the taken / clicked suggestion paths
(`CommitSuggestionAt`, `CommitCandidate`) did not tell the next suggestion what
was just committed (`Session::RememberJustCommittedFromConverter`); (2) tone
phrases only had a 20-character repeat window. Fix: a *chain* of candidates
taken from the list with nothing typed (`ContinuationDecoder::TakeChain`, RAM,
ends on any other commit or after 120 s) - a word in the chain is never offered
again, also not from the user history (`predictor.cc`). Typed text keeps the
old windows, so legitimate repeats (a closing phrase in every message) are
unchanged. Left: 37 "already in text" cases in the chain check, a phrase
offered inside an earlier one (お願いいたします after よろしくお願いいたします).

### B. Zenz gets the topic
Setting `run_with_you_zenz_topic` (default on; checkbox in the sakiyomi tab;
also off with the master switch). The words of the topic memory (RAM, 30
minutes, not from password / number / telephone / private / non-prose fields or
applications that are off) go into the Zenz "topic" condition when you have not
set `zenz_live_correction_topic` yourself: at most 4 words, 20 characters, words
longer than 8 characters or already in the left context are skipped
(`session/zenz_topic_hint.{h,cc}`, hook in `MaybeScheduleZenzLiveCorrection`).
The topic comes after the left context in the prompt, so the left-context prefix
stays cacheable; the extra cost for the model is at most about 20 tokens.
Prompt building costs microseconds (`RWY_BENCH zenz_topic_prompt` in the
"Prediction tests" log). **The harness cannot run Zenz (no llama-server in
CI), so the effect on homophone choice is not measured; only the unit tests
and the timing test ran.** Turn it off in the settings if Zenz picks odd
homophones.

Since the topic-context branch Zenz gets up to 48 characters of left context
(config `run_with_you_zenz_left_context_chars`, default 48, at most
200 - 2 x reading chars so the prompt fits the 256-token window; 24 before):
the field text first, and when the field gives less, the newest text typed in
the same application within 30 minutes (モジレコ on only, same privacy rules as
the converter) goes in front of it. Words from モジレコ also join the topic
words of the hint. Latency: see the zenz report ("Zenz left context"). On the
2-CPU CI runner (180 ms timeout) 24 chars took median 77 / p95 92 ms, 48 chars
113 / 130 ms with 2 timeouts in 418, and 100 chars 154 / 175 ms with 15
timeouts and no better accuracy than 48, so the default is 48. The homophone
step itself still reads the longer モジレコ window (see below).

### C. Scrolling the candidates
- Mouse wheel over the candidate window (renderer `WM_MOUSEWHEEL` ->
  `SCROLL_SUGGESTION_NEXT/PREV` session commands, passed through the renderer
  server and the TIP like click commands): in a conversion list it uses the
  existing next / previous page; in the "next word" list shown after a commit it
  shows the next / previous three words (`Session::ScrollZeroQuerySuggestion`,
  decoder `offset`). Ctrl+1/2/3 act on the page shown.
- Keys: **Alt+Down / Alt+Up** while the "next word" list is shown
  (`ZeroQuerySuggestion` rows, commands `ScrollSuggestionNext/Prev`). Plain
  arrow keys and Page keys are deliberately *not* taken: right after every
  commit they would stop working in the application. While typing, Down
  (`PredictAndConvert`) and the Page keys in the conversion list already show
  more, as in Mozc. Enter (gray text) and the first Backspace are unchanged.
- Not verified on a real PC: that Windows delivers the wheel to the renderer
  window (it should with "scroll inactive windows when hovering", the default).

### D. Small AI tier (built, opt-in, off by default)
Model: llm-jp/llm-jp-3-150m (Apache-2.0, unmodified) as Q4_K_M, 103,276,768
bytes, made by `tools/run_with_you/make_small_lm_gguf.py` (llama.cpp cannot
read its Unigram `tokenizer.json`, so a sentencepiece `tokenizer.model` is
written from the same pieces first). The msi does not contain it.

Measured on the 2-CPU dev machine: prompt of 48 tokens 27 ms, 4 ms per
generated token, one request (11 + 8 tokens) 60 ms, three candidates 96 ms
median / 126 ms p95.

How it works (design (b): improve the candidates and the gray text at the 1st
to 3rd typed kana, no push path):
- `prediction/small_lm.{h,cc}`: one background worker. `Decode` asks for the
  continuation of the text before the cursor when the list after a commit is
  built (priming), and again when typing pauses; the answer is cached by the
  last 120 characters of the text. At the next key the cache is read; if the
  answer is not there yet the key simply goes on without it. A candidate that
  is a prefix of the model's continuation gets a cost bonus of up to 300
  (`DictionaryPredictor::MaybeBoostSmallLmCandidates`). The chain / repeat
  rules (A) apply to the model's words too. Nothing waits for the model.
- Windows: `session/small_lm_pipe_backend.{h,cc}` talks to a second
  `mozc_zenz_scorer.exe --small-lm` (own pipe, own mutex, own model path) over
  the same wire protocol as Zenz (`zenz_wire_protocol.h`). It is started only
  when the setting is on and the model file exists.
- Self-test: the first 20 requests are timed; if the median is above 150 ms
  the feature switches itself off. Failures before the first answer do not
  count. Status is written to `<profile>/small_lm/status.txt`.
- No text is sent anywhere: the model runs on the PC (127.0.0.1 only).

How to turn it on (owner): settings dialog, "sakiyomi" tab, "small AI"
checkbox; press the download button (fetches
`https://github.com/riririyo/run-with-you-ime/releases/download/small-lm-v1/llm-jp-3-150m-Q4_K_M.gguf`
and checks SHA-256
`64a2504b178000bdaa39217c35c583c5fd225387da2780dc6532771771119706`
before using it). Or the tray menu item "small AI (prediction) on/off". The
tag `small-lm-v1` is **not published yet** (creating it was refused with 403):
upload `llm-jp-3-150m-Q4_K_M.gguf` by hand (release notes draft in
`/tmp/relnotes.md` on the dev machine). Until then the download button reports
"not available" and the eval job builds the model from the original instead.

Evaluation (300 sentences, 1405 units; one run each in GitHub Actions, run
47361736451; between two runs of the same configuration the numbers move by
about +-0.4 points, so differences below that are noise):

| configuration | after commit top-1/3 | 1 kana top-1/3 | 2 kana | 3 kana | KSR % |
|---|---|---|---|---|---|
| off | 0 / 0 | 7.7 / 16.1 | 21.2 / 28.7 | 36.8 / 45.3 | 3.5 |
| all on (default) | 7.0 / 7.4 | 8.1 / 17.1 | 21.4 / 28.5 | 36.6 / 45.2 | 6.8 |
| all on + small AI | 7.0 / 7.4 | 7.5 / 16.2 | 20.8 / 27.9 | 36.5 / 45.1 | 6.7 |

**Result: in this harness the small model brings no measurable gain** (hit
rates and KSR are inside the noise; key latency median 0.15 ms, p95 1.29 ms,
the model runs in the background). The harness asks the model synchronously
and counts only exact next-word matches, so a real PC with a person typing may
differ, but there is no evidence yet to switch it on by default. It stays an
opt-in experiment; the harness step (`all_ai`) is ready to re-measure.

Known risks (not verified on a real PC): compatibility of the llama-server
that `mozc_zenz_scorer` starts with this GGUF (the CI uses a current
llama.cpp, the shipped one may be older); behaviour of the second pipe server
next to Zenz on a real machine; the download button's WinHTTP path.

### E. Update check and download: why it failed
`sakiyomi_update_win.cc`: `HttpGet` now reports which WinHTTP call failed (or
the HTTP status) in the dialog text, retries once with
`WINHTTP_ACCESS_TYPE_DEFAULT_PROXY` when the automatic-proxy attempt fails,
and enables TLS 1.2 / 1.3 explicitly (`WINHTTP_OPTION_SECURE_PROTOCOLS`). The
model download uses the same function. Not yet confirmed on the owner's PC.

### E2. Update check on a PC where WinHTTP cannot connect
Owner's PC: "WinHttpSendRequest 12029" (cannot connect) with the automatic and
the default proxy while the browser works. The request now has a third try with
the proxy of the user's Internet options (`WinHttpGetIEProxyConfigForCurrentUser`:
manual proxy, or the PAC script via `WinHttpGetProxyForUrl`), and a failure
dialog offers "はい＝ブラウザで開く" (the releases page, via ShellExecute) next
to the detail line (all three attempts are listed). (Round 9: the update
window offers a "ブラウザで開く" button instead, not when offline, and the
detail line is under "詳しく".) The About dialog now says
sakiyomi, the version, the build id and "Mozkey / Mozc をもとにしています"; the
licence link and copyright lines are unchanged. "Mozkey" no longer appears as the
product in user-visible text: About dialog (title, name, one small line "本ソフトは
Mozc / Mozkey（BSD-3）をもとにしています"), `GuiUtil::ProductName()` (window titles of the
tools), settings dialog messages, roman-table editor texts, external dictionary
dialog, dictionary tool messages, dictionary cost dialog, the file-properties
product name, and the credits page title (copyright texts kept). Internal
identifiers (CLSID, UpgradeCode, profile folder, exe names, registry keys) are
unchanged.

### F. Owner feedback after D
- Right-click on a candidate (conversion list, suggestions, next-word list):
  menu "この候補を出さない" (next to "先頭に固定" in the conversion list).
  History items are deleted from the history; default dictionary words get a
  suppression entry (抑制単語) in the user dictionary for that reading, so they
  show up in the word list (user dictionary tool), where deleting the entry
  brings the word back; words of the next-word list go to the continuation
  suppression list (not in the word list; they live in
  `<profile>/continuation` data). The notice "出さないようにしました：<word>"
  is shown. Ctrl+Delete does the same for conversion / prediction candidates
  and for the first next-word candidate (it already suppressed default words;
  it now also shows the notice). Left-click is unchanged. New session command
  `SUPPRESS_CANDIDATE` (id + the word the user saw; refused when it does not
  match).
- Vulgar / slang words: "まんこ" had only kanji entries (漫湖, 万子, ...), so
  live conversion picked an unrelated one. `data/dictionary_manual/
  general_override.txt` now has kana / katakana entries (まんこ, おまんこ,
  ちんこ, ちんぽこ, おちんちん, おちんぽ, うんち) with lower cost than the rare
  kanji. mozc's suggestion filter is applied only to SUGGESTION / PREDICTION
  requests (exactly the reading typed is exempt in PREDICTION), never to
  conversion, so the same words were added to
  `data/dictionary_oss/suggestion_filter.txt` to keep them out of unasked
  popups; the next-word list and gray text skip them via
  `ContinuationUser::IsVulgar`. The harness (`--pass=words`) types seven such
  words: live conversion and the first conversion candidate are the kana form
  and nothing shows before the last key (7 of 7 ok). F6 -> 覚えました uses the
  generic rewriter path and is not word specific; not exercised on a PC.
- Candidate window width: on Windows the table layout keeps a minimum width
  (8 full-width characters) and, within one composition (updates less than 2 s
  apart), only grows.
- 5 suggestions by default on Windows (`suggestions_size`, stored choices are
  kept; settings spin box 1-9, so 3 / 5 / 9 work). The next-word list follows
  the setting, mouse-wheel / Alt+Down paging pages by what is shown, and
  Ctrl+4 ... Ctrl+9 take the 4th ... 9th (Ctrl+1-3 as before). Harness
  (`all_s5`): top-5 is reported; at 1 kana top-1/3/5 = 8.2 / 17.2 / 22.3
  (3 shown: 8.1 / 17.1), KSR 6.5 against 6.8 (noise; picks at rank 4-5 are only
  taken when they save more keys than the walk costs).

## Quality round: conversion accuracy, personal learning, data (branch sakiyomi-quality)

### A. Kana -> kanji accuracy in the harness (Zenz off)
New pass `--pass=conv` of `sakiyomi_eval` (run by `run_eval.sh`, table "Kana to kanji
accuracy" in the report). Every case is typed in romaji into a fresh session (history
learning read-only, so cases do not influence each other) and converted with Space; the
first candidate of every segment is joined. Reported: exact match of the whole
sentence, character error rate (CER, edit distance / reference length), exact match
of the live conversion, Space latency, per category, and the list of failures
(expected -> got) in the report.

| Set | Where | License |
|---|---|---|
| own (about 420 hand-written cases: surnames, surnames in sentences, name vs word, slang, recent words, chat phrases, homophones, work, daily, grammar, katakana, numbers, place names) | `data/conv_cases.txt` -> `data/conv_set.tsv` (`make_conv_set.py own`) | written for this project, BSD like the repo |
| AJIMEE-Bench (azooKey, 200 items, 174 typeable) | cloned in CI by the eval workflow, converted with `make_conv_set.py ajimee`, never stored in the repo | **CC BY-SA 3.0** (derived from the JWTD v2 Wikipedia typo data). Measurement only; not used to build any shipped data and not used to tune anything |

Zenz on vs off: **not done in CI.** The Linux Zenz path is documented as experimental
(`src/unix/zenz_runtime/README.md`: patched llama.cpp v0.7.0 + tokenizer patch + launcher
not validated); building it blind in CI is a gamble, so the harness stays Zenz-off.

### B. Personal learning mode in the harness
`--measure=odd --warmup=none|even|same --tag=...` (run by `run_eval.sh`, table "With
personal learning on"): the odd-numbered conversations (30 of 60) are measured (a) cold,
(b) after the even-numbered ones were typed first (same kinds of people / apps / topics,
other sentences: "after a few days of use"), (c) after the measured ones were typed once
(an upper bound: repeating yourself). Warm-up uses the same take policy and is not
counted. Caveat: "conv ok" counts only units that were typed (units taken from a
suggestion are not counted), so it is not comparable between rows where many units
were taken.

### C. Conversion data and ranking

Generated collocation pairs (from the license-clean corpus, `tools/dictionary/gen_collocations.py`) were appended to `collocation.txt`. Zenz off, own set: 85.2% -> 92.4% exact, CER 2.3 -> 1.6 (the own set is self-written, so optimistic). AJIMEE (CI-only) unchanged at 54.0% exact / CER 5.1: the remaining AJIMEE errors are mostly homophones that need real context (Zenz or a bigger model), not data tweaks. Still weak in the own set: names in sentences (name_sentence 77.8%), numbers (76.9%).

### Live conversion confidence rule (display only)

`run_with_you_live_confidence` (config, 0 = off, 1 careful, 2, 3 strong). Only live conversion is touched (`live_preferences`); Space conversion keeps every kanji candidate. Measured live exact (own / gibberish / AJIMEE): off 92.4 / 82.5 / 54.0; level 1 91.4 / 82.5 / 48.9; level 2 89.3 / 82.5 / 44.3; level 3 85.2 / 86.0 / 40.2. Space-conversion accuracy is identical in all levels, speed unchanged. Result: it costs correct live conversions on normal text and fixes little gibberish, so the default stays OFF (0). The code and setting remain for later tuning.

### D. License-clean continuation tables

The Wikipedia-derived (CC BY-SA) tables are replaced by tables generated from `src/data/continuation/corpus/` (own text BSD plus Tatoeba CC BY 2.0 FR, offensive words blocklisted, overlap with the eval set checked by `tools/run_with_you/check_overlap`). 4,243 assoc / 3,395 flow entries. Harness (all on): after-commit top-1/3 6.4 / 8.0 (before: tone words only, ~same), gray correct 37.5%, KSR 5.6, chain check 0 loops. Static tables add roughly 1%; most hits come from tone words and personal learning. Unit tests no longer depend on the generated tables (`SetBuiltInRowsForTest`).

### Not done

Zenz-on in CI: the Linux Zenz runtime is experimental, so no Zenz CI config.

## Conservative automatic typo correction

While typing hiragana, an obvious slip in a long, very common phrase is
corrected (substitution, transposition, one letter dropped or added,
including dakuten slips). It applies only when the typed reading is exactly
one slip away from one of a short curated list of phrases, is at least 7
characters long, and the last two characters are already right (so a
half-typed longer phrase is left alone). Names, katakana, English and
anything else are never touched.

- A notice says what was fixed ("直しました：A → B（Backspaceで元に戻す）").
  A toast is used instead of a highlight of the corrected part.
- One Backspace right after the fix restores exactly what was typed, and
  that pair is remembered (`typo_fix_rejected.tsv`) and never fixed again;
  the notice "次からこの直し方はしません" appears.
- Setting: config dialog checkbox (`run_with_you_typo_fix`, default on).
- Code: `TypoFix` in `prediction/personal_memory.*`, hooks in
  `session/session.cc` (`MaybeApplyTypoFix`, `MaybeRestoreTypoFix`).
- Eval (`--pass=typo`, 300 sentences): 17 of 20 typed typos fixed, 0 wrong
  fixes, 0 false corrections on the 300 clean sentences. The 3 misses are by
  design (typo in the last two characters, or a phrase ending in "ん").

## Japanese candidate for romaji typed in alphanumeric mode

When composing in alphanumeric mode (Shift-started English, or half/full-width
alphanumeric) and the whole typed text is clean Japanese romaji, for example
`me-rumitekure`, the kana-kanji conversion of its reading ("メール見てくれ") is
added as an extra, last candidate.

- The typed text stays first and Enter commits it as typed ("i cant" stays).
  Nothing is converted automatically. Pick the extra candidate with Tab / Down
  (or Ctrl+N), then Enter.
- Gate (`prediction/romaji_gate.*`, unit tested): only letters and `-`, 5 to 48
  characters, every letter consumed by the romaji table (no leftover
  consonant), and the lower-cased text is not a dictionary key (so English
  words stay English).
- Placed after all English results (cost above the maximum), NO_LEARNING.
- InputScope handling and the Shift-started suggestion settings are unchanged.
- Code: `AggregateJapaneseFromRomaji` in
  `prediction/dictionary_prediction_aggregator.cc`.

## Homophones that fit the topic

Case: after writing about 文章 the owner wanted ぶんりょう -> 文量, but the
dictionary prefers 分量 (cost gap about 2300). The topic memory (RAM only, 30
minutes, never in private fields, app factor as before) now also helps
homophone choice, without Zenz and without per-keystroke work beyond hash
lookups:

- Shared kanji: a kanji (not a very common one such as 的, 人, 中) of a topic
  word counts as evidence; a candidate containing it gets a cost bonus.
- Same topic: `src/data/continuation/topic_clusters.inc` maps the 100,000 most
  common kanji / katakana words to a fine (1500) and a coarse (250) topic
  cluster, built offline from chiVe v1.3 mc90 (Apache-2.0, notice in
  THIRD_PARTY_NOTICES.md; only the cluster ids are shipped, about 2 MB of
  source, no vectors; rebuild with `gen_topic_clusters.py`). A candidate in a
  cluster of a live topic word gets the bonus (a coarse-topic match counts 0.9).
- Bonus = 3000 x evidence (evidence = summed word weights, at least 0.9, i.e.
  one fresh word or several older ones), at most 4500, only among candidates
  with the same reading. Space conversion: `PreferTopicHomophones` in
  `rewriter/run_with_you_rewriter.cc` (before the per-application learning,
  which can still override). Live conversion: `MaybeBoostTopicCandidates`.
- Eval (`--pass=homo`, 12 cases written for this, 7 of them controls that must
  keep their usual answer): target first 8/12 without topic, 12/12 with topic,
  controls 7/7. Conv sets (own 419 / gibberish 57 / ajimee 174): exact % and CER
  identical before and after (92.4/1.6, 86.0/4.4, 54.0/5.1).
- Tests: `topic_memory_test`, `topic_clusters_test`,
  `HomophoneSharingAKanjiWithTheTopicWins`.

### Topic from the field and from モジレコ (branch sakiyomi-zenz-topic-context)
The audit after round 16 found that the topic barely worked: only the topic
memory counted (same application, about 1.5 minutes), the text already in the
field was ignored, and junk intermediate states (麺画面画面画面, appappapp)
went into the memory. Now the evidence has three sources
(`prediction/topic_context.{h,cc}`, `TopicContext::ForRequest`), used by Space
conversion (`PreferTopicHomophones`) and live prediction
(`MaybeBoostTopicCandidates`):

| source | window | weight of a word |
|---|---|---|
| field text before the cursor | newest 100 chars / the 300 before them | 1.0 / 0.8 |
| モジレコ (typed text, RAM copy) | every piece of the last 30 min, and the newest 1000 chars however old (within the モジレコ retention) | 0.95 x 0.5^(age / 55 min) up to 30 min (about 0.65 at 30 min); older: 0.6 x 0.5^((age - 30 min) / 24 h), at least 0.3; another app x 0.6 |
| topic memory (as before) | 30 min, half-life 10 min | as before (another app x 0.6) |

- A word typed several times counts 1 - prod(1 - w). Kanji runs of 3+ chars
  that are not in the cluster table are split into known words (設定画面 ->
  設定 + 画面). Names before さん / くん / ちゃん / 様 (not 仕様, 同様, 模様...) are
  left out: they say who, not what about.
- Strength of a candidate = weights of the words of its fine cluster + clue
  words x their weight. It counts only when at least 2 distinct words back it
  and one of them is a clue word, when 3 words of the cluster back it without
  a clue (only in a cluster of at most 100 words; the median has about 40),
  or when one clue word alone reaches 0.9 (ライブ just typed -> 公演). Some
  clusters are loose (機会 shares one of 117 words with 仲間 and 友人, 提示 one
  of 174 with 以上 and 了解), so the clue table carries most of the work. A first candidate in hiragana only
  (ちょっと, どこ) is never turned into kanji (一寸, 何処) by the new rules. One word of the same cluster, shared
  kanji or the same coarse cluster are not enough for the new sources (in a
  long unrelated text they swapped names and common words: 小川 -> 緒川,
  ちょっと -> 一寸); those stay only in the old topic-memory rule. Clue table
  (small, hand-written, `kClues` in `topic_context.cc`): 公演 (ライブ, コンサート,
  武道館, 舞台, 劇場, 演劇, 千秋楽 1.0; ツアー, バンド 0.8; チケット 0.7; 音楽 0.6),
  講演 (セミナー, 講師, 登壇, 基調, 聴講, 演題 1.0; 学会 0.8), 公園 (遊具, 砂場,
  ブランコ 1.0; 噴水 0.8; 花見, 散歩 0.7; ベンチ 0.6), 機械 (工場, 製造,
  部品, 設備, ロボット, モーター 0.8; 故障, エンジン 0.7), 機会 (チャンス, 貴重, 絶好 1.0; 面接, 交流 0.7; 発表,
  会議 0.6), 機能 (搭載, 実装 1.0; 不具合, バグ, アップデート 0.8; 設定, アプリ 0.7).
- Bonus = 3000 x strength when strength >= 0.9, at most 4500, only among
  candidates of the same reading; the final bonus is the larger of this and the
  old topic-memory rule, so everything that worked before still works.
  Neutral sentences (よろしくお願いします, いい天気ですね, ...) give no bonus.
- 昨日 at the start of a past sentence: きのうは / きのうも / きのう、 at the
  start of a sentence whose rest ends in た (きのうはいそがしかった) puts 昨日
  first (bonus 2500, `PreferTimeWords`) unless the topic clearly points at
  another homophone (機能 after 設定 / オプション: きのうはつかえなかった ->
  機能は). Before an adjective in the past (…かった, not …なかった) the day wins
  even then (after the settings sentence too: きのうはいそがしかった -> 昨日は). The dictionary
  alone prefers 機能は by about 770.
- Junk: commits inside one key / command are held back and only the final
  result of the command goes to the topic memory (`ScopedTopicRecordGate` in
  `Session::SendKey`, `SendCommand`, `Commit`); a commit in a private field
  inside the command drops the whole result, and a result that is only
  NO_LEARNING text is not recorded.
- モジレコ gives the converter only typed, not deleted pieces, newest first, at
  most 400 pieces / 4000 chars, in RAM (`prediction/recent_typed_text.{h,cc}`,
  published by `session/typing_history.cc` after every change). Never:
  masked text (passwords, ＊), apps on モジレコ's exclusion list (also kept out
  of the topic memory now), text typed with 標準変換, NO_HISTORY, number /
  telephone fields, non-prose fields, apps that are off. The converter also
  does not use the new context in such a field (`TopicContext::MayUseContext`,
  `Session::ZenzMayUseRecentTypedText`). モジレコ off: the copy is empty and
  only the topic memory and the field text count. Nothing new is written to
  disk, nothing is sent anywhere. Known limit: the "not for the topic" mark is
  kept in RAM only, so after the IME server restarts, 標準変換 / no-history
  text that モジレコ already stored (unmasked text only; passwords stay ＊ and
  excluded apps are never stored) is read back as ordinary typed text.
- Cost: about 80 us per conversion request with a full history and a
  300-char field (`RWY_BENCH topic_context_request` in the "Prediction tests"
  log).
- Tests: `recent_typed_text_test`, `topic_context_test`,
  `typing_history_test` (GivesTheConverterOnlyTypedTopicText),
  `run_with_you_rewriter_test` (FieldTextChoosesTheHomophoneOfTheTopic,
  TimeWordAtTheStartOfAPastSentence), `zenz_context_assembler_test`; eval
  `--pass=ctx` (see "Context test" in round 10).

## Dropped particles (chat-style Japanese)

Chat text often drops が / を / に between a noun and a verb or adjective
("コントローラー届くの金曜", "明日雨降る"). Mozc's connection costs make that
adjacency expensive, so it split such text into a particle plus a rare noun
(コントローラーと毒の金曜). `Connector::GetTransitionCost` now lowers the cost of
a content noun (`IsContentNoun`) followed directly by a verb or adjective
(`IsContentWordWithConjugation`) by 800 (`kNounVerbDiscount` in
`converter/immutable_converter.cc`; the connector tables are set once when the
converter is created; one extra array lookup per uncached transition).

- Sets: `conv_colloquial_cases.txt` (51 sentences, held-out test) and
  `conv_colloquial_train_cases.txt` (98 sentences, tuning split).
- Sweep (exact %, configuration all, discount 0 / 800 / 1500 / 2500 / 5000):
  test 76.5 / 80.4 / 80.4 / 82.4 / 80.4; train 77.6 / 77.6 / 76.5 / 76.5 / 71.4;
  own 92.4 / 92.4 / 92.1 / 91.4 / 86.9; gibberish 86.0 / 86.0 / 86.0 / 86.0 / 84.2;
  AJIMEE 54.0 / 54.0 / 53.4 / 52.9 / 45.4. 800 is the largest value with no loss
  anywhere. The gain is small (2 of 51); the other failures need real context
  (a language model) or are accepted-spelling differences.
- Zenz is untouched: the discount only changes the dictionary lattice.

## Zenz health (round 7)

**The badge.** The label next to the composition (`conversion_status_window.cc`)
shows "Zenz" only when Zenz *changed* the live conversion. "sakiyomi" (formerly
"Mozc") means: live conversion without a Zenz change. That is the case when Zenz
agreed with Mozc (`same_as_mozc`), when its answer was rejected, when the
request timed out, or when Zenz is not running. The "Mozkey -> sakiyomi" rename
only touched that label text; the logic is unchanged.

**No regression found in code.** The Zenz transport (scorer launch, pipe name,
single-instance mutex, `MaybeScheduleZenzLiveCorrection`, adoption policy, timer
callbacks) is byte-for-byte the upstream Mozkey code except: the topic hint is
added to the prompt only when `zenz_live_correction_topic` is empty, and the
small-AI scorer uses its own pipe / mutex / launch throttle. Typo auto-fix, kana
helpers, romaji gate, inline completion and the rewriter do not touch the Zenz
state.

**Measured (CI, workflow "sakiyomi Zenz evaluation", llama.cpp v0.7.0 + the
repository tokenizer patch, zenz-v3.2-small Q5_K_M, 2-CPU runner, 180 ms
timeout = the IME default).** Live conversion exact match after the last key
(what Enter commits), Zenz off -> on:

| set | off | on |
|---|---|---|
| own (419) | 92.4 | 95.2 |
| gibberish (57) | 86.0 | 96.5 |
| colloquial test (61) | 82.0 | 88.5 |
| colloquial train (118) | 79.7 | 87.3 |
| AJIMEE (174, CI only) | 54.0 | 72.4 (81.0 with a 1000 ms timeout) |
| reported by the owner (8) | 37.5 | 50.0 |

* Zenz request latency on the 2-CPU runner: median 40-140 ms, p95 80-180 ms; with
  the 180 ms timeout 45 of 161 AJIMEE requests (long sentences) timed out
  (`http_read_timeout`), none with 1000 ms. On a slow PC the default timeout
  decides whether Zenz helps at all. The IME waits up to 3 s without blocking
  typing, so a longer `zenz_live_correction_timeout_msec` (max 1000) costs nothing
  but a later correction. The default was not changed (not a regression).
* "Zenz on, sakiyomi helpers off" scores the same as "Zenz on": our features do not
  reduce Zenz's quality.
* The first reported sentence (まじでにばんのさびまえだけいらん) is rejected by the
  upstream adoption policy (`protected_system_proper_noun_not_preserved`: 前田 is a
  system-dictionary proper noun, so Zenz's answer is dropped). Not changed here; a
  candidate for a later round.
* Harness: `ZenzHttpClient` in `sakiyomi_eval_main.cc` (the factory has a
  test-only override, `SetZenzClientFactoryOverrideForTesting`; production never
  sets it), configurations `zenz`, `zenz_notopic`, `off_zenz`;
  `run_zenz_eval.sh` + `make_zenz_report.py`; workflow
  `.github/workflows/sakiyomi-zenz-eval.yaml` (push to `sakiyomi-zenz*` or
  manual). The owner's sentences are in `data/conv_zenz_reported_cases.txt`.

**Status on the PC.** The About dialog has a "Zenz:" line (settings on/off, files
present, scorer pipe up or "starts at the first conversion") plus the most
frequent outcomes since the IME process started (`applied`, `same_as_mozc`,
`zenz_async_timeout`, ...). The counts are reason codes only, in
`zenz_status.txt` in the user profile (`base/zenz_stats.{h,cc}`); no typed text.

**Zenz model licence.** zenz-v3.2-small-gguf (Keita Miwa) is **CC BY-SA 4.0**, not
Apache-2.0. The notices in both installers and `credits_en.html` (About ->
credits) now say so, with the source URL and the statement that the file is
shipped unmodified (renamed only) and separate from the program code.

## Typo learning for any word

つぺっく -> スペック was not learned because (1) a typed romaji was only
remembered if a Latin letter was left over or a lexicon word matched, so a plain
kana slip was never noted, and (2) `TypoLearned::Record` / `LearnTypos` accepted
only words of the built-in list (スペック is not in it). Now every typed raw
(4-24 letters) is remembered per application for 180 s (RAM), and at commit the
reading of the committed word is turned into romaji (`KanaToRomaji`) and compared
with the remembered raws (same distance limits as before: one slip for short,
cost <= 4 from 5 letters). A raw that equals the committed typing is dropped
(typed correctly), so it is not paired with itself. Tests:
`SlipOfWordOutsideTheBuiltInListIsLearned`, `KanaToRomajiHelper`.

## あい -> AI

One entry in `aux_dictionary.tsv` (`あい AI` copying the costs of 愛, +60), so AI
is offered right after 愛; あい alone and あいしてる are unchanged (set `ai`, 14
cases: 71.4 % before and after). The compounds (ローカルAI, 生成AI) still convert to
...愛: with the same part of speech and a slightly higher cost the connection
costs cannot prefer AI. A suffix-class entry (`words.tsv`, 接尾一般) did not change
the result either and was reverted. Getting the compounds right needs context
(Zenz or learning), not another entry.

## Round 8: proper-noun rule, Zenz timeout

**Proper nouns (`ZenzAdoptionPolicy::Decide`).** Upstream drops a Zenz answer that
no longer contains a dictionary proper noun selected by Mozc (前田). Now such a
name may be replaced when (a) the user has not used it (not in the text around the
cursor, not in the topic memory, not chosen before for this reading in this
application: `Session::MarkZenzNamesKnownToUser`, `known_to_user`), it is not a
verified full personal name, and (b) in the Mozc result it is followed directly by
a kanji that is not a name ending (前田|鶏卵; 市 / 駅 / 先 ... are endings). Names
followed by さん / kana, and every known name, stay protected. Numbers (live exact
%, Zenz on, 180 ms): reported sentences 50.0 -> 62.5, own 95.2 -> 95.5, colloquial
train 87.3 -> 88.1; the new `names` control set (33 sentences with a surname
intended, 93.9 % with Zenz off) stays 93.9; AJIMEE and the rest unchanged.

**Timeout.** The correction is asynchronous (`AdvancePendingZenzLiveCorrection`:
the request goes to a worker thread, the key returns at once, a 24 ms poll
callback picks the answer up; the session waits at most max(timeout, 3 s)), so a
longer timeout never blocks typing. Sweep on the CI runner (live exact %, AJIMEE
set, requests timed out): 180 ms 79.3 (16), 300 ms 81.6 (0), 500 / 800 / 1000 ms
81.6 (0); the other sets do not change. In an earlier, slower run 180 ms timed out
45 of 161 long sentences. Default is now **500 ms** (was 180) when the user has not
set `zenz_live_correction_timeout_msec`; the setting is not in the dialog, so
nobody is affected who did not edit the config by hand.

**High-performance edition prototype (zenz-v2.5-medium, not shipped).** Workflow
`sakiyomi-zenz-medium.yaml` (branch `sakiyomi-medium*`): converts
Miwa-Keita/zenz-v2.5-medium (310M, CC BY-SA 4.0) to GGUF in CI (convert_hf_to_gguf
with the unknown pre-tokenizer hash treated as gpt-2, then Q5_K_M), and runs the
same Zenz eval. The v3 prompt builder works with it (no errors, sensible
output). Live exact % with Zenz on (medium at 1000 ms vs small at 500 ms):
own 95.7 / 95.5, gibberish 98.2 / 96.5, colloquial test 90.2 / 88.5, colloquial
train 86.4 / 88.1, reported 62.5 / 62.5, names 100 / 93.9, ai 42.9 / 64.3, AJIMEE
78.7 / 81.6. Median request time on the 2-CPU runner 245 ms (p95 970 ms) against
about 55 ms (p95 200 ms) for small. No clear gain, so no second installer was
built. If a medium model is ever shipped it is a derivative of a CC BY-SA 4.0
model (the converted GGUF must carry the same licence, author credit, source URL
and a statement of the conversion).

## Typing history (モジレコ, 打った文字の記録; first called 打った文字の履歴, then ドラレコ)

Owner request (2026-12-12): a setting that keeps what was typed and what was
deleted, in time order, like a dashcam: old entries drop off as new ones come
in. Deleted text stays visible, marked as deleted. Password fields never keep
the real characters; they show as "＊" (one per character).

- Off by default: `run_with_you_typing_history` (config 1094), retention
  `run_with_you_typing_history_minutes` (1095, default 60; the settings window
  offers 30 minutes, 1 hour, 1 day; clamped to 10..1440). Settings: sakiyomi
  tab, "モジレコ（打った文字の記録）". Window: "モジレコを見る…" there, or
  the language bar menu (`mozc_tool --mode=typing_history`). (Round 9 names;
  the defaults and retention choices changed in the update below.)
- What is recorded:
  - Committed text (every `Output.result`), by the server
    (`SessionHandler::ObserveTypingHistory`).
  - Deletions inside a composition: Backspace / Delete (the removed run of the
    reading, `TypingHistoryLog::RemovedText`), and Esc that throws the whole
    composition away.
  - Backspace / Delete on text already in the document (IME on): the TIP reads
    the surrounding text (one synchronous edit session, only for these keys
    and only while the setting is on) and sends the removed character or the
    selection as `SessionCommand::RECORD_TYPING_HISTORY`.
  - Password fields (IS_PASSWORD, IME forced off): the TIP sends one "＊" per
    printable key and per deletion; the characters are never read. The server
    also masks anything from a PASSWORD / IS_PRIVATE field or incognito mode.
- Storage: `typing_history.tsv` in the user profile folder, written by a
  background thread 0.8 s after typing stops (tmp file + rename), at most
  20,000 entries. Turning the setting off clears the memory and deletes the
  file. "履歴を消す" in the window clears both. The topic memory (RAM, 30
  minutes) is separate and unchanged.
- Entries: same kind and same app within 5 s are merged; Backspace pieces are
  put in front, so deleting 会議 with two Backspaces reads 会議. The window
  starts a new heading (time, app) when the app changes or after 60 s.
- Not recorded (v1): text typed in direct mode (A mode, IME off) outside
  password fields, and Ctrl+Backspace / cut / paste done by the application.
- Tests: `//session:typing_history_test` (Linux CI). The TIP and window parts
  are not checked on a real PC yet.

### モジレコ update (encryption, exclusion list, window)
- The file is now `typing_history.dat`: "SKYH" + version byte + payload. On
  Windows the payload is DPAPI (`CryptProtectData`, current-user scope, no UI)
  of the TSV text, so another Windows account or a copy of the file on another
  PC cannot read it. If sealing fails nothing is written (never plain text).
  Non-Windows builds (tests only) store the text with version '0'; Windows
  rejects '0'.
- Migration: the old plain `typing_history.tsv` is read once when the setting
  is on (or by the window), the writer thread then writes the sealed file and
  overwrites the plain one with zeros before deleting it
  (`SecureDeleteFile`; best effort on SSDs). Turning the setting off or
  "すべて消す" removes both files.
- Retention choices 30 minutes / 1 hour / 24 hours (new default) / 7 days
  (max 10080); off is the checkbox.
- Exclusion list `run_with_you_typing_history_exclude_apps` (1098): exe names
  separated by comma, semicolon, space or newline ("keepass.exe, bank.exe";
  case-insensitive, ".exe" optional, a path is reduced to its name). Those apps
  are never recorded; putting an app on the list also deletes its existing
  entries.
- Window (title "モジレコ（打った文字の記録）"; see round 9 for the on button
  and the per-app list): newest first,
  grouped by app and time, search box, app filter, a click copies the entry
  ("コピーしました"), "選んだ1件を消す" (`typing_history_delete_start_ms`, or
  edits the file directly when the server is not running), "すべて消す", and
  a bold line saying that the history stays on this PC, encrypted.
- Password / private / incognito input is still kept only as "＊".

## Monthly recap (月末まとめ)

Owner request (2026-12-15), Spotify-Wrapped style. Only aggregates are kept.

- Setting `run_with_you_monthly_recap` (config 1099, default ON). Settings:
  sakiyomi tab, "月末まとめ": the on/off box, "まとめを見る…" and "まとめに
  使ったデータを消す" (`SessionCommand.monthly_recap_clear`, or deletes the files
  when the server is not running). Switching it off deletes the data.
- Counted by the server (`SessionHandler::ObserveTypingHistory`, so it shares
  the observation of committed text; password / private / incognito input is
  NOT counted, and neither are the apps of the typing-history exclusion list):
  - characters typed (without spaces), characters per app (top 40),
  - words (runs of 2-8 kanji, 3-12 katakana, 3-20 letters) and phrases
    (pieces between punctuation of 3-14 characters). Longer text only adds to
    the character count, so sentences are never stored. Only the 100 top words
    (typed 2+ times) and 60 top phrases (2+ times) are written to disk;
    in memory at most 3000 of each are tracked,
  - keys saved: one per character inserted by Tab / the accept key of the gray
    text, and one per character of a "next word" pick; number of next-word picks.
    Taking an ordinary suggestion is not counted (the typed length is unknown).
- Storage: `monthly_recap.dat` (this month so far) and `monthly_recap_prev.dat`
  (the month that just ended), sealed like the typing history (DPAPI on
  Windows), rewritten at most every 30 s. Code: `session/monthly_recap.{h,cc}`
  (`RecapData` is pure and tested: `//session:monthly_recap_test`, Linux CI).
- Month end: the first commit (or the first server start) in a new month moves
  the old month to the prev file (round 12: whenever it has anything; it was
  at least 200 characters) and `mozc_tool --mode=monthly_recap_toast` is
  started once (see "Windows that open by themselves"): a small
  always-on-top window at the bottom right, "先月のまとめができました" (round 9;
  was "今月の…"), buttons 見る / あとで (closes by itself after 30 s of being
  shown; it never takes focus and waits while a full-screen app is in front). 見る opens the recap
  window (`--mode=monthly_recap`).
- Recap window: top words and 口ぐせ (each with a check box; unchecked ones are
  left out of the picture), the apps with shares, total characters with
  "文庫本◯冊分" (100,000 characters per book), keys saved, next-word picks, a
  picture button (PNG 1080x1350, drawn with QPainter) and "まとめに使った
  データを消す". The picture holds only: the month, the character count, the
  shares of the top 3 apps, up to 6 words and 2 habit phrases that were not
  unchecked, and the two key counts.
- Not done: no language-bar menu item (open it from the settings or the
  toast); sharing is "save the picture" (no upload).

## Owner decisions of 2026-12-15

- **はじめに** (`mozc_tool --mode=welcome`, `gui/config_dialog/welcome_dialog.*`):
  four pages (gray text / Ctrl+1-9 / Tab; 出さない and F6; paste your past
  text, with a button that opens the paste-learning window; privacy, 更新を確認,
  コピー棚, モジレコ and 月末まとめ). Skip on every page, 44 px buttons, key
  points bold and blue. Shown once after installing, with the first key
  (`mozc_tool --mode=welcome_first_run`, see "Windows that open by
  themselves"); the tour window writes
  `welcome_shown.txt` in the profile folder only once it is on the screen
  (round 9; an existing install shows it once too). Language bar menu:
  "はじめに" (`kWelcome`, `IDS_WELCOME`).
- **コピー棚 softer**: window opacity about 88% at rest (layered window), 100%
  while the mouse is over a card or a card is dragged (short fade, 25 ms
  steps); a shelf that appears fades in (no sliding). Cards 340x52 px (was
  360x64), thin light border, 1 px very light shadow, muted text. 固定 and the
  cross are quiet until the mouse is over the card (pinned stays blue); the
  hit areas are still 44 px.
- **Small AI paused**: the checkbox, status line and download button are
  hidden in the settings, the language bar item is removed, and saving the
  settings always writes `run_with_you_small_lm = false`. The code, the model
  download mode and the config field stay. (An install where it was switched on
  before keeps working until the settings are saved once.)
- 許可画面 (the Windows UAC prompt) is on hold: no change.

## Data licenses
`src/data/english/words.txt`: SCOWL (Copyright 2000-2016 Kevin Atkinson, free use with the notice) and names of the
generated dictionary; `src/data/typo/kana_trigram.bin`: computed from the Mozc dictionary. Notices in
THIRD_PARTY_NOTICES.md.
`src/data/continuation/*.inc`: built from text written for this project (BSD-3-Clause)
and the Japanese sentences of Tatoeba (CC BY 2.0 FR, attribution in
THIRD_PARTY_NOTICES.md). The earlier Wikipedia / databricks-dolly-15k-ja (CC BY-SA)
derived tables were replaced in the quality round; nothing CC BY-SA is shipped in
these tables any more. (The association order had been refined with
rinna/japanese-gpt2-xsmall, MIT; that step is gone too.)
Evaluation: AJIMEE-Bench is CC BY-SA 3.0 and used in CI for measurement only.

## Product icon (design B)
- Source: `tools/icons/sakiyomi_icon.svg` (also copied to `src/data/images/`). Regenerate all Windows icons with `python3 tools/icons/make_sakiyomi_icons.py`.
- Replaced: `product_icon.ico` (installer / Add-Remove Programs, exe icons), `product_icon_langbar*.ico` (language list, simple/high-contrast variants), `product_icon_32bpp-128.png` (About dialog), `tools_*` icons (settings, dictionary, word register), and the input-mode icons (white letter on the blue square; gray for direct input, light gray for disabled).
- Sizes 16/20/24/32/40/48/64/256; 16 and 20 px are drawn on the pixel grid. Resource file names are unchanged, so no .rc / BUILD edits.

## Copy shelf (コピー棚, Windows)
Rebuilt in round 9 (see "Round 9: コピー棚 rebuild" below), reworked like a normal small window in round 14 (see "Round 14: コピー棚 like a normal window"), one pin since round 15 (see "Round 15: one pin"), search / 画面から取る / まとめて貼る / 定型文 since round 16 (see "Round 16: コピー棚 search, 画面から取る, まとめて貼る, 定型文"). Current state in short:
- A small handle at a screen edge (bottom right of the primary work area at first) with the number of cards; hovering it, clicking it, or dragging something onto it opens the shelf. A copy opens the shelf for the chosen time (30 s default / 60 s / 3 min / until closed) and then it goes back into the handle; the cards themselves stay until they are removed, pushed out by newer ones, or the PC restarts (pinned cards stay after a restart too).
- The shelf can be dragged by its header (or the empty space between cards) anywhere on any monitor, and resized by its edges and corners like a window. Place and size are kept in `copy_shelf_place.txt` and used every time it opens, also after a restart. "元の場所（右下）に戻す" puts the handle and the shelf back and forgets the size.
- Header: "コピー棚 N" on the left, a window-style close button × on the right (the shelf shrinks into the handle; the handle stays). It grows out of the handle again when the handle is clicked (also after a copy, and it shrinks back when it retracts by itself). With Windows' "アニメーションを表示する" off, it only appears / disappears.
- Cards: text, files (paths only, from Explorer copies, drops or the Downloads folder) and pictures (CF_DIB, in RAM). Each card has a six-dot grip at its left (hand cursor) and a meta line with the time of the copy ("8文字 ・ 今日 12:55", "12/16 9:05", "2025/12/16 9:05"). Drag a card (from anywhere on it) into any app (copy only, never a move). A click on the grip copies it again; on a file / picture card (and a "長い文" card) a click anywhere copies.
- A click on the text of a text card edits it in place (an EDIT box over the card, caret where it was clicked): Enter saves, Shift+Enter is a new line, Esc cancels, clicking elsewhere saves. The clipboard is not changed by an edit. An edit of a pinned card is saved.
- Each card has one push-pin button at its right (round 15; drawn blue): "この棚に留める（再起動しても残ります）" / "留めるのをやめる" (tooltip). Grey until the mouse is on it, filled blue while on; a click turns it on / off. A pinned card also has a tinted border.
- Right-click on a card: "コピーする", "書き換える" (text), "この棚に留める" / "留めるのをやめる", "消す" (delete is only here).
- Order: the newest card is always on top, older ones below (by the time of the copy; pinned cards stay in that order too); a copy of something already on the shelf brings its card back to the top.
- The pin "この棚に留める" keeps a card (text, files or a picture) on the shelf: never pushed out by new copies, and saved, so it is back after a restart or an update. Up to 20 pinned cards (then "留められるのは20件までです" on the card) plus up to 6 others. Pinned cards are no conversion candidates (the こぴー candidates are only the recent copies, RAM only).
- Privacy: content marked ExcludeClipboardContentFromMonitorProcessing, CanIncludeInClipboardHistory=0 or CanUploadToCloudClipboard=0 is skipped, and so is a copy made while a standard password edit box (ES_PASSWORD) has the focus, and a copy whose clipboard owner is one of the モジレコ "記録しないアプリ". Text over 20,000 characters is shown as a "長い文" card; text over 1,000,000 characters is not kept.
- Takes the keyboard focus only while a card is edited (WS_EX_NOACTIVATE / MA_NOACTIVATE otherwise); hidden while a full-screen app, game or presentation is in front (SHQueryUserNotificationState).
- Runs in its own process, `mozc_broker.exe --mode=copy_shelf` (no longer in the renderer); code in `src/win32/copy_shelf/`.
- Settings: sakiyomi tab, "コピー棚を使う" (default ON), the open time, "コピーしたときに棚を開かない" (default OFF), and "ダウンロードしたファイルを棚に出す" (default OFF) (`run_with_you_copy_shelf`, `run_with_you_copy_shelf_seconds`, `run_with_you_copy_shelf_stay_closed`, `run_with_you_copy_shelf_downloads`). Tray icon (blue square with two shelf boards, tooltip "sakiyomi コピー棚"); the right-click menu of the handle and of the shelf's header / background: "棚を画面に留める", "コピーしたときに棚を開かない", "元の場所（右下）に戻す", "カードをすべて閉じる" (with pinned cards: "留めていないカードを閉じる"; pinned cards stay), then "青いボタンをしばらく隠す", "コピー棚を使う", "設定を開く…" (the tray adds "コピー棚を開く").
- Limits: apps that refuse drops (some elevated apps, games, remote desktop windows) cannot receive the drag; click the grip and paste instead. The cards are drawn by hand, so screen readers do not see them (the windows have the title "sakiyomi コピー棚").
- Manual note: add a short "コピー棚" entry to the easy manual (copy, then drag the card by its dots; click the text to change it; click the pin of a card to keep it (also after a restart), right-click a card to remove it; drag the header to move the shelf, its edges to resize it; × puts it back into the blue handle, a click on the handle brings it out).

## Round 9: コピー棚 rebuild
Branch `sakiyomi-r9-shelf`. The shelf was rebuilt around a handle and moved out of the renderer.

Process and start
- `mozc_broker.exe --mode=copy_shelf` (resident) or `--mode=copy_shelf_show` (start and open, or open the running one). One per session: named mutex `Local\SakiyomiCopyShelf`; the hidden host window has the class `SakiyomiCopyShelfHost` and listens to the registered messages `SakiyomiCopyShelf.Show` and `SakiyomiCopyShelf.Reload`; WM_CLOSE ends it.
- Started detached by the prelauncher at sign-in when `run_with_you_copy_shelf` is on. The TIP also starts it on activation when it is on and not running (one FindWindow; at most one try a minute per process; never from session 0, an AppContainer or an elevated / system process, so the shelf never runs elevated). If it starts while the setting is off it quits at once (except in show mode).
- The language bar item kCopyHistory is now "コピー棚" ("Copy shelf") and opens the shelf (starting it if needed). The settings dialog posts Reload after OK / Apply (or starts the shelf when it was just turned on); the shelf then reads the config again (until round 15 also `copy_pins.tsv`). Turning it off at runtime (settings or menu) empties the shelf and hides the handle; the process and the tray icon stay so that it can be turned on again from the tray.
- The installer's ShutdownServer custom action sends WM_CLOSE to the shelf and waits up to 2 s, so mozc_broker.exe is not in use during an update.
- Code: `src/win32/copy_shelf/` — `copy_shelf_model.{h,cc}` (plain C++, unit tests in `copy_shelf_model_test.cc`, run on Linux CI), `copy_shelf_ipc.{h,cc}` (find / start / message the process; used by the TIP, the prelauncher and the settings dialog), `copy_shelf.{h,cc}` (the windows).

Handle and shelf
- The handle (64 x 16 px at 96 DPI) sits on an edge; it shows the card count, is nearly invisible (alpha ~27%) when the shelf is empty, and glows briefly when something arrives without opening the shelf (a drop, a finished download). Hover opens the shelf (it closes ~0.9 s after the mouse leaves), a click opens / closes it, an OLE drag entering the handle opens it.
- Drag the handle to move it anywhere on any monitor; within 48 px of an edge it snaps to that edge. The place is kept in `copy_shelf_place.txt` in the user profile (edge, center x / y, snapped, pinned-open). A place that is off screen after a monitor or resolution change is clamped back into the nearest work area. Right-click: "元の場所（右下）に戻す".
- "棚を画面に留める" (a teal, square-headed stand pin in the shelf header, also in the menu) keeps the shelf open; a click on the handle puts it away again.
- Soft look: layered windows at ~88% opacity (full when the mouse is over them), fades in / out, rounded corners. Topmost is re-asserted every 2 s only when something else covers the handle; hidden in full screen. Per-monitor DPI: the shelf thread uses PMv2 (dynamic SetThreadDpiAwarenessContext) and the DPI of the handle's monitor.
- Newest card nearest the handle; as many as fit next to the handle (up to 10 cards, 6 without a pin). Button meanings are shown in the shelf header while the mouse is on a button.

Files and pictures
- Explorer copies (CF_HDROP; a cut, Preferred DropEffect = move, is skipped), drops on the handle / shelf (CF_HDROP from Explorer, Chrome's download drags, or text), and finished downloads become file cards: only paths, name, size and the shell icon are kept (no copy of the file). Network paths and missing files get the file-type icon without touching the disk. When a card is clicked, dragged or the shelf opens, the files are checked again; "元のファイルが見つかりません" is shown when they are gone.
- A card is dragged out as CF_HDROP + "Preferred DropEffect" = copy (the drop target is never asked to move). The drop target on the shelf answers COPY (or LINK), never MOVE.
- Bitmaps on the clipboard (CF_DIB, when there is no file list or text) become picture cards with a 96 px thumbnail; the bitmap stays in RAM (one picture at most 40 MB, all pictures at most 80 MB; older pictures go first). Click / drag gives CF_DIB.
- Not handled: virtual files (FileGroupDescriptor, e.g. attachments dragged from some mail apps), and file cards after the files were renamed (shown as missing).

Pins (round 9 to 14b; replaced by one pin in round 15, see "Round 15: one pin")
- Red pin "この棚に留める": RAM only, kept until it is closed or the PC restarts; not pushed out by new copies.
- Blue pin "ずっと保存": text cards only, one line, at most 500 characters (what the converter reads). Adds / removes the trimmed text in `copy_pins.tsv` (written through a temporary file). Cards follow the file (Reload, or when the shelf opens). The settings box "ピン留めするコピー履歴" shows the same blue pin mark; when the dialog saves, lines that the shelf added while the dialog was open are kept.
- "記録しないアプリ" (`run_with_you_typing_history_exclude_apps`) also applies: copies whose clipboard owner process is on the list are not shown.

Downloads (off by default)
- "ダウンロードしたファイルを棚に出す" (`run_with_you_copy_shelf_downloads`, field 1100). Only while it is on, the Downloads known folder (FOLDERID_Downloads) is watched with ReadDirectoryChangesW (overlapped, file names only, top level) on a worker thread.
- A new name is ignored when it is a browser partial (.crdownload, .part, .partial, .tmp, .download, .opdownload, .!ut, .!qb, .filepart, .aria2, .dtapart), hidden / system / temporary, a folder, or `desktop.ini` / `~$` lock files. A candidate is added when its size has not changed for 1.5 s, no `<name>.part` / `.crdownload` sibling exists and it can be opened without write sharing (an empty file waits 6 s; it is given up after 30 min). It is added without opening the shelf; the handle count goes up and the handle glows.

Settings (sakiyomi tab, コピー棚)
- "コピー棚を使う", "コピーした後、棚が開いている時間" (30 s default / 60 s / 3 min / 閉じるまで; the default changed from 60 to 30), "ダウンロードしたファイルを棚に出す".

## Round 14: コピー棚 like a normal window
Branch `sakiyomi-r14-shelf`. Owner's feedback on round 9: the shelf was stuck at the bottom right (covering what is there), too big, the two pins on each card looked like two magnifying glasses, the hint texts in the header were in the way, a normal close button was missing, and the copied text should be editable.

Moving and size
- Drag the header (or the background between cards) to move the shelf; drag an edge or a corner (a 5 px band, 14 px corners, at 96 DPI) to resize it, with size cursors. Minimum 240 x 112 (the header and one card). Done by hand (mouse capture, SetWindowPos), not with the system move / size loop, so the shelf never activates.
- `copy_shelf_place.txt` gets `panel_x`, `panel_y` (top left, screen pixels) and `panel_w`, `panel_h` (size at 96 DPI, scaled by the DPI of the monitor the shelf is on). Older files without these lines load as before. Until the shelf was moved or resized it opens next to the handle as before (as tall as its cards).
- A saved place that is on no monitor any more is ignored (the shelf opens next to the handle); one partly off screen is moved fully into the work area of its monitor (`ClampRectToWork`). "元の場所（右下）に戻す" clears the handle place and the shelf's place and size.
- The cards reflow to the width; when they do not fit, the mouse wheel scrolls them (a thin bar on the right shows where). The newest card is on top, except next to a bottom handle at its first place, where it stays the lowest (nearest the handle); a new card scrolls into view. (Round 14b: always on top.)

Cards
- (Pins: superseded by round 15.) The red pin, blue pin and × buttons of each card are gone; their functions are in the card's right-click menu ("コピーする", "書き換える", "この棚に留める" / "留めるのをやめる", "ずっと保存（コピー候補にも出す）" / "ずっと保存をやめる", "消す"). Pins show as a small red / blue dot before the meta line (and the tinted border as before).
- The hover hints that replaced the header ("クリックでコピー、ドラッグで貼り付け先へ" and the button meanings) are gone. Instead each card has a grip of six dots at its left (hand cursor); text shows an I-beam cursor; the header and background show the move cursor.
- Clicks: grip = copy; text of a text card = edit; anywhere on a file / picture / long-text card = copy. A press that moves past the drag threshold starts the drag out, from anywhere on a card (never an edit). A copy from the shelf does not come back as a new card (the clipboard sequence number of our own copy is ignored, as before).
- Meta line: "N文字 ・ 今日 12:55" / "12/16 9:05" / "2025/12/16 9:05" (files: size or count, pictures: W × H, then the time). The time is `ShelfCard::copied_at` (wall clock, set when the item comes onto the shelf; a copy of the same content again renews it, except on a red-pinned card). Cards are RAM only, so there is no saved time; `copy_pins.tsv` is unchanged.

Editing in place
- A child EDIT control (multiline, ES_AUTOVSCROLL, the card font, no margins) over the text and meta line of the card, caret at the clicked character (EM_CHARFROMPOS, then EM_POSFROMCHAR to step behind a character clicked on its right half or after the end of a line). Enter saves, Shift+Enter new line, Esc cancels, Ctrl+A selects all, losing the focus (clicking another app, the shelf, its header, the wheel) saves. Line breaks: "\r\n" in the box, given back in the card's own style (`ToEditText` / `FromEditText`).
- Only while editing: WS_EX_NOACTIVATE is taken off the shelf and it is made the foreground window so that the box gets the keyboard; afterwards the style comes back and, when the shelf still has the foreground, the window that had it before gets it back. The shelf never retracts while editing.
- Saving: `ShelfModel::EditText` (keeps id, place, pins, time; a card that already had the same text is merged). An empty text is not saved. A "ずっと保存" card: its old line is removed from `copy_pins.tsv` and the new text added (a text that cannot be saved there, with a line break or over 500 characters, loses the blue pin, with a note on the card). The clipboard is not touched.

Closing and opening
- Header: "コピー棚 N" (and "画面に留めています" in small teal while "棚を画面に留める" is on, which is now only in the right-click menu of the header / background, the handle and the tray). On the right a close button × (red under the mouse, like a window's). It also turns "棚を画面に留める" off.
- The shelf shrinks into the handle (180 ms, ease-in, fading out) when it is closed (×, a click on the handle, the automatic retract) and grows out of the handle (ease-out) when it opens (a click or hover on the handle, a copy, the tray / language bar). It is drawn once at its full size into a bitmap that is stretched while its window rect moves (SetWindowPos + window region + layered alpha, 15 ms timer that stops at the end). The handle stays. With SPI_GETCLIENTAREAANIMATION off there is no animation (the old fade).

Not verified on a real PC yet (no Windows build here): the whole round, in particular the focus hand-over while editing (and the input method in the edit box), the animation smoothness, and dragging the shelf across monitors with different DPI (the shelf and the handle share one scale: that of the shelf's monitor once it has its own place).

### Round 14b (same branch)
(The two pins below were replaced by one pin in round 15.)
Owner: "虫眼鏡じゃなくて画鋲マークにしてほしい", new copies on top, one look whatever opened the shelf, and the shelf sometimes stayed up without "棚を画面に留める".
- Pins back on each card as two push-pin buttons (a flat cap, neck, plate and needle, tilted; drawn 4x and scaled down with HALFTONE so the slanted edges are smooth), red then blue at the right end. Always shown, grey until hovered, filled while on; click toggles (`ToggleRedPin` / `ToggleBluePin`). A native tooltip (TOOLTIPS_CLASS, TTS_ALWAYSTIP, one tool moved over the pin under the mouse): "この棚に留める" / "留めるのをやめる", "ずっと保存（コピー候補にも出ます）" / "ずっと保存をやめる" / "改行のある文や長い文は、ずっと保存できません". The small dots in the meta line are gone (the filled pins say it). No × per card. The edit box ends before the pins.
- Newest on top everywhere (`ShelfModel::IdsNewestFirst`); the "newest lowest next to a bottom handle" rule is gone; a new card scrolls the shelf to the top.
- One look: the header always reads "コピー棚 N" (plus "画面に留めています"), whatever opened the shelf; nothing in the header changes on hover; the pins are always drawn, so no icons appear on hover.
- Staying open: (a) a press on a card whose mouse capture was taken without WM_LBUTTONUP left `down_id_` set, which counted as "busy" and pushed the retract back forever: WM_CAPTURECHANGED now clears the press (WM_LBUTTONUP reads it before releasing the capture), and a tick clears a press / shelf drag that is still set with no mouse button down (two ticks in a row); (b) "the mouse is over the shelf" is measured on the real window rects (GetWindowRect of the visible handle and shelf), with a slack of the handle gap + 2 px; (c) `drag_over_` (something dragged over the shelf) is cleared when no mouse button is down, or when no DragEnter / DragOver came for 1 s and the mouse is away; (d) an edit box that does not have the keyboard (the shelf is not the foreground window) while the mouse is away is saved and closed after two ticks; WM_ACTIVATE (WA_INACTIVE) also saves it. The tick timer also runs while an edit or a drag-over is on. Left by design: "閉じるまで" in the settings keeps a shelf opened by a copy until closed, and "棚を画面に留める" (`open_pinned` in `copy_shelf_place.txt`, also set by the old header pin button before round 14) keeps it open across restarts; the header says "画面に留めています" then.

## Round 15: one pin
Branch `sakiyomi-r15-pin`. Owner: 「赤い画鋲を消しちゃって、その青い画鋲の仕様変更で、変換候補に出ないようにしてほしい。赤い画鋲の機能を青い画鋲の機能に移してほしい」.
- One push pin per card, drawn as the old blue thumbtack, on every card (text, files, pictures). On = "この棚に留める": the card is never pushed out by new copies and it is saved, so it is back after a restart or an update. Tooltip "この棚に留める（再起動しても残ります）" / "留めるのをやめる"; the same two words in the card's right-click menu. `ShelfCard::pinned` replaces `red_pin` / `blue_pin`; `ShelfModel::SetPinned` returns `PinResult`.
- Limits: unpinned cards up to 6 as before; pinned cards up to 20 (`kMaxPinned`; the 21st shows "留められるのは20件までです" on the card). Pinned pictures together at most 80 MB (`kMaxPinnedImageBytes`, "大きな画像は、これ以上留められません"); one picture at most 40 MB as before. The old total limit of 10 cards is gone (shown = pinned + up to 6). A card that loses the pin stays until the next copy pushes out the oldest unpinned card.
- Saved in the profile folder: `copy_shelf_pins.txt` (one line per pinned card: `t` / `f` / `i`, the copy time, then the text, the paths, or width, height and file name; tab, newline, CR and backslash escaped; `SerializeSavedPins` / `ParseSavedPins`) and `copy_shelf_pins/img-....dib` (the packed DIB of each pinned picture, written once when it gets the pin; files no pinned card names are deleted after each save, only names the shelf writes itself). Written through a temporary file after every change of a pinned card (pin, unpin, 消す, edit in place, copied again); `ShelfModel::TakePinsChanged`. Loaded when the shelf is switched on (`ShelfModel::Restore`, in the order of the copy time). A pinned file card whose files are gone shows "元のファイルが見つかりません" as before; a picture whose file is gone is dropped.
- Time: a pinned card keeps its copy time across restarts. A copy of the same content again moves the card to the top and renews its time (also when pinned, so that the order stays "by the copy time" after a restart). Editing keeps the time and the place.
- Migration: on the first start of this version (when the shelf is on), every line of the old `copy_pins.tsv` (the old blue pins, which were also こぴー candidates) becomes a pinned text card with no time (shown without a time, below the cards that have one), up to 20; the file is then renamed to `copy_pins.tsv.old` (kept, not deleted; lines past 20 are only there). The old red pins were RAM only and could not be moved.
- Conversion: `CopyHistory` (こぴー → コピー候補, "コピー候補の数（0でオフ）") is RAM only now: no pinned items, no `copy_pins.tsv`, no "コピー候補（ずっと保存）" label; `CopyHistory::MaybeLoadFile / FlushIfDue / SetPersistenceEnabled / Pin / IsPinned` are gone.
- Settings: the box with the old blue-pinned texts is gone; one line under コピー棚: "棚の画鋲を押した項目は、再起動しても棚に残ります（変換候補には出ません）。" "カードをすべて閉じる" closes the unpinned cards only (label "留めていないカードを閉じる" while some are pinned). Switching the shelf off empties it in RAM only; the pinned cards come back when it is switched on.
- Not verified on a real PC.

Round 15b (same branch), after the owner tried it on a real PC: 「コピーしたら毎回右下に出るのが鬱陶しい人もいる」「全画面で使いたいとき、青いボタンを一時的に消すには？」.
- "コピーしたときに棚を開かない" (`run_with_you_copy_shelf_stay_closed`, field 1102, default false): a checkable item in the right-click menu of the handle / the shelf / the tray, and a checkbox in the settings dialog under コピー棚. When on, a copy only goes on the shelf: the handle's count goes up and glows (as for a download) and the shelf does not open (an already open shelf stays open). Opening by click / hover on the handle, drag-over, the language bar's 「コピー棚」 and the tray work as before. The menu writes the field through the converter (`SaveSettingField`, the same way as "コピー棚を使う"); the settings dialog adopts it when it was not changed there (`CopyOutsideFields` / `AdoptOutsideChanges`), so the two do not overwrite each other.
- "青いボタンをしばらく隠す" (same menus, after the separator): hides the handle and the shelf (also a shelf "pinned open") until the next copy, or until the shelf is opened on purpose (`OpenReason::kShow`: the language bar's 「コピー棚」, the tray, "コピー棚を開く"). With "コピーしたときに棚を開かない" on, the next copy brings back only the handle with its count. A finished download does not bring it back. Not saved (`hidden_by_user_`, RAM only; a restart, or switching the shelf off, shows it again). No timer.
- Not verified on a real PC.

## Round 16: コピー棚 search, 画面から取る, まとめて貼る, 定型文
Branch `sakiyomi-r16-paco` (not the same round as "Round 16: 英数 (Caps Lock) / 変換 key cycle" below, which came from another thread). Owner, after looking at paco.tools: 「この機能俺も入れたい」「初見で操作できるようになおかつスマート」「全部入れたいけど　コピー棚に。でもスマートに入れていただきたい」「3番はやめよう　6は後回しでいいよ」. Built: search, screen text, multi-paste, templates. Not built: hold a key + V to paste (#3, dropped), editing a picture / color codes, opening the shelf at the caret, editing before paste (#6, later). No general hint line on the shelf (the owner removed 「クリックでコピー、ドラッグで貼り付け先へ」 earlier).
- Search (「検索欄を出す」, `run_with_you_copy_shelf_search`, field 1111, default on): an always-visible box under the header (magnifier, gray 「検索」 while empty, × to clear). The cards are filtered as you type; matching ignores upper / lower case, full / half width and katakana / hiragana (`FoldForSearch`, half-width kana with their voiced marks too); words separated by spaces must all match (`CardMatches`). It looks at the text of text cards, the file names (not the folders) of file cards, and the text read from picture cards. No match: 「見つかりませんでした」. Esc in the box clears it (then clears the chosen cards, then gives the keyboard back to the app). A click in the box makes the shelf take the keyboard (like the in-place edit); the words are cleared when the shelf closes and when a new copy comes in (unless the box has the keyboard). The auto height of the shelf follows all cards, not only the ones found, so the shelf does not jump while typing.
- Text in pictures: read with Windows' own OCR (`Windows.Media.Ocr`, offline, raw WinRT ABI through WRL; `src/win32/copy_shelf/copy_shelf_ocr.*`). Japanese recognizer if installed, otherwise `TryCreateFromUserProfileLanguages`. One background thread (lowest priority, started on the first job, gone after two idle minutes), one picture at a time, each picture once per session (only while the search box is on). The text of a pinned picture is saved as a 6th field of its `i` line in `copy_shelf_pins.txt` (older versions ignore it), so it is not read again after a restart. Lines are joined with a newline; spaces between Japanese characters are removed (`JoinOcrLines`).
- 画面から取る (「画面から取るボタンを出す」, `run_with_you_copy_shelf_screen_text`, field 1112, default on): a header button left of ×. The shelf and the handle hide, the whole virtual screen is captured (all monitors), and a full-screen top-most overlay shows it dimmed with a crosshair and 「文字を読み取る範囲をドラッグしてください（Esc でやめる）」 at the top of the monitor under the mouse. Drag a rectangle (the inside is shown undimmed with a blue frame); Esc, right-click or switching to another window cancels; a plain click lets you drag again. The part is read on the OCR thread (normal priority; made 3x / 2x larger when it is short), the shelf comes back with 「文字を読み取っています…」, then the text goes on the clipboard (as the shelf's own copy) and on top of the shelf as a new card with 「コピーしました」. No text: 「文字が見つかりませんでした」. No OCR on this PC (no recognizer language): 「この PC では文字の読み取りが使えません。Windows の設定で日本語の言語パックを追加すると使えるようになります。」 (once known, the button shows this at once, without the overlay). The full-screen check is skipped while the overlay is up.
- まとめて貼る (「まとめて貼る」, `run_with_you_copy_shelf_multi_paste`, field 1113, default on): text cards have a circle at their left (seen under the mouse, or on all text cards once one is chosen); a click on it, or Ctrl+click on the card, chooses / unchooses it; Shift+click chooses the range from the last one. Chosen cards are tinted and show their number in the order of choosing. A bar at the bottom: 「まとめて貼る（N件）」 and 「選択をやめる」. Pasting joins the texts in that order with a newline (`kMultiPasteSeparator`, one constant), puts it on the clipboard without a new card, and sends Ctrl+V to the app that has the keyboard; if the shelf itself has the keyboard (the search box was in use) it only copies and says 「コピーしました」. Esc clears the choice (a hot key held only while cards are chosen and the mouse is over the shelf). Picture and file cards have no circle.
- 定型文 (「定型文」, `run_with_you_copy_shelf_templates`, field 1114, default on): right-click a text card → 「定型文にする」 / 「定型文をやめる」. A template is pinned (kept after a restart, counts toward the 20 pinned cards, 「留められるのは20件までです」 when full; taking the pin off ends the template) and shows a 「定型文」 badge. Saved as an `s` line in `copy_shelf_pins.txt` (older versions skip it). Blanks are written `{名前}` or `｛名前｝` (name 1–30 characters; nested braces, code and JSON stay as written). A template without blanks shows the gray line 「{宛名} のように書くと、使うときに穴埋めできます」 and copies / drags as before. A template with blanks opens a small box under the card on click or drag: one field per name (up to 8), the first focused, Tab / Shift+Tab move, Enter or 「コピー」 copies the filled text (no new card), Esc or 「やめる」 closes it; it also closes when you click elsewhere or go to another window. Templates are not conversion candidates. With the switch off, templates act as plain pinned cards.
- Each switch off hides only its part. Settings: four checkboxes under コピー棚 in the sakiyomi tab (all on by default). The shelf reads them when settings are applied.
- Model tests (Linux): `SearchTest`, `OcrTextTest`, `MultiPasteTest`, `TemplateTest` in `copy_shelf_model_test.cc`.
- Not verified on a real PC (OCR compiled on CI only; whether a Japanese recognizer is present depends on the PC's language packs).

## Round 9: update guidance
Owner's report: after "新しい版があります。ダウンロードして入れますか？" → はい,
nothing showed during the download, then the standard Windows Installer window
and the Windows confirmation (UAC) appeared without warning, a "使用中なので
閉じてください（Mozc …）" list and a restart request came, and nothing said
that it was done.

**One window for every step** (`gui/tool/sakiyomi_update_win.cc`, Qt, in
`mozc_tool --mode=update_check`). Small, bottom right, always on top; it comes
to the front once when opened (the person just pressed the button) and is
never activated again. Steps: "更新があるか確認しています…" → "新しい版があります。"
with "今の版：… → 新しい版：…" (build ids shown as local date and time,
`BuildIdForPeople`) → "ダウンロードしています… 42%" (thin bar; "やめる") →
"ダウンロードできました。次に Windows の確認画面が出ます。『はい』を押してください。"
→ "インストールしています…" → "更新が終わりました（再起動は不要です）。". No
yes/no questions; the buttons say what they do ("ダウンロードして入れる",
"インストールを始める", "もう一度試す", "ブラウザで開く", "閉じる", "設定を開く").
Error codes (WinHTTP, msiexec exit code, the log path) are only under "詳しく".
When Windows reports no internet connection at all, the browser is not
offered. All texts and the result mapping are in `base/sakiyomi_update.{h,cc}`
(`CheckFailedMessage`, `DownloadFailedMessage`, `InstallMessage`, ...), tested
in `base/sakiyomi_update_test.cc` on Linux.

**Download progress.** The HTTP chain is unchanged (WinHTTP with four proxy
ways → WinINet → curl.exe; https only; trusted URL check; SHA-256). The size
comes from the release JSON (`"size"` of the msi asset, new in
`ParseLatestRelease`), else from Content-Length (WinHTTP / WinINet); curl's
progress is the size of its temporary file, polled every 300 ms. A size that
differs from the JSON size fails the download. "やめる" (or closing the window)
stops the chain between attempts and inside the read loops; curl is
terminated. The download runs on a worker thread; results come back to the
window with `QMetaObject::invokeMethod` (queued).

**Install without the installer window and without a restart.**
- The update window runs from a copy: `mozc_tool --mode=update_check` copies
  `mozc_tool.exe`, `Qt*.dll`, the C++ runtime DLLs and `platforms\` to
  `%TEMP%\sakiyomi-update\run\` and starts the copy with `--update_runner`
  (it waits until the copy holds the "running" mutex; a copy that fails to
  start, for example a missing DLL with error boxes switched off, makes the
  original show the window itself). So no file of the install folder is in
  use by the window during the install. When the window ends, the installed
  `mozc_tool --mode=update_cleanup --update_wait_pid=<pid>` removes the copy.
- Before msiexec (without administrator rights): the copy shelf is asked to
  quit (named event `Local\SakiyomiCopyShelfQuit`, constants in
  `base/sakiyomi_process_names.h`), the converter gets the normal Shutdown
  command (it saves learned data), the renderer is shut down, other
  `mozc_tool` windows (settings, word register, ...) get WM_CLOSE, then up to
  8 seconds for everything whose program file is in the install folder to
  end, then the rest is terminated. The cache service is a Windows service and
  is stopped by the msi itself (ServiceControl).
- `msiexec /i "<msi>" /qn /norestart REBOOT=ReallySuppress
  MSIRESTARTMANAGERCONTROL=Disable /L*v "%TEMP%\sakiyomi-update\install.log"`,
  started with `ShellExecuteEx` "runas" (the Windows confirmation), waited for
  on the worker thread. The package also sets `MSIRESTARTMANAGERCONTROL=Disable`
  (`installer_oss_64bit.wxs`): Restart Manager must never offer to close the
  person's applications (the input method DLL is loaded in every one of them;
  the versioned TIP copies make that unnecessary).
- Exit codes: 0 done; 3010 / 1641 done, old files go at some later restart
  ("今すぐの再起動は不要です"); 1223 (UAC "いいえ") / 1602 declined; 1618 another
  install runs; anything else failed ("今までの版をそのまま使えます", log under
  "詳しく", "インストールの記録を開く"). After any of them the converter, renderer
  and copy shelf are started again from the install folder
  (`mozc_broker --mode=prelaunch_processes`, as at logon). On success, if
  sakiyomi windows were closed, "設定を開く" is offered.
- `%TEMP%\sakiyomi-update\sakiyomi.msi` is deleted when the window closes
  (success or not); `install.log` is deleted on success and kept on failure.
  "もう一度試す" after a declined / failed install reuses the downloaded file.
- The `ShutdownServer` custom action (runs before InstallValidate, also for an
  msi run by hand) now also signals the copy shelf quit event and stops a
  `mozc_broker.exe` still running from the install folder.

**Why "閉じてください" appeared.** Windows Installer (InstallValidate) lists
programs that hold a file of the package. `ShutdownServer` already stopped
the converter, the renderer and Zenz, but not: a `mozc_tool` that was still
open (settings dialog, the monthly notice, the tour), a long-running
`mozc_broker` (the copy shelf's future home), and, for the first update from a
build older than the versioned TIP copies, every application that loaded
`mozc_tip64.dll` from the install folder. A converter or renderer started
again by typing during the install is the remaining case; with `/qn` it is
not asked about: Windows Installer replaces the file in use and answers 3010,
which the window reports as done.

**Settings dialog.** A "更新を確認" button on the sakiyomi tab starts the same
window. While it works the button reads "更新を確認しています…" or, once the
person chose to update, "更新しています…" (it looks at the two mutexes of the
window, once a second, only while an update runs).

**One repository constant.** `base/sakiyomi_urls.h` has
`SAKIYOMI_GITHUB_REPOSITORY` ("riririyo/run-with-you-ime"); the update API URL,
the download prefix, the latest-release page, the issues page and the small
AI model URL are made from it. A rename of the GitHub user is one line. The
trusted-URL check accepts exactly what it accepted before (tested).

**Not verified on a real PC yet** (needs Windows): the runner copy starting
from `%TEMP%` (policies that forbid programs in the temp folder make the
window run from the install folder instead), stopping the processes, the
elevated quiet install and the restart of the processes afterwards.

## Round 9: names and install folder

Every name a person sees on Windows now says sakiyomi, and the program
folder moved from `C:\Program Files (x86)\Mozc` to
`C:\Program Files (x86)\sakiyomi`. Settings and learned words do not move:
the profile folder (`%USERPROFILE%\AppData\LocalLow\Mozc`) and the registry
key `HKCU\Software\Mozc Project\Mozc` keep their names, because they come
from `kProductNameInEnglish` / `kCompanyNameInEnglish` in `base/const.h`,
which stay "Mozc" / "Mozc Project" on purpose. Nothing at run time depends on
the MSI's Manufacturer or on the shown product name.

### Shown names

| Where | Before | Now |
| --- | --- | --- |
| Apps / Programs and Features: publisher | koyasi777 | SUZU（元: koyasi777 / Google） |
| File properties: company, copyright | koyasi777, "Portions Copyright Google LLC" | SUZU（元: koyasi777 / Google）, "© 2026 SUZU, © 2026 koyasi777, © 2010-2026 Google LLC." |
| File properties: description | "Mozc ..." / "sakiyomi TIP Module" | sakiyomi 変換エンジン, 候補ウィンドウ, ツール, 入力モジュール, コピー棚・起動補助, キャッシュサービス, インストール補助, 予測の部品 (Zenz) |
| Services | Mozc Cache Service | sakiyomi キャッシュサービス (internal name SakiyomiCacheService) |
| Task Manager startup list | Mozc Prelauncher | sakiyomi |
| Firewall rules | Mozc Offline - Block ... outbound | sakiyomi Offline - Block ... outbound |
| TSF / language bar names | Mozc | sakiyomi (TSF description, configuration item "sakiyomi の設定", search candidate provider, reconversion, touch keyboard) |
| Help menu | github.com/koyasi777/mozkey | `sakiyomi_urls::kRepositoryUrl` |
| Status badge (symbol style) | M | s |

LICENSE, THIRD_PARTY_NOTICES and the license page are unchanged.

### Why the cache service has a new internal name

Windows Installer derives each component's ID from its target path. The
new folder gives every component in it a new ID, so when the old package is
removed during the upgrade it also removes everything that belonged to its
components, including the service it installed. If the new package installed
a service with the same name "MozcCacheService", the old package's removal
(which runs right after the new install, see below) would delete it again.
So the service is now `SakiyomiCacheService`. Its earlier setting (for
example "disabled") is carried over: `BackupStateAsString` reads the old
service when the new one does not exist yet.

### How the upgrade from a "Mozc" folder works

The MSI keeps its UpgradeCode, so every earlier build is upgraded in place.
The order inside the install script:

1. `ShutdownServer` (before the install) stops the running programs in the
   old folder, as before.
2. `InstallFiles` writes the new files into the new folder.
3. `RegisterTIP64` registers the input method from the **new** folder. It
   used to run after the old package was removed; it now runs before. The
   registry key of the registered input method is where every sakiyomi
   program looks for the install folder (`SystemUtil::GetServerDirectory`),
   and the input method in an open application gives up for the rest of that
   application's life if it cannot start the converter. So the registry must
   never name a folder whose files are already gone. The old package does
   not touch the registration when it is removed for an upgrade.
   Deferred actions get the folder from the package (`[MozcDir]`), not from
   the registry, because the registry still names the old folder until here.
4. `StopLegacyFolderPrograms` stops sakiyomi programs that were started
   again from the old folder by typing during the install (only programs
   whose file lives in that folder).
5. `RemoveExistingProducts` removes the old package: its files, its service
   MozcCacheService, its "Mozc Prelauncher" startup value and its old
   firewall rules. The new package also removes a leftover
   "Mozc Prelauncher" value itself.
6. `RestoreServiceState` starts SakiyomiCacheService (with the carried-over
   setting), then the firewall rules are written for the new folder.
7. `CleanupOldTipFiles` (commit) cleans the old folder.

Open applications keep the old input method DLL loaded (a copy that
sakiyomi made itself, not tracked by the MSI). It reads the registry on each
start of the converter, so it starts the converter from the new folder. That
copy cannot be deleted while it is loaded; it is deleted at the next restart
of Windows (`MoveFileEx` with `MOVEFILE_DELAY_UNTIL_REBOOT`). No restart is
asked for and none is needed.

### What is deleted in the old folder

Only in a folder that is the folder registered before this install, or
`<Program Files (x86)>\Mozc` when it holds no `mozc_server.exe` (another
program called Mozc may live there), never the new folder, never a folder
that is a link, and never a folder the registered input method lives in:

- files with sakiyomi's input method DLL names (`mozc_tip32.dll`,
  `mozc_tip64.dll`, `mozc_tip32_<16 hex>.dll`, `mozc_tip64_<16 hex>.dll`),
  now or at the next restart when in use;
- the sub folders `tip`, `models`, `licenses`, `documents`, `platforms` and
  the folder itself, each only when it is empty (`RemoveDirectory`; when it
  fails, a delete at the next restart, which Windows also does only for an
  empty folder).

Any other file stays, and then the folder stays too. The uninstall
(`RemoveVersionedTipFiles`) does the same for an old folder that is still
there.

### If the install fails

- Fresh install: `RegisterTIPRollback64` unregisters the input method, as
  before.
- Upgrade: the old package's own rollback puts its files back, and
  `RestoreTipRegistrationRollback` registers the input method DLLs that were
  registered before the install (saved by `SaveCustomActionData`), when both
  files exist. A failed upgrade can leave one input method DLL copy in an
  otherwise empty `sakiyomi` folder (the old package's rollback registers a
  copy in the folder the registry names at that moment); it does no harm and
  is removed by the next successful install.

### Not verified on a real PC yet

The CI builds the MSI but does not install it. Still to check on Windows:
the upgrade from a build with the "Mozc" folder with applications open
(typing keeps working during and after it, no restart prompt), that the old
folder is gone after the next restart, that the service shows as
"sakiyomi キャッシュサービス" and keeps a "disabled" setting, that Task
Manager's startup list shows one "sakiyomi" entry, and that a rolled-back
upgrade leaves the old version working. If an upgrade from an old version
ever fails, uninstall sakiyomi in "アプリ" and install the new version.

## Round 9: words and behaviour

Owner feedback after using round 8. Names, plain words, and small behaviour
fixes in the settings, the tour, the notices and the モジレコ window. Branch
`sakiyomi-r9-words` (on top of `sakiyomi-r9`). The installer, the .rc files,
the service names, the language bar menu labels, the help link and the status
badge were done in a parallel branch; leftovers there are listed at the end.

**Names used in everything people see.**
- コピー棚: the shelf. コピー候補: copied text offered as conversion
  candidates (settings: "コピー候補の数（0でオフ）").
- モジレコ (all katakana): the record of typed and deleted text. The first
  mention on a screen reads "モジレコ（打った文字の記録）". Replaces ドラレコ and
  打った文字の履歴.
- グレーの文字: the gray text (was 灰色 / うすいグレー).
- The product is "sakiyomi" (lower case), never サキヨミ.
- In the settings, Mozc / Mozkey in Japanese text became "通常の変換" (the
  ordinary conversion) or "sakiyomi" (for example "sakiyomi 標準の入力規則",
  "Zenz 学習（通常の変換の履歴）", "sakiyomi が動いているときに使えます。", the
  status colour item "通常の変換"). English source strings and the credit
  lines (About: "本ソフトは Mozc / Mozkey（BSD-3）をもとにしています", the
  license page, "せおと配列 … (Mozc-derived rules)") are kept.

**Master switch (E1).** The top check box of the sakiyomi tab is now
"sakiyomi の機能をまとめてオフ". It is the existing `run_with_you_continuation`
(1069) shown the other way round; no new config field. Checked, it stops the
next-word list, the グレーの文字, the typo fix, rewrite suggestions, number
formatting, English candidates, 自分の情報, hiragana first, コピー候補 and the
Zenz topic hint, and greys out every item below it (each item keeps its own
setting and comes back as it was). Live conversion and Zenz correction are
not touched. The server already checked this field everywhere except the
typo fix (`Session::MaybeApplyTypoFix`); that check was added. Tests:
`RunWithYouRewriterTest.MasterSwitchStopsEveryHelper`,
`InlineCompletionSessionTest.OffWithTheMasterSwitch`,
`RunWithYouSessionTest.NoTypoFixWithTheMasterSwitchOff`.

**Settings tab layout.** The sakiyomi tab scrolls (`QScrollArea`) and is
grouped under headings: 続きの言葉, グレーの文字, そのほかの機能, コピー棚, 月末まとめ,
モジレコ（打った文字の記録）, 自分の情報, 更新, 詳しい設定. File names appear only
under 詳しい設定. Reset buttons say what they reset ("学習した内容を消す…",
"出さないと決めた言葉を消す…", "貼って覚えさせた内容を消す…").

**自分の情報 from the menu (E2).** The menu item opens
`config_dialog --config_tab=my_info`: the sakiyomi tab, scrolled so that the
自分の情報 heading is at the top, with the first empty value selected. When the
settings window is already open, the new process posts a registered message
("SakiyomiConfigDialog.ShowMyInfo") to a message-only window
("SakiyomiConfigDialogHost") of the open one, which then does the same (the
Qt build has no QLocalSocket / QSharedMemory).

**Empty readings (E9).** Saving with a 自分の情報 row that has a value but no
reading stops with "自分の情報に、読みが空の行があります（「…」）…" and selects
that cell; nothing is saved until it is fixed (before, the row was dropped
silently).

**Settings saved while another window changed a setting (E10).** The copy
shelf's tray menu and the モジレコ window change `run_with_you_copy_shelf`,
`run_with_you_typing_history` and `run_with_you_typing_history_exclude_apps`
by themselves (compare-and-set of one field). The settings window used to
answer "編集中に sakiyomi の設定が更新されました" on the next save. Now, when only
those fields (and the server's metadata) differ, the window takes the new
values for the controls the person did not change in this window and saves
again; a value changed in the window still wins. The same happens each time
the settings window becomes active again (`changeEvent`). Anything else that
changed still gets the old message.

**モジレコ window (E3).** Title "モジレコ（打った文字の記録）". While recording
is off it says so in red with a button "モジレコをオンにする" (sets the one field
through the server). Below the list, "記録しないアプリ": every app of the setting
(checked) and every app seen in the record (not checked), one check box each,
saved at once; a field to add another app. The settings box with the same
list stays.

**貼って覚えさせた内容を消す (E5).** A new button. Pasted phrases live in the shared
input history, so it asks: "言葉のつながりだけ消す" (deletes
`continuation_personal.tsv`) or "入力履歴もいっしょに消す" (also clears the
input history through the server). The paste window no longer tells people
to delete a file by hand.

**Tour (E4, E6, E7).** Title "sakiyomi はじめに". Page 1 says "グレーの文字" and
"キーは設定の sakiyomi タブで変えられます"; page 2 names the real menu item
"「この候補を出さない」"; page 4 adds "月末まとめ：月末に、その月のまとめ（打った文字
数など。打った中身は保存しません）を作ります。" The marker `welcome_shown.txt` is
written by the tour window when it is really on the screen
(`FirstRunWelcome::MarkShown`), not by the server when it tries to start it.
A start that failed is tried again on a later key (3 times per server
process), and a later server process tries again. Opening the tour from the
menu also writes the marker.

**All sakiyomi notices: on top, no focus, not over full-screen apps.** The
automatic tour (`--mode=welcome_first_run`) and the monthly toast use
`WindowStaysOnTopHint` + `WA_ShowWithoutActivating`, and check
`SHQueryUserNotificationState` (busy, Direct3D full screen, presentation
mode) every 1-2 s: hidden while such an app is in front, shown again after.
The toast counts its 30 s only while shown and gives up after 2 hours of
waiting; the tour gives up after 4 hours without writing the marker. The copy
shelf already did this.

**Monthly recap (E4).** Stays on by default. The toast title is
"先月のまとめができました" (the data is last month's).

**kMozcTool (E8).** The tour and the monthly toast are started with
`kMozcTool` ("mozc_tool.exe"); "mozc_tool" without ".exe" made CreateProcess
fail. (The copy shelf already used it.)

**Small AI (E11).** Still paused. Its widgets in the settings are made but
never added to the page, the 2-second status timer does not run, and the
status file is not read (`kSmallLmPaused`, with a comment on how to resume).
The language bar has no item for it, so the strings of
`--mode=small_lm_toggle` / `small_lm_download` cannot be reached from the UI.

**Plain words (F).**
- Learned notices are sentences: "notepad では、「かのじょ」を「かのじょ」にすると
  覚えました", "memo では、数字にカンマを付けないと覚えました", "「saiyop」は「最初」の
  打ち間違いだと覚えました". The app name drops ".exe"; a site in a browser reads
  "x（chrome）".
- About: "Copyright 2026 SUZU（元: koyasi777 / Google）。一部 Copyright 2026
  koyasi777、Copyright 2010-2026 Google LLC。"; the links open sakiyomi's GitHub
  page and its issue list (`base/sakiyomi_urls.h`). Zenz status reads
  "停止（予測の部品が見つかりません）" / "動作中" / "待機中（最初の変換で起動します）";
  file names and reason counts are on a small gray "詳しく:" line below.
- Encrypted data is described the same way everywhere: "暗号化して、このPCの
  中だけに保存します".
- Translations: the `.qm` files are checked in, not built. They were
  regenerated from the `.qtts` files with Qt's `lrelease` (PySide6 6.x; it
  reproduces the old files byte for byte).

**Leftovers in the other branch's files** (not changed here): the language bar
label `IDS_TYPING_HISTORY` "ドラレコ（打った文字の履歴）" and the unused
`IDS_SMALL_LM` in `win32/tip/tip_resource.rc`; the description of
`mozc_cache_service.rc` ("Mozc の辞書を…"); `custom_action.rc`
("Mozc インストーラー"). The internal header line of the typing history file
("# sakiyomi: typing history (打った文字の履歴).") is not shown to anyone and
stays, so old files read the same.

**Not verified on a real PC yet** (needs Windows): the message-only window for
自分の情報, the full-screen checks, the tour without focus.

## Round 10 (2026-12-16): context test, gray text after Space, owner's cuts

### Context test (`--pass=ctx` in `sakiyomi_eval`)
Checks whether a sentence committed earlier changes a homophone. Each case is
run three ways: `none` (nothing before), `field` (the sentence only as text in
the input field, empty topic memory) and `typed` (the sentence typed and
committed word by word through the session, so the topic memory fills the way
it does on a PC). After that the probe is typed, the live result is read, then
Space converts and the ranks of the wanted word and its rival are written.
Cases: 設定画面のオプションを見直した。→ きのうをふやしたい (want 機能),
新しいアプリを入れた。→ same probe, a control (きのうはいそがしかった, want
昨日), デザインの色と文字の大きさを直した。→ しかくてきにわかりやすい (want
視覚的), 簿記の試験を受けた。→ しかくてきにゆうりだ (want 資格的).
It runs in `sakiyomi-eval` (Zenz off, config all) and in `sakiyomi-zenz-eval`
(configs all, zenz, zenz_notopic; dispatch with `only_context` to run only it).

### Gray text after Space (replaces stage 3 rules)
- Nothing gray while typing. While typing, the session only notes the source
  (the history entry that the reading starts).
- After the first Space conversion, when the whole reading is kana with no
  romaji tail and the source still fits, the next word of that source is shown
  gray after the conversion, in the value form (今日は → いい天気). Not while the
  candidate window is open (second Space).
- The accept key (Enter by default, setting unchanged) commits the conversion
  and the gray text together, and the next-word list follows from both.
- Any other key does what it always does. Typing a character commits the
  conversion without the gray text and starts the new reading; Backspace and
  Esc are the usual ones.
- Not done: confirming by a click on the gray text.
- Undo after such a commit is off; the gray words are not put in topic memory.

### Removed / moved
- 「この候補を出さない」: gone from the candidate right-click menu and the
  first-run tour, and Ctrl+Delete on the next-word list no longer hides a
  word (keymap rows removed). The session commands stay, so an old custom
  keymap still loads. Words hidden before stay hidden; settings > そのほかの機能
  > 「前に出さないと決めた言葉を元に戻す…」 brings them back.
- 過去の文章を貼って覚えさせる: kept, moved from 続きの言葉 to a new
  その他の機能 box (round 11: merged into そのほかの機能), and out of the
  first-run tour.

### Not verified on a real PC yet
Everything in this round (gray text display after Space, the menu, settings).

## Round 12 (2026-12-16)

- 月末まとめ: finished months are kept in `monthly_recap_archive.dat` (sealed
  like the rest, aggregates only, the last 12 months; `MonthlyRecap::kKeptMonths`).
  The window lists every stored month and compares the chosen month with the one
  before it: characters typed (+/- and %), the top apps' share then and now, and
  the words that are new in the top 12. The saved picture shows 「先月より +N%」
  when the month before is stored. 「まとめに使ったデータを消す」 also deletes
  the archive.
- モジレコ: retention choices are now 30分 / 1時間 / 24時間 (default, unchanged)
  / 3日 / 7日 / 30日 (max 43200 minutes). At most 100,000 entries are kept, and
  a long history is written less often (0.8 s, 3 s or 8 s gather by size).
  Passwords stay ＊.
- Notices: credits_en.html (opened from the about dialog) now also lists
  llama.cpp (MIT), Tatoeba (CC BY 2.0 FR, continuation tables) and chiVe
  (Apache 2.0, topic clusters), and after Qt's LGPL v3 the GPL v3 text and
  where to get the Qt 6.9.1 source. The publisher (MSI Manufacturer, file
  CompanyName) is "SUZU" alone; the copyright lines still name koyasi777 and
  Google.
- 標準変換 (was ふつうの変換モード; `run_with_you_plain_mode`, 1101): an item in the あ / A
  menu and in the tool menu (「標準変換（オン/オフ）」, mozc_tool
  `--mode=plain_mode_toggle`, which says in a message box what it did). While
  on, `SessionHandler::PlainModeConfig` gives the sessions and the engine a copy
  of the config with the master switch, live conversion, Zenz and
  `use_history_suggest` off (dictionary predictions stay). The saved settings
  are untouched, and GetConfig still returns them. The copy shelf keeps
  working; モジレコ and 月末まとめ keep their own settings.
- Checked: the gray text no longer appears while typing (round 10), so the
  owner's "Backspace brings the continuation back" loop is the pre-round-10
  behaviour. The version and build id are in 「sakiyomi について」 (round 9).
- Update window wording: 「更新の準備をしています…」 and 「sakiyomi を更新しています…」
  (was インストール…). The owner saw Windows Installer's own "Windows が
  sakiyomi を構成しています" dialog: that is the pre-round-9 updater, which ran
  msiexec with its full UI. Since round 9 msiexec runs with /qn and only this
  window shows; the first update from an old build still runs the old updater
  once.
- The MSI sets REBOOT=ReallySuppress itself (SetProperty, not on removal), so
  msiexec with its own window (a download installed by hand, or the old
  updater) no longer asks for a restart either. The owner's restart prompt at
  00:23 was that old updater's last run.
- 月末まとめ: every finished month with anything recorded gets its recap and
  the notice (the 200-character minimum is gone; the owner wants the app to
  match the site). Words and phrases are kept as before.

## Round 11 (2026-12-16): Space goes back to the reading first

> Changed on 2026-12-24 (see "Space opens the candidates" at the end): Space on
> a shown conversion opens its candidates. 「もしかして」 still comes first.

Owner's decision: while typing, if what is shown is already converted (live
conversion, with or without a Zenz result), the first Space goes back to the
plain reading, with nothing converted. The second Space starts the ordinary
conversion (and the gray text, if on, shows after it).

- New conversion command `RevertLiveConversionToKana`
  (`Session::RevertLiveConversionToKana`). All built-in keymaps bind it to
  `ZenzConversion Space` (was `RevertZenzToMozc`) and `LiveConversion Space`
  (was the ordinary `Conversion Space ConvertNext`).
- A visible Zenz result is recorded as rejected, as Space did before.
- When nothing is converted (the shown text is the reading), Space is
  ConvertNext as before. A Zenz result forced by hand on an ordinary
  conversion (live conversion off) keeps the old Space: back to the Mozc
  conversion. `RevertZenzToMozc` stays for custom keymaps.
- Settings: the round 10 「その他の機能」 box is merged into the end of the
  older 「そのほかの機能」 box (one box).
- 「もしかして」 first (owner's decision, same round): when SuggestTypos has a
  word for what is typed (the same rule as the 「もしかして」 candidate), the
  first Space shows that word (as composition text, before any Zenz or live
  result; a visible Zenz result is recorded as rejected), the second Space
  gives back the reading as typed, the third is the ordinary Space.
  `Session::MaybeHandleSpaceDidYouMean` runs in SendKey before the keymap.
  Any other key ends the cycle. Without such a word the rule above applies.

### Not verified on a real PC yet

## Round 13 (2026-12-17)

- 月末まとめ shows at the end of the month (the download site says 「月末に」),
  even with no typing: `MonthlyRecap::CheckMonthEnd()` runs on the server's
  regular cleanup (`SessionHandler::Cleanup`, sent by the session watchdog
  every few minutes), so the recap of the finished month is announced within
  a few minutes after midnight on the 1st. If the PC was off, it shows when
  sakiyomi starts next. Before, it waited for the first typing of the new month.

## Round 14 (2026-12-17)

- あ/A right-click menu (tray, `tip_lang_bar.cc` kInputMenu for Win8+, and the
  old language bar's tool button) in three groups: input modes | コピー棚,
  月末まとめ (new, `kMonthlyRecap` → `mozc_tool --mode=monthly_recap`),
  モジレコ, ふつうの変換モード | sakiyomi の設定, 更新を確認, sakiyomi について.
  The features follow the order and names of the sakiyomi tab.
- Moved into the settings: 辞書ツール (辞書 tab, button now 「辞書ツールを開く...」),
  単語登録 (new 「単語登録…」 button under it), 自分の情報 (sakiyomi tab, as
  before), はじめに and ヘルプ (new 「使い方」 section on the sakiyomi tab).
  The sakiyomi tab opens with a line on how it ties in with the menu.
- The month-end popup of 月末まとめ is unchanged.

## Round 15 (2026-12-17): first real-PC feedback

- Garbled app names (月末まとめ「よく使ったアプリ」, モジレコ): in
  `SessionHandler::ObserveTypingHistory` the app name was taken as
  `absl::string_view app = found ? "" : it->second;`. The two branches have
  type `const char*` and `std::string`, so the expression made a temporary
  `std::string` that died at the end of the line; the view then pointed at
  reused memory. Now the view is bound to the map's own string. Because of
  this, 「記録しないアプリ」 could also fail to match in earlier builds.
  `TypingHistoryLog::CleanAppName` drops names that are not well-formed UTF-8
  or hold control characters, when data is read and when it is counted, so
  the garbled names already stored disappear.
- Settings notes (`add_note` in the sakiyomi tab) were a fixed `#5F6673`,
  almost invisible on the dark Windows theme. They now take 70% of the
  dialog's text color over its window color.
- Privacy wording: 「このPCの中だけ」 and similar phrases replaced with
  「端末内に保存します」 / 「端末内で処理し、外部には送信しません」 in the
  settings, 月末まとめ, モジレコ, the welcome guide and the paste-learning dialog.
- 「sakiyomi について」: the gray 「詳しく」 line (Zenz reason-code counts) did not
  fit and could not be scrolled; removed. Only a missing part is still named.
  The lower part is 36 px taller so the three-line Japanese copyright shows.
- 「もしかして」 with Caps Lock on: Windows sends the CAPS toggle state as a
  modifier with every key, so the first Space was not taken as a plain Space
  and the word only came with the third Space (revert, convert, next
  candidate). `MaybeHandleSpaceDidYouMean` now ignores CAPS.
- Numbers (scholarship numbers, IDs): the number as typed is always the first
  candidate; the comma form ("12,345") is the second. Cause: sakiyomi's own
  number style put the comma form first for 4+ digits by default, and Mozc's
  remembered number style (CharacterFormManager last style) then promoted the
  comma form for every later number once one comma form had been committed.
  Both now keep only the width part; comma choices are no longer learned.

## Round 16: 英数 (Caps Lock) / 変換 key cycle, 標準変換

- The plain mode is now called 標準変換 everywhere it is shown (あ / A menu
  item, its message boxes). Normal typing stays in sakiyomi; 標準変換 is for
  the odd word.
- ms-ime.tsv, Precomposition only: `Eisu CycleSakiyomiMode` (was
  ToggleAlphanumericMode) and `Henkan ReconvertSelectionOrCycleSakiyomiMode`
  (was Reconvert). Both go round あ → A → 標準変換 → あ. While typing or
  converting the keys keep their old work (変換 converts, 英数 toggles あ/A).
- `Session::CycleSakiyomiMode`: あ → A is only the input mode. A → 標準変換 and
  標準変換 → あ set `Output.sakiyomi_plain_mode` (2004) and a notice
  (「標準変換にしました」/「sakiyomi に戻しました」).
  `SessionHandler::ApplyPlainModeRequest` turns it into Output.config (a copy
  of the saved config, not the plain session copy) for MaybeUpdateConfig, so
  the setting is saved and all sessions follow it.
- 変換 with selected text still reconverts (the rewrite menu): the session
  answers with the callback RECONVERT_SELECTION_OR_CYCLE_SAKIYOMI_MODE; the TIP
  checks the selection like the Space callback, and only with nothing selected
  sends SessionCommand CYCLE_SAKIYOMI_MODE and applies that output.
- Gray inline text color: a change was made and reverted before any release
  (the owner had not asked for it). It is still COLOR_GRAYTEXT.

## Round 17: short swapped romaji on Space, Shift+Enter commits the reading

Branch `sakiyomi-r17` (from `sakiyomi-r16-paco`).

### A. Short swapped romaji (「もしかして」 on Space, never automatic)
- Owner's decision: a swapped-order typo is not corrected by itself; the
  corrected word comes as the 「もしかして」 word of the first Space (Space
  order stays: もしかして → reading as typed → ordinary conversion).
- Before: `SuggestTypos` only looks at 4+ letters, so "ak" (あk), "is" (いs),
  "ot" (おt), "uk" (うk) got no word and the first Space converted the
  reading with the leftover letter.
- Now `Session::MaybeHandleSpaceDidYouMean` (session.cc, `SwappedEndingFix`):
  when `SuggestTypos` finds nothing and the reading ends with exactly one
  leftover Latin letter right after a vowel, the two letters are tried the
  other way round with the same romaji table. If that converts to kana and
  leaves the kana before them unchanged, the kana is the word ("ak" → か,
  "is" → し, "ot" → と, "uk" → く, "ay" → や, "ow" → を). Not for n (ん), l / x
  (small kana). Any length up to 24 letters; the built-in word list
  (`SuggestTypos`) still comes first ("sakuar" → 桜, "mriai" → 未来).
- Readings with nothing left over (あく, いか, おかし, あき, おん) are not
  guessed: Space converts them as before; a swap there only comes from the
  learned corrections (`TypoLearned`), as before.
- The word is kana in the reading; Enter commits it, 変換 converts it. Space
  goes on to the reading as typed, then the ordinary conversion (round 11).
- Tests: `SpaceDidYouMeanTest.{ShortSwapWithALeftoverLetter,
  EnterCommitsTheSwappedKana, ShortSwapWithLiveConversion,
  RealWordsKeepTheirConversion, LongerSwapsStillShowTheWord}` in
  run_with_you_session_test.cc (key by key through `Session::SendKey`).

### B. Shift+Enter = commit the reading, no conversion
- `Session::MaybeHandleShiftEnterCommitReading`, first thing in
  `Session::SendKey` (before the gray text, the Space cycle and the keymap, so
  custom keymaps and the Suggestion-state `Shift Enter CommitFirstSuggestion`
  row do not apply while composing). Shift (left or right) alone; Caps Lock
  ignored.
- While composing (also with a live conversion or a Zenz result shown, after
  Space or Tab, on a 「もしかして」 word): live / Zenz state cleared, back to the
  reading, `CommitCompositionDirectly` (the reading in the input mode's script:
  ひらがな, カタカナ, 半角カナ...). On a 「もしかして」 word the reading typed before
  it is committed. The key is consumed, so the application gets no newline.
  No gray text with it.
- Nothing composed: not handled; the keymaps have no Precomposition binding,
  so `TestSendKey` passes it through and the application gets Shift+Enter as
  before (also when the "next word" list is shown).
- Same in 標準変換 (the handler does not look at the mode).
- Windows TIP: it eats a key only when the server consumes it (TEST_SEND_KEY
  consumes every key while composing) and never sends an Enter of its own, so
  nothing changed there.
- Tests: `ShiftEnterTest.*` in run_with_you_session_test.cc.

### Not verified on a real PC yet
- Both parts; only the Linux session tests ran them.

### Round 17b: taskbar mark in sakiyomi's blue square, English words typed key by key
- The Windows 8+ taskbar input-mode item (GUID_LBI_INPUTMODE, the non-menu toggle button) draws its mode text
  (あ, A, ア, Ａ, _A, _ｱ) in white on a rounded square of RGB(47, 91, 234), the blue of product_icon_langbar.ico,
  the same on light and dark taskbars: `TextIcon::CreateBadgeIcon` / `CreateBadgeIconWithPrivacyShield`
  (win32/base/text_icon.cc). Inset max(1, (size+8)/16) px, corner radius 22% of the size, square edges
  antialiased (4x4 samples). Text: ＭＳ ゴシック, grayscale antialiased, the font size shrinks from the inner size
  until the ink box fits 80% of the inner square; the ink box (not the font cell) is centered on whole pixels;
  coverage is stretched so the strongest stroke pixel is pure white. Straight (non-premultiplied) alpha: a probe
  in the preview tool shows DrawIconEx draws a 50% white icon pixel as 128 on black. The privacy shield is the old
  polygon, 1 px in from the right and bottom, white with a 1 px blue outline. 標準変換 shows the same mark (no
  separate look). Menu icons and the disabled X are unchanged (old adaptive text).
- `win32/base:text_icon_preview` + `.github/workflows/sakiyomi-icon-preview.yaml` (dispatch, and a reusable
  workflow that a dispatched windows.yaml run calls; pushes to main do not run it): PNGs of new and old marks at
  16/20/24/32 px on (32,32,32) and (238,238,238), artifact sakiyomi-icon-preview; the log has a STAT line per mark
  (badge box, text box, margin, white pixels). Also runs text_icon_test (CreateBadgeIcon).
- English words in hiragana mode (session test SpaceDidYouMeanTest.EnglishWordsTypedKeyByKey, RWY_ENGLISH notices
  in the Linux workflow): json -> JSON first on Space (English input exceptions preset); meeting (めえちんｇ) and
  readme (れあｄめ) get NO English word: the converter splits the reading into 4 segments and
  RunWithYouRewriter adds the English word only to a single whole-reading segment. Not fixed (needs a decision on
  merging segments).

## Renamed to mio (2026-12-22)

- Owner's decision: the product is now **mio** (ミオ, 水脈) and lives in `riririyo/mio-ime`. The history came along;
  `riririyo/run-with-you-ime` stays as the old home (branch `backup/2026-12-22-before-polish` is main before this).
- Changed: only names a person sees (Windows names, dialogs, menus, installer, file descriptions, README) and the
  repository in `base/sakiyomi_urls.h`.
- Not changed on purpose: the install folder `sakiyomi`, the service, mutex, window class, startup value and firewall
  rule names, file names of learned data, setting keys, source file names, this file's name. Moving them would put
  settings, learned words and the update path at risk for something nobody sees.
- Version: the run number starts again at 1 in the new repository, so `windows.yaml` builds 1.2.<run> there and
  1.1.<run> in the old one. Without that, Windows Installer refuses the new builds as older.
- Installed sakiyomi builds ask the **old** repository for updates. They only move over when the old repository gets
  one more release built from this code (its 「更新を確認」 then asks mio-ime). See the next section.

## Updates across the move and a later rename (2026-12-22)

How an installed sakiyomi becomes mio, and how updates go on when the GitHub user is renamed. The branch
`wip/upgrade-check` (`tools/upgrade_check`, runs on push) does it on a Windows machine of GitHub Actions: installs the
released a497f34, fills its folder, lets sakiyomi's own update window install a mio msi (GitHub's answers come from a
server on that machine), compares every file, and takes pictures of the windows. Write the run number of a Windows
build into `versions.sh` there and push. Not covered: a Japanese Windows, other applications open during the update.

- **The bridge.** sakiyomi asks `releases/latest` of `riririyo/run-with-you-ime` and takes only an msi from there. So
  the same msi that mio-ime released is put there **once**, as a release with the **same tag** (`build-<build id>`, the
  build id inside the msi; then mio finds itself up to date), marked latest, with the file named `sakiyomi.msi` (the
  download site links `releases/latest/download/sakiyomi.msi`). Do not push to main of the old repository afterwards:
  its workflow would release 1.1.x as the latest again.
- **Asked by number.** GitHub's answer always carries today's user name in its URLs. A build that trusts one name
  refuses every update after a rename, and one that trusts the old name for good would take an msi from whoever
  registers that name later. So mio asks `api.github.com/repositories/<number>/releases/latest`
  (`SAKIYOMI_GITHUB_REPOSITORY_ID`). The number survives renames and transfers and is never given to another
  repository. `IsTrustedRelease` checks the answer: file and page in one repository, the tag of that release, and under
  a name this build does not know the size and SHA-256 are required. No future user name is written anywhere.
- Never delete `mio-ime` and make it again, and do not make it private: installed versions would find no updates.
- **After a rename, a sakiyomi that never got the bridge** sees the new version but refuses the file
  (「いつもの場所ではありませんでした」, 「ブラウザで開く」 opens the release page); its owner installs `sakiyomi.msi` by hand over
  it, without uninstalling. If a stranger registers the old user name and makes a repository `run-with-you-ime` there,
  those old versions would trust it. So rename only after the update has gone round, and take the old name at once with
  a free organization.
- Data: the profile folder, every file name, the setting keys and the UpgradeCode are the same as in a497f34 (no change
  under `protocol`, `config`, `storage`, `dictionary`, `prediction` or `system_util.cc`). Version 1.1.x -> 1.2.x, file
  versions 101.1.x -> 101.2.x, so Windows Installer replaces the programs.

## Windows redrawn (2026-12-22, branch wip/ui-redesign)

One look for はじめに, 月末まとめ, モジレコ, 前に書いた文章から覚える and the whole settings window, light and dark. Only the look, the words
and the ways to use them changed: setting keys, file names and what is recorded are the same.

- `gui/config_dialog/mio_style.*`: colors (light / dark from the palette), the style sheet, water lines, key caps,
  application names. `FollowTheme` restyles an open window when Windows changes its theme. Focus rings show only for
  keyboard use; Enter presses the focused button (`PressWithEnter`).
- `gui/config_dialog/mio_widgets.*`: switch, select, stepper, rows and cards that open, the list of pages (`Nav`), delete
  questions with named buttons (`Confirm`). `DressPage` gives the pages from `config_dialog.ui` the same look without
  touching their controls; `KeepInSight` keeps the example of the candidate window at the top while its colors scroll.
- はじめに: four pages, the picture up to the edges of the window; a page fades over to the next; the drawings move (key presses ease in and out, the text fades at the end of each loop).
- 月末まとめ: the picture that will be saved is shown and is the same one that is saved (1080x1350). Up to 5 words and
  2 phrases stand in it; a press on a word, in the picture or in the list, takes it out or puts it in. Words that were
  taken out stay out when another month is chosen. The save window starts in the Pictures
  folder. Nothing in the picture is smaller than 36 px, so that it can be read on a phone. The window gets lower on a
  low screen.
- モジレコ: headings by day, newest first; one block per application and time, its lines in typed order; long text
  wraps; 400 entries at a time. Click = copy, Delete = delete.
- Settings: a list of pages at the left, one page at the right (it was a row of eight tabs in a window of 580x575
  that did not grow with its text). It opens on 入力 at 920x680, or smaller where the screen is. `ConfigDialog::BuildShell` / `ShowPage`. The old
  tab widget is still there, without its tabs. Writing in 自分の情報 now turns 適用 on; it did not before.
- Settings: the switch for all input helpers now reads "on = working" (`run_with_you_continuation`, same meaning in the
  file). Rarely used items are under 「そのほかの変換」「保存場所とファイル名」.
- `tools/mio_preview`: pictures and a check that every switch is saved, without Windows.
- The Qt that ships with mio lacks some parts (`-no-feature-animation` and others in `build_tools/build_qt.py`), so
  switches run on a small timer (`Tween`). `tools/mio_preview/check_qt.sh` finds such uses in a minute.
- Not verified on a real PC: Windows fonts, 125 / 150 % screens, screen reader.
- A push to `main` runs `windows.yaml`: it builds **and publishes a release**. A dispatched run on a branch only builds.

## Typing slips and English words by the dictionary (2026-12-23, branch wip/kana-after-english)

Until 1.2.14 「もしかして」 knew 244 words and English 1,108 words, both written by hand. There is no such list any more.

- **Slips** (`prediction/typo_search`): the typed romaji is changed in one place (keys swapped, a key left out, one too
  many, a neighbouring key, another vowel). The most natural readings by a table of kana sequences
  (`data/typo/kana_trigram.bin`, `tools/typo/make_kana_trigram.py`) are converted with the ordinary dictionary
  (`ConverterInterface::BestPath`). A change wins when the text gets much likelier than what the slip costs.
- **Zenz judges** (`prediction/typo_answer`, `zenz/zenz_score_prompt.h`): when Zenz runs, it is asked how likely the
  readings are, typed and changed. No new model and no new protocol: the scorer lets llama-server produce exactly that
  reading (a grammar allows nothing else) and adds up the probabilities. 260 ms at most, else the dictionary decides
  alone. Up to three slips in one text, one after the other. The search asks before a planned live correction does
  (one scorer, one question at a time), and a busy scorer is waited for instead of given up after 60 ms: with a long
  text before the cursor the search went without an answer (found with real keys on Windows after about 80 sentences).
- **English** (`prediction/english_words`, `data/english/words.txt`, `tools/english/make_english_words.py`): 87,000
  words with how common they are; also inside a sentence (`kyouhameetinggaaru`). Names are written as the dictionary
  writes them (YouTube). Unknown letters are judged by how English they look.
- **More than one slip**: when letters are left over in several places, the text is repaired from the left, one part at a
  time (`SearchSeveral`). A key far from the right one counts only when letters are left over (saiyop -> 採用). An English
  word with one slip is found too (desgin -> design). An English word typed as it is comes before a Japanese one with a
  slip (notion, not 後の). OK and ID win over the two swapped letters (ok -> こ); other pairs
  stay kana (ak -> か).
- **Order of Space**: unchanged (もしかして, the reading, the conversion). Enter on the word teaches it; Space past it
  means "not this": the next time it is only in the list. Nothing is changed without Space.
- **The conversion that Space starts prefers what Zenz made of the text** (`rewriter/preferred_conversion`): the first
  candidate of each phrase is the one of the live conversion, the other candidates follow as before. What the user
  chose before is stronger. It used to start again from the dictionary alone.
- Space on a live conversion that is the reading itself (まだ, これ) opens the list on it. It used to jump to the second
  candidate (未だ, コレ).
- Space in the alphanumeric mode on Japanese letters (`utiyasui`) gives 打ちやすい first.
- **The topic no longer changes ordinary words.** One earlier word that shared a kanji or a loose cluster was enough to
  turn 近く into 知覚, 今 into 居間 and 雪 into 行き when many sentences were typed one after the other (found with real
  keys on Windows; the evaluation had always started with an empty topic). Now a shared kanji counts only between
  compounds of the same length that start with it (分量 / 文量 after 文章), never against a very common word, and a
  cluster only when it is a good part of what was typed. まだ and other hiragana are left alone.
- **Zenz gets topic words only of one real topic** (`FocusedTopics`: two words of one coarse cluster that make up at
  least 40% of what was typed), and an answer to such a prompt must keep the reading. Words that merely were typed made
  Zenz put them into the next sentence (木の形 -> 旗の形): with the old rule 82.2% of 180 sentences in connected texts
  were right, with the new one 85.0%, the same as without any topic; 簿記, 試験 -> 資格的 still works.
- Learning: letters on the way to a word are no slips (`utiyasu`); learned slips stay after a restart; going back to the
  converter's own first choice ends an earlier habit.
- **What was committed is no slip.** 1.2.14 took nearly every word typed for a slip: 資料を送って taught `siryou` ->
  資料を, and the next しりょう + Space gave 資料を (233 wrong pairs in 490 commits, now 1). Whatever the committed text
  went through on its way, and what was committed itself, is forgotten (`LearnTypos`). The file of 1.2.14 is read
  once more without such pairs (`# slips-only`). A slip that is a reading of its own (かいご) comes with Space only from
  the second time; Enter on the word that Space showed teaches it at once.
- **A reading committed as typed is learned from the second time in a row.** One Space + Enter (Space goes back to the
  reading) used to make かいぎ stay hiragana from then on. Picked in the list, or instead of a learned word (まだ after
  未だ), it still counts at once. Rows of older files with one such commit need one more (`# kana-twice`).
- Real keys: branch `wip/kana-real-keys` installs a build on a test Windows and types into Notepad (`tools/real_keys`).
- Measure: `sakiyomi_eval --pass=script --script=FILE` plays keys (`<sp>`, `<ent>`, `<reset>`...), `--data_file` takes
  the data set of a released build; `typo_lab` prints what the search finds.

## 打ってすぐの変換と長い文（2026-12-23）

- 打ってすぐ Space を押すと、ライブ変換も Zenz も始まる前なので、辞書だけの
  変換になっていた。`Session::KeepZenzForSpace` がその場で両方を始めて、Zenz の
  答えを待つ（`ZenzWaitForSpace`: 180ms + 1文字5ms、上限500ms。
  打ち間違いを探す分と合わせて550msまで）。画面にあったのは
  読みなので、この Space は読みに戻さず、そのまま変換になる。
- 短い文で3回続けて間に合わなければ、15秒は待たない（`MissedZenzWaits`）。ほかの
  作業でCPUが100%のときに起きる。llama-server の優先度は「通常より上」。
- 前に文があると Zenz はそれを読むだけで100ms前後かかる。打ち始めの3文字までに
  `Session::LetZenzReadAhead` が前の文だけを先に読ませる（答えは使わない）。
  待つ上限も、前の文1文字につき2ms延ばす。
- Zenz に聞くまでの時間（`zenz_live_correction_delay_msec`）の初期値を700から
  100にした。ライブ変換が出るまでの228msは別にある。設定画面が700を保存して
  いた人の分は、一度だけ直す（`run_with_you_zenz_delay_updated`）。
- 長い文で負けていた理由も同じで、長いほど Zenz の答えが遅い。読みの上限を
  64文字から100文字に、答えの上限を64から128トークンにした。
- 起動と同時に Zenz を用意する（`session/zenz_warm_up`）。
- `mailの`、`testの` のように、子音が余る打ち方の中によく使う英単語（4文字以上、
  `kEverydayEnglish`）がそのまま入っていれば、日本語の打ち間違い（枚の）より先に
  出す。英語を含む案どうし（email と 絵mail）では順番を変えない。1か所まちがえた1,547文で英語に変わってしまったのは2文。
- Zenz の文を Enter で受け入れたことは、言葉を選んだことにしない
  （`Options::external_learning`）。前は 家を建てる を1回確定すると、そのアプリの
  「たてる」がいつも 建てる になった。
- `sakiyomi_eval --pass=script` は、確定した文を次の Zenz に渡す（前は渡して
  いなかった）。`<empty>` で欄を空にする。`--script_prompts` で Zenz への文を出す。

## 基本の入力の見直し（2026-12-24、branch wip/night-typing）

- **グレーの文字は、出ている変換の続きのときだけ**（`InlineCompletionFits`）。前は
  読みだけを見ていたので、込めて のあとに ィック（コメティック）が出ていた。出て
  300ms（`kInlineUnseenMsec`）たたない Enter は変換だけを確定する。まだ見ていない
  文字を確定しない。
- **漢字をかなに戻す Zenz の答えは使わない**（`kana_for_kanji`）。1語だけのとき
  世界 -> セカイ、参加 -> さんか になっていた。いくつかの文節にまたがるカタカナは、
  辞書が切りまちがえた語（シルキー）なので使う。使い方 -> 使いかた も戻す。
- **数のあとの単位**は辞書のまま（10匹 -> 10ピキ、3杯 -> 3パイ にしない）。
- **母音のない2〜4文字は略語**として残す（dvdを、pcが）。日本語の打ち間違いとして
  探すより先。wi-fi、e-mail のようなハイフンつきの英単語も残す。
- `zh`（←）などの記号を含む打ち方、すごいw の w は打ち間違いとして直さない。
- **大文字**: 打った大文字はそのまま（PCの設定。前は pcの設定、日の設定）。小文字
  1つのあとの大文字は1つの英単語（iPhone、eBook。あ・う・お の a u o を除く）。
  打ってすぐ大文字を打つと、前の日本語はひらがなでなく変換して確定する（今日PC）。
  Windowswotukau、iPhonewokau、Python3detukuru は Space で Windowsを使う のように
  なる（`JapaneseAfterCapitalWord`: 英単語の辞書にある語か、日本語として読めない
  つづりのあとに助詞が続き、残りが全部かなになるときだけ。もう一度 Space で打った
  とおり）。Tanakasan、Applenote はそのまま。
- **F6〜F10 で書いた形は、2回続けてから覚える**。1回の F7 で、次から きょうは が
  キョウハ になっていた。候補の一覧から選んだときは、これまでどおり1回で覚える。
- **llama-server は `--poll 5`**。既定の50では、答えたあとも約0.1秒、全部のスレッドが
  空回りする（1回の答えの CPU の約半分）。速さと答えは変わらない。
- 正しく打った文で Zenz に打ち間違いかどうかを聞く回数を減らした
  （`kScoredMinGain` -1500 -> -500）。短くて読みがあやしいとき（このひん）だけは、
  前と同じ -1500 まで聞く。-500 だけにすると、Zenz がいる難しい打ち間違い45文の
  正解が、本物の Windows で45 -> 39に下がった。
- 測り方: `--pass=script` に右、上、Delete、Home、End、F6〜F8、Shift つきのキー
  （`<s-left>`）を足した。

## Every window in one form (2026-12-24, branch wip/ui-standard)

- One look for all windows: colours, buttons, switches, cards, tables, messages and small notices come from
  `gui/config_dialog/{mio_style,mio_widgets,notice}` (Bazel: `//gui/config_dialog:mio_style`). A window calls
  `mio::DressWindow(this)` last; messages go through `mio::Say` / `mio::Confirm` / `mio::Ask`.
- No `.ui` files and no translation files for the settings, the tables, the dictionary tool and word registration:
  the windows are built in code, in Japanese.
- Settings: 11 pages (入力の補助, 自分の情報, コピー棚, 月末まとめ, モジレコ, キーと文字, 変換, 辞書, 学習と履歴, 見た目, mio について).
- Fixed on the way: saving the settings asked for administrator rights every time (the icon check did not know the
  versioned name of the TIP DLL); a chosen value in a table's list was not written; pinned phrases of the copy shelf
  were unpinned by a restart; the "あ" menu shows a check mark while 標準変換 is on.
- `tools/mio_preview/settings/build_tools.sh`: the other windows without Windows; `tools check` uses them with the
  keyboard and looks at what they save.

### Windows that open by themselves

The tour after installing (`welcome_first_run`) and the notice of the monthly
recap (`monthly_recap_toast`) are started by the application that sent the key,
not by the server. The server runs in a job with `JOB_OBJECT_UILIMIT_HANDLES`,
and what it starts stays in that job: there `SHQueryUserNotificationState`
always answers `QUNS_BUSY`, so both windows waited for a full-screen program
that did not exist and never appeared (measured on Windows Server 2025; 1.2.23
too). A waiting tour also kept "はじめに" in the menu from opening.

- `Context.can_open_windows`: set by the TIP when its process is neither
  sandboxed nor elevated (`copy_shelf::ProcessMayStartShelf`).
- `SessionHandler::AskToOpenWaitingWindow`: puts `WELCOME_FIRST_RUN` or
  `MONTHLY_RECAP_TOAST` into `Output.launch_tool_mode` with the next key.
- `monthly_recap_prev.dat` keeps `notified 0` until the notice was asked for,
  so a month that ended just before the PC was turned off is announced later.
- Do not start a window with `Process::SpawnMozcProcess` from the server.
- `gui/config_dialog/full_screen.cc`: a full-screen program is one whose window
  in front covers its screen. `QUNS_BUSY` is not used: Windows answers it also
  to a program that may not look into the shell.

## 2026-12-24: Space opens the candidates, short English, the gray text

### Space opens the candidates

Owner's decision after typing for an hour (instead of round 11): when what is
typed is already shown converted, Space opens the candidates at once. The text
stays; the next Space is the second candidate.

- New command `OpenLiveConversionCandidates`
  (`Session::OpenLiveConversionCandidates`), bound to Space in `ZenzConversion`
  and `LiveConversion` in all built-in keymaps. `RevertLiveConversionToKana`
  stays for custom keymaps.
- The ordinary conversion starts from what is shown
  (`PreferredConversion::Set(..., shown)`): it is applied once more after the
  choices kept for each application, so the text does not change.
- With live conversion on, a Space pressed before the conversion shows opens
  the list, too: fast or slow, the same.
- The word of 「もしかして」 still comes first (word, reading as typed,
  conversion), with the list on the third Space.
- Back to the reading: Esc, F6, Shift+Enter.
- The gray text still shows after this first Space, and goes with the next one.

### Short English in a sentence

- Letters left over before a particle, up to four, are also asked about by their
  spoken reading (USBを: ゆーえすびーを) in the one request that is made
  anyway. No word list: the dictionary's own names, and the model.
- Letters that are no known word are written in capitals (SSD, HTML).
- `tha` is は after such letters (NTTは), not てゃ.
- Well-known names of five letters and more (Chrome) come before Japanese with
  a slip.

### The gray text

Chrome, Edge and what is made with them do not draw the color a display
attribute asks for on Windows (only the underline), and neither do edit controls
and IMM32 applications. There the renderer lays the color behind the text over
it, thin enough to leave the gray of the system
(`renderer/win32/gray_text_window.cc`). The text service sends where the gray
text is (`RendererCommand.gray_text_rectangles`), only for those applications.

### モジレコ: copy and delete

"コピー" stands where the copy mark is, "消す" left of it, so a press on the
mark always copies (also with a finger or a quick click). "消す" counts only
after it has been on the line for 300 ms. A deleted line disappears at once
and leaves the record 6 seconds later, or when the window closes; until then
「元に戻す」 (Ctrl+Z) brings it back. The server reads the stored
history before it deletes, so this works right after the PC starts too. `tools/mio_preview` mode `press` works
the lines with the mouse and says what is wrong.

## 2026-12-25: Space on a word that is already shown

- When the 「もしかして」 word of the first Space is exactly what the live
  conversion (or Zenz) already shows, Space now opens the candidates on it, as
  for any shown conversion. Before, the screen did not change, the next Space
  brought the reading back and Esc cleared what was typed.
- A word that differs from what is shown keeps its order (word, reading,
  conversion).
- Seen in session tests (a learned word; a word shown by a stand-in for Zenz).
  Not checked on Windows.

## 2026-12-25: No topic-only words after the end of a sentence

- After 。！？ or a line break, words that are only related to what was typed
  lately (「今日」→ 午後・天気) no longer open a list after the commit. A word
  taken from that list twice stays; closing phrases of the application stay;
  a known word right before the mark still brings its related words. The gray
  text after Space comes from the history and is unchanged.

## 2026-12-25: Esc and F6 on the 「もしかして」 word

- Esc on the word gives back the reading as typed (it used to clear it); the
  next Esc is the usual one. F6 writes the reading in hiragana (it used to keep
  the word). As with the second Space, the word is then only in the list the
  next time.

## 2026-12-25: frank → ｆらんｋ, frankに → frank2

- Letters left over in the reading (f, 欄, k) were cut into several segments, and
  an English word is only listed for a single one. After ｆらんｋ had been chosen
  once by accident, the word was never offered again. Where Space found an
  English word, they are now one segment that lists it.
- A particle after an English word was converted as the start of a text
  (に → 2). It is then asked about after これ.
- Measured with `--pass=script`, 300 random words and names of data/english
  (4-8 letters): word+に offered on Space 0/300 → 236/300; alone and word+さん
  unchanged. 380 typing cases (normal and slips): one changed, for the better.

## 2026-12-25: A name typed twice (クロードかクロードコード)

- Mozc alone reads 「くろーどかくろーどこーど」 as クロード|書く|ロード…. The right
  answer of Zenz was thrown away: a proper noun of the conversion had to appear
  exactly once. It may now appear as often as its reading was typed. Without
  Zenz the split is unchanged; Shift+→ once on the first segment gives
  クロードか|クロード|コード, which is remembered.

## 2026-12-25: Dragging a picture out of the copy shelf

- A picture card offered only CF_DIB, which browsers, Explorer and chat apps do
  not take as a drop. It now also offers "PNG" and a file (CF_HDROP).
- The file is written for the drag into `copy_shelf_drag` in mio's profile
  folder. It is deleted at once when nothing took it, else after 10 minutes, and
  also when an image card is removed, the shelf is cleared, switched off,
  started or quit. Copies marked private by their program never become cards,
  so nothing is written for them.

## 2026-12-25: The copy shelf's handle: open on a click only

- "マウスが触れただけでは棚を開かない" (`run_with_you_copy_shelf_click_only`,
  field 1103, default off), in the settings under 棚の開き方 and in the
  right-click menu of the handle, the shelf and the tray. On: the mouse passing
  over the handle no longer opens the shelf; a click does, and a second click
  closes it. A copy and a drag onto the handle open it as before.

## 2026-12-25: Esc on the 「もしかして」 word is not a rejection

- Esc only takes the first Space back, so the word is not remembered as wrong
  and comes again the next time. The second Space and F6 remember it as before.

## 2026-12-25: A name typed twice keeps its second segment

- くろーどかくろーどこーど came out as クロード書くロードコード: the verb and
  noun cost less than the particle か before a person's name. With the real
  Zenz nothing corrected it (it answers in Latin letters and is rejected).
- When a katakana word of four kana or more comes again in the same text and a
  cut joins the particle before it with its first letters, the cut is moved. No
  word list, no model, no change of costs.
- Measured: 380 typing cases and 85 long sentences (sample UT dictionary):
  no difference. 308 sentences with a repeated katakana word: one changed (this
  one, now right).

## 2026-12-25: No slip in second place after an English word

- With Chromeで開く on the screen the second candidate was 黒目で開く
  (もしかして), so two Spaces chose it. Where every Latin word of the first
  candidate is an English word of what was typed, the slip is third now.
- 380 typing cases, 85 long sentences and 19 English ones: no first choice
  changed; the order of the first three changed in 5, all of this kind.

## 2026-12-25: A large picture starts to drag sooner

- A 3840x2160 picture took 172-189 ms from the mouse move to the start of the
  drag (Windows Server 2025 runner). The PNG is now written with one fixed
  filter (Sub) instead of a choice for every row. Not measured yet: it needs
  the next Windows build. The file can be larger.

## 2026-12-25: Letters of the A mode, converted by the first Space

- Owner: 現状 is offered under `gennjou` in the A mode, but Space alone did not
  convert it. The first Space there was the space of an English text (as in
  Mozc) and only the second one converted.
- The first Space now converts when the letters are romaji to the end, all lower
  case, three or more, and no English word of data/english
  (`Session::LettersReadAsJapanese`). hello, note, PC and sapporo (a name in the
  list) get their space as before. Esc gives the letters back.
- Released 1.2.54 on Windows, 12 words and sentences: two Spaces or the 変換 key
  once gave the kanji in 11 of 12 (sapporo needs one more), one Space in none.
- Not decided by a list: short commands that read as romaji (sudo, nano) are
  converted too.

## 2026-12-25: Tab takes the gray text, Enter commits the conversion alone

- Since Space opens the candidates at once (1.2.54), the gray text showed after
  nearly every Space, and Enter took it too: しりょう + Space + Enter gave
  資料を送っ. Owner's decision: Enter commits what was converted, Tab takes the
  gray text as well. Enter and → can still be chosen in the settings.
- `run_with_you_inline_accept_key` defaults to Tab. A stored Enter was mostly the
  old default written by the settings dialog, so it is replaced once
  (`run_with_you_inline_key_updated`).
