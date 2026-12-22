<h1 align="center">mio</h1>

<p align="center">水脈（みお）</p>

<p align="center"><strong>文脈を読む、Windows 用の日本語入力</strong></p>

<p align="center">
  <a href="https://github.com/riririyo/mio-ime/releases/latest/download/mio.msi"><strong>mio.msi をダウンロード</strong></a>（無料・約 116 MB）
  &nbsp;|&nbsp;
  <a href="https://sakiyomi-ime.pages.dev">公式サイト</a>
  &nbsp;|&nbsp;
  <a href="https://github.com/riririyo/mio-ime/releases/latest">最新のリリース</a>
</p>

mio は、直前に書いた内容や使っているアプリをもとに、同じ読みの言葉のうちどれを先に出すかを決める日本語入力です。たとえば「オプション」と書いたあとに「きのう」と打つと、**「昨日」より「機能」を先に表示します。**

> **端末内で処理**
>
> 入力された情報はすべてお使いのパソコン内で処理され、外部に送信されることは一切ありません。アップデートの取得時のみ、インターネット通信が行われます。

## 主な機能

- **スペースを押さずに変換**：入力しながら、自動で漢字に変換されます。
- **入力ミスの検出**：入力しようとした言葉を「もしかして」で表示し、Space 1 回で置き換えます。
- **月末まとめ**：月末に、その月に打った文字数やよく使った言葉をまとめて表示します。
- **コピー棚**：コピーした内容が画面の右下に並び、ドラッグで貼り付けられます。
- **モジレコ**：打った文字と消した文字を、時間順に見返せます。パスワードは「＊」で記録されます。
- **独自の変換アルゴリズム**：辞書での出やすさ、同じ欄の前の文、直前の話題、話題と同じ分野の言葉、アプリごとの選択履歴の 5 つを組み合わせて、候補の順番を決めます。

このほか、過去の文章からの学習、打ち間違いの学習、登録した自分の情報の入力、英単語の候補、かんたん単語登録があります。**どの機能も、設定で個別にオン・オフできます。**

## インストール

| 項目 | 必要な環境 |
| --- | --- |
| OS | Windows 10（1809 以降）／ 11 |
| CPU | 64 ビット（x64） |
| メモリ | 8 GB 以上（目安） |
| 空き容量 | 1 GB 以上（目安） |

1. [mio.msi](https://github.com/riririyo/mio-ime/releases/latest/download/mio.msi) をダウンロードし、ダブルクリックして開きます。
2. 「Windows によって PC が保護されました」と表示された場合は、**「詳細情報」→「実行」** を選びます。署名のないインストーラーのため表示されます。
3. 「このアプリがデバイスに変更を加えることを許可しますか？」と表示されたら、**「はい」** を選びます。
4. インストール後、**Win + Space** で mio に切り替えます。

**既定の入力方式にするには**、タスクバー右下の入力モード（あ）を右クリックし、「mio の設定」→「その他」タブ→「Windows の既定 IME に設定」を押します。

**新しいバージョンへの更新**は、同じメニューの「更新を確認」から行えます。もう一度ダウンロードし直す必要はありません。

## お問い合わせ

X（[@mm_suzu](https://x.com/mm_suzu)）までご連絡ください。

---

## 開発者向けの情報

### 元にしたプロジェクト

mio は、[Mozkey](https://github.com/koyasi777/mozkey) をもとに開発しています。Mozkey は [Mozc](https://github.com/google/mozc) の非公式フォークです。

**本プロジェクトは Google 日本語入力ではありません。** Google または google/mozc の公式配布物ではなく、Google によるサポートや品質保証の対象でもありません。

### このリポジトリについて

- mio は、以前「Run with you」「sakiyomi」という名前で開発していました（旧リポジトリ：[run-with-you-ime](https://github.com/riririyo/run-with-you-ime)）。設定キー（`run_with_you_*`）、インストール先のフォルダ（`sakiyomi`）、`sakiyomi_*` というファイル名など、内部の名前は旧名のままです。これは、既存の設定と学習データを引き継ぐためです。
- 土台の Mozc / Mozkey との互換性を保つため、一部のファイル名や識別子には `mozc` / `Mozkey` の名前が残っています。
- mio で追加した部分の仕組みと開発の記録は [SAKIYOMI.md](SAKIYOMI.md)（英語）にまとめています。

| 場所 | 内容 |
| --- | --- |
| `src/prediction/` | mio の候補選び（話題の記憶、次の言葉、アプリごとの学習など） |
| `src/win32/` | Windows 版の本体とインストーラー |
| `src/gui/` | 設定画面などの画面 |
| `tools/run_with_you/` | 評価や学習データ作成の補助ツール |
| `docs/` | ビルド手順など（土台の Mozc / Mozkey の文書を含みます） |
| `.github/workflows/` | 自動ビルドとリリース |

### ビルドとリリース

- `main` に push すると、GitHub Actions（`.github/workflows/windows.yaml`）が Windows 用の MSI をビルドし、`build-<日時>-<コミット>` という名前のリリースとして公開します。**「更新を確認」はこのリリースを参照します。** リリースは新しい順に 10 件まで残ります。
- 手元でビルドする場合は、Mozc の [Windows ビルド手順](docs/build_mozc_in_windows.md) が参考になります。mio で実際に使っている手順は `windows.yaml` にあります。

### ライセンス

- Mozc のコードは BSD-3-Clause です。辞書データなどを含むライセンスの全文は [LICENSE](LICENSE) に、著作者は [AUTHORS](AUTHORS) と [CONTRIBUTORS](CONTRIBUTORS) にあります。
- 同梱しているモデルとデータのライセンスは [Third-party notices](THIRD_PARTY_NOTICES.md) にまとめています。
    - 変換モデル：zenz-v3.2-small（Keita Miwa、CC BY-SA 4.0）
    - 推論ランタイム：llama.cpp（MIT）
    - 言葉の分野分け：chiVe（Apache-2.0）
    - 言葉のつながりの統計：Tatoeba の日本語文（CC BY 2.0 FR）
- Mozkey の元の説明は [koyasi777/mozkey](https://github.com/koyasi777/mozkey) を参照してください。
