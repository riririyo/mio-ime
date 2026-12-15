// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// sakiyomi: the "はじめに" tour is shown once, the first time the IME server
// handles a key after installing. A marker file (welcome_shown.txt in the user
// profile folder) remembers that it was shown; "はじめに" in the language bar
// menu opens it again whenever the user wants.

#ifndef MOZC_SESSION_FIRST_RUN_WELCOME_H_
#define MOZC_SESSION_FIRST_RUN_WELCOME_H_

#include <functional>
#include <string>

namespace mozc {
namespace session {

class FirstRunWelcome {
 public:
  FirstRunWelcome() = delete;

  // Cheap (one atomic check after the first call). Shows the tour when the
  // marker file does not exist yet, and creates the marker first.
  static void MaybeShow();

  static std::string MarkerPath();

  static void SetLauncherForTesting(std::function<void()> launcher);
  static void ResetForTest();
};

}  // namespace session
}  // namespace mozc

#endif  // MOZC_SESSION_FIRST_RUN_WELCOME_H_
