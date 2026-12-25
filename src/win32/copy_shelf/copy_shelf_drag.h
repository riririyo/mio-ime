// sakiyomi copy shelf: a picture dragged out of the shelf. Most programs
// (browsers, Explorer, chat apps) take a dropped picture only as a file, so it
// is written as a PNG into a folder of the profile for the time of the drag
// and deleted soon after. Windows only; uses only Windows' own imaging (WIC).

#ifndef MOZC_WIN32_COPY_SHELF_COPY_SHELF_DRAG_H_
#define MOZC_WIN32_COPY_SHELF_COPY_SHELF_DRAG_H_

#include <cstdint>
#include <string>
#include <vector>

namespace mozc {
namespace win32 {
namespace copy_shelf {

// Writes the bytes of a BMP file as a PNG file at |path|. COM must be
// initialized on this thread.
bool SaveBmpAsPng(const std::vector<uint8_t>& bmp, const std::wstring& path);

// Deletes the PNG files in |dir| that are at least |min_age_seconds| old (0:
// all of them). Returns true when some remain.
bool DeleteDragFiles(const std::wstring& dir, uint32_t min_age_seconds);

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_COPY_SHELF_COPY_SHELF_DRAG_H_
