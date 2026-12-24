// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#ifndef MOZC_RENDERER_WIN32_GRAY_TEXT_WINDOW_H_
#define MOZC_RENDERER_WIN32_GRAY_TEXT_WINDOW_H_

// atlbase must be included before atlwin.
// clang-format off
#include <windows.h>
#include <atlbase.h>
#include <atlwin.h>
// clang-format on

#include <vector>

#include "protocol/renderer_command.pb.h"
#include "renderer/win32/win32_renderer_util.h"

namespace mozc::renderer::win32 {

using GrayTextWindowTraits = ATL::CWinTraits<
    WS_POPUP | WS_DISABLED,
    WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE |
        WS_EX_TRANSPARENT>;

// mio: makes the gray text gray where the application draws it in the color of
// what was typed (RendererCommand.gray_text_rectangles). A thin layer of the
// color behind the text goes over it: black on white becomes the gray of the
// system, and what is behind it stays as it is.
class GrayTextWindow
    : public ATL::CWindowImpl<GrayTextWindow, ATL::CWindow,
                              GrayTextWindowTraits> {
 public:
  DECLARE_WND_CLASS_EX(L"MioGrayTextWindow", 0, COLOR_WINDOW);
  BEGIN_MSG_MAP(GrayTextWindow)
  END_MSG_MAP()

  void Initialize(HWND owner);
  void Destroy();
  void Hide();
  void OnUpdate(const commands::RendererCommand& command,
                const LayoutManager& layout);

 private:
  bool Present(const std::vector<RECT>& lines, const RECT& bounds,
               COLORREF behind);

  // What is on the screen now.
  std::vector<RECT> lines_;
  COLORREF behind_ = CLR_INVALID;
};

}  // namespace mozc::renderer::win32

#endif  // MOZC_RENDERER_WIN32_GRAY_TEXT_WINDOW_H_
