#include "renderer/win32/copy_shelf_model.h"

#include <string>

#include "testing/gunit.h"

namespace mozc {
namespace renderer {
namespace win32 {
namespace {

TEST(ShelfModelTest, NewestIsLastAndUnpinnedAreCapped) {
  ShelfModel m;
  for (int i = 0; i < 7; ++i) m.Add(L"t" + std::to_wstring(i), 1000 + i);
  ASSERT_EQ(m.cards().size(), ShelfModel::kMaxUnpinned);
  EXPECT_EQ(m.cards().front().text, L"t2");
  EXPECT_EQ(m.cards().back().text, L"t6");
}

TEST(ShelfModelTest, PinnedCardsSurviveAndTotalIsCapped) {
  ShelfModel m;
  const uint64_t pinned = m.Add(L"keep", 0);
  ASSERT_TRUE(m.SetPinned(pinned, true, 0));
  for (int i = 0; i < 10; ++i) m.Add(L"t" + std::to_wstring(i), 10 + i);
  ASSERT_NE(m.Find(pinned), nullptr);
  EXPECT_EQ(m.cards().size(), 1 + ShelfModel::kMaxUnpinned);
  // Pin everything: total never exceeds 8 and the newest card stays.
  for (int i = 0; i < 12; ++i) {
    const uint64_t id = m.Add(L"p" + std::to_wstring(i), 100 + i);
    ASSERT_NE(id, 0u);
    m.SetPinned(id, true, 100 + i);
  }
  EXPECT_LE(m.cards().size(), ShelfModel::kMaxTotal);
  EXPECT_EQ(m.cards().back().text, L"p11");
}

TEST(ShelfModelTest, SameTextMovesToNewestAndKeepsPin) {
  ShelfModel m;
  const uint64_t a = m.Add(L"a", 0);
  m.SetPinned(a, true, 0);
  m.Add(L"b", 1);
  EXPECT_EQ(m.Add(L"a", 2), a);
  EXPECT_EQ(m.cards().size(), 2u);
  EXPECT_EQ(m.cards().back().text, L"a");
  EXPECT_TRUE(m.cards().back().pinned);
}

TEST(ShelfModelTest, ExpiryAndFade) {
  ShelfModel m;
  m.SetFadeMs(60000);
  const uint64_t a = m.Add(L"a", 0);
  const uint64_t p = m.Add(L"p", 0);
  m.SetPinned(p, true, 0);
  EXPECT_FALSE(m.Expire(59999));
  EXPECT_DOUBLE_EQ(m.FadeFraction(*m.Find(a), 30000), 0.0);
  EXPECT_GT(m.FadeFraction(*m.Find(a), 58500), 0.4);
  EXPECT_TRUE(m.Expire(60000));
  EXPECT_EQ(m.Find(a), nullptr);
  EXPECT_NE(m.Find(p), nullptr);
}

TEST(ShelfModelTest, NeverFadeAndTouch) {
  ShelfModel m;
  m.SetFadeMs(0);
  m.Add(L"a", 0);
  EXPECT_FALSE(m.Expire(10000000));
  m.SetFadeMs(1000);
  const uint64_t b = m.Add(L"b", 0);
  m.Touch(b, 900);
  EXPECT_FALSE(m.Expire(1500));
  EXPECT_TRUE(m.Expire(1900));
}

TEST(ShelfModelTest, LongAndHugeText) {
  ShelfModel m;
  const uint64_t id = m.Add(std::wstring(ShelfModel::kLongTextChars + 1, L'x'), 0);
  ASSERT_NE(id, 0u);
  EXPECT_TRUE(m.Find(id)->long_text);
  EXPECT_EQ(m.Add(std::wstring(ShelfModel::kMaxKeptChars + 1, L'x'), 0), 0u);
  EXPECT_EQ(m.Add(L"", 0), 0u);
}

TEST(ShelfModelTest, Preview) {
  EXPECT_EQ(MakeShelfPreview(L"  one \r\n\r\n two\nthree"), L"one\ntwo");
  EXPECT_EQ(MakeShelfPreview(L"single"), L"single");
  EXPECT_EQ(MakeShelfPreview(L"abcdef", 2, 3), L"abc");
  EXPECT_EQ(MakeShelfPreview(L"\n\n  \n"), L"");
}

TEST(ShelfModelTest, PrivacyMarks) {
  ClipboardPrivacyMarks m;
  EXPECT_FALSE(ShouldSkipClipboard(m));
  m.has_exclude_from_monitor = true;
  EXPECT_TRUE(ShouldSkipClipboard(m));
  m = {};
  m.has_can_include_in_history = true;
  m.can_include_in_history = 0;
  EXPECT_TRUE(ShouldSkipClipboard(m));
  m.can_include_in_history = 1;
  EXPECT_FALSE(ShouldSkipClipboard(m));
  m.has_can_upload_to_cloud = true;
  m.can_upload_to_cloud = 0;
  EXPECT_TRUE(ShouldSkipClipboard(m));
}

}  // namespace
}  // namespace win32
}  // namespace renderer
}  // namespace mozc
