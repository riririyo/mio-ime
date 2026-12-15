// sakiyomi typing history: protecting the history file.
//
// The file is "SKYH" + a version byte + a payload. On Windows the payload is
// the history encrypted with DPAPI for the current user (CryptProtectData,
// user scope): other Windows accounts and copies of the file on another PC
// cannot read it. On other systems (only used by tests) the version byte is
// '0' and the payload is the plain text.

#ifndef MOZC_SESSION_TYPING_HISTORY_CRYPTO_H_
#define MOZC_SESSION_TYPING_HISTORY_CRYPTO_H_

#include <string>

#include "absl/strings/string_view.h"

namespace mozc {
namespace session {

// Returns false when the data cannot be protected (the caller must then not
// write anything: the history is never written in the clear).
bool SealTypingHistory(absl::string_view plain, std::string* sealed);

// Returns false when |sealed| is not a file made by SealTypingHistory for this
// user (damaged, another account's, wrong version).
bool OpenTypingHistory(absl::string_view sealed, std::string* plain);

// Overwrites the file with zeros, then deletes it. (On an SSD the old blocks
// can survive; this is best effort.) A missing file is fine.
void SecureDeleteFile(const std::string& path);

}  // namespace session
}  // namespace mozc

#endif  // MOZC_SESSION_TYPING_HISTORY_CRYPTO_H_
