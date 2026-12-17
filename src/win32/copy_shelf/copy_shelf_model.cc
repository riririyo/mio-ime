#include "win32/copy_shelf/copy_shelf_model.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

wchar_t LowerAscii(wchar_t c) {
  return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c - L'A' + L'a') : c;
}

std::wstring LowerAsciiW(const std::wstring& s) {
  std::wstring out = s;
  for (wchar_t& c : out) c = LowerAscii(c);
  return out;
}

bool SamePaths(const std::vector<std::wstring>& a,
               const std::vector<std::wstring>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (LowerAsciiW(a[i]) != LowerAsciiW(b[i])) return false;
  }
  return true;
}

bool EndsWith(const std::wstring& s, const wchar_t* suffix) {
  const size_t n = std::wcslen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

}  // namespace

// --- ShelfModel -------------------------------------------------------------

uint64_t ShelfModel::MoveToNewest(size_t index, uint64_t now_ms,
                                  int64_t copied_at) {
  ShelfCard card = std::move(cards_[index]);
  cards_.erase(cards_.begin() + static_cast<std::ptrdiff_t>(index));
  card.added_ms = now_ms;
  // A card with the red pin keeps the time it first came (it is "kept" on
  // the shelf); any other card shows the time of the latest copy.
  if (copied_at != 0 && (!card.red_pin || card.copied_at == 0)) {
    card.copied_at = copied_at;
  }
  cards_.push_back(std::move(card));
  return cards_.back().id;
}

uint64_t ShelfModel::Push(ShelfCard card) {
  card.id = next_id_++;
  cards_.push_back(std::move(card));
  const uint64_t id = cards_.back().id;
  Evict();
  return id;
}

uint64_t ShelfModel::AddText(const std::wstring& text, uint64_t now_ms,
                             int64_t copied_at) {
  if (text.empty() || text.size() > kMaxKeptChars) return 0;
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (cards_[i].kind == CardKind::kText && cards_[i].text == text) {
      return MoveToNewest(i, now_ms, copied_at);
    }
  }
  ShelfCard card;
  card.kind = CardKind::kText;
  card.text = text;
  card.long_text = text.size() > kLongTextChars;
  card.added_ms = now_ms;
  card.copied_at = copied_at;
  return Push(std::move(card));
}

uint64_t ShelfModel::AddFiles(const std::vector<std::wstring>& paths,
                              uint64_t now_ms, bool from_download,
                              int64_t copied_at) {
  std::vector<std::wstring> kept;
  for (const std::wstring& p : paths) {
    if (p.empty()) continue;
    kept.push_back(p);
    if (kept.size() >= kMaxPaths) break;
  }
  if (kept.empty()) return 0;
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (cards_[i].kind == CardKind::kFiles && SamePaths(cards_[i].paths, kept)) {
      return MoveToNewest(i, now_ms, copied_at);
    }
  }
  ShelfCard card;
  card.kind = CardKind::kFiles;
  card.paths = std::move(kept);
  card.from_download = from_download;
  card.added_ms = now_ms;
  card.copied_at = copied_at;
  return Push(std::move(card));
}

uint64_t ShelfModel::AddImage(std::vector<uint8_t> dib, int width, int height,
                              uint64_t now_ms, int64_t copied_at) {
  if (dib.empty() || dib.size() > kMaxImageBytes || width <= 0 ||
      height <= 0) {
    return 0;
  }
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (cards_[i].kind == CardKind::kImage && cards_[i].image == dib) {
      return MoveToNewest(i, now_ms, copied_at);
    }
  }
  ShelfCard card;
  card.kind = CardKind::kImage;
  card.image = std::move(dib);
  card.image_width = width;
  card.image_height = height;
  card.added_ms = now_ms;
  card.copied_at = copied_at;
  return Push(std::move(card));
}

std::vector<uint64_t> ShelfModel::IdsNewestFirst() const {
  std::vector<uint64_t> ids;
  ids.reserve(cards_.size());
  for (auto it = cards_.rbegin(); it != cards_.rend(); ++it) {
    ids.push_back(it->id);
  }
  return ids;
}

size_t ShelfModel::ImageBytes() const {
  size_t total = 0;
  for (const ShelfCard& c : cards_) total += c.image.size();
  return total;
}

void ShelfModel::Evict() {
  // The newest card (last) is never removed here.
  const auto erase_oldest = [this](auto&& match) {
    for (size_t i = 0; i + 1 < cards_.size(); ++i) {
      if (match(cards_[i])) {
        cards_.erase(cards_.begin() + static_cast<std::ptrdiff_t>(i));
        return true;
      }
    }
    return false;
  };
  const auto unpinned = [](const ShelfCard& c) { return !IsPinned(c); };
  const auto any = [](const ShelfCard&) { return true; };
  while (static_cast<size_t>(std::count_if(cards_.begin(), cards_.end(),
                                           unpinned)) > kMaxUnpinned) {
    if (!erase_oldest(unpinned)) break;
  }
  while (cards_.size() > kMaxTotal) {
    if (!erase_oldest(unpinned) && !erase_oldest(any)) break;
  }
  while (ImageBytes() > kMaxImageBytesTotal) {
    const bool removed =
        erase_oldest([](const ShelfCard& c) {
          return c.kind == CardKind::kImage && !IsPinned(c);
        }) ||
        erase_oldest(
            [](const ShelfCard& c) { return c.kind == CardKind::kImage; });
    if (!removed) break;
  }
}

bool ShelfModel::EditText(uint64_t id, const std::wstring& text) {
  if (text.empty() || text.size() > kMaxKeptChars) return false;
  size_t index = cards_.size();
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (cards_[i].id == id) index = i;
  }
  if (index == cards_.size() || cards_[index].kind != CardKind::kText) {
    return false;
  }
  bool red = cards_[index].red_pin;
  bool blue = cards_[index].blue_pin;
  // The same text on another card: one card is enough (as AddText does).
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (i == index || cards_[i].kind != CardKind::kText ||
        cards_[i].text != text) {
      continue;
    }
    red = red || cards_[i].red_pin;
    blue = blue || cards_[i].blue_pin;
    cards_.erase(cards_.begin() + static_cast<std::ptrdiff_t>(i));
    if (i < index) --index;
    break;
  }
  ShelfCard& card = cards_[index];
  card.text = text;
  card.long_text = text.size() > kLongTextChars;
  card.red_pin = red;
  card.blue_pin = blue;
  return true;
}

bool ShelfModel::Remove(uint64_t id) {
  for (size_t i = 0; i < cards_.size(); ++i) {
    if (cards_[i].id == id) {
      cards_.erase(cards_.begin() + static_cast<std::ptrdiff_t>(i));
      return true;
    }
  }
  return false;
}

bool ShelfModel::SetRedPin(uint64_t id, bool pinned) {
  for (ShelfCard& card : cards_) {
    if (card.id != id) continue;
    card.red_pin = pinned;
    if (!pinned) Evict();
    return true;
  }
  return false;
}

bool ShelfModel::SetBluePin(uint64_t id, bool pinned) {
  for (ShelfCard& card : cards_) {
    if (card.id != id) continue;
    if (card.kind != CardKind::kText) return false;
    card.blue_pin = pinned;
    if (!pinned) Evict();
    return true;
  }
  return false;
}

bool ShelfModel::SyncBluePins(const std::vector<std::wstring>& saved_texts) {
  bool changed = false;
  for (ShelfCard& card : cards_) {
    if (card.kind != CardKind::kText) continue;
    const std::wstring key = TrimPinText(card.text);
    const bool saved =
        !key.empty() && std::find(saved_texts.begin(), saved_texts.end(),
                                  key) != saved_texts.end();
    if (saved != card.blue_pin) {
      card.blue_pin = saved;
      changed = true;
    }
  }
  if (changed) Evict();
  return changed;
}

const ShelfCard* ShelfModel::Find(uint64_t id) const {
  for (const ShelfCard& card : cards_) {
    if (card.id == id) return &card;
  }
  return nullptr;
}

// --- Text helpers -------------------------------------------------------------

std::wstring MakeShelfPreview(const std::wstring& text, size_t max_lines,
                              size_t max_chars) {
  std::wstring out;
  size_t lines = 0;
  size_t pos = 0;
  while (pos <= text.size() && lines < max_lines) {
    size_t end = text.find_first_of(L"\r\n", pos);
    if (end == std::wstring::npos) end = text.size();
    std::wstring line = text.substr(pos, end - pos);
    const wchar_t* ws = L" \t\u3000";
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

std::wstring BaseName(const std::wstring& path) {
  size_t end = path.size();
  while (end > 0 && (path[end - 1] == L'\\' || path[end - 1] == L'/')) --end;
  const std::wstring trimmed = path.substr(0, end);
  const size_t slash = trimmed.find_last_of(L"\\/");
  std::wstring name =
      slash == std::wstring::npos ? trimmed : trimmed.substr(slash + 1);
  return name.empty() ? path : name;
}

std::wstring FormatSize(uint64_t bytes) {
  if (bytes < 1024) return std::to_wstring(bytes) + L" B";
  static const wchar_t* const kUnits[] = {L" KB", L" MB", L" GB", L" TB"};
  uint64_t unit = 1024;
  for (size_t k = 0; k < 4; ++k) {
    const bool last = k == 3;
    if (last || bytes < unit * 1024) {
      const uint64_t tenths = (bytes * 10 + unit / 2) / unit;
      if (tenths < 1000) {
        return std::to_wstring(tenths / 10) + L"." +
               std::to_wstring(tenths % 10) + kUnits[k];
      }
      return std::to_wstring((bytes + unit / 2) / unit) + kUnits[k];
    }
    unit *= 1024;
  }
  return std::to_wstring(bytes) + L" B";
}

namespace {
std::wstring TwoDigits(int v) {
  std::wstring s = std::to_wstring(v);
  return v < 10 ? L"0" + s : s;
}
}  // namespace

std::wstring FormatCopiedAt(const LocalDateTime& at,
                            const LocalDateTime& now) {
  if (at.year <= 0 || at.month <= 0 || at.day <= 0) return std::wstring();
  const std::wstring clock =
      std::to_wstring(at.hour) + L":" + TwoDigits(at.minute);
  if (at.year == now.year && at.month == now.month && at.day == now.day) {
    return L"今日 " + clock;
  }
  std::wstring date =
      std::to_wstring(at.month) + L"/" + std::to_wstring(at.day);
  if (at.year != now.year) date = std::to_wstring(at.year) + L"/" + date;
  return date + L" " + clock;
}

std::wstring ToEditText(const std::wstring& text) {
  std::wstring out;
  out.reserve(text.size() + 8);
  for (size_t i = 0; i < text.size(); ++i) {
    const wchar_t c = text[i];
    if (c == L'\r') {
      out += L"\r\n";
      if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
    } else if (c == L'\n') {
      out += L"\r\n";
    } else {
      out += c;
    }
  }
  return out;
}

std::wstring FromEditText(const std::wstring& edited,
                          const std::wstring& original) {
  if (original.find(L"\r\n") != std::wstring::npos) return edited;
  std::wstring out;
  out.reserve(edited.size());
  for (size_t i = 0; i < edited.size(); ++i) {
    if (edited[i] == L'\r' && i + 1 < edited.size() &&
        edited[i + 1] == L'\n') {
      continue;  // the "\n" that follows is kept
    }
    out += edited[i];
  }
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

namespace {

// "C:\\Apps\\KeePass.EXE" -> "keepass.exe" (as session/typing_history.cc).
std::string NormalizeAppName(std::string_view s) {
  const size_t slash = s.find_last_of("\\/");
  if (slash != std::string_view::npos) s.remove_prefix(slash + 1);
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  std::string name(s);
  for (char& c : name) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  if (!name.empty() && name.find('.') == std::string::npos) name += ".exe";
  return name;
}

}  // namespace

bool IsAppExcluded(std::string_view app, std::string_view exclude_apps) {
  if (app.empty() || exclude_apps.empty()) return false;
  const std::string name = NormalizeAppName(app);
  if (name.empty()) return false;
  size_t pos = 0;
  while (pos <= exclude_apps.size()) {
    size_t end = exclude_apps.find_first_of(",;\n\r \t", pos);
    if (end == std::string_view::npos) end = exclude_apps.size();
    const std::string_view item = exclude_apps.substr(pos, end - pos);
    if (!item.empty() && NormalizeAppName(item) == name) return true;
    pos = end + 1;
  }
  return false;
}

// --- Blue pin -------------------------------------------------------------------

namespace {
constexpr char kPinsHeader[] =
    "# sakiyomi: pinned copy-history items (one per line).\n";

// Calls |fn| with every line (without "\n" / "\r\n").
template <typename Fn>
void ForEachRawLine(std::string_view text, Fn&& fn) {
  size_t pos = 0;
  while (pos < text.size()) {
    size_t eol = text.find('\n', pos);
    if (eol == std::string_view::npos) eol = text.size();
    std::string_view line = text.substr(pos, eol - pos);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    fn(line);
    pos = eol + 1;
  }
}

bool IsPinLine(std::string_view line) {
  return !line.empty() && line[0] != '#';
}
}  // namespace

std::string EscapePinLine(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text) {
    switch (c) {
      case '\t':
        out += "\\t";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        break;
      case '\\':
        out += "\\\\";
        break;
      default:
        out += c;
    }
  }
  return out;
}

std::string UnescapePinLine(std::string_view line) {
  std::string out;
  out.reserve(line.size());
  for (size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '\\' && i + 1 < line.size()) {
      const char n = line[i + 1];
      if (n == 't' || n == 'n' || n == '\\') {
        out += n == 't' ? '\t' : (n == 'n' ? '\n' : '\\');
        ++i;
        continue;
      }
    }
    out += line[i];
  }
  return out;
}

std::vector<std::string> ParsePinsFile(std::string_view contents) {
  std::vector<std::string> out;
  ForEachRawLine(contents, [&](std::string_view line) {
    if (!IsPinLine(line)) return;
    std::string text = UnescapePinLine(line);
    if (!text.empty()) out.push_back(std::move(text));
  });
  return out;
}

std::string AddPinToFile(std::string_view contents, std::string_view text) {
  if (text.empty()) return std::string(contents);
  for (const std::string& t : ParsePinsFile(contents)) {
    if (t == text) return std::string(contents);
  }
  std::string out(contents);
  if (out.find_first_not_of(" \t\r\n") == std::string::npos) {
    out = kPinsHeader;
  } else if (out.back() != '\n') {
    out += '\n';
  }
  out += EscapePinLine(text);
  out += '\n';
  return out;
}

std::string RemovePinFromFile(std::string_view contents,
                              std::string_view text) {
  std::string out;
  ForEachRawLine(contents, [&](std::string_view line) {
    if (IsPinLine(line) && UnescapePinLine(line) == text) return;
    out.append(line.data(), line.size());
    out += '\n';
  });
  return out;
}

bool CanBluePin(std::string_view text) {
  if (text.empty()) return false;
  if (text.find_first_of("\r\n") != std::string_view::npos) return false;
  if (text.find_first_not_of(" \t") == std::string_view::npos) return false;
  size_t code_points = 0;
  for (char c : text) {
    if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++code_points;
  }
  return code_points <= kMaxBluePinChars;
}

std::wstring TrimPinText(const std::wstring& text) {
  const wchar_t* ws = L" \t\r\n\u3000";
  const size_t first = text.find_first_not_of(ws);
  if (first == std::wstring::npos) return std::wstring();
  const size_t last = text.find_last_not_of(ws);
  return text.substr(first, last - first + 1);
}

// --- Downloads ----------------------------------------------------------------

bool IsPartialDownloadName(const std::wstring& name) {
  const std::wstring lower = LowerAsciiW(BaseName(name));
  if (lower.empty()) return true;
  static const wchar_t* const kSuffixes[] = {
      L".crdownload", L".part",     L".partial", L".tmp",     L".temp",
      L".download",   L".opdownload", L".!ut",   L".!qb",     L".filepart",
      L".aria2",      L".dtapart"};
  for (const wchar_t* suffix : kSuffixes) {
    if (EndsWith(lower, suffix)) return true;
  }
  if (lower == L"desktop.ini" || lower == L"thumbs.db") return true;
  if (lower.rfind(L"~$", 0) == 0) return true;  // Office lock files
  if (lower[0] == L'.') return true;            // hidden helper files
  return false;
}

DownloadDecision DecideDownload(PendingDownload* pending,
                                const DownloadObservation& obs,
                                uint64_t now_ms) {
  if (!pending->seen) {
    pending->seen = true;
    if (pending->first_ms == 0) pending->first_ms = now_ms;
    pending->last_size = obs.size;
    pending->stable_since_ms = now_ms;
  }
  if (!obs.exists || obs.is_directory || obs.hidden_or_system) {
    return DownloadDecision::kDrop;
  }
  if (now_ms - pending->first_ms >= kDownloadGiveUpMs) {
    return DownloadDecision::kDrop;
  }
  if (obs.size != pending->last_size) {
    pending->last_size = obs.size;
    pending->stable_since_ms = now_ms;
    return DownloadDecision::kWait;
  }
  if (obs.partial_sibling || !obs.openable) {
    pending->stable_since_ms = now_ms;
    return DownloadDecision::kWait;
  }
  const uint64_t need =
      obs.size == 0 ? kDownloadEmptyStableMs : kDownloadStableMs;
  return now_ms - pending->stable_since_ms >= need ? DownloadDecision::kReady
                                                   : DownloadDecision::kWait;
}

// --- Place ----------------------------------------------------------------------

bool IsHorizontal(Edge edge) {
  return edge == Edge::kBottom || edge == Edge::kTop;
}

namespace {

const char* EdgeName(Edge edge) {
  switch (edge) {
    case Edge::kTop:
      return "top";
    case Edge::kLeft:
      return "left";
    case Edge::kRight:
      return "right";
    case Edge::kBottom:
    default:
      return "bottom";
  }
}

bool ParseInt(std::string_view s, int* out) {
  if (s.empty()) return false;
  const char* begin = s.data();
  const char* end = s.data() + s.size();
  int value = 0;
  const auto result = std::from_chars(begin, end, value);
  if (result.ec != std::errc() || result.ptr != end) return false;
  *out = value;
  return true;
}

}  // namespace

std::string SerializePlace(const ShelfPlace& place) {
  std::string out = "# sakiyomi copy shelf: where the handle is.\n";
  if (place.has_position) {
    out += "edge=";
    out += EdgeName(place.edge);
    out += "\nx=" + std::to_string(place.x);
    out += "\ny=" + std::to_string(place.y);
    out += "\nsnapped=";
    out += place.snapped ? "1" : "0";
    out += "\n";
  }
  out += "open_pinned=";
  out += place.open_pinned ? "1" : "0";
  out += "\n";
  if (place.has_panel_pos) {
    out += "panel_x=" + std::to_string(place.panel_x) + "\n";
    out += "panel_y=" + std::to_string(place.panel_y) + "\n";
  }
  if (place.has_panel_size) {
    out += "panel_w=" + std::to_string(place.panel_w) + "\n";
    out += "panel_h=" + std::to_string(place.panel_h) + "\n";
  }
  return out;
}

ShelfPlace ParsePlace(std::string_view text) {
  ShelfPlace place;
  bool has_edge = false, has_x = false, has_y = false;
  bool has_px = false, has_py = false, has_pw = false, has_ph = false;
  ForEachRawLine(text, [&](std::string_view line) {
    if (line.empty() || line[0] == '#') return;
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) return;
    const std::string_view key = line.substr(0, eq);
    const std::string_view value = line.substr(eq + 1);
    if (key == "edge") {
      if (value == "bottom") {
        place.edge = Edge::kBottom;
      } else if (value == "top") {
        place.edge = Edge::kTop;
      } else if (value == "left") {
        place.edge = Edge::kLeft;
      } else if (value == "right") {
        place.edge = Edge::kRight;
      } else {
        return;
      }
      has_edge = true;
    } else if (key == "x") {
      has_x = ParseInt(value, &place.x);
    } else if (key == "y") {
      has_y = ParseInt(value, &place.y);
    } else if (key == "snapped") {
      place.snapped = value != "0";
    } else if (key == "open_pinned") {
      place.open_pinned = value == "1";
    } else if (key == "panel_x") {
      has_px = ParseInt(value, &place.panel_x);
    } else if (key == "panel_y") {
      has_py = ParseInt(value, &place.panel_y);
    } else if (key == "panel_w") {
      has_pw = ParseInt(value, &place.panel_w) && place.panel_w > 0 &&
               place.panel_w <= 20000;
    } else if (key == "panel_h") {
      has_ph = ParseInt(value, &place.panel_h) && place.panel_h > 0 &&
               place.panel_h <= 20000;
    }
  });
  place.has_panel_pos = has_px && has_py;
  if (!place.has_panel_pos) place.panel_x = place.panel_y = 0;
  place.has_panel_size = has_pw && has_ph;
  if (!place.has_panel_size) place.panel_w = place.panel_h = 0;
  place.has_position = has_edge && has_x && has_y;
  if (!place.has_position) {
    place.edge = Edge::kBottom;
    place.x = place.y = 0;
    place.snapped = true;
  }
  return place;
}

ShelfPlace DefaultPlace(const ShelfRect& work, int handle_length, int margin) {
  ShelfPlace place;
  place.edge = Edge::kBottom;
  place.snapped = true;
  place.has_position = true;
  place.x = work.right - margin - handle_length / 2;
  place.y = work.bottom;
  return place;
}

ShelfPlace PlaceFromDrop(int x, int y, const ShelfRect& work, int snap) {
  const auto clamp0 = [](int v) { return v < 0 ? 0 : v; };
  struct Candidate {
    Edge edge;
    int distance;
  };
  // Order decides ties: bottom, right, top, left.
  const Candidate candidates[] = {
      {Edge::kBottom, clamp0(work.bottom - y)},
      {Edge::kRight, clamp0(work.right - x)},
      {Edge::kTop, clamp0(y - work.top)},
      {Edge::kLeft, clamp0(x - work.left)},
  };
  Candidate best = candidates[0];
  for (const Candidate& c : candidates) {
    if (c.distance < best.distance) best = c;
  }
  ShelfPlace place;
  place.edge = best.edge;
  place.snapped = best.distance <= snap;
  place.has_position = true;
  place.x = x;
  place.y = y;
  return place;
}

ShelfRect HandleRect(const ShelfPlace& place, const ShelfRect& work,
                     int handle_length, int handle_thickness) {
  const bool horizontal = IsHorizontal(place.edge);
  const int w = horizontal ? handle_length : handle_thickness;
  const int h = horizontal ? handle_thickness : handle_length;
  int left = place.x - w / 2;
  int top = place.y - h / 2;
  if (place.snapped) {
    switch (place.edge) {
      case Edge::kBottom:
        top = work.bottom - h;
        break;
      case Edge::kTop:
        top = work.top;
        break;
      case Edge::kLeft:
        left = work.left;
        break;
      case Edge::kRight:
        left = work.right - w;
        break;
    }
  }
  left = std::max(work.left, std::min(left, work.right - w));
  top = std::max(work.top, std::min(top, work.bottom - h));
  ShelfRect r;
  r.left = left;
  r.top = top;
  r.right = left + w;
  r.bottom = top + h;
  return r;
}

ShelfRect PanelRect(const ShelfRect& handle, Edge edge, const ShelfRect& work,
                    int width, int height, int gap) {
  const int cx = (handle.left + handle.right) / 2;
  const int cy = (handle.top + handle.bottom) / 2;
  int left = cx - width / 2;
  int top = cy - height / 2;
  switch (edge) {
    case Edge::kBottom:
      top = handle.top - gap - height;
      break;
    case Edge::kTop:
      top = handle.bottom + gap;
      break;
    case Edge::kLeft:
      left = handle.right + gap;
      break;
    case Edge::kRight:
      left = handle.left - gap - width;
      break;
  }
  left = std::max(work.left, std::min(left, work.right - width));
  top = std::max(work.top, std::min(top, work.bottom - height));
  ShelfRect r;
  r.left = left;
  r.top = top;
  r.right = left + width;
  r.bottom = top + height;
  return r;
}

ShelfRect ClampRectToWork(const ShelfRect& r, const ShelfRect& work) {
  const int w = std::max(0, std::min(r.width(), work.width()));
  const int h = std::max(0, std::min(r.height(), work.height()));
  const int left = std::max(work.left, std::min(r.left, work.right - w));
  const int top = std::max(work.top, std::min(r.top, work.bottom - h));
  ShelfRect out;
  out.left = left;
  out.top = top;
  out.right = left + w;
  out.bottom = top + h;
  return out;
}

int PanelSpace(const ShelfRect& handle, Edge edge, const ShelfRect& work,
               int gap) {
  int space = work.height();
  if (edge == Edge::kBottom) {
    space = handle.top - gap - work.top;
  } else if (edge == Edge::kTop) {
    space = work.bottom - handle.bottom - gap;
  }
  return std::max(0, space);
}

// --- Bitmaps -----------------------------------------------------------------

namespace {
uint32_t ReadU32(const std::vector<uint8_t>& d, size_t at) {
  return static_cast<uint32_t>(d[at]) | (static_cast<uint32_t>(d[at + 1]) << 8) |
         (static_cast<uint32_t>(d[at + 2]) << 16) |
         (static_cast<uint32_t>(d[at + 3]) << 24);
}
uint16_t ReadU16(const std::vector<uint8_t>& d, size_t at) {
  return static_cast<uint16_t>(d[at] | (d[at + 1] << 8));
}
}  // namespace

bool ParseDibHeader(const std::vector<uint8_t>& dib, DibInfo* info) {
  if (dib.size() < 40) return false;
  const uint32_t header = ReadU32(dib, 0);
  if (header < 40 || header > dib.size()) return false;
  const int32_t width = static_cast<int32_t>(ReadU32(dib, 4));
  const int32_t raw_height = static_cast<int32_t>(ReadU32(dib, 8));
  const uint16_t bit_count = ReadU16(dib, 14);
  const uint32_t compression = ReadU32(dib, 16);
  const uint32_t colors_used = ReadU32(dib, 32);
  if (width <= 0 || width > 100000 || raw_height == 0 ||
      raw_height < -100000 || raw_height > 100000) {
    return false;
  }
  if (bit_count != 1 && bit_count != 4 && bit_count != 8 && bit_count != 16 &&
      bit_count != 24 && bit_count != 32) {
    return false;
  }
  // BI_RGB = 0, BI_BITFIELDS = 3, BI_ALPHABITFIELDS = 6.
  size_t masks = 0;
  if (compression == 3) {
    masks = header == 40 ? 12 : 0;
  } else if (compression == 6) {
    masks = header == 40 ? 16 : 0;
  } else if (compression != 0) {
    return false;
  }
  uint64_t colors = colors_used;
  if (bit_count <= 8 && colors == 0) colors = 1u << bit_count;
  if (colors > 256) return false;
  const uint64_t offset = header + masks + colors * 4;
  const int height = raw_height < 0 ? -raw_height : raw_height;
  const uint64_t stride =
      ((static_cast<uint64_t>(width) * bit_count + 31) / 32) * 4;
  if (offset + stride * static_cast<uint64_t>(height) > dib.size()) {
    return false;
  }
  info->width = width;
  info->height = height;
  info->bit_count = bit_count;
  info->bits_offset = static_cast<size_t>(offset);
  return true;
}

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc
