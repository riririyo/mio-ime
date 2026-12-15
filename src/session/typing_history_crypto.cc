#include "session/typing_history_crypto.h"

#include <cstdint>
#include <string>

#include "absl/strings/string_view.h"
#include "base/file_util.h"

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")
#endif  // _WIN32

namespace mozc {
namespace session {
namespace {

constexpr absl::string_view kMagic = "SKYH";
constexpr char kVersionPlain = '0';
constexpr char kVersionDpapi = '1';

}  // namespace

bool SealTypingHistory(absl::string_view plain, std::string* sealed) {
#ifdef _WIN32
  DATA_BLOB in;
  in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()));
  in.cbData = static_cast<DWORD>(plain.size());
  DATA_BLOB out = {};
  // User scope (no CRYPTPROTECT_LOCAL_MACHINE), never a prompt.
  if (!::CryptProtectData(&in, L"sakiyomi typing history", nullptr, nullptr,
                          nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
    return false;
  }
  sealed->assign(kMagic);
  sealed->push_back(kVersionDpapi);
  sealed->append(reinterpret_cast<const char*>(out.pbData), out.cbData);
  ::LocalFree(out.pbData);
  return true;
#else
  sealed->assign(kMagic);
  sealed->push_back(kVersionPlain);
  sealed->append(plain.data(), plain.size());
  return true;
#endif  // _WIN32
}

bool OpenTypingHistory(absl::string_view sealed, std::string* plain) {
  if (sealed.size() < kMagic.size() + 1 ||
      sealed.substr(0, kMagic.size()) != kMagic) {
    return false;
  }
  const char version = sealed[kMagic.size()];
  const absl::string_view payload = sealed.substr(kMagic.size() + 1);
  if (version == kVersionPlain) {
#ifdef _WIN32
    return false;  // Windows never writes (or accepts) an unencrypted file.
#else
    plain->assign(payload.data(), payload.size());
    return true;
#endif  // _WIN32
  }
#ifdef _WIN32
  if (version == kVersionDpapi) {
    DATA_BLOB in;
    in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(payload.data()));
    in.cbData = static_cast<DWORD>(payload.size());
    DATA_BLOB out = {};
    if (!::CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                              CRYPTPROTECT_UI_FORBIDDEN, &out)) {
      return false;
    }
    plain->assign(reinterpret_cast<const char*>(out.pbData), out.cbData);
    ::SecureZeroMemory(out.pbData, out.cbData);
    ::LocalFree(out.pbData);
    return true;
  }
#endif  // _WIN32
  return false;
}

void SecureDeleteFile(const std::string& path) {
  if (!FileUtil::FileExists(path).ok()) return;
  const auto contents = FileUtil::GetContents(path);
  if (contents.ok() && !contents->empty()) {
    // Same length, so the old bytes are replaced in place where the file
    // system allows it.
    FileUtil::SetContents(path, std::string(contents->size(), '\0'))
        .IgnoreError();
  }
  FileUtil::UnlinkIfExists(path).IgnoreError();
}

}  // namespace session
}  // namespace mozc
