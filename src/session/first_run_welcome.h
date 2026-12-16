// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// sakiyomi: the "はじめに" tour is shown once, the first time the IME server
// handles a key after installing. A marker file (welcome_shown.txt in the user
// profile folder) remembers that it was shown. The tour window itself writes
// the marker when it is on the screen (MarkShown), so a tour that could not
// start is offered again later. "はじめに" in the language bar menu opens it
// again whenever the user wants.

#ifndef MOZC_SESSION_FIRST_RUN_WELCOME_H_
#define MOZC_SESSION_FIRST_RUN_WELCOME_H_

#include <functional>
#include <string>

namespace mozc {
namespace session {

class FirstRunWelcome {
 public:
  FirstRunWelcome() = delete;

  // Cheap (one atomic check after the first call). Starts the tour when the
  // marker file does not exist yet. Once a start succeeded, this process does
  // not start it again; a failed start is tried again (at most 3 times per
  // process).
  static void MaybeShow();

  // Writes the marker. Called by the tour window when it is shown.
  static bool MarkShown();

  static std::string MarkerPath();

  // The launcher returns true when the tour process was started.
  static void SetLauncherForTesting(std::function<bool()> launcher);
  static void ResetForTest();
};

}  // namespace session
}  // namespace mozc

#endif  // MOZC_SESSION_FIRST_RUN_WELCOME_H_
