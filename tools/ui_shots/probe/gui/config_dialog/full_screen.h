// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#ifndef MOZC_GUI_CONFIG_DIALOG_FULL_SCREEN_H_
#define MOZC_GUI_CONFIG_DIALOG_FULL_SCREEN_H_

namespace mozc {
namespace gui {

// True while a full-screen app (a game, a video, a slide show) is in front.
// The windows of mio that open by themselves (the tour, the notices) stay
// hidden then. Always false outside Windows.
bool SakiyomiFullScreenAppActive();

}  // namespace gui
}  // namespace mozc

#endif  // MOZC_GUI_CONFIG_DIALOG_FULL_SCREEN_H_
