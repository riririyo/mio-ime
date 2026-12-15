// sakiyomi copy shelf (コピー棚): a small always-on-top window above the
// notification area that shows what the user just copied (text only).
// It lives in the renderer process (started at logon), uses a clipboard
// format listener (no polling, no per-keystroke cost) and keeps everything in
// RAM. Settings: run_with_you_copy_shelf / run_with_you_copy_shelf_seconds.

#ifndef MOZC_RENDERER_WIN32_COPY_SHELF_H_
#define MOZC_RENDERER_WIN32_COPY_SHELF_H_

namespace mozc {
namespace renderer {
namespace win32 {

// Must be called on the UI thread that runs the message loop, after COM has
// been initialized. Does nothing if another renderer of this session already
// runs the shelf. Returns true if the shelf was started here.
bool StartCopyShelf();

// Removes the tray icon and destroys the windows.
void StopCopyShelf();

}  // namespace win32
}  // namespace renderer
}  // namespace mozc

#endif  // MOZC_RENDERER_WIN32_COPY_SHELF_H_
