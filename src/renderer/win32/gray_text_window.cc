// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "renderer/win32/gray_text_window.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "base/win32/win_util.h"
#include "protocol/renderer_command.pb.h"
#include "renderer/win32/win32_renderer_util.h"

namespace mozc::renderer::win32 {
namespace {

// Larger than any line of text: something is wrong with the geometry.
constexpr int kMaxWidth = 4096;
constexpr int kMaxHeight = 1024;

// The layer, as opaque as it has to be to make black on white the gray of the
// system (and white on black as far from white).
uint32_t LayerAlpha() {
  const COLORREF gray = ::GetSysColor(COLOR_GRAYTEXT);
  const int level = (GetRValue(gray) + GetGValue(gray) + GetBValue(gray)) / 3;
  return static_cast<uint32_t>(std::clamp(level, 96, 144));
}

bool SameRect(const RECT& a, const RECT& b) {
  return a.left == b.left && a.top == b.top && a.right == b.right &&
         a.bottom == b.bottom;
}

// The color behind the text: the one most of the pixels have. CLR_INVALID when
// there is none (a picture, a gradation). The layer itself, in that color,
// changes nothing about it.
COLORREF ColorBehind(const RECT& rect) {
  const int width = rect.right - rect.left;
  const int height = rect.bottom - rect.top;
  HDC screen_dc = ::GetDC(nullptr);
  if (screen_dc == nullptr) return CLR_INVALID;
  HDC memory_dc = ::CreateCompatibleDC(screen_dc);
  uint32_t* pixels = nullptr;
  HBITMAP bitmap =
      CreateRendererLayeredWindowBitmap(screen_dc, width, height, &pixels);
  COLORREF result = CLR_INVALID;
  if (memory_dc != nullptr && bitmap != nullptr && pixels != nullptr) {
    HGDIOBJ previous = ::SelectObject(memory_dc, bitmap);
    const BOOL copied = ::BitBlt(memory_dc, 0, 0, width, height, screen_dc,
                                 rect.left, rect.top, SRCCOPY);
    ::GdiFlush();
    if (copied) {
      std::vector<uint32_t> colors(pixels,
                                   pixels + static_cast<size_t>(width) * height);
      for (uint32_t& color : colors) color &= 0xffffff;
      std::sort(colors.begin(), colors.end());
      size_t best = 0;
      uint32_t color = 0;
      for (size_t i = 0; i < colors.size();) {
        const size_t begin = i;
        while (i < colors.size() && colors[i] == colors[begin]) ++i;
        if (i - begin > best) {
          best = i - begin;
          color = colors[begin];
        }
      }
      if (best * 3 >= colors.size()) {
        result = RGB((color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff);
      }
    }
    ::SelectObject(memory_dc, previous);
  }
  if (bitmap != nullptr) ::DeleteObject(bitmap);
  if (memory_dc != nullptr) ::DeleteDC(memory_dc);
  ::ReleaseDC(nullptr, screen_dc);
  return result;
}

}  // namespace

void GrayTextWindow::Initialize(HWND owner) {
  if (!IsWindow()) Create(owner);
  ShowWindow(SW_HIDE);
}

void GrayTextWindow::Destroy() {
  if (IsWindow()) DestroyWindow();
}

void GrayTextWindow::Hide() {
  if (IsWindow() && !lines_.empty()) ShowWindow(SW_HIDE);
  lines_.clear();
  behind_ = CLR_INVALID;
}

void GrayTextWindow::OnUpdate(const commands::RendererCommand& command,
                              const LayoutManager& layout) {
  if (!IsWindow() || !command.visible() ||
      command.gray_text_rectangles_size() == 0) {
    Hide();
    return;
  }
  HWND target = nullptr;
  if (command.application_info().target_window_handle() != 0) {
    target = WinUtil::DecodeWindowHandle(
        command.application_info().target_window_handle());
  }
  std::vector<RECT> lines;
  RECT bounds = {};
  for (const auto& box : command.gray_text_rectangles()) {
    RECT rect = {box.left(), box.top(), box.right(), box.bottom()};
    if (target != nullptr) {
      RECT physical = rect;
      layout.GetRectInPhysicalCoords(target, rect, &physical);
      rect = physical;
    }
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
      Hide();
      return;
    }
    if (lines.empty()) {
      bounds = rect;
    } else {
      bounds.left = std::min(bounds.left, rect.left);
      bounds.top = std::min(bounds.top, rect.top);
      bounds.right = std::max(bounds.right, rect.right);
      bounds.bottom = std::max(bounds.bottom, rect.bottom);
    }
    lines.push_back(rect);
  }
  if (bounds.right - bounds.left > kMaxWidth ||
      bounds.bottom - bounds.top > kMaxHeight) {
    Hide();
    return;
  }
  const COLORREF behind = ColorBehind(lines.front());
  if (behind == CLR_INVALID) {
    Hide();
    return;
  }
  if (behind == behind_ && std::equal(lines.begin(), lines.end(),
                                      lines_.begin(), lines_.end(), SameRect)) {
    return;
  }
  if (!Present(lines, bounds, behind)) {
    Hide();
    return;
  }
  lines_ = std::move(lines);
  behind_ = behind;
}

bool GrayTextWindow::Present(const std::vector<RECT>& lines,
                             const RECT& bounds, COLORREF behind) {
  const int width = bounds.right - bounds.left;
  const int height = bounds.bottom - bounds.top;
  HDC screen_dc = ::GetDC(nullptr);
  if (screen_dc == nullptr) return false;
  uint32_t* pixels = nullptr;
  HBITMAP bitmap =
      CreateRendererLayeredWindowBitmap(screen_dc, width, height, &pixels);
  ::ReleaseDC(nullptr, screen_dc);
  if (bitmap == nullptr || pixels == nullptr) {
    if (bitmap != nullptr) ::DeleteObject(bitmap);
    return false;
  }
  std::fill_n(pixels, static_cast<size_t>(width) * height, 0u);
  const uint32_t alpha = LayerAlpha();
  const auto part = [&](uint32_t value) { return (value * alpha + 127) / 255; };
  const uint32_t pixel = (alpha << 24) | (part(GetRValue(behind)) << 16) |
                         (part(GetGValue(behind)) << 8) |
                         part(GetBValue(behind));
  for (const RECT& line : lines) {
    for (int y = line.top - bounds.top; y < line.bottom - bounds.top; ++y) {
      std::fill_n(pixels + static_cast<size_t>(y) * width +
                      (line.left - bounds.left),
                  line.right - line.left, pixel);
    }
  }
  SetWindowPos(HWND_TOPMOST, bounds.left, bounds.top, width, height,
               SWP_NOACTIVATE);
  const bool presented =
      PresentRendererLayeredWindowBitmap(m_hWnd, bitmap, width, height, 255);
  ::DeleteObject(bitmap);
  if (presented) ShowWindow(SW_SHOWNOACTIVATE);
  return presented;
}

}  // namespace mozc::renderer::win32
