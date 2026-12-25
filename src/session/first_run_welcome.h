// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// sakiyomi: the "はじめに" tour is shown once, with the first key after
// installing. A marker file (welcome_shown.txt in the user profile folder)
// remembers that it was shown. The tour window itself writes the marker when
// it is on the screen (MarkShown), so a tour that could not start is offered
// again later. "はじめに" in the language bar menu opens it again whenever the
// user wants.
//
// The server only says that it is time (TakeRequest); the application that
// sent the key starts the window. A window started by the server would stay
// in the server's job (JOB_OBJECT_UILIMIT_HANDLES), where Windows answers that
// a full-screen application is running, so it would wait forever.

#ifndef MOZC_SESSION_FIRST_RUN_WELCOME_H_
#define MOZC_SESSION_FIRST_RUN_WELCOME_H_

#include <string>

namespace mozc {
namespace session {

class FirstRunWelcome {
 public:
  FirstRunWelcome() = delete;

  // True once per process when the marker file does not exist yet. Cheap
  // after the first call (one atomic check).
  static bool TakeRequest();

  // Writes the marker. Called by the tour window when it is shown.
  static bool MarkShown();

  static std::string MarkerPath();

  static void ResetForTest();
};

}  // namespace session
}  // namespace mozc

#endif  // MOZC_SESSION_FIRST_RUN_WELCOME_H_
