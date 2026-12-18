// sakiyomi copy shelf (コピー棚): the parts behind the shelf window that do
// not need Windows: the card list (text, files, images), the pin, the file of
// the pinned cards, the place of the handle on the screen, the reading of the
// old copy_pins.tsv (moved onto the shelf once), the filter of unfinished
// downloads and the list of apps whose copies are not shown. Plain C++ (no
// Windows headers) so that it is tested on Linux.
//
// Cards without the pin live in RAM only. Pinned cards ("この棚に留める",
// round 15) are also saved in the profile folder, so that they come back
// after a restart or an update. A file card keeps only the paths (never a
// copy of the file); a pinned image card's bitmap is saved as a file.

#ifndef MOZC_WIN32_COPY_SHELF_COPY_SHELF_MODEL_H_
#define MOZC_WIN32_COPY_SHELF_COPY_SHELF_MODEL_H_

#include <cstddef>
#include <cstdint>
#include <map>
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
  // The pin "この棚に留める" (round 15; one pin, drawn blue): kept on the
  // shelf (never pushed out by new copies) and saved in the profile folder,
  // so that it is back after a restart or an update. Text, files and
  // images. Not a conversion candidate.
  bool pinned = false;
  // A pinned image: the name of its file in the copy_shelf_pins folder, set
  // by the window once the file is written ("" until then).
  std::string image_file;
  // "定型文" (round 16): a pinned text card used as a template; blanks
  // written as {名前} are filled in when it is used. Always pinned (it counts
  // toward kMaxPinned). Not a conversion candidate.
  bool is_template = false;
  // kImage: the text read in the picture (round 16, Windows OCR), used by the
  // search box. |image_text_done| is set once it was read (also when nothing
  // was found), so that it is not read again; saved with a pinned image.
  std::wstring image_text;
  bool image_text_done = false;
  bool long_text = false;      // more than kLongTextChars characters
  bool from_download = false;  // added by the Downloads folder watch
  uint64_t added_ms = 0;
  // When it was copied (wall clock, seconds since 1970-01-01 UTC); 0 when
  // unknown (nothing is shown then). A copy of the same content again sets a
  // new time (also on a pinned card, which is then saved with it). Editing
  // the text keeps it.
  int64_t copied_at = 0;
};

// A card without the pin may be pushed out by newer copies.
inline bool IsPinned(const ShelfCard& card) { return card.pinned; }

enum class PinResult {
  kDone,
  kNotFound,
  kTooMany,        // kMaxPinned cards are pinned already
  kImagesTooLarge,  // the pinned images would pass kMaxPinnedImageBytes
};

class ShelfModel {
 public:
  // Cards without the pin kept on the shelf; older ones go first.
  static constexpr size_t kMaxUnpinned = 6;
  // Pinned cards (they do not count toward kMaxUnpinned). The shelf shows
  // the pinned ones and up to kMaxUnpinned others.
  static constexpr size_t kMaxPinned = 20;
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
  // All pinned images together (they are also written to disk).
  static constexpr size_t kMaxPinnedImageBytes = 80u * 1024 * 1024;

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
  // keeps its id, place, pin and copied_at. If another text card already
  // holds the new text, that card is removed and its pin goes to this one.
  // Returns false for an unknown id, a card that is not text, an empty text
  // or a text longer than kMaxKeptChars.
  bool EditText(uint64_t id, const std::wstring& text);

  bool Remove(uint64_t id);
  // Puts the pin on or takes it off. A card that loses the pin stays where
  // it is until the next copy pushes the oldest unpinned card out.
  PinResult SetPinned(uint64_t id, bool pinned);
  // "定型文にする" / "定型文をやめる" (text cards only). On: the card is also
  // pinned (kTooMany when kMaxPinned cards are pinned already). Off: it stays
  // a pinned card.
  PinResult SetTemplate(uint64_t id, bool is_template);
  // The text read in a picture (see ShelfCard::image_text). A pinned card's
  // change counts as a change of the pinned cards (it is saved). Returns
  // false for an unknown id or a card that is not a picture.
  bool SetImageText(uint64_t id, const std::wstring& text);
  // Puts back a card saved on disk, pinned, at its place by copied_at among
  // the cards already there (oldest first; an unknown time, 0, counts as the
  // oldest). Returns its id, or 0 when kMaxPinned cards are pinned already or
  // the card is empty. Does not count as a change of the pinned cards.
  uint64_t Restore(ShelfCard card);
  // A pinned image's file name (see ShelfCard::image_file).
  void SetImageFile(uint64_t id, const std::string& name);
  // "カードをすべて閉じる": the cards without the pin.
  void ClearUnpinned();
  // Everything out of RAM (the shelf is switched off). The saved cards stay
  // on disk: this does not count as a change of the pinned cards.
  void Clear() { cards_.clear(); }
  // Whether the pinned cards changed (pinned, unpinned, removed, edited,
  // copied again) since the last call; the window then saves them.
  bool TakePinsChanged();
  size_t PinnedCount() const;
  size_t PinnedImageBytes() const;

  const ShelfCard* Find(uint64_t id) const;
  // Oldest first, newest last.
  const std::vector<ShelfCard>& cards() const { return cards_; }
  // The order the shelf shows the cards in (round 14b): newest on top,
  // older ones below, pinned cards in the same order as the others (by the
  // time they were copied). A copy of something already on the shelf brings
  // that card back to the top.
  std::vector<uint64_t> IdsNewestFirst() const;
  // IdsNewestFirst() of the cards that match the search box (CardMatches);
  // all of them for an empty |query|.
  std::vector<uint64_t> IdsMatching(std::wstring_view query) const;
  size_t size() const { return cards_.size(); }
  bool empty() const { return cards_.empty(); }
  size_t ImageBytes() const;

 private:
  uint64_t MoveToNewest(size_t index, uint64_t now_ms, int64_t copied_at);
  uint64_t Push(ShelfCard card);
  void Evict();

  std::vector<ShelfCard> cards_;
  uint64_t next_id_ = 1;
  bool pins_changed_ = false;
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

// --- Search box (round 16) ----------------------------------------------------

// The form both the query and the card text are compared in: ASCII letters
// in lower case, full-width ASCII (！ to ～) as half-width, the full-width
// space as a space, katakana (ァ to ヶ) as hiragana and half-width katakana as
// full-width hiragana (voiced marks joined: ｶﾞ -> が).
std::wstring FoldForSearch(std::wstring_view text);
// Whether |card| matches |query|: the query is split at spaces and every
// part must be found (folded) in the card's text, its file names / paths or
// the text read in its picture. An empty query (or only spaces) matches all.
bool CardMatches(const ShelfCard& card, std::wstring_view query);

// --- Text read from the screen or a picture (round 16) -----------------------

// The lines Windows OCR gives back, made into one text: lines joined with
// '\n', and the spaces it puts between Japanese characters taken out (a
// space next to a Japanese character on either side goes; spaces between
// two Latin words stay). Empty lines are dropped.
std::wstring JoinOcrLines(const std::vector<std::wstring>& lines);

// --- まとめて貼る (round 16) -----------------------------------------------

// What goes between the texts pasted together.
inline constexpr wchar_t kMultiPasteSeparator[] = L"\n";
// The texts in the order they were chosen, joined with kMultiPasteSeparator.
std::wstring JoinForMultiPaste(const std::vector<std::wstring>& texts);

// --- 定型文 (round 16) ------------------------------------------------------

// A blank is written {名前} or ｛名前｝ (either brace of each pair). A name is
// 1 to 30 characters, not only spaces, without braces, line breaks, tabs or
// any of " ' ` : ; = < > \ (so that program code and JSON stay as they are).
// Braces inside braces ("{a{b}}"), an unclosed "{" and a lone "}" are plain
// text, as written.
struct TemplatePart {
  bool blank = false;
  std::wstring text;  // the plain text, or the blank's name
  std::wstring raw;   // as written ("{宛名}"); same as |text| for plain text
};
std::vector<TemplatePart> ParseTemplate(std::wstring_view text);
// The names of the blanks, each once, in the order they first appear.
std::vector<std::wstring> TemplateBlankNames(std::wstring_view text);
// |text| with each blank replaced by its value (a name used twice gets the
// same value). A blank without a value stays as written.
std::wstring FillTemplate(std::wstring_view text,
                          const std::map<std::wstring, std::wstring>& values);

// --- Pinned cards on disk -----------------------------------------------------
// copy_shelf_pins.txt in the profile folder, UTF-8, one card per line, fields
// separated by tabs; tab, newline, carriage return and backslash inside a
// field are written as \t, \n, \r and \\. Lines starting with '#' are
// comments, unknown lines are skipped:
//   t <TAB> copied_at <TAB> text
//   f <TAB> copied_at <TAB> path <TAB> path ...
//   i <TAB> copied_at <TAB> width <TAB> height <TAB> file name [<TAB> text]
//   s <TAB> copied_at <TAB> text         (a 定型文, round 16)
// The image itself is the packed DIB in copy_shelf_pins/<file name>; the
// optional last field of an "i" line is the text read in it (round 16; when
// present, even empty, the picture is not read again). Versions before round
// 16 skip "s" lines and ignore the extra field.
struct SavedPin {
  CardKind kind = CardKind::kText;
  int64_t copied_at = 0;
  std::string text;                // UTF-8
  std::vector<std::string> paths;  // UTF-8
  int image_width = 0;
  int image_height = 0;
  std::string image_file;
  bool is_template = false;     // kText written as an "s" line
  bool has_image_text = false;  // kImage: |image_text| was read
  std::string image_text;       // UTF-8
};
std::string SerializeSavedPins(const std::vector<SavedPin>& pins);
std::vector<SavedPin> ParseSavedPins(std::string_view contents);
// A name the window wrote itself ("img-....dib"): letters, digits, '-', '_'
// and one ".dib" at the end. Anything else read from the file is ignored, so
// that no other file is ever read or deleted.
bool IsPinImageFileName(std::string_view name);

// --- The old blue pins: copy_pins.tsv -------------------------------------------
// Until round 15 the blue pin ("keep for good") kept texts there (UTF-8, one per
// line, tab / newline / backslash as \t, \n and \\, '#' comments) and the
// converter showed them as コピー候補. On the first start of round 15 the
// shelf turns them into pinned text cards and renames the file to
// copy_pins.tsv.old; nothing reads it for conversion any more.
std::string UnescapePinLine(std::string_view line);
std::vector<std::string> ParsePinsFile(std::string_view contents);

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
