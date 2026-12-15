// sakiyomi copy shelf: the card list behind the small window that shows what
// was just copied. Plain C++ (no Windows headers) so that it can be tested.
// RAM only: nothing here is ever written to disk.

#ifndef MOZC_RENDERER_WIN32_COPY_SHELF_MODEL_H_
#define MOZC_RENDERER_WIN32_COPY_SHELF_MODEL_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mozc {
namespace renderer {
namespace win32 {

struct ShelfCard {
  uint64_t id = 0;
  std::wstring text;
  bool pinned = false;
  bool long_text = false;       // more than kLongTextChars characters.
  uint64_t expire_ms = 0;       // 0 = never expires on its own.
};

class ShelfModel {
 public:
  // Unpinned cards kept on screen; older unpinned cards are removed first.
  static constexpr size_t kMaxUnpinned = 5;
  // Unpinned plus pinned cards. Pinned cards do not count toward kMaxUnpinned.
  static constexpr size_t kMaxTotal = 8;
  // Text longer than this is shown as a "long text" card (still usable).
  static constexpr size_t kLongTextChars = 20000;
  // Text longer than this is not kept at all (RAM safety).
  static constexpr size_t kMaxKeptChars = 1000000;
  // The last part of the life of a card, in which it is drawn faded.
  static constexpr uint64_t kFadeOutMs = 3000;

  // 0 = cards never fade out on their own.
  void SetFadeMs(uint64_t fade_ms) { fade_ms_ = fade_ms; }
  uint64_t fade_ms() const { return fade_ms_; }

  // Adds a card for |text| (newest last). If the same text is already on the
  // shelf, that card is moved to the newest place instead (keeping its pin).
  // Returns the card id, or 0 if the text is empty or too big to keep.
  uint64_t Add(const std::wstring& text, uint64_t now_ms);

  bool Remove(uint64_t id);
  bool SetPinned(uint64_t id, bool pinned, uint64_t now_ms);
  // Delays the end of an unpinned card (used while the mouse is over it).
  void Touch(uint64_t id, uint64_t now_ms);
  // Removes the cards whose time is over. Returns true if any was removed.
  bool Expire(uint64_t now_ms);
  void Clear() { cards_.clear(); }

  const ShelfCard* Find(uint64_t id) const;
  // Oldest first, newest last.
  const std::vector<ShelfCard>& cards() const { return cards_; }
  // 0.0 (fully visible) .. 1.0 (about to vanish).
  double FadeFraction(const ShelfCard& card, uint64_t now_ms) const;

 private:
  void Evict();

  std::vector<ShelfCard> cards_;
  uint64_t fade_ms_ = 60000;
  uint64_t next_id_ = 1;
};

// The first |max_lines| non-empty lines, each trimmed, joined with '\n' and
// cut to |max_chars| characters (the window ellipsizes the rest).
std::wstring MakeShelfPreview(const std::wstring& text, size_t max_lines = 2,
                              size_t max_chars = 160);

// Decides from the clipboard format markers that password managers and
// Windows itself use whether the copied content must be ignored.
struct ClipboardPrivacyMarks {
  bool has_exclude_from_monitor = false;   // ExcludeClipboardContentFromMonitorProcessing
  bool has_can_include_in_history = false;  // CanIncludeInClipboardHistory
  uint32_t can_include_in_history = 1;
  bool has_can_upload_to_cloud = false;     // CanUploadToCloudClipboard
  uint32_t can_upload_to_cloud = 1;
};
bool ShouldSkipClipboard(const ClipboardPrivacyMarks& marks);

}  // namespace win32
}  // namespace renderer
}  // namespace mozc

#endif  // MOZC_RENDERER_WIN32_COPY_SHELF_MODEL_H_
