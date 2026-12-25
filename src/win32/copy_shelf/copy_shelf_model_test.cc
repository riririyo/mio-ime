#include "win32/copy_shelf/copy_shelf_model.h"

#include <cstdint>
#include <map>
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

TEST(ShelfModelTest, PinnedCardsSurviveAndAreCappedAtTwenty) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"a", 0);
  const uint64_t f = m.AddFiles({L"C:\\x\\a.txt"}, 0);
  const uint64_t img = m.AddImage(std::vector<uint8_t>(64, 1), 4, 4, 0);
  EXPECT_EQ(m.SetPinned(a, true), PinResult::kDone);
  EXPECT_EQ(m.SetPinned(f, true), PinResult::kDone);   // files too
  EXPECT_EQ(m.SetPinned(img, true), PinResult::kDone);  // and pictures
  EXPECT_TRUE(m.TakePinsChanged());
  EXPECT_FALSE(m.TakePinsChanged());
  for (int i = 0; i < 20; ++i) m.AddText(L"t" + std::to_wstring(i), 10 + i);
  ASSERT_NE(m.Find(a), nullptr);
  ASSERT_NE(m.Find(f), nullptr);
  ASSERT_NE(m.Find(img), nullptr);
  EXPECT_EQ(m.size(), 3 + ShelfModel::kMaxUnpinned);
  EXPECT_FALSE(m.TakePinsChanged());  // unpinned copies only
  // Up to 20 pinned cards; the 21st is refused and stays unpinned.
  for (int i = 3; i < 20; ++i) {
    const uint64_t id = m.AddText(L"p" + std::to_wstring(i), 100 + i);
    ASSERT_NE(id, 0u);
    ASSERT_EQ(m.SetPinned(id, true), PinResult::kDone);
  }
  EXPECT_EQ(m.PinnedCount(), ShelfModel::kMaxPinned);
  const uint64_t extra = m.AddText(L"extra", 200);
  EXPECT_EQ(m.SetPinned(extra, true), PinResult::kTooMany);
  EXPECT_FALSE(m.Find(extra)->pinned);
  EXPECT_EQ(m.SetPinned(9999, true), PinResult::kNotFound);
  // Shown: all pinned cards and up to 6 others.
  for (int i = 0; i < 10; ++i) m.AddText(L"u" + std::to_wstring(i), 300 + i);
  EXPECT_EQ(m.size(), ShelfModel::kMaxPinned + ShelfModel::kMaxUnpinned);
  // A card that loses the pin stays until the next copy pushes it out.
  m.TakePinsChanged();
  EXPECT_EQ(m.SetPinned(a, false), PinResult::kDone);
  EXPECT_TRUE(m.TakePinsChanged());
  EXPECT_NE(m.Find(a), nullptr);
  m.AddText(L"next", 400);
  EXPECT_EQ(m.Find(a), nullptr);
  EXPECT_EQ(m.size(), ShelfModel::kMaxPinned - 1 + ShelfModel::kMaxUnpinned);
  // Now there is room for one more pin.
  EXPECT_EQ(m.SetPinned(m.cards().back().id, true), PinResult::kDone);
}

TEST(ShelfModelTest, PinnedImagesAreCapped) {
  ShelfModel m;
  const size_t big = ShelfModel::kMaxImageBytes;
  const uint64_t a = m.AddImage(std::vector<uint8_t>(big, 1), 1, 1, 0);
  const uint64_t b = m.AddImage(std::vector<uint8_t>(big, 2), 1, 1, 1);
  ASSERT_EQ(m.SetPinned(a, true), PinResult::kDone);
  ASSERT_EQ(m.SetPinned(b, true), PinResult::kDone);
  EXPECT_EQ(m.PinnedImageBytes(), 2 * big);
  const uint64_t c = m.AddImage(std::vector<uint8_t>(16, 3), 1, 1, 2);
  EXPECT_EQ(m.SetPinned(c, true), PinResult::kImagesTooLarge);
  // Pinned pictures are not pushed out by new ones.
  m.AddImage(std::vector<uint8_t>(big, 4), 1, 1, 3);
  m.AddImage(std::vector<uint8_t>(big, 5), 1, 1, 4);
  const uint64_t last = m.AddImage(std::vector<uint8_t>(big, 6), 1, 1, 5);
  EXPECT_NE(m.Find(a), nullptr);
  EXPECT_NE(m.Find(b), nullptr);
  EXPECT_EQ(m.cards().back().id, last);
  EXPECT_LE(m.ImageBytes() - m.PinnedImageBytes(),
            ShelfModel::kMaxImageBytesTotal);
  // A file name is kept only while the pin is on.
  m.SetImageFile(a, "img-1.dib");
  EXPECT_EQ(m.Find(a)->image_file, "img-1.dib");
  m.SetPinned(a, false);
  EXPECT_EQ(m.Find(a)->image_file, "");
}

TEST(ShelfModelTest, RestoreKeepsTheCopiedOrder) {
  ShelfModel m;
  const uint64_t now = m.AddText(L"now", 0, 5000);
  ShelfCard old_text;
  old_text.kind = CardKind::kText;
  old_text.text = L"old";
  old_text.copied_at = 1000;
  const uint64_t o = m.Restore(old_text);
  ASSERT_NE(o, 0u);
  ShelfCard mid;
  mid.kind = CardKind::kFiles;
  mid.paths = {L"C:\\gone\\a.txt"};
  mid.copied_at = 3000;
  const uint64_t f = m.Restore(mid);
  ShelfCard unknown;  // migrated from copy_pins.tsv: no time
  unknown.kind = CardKind::kText;
  unknown.text = L"from the old list";
  const uint64_t u = m.Restore(unknown);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{now, f, o, u}));
  EXPECT_TRUE(m.Find(o)->pinned);
  EXPECT_TRUE(m.Find(u)->pinned);
  EXPECT_FALSE(m.Find(now)->pinned);
  EXPECT_FALSE(m.TakePinsChanged());  // putting back is not a change
  // The same text again: one card, pinned.
  ShelfCard dup;
  dup.kind = CardKind::kText;
  dup.text = L"now";
  EXPECT_EQ(m.Restore(dup), now);
  EXPECT_TRUE(m.Find(now)->pinned);
  EXPECT_EQ(m.size(), 4u);
  // Empty cards and more than 20 are refused.
  ShelfCard empty;
  EXPECT_EQ(m.Restore(empty), 0u);
  for (int i = 0; i < 30; ++i) {
    ShelfCard c;
    c.kind = CardKind::kText;
    c.text = L"x" + std::to_wstring(i);
    c.copied_at = 10 + i;
    m.Restore(c);
  }
  EXPECT_EQ(m.PinnedCount(), ShelfModel::kMaxPinned);
}

TEST(ShelfModelTest, PinChangesAreReported) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"a", 0, 100);
  m.AddText(L"b", 1, 200);
  EXPECT_FALSE(m.TakePinsChanged());
  m.SetPinned(a, true);
  EXPECT_TRUE(m.TakePinsChanged());
  // Copied again: a new time, saved.
  EXPECT_EQ(m.AddText(L"a", 2, 300), a);
  EXPECT_EQ(m.Find(a)->copied_at, 300);
  EXPECT_TRUE(m.TakePinsChanged());
  // Edited: saved.
  ASSERT_TRUE(m.EditText(a, L"a2"));
  EXPECT_TRUE(m.TakePinsChanged());
  ASSERT_TRUE(m.EditText(a, L"a2"));  // same text: nothing to save
  EXPECT_FALSE(m.TakePinsChanged());
  // Closing the unpinned ones: nothing to save; the pinned one stays.
  m.ClearUnpinned();
  EXPECT_FALSE(m.TakePinsChanged());
  EXPECT_EQ(m.size(), 1u);
  // Switching the shelf off clears RAM only.
  m.Clear();
  EXPECT_FALSE(m.TakePinsChanged());
  // Removing a pinned card: saved.
  const uint64_t c = m.AddText(L"c", 3);
  m.SetPinned(c, true);
  m.TakePinsChanged();
  EXPECT_TRUE(m.Remove(c));
  EXPECT_TRUE(m.TakePinsChanged());
}

TEST(ShelfModelTest, SameContentMovesToNewestAndKeepsPins) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"a", 0);
  m.SetPinned(a, true);
  m.AddText(L"b", 1);
  EXPECT_EQ(m.AddText(L"a", 2), a);
  EXPECT_EQ(m.cards().back().id, a);
  EXPECT_TRUE(m.cards().back().pinned);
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
  ASSERT_EQ(m.SetPinned(c, true), PinResult::kDone);
  ASSERT_EQ(m.SetPinned(b, true), PinResult::kDone);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{f, a, c, b}));
  const uint64_t d = m.AddText(L"d", 6);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{d, f, a, c, b}));
  // A pinned card copied again also comes back to the top, pins kept.
  EXPECT_EQ(m.AddText(L"b", 7), b);
  EXPECT_EQ(m.IdsNewestFirst(), (std::vector<uint64_t>{b, d, f, a, c}));
  EXPECT_TRUE(m.Find(b)->pinned);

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
  EXPECT_EQ(m.SetPinned(f, true), PinResult::kDone);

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
  // A pinned card too (it moves to the top, so the time follows).
  m.SetPinned(b, true);
  EXPECT_EQ(m.AddText(L"b", 3, 4000), b);
  EXPECT_EQ(m.Find(b)->copied_at, 4000);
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
  m.SetPinned(a, true);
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
  m.SetPinned(other, true);
  ASSERT_TRUE(m.EditText(apple, L"みかん"));
  EXPECT_EQ(m.Find(other), nullptr);
  ASSERT_NE(m.Find(apple), nullptr);
  EXPECT_TRUE(m.Find(apple)->pinned);
  EXPECT_EQ(m.size(), 2u);
  // Long text.
  ASSERT_TRUE(
      m.EditText(apple, std::wstring(ShelfModel::kLongTextChars + 1, L'x')));
  EXPECT_TRUE(m.Find(apple)->long_text);
}

TEST(ShelfHelpersTest, BmpFileFromDib) {
  // 2 x 1 pixels of 24 bits: a 40-byte header and one row of 8 bytes.
  std::vector<uint8_t> dib(48, 0);
  dib[0] = 40;
  dib[4] = 2;
  dib[8] = 1;
  dib[12] = 1;
  dib[14] = 24;
  const std::vector<uint8_t> bmp = BmpFileFromDib(dib);
  ASSERT_EQ(bmp.size(), 62u);
  EXPECT_EQ(bmp[0], 'B');
  EXPECT_EQ(bmp[1], 'M');
  EXPECT_EQ(bmp[2], 62);
  EXPECT_EQ(bmp[10], 54);  // where the pixels start
  EXPECT_EQ(std::vector<uint8_t>(bmp.begin() + 14, bmp.end()), dib);
  dib.resize(41);  // too short for its pixels
  EXPECT_TRUE(BmpFileFromDib(dib).empty());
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

TEST(SavedPinsTest, RoundTrip) {
  std::vector<SavedPin> pins(3);
  pins[0].kind = CardKind::kText;
  pins[0].copied_at = 1765900000;
  pins[0].text = "two\r\nlines\tand \\ a tab";
  pins[1].kind = CardKind::kFiles;
  pins[1].copied_at = 0;
  pins[1].paths = {"C:\\Users\\a\\report.pdf", "D:\\写真\\b.png"};
  pins[2].kind = CardKind::kImage;
  pins[2].copied_at = 42;
  pins[2].image_width = 640;
  pins[2].image_height = 480;
  pins[2].image_file = "img-42-1.dib";
  const std::string file = SerializeSavedPins(pins);
  EXPECT_EQ(file.rfind("#", 0), 0u);  // header first
  const std::vector<SavedPin> back = ParseSavedPins(file);
  ASSERT_EQ(back.size(), 3u);
  EXPECT_EQ(back[0].kind, CardKind::kText);
  EXPECT_EQ(back[0].copied_at, 1765900000);
  EXPECT_EQ(back[0].text, pins[0].text);
  EXPECT_EQ(back[1].kind, CardKind::kFiles);
  EXPECT_EQ(back[1].paths, pins[1].paths);
  EXPECT_EQ(back[1].copied_at, 0);
  EXPECT_EQ(back[2].kind, CardKind::kImage);
  EXPECT_EQ(back[2].image_width, 640);
  EXPECT_EQ(back[2].image_height, 480);
  EXPECT_EQ(back[2].image_file, "img-42-1.dib");
  // One card per line, whatever the text holds.
  size_t lines = 0;
  for (char c : file) lines += c == '\n';
  EXPECT_EQ(lines, 2u + 3u);
}

TEST(SavedPinsTest, BrokenLinesAreSkipped) {
  const std::vector<SavedPin> pins = ParseSavedPins(
      "# comment\n"
      "x\t1\tunknown kind\n"
      "t\t1\t\n"                       // empty text
      "t\tabc\tno time\r\n"           // a bad time counts as unknown
      "f\t2\n"                          // no path
      "i\t3\t10\t10\t..\\evil.dib\n"  // not a name the shelf wrote
      "i\t3\t0\t10\timg-1.dib\n"      // no width
      "i\t3\t10\t10\timg-1.dib\n");
  ASSERT_EQ(pins.size(), 2u);
  EXPECT_EQ(pins[0].text, "no time");
  EXPECT_EQ(pins[0].copied_at, 0);
  EXPECT_EQ(pins[1].image_file, "img-1.dib");
  EXPECT_TRUE(ParseSavedPins("").empty());
  // A name that is no image file name is not written either.
  std::vector<SavedPin> bad(1);
  bad[0].kind = CardKind::kImage;
  bad[0].image_width = bad[0].image_height = 1;
  bad[0].image_file = "../x.dib";
  EXPECT_TRUE(ParseSavedPins(SerializeSavedPins(bad)).empty());
}

TEST(SavedPinsTest, ImageFileNames) {
  EXPECT_TRUE(IsPinImageFileName("img-1765900000-3.dib"));
  EXPECT_TRUE(IsPinImageFileName("a_b.dib"));
  EXPECT_FALSE(IsPinImageFileName(".dib"));
  EXPECT_FALSE(IsPinImageFileName("img.png"));
  EXPECT_FALSE(IsPinImageFileName("..\\img.dib"));
  EXPECT_FALSE(IsPinImageFileName("a/b.dib"));
  EXPECT_FALSE(IsPinImageFileName("a.b.dib"));
  EXPECT_FALSE(IsPinImageFileName(""));
}

TEST(OldPinsTest, ReadsCopyPinsTsv) {
  // copy_pins.tsv as round 14 (and the settings dialog) wrote it.
  EXPECT_EQ(ParsePinsFile("# sakiyomi: pinned copy-history items (one per "
                          "line).\n住所\ntab\\there\r\n\nback\\\\slash"),
            std::vector<std::string>({"住所", "tab\there", "back\\slash"}));
  EXPECT_TRUE(ParsePinsFile("").empty());
  EXPECT_EQ(UnescapePinLine("a\\nb"), "a\nb");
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

// --- Round 16 ---------------------------------------------------------------

TEST(SearchTest, FoldsWidthCaseAndKana) {
  EXPECT_EQ(FoldForSearch(L"ＡｂＣ１２"), L"abc12");
  EXPECT_EQ(FoldForSearch(L"カタカナ"), L"かたかな");
  EXPECT_EQ(FoldForSearch(L"ｶﾞｷﾞﾊﾟｰﾃｨｰ"), L"がぎぱーてぃー");
  EXPECT_EQ(FoldForSearch(L"ｳﾞｧ"), L"ゔぁ");
  EXPECT_EQ(FoldForSearch(L"a\u3000b"), L"a b");
  EXPECT_EQ(FoldForSearch(L"ﾞあ"), L"\u309Bあ");  // a lone mark stays
}

TEST(SearchTest, CardMatches) {
  ShelfCard text;
  text.kind = CardKind::kText;
  text.text = L"会議の資料をメールで送ります (Report.PDF)";
  EXPECT_TRUE(CardMatches(text, L""));
  EXPECT_TRUE(CardMatches(text, L"   "));
  EXPECT_TRUE(CardMatches(text, L"めーる"));
  EXPECT_TRUE(CardMatches(text, L"ﾒｰﾙ"));
  EXPECT_TRUE(CardMatches(text, L"report.pdf"));
  EXPECT_TRUE(CardMatches(text, L"ＲＥＰＯＲＴ"));
  EXPECT_TRUE(CardMatches(text, L"資料　メール"));  // every word
  EXPECT_FALSE(CardMatches(text, L"資料 電話"));
  EXPECT_FALSE(CardMatches(text, L"xyz"));

  ShelfCard files;
  files.kind = CardKind::kFiles;
  files.paths = {L"C:\\Users\\a\\見積書.xlsx", L"D:\\photos\\IMG_01.jpg"};
  EXPECT_TRUE(CardMatches(files, L"見積"));
  EXPECT_TRUE(CardMatches(files, L"img_01"));
  EXPECT_FALSE(CardMatches(files, L"users"));  // file names only

  ShelfCard image;
  image.kind = CardKind::kImage;
  EXPECT_TRUE(CardMatches(image, L""));
  EXPECT_FALSE(CardMatches(image, L"請求"));  // not read (yet)
  image.image_text = L"請求書\n2026年12月";
  EXPECT_TRUE(CardMatches(image, L"請求"));
  EXPECT_TRUE(CardMatches(image, L"２０２６"));
}

TEST(SearchTest, IdsMatchingKeepsTheOrder) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"りんご", 1);
  m.AddText(L"みかん", 2);
  const uint64_t c = m.AddText(L"リンゴジュース", 3);
  EXPECT_EQ(m.IdsMatching(L"りんご"), (std::vector<uint64_t>{c, a}));
  EXPECT_EQ(m.IdsMatching(L"").size(), 3u);
  EXPECT_TRUE(m.IdsMatching(L"ぶどう").empty());
}

TEST(OcrTextTest, JoinsLinesAndDropsJapaneseSpaces) {
  EXPECT_EQ(JoinOcrLines({L"請 求 書 の 送 付", L"2026 年 12 月 18 日"}),
            L"請求書の送付\n2026年12月18日");
  EXPECT_EQ(JoinOcrLines({L"Hello  world", L"  ", L"Windows の 設定"}),
            L"Hello world\nWindowsの設定");
  EXPECT_EQ(JoinOcrLines({L" 先頭 と 末尾 "}), L"先頭と末尾");
  EXPECT_EQ(JoinOcrLines({}), L"");
}

TEST(OcrTextTest, ImageTextIsKeptAndSaved) {
  ShelfModel m;
  const uint64_t img = m.AddImage(std::vector<uint8_t>(64, 1), 4, 4, 0, 5);
  const uint64_t t = m.AddText(L"t", 0);
  EXPECT_FALSE(m.SetImageText(t, L"x"));
  EXPECT_TRUE(m.SetImageText(img, L"文字"));
  EXPECT_FALSE(m.TakePinsChanged());  // not pinned: nothing to save
  EXPECT_TRUE(m.Find(img)->image_text_done);
  ASSERT_EQ(m.SetPinned(img, true), PinResult::kDone);
  m.TakePinsChanged();
  EXPECT_TRUE(m.SetImageText(img, L"文字2"));
  EXPECT_TRUE(m.TakePinsChanged());

  SavedPin pin;
  pin.kind = CardKind::kImage;
  pin.copied_at = 9;
  pin.image_width = 4;
  pin.image_height = 4;
  pin.image_file = "img-1.dib";
  pin.has_image_text = true;
  pin.image_text = "請求\t書\n2行目";
  SavedPin plain = pin;
  plain.has_image_text = false;
  plain.image_text.clear();
  const std::vector<SavedPin> back =
      ParseSavedPins(SerializeSavedPins({pin, plain}));
  ASSERT_EQ(back.size(), 2u);
  EXPECT_TRUE(back[0].has_image_text);
  EXPECT_EQ(back[0].image_text, "請求\t書\n2行目");
  EXPECT_FALSE(back[1].has_image_text);
  // An empty text read is kept as "read" (not read again).
  pin.image_text.clear();
  const std::vector<SavedPin> empty = ParseSavedPins(SerializeSavedPins({pin}));
  ASSERT_EQ(empty.size(), 1u);
  EXPECT_TRUE(empty[0].has_image_text);
  EXPECT_EQ(empty[0].image_text, "");
}

TEST(MultiPasteTest, JoinsInTheChosenOrder) {
  EXPECT_EQ(JoinForMultiPaste({L"b", L"a", L"c"}), L"b\na\nc");
  EXPECT_EQ(JoinForMultiPaste({L"one"}), L"one");
  EXPECT_EQ(JoinForMultiPaste({}), L"");
}

TEST(TemplateTest, ParsesBlanks) {
  EXPECT_EQ(TemplateBlankNames(L"{宛名} 様\n{日付}に{宛名}へ"),
            (std::vector<std::wstring>{L"宛名", L"日付"}));
  EXPECT_EQ(TemplateBlankNames(L"｛会社名｝の{担当｝さん"),
            (std::vector<std::wstring>{L"会社名", L"担当"}));
  EXPECT_TRUE(TemplateBlankNames(L"穴なし").empty());
  EXPECT_TRUE(TemplateBlankNames(L"{}{ }{\u3000}").empty());
  // Unclosed and lone braces are plain text.
  EXPECT_TRUE(TemplateBlankNames(L"{宛名 様").empty());
  EXPECT_TRUE(TemplateBlankNames(L"宛名} 様").empty());
  EXPECT_EQ(TemplateBlankNames(L"{a {b}"), (std::vector<std::wstring>{L"b"}));
  // Braces inside braces, code and JSON stay as they are.
  EXPECT_TRUE(TemplateBlankNames(L"{a{b}}").empty());
  EXPECT_TRUE(TemplateBlankNames(L"{\"key\": {\"a\": 1}}").empty());
  EXPECT_TRUE(TemplateBlankNames(L"{\"a\": 1}").empty());
  EXPECT_TRUE(TemplateBlankNames(L"a { color: red; }").empty());
  EXPECT_TRUE(TemplateBlankNames(L"if (x) {\n  y();\n}").empty());
  EXPECT_TRUE(
      TemplateBlankNames(L"{1234567890123456789012345678901}").empty());
}

TEST(TemplateTest, Fills) {
  const std::map<std::wstring, std::wstring> v = {{L"宛名", L"山田"},
                                                  {L"日付", L""}};
  EXPECT_EQ(FillTemplate(L"{宛名} 様、{日付}に{宛名}さんへ", v),
            L"山田 様、に山田さんへ");
  EXPECT_EQ(FillTemplate(L"{会社}の{宛名}", v), L"{会社}の山田");
  EXPECT_EQ(FillTemplate(L"{a{宛名}} {宛名", v), L"{a{宛名}} {宛名");
  EXPECT_EQ(FillTemplate(L"｛宛名｝", v), L"山田");
  const std::vector<TemplatePart> parts = ParseTemplate(L"x{宛名}y");
  ASSERT_EQ(parts.size(), 3u);
  EXPECT_FALSE(parts[0].blank);
  EXPECT_TRUE(parts[1].blank);
  EXPECT_EQ(parts[1].text, L"宛名");
  EXPECT_EQ(parts[1].raw, L"{宛名}");
}

TEST(TemplateTest, TemplatesArePinnedAndSaved) {
  ShelfModel m;
  const uint64_t a = m.AddText(L"{宛名} 様", 1, 10);
  const uint64_t img = m.AddImage(std::vector<uint8_t>(64, 1), 4, 4, 0);
  EXPECT_EQ(m.SetTemplate(img, true), PinResult::kNotFound);  // text only
  m.TakePinsChanged();
  EXPECT_EQ(m.SetTemplate(a, true), PinResult::kDone);
  EXPECT_TRUE(m.Find(a)->pinned);
  EXPECT_TRUE(m.Find(a)->is_template);
  EXPECT_TRUE(m.TakePinsChanged());
  // Editing keeps it a template.
  EXPECT_TRUE(m.EditText(a, L"{宛名} 様へ"));
  EXPECT_TRUE(m.Find(a)->is_template);
  // Off: back to a pinned card.
  EXPECT_EQ(m.SetTemplate(a, false), PinResult::kDone);
  EXPECT_TRUE(m.Find(a)->pinned);
  EXPECT_FALSE(m.Find(a)->is_template);
  // Unpinning a template ends it too.
  EXPECT_EQ(m.SetTemplate(a, true), PinResult::kDone);
  EXPECT_EQ(m.SetPinned(a, false), PinResult::kDone);
  EXPECT_FALSE(m.Find(a)->is_template);
  // Counts toward the 20 pinned cards.
  for (int i = 0; i < 20; ++i) {
    const uint64_t id = m.AddText(L"p" + std::to_wstring(i), 100 + i);
    ASSERT_EQ(m.SetPinned(id, true), PinResult::kDone);
  }
  EXPECT_EQ(m.SetTemplate(a, true), PinResult::kTooMany);
  EXPECT_FALSE(m.Find(a)->is_template);

  // Saved as an "s" line; restored as a template.
  SavedPin pin;
  pin.kind = CardKind::kText;
  pin.copied_at = 7;
  pin.text = "{宛名} 様";
  pin.is_template = true;
  SavedPin normal = pin;
  normal.is_template = false;
  normal.text = "普通";
  const std::string file = SerializeSavedPins({pin, normal});
  EXPECT_NE(file.find("s\t7\t{宛名} 様\n"), std::string::npos);
  const std::vector<SavedPin> back = ParseSavedPins(file);
  ASSERT_EQ(back.size(), 2u);
  EXPECT_TRUE(back[0].is_template);
  EXPECT_EQ(back[0].text, "{宛名} 様");
  EXPECT_FALSE(back[1].is_template);

  ShelfModel r;
  ShelfCard card;
  card.kind = CardKind::kText;
  card.text = L"{宛名} 様";
  card.is_template = true;
  const uint64_t id = r.Restore(card);
  ASSERT_NE(id, 0u);
  EXPECT_TRUE(r.Find(id)->is_template);
  EXPECT_TRUE(r.Find(id)->pinned);
}

}  // namespace
}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc
