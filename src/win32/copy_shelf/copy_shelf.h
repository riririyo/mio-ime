// sakiyomi copy shelf (コピー棚): a thin handle at a screen edge that opens
// into a small always-on-top shelf of what was just copied (text, files and
// images), and of new downloads when that setting is on. Cards can be dragged
// into any app, clicked to put them on the clipboard again, pinned (red: until
// restart, blue: saved as a コピー候補) or closed.
//
// Runs in its own light process, "mozc_broker.exe --mode=copy_shelf",
// started at logon. Never takes the keyboard focus; hidden while a full-screen
// app is in front. Settings: run_with_you_copy_shelf,
// run_with_you_copy_shelf_seconds, run_with_you_copy_shelf_downloads.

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
