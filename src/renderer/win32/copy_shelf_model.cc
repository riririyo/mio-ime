#include "renderer/win32/copy_shelf_model.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace mozc {
namespace renderer {
namespace win32 {

uint64_t ShelfModel::Add(const std::wstring& text, uint64_t now_ms) {
  if (text.empty() || text.size() > kMaxKeptChars) return 0;
  const uint64_t expire = fade_ms_ == 0 ? 0 : now_ms + fade_ms_;
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (cards_[i].text == text) {
      ShelfCard card = std::move(cards_[i]);
      cards_.erase(cards_.begin() + i);
      card.expire_ms = card.pinned ? 0 : expire;
      cards_.push_back(std::move(card));
      return cards_.back().id;
    }
  }
  ShelfCard card;
  card.id = next_id_++;
  card.text = text;
  card.long_text = text.size() > kLongTextChars;
  card.expire_ms = expire;
  cards_.push_back(std::move(card));
  const uint64_t id = cards_.back().id;
  Evict();
  return id;
}

void ShelfModel::Evict() {
  const auto unpinned = [this]() {
    return static_cast<size_t>(std::count_if(
        cards_.begin(), cards_.end(),
        [](const ShelfCard& c) { return !c.pinned; }));
  };
  // The newest card (last) is never removed here.
  const auto erase_oldest = [this](bool pinned) {
    for (size_t i = 0; i + 1 < cards_.size(); ++i) {
      if (cards_[i].pinned == pinned) {
        cards_.erase(cards_.begin() + i);
        return true;
      }
    }
    return false;
  };
  while (unpinned() > kMaxUnpinned) erase_oldest(false);
  while (cards_.size() > kMaxTotal) {
    if (!erase_oldest(false) && !erase_oldest(true)) break;
  }
}

bool ShelfModel::Remove(uint64_t id) {
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (cards_[i].id == id) {
      cards_.erase(cards_.begin() + i);
      return true;
    }
  }
  return false;
}

bool ShelfModel::SetPinned(uint64_t id, bool pinned, uint64_t now_ms) {
  for (ShelfCard& card : cards_) {
    if (card.id != id) continue;
    card.pinned = pinned;
    card.expire_ms = (pinned || fade_ms_ == 0) ? 0 : now_ms + fade_ms_;
    return true;
  }
  return false;
}

void ShelfModel::Touch(uint64_t id, uint64_t now_ms) {
  for (ShelfCard& card : cards_) {
    if (card.id == id && !card.pinned && fade_ms_ != 0) {
      card.expire_ms = now_ms + fade_ms_;
    }
  }
}

bool ShelfModel::Expire(uint64_t now_ms) {
  const size_t before = cards_.size();
  cards_.erase(std::remove_if(cards_.begin(), cards_.end(),
                              [now_ms](const ShelfCard& c) {
                                return !c.pinned && c.expire_ms != 0 &&
                                       now_ms >= c.expire_ms;
                              }),
               cards_.end());
  return cards_.size() != before;
}

const ShelfCard* ShelfModel::Find(uint64_t id) const {
  for (const ShelfCard& card : cards_) {
    if (card.id == id) return &card;
  }
  return nullptr;
}

double ShelfModel::FadeFraction(const ShelfCard& card, uint64_t now_ms) const {
  if (card.pinned || card.expire_ms == 0 || now_ms >= card.expire_ms) {
    return card.pinned || card.expire_ms == 0 ? 0.0 : 1.0;
  }
  const uint64_t left = card.expire_ms - now_ms;
  if (left >= kFadeOutMs) return 0.0;
  return 1.0 - static_cast<double>(left) / static_cast<double>(kFadeOutMs);
}

std::wstring MakeShelfPreview(const std::wstring& text, size_t max_lines,
                              size_t max_chars) {
  std::wstring out;
  size_t lines = 0;
  size_t pos = 0;
  while (pos <= text.size() && lines < max_lines) {
    size_t end = text.find_first_of(L"\r\n", pos);
    if (end == std::wstring::npos) end = text.size();
    std::wstring line = text.substr(pos, end - pos);
    const wchar_t* ws = L" \t　";
    const size_t first = line.find_first_not_of(ws);
    if (first != std::wstring::npos) {
      const size_t last = line.find_last_not_of(ws);
      line = line.substr(first, last - first + 1);
      if (!out.empty()) out += L'\n';
      out += line;
      ++lines;
    }
    pos = end + 1;
    if (end >= text.size()) break;
  }
  if (out.size() > max_chars) out.resize(max_chars);
  return out;
}

bool ShouldSkipClipboard(const ClipboardPrivacyMarks& marks) {
  if (marks.has_exclude_from_monitor) return true;
  if (marks.has_can_include_in_history && marks.can_include_in_history == 0) {
    return true;
  }
  if (marks.has_can_upload_to_cloud && marks.can_upload_to_cloud == 0) {
    return true;
  }
  return false;
}

}  // namespace win32
}  // namespace renderer
}  // namespace mozc
