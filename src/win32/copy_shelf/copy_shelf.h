// sakiyomi copy shelf (コピー棚): a thin handle at a screen edge that opens
// into a small always-on-top shelf of what was just copied (text, files and
// images), and of new downloads when that setting is on. Cards can be dragged
// into any app (from anywhere on the card), copied again (a click on the grip
// at their left, or on a file / picture card), edited in place (a click on the
// text of a text card) and, from their right-click menu, pinned (red: until
// restart, blue: saved as a コピー候補) or removed. The shelf can be moved by
// its header and resized by its edges; it grows out of the handle and shrinks
// back into it.
//
// Runs in its own light process, "mozc_broker.exe --mode=copy_shelf",
// started at logon. Takes the keyboard focus only while a card is being
// edited; hidden while a full-screen app is in front. Settings:
// run_with_you_copy_shelf, run_with_you_copy_shelf_seconds,
// run_with_you_copy_shelf_downloads, run_with_you_copy_shelf_stay_closed,
// run_with_you_copy_shelf_click_only, and (round 16)
// run_with_you_copy_shelf_search, _screen_text, _multi_paste,
// _templates. The search box and the fill-in box of a template also take
// the keyboard while they are used.

#ifndef MOZC_WIN32_COPY_SHELF_COPY_SHELF_H_
#define MOZC_WIN32_COPY_SHELF_COPY_SHELF_H_

namespace mozc {
namespace win32 {
namespace copy_shelf {

// Runs the shelf on the calling thread until it is closed (WM_CLOSE to the
// host window, the end of the Windows session). If another shelf already
// runs, asks it to open when |show| is true and returns at once. When the
// setting is off and |show| is false, returns at once too.
int RunCopyShelf(bool show);

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_COPY_SHELF_COPY_SHELF_H_
