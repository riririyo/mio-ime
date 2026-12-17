#include "win32/copy_shelf/copy_shelf_model.h"

#include <cstdint>
#include <string>
#include <vector>

#include "testing/gunit.h"

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

TEST(ShelfModelTest, NewestIsLastAndUnpinnedAreCapped) {
  ShelfModel m;
  for (int i = 0; i < 9; ++i) m.AddText(L"t" + std::to_wstring(i), 1000 + i);
  ASSERT_EQ(m.size(), ShelfModel::kMaxUnpinned);
  EXPECT_EQ(m.cards().front().text, L"t3");
  EXPECT_EQ(m.cards().back().text, L"t8");
}

TEST(ShelfModelTest, PinnedCardsSurviveAndTotalIsCapped) {
  ShelfModel m;
  const uint64_t red = m.AddText(L"red", 0);
  const uint64_t blue = m.AddText(L"blue", 0);
  ASSERT_TRUE(m.SetRedPin(red, true));
  ASSERT_TRUE(m.SetBluePin(blue, true));
  for (int i = 0; i < 20; ++i) m.AddText(L"t" + std::to_wstring(i), 10 + i);
  ASSERT_NE(m.Find(red), nullptr);
  ASSERT_NE(m.Find(blue), nullptr);
  EXPECT_EQ(m.size(), 2 + ShelfModel::kMaxUnpinned);
  for (int i = 0; i < 15; ++i) {
    const uint64_t id = m.AddText(L"p" + std::to_wstring(i), 100 + i);
    ASSERT_NE(id, 0u);
    m.SetRedPin(id, true);
  }
  EXPECT_LE(m.size(), ShelfModel::kMaxTotal);
  EXPECT_EQ(m.cards().back().text, L"p14");
}

TEST(ShelfModelTest, SameContentMovesToNewestAndKeepsPins) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"a", 0);
  m.SetRedPin(a, true);
  m.AddText(L"b", 1);
  EXPECT_EQ(m.AddText(L"a", 2), a);
  EXPECT_EQ(m.cards().back().id, a);
  EXPECT_TRUE(m.cards().back().red_pin);
  EXPECT_EQ(m.size(), 2u);

  const uint64_t f = m.AddFiles({L"C:\\x\\Report.pdf"}, 3);
  m.AddText(L"c", 4);
  EXPECT_EQ(m.AddFiles({L"c:\\X\\report.PDF"}, 5), f);
  EXPECT_EQ(m.cards().back().kind, CardKind::kFiles);
}

TEST(ShelfModelTest, ShownNewestFirst) {
  ShelfModel m;
  EXPECT_TRUE(m.IdsNewestFirst().empty());
  const uint64_t a = m.AddText(L"a", 0);
  const uint64_t b = m.AddText(L"b", 1);
  const uint64_t f = m.AddFiles({L"C:\\x\\Report.pdf"}, 2);
  const uint64_t c = m.AddText(L"c", 3);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{c, f, b, a}));

  // A copy of something already on the shelf goes back to the top.
  EXPECT_EQ(m.AddText(L"a", 4), a);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{a, c, f, b}));
  EXPECT_EQ(m.AddFiles({L"c:\\X\\report.PDF"}, 5), f);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{f, a, c, b}));

  // Pinned cards keep their place among the others (not put apart).
  ASSERT_TRUE(m.SetRedPin(c, true));
  ASSERT_TRUE(m.SetBluePin(b, true));
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{f, a, c, b}));
  const uint64_t d = m.AddText(L"d", 6);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{d, f, a, c, b}));
  // A pinned card copied again also comes back to the top, pins kept.
  EXPECT_EQ(m.AddText(L"b", 7), b);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{b, d, f, a, c}));
  EXPECT_TRUE(m.Find(b)->blue_pin);

  // Editing a card in place does not move it.
  ASSERT_TRUE(m.EditText(a, L"a2"));
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{b, d, f, a, c}));

  // The oldest card without a pin is the one pushed out (the last one
  // shown, pinned ones skipped).
  ShelfModel n;
  std::vector<uint64_t> ids;
  for (int i = 0; i < 7; ++i) {
    ids.push_back(n.AddText(L"t" + std::to_wstring(i), 10 + i));
  }
  const std::vector<uint64_t> shown = n.IdsNewestFirst();
  ASSERT_EQ(shown.size(), ShelfModel::kMaxUnpinned);
  EXPECT_EQ(shown.front(), ids.back());
  EXPECT_EQ(shown.back(), ids[1]);
  EXPECT_EQ(n.Find(ids[0]), nullptr);
}

TEST(ShelfModelTest, FilesAndImages) {
  ShelfModel m;
  EXPECT_EQ(m.AddFiles({}, 0), 0u);
  EXPECT_EQ(m.AddFiles({L""}, 0), 0u);
  const uint64_t f = m.AddFiles({L"C:\\a.txt", L"C:\\b.txt"}, 1, true);
  ASSERT_NE(f, 0u);
  EXPECT_TRUE(m.Find(f)->from_download);
  EXPECT_EQ(m.Find(f)->paths.size(), 2u);
  // A blue pin is for text only.
  EXPECT_FALSE(m.SetBluePin(f, true));
  EXPECT_TRUE(m.SetRedPin(f, true));

  EXPECT_EQ(m.AddImage({}, 1, 1, 2), 0u);
  EXPECT_EQ(m.AddImage({1, 2, 3}, 0, 1, 2), 0u);
  const uint64_t img = m.AddImage({1, 2, 3}, 4, 5, 2);
  ASSERT_NE(img, 0u);
  EXPECT_EQ(m.Find(img)->image_width, 4);
  EXPECT_EQ(m.AddImage({1, 2, 3}, 4, 5, 3), img);  // same bitmap
  EXPECT_EQ(m.ImageBytes(), 3u);
}

TEST(ShelfModelTest, ImageMemoryIsCapped) {
  ShelfModel m;
  const size_t big = ShelfModel::kMaxImageBytes;
  EXPECT_EQ(m.AddImage(std::vector<uint8_t>(big + 1, 1), 1, 1, 0), 0u);
  m.AddImage(std::vector<uint8_t>(big, 1), 1, 1, 1);
  m.AddImage(std::vector<uint8_t>(big, 2), 1, 1, 2);
  const uint64_t last = m.AddImage(std::vector<uint8_t>(big, 3), 1, 1, 3);
  EXPECT_LE(m.ImageBytes(), ShelfModel::kMaxImageBytesTotal);
  EXPECT_EQ(m.cards().back().id, last);
}

TEST(ShelfModelTest, SyncBluePinsUsesTrimmedText) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"  住所です ", 0);
  const uint64_t b = m.AddText(L"other", 1);
  EXPECT_TRUE(m.SyncBluePins({L"住所です"}));
  EXPECT_TRUE(m.Find(a)->blue_pin);
  EXPECT_FALSE(m.Find(b)->blue_pin);
  EXPECT_FALSE(m.SyncBluePins({L"住所です"}));
  EXPECT_TRUE(m.SyncBluePins({}));
  EXPECT_FALSE(m.Find(a)->blue_pin);
}

TEST(ShelfModelTest, RemoveAndClear) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"a", 0);
  EXPECT_TRUE(m.Remove(a));
  EXPECT_FALSE(m.Remove(a));
  m.AddText(L"b", 0);
  m.Clear();
  EXPECT_TRUE(m.empty());
}

TEST(ShelfModelTest, TextLimits) {
  ShelfModel m;
  EXPECT_EQ(m.AddText(L"", 0), 0u);
  EXPECT_EQ(m.AddText(std::wstring(ShelfModel::kMaxKeptChars + 1, L'x'), 0),
            0u);
  const uint64_t id =
      m.AddText(std::wstring(ShelfModel::kLongTextChars + 1, L'x'), 0);
  ASSERT_NE(id, 0u);
  EXPECT_TRUE(m.Find(id)->long_text);
}

TEST(ShelfModelTest, CopiedAtIsKeptOrRenewed) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"a", 0, 1000);
  const uint64_t b = m.AddText(L"b", 1, 2000);
  EXPECT_EQ(m.Find(a)->copied_at, 1000);
  EXPECT_EQ(m.Find(b)->copied_at, 2000);
  // Copied again: a new time.
  EXPECT_EQ(m.AddText(L"a", 2, 3000), a);
  EXPECT_EQ(m.Find(a)->copied_at, 3000);
  // A red-pinned card keeps the time it first came.
  m.SetRedPin(b, true);
  EXPECT_EQ(m.AddText(L"b", 3, 4000), b);
  EXPECT_EQ(m.Find(b)->copied_at, 2000);
  // No time given (unknown): the old time stays.
  EXPECT_EQ(m.AddText(L"a", 4), a);
  EXPECT_EQ(m.Find(a)->copied_at, 3000);
  // Files and images too.
  const uint64_t f = m.AddFiles({L"C:\\x\\a.txt"}, 5, false, 5000);
  EXPECT_EQ(m.Find(f)->copied_at, 5000);
  const uint64_t img =
      m.AddImage(std::vector<uint8_t>(64, 1), 4, 4, 6, 6000);
  EXPECT_EQ(m.Find(img)->copied_at, 6000);
  // Pins and edits keep it.
  m.SetBluePin(a, true);
  ASSERT_TRUE(m.EditText(a, L"aa"));
  EXPECT_EQ(m.Find(a)->copied_at, 3000);
}

TEST(ShelfModelTest, EditText) {
  ShelfModel m;
  const uint64_t apple = m.AddText(L"リンゴ", 0, 100);
  const uint64_t other = m.AddText(L"みかん", 1, 200);
  ASSERT_TRUE(m.EditText(apple, L"リンゴを食べる"));
  const ShelfCard* card = m.Find(apple);
  ASSERT_NE(card, nullptr);
  EXPECT_EQ(card->text, L"リンゴを食べる");
  EXPECT_EQ(card->text.size(), 7u);
  // It keeps its place (not moved to the newest).
  EXPECT_EQ(m.cards().front().id, apple);
  EXPECT_EQ(m.cards().back().id, other);
  // Empty text, unknown ids and non-text cards are refused.
  EXPECT_FALSE(m.EditText(apple, L""));
  EXPECT_FALSE(m.EditText(9999, L"x"));
  const uint64_t f = m.AddFiles({L"C:\\a.txt"}, 2);
  EXPECT_FALSE(m.EditText(f, L"x"));
  // The same text as another card: the other card goes, its pin comes along.
  m.SetRedPin(other, true);
  ASSERT_TRUE(m.EditText(apple, L"みかん"));
  EXPECT_EQ(m.Find(other), nullptr);
  ASSERT_NE(m.Find(apple), nullptr);
  EXPECT_TRUE(m.Find(apple)->red_pin);
  EXPECT_EQ(m.size(), 2u);
  // Long text.
  ASSERT_TRUE(
      m.EditText(apple, std::wstring(ShelfModel::kLongTextChars + 1, L'x')));
  EXPECT_TRUE(m.Find(apple)->long_text);
}

TEST(ShelfHelpersTest, CopiedAtLabel) {
  LocalDateTime now;
  now.year = 2026;
  now.month = 12;
  now.day = 17;
  now.hour = 13;
  now.minute = 2;
  LocalDateTime at = now;
  at.hour = 12;
  at.minute = 55;
  EXPECT_EQ(FormatCopiedAt(at, now), L"今日 12:55");
  at.day = 16;
  at.hour = 9;
  at.minute = 5;
  EXPECT_EQ(FormatCopiedAt(at, now), L"12/16 9:05");
  at.year = 2025;
  EXPECT_EQ(FormatCopiedAt(at, now), L"2025/12/16 9:05");
  EXPECT_EQ(FormatCopiedAt(LocalDateTime(), now), L"");
}

TEST(ShelfHelpersTest, EditLineBreaks) {
  EXPECT_EQ(ToEditText(L"a\nb"), L"a\r\nb");
  EXPECT_EQ(ToEditText(L"a\r\nb\rc"), L"a\r\nb\r\nc");
  EXPECT_EQ(FromEditText(L"a\r\nb\r\nc", L"a\nb"), L"a\nb\nc");
  EXPECT_EQ(FromEditText(L"a\r\nb", L"x\r\ny"), L"a\r\nb");
  EXPECT_EQ(FromEditText(L"plain", L"plain"), L"plain");
}

TEST(ShelfHelpersTest, Preview) {
  EXPECT_EQ(MakeShelfPreview(L"\n  first line  \n\n second\nthird"),
            L"first line\nsecond");
  EXPECT_EQ(MakeShelfPreview(L"abc", 2, 2), L"ab");
  EXPECT_EQ(MakeShelfPreview(L"   \n\t"), L"");
}

TEST(ShelfHelpersTest, BaseNameAndSize) {
  EXPECT_EQ(BaseName(L"C:\\Users\\a\\report.pdf"), L"report.pdf");
  EXPECT_EQ(BaseName(L"D:\\photos\\"), L"photos");
  EXPECT_EQ(BaseName(L"name"), L"name");
  EXPECT_EQ(BaseName(L"C:\\"), L"C:");
  EXPECT_EQ(FormatSize(0), L"0 B");
  EXPECT_EQ(FormatSize(1023), L"1023 B");
  EXPECT_EQ(FormatSize(1024), L"1.0 KB");
  EXPECT_EQ(FormatSize(1536), L"1.5 KB");
  EXPECT_EQ(FormatSize(3 * 1024 * 1024 + 400 * 1024), L"3.4 MB");
  EXPECT_EQ(FormatSize(120ull * 1024 * 1024), L"120 MB");
  EXPECT_EQ(FormatSize(1024ull * 1024 * 1024), L"1.0 GB");
}

TEST(ShelfHelpersTest, PrivacyMarks) {
  ClipboardPrivacyMarks marks;
  EXPECT_FALSE(ShouldSkipClipboard(marks));
  marks.has_can_include_in_history = true;
  marks.can_include_in_history = 1;
  EXPECT_FALSE(ShouldSkipClipboard(marks));
  marks.can_include_in_history = 0;
  EXPECT_TRUE(ShouldSkipClipboard(marks));
  ClipboardPrivacyMarks exclude;
  exclude.has_exclude_from_monitor = true;
  EXPECT_TRUE(ShouldSkipClipboard(exclude));
}

TEST(ShelfHelpersTest, ExcludedApps) {
  const std::string list = "keepass.exe, Bank; C:\\Tools\\Secret.EXE\nfoo.bar";
  EXPECT_TRUE(IsAppExcluded("KeePass.exe", list));
  EXPECT_TRUE(IsAppExcluded("C:\\Program Files\\KeePass\\keepass.exe", list));
  EXPECT_TRUE(IsAppExcluded("bank.exe", list));
  EXPECT_TRUE(IsAppExcluded("secret.exe", list));
  EXPECT_TRUE(IsAppExcluded("foo.bar", list));
  EXPECT_FALSE(IsAppExcluded("notepad.exe", list));
  EXPECT_FALSE(IsAppExcluded("", list));
  EXPECT_FALSE(IsAppExcluded("keepass.exe", ""));
}

TEST(BluePinTest, EscapeRoundTrip) {
  const std::string text = "a\tb\\c\nd";
  EXPECT_EQ(EscapePinLine(text), "a\\tb\\\\c\\nd");
  EXPECT_EQ(UnescapePinLine(EscapePinLine(text)), text);
  EXPECT_EQ(EscapePinLine("x\r\ny"), "x\\ny");
}

TEST(BluePinTest, AddAndRemoveLines) {
  std::string file = AddPinToFile("", "住所");
  EXPECT_EQ(file.rfind("#", 0), 0u);  // header first
  EXPECT_EQ(ParsePinsFile(file), std::vector<std::string>({"住所"}));
  EXPECT_EQ(AddPinToFile(file, "住所"), file);  // already there
  file = AddPinToFile(file, "tab\there");
  EXPECT_EQ(ParsePinsFile(file),
            std::vector<std::string>({"住所", "tab\there"}));
  // A file written by hand without the last newline.
  EXPECT_EQ(ParsePinsFile(AddPinToFile("# c\nold", "new")),
            std::vector<std::string>({"old", "new"}));
  file = RemovePinFromFile(file, "住所");
  EXPECT_EQ(ParsePinsFile(file), std::vector<std::string>({"tab\there"}));
  EXPECT_EQ(file.rfind("#", 0), 0u);  // comments are kept
  EXPECT_EQ(RemovePinFromFile("a\r\nb\r\n", "a"), "b\n");
}

TEST(BluePinTest, CanBluePin) {
  EXPECT_TRUE(CanBluePin("メールアドレス"));
  EXPECT_FALSE(CanBluePin(""));
  EXPECT_FALSE(CanBluePin("   "));
  EXPECT_FALSE(CanBluePin("two\nlines"));
  std::string long_text;
  for (size_t i = 0; i < kMaxBluePinChars; ++i) long_text += "あ";
  EXPECT_TRUE(CanBluePin(long_text));
  long_text += "あ";
  EXPECT_FALSE(CanBluePin(long_text));
  EXPECT_EQ(TrimPinText(L"\u3000 abc \t"), L"abc");
  EXPECT_EQ(TrimPinText(L" \n"), L"");
}

TEST(DownloadTest, PartialNames) {
  EXPECT_TRUE(IsPartialDownloadName(L"C:\\d\\video.mp4.crdownload"));
  EXPECT_TRUE(IsPartialDownloadName(L"Unconfirmed 1234.crdownload"));
  EXPECT_TRUE(IsPartialDownloadName(L"file.zip.part"));
  EXPECT_TRUE(IsPartialDownloadName(L"FILE.PARTIAL"));
  EXPECT_TRUE(IsPartialDownloadName(L"abc.tmp"));
  EXPECT_TRUE(IsPartialDownloadName(L"x.download"));
  EXPECT_TRUE(IsPartialDownloadName(L"desktop.ini"));
  EXPECT_TRUE(IsPartialDownloadName(L"~$report.docx"));
  EXPECT_TRUE(IsPartialDownloadName(L".hidden"));
  EXPECT_FALSE(IsPartialDownloadName(L"C:\\d\\report.pdf"));
  EXPECT_FALSE(IsPartialDownloadName(L"party.png"));
  EXPECT_FALSE(IsPartialDownloadName(L"setup.exe"));
}

TEST(DownloadTest, WaitsUntilStableAndOpenable) {
  PendingDownload p;
  p.path = L"C:\\d\\a.zip";
  DownloadObservation obs;
  obs.exists = true;
  obs.size = 100;
  obs.openable = true;
  EXPECT_EQ(DecideDownload(&p, obs, 1000), DownloadDecision::kWait);
  obs.size = 200;  // still growing
  EXPECT_EQ(DecideDownload(&p, obs, 2000), DownloadDecision::kWait);
  EXPECT_EQ(DecideDownload(&p, obs, 3000), DownloadDecision::kWait);
  obs.openable = false;  // the browser still writes
  EXPECT_EQ(DecideDownload(&p, obs, 4000), DownloadDecision::kWait);
  obs.openable = true;
  EXPECT_EQ(DecideDownload(&p, obs, 5000), DownloadDecision::kWait);
  EXPECT_EQ(DecideDownload(&p, obs, 5000 + kDownloadStableMs),
            DownloadDecision::kReady);
}

TEST(DownloadTest, PlaceholderWithPartSiblingWaits) {
  PendingDownload p;
  DownloadObservation obs;
  obs.exists = true;
  obs.size = 0;
  obs.openable = true;
  obs.partial_sibling = true;
  EXPECT_EQ(DecideDownload(&p, obs, 0), DownloadDecision::kWait);
  EXPECT_EQ(DecideDownload(&p, obs, 10000), DownloadDecision::kWait);
  obs.partial_sibling = false;
  obs.size = 5000;
  EXPECT_EQ(DecideDownload(&p, obs, 11000), DownloadDecision::kWait);
  EXPECT_EQ(DecideDownload(&p, obs, 11000 + kDownloadStableMs),
            DownloadDecision::kReady);
}

TEST(DownloadTest, DropsGoneFoldersAndOldOnes) {
  DownloadObservation obs;
  obs.exists = true;
  obs.openable = true;
  obs.size = 1;
  {
    PendingDownload p;
    DownloadObservation gone;
    EXPECT_EQ(DecideDownload(&p, gone, 0), DownloadDecision::kDrop);
  }
  {
    PendingDownload p;
    DownloadObservation dir = obs;
    dir.is_directory = true;
    EXPECT_EQ(DecideDownload(&p, dir, 0), DownloadDecision::kDrop);
  }
  {
    PendingDownload p;
    p.first_ms = 1;
    obs.openable = false;
    EXPECT_EQ(DecideDownload(&p, obs, 1), DownloadDecision::kWait);
    EXPECT_EQ(DecideDownload(&p, obs, 1 + kDownloadGiveUpMs),
              DownloadDecision::kDrop);
  }
}

TEST(PlaceTest, SerializeRoundTrip) {
  ShelfPlace p;
  p.edge = Edge::kLeft;
  p.x = -1200;
  p.y = 340;
  p.snapped = false;
  p.has_position = true;
  p.open_pinned = true;
  const ShelfPlace q = ParsePlace(SerializePlace(p));
  EXPECT_EQ(q.edge, Edge::kLeft);
  EXPECT_EQ(q.x, -1200);
  EXPECT_EQ(q.y, 340);
  EXPECT_FALSE(q.snapped);
  EXPECT_TRUE(q.has_position);
  EXPECT_TRUE(q.open_pinned);

  const ShelfPlace broken = ParsePlace("edge=middle\nx=1\ny=2\nopen_pinned=1");
  EXPECT_FALSE(broken.has_position);
  EXPECT_TRUE(broken.open_pinned);
  EXPECT_FALSE(ParsePlace("x=abc\ny=1\nedge=top").has_position);
  EXPECT_FALSE(ParsePlace("").has_position);
}

ShelfRect Work() {
  ShelfRect w;
  w.left = 0;
  w.top = 0;
  w.right = 1920;
  w.bottom = 1040;
  return w;
}

TEST(PlaceTest, PanelPlaceAndSize) {
  ShelfPlace p;
  p.has_panel_pos = true;
  p.panel_x = -1500;
  p.panel_y = 200;
  p.has_panel_size = true;
  p.panel_w = 300;
  p.panel_h = 420;
  const ShelfPlace q = ParsePlace(SerializePlace(p));
  EXPECT_FALSE(q.has_position);  // the handle keeps its default
  EXPECT_TRUE(q.has_panel_pos);
  EXPECT_EQ(q.panel_x, -1500);
  EXPECT_EQ(q.panel_y, 200);
  EXPECT_TRUE(q.has_panel_size);
  EXPECT_EQ(q.panel_w, 300);
  EXPECT_EQ(q.panel_h, 420);

  // Files from before round 14 have no panel lines.
  const ShelfPlace old =
      ParsePlace("edge=bottom\nx=100\ny=200\nsnapped=1\nopen_pinned=0\n");
  EXPECT_TRUE(old.has_position);
  EXPECT_FALSE(old.has_panel_pos);
  EXPECT_FALSE(old.has_panel_size);
  // Half a pair, or a broken size, is ignored.
  EXPECT_FALSE(ParsePlace("panel_x=5\n").has_panel_pos);
  EXPECT_FALSE(ParsePlace("panel_w=0\npanel_h=100\n").has_panel_size);
  EXPECT_FALSE(ParsePlace("panel_w=abc\npanel_h=100\n").has_panel_size);
}

TEST(PlaceTest, ClampRectToWork) {
  ShelfRect work;
  work.right = 1920;
  work.bottom = 1040;
  ShelfRect r;
  r.left = 1800;
  r.top = 1000;
  r.right = 2100;
  r.bottom = 1400;
  ShelfRect c = ClampRectToWork(r, work);
  EXPECT_EQ(c.width(), 300);
  EXPECT_EQ(c.height(), 400);
  EXPECT_EQ(c.right, 1920);
  EXPECT_EQ(c.bottom, 1040);
  r.left = -5000;
  r.top = -10;
  r.right = 0;
  r.bottom = 5000;  // taller than the work area
  c = ClampRectToWork(r, work);
  EXPECT_EQ(c.left, 0);
  EXPECT_EQ(c.top, 0);
  EXPECT_EQ(c.width(), 1920);
  EXPECT_EQ(c.height(), 1040);
}

TEST(PlaceTest, DefaultIsBottomRight) {
  const ShelfPlace p = DefaultPlace(Work(), 64, 12);
  const ShelfRect h = HandleRect(p, Work(), 64, 16);
  EXPECT_EQ(h.right, 1920 - 12);
  EXPECT_EQ(h.bottom, 1040);
  EXPECT_EQ(h.width(), 64);
  EXPECT_EQ(h.height(), 16);
}

TEST(PlaceTest, SnapsToNearEdges) {
  const ShelfRect w = Work();
  ShelfPlace p = PlaceFromDrop(20, 500, w, 48);
  EXPECT_EQ(p.edge, Edge::kLeft);
  EXPECT_TRUE(p.snapped);
  ShelfRect h = HandleRect(p, w, 64, 16);
  EXPECT_EQ(h.left, 0);
  EXPECT_EQ(h.width(), 16);  // vertical along the left edge
  EXPECT_EQ(h.height(), 64);
  EXPECT_EQ(h.top, 500 - 32);

  p = PlaceFromDrop(900, 10, w, 48);
  EXPECT_EQ(p.edge, Edge::kTop);
  EXPECT_TRUE(p.snapped);
  EXPECT_EQ(HandleRect(p, w, 64, 16).top, 0);

  p = PlaceFromDrop(1915, 300, w, 48);
  EXPECT_EQ(p.edge, Edge::kRight);
  EXPECT_EQ(HandleRect(p, w, 64, 16).right, 1920);

  // Over the taskbar (below the work area) counts as the bottom edge.
  p = PlaceFromDrop(700, 1070, w, 48);
  EXPECT_EQ(p.edge, Edge::kBottom);
  EXPECT_TRUE(p.snapped);

  // Far from every edge: stays where it was dropped.
  p = PlaceFromDrop(900, 400, w, 48);
  EXPECT_FALSE(p.snapped);
  h = HandleRect(p, w, 64, 16);
  EXPECT_EQ((h.left + h.right) / 2, 900);
  EXPECT_EQ((h.top + h.bottom) / 2, 400);
}

TEST(PlaceTest, OffScreenComesBack) {
  ShelfPlace p;
  p.edge = Edge::kRight;
  p.snapped = true;
  p.has_position = true;
  p.x = 3800;  // saved on a second monitor that is gone
  p.y = 2000;
  const ShelfRect h = HandleRect(p, Work(), 64, 16);
  EXPECT_EQ(h.right, 1920);
  EXPECT_EQ(h.bottom, 1040);
  EXPECT_GE(h.top, 0);

  ShelfPlace free_place;
  free_place.edge = Edge::kTop;
  free_place.snapped = false;
  free_place.x = -500;
  free_place.y = -500;
  const ShelfRect f = HandleRect(free_place, Work(), 64, 16);
  EXPECT_EQ(f.left, 0);
  EXPECT_EQ(f.top, 0);
}

TEST(PlaceTest, PanelOpensAwayFromTheEdge) {
  const ShelfRect w = Work();
  ShelfPlace p = DefaultPlace(w, 64, 12);
  ShelfRect h = HandleRect(p, w, 64, 16);
  ShelfRect panel = PanelRect(h, p.edge, w, 372, 300, 4);
  EXPECT_EQ(panel.bottom, h.top - 4);
  EXPECT_EQ(panel.right, 1920);  // kept inside the work area
  EXPECT_EQ(PanelSpace(h, p.edge, w, 4), h.top - 4);

  p = PlaceFromDrop(5, 500, w, 48);
  h = HandleRect(p, w, 64, 16);
  panel = PanelRect(h, p.edge, w, 372, 300, 4);
  EXPECT_EQ(panel.left, h.right + 4);
  EXPECT_EQ((panel.top + panel.bottom) / 2, 500);
  EXPECT_EQ(PanelSpace(h, p.edge, w, 4), 1040);

  p = PlaceFromDrop(1000, 3, w, 48);
  h = HandleRect(p, w, 64, 16);
  panel = PanelRect(h, p.edge, w, 372, 2000, 4);  // too tall: clamped
  EXPECT_EQ(panel.top, 0);
  EXPECT_EQ(PanelSpace(h, p.edge, w, 4), 1040 - 16 - 4);

  p = PlaceFromDrop(1918, 30, w, 48);
  h = HandleRect(p, w, 64, 16);
  panel = PanelRect(h, p.edge, w, 372, 300, 4);
  EXPECT_EQ(panel.right, h.left - 4);
  EXPECT_EQ(panel.top, 0);
}

std::vector<uint8_t> MakeDib(int width, int height, int bpp, int colors) {
  const int stride = ((width * bpp + 31) / 32) * 4;
  std::vector<uint8_t> d(40 + colors * 4 + stride * height, 0);
  const auto put32 = [&](size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) d[at + i] = static_cast<uint8_t>(v >> (8 * i));
  };
  put32(0, 40);
  put32(4, static_cast<uint32_t>(width));
  put32(8, static_cast<uint32_t>(-height));  // top-down
  d[12] = 1;
  d[14] = static_cast<uint8_t>(bpp);
  return d;
}

TEST(DibTest, ParsesHeader) {
  DibInfo info;
  std::vector<uint8_t> dib = MakeDib(3, 2, 24, 0);
  ASSERT_TRUE(ParseDibHeader(dib, &info));
  EXPECT_EQ(info.width, 3);
  EXPECT_EQ(info.height, 2);
  EXPECT_EQ(info.bits_offset, 40u);

  dib = MakeDib(8, 8, 8, 256);
  ASSERT_TRUE(ParseDibHeader(dib, &info));
  EXPECT_EQ(info.bits_offset, 40u + 1024u);

  dib.resize(dib.size() - 1);  // pixels cut short
  EXPECT_FALSE(ParseDibHeader(dib, &info));
  EXPECT_FALSE(ParseDibHeader(std::vector<uint8_t>(10, 0), &info));
}

}  // namespace
}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc
