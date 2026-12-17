// sakiyomi copy shelf (コピー棚): the parts behind the shelf window that do
// not need Windows: the card list (text, files, images), the two kinds of
// pin, the place of the handle on the screen, the copy_pins.tsv lines of the
// blue pin, the filter of unfinished downloads and the list of apps whose
// copies are not shown. Plain C++ (no Windows headers) so that it is tested
// on Linux.
//
// Cards live in RAM only. A file card keeps only the paths (never a copy of
// the file); an image card keeps the bitmap in memory until it is closed or
// the PC restarts.

#ifndef MOZC_WIN32_COPY_SHELF_COPY_SHELF_MODEL_H_
#define MOZC_WIN32_COPY_SHELF_COPY_SHELF_MODEL_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mozc {
namespace win32 {
namespace copy_shelf {

enum class CardKind {
  kText,
  kFiles,  // one or more file / folder paths (CF_HDROP)
  kImage,  // a bitmap (packed DIB: BITMAPINFOHEADER + colors + bits)
};

struct ShelfCard {
  uint64_t id = 0;
  CardKind kind = CardKind::kText;
  std::wstring text;                // kText
  std::vector<std::wstring> paths;  // kFiles
  std::vector<uint8_t> image;       // kImage
  int image_width = 0;
  int image_height = 0;
  // Red pin "この棚に留める": kept on the shelf (not pushed out by new
  // copies) until it is closed or the PC restarts. RAM only.
  bool red_pin = false;
  // Blue pin "ずっと保存": the text is in copy_pins.tsv (settings, "コピー
  // 候補"). Text cards only. Mirrors the file; the window keeps it in sync.
  bool blue_pin = false;
  bool long_text = false;      // more than kLongTextChars characters
  bool from_download = false;  // added by the Downloads folder watch
  uint64_t added_ms = 0;
  // When it was copied (wall clock, seconds since 1970-01-01 UTC); 0 when
  // unknown (nothing is shown then). A copy of the same content again sets a
  // new time, except on a card with the red pin, which keeps its own.
  int64_t copied_at = 0;
};

// A card without a pin may be pushed out by newer copies.
inline bool IsPinned(const ShelfCard& card) {
  return card.red_pin || card.blue_pin;
}

class ShelfModel {
 public:
  // Cards without a pin kept on the shelf; older ones go first.
  static constexpr size_t kMaxUnpinned = 6;
  // All cards. Pinned cards do not count toward kMaxUnpinned.
  static constexpr size_t kMaxTotal = 10;
  // Text longer than this is shown as a "long text" card (still usable).
  static constexpr size_t kLongTextChars = 20000;
  // Text longer than this is not kept at all (RAM safety).
  static constexpr size_t kMaxKeptChars = 1000000;
  // Paths of one file card.
  static constexpr size_t kMaxPaths = 256;
  // One image larger than this is not kept; all images together stay below
  // kMaxImageBytesTotal (older image cards go first).
  static constexpr size_t kMaxImageBytes = 40u * 1024 * 1024;
  static constexpr size_t kMaxImageBytesTotal = 80u * 1024 * 1024;

  // Each Add returns the card id (0 if nothing was added). The same content
  // already on the shelf moves to the newest place (keeping its pins).
  // |copied_at| is the wall-clock time of the copy (ShelfCard::copied_at).
  uint64_t AddText(const std::wstring& text, uint64_t now_ms,
                   int64_t copied_at = 0);
  uint64_t AddFiles(const std::vector<std::wstring>& paths, uint64_t now_ms,
                    bool from_download = false, int64_t copied_at = 0);
  uint64_t AddImage(std::vector<uint8_t> dib, int width, int height,
                    uint64_t now_ms, int64_t copied_at = 0);

  // The shelf's in-place edit of a text card: replaces its text. The card
  // keeps its id, place, pins and copied_at. If another text card already
  // holds the new text, that card is removed and its pins go to this one.
  // Returns false for an unknown id, a card that is not text, an empty text
  // or a text longer than kMaxKeptChars.
  bool EditText(uint64_t id, const std::wstring& text);

  bool Remove(uint64_t id);
  bool SetRedPin(uint64_t id, bool pinned);
  bool SetBluePin(uint64_t id, bool pinned);
  // Sets blue_pin of every text card from the texts saved in copy_pins.tsv.
  // Returns true if any card changed.
  bool SyncBluePins(const std::vector<std::wstring>& saved_texts);
  void Clear() { cards_.clear(); }

  const ShelfCard* Find(uint64_t id) const;
  // Oldest first, newest last.
  const std::vector<ShelfCard>& cards() const { return cards_; }
  // The order the shelf shows the cards in (round 14b): newest on top,
  // older ones below, pinned cards in the same order as the others. A copy
  // of something already on the shelf brings that card back to the top.
  std::vector<uint64_t> IdsNewestFirst() const;
  size_t size() const { return cards_.size(); }
  bool empty() const { return cards_.empty(); }
  size_t ImageBytes() const;

 private:
  uint64_t MoveToNewest(size_t index, uint64_t now_ms, int64_t copied_at);
  uint64_t Push(ShelfCard card);
  void Evict();

  std::vector<ShelfCard> cards_;
  uint64_t next_id_ = 1;
};

// The first |max_lines| non-empty lines, each trimmed, joined with '\n' and
// cut to |max_chars| characters (the window ellipsizes the rest).
std::wstring MakeShelfPreview(const std::wstring& text, size_t max_lines = 2,
                              size_t max_chars = 160);

// "report.pdf" from "C:\\Users\\a\\report.pdf" (also "/" and a trailing
// separator, as in "D:\\photos\\").
std::wstring BaseName(const std::wstring& path);

// "512 B", "1.2 KB", "3.4 MB", "120 MB", "1.0 GB".
std::wstring FormatSize(uint64_t bytes);

// A local date and time (the window fills it from the wall clock).
struct LocalDateTime {
  int year = 0;
  int month = 0;  // 1-12
  int day = 0;    // 1-31
  int hour = 0;   // 0-23
  int minute = 0;
};
// When a card was copied, for its meta line: "今日 12:55" (same day as
// |now|), "12/17 9:05" (same year), "2025/12/17 12:55" (another year).
// "" when |at| has no date (year 0).
std::wstring FormatCopiedAt(const LocalDateTime& at, const LocalDateTime& now);

// The in-place edit uses a Windows EDIT control, which needs "\r\n" for a
// line break. ToEditText turns every lone "\n" or "\r" into "\r\n";
// FromEditText gives the edited text back with the line breaks |original|
// used ("\n" if it had no "\r\n").
std::wstring ToEditText(const std::wstring& text);
std::wstring FromEditText(const std::wstring& edited,
                          const std::wstring& original);

// Decides from the clipboard format markers that password managers and
// Windows itself use whether the copied content must be ignored.
struct ClipboardPrivacyMarks {
  bool has_exclude_from_monitor = false;  // ExcludeClipboardContentFromMonitorProcessing
  bool has_can_include_in_history = false;  // CanIncludeInClipboardHistory
  uint32_t can_include_in_history = 1;
  bool has_can_upload_to_cloud = false;  // CanUploadToCloudClipboard
  uint32_t can_upload_to_cloud = 1;
};
bool ShouldSkipClipboard(const ClipboardPrivacyMarks& marks);

// The モジレコ "記録しないアプリ" list (config
// run_with_you_typing_history_exclude_apps): executable names separated by
// comma, semicolon, space or newline; case-insensitive, ".exe" optional, a
// path is reduced to its name. Same rules as TypingHistoryLog::IsExcluded.
// |app| is the executable name or path (UTF-8) of the clipboard owner.
bool IsAppExcluded(std::string_view app, std::string_view exclude_apps);

// --- Blue pin: copy_pins.tsv -------------------------------------------------
// The file of the settings item "ずっと保存するコピー" (read by the converter,
// prediction/personal_memory.cc): UTF-8, one text per line, tab / newline /
// backslash written as \t, \n and \\, lines starting with '#' are comments.

// The longest text that can be saved there (the converter skips longer
// lines; counted in Unicode code points).
inline constexpr size_t kMaxBluePinChars = 500;

std::string EscapePinLine(std::string_view text);
std::string UnescapePinLine(std::string_view line);
std::vector<std::string> ParsePinsFile(std::string_view contents);
// Returns the new contents with |text| added at the end (unchanged if it is
// already there). A header comment is written when the file was empty.
std::string AddPinToFile(std::string_view contents, std::string_view text);
// Returns the new contents without |text| (other lines, comments included,
// are kept as they are).
std::string RemovePinFromFile(std::string_view contents, std::string_view text);
// Whether |text| (UTF-8, already trimmed) may get a blue pin: not empty, no
// line break (the settings list has one text per line) and at most
// kMaxBluePinChars code points.
bool CanBluePin(std::string_view text);
// The text as it is saved for the blue pin: white space (also U+3000) at both
// ends removed. Cards and saved lines are compared in this form.
std::wstring TrimPinText(const std::wstring& text);

// --- Downloads ----------------------------------------------------------------

// Names that browsers and download tools use while a download is not
// finished (.crdownload, .part, .partial, .tmp, .download, ...), and system
// files that are never downloads (desktop.ini, ~$ lock files).
bool IsPartialDownloadName(const std::wstring& name);

// A new file in the Downloads folder is added only when it looks finished:
// the size did not change for a while, no other program writes to it and no
// "<name>.part" lies next to it (Firefox keeps an empty placeholder while the
// data goes to the .part file).
struct PendingDownload {
  std::wstring path;
  uint64_t first_ms = 0;
  uint64_t last_size = 0;
  uint64_t stable_since_ms = 0;
  bool seen = false;
};
struct DownloadObservation {
  bool exists = false;
  bool is_directory = false;
  bool hidden_or_system = false;
  uint64_t size = 0;
  bool openable = false;         // could be opened without write sharing
  bool partial_sibling = false;  // "<path>.part" / ".crdownload" exists
};
enum class DownloadDecision { kWait, kReady, kDrop };
inline constexpr uint64_t kDownloadStableMs = 1500;
inline constexpr uint64_t kDownloadEmptyStableMs = 6000;
inline constexpr uint64_t kDownloadGiveUpMs = 30ull * 60 * 1000;
DownloadDecision DecideDownload(PendingDownload* pending,
                                const DownloadObservation& obs,
                                uint64_t now_ms);

// --- Where the shelf is ---------------------------------------------------

enum class Edge { kBottom = 0, kTop = 1, kLeft = 2, kRight = 3 };

struct ShelfRect {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
  int width() const { return right - left; }
  int height() const { return bottom - top; }
  bool Contains(int x, int y) const {
    return x >= left && x < right && y >= top && y < bottom;
  }
  bool operator==(const ShelfRect& o) const {
    return left == o.left && top == o.top && right == o.right &&
           bottom == o.bottom;
  }
};

// The handle lies along |edge| (horizontal for top / bottom, vertical for
// left / right). |x|, |y| is the center of the handle in screen pixels. A
// snapped handle touches the edge of the work area; a free one stays where it
// was dropped (|edge| is then the nearest edge, which sets its direction and
// the side the shelf opens to).
struct ShelfPlace {
  Edge edge = Edge::kBottom;
  int x = 0;
  int y = 0;
  bool snapped = true;
  bool has_position = false;  // false: use the default (bottom right)
  bool open_pinned = false;   // "棚を画面に留める"
  // The shelf itself, once it was dragged by its header or resized by an
  // edge (round 14). Without these it opens next to the handle, as tall as
  // its cards. |panel_x|, |panel_y|: top left in screen pixels;
  // |panel_w|, |panel_h|: size at 96 DPI (scaled to the monitor's DPI).
  bool has_panel_pos = false;
  int panel_x = 0;
  int panel_y = 0;
  bool has_panel_size = false;
  int panel_w = 0;
  int panel_h = 0;
};

bool IsHorizontal(Edge edge);
// Text of the small file in the profile folder (copy_shelf_place.txt), and
// back. Unknown lines are ignored; a broken file gives the default place.
std::string SerializePlace(const ShelfPlace& place);
ShelfPlace ParsePlace(std::string_view text);

// The default: bottom edge, the right end of the handle |margin| pixels from
// the right of the work area (where the shelf used to be, above the
// notification area).
ShelfPlace DefaultPlace(const ShelfRect& work, int handle_length, int margin);
// Where a handle dropped with its center at (x, y) goes: it snaps to the
// nearest edge of |work| when that edge is at most |snap| pixels away.
ShelfPlace PlaceFromDrop(int x, int y, const ShelfRect& work, int snap);
// The handle rectangle, always fully inside |work| (a place saved on a
// monitor that is gone, or before a resolution change, comes back into view).
ShelfRect HandleRect(const ShelfPlace& place, const ShelfRect& work,
                     int handle_length, int handle_thickness);
// The shelf next to the handle, on the side away from |edge|, centered on the
// handle along it and kept inside |work|.
ShelfRect PanelRect(const ShelfRect& handle, Edge edge, const ShelfRect& work,
                    int width, int height, int gap);
// |r| moved (and, only if it is larger than |work|, made smaller) so that it
// lies fully inside |work|. Used for a shelf at a saved free place.
ShelfRect ClampRectToWork(const ShelfRect& r, const ShelfRect& work);
// The height there is for the shelf next to the handle (the cards are always
// stacked from top to bottom): above a bottom handle, below a top one, the
// whole work area beside a left / right one.
int PanelSpace(const ShelfRect& handle, Edge edge, const ShelfRect& work,
               int gap);

// --- Bitmaps -----------------------------------------------------------------

// Reads the BITMAPINFOHEADER at the start of a packed DIB. |bits_offset| is
// where the pixels start (after the header, the bit-field masks and the color
// table). Returns false if the data is too short or unusual.
struct DibInfo {
  int width = 0;
  int height = 0;  // positive (the sign in the header only gives the order)
  int bit_count = 0;
  size_t bits_offset = 0;
};
bool ParseDibHeader(const std::vector<uint8_t>& dib, DibInfo* info);

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_COPY_SHELF_COPY_SHELF_MODEL_H_
