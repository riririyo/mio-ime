// Copyright 2026 Run with you contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//     * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//     * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//     * Neither the name of Google Inc. nor the names of its
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "gui/tool/sakiyomi_update_win.h"

#include <cstddef>
#include <string>

#include "base/file_util.h"
#include "base/sakiyomi_update.h"
#include "base/small_lm_model.h"
#include "client/client.h"
#include "client/client_interface.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"

#ifdef _WIN32

// Qt first (before windows.h and its min/max macros).
#include <QApplication>
#include <QCloseEvent>
#include <QColor>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPainter>
#include <QPaintEvent>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPushButton>
#include <QRect>
#include <QRectF>
#include <QScreen>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <wininet.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "absl/flags/flag.h"
#include "base/const.h"
#include "base/process.h"
#include "base/sakiyomi_process_names.h"
#include "base/system_util.h"
#include "gui/base/util.h"
#include "renderer/renderer_client.h"

// Round 9: the update window runs from a copy in %TEMP% (see
// StartRunnerCopy), and that copy removes nothing of itself.
ABSL_FLAG(bool, update_runner, false,
          "update_check: this mozc_tool is the copy in the temporary folder");
ABSL_FLAG(int, update_wait_pid, 0,
          "update_cleanup: wait until this process ended, then remove the "
          "temporary update files");

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

namespace mozc::gui {
namespace {

namespace upd = ::mozc::sakiyomi_update;

constexpr DWORD kTimeoutMs = 10000;
constexpr size_t kMaxJsonBytes = 1 << 20;            // 1 MiB
constexpr uint64_t kMaxMsiBytes = 400ull << 20;      // 400 MiB

std::wstring Widen(const std::string& s) {
  if (s.empty()) return L"";
  const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(),
                                      static_cast<int>(s.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(n), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                        out.data(), n);
  return out;
}

void Say(const wchar_t* text, UINT icon = MB_ICONINFORMATION) {
  ::MessageBoxW(nullptr, text, L"mio",
                MB_OK | icon | MB_SETFOREGROUND | MB_TOPMOST);
}

// A failure of the small AI model download (paused feature): the text, the
// detail line and where the file can be found. No yes/no question (round 9).
void SayFailure(const std::wstring& text, const char* page_url) {
  const std::wstring full =
      text + L"\n\nブラウザで次のページからもダウンロードできます：\n" +
      Widen(page_url);
  ::MessageBoxW(nullptr, full.c_str(), L"mio",
                MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
}

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif

std::string Detail(const char* call, DWORD error) {
  return std::string(call) + " " + std::to_string(error);
}

// Round 9: what the update window needs to know while a file comes in. All
// optional. The body itself still goes to the sink of each call.
struct HttpHooks {
  // The Content-Length of the answer, when the server sends one.
  std::function<void(uint64_t)> on_length;
  // curl.exe only: how many bytes it has written so far (curl downloads to
  // a temporary file, which is then given to the sink in one go).
  std::function<void(uint64_t)> on_file_size;
  // Set by the window when the person pressed "やめる" or closed it.
  const std::atomic<bool>* cancel = nullptr;
};

bool Cancelled(const HttpHooks* hooks) {
  return hooks != nullptr && hooks->cancel != nullptr && hooks->cancel->load();
}

// One try with the given proxy mode. `*failed_before_data` is true when the
// failure happened before the first byte reached `sink` (so a retry is safe).
bool HttpGetOnce(const std::string& url, const std::wstring& extra_headers,
                 const std::function<bool(const char*, DWORD)>& sink,
                 DWORD access_type, const std::wstring* named_proxy,
                 bool set_protocols, const HttpHooks* hooks,
                 std::string* detail, bool* failed_before_data) {
  *failed_before_data = true;
  const std::wstring wurl = Widen(url);
  URL_COMPONENTSW parts = {};
  parts.dwStructSize = sizeof(parts);
  wchar_t host[256] = {};
  wchar_t path[2048] = {};
  parts.lpszHostName = host;
  parts.dwHostNameLength = 255;
  parts.lpszUrlPath = path;
  parts.dwUrlPathLength = 2047;
  if (!::WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts)) {
    *detail = Detail("WinHttpCrackUrl", ::GetLastError());
    *failed_before_data = false;
    return false;
  }
  if (parts.nScheme != INTERNET_SCHEME_HTTPS) {
    *detail = "not https";
    *failed_before_data = false;
    return false;
  }

  HINTERNET session = ::WinHttpOpen(
      L"sakiyomi-update-check", access_type,
      named_proxy != nullptr ? named_proxy->c_str() : WINHTTP_NO_PROXY_NAME,
      WINHTTP_NO_PROXY_BYPASS, 0);
  if (session == nullptr) {
    *detail = Detail("WinHttpOpen", ::GetLastError());
    return false;
  }
  ::WinHttpSetTimeouts(session, kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
  // Ask for TLS 1.2 / 1.3 explicitly (older Windows 10 builds do not enable
  // them for WinHTTP by default). If 1.3 is not known to this Windows, 1.2
  // alone; if even that fails, keep the system default.
  if (set_protocols) {
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 |
                      WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!::WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS,
                            &protocols, sizeof(protocols))) {
      protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
      ::WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols,
                         sizeof(protocols));
    }
  }

  bool ok = false;
  HINTERNET connect = ::WinHttpConnect(session, host, parts.nPort, 0);
  HINTERNET request = nullptr;
  if (connect == nullptr) {
    *detail = Detail("WinHttpConnect", ::GetLastError());
  } else {
    request = ::WinHttpOpenRequest(connect, L"GET", path, nullptr,
                                   WINHTTP_NO_REFERER,
                                   WINHTTP_DEFAULT_ACCEPT_TYPES,
                                   WINHTTP_FLAG_SECURE);
    if (request == nullptr) {
      *detail = Detail("WinHttpOpenRequest", ::GetLastError());
    }
  }
  if (request != nullptr) {
    const wchar_t* headers =
        extra_headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS
                              : extra_headers.c_str();
    const DWORD header_len =
        extra_headers.empty() ? 0 : static_cast<DWORD>(extra_headers.size());
    if (!::WinHttpSendRequest(request, headers, header_len,
                              WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
      *detail = Detail("WinHttpSendRequest", ::GetLastError());
    } else if (!::WinHttpReceiveResponse(request, nullptr)) {
      *detail = Detail("WinHttpReceiveResponse", ::GetLastError());
    } else {
      DWORD status = 0;
      DWORD size = sizeof(status);
      if (!::WinHttpQueryHeaders(
              request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
              WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
              WINHTTP_NO_HEADER_INDEX)) {
        *detail = Detail("WinHttpQueryHeaders", ::GetLastError());
      } else if (status != 200) {
        *detail = "HTTP " + std::to_string(status);
        *failed_before_data = false;
      } else {
        if (hooks != nullptr && hooks->on_length) {
          DWORD length = 0;
          DWORD length_size = sizeof(length);
          if (::WinHttpQueryHeaders(
                  request,
                  WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                  WINHTTP_HEADER_NAME_BY_INDEX, &length, &length_size,
                  WINHTTP_NO_HEADER_INDEX) &&
              length > 0) {
            hooks->on_length(length);
          }
        }
        ok = true;
        char buffer[16384];
        while (true) {
          DWORD got = 0;
          if (!::WinHttpReadData(request, buffer, sizeof(buffer), &got)) {
            *detail = Detail("WinHttpReadData", ::GetLastError());
            ok = false;
            break;
          }
          if (got == 0) break;
          *failed_before_data = false;
          if (!sink(buffer, got)) {
            *detail = "stopped (size limit or write error)";
            ok = false;
            break;
          }
        }
      }
    }
  }
  if (request != nullptr) ::WinHttpCloseHandle(request);
  if (connect != nullptr) ::WinHttpCloseHandle(connect);
  ::WinHttpCloseHandle(session);
  return ok;
}

// The proxy that the browser uses: the manual proxy of the user's Internet
// options, or the one that the auto-config (PAC) script names for `url`.
// Returns false when there is none.
bool ResolveBrowserProxy(const std::string& url, std::wstring* proxy) {
  WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie = {};
  if (!::WinHttpGetIEProxyConfigForCurrentUser(&ie)) return false;
  proxy->clear();
  if (ie.lpszProxy != nullptr && ie.lpszProxy[0] != L'\0') {
    *proxy = ie.lpszProxy;
  } else if (ie.lpszAutoConfigUrl != nullptr &&
             ie.lpszAutoConfigUrl[0] != L'\0') {
    HINTERNET session =
        ::WinHttpOpen(L"sakiyomi-update-check", WINHTTP_ACCESS_TYPE_NO_PROXY,
                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session != nullptr) {
      ::WinHttpSetTimeouts(session, kTimeoutMs, kTimeoutMs, kTimeoutMs,
                           kTimeoutMs);
      WINHTTP_AUTOPROXY_OPTIONS options = {};
      options.dwFlags = WINHTTP_AUTOPROXY_CONFIG_URL;
      options.lpszAutoConfigUrl = ie.lpszAutoConfigUrl;
      options.fAutoLogonIfChallenged = TRUE;
      WINHTTP_PROXY_INFO info = {};
      const std::wstring wurl = Widen(url);
      if (::WinHttpGetProxyForUrl(session, wurl.c_str(), &options, &info)) {
        if (info.lpszProxy != nullptr) *proxy = info.lpszProxy;
        if (info.lpszProxy != nullptr) ::GlobalFree(info.lpszProxy);
        if (info.lpszProxyBypass != nullptr) ::GlobalFree(info.lpszProxyBypass);
      }
      ::WinHttpCloseHandle(session);
    }
  }
  if (ie.lpszProxy != nullptr) ::GlobalFree(ie.lpszProxy);
  if (ie.lpszProxyBypass != nullptr) ::GlobalFree(ie.lpszProxyBypass);
  if (ie.lpszAutoConfigUrl != nullptr) ::GlobalFree(ie.lpszAutoConfigUrl);
  return !proxy->empty();
}

// Second way: WinINet (what Internet Explorer / many installers use).
bool HttpGetWinInet(const std::string& url, const std::wstring& extra_headers,
                    const std::function<bool(const char*, DWORD)>& sink,
                    const HttpHooks* hooks, std::string* detail,
                    bool* failed_before_data) {
  *failed_before_data = true;
  HINTERNET session = ::InternetOpenW(L"sakiyomi-update-check",
                                      INTERNET_OPEN_TYPE_PRECONFIG, nullptr,
                                      nullptr, 0);
  if (session == nullptr) {
    *detail = Detail("InternetOpen", ::GetLastError());
    return false;
  }
  DWORD timeout = kTimeoutMs;
  ::InternetSetOptionW(session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout,
                       sizeof(timeout));
  ::InternetSetOptionW(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout,
                       sizeof(timeout));
  const std::wstring wurl = Widen(url);
  HINTERNET file = ::InternetOpenUrlW(
      session, wurl.c_str(), extra_headers.empty() ? nullptr : extra_headers.c_str(),
      extra_headers.empty() ? 0 : static_cast<DWORD>(extra_headers.size()),
      INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE |
          INTERNET_FLAG_NO_UI,
      0);
  bool ok = false;
  if (file == nullptr) {
    *detail = Detail("InternetOpenUrl", ::GetLastError());
  } else {
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!::HttpQueryInfoW(file, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER,
                          &status, &size, nullptr)) {
      *detail = Detail("HttpQueryInfo", ::GetLastError());
    } else if (status != 200) {
      *detail = "HTTP " + std::to_string(status);
      *failed_before_data = false;
    } else {
      if (hooks != nullptr && hooks->on_length) {
        DWORD length = 0;
        DWORD length_size = sizeof(length);
        if (::HttpQueryInfoW(file,
                             HTTP_QUERY_CONTENT_LENGTH | HTTP_QUERY_FLAG_NUMBER,
                             &length, &length_size, nullptr) &&
            length > 0) {
          hooks->on_length(length);
        }
      }
      ok = true;
      char buffer[16384];
      while (true) {
        DWORD got = 0;
        if (!::InternetReadFile(file, buffer, sizeof(buffer), &got)) {
          *detail = Detail("InternetReadFile", ::GetLastError());
          ok = false;
          break;
        }
        if (got == 0) break;
        *failed_before_data = false;
        if (!sink(buffer, got)) {
          *detail = "stopped (size limit or write error)";
          ok = false;
          break;
        }
      }
    }
    ::InternetCloseHandle(file);
  }
  ::InternetCloseHandle(session);
  return ok;
}

// Third way: the curl.exe that comes with Windows 10 (1803) and later.
// Only the URL (already checked to be https) and fixed header text are given
// on the command line; nothing about the user.
bool HttpGetCurl(const std::string& url, const std::wstring& extra_headers,
                 const std::function<bool(const char*, DWORD)>& sink,
                 const HttpHooks* hooks, std::string* detail,
                 bool* failed_before_data) {
  *failed_before_data = true;
  wchar_t windir[MAX_PATH] = {};
  if (::GetWindowsDirectoryW(windir, MAX_PATH) == 0) {
    *detail = Detail("GetWindowsDirectory", ::GetLastError());
    return false;
  }
  std::wstring curl = std::wstring(windir) + L"\\System32\\curl.exe";
  BOOL wow64 = FALSE;
  if (::IsWow64Process(::GetCurrentProcess(), &wow64) && wow64) {
    curl = std::wstring(windir) + L"\\Sysnative\\curl.exe";  // 64-bit one
  }
  if (::GetFileAttributesW(curl.c_str()) == INVALID_FILE_ATTRIBUTES) {
    *detail = "curl.exe not found";
    return false;
  }
  wchar_t temp_dir[MAX_PATH] = {};
  wchar_t temp_file[MAX_PATH] = {};
  if (::GetTempPathW(MAX_PATH, temp_dir) == 0 ||
      ::GetTempFileNameW(temp_dir, L"sky", 0, temp_file) == 0) {
    *detail = Detail("GetTempFileName", ::GetLastError());
    return false;
  }
  // The headers of the callers are fixed strings of one line each.
  std::wstring header = extra_headers;
  while (!header.empty() && (header.back() == L'\r' || header.back() == L'\n')) {
    header.pop_back();
  }
  const bool api_call = !header.empty();
  std::wstring cmd = L"\"" + curl + L"\" -fsSL --proto =https "
                     L"--proto-redir =https --connect-timeout 20 --max-time " +
                     (api_call ? L"60" : L"900");
  if (api_call) cmd += L" -H \"" + header + L"\"";
  cmd += L" -o \"" + std::wstring(temp_file) + L"\" \"" + Widen(url) + L"\"";

  STARTUPINFOW si = {};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi = {};
  std::vector<wchar_t> mutable_cmd(cmd.begin(), cmd.end());
  mutable_cmd.push_back(L'\0');
  if (!::CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    *detail = Detail("CreateProcess curl", ::GetLastError());
    ::DeleteFileW(temp_file);
    return false;
  }
  // Wait in small steps: the window shows how much is on disk, and "やめる"
  // stops curl.
  const ULONGLONG limit_ms = api_call ? 70000 : 960000;
  const ULONGLONG started = ::GetTickCount64();
  DWORD waited = WAIT_TIMEOUT;
  bool cancelled = false;
  while (true) {
    waited = ::WaitForSingleObject(pi.hProcess, 300);
    if (waited != WAIT_TIMEOUT) break;
    if (Cancelled(hooks)) {
      cancelled = true;
      break;
    }
    if (::GetTickCount64() - started > limit_ms) break;
    if (hooks != nullptr && hooks->on_file_size) {
      WIN32_FILE_ATTRIBUTE_DATA data = {};
      if (::GetFileAttributesExW(temp_file, GetFileExInfoStandard, &data)) {
        hooks->on_file_size((static_cast<uint64_t>(data.nFileSizeHigh) << 32) |
                            data.nFileSizeLow);
      }
    }
  }
  DWORD exit_code = 1;
  if (waited != WAIT_OBJECT_0) {
    ::TerminateProcess(pi.hProcess, 1);
    ::WaitForSingleObject(pi.hProcess, 5000);
    *detail = cancelled ? "cancelled" : "curl timed out";
  } else {
    ::GetExitCodeProcess(pi.hProcess, &exit_code);
    if (exit_code != 0) *detail = "curl exit " + std::to_string(exit_code);
  }
  ::CloseHandle(pi.hThread);
  ::CloseHandle(pi.hProcess);

  bool ok = false;
  if (waited == WAIT_OBJECT_0 && exit_code == 0) {
    HANDLE f = ::CreateFileW(temp_file, GENERIC_READ, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
      *detail = Detail("open curl output", ::GetLastError());
    } else {
      ok = true;
      char buffer[16384];
      while (true) {
        DWORD got = 0;
        if (!::ReadFile(f, buffer, sizeof(buffer), &got, nullptr)) {
          *detail = Detail("read curl output", ::GetLastError());
          ok = false;
          break;
        }
        if (got == 0) break;
        *failed_before_data = false;
        if (!sink(buffer, got)) {
          *detail = "stopped (size limit or write error)";
          ok = false;
          break;
        }
      }
      ::CloseHandle(f);
    }
  }
  ::DeleteFileW(temp_file);
  return ok;
}

// GET `url` (https only). The body goes to `sink`, which returns false to
// stop (too big). Returns true only for HTTP 200 and a complete body. On
// failure `*detail` lists every attempt with its error. The ways, in order
// (each is tried only while no data has reached `sink` yet):
//   1. WinHTTP with the system proxy settings (automatic detection), TLS 1.2/1.3
//   2. WinHTTP with the default (netsh winhttp) proxy, system TLS defaults
//   3. WinHTTP direct, system TLS defaults
//   4. WinHTTP with the proxy of the user's Internet options (manual / PAC)
//   5. WinINet
//   6. curl.exe of Windows
bool HttpGet(const std::string& url, const std::wstring& extra_headers,
             const std::function<bool(const char*, DWORD)>& sink,
             std::string* detail, const HttpHooks* hooks = nullptr) {
  if (url.rfind("https://", 0) != 0) {
    *detail = "not https";
    return false;
  }
  std::string all;
  const auto note = [&all](const char* name, const std::string& d) {
    if (!all.empty()) all += " / ";
    all += std::string(name) + ": " + d;
  };
  bool before_data = true;
  std::string d;
  // Stop the chain when data already reached the sink (a retry would add to
  // it) or when the person cancelled.
  const auto stop_here = [&]() {
    if (!before_data || Cancelled(hooks)) {
      *detail = Cancelled(hooks) ? std::string("cancelled") : all;
      return true;
    }
    return false;
  };
  if (HttpGetOnce(url, extra_headers, sink,
                  WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, true, hooks,
                  &d, &before_data)) {
    return true;
  }
  note("WinHTTP", d);
  if (stop_here()) return false;
  if (HttpGetOnce(url, extra_headers, sink, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                  nullptr, false, hooks, &d, &before_data)) {
    return true;
  }
  note("WinHTTP default proxy, system TLS", d);
  if (stop_here()) return false;
  if (HttpGetOnce(url, extra_headers, sink, WINHTTP_ACCESS_TYPE_NO_PROXY,
                  nullptr, false, hooks, &d, &before_data)) {
    return true;
  }
  note("WinHTTP direct", d);
  if (stop_here()) return false;
  std::wstring proxy;
  if (ResolveBrowserProxy(url, &proxy)) {
    if (HttpGetOnce(url, extra_headers, sink, WINHTTP_ACCESS_TYPE_NAMED_PROXY,
                    &proxy, true, hooks, &d, &before_data)) {
      return true;
    }
    note("browser proxy", d);
    if (stop_here()) return false;
  }
  if (HttpGetWinInet(url, extra_headers, sink, hooks, &d, &before_data)) {
    return true;
  }
  note("WinINet", d);
  if (stop_here()) return false;
  if (HttpGetCurl(url, extra_headers, sink, hooks, &d, &before_data)) {
    return true;
  }
  note("curl", d);
  *detail = Cancelled(hooks) ? std::string("cancelled") : all;
  return false;
}

// Where this process runs: integrity level, AppContainer or not, and the
// parent process exe name. Only added to the failure detail line.
std::string ProcessContext() {
  std::string out;
  HANDLE token = nullptr;
  if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) {
    DWORD size = 0;
    ::GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
    if (size > 0) {
      std::string buf(size, '\0');
      auto* label = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf.data());
      if (::GetTokenInformation(token, TokenIntegrityLevel, label, size,
                                &size)) {
        const DWORD count = *::GetSidSubAuthorityCount(label->Label.Sid);
        const DWORD rid =
            *::GetSidSubAuthority(label->Label.Sid, count > 0 ? count - 1 : 0);
        out += "IL=";
        if (rid < SECURITY_MANDATORY_MEDIUM_RID) {
          out += "low";
        } else if (rid < SECURITY_MANDATORY_HIGH_RID) {
          out += "medium";
        } else {
          out += "high";
        }
      }
    }
    DWORD app = 0;
    DWORD got = 0;
    if (::GetTokenInformation(token, TokenIsAppContainer, &app, sizeof(app),
                              &got)) {
      out += app ? " appcontainer=yes" : " appcontainer=no";
    }
    ::CloseHandle(token);
  }
  // Parent process exe name.
  const DWORD me = ::GetCurrentProcessId();
  HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap != INVALID_HANDLE_VALUE) {
    PROCESSENTRY32W e = {};
    e.dwSize = sizeof(e);
    DWORD parent = 0;
    if (::Process32FirstW(snap, &e)) {
      do {
        if (e.th32ProcessID == me) {
          parent = e.th32ParentProcessID;
          break;
        }
      } while (::Process32NextW(snap, &e));
    }
    if (parent != 0 && ::Process32FirstW(snap, &e)) {
      do {
        if (e.th32ProcessID == parent) {
          std::wstring name = e.szExeFile;
          out += " parent=";
          for (const wchar_t c : name) {
            out.push_back(c < 128 ? static_cast<char>(c) : '?');
          }
          break;
        }
      } while (::Process32NextW(snap, &e));
    }
    ::CloseHandle(snap);
  }
  return out;
}

// The process context alone, on its own line (for "詳しく").
std::wstring DetailContext() {
  const std::string ctx = ProcessContext();
  return ctx.empty() ? std::wstring() : L"\n" + Widen(ctx);
}

std::wstring DetailLine(const std::string& detail) {
  if (detail.empty()) return L"";
  const std::string ctx = ProcessContext();
  return L"\n（詳細: " + Widen(detail) +
         (ctx.empty() ? L"" : L" / " + Widen(ctx)) + L"）";
}

bool Sha256OfFile(const std::wstring& file, std::string* hex) {
  HANDLE h = ::CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  HCRYPTPROV prov = 0;
  HCRYPTHASH hash = 0;
  bool ok = false;
  if (::CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES,
                             CRYPT_VERIFYCONTEXT) &&
      ::CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
    char buffer[65536];
    ok = true;
    while (true) {
      DWORD got = 0;
      if (!::ReadFile(h, buffer, sizeof(buffer), &got, nullptr)) {
        ok = false;
        break;
      }
      if (got == 0) break;
      if (!::CryptHashData(hash, reinterpret_cast<BYTE*>(buffer), got, 0)) {
        ok = false;
        break;
      }
    }
    if (ok) {
      BYTE digest[32];
      DWORD len = sizeof(digest);
      if (::CryptGetHashParam(hash, HP_HASHVAL, digest, &len, 0) && len == 32) {
        static const char kHex[] = "0123456789abcdef";
        hex->clear();
        for (BYTE b : digest) {
          hex->push_back(kHex[b >> 4]);
          hex->push_back(kHex[b & 15]);
        }
      } else {
        ok = false;
      }
    }
  }
  if (hash != 0) ::CryptDestroyHash(hash);
  if (prov != 0) ::CryptReleaseContext(prov, 0);
  ::CloseHandle(h);
  return ok;
}


// ---------------------------------------------------------------------------
// Round 9: the update window. One small window, always on top, that shows
// each step in plain Japanese: 確認 → ダウンロード（％）→ インストール → 終わり.
// Technical codes only under "詳しく". No yes/no questions: every button says
// what it does.
// ---------------------------------------------------------------------------

namespace names = ::mozc::sakiyomi_process_names;

std::wstring TrimSlash(std::wstring s) {
  while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
  return s;
}

bool EqualsI(const std::wstring& a, const std::wstring& b) {
  return a.size() == b.size() &&
         ::CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
                                static_cast<int>(b.size()),
                                TRUE) == CSTR_EQUAL;
}

bool StartsWithI(const std::wstring& s, const std::wstring& prefix) {
  return s.size() >= prefix.size() &&
         ::CompareStringOrdinal(s.data(), static_cast<int>(prefix.size()),
                                prefix.data(),
                                static_cast<int>(prefix.size()),
                                TRUE) == CSTR_EQUAL;
}

// The folder of this exe (no trailing backslash).
std::wstring ExeDir() {
  std::vector<wchar_t> buffer(MAX_PATH);
  while (true) {
    const DWORD n = ::GetModuleFileNameW(nullptr, buffer.data(),
                                         static_cast<DWORD>(buffer.size()));
    if (n == 0) return L"";
    if (n < buffer.size() - 1) {
      std::wstring path(buffer.data(), n);
      const size_t slash = path.find_last_of(L"\\/");
      return slash == std::wstring::npos ? L"" : path.substr(0, slash);
    }
    buffer.resize(buffer.size() * 2);
  }
}

// The install folder (where the registered input method lives).
std::wstring InstallDir() {
  return TrimSlash(Widen(SystemUtil::GetServerDirectory()));
}

// %TEMP%\sakiyomi-update\ (with the trailing backslash), created if needed.
std::wstring UpdateDir() {
  wchar_t temp[MAX_PATH + 2] = {};
  const DWORD n = ::GetTempPathW(MAX_PATH, temp);
  if (n == 0 || n > MAX_PATH) return L"";
  const std::wstring dir = std::wstring(temp) + L"sakiyomi-update\\";
  ::CreateDirectoryW(dir.c_str(), nullptr);
  return dir;
}

// Deletes the files of `dir` and of its direct sub folders, then the folders.
// Best effort (a file in use stays).
void DeleteTree(const std::wstring& dir, int depth = 0) {
  WIN32_FIND_DATAW data = {};
  HANDLE find = ::FindFirstFileW((dir + L"\\*").c_str(), &data);
  if (find != INVALID_HANDLE_VALUE) {
    do {
      const std::wstring name = data.cFileName;
      if (name == L"." || name == L"..") continue;
      const std::wstring path = dir + L"\\" + name;
      if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        if (depth < 2) DeleteTree(path, depth + 1);
      } else {
        ::DeleteFileW(path.c_str());
      }
    } while (::FindNextFileW(find, &data));
    ::FindClose(find);
  }
  ::RemoveDirectoryW(dir.c_str());
}

std::wstring ImagePath(DWORD pid) {
  HANDLE process =
      ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (process == nullptr) return L"";
  std::vector<wchar_t> path(32768);
  DWORD size = static_cast<DWORD>(path.size());
  std::wstring out;
  if (::QueryFullProcessImageNameW(process, 0, path.data(), &size)) {
    out.assign(path.data(), size);
  }
  ::CloseHandle(process);
  return out;
}

std::string Ascii(const std::wstring& w) {
  std::string out;
  for (const wchar_t c : w) out.push_back(c < 128 ? static_cast<char>(c) : '?');
  return out;
}

struct RunningProcess {
  DWORD pid = 0;
  std::wstring name;
};

// Processes whose program file is in `dir` (or below it), except this one and
// the cache service (a Windows service that the installer itself stops).
std::vector<RunningProcess> ProcessesUnder(const std::wstring& dir) {
  std::vector<RunningProcess> out;
  if (dir.empty()) return out;
  const std::wstring prefix = dir + L"\\";
  const DWORD self = ::GetCurrentProcessId();
  HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return out;
  PROCESSENTRY32W e = {};
  e.dwSize = sizeof(e);
  if (::Process32FirstW(snap, &e)) {
    do {
      if (e.th32ProcessID == self || e.th32ProcessID == 0) continue;
      const std::wstring name = e.szExeFile;
      if (EqualsI(name, L"mozc_cache_service.exe")) continue;
      const std::wstring path = ImagePath(e.th32ProcessID);
      if (!path.empty() && StartsWithI(path, prefix)) {
        out.push_back({e.th32ProcessID, name});
      }
    } while (::Process32NextW(snap, &e));
  }
  ::CloseHandle(snap);
  return out;
}

struct CloseToolsContext {
  std::wstring tool_path;
  DWORD self = 0;
  bool closed = false;
};

BOOL CALLBACK CloseToolWindow(HWND hwnd, LPARAM param) {
  auto* ctx = reinterpret_cast<CloseToolsContext*>(param);
  if (!::IsWindowVisible(hwnd)) return TRUE;
  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  if (pid == 0 || pid == ctx->self) return TRUE;
  if (!EqualsI(ImagePath(pid), ctx->tool_path)) return TRUE;
  ::PostMessageW(hwnd, WM_CLOSE, 0, 0);
  ctx->closed = true;
  return TRUE;
}

struct StopReport {
  bool closed_tools = false;  // a settings (or other sakiyomi) window closed
  std::string detail;         // for "詳しく"
};

// Before the install: stop every sakiyomi program that has a file of the
// install folder open, so that Windows Installer neither asks to close
// programs nor needs a restart. Polite first (each keeps its data), then the
// ones that did not end are stopped. Runs without administrator rights.
StopReport StopSakiyomiProcesses() {
  StopReport report;
  const std::wstring dir = InstallDir();
  // 1. The copy shelf (its own process soon; today inside the renderer).
  if (HANDLE quit = ::OpenEventW(EVENT_MODIFY_STATE, FALSE,
                                 names::kCopyShelfQuitEventName)) {
    ::SetEvent(quit);
    ::CloseHandle(quit);
  }
  // 2. The converter: the normal shutdown (it saves the learned data).
  {
    std::unique_ptr<client::ClientInterface> client =
        client::ClientFactory::NewClient();
    client->set_suppress_error_dialog(true);
    if (client->PingServer()) client->Shutdown();
  }
  // 3. The candidate window (and the copy shelf inside it today).
  {
    std::unique_ptr<renderer::RendererClient> renderer =
        renderer::RendererClient::Create();
    renderer->set_suppress_error_dialog(true);
    renderer->Shutdown(true);
  }
  // 4. Other sakiyomi windows (settings, word register, ...): closed like
  //    the person would close them.
  if (!dir.empty()) {
    CloseToolsContext ctx;
    ctx.tool_path = dir + L"\\" + Widen(kMozcTool);
    ctx.self = ::GetCurrentProcessId();
    ::EnumWindows(CloseToolWindow, reinterpret_cast<LPARAM>(&ctx));
    report.closed_tools = ctx.closed;
  }
  // 5. Give them up to 8 seconds to end by themselves.
  const ULONGLONG started = ::GetTickCount64();
  std::vector<RunningProcess> left = ProcessesUnder(dir);
  while (!left.empty() && ::GetTickCount64() - started < 8000) {
    ::Sleep(250);
    left = ProcessesUnder(dir);
  }
  // 6. Whatever is still running is stopped.
  for (const RunningProcess& p : left) {
    HANDLE h = ::OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, p.pid);
    if (h == nullptr) {
      report.detail += " not stopped: " + Ascii(p.name);
      continue;
    }
    ::TerminateProcess(h, 1);
    ::WaitForSingleObject(h, 3000);
    ::CloseHandle(h);
    report.detail += " stopped: " + Ascii(p.name);
  }
  return report;
}

// After the install (or when it did not happen): start the converter, the
// candidate window and the copy shelf again from the (new) install folder,
// the way they start at logon.
void RestartSakiyomiProcesses() {
  Process::SpawnMozcProcess(kMozcBroker, "--mode=prelaunch_processes");
}

bool IsOffline() {
  DWORD flags = 0;
  return !::InternetGetConnectedState(&flags, 0);
}

// Local time minus UTC, in minutes (Japan: +540).
int UtcOffsetMinutes() {
  TIME_ZONE_INFORMATION tz = {};
  const DWORD id = ::GetTimeZoneInformation(&tz);
  LONG bias = tz.Bias;
  if (id == TIME_ZONE_ID_DAYLIGHT) {
    bias += tz.DaylightBias;
  } else if (id == TIME_ZONE_ID_STANDARD) {
    bias += tz.StandardBias;
  }
  return static_cast<int>(-bias);
}

QString Q(const std::string& utf8) { return QString::fromStdString(utf8); }
QString Q(const std::wstring& w) { return QString::fromStdWString(w); }

// The thin progress bar (own paint: no dependency on widget styles).
class ProgressLine : public QWidget {
 public:
  explicit ProgressLine(QWidget* parent) : QWidget(parent) {
    setFixedHeight(6);
  }
  // 0..100, or -1 for "working, length unknown" (a moving block).
  void SetValue(int value) {
    value_ = value;
    update();
  }
  int value() const { return value_; }
  void Tick() {
    phase_ = (phase_ + 3) % 120;
    if (value_ < 0) update();
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    const QRectF r = rect();
    p.setBrush(QColor(0xE3, 0xE8, 0xF4));
    p.drawRoundedRect(r, 3, 3);
    p.setBrush(QColor(0x2F, 0x5B, 0xEA));
    if (value_ >= 0) {
      QRectF fill = r;
      fill.setWidth(r.width() * value_ / 100.0);
      if (fill.width() > 0.5) p.drawRoundedRect(fill, 3, 3);
    } else {
      const double w = r.width() * 0.3;
      const double x = (r.width() + w) * phase_ / 120.0 - w;
      const QRectF block = QRectF(x, 0, w, r.height()).intersected(r);
      if (block.width() > 0.5) p.drawRoundedRect(block, 3, 3);
    }
  }

 private:
  int value_ = 0;
  int phase_ = 0;
};

class UpdateWindow : public QWidget {
 public:
  explicit UpdateWindow(bool runner);
  ~UpdateWindow() override;
  void Start();

 protected:
  void closeEvent(QCloseEvent* event) override;

 private:
  enum class Phase {
    kChecking,
    kAnswer,       // a result is shown, nothing runs
    kDownloading,
    kReady,        // downloaded, waiting for "インストールを始める"
    kPreparing,    // stopping sakiyomi's programs
    kInstalling,   // msiexec runs
  };
  struct Action {
    QString label;
    std::function<void()> run;
    bool primary = false;
  };
  static constexpr int kBarHidden = -2;

  void Show(const QString& title, const QString& body, int bar,
            const std::vector<Action>& actions, const QString& detail,
            bool log_button = false);
  void ShowMessage(const upd::Message& m, const QString& detail,
                   std::function<void()> retry, bool log_button = false);
  void Reposition();

  // Runs `work` on the worker thread. `work` ends with Done(...).
  void Work(std::function<void()> work);
  // From the worker thread: run `next` on the window's thread.
  void Done(std::function<void()> next);
  // From the worker thread: anything else for the window's thread.
  void Post(std::function<void()> f);

  void StartCheck();
  void OnChecked(bool got, const std::string& json, const std::string& detail,
                 bool offline);
  void StartDownload();
  void OnDownloaded(int result, const std::string& detail, bool offline);
  void ShowReady();
  void StartInstall();
  void LaunchInstaller(const StopReport& report);
  void OnInstalled(DWORD code, const std::string& how);
  void SetInstalling(bool on);
  void OpenDownloadPage();
  void Finish();

  const bool runner_;
  Phase phase_ = Phase::kChecking;
  upd::ReleaseInfo info_;
  std::wstring msi_path_;
  std::wstring log_path_;
  bool closed_tools_ = false;
  std::string stop_detail_;
  bool installed_ = false;
  bool finished_ = false;

  std::thread worker_;
  bool busy_ = false;      // the worker runs
  bool closing_ = false;   // closed while the worker runs
  std::atomic<bool> cancel_{false};
  HANDLE running_mutex_ = nullptr;
  HANDLE installing_mutex_ = nullptr;

  QLabel* title_ = nullptr;
  QLabel* body_ = nullptr;
  ProgressLine* bar_ = nullptr;
  QPushButton* detail_toggle_ = nullptr;
  QPlainTextEdit* detail_ = nullptr;
  QPushButton* log_button_ = nullptr;
  QHBoxLayout* buttons_ = nullptr;
  std::vector<QPushButton*> button_widgets_;
  QTimer* ticker_ = nullptr;
  QPoint anchored_at_;
  bool anchored_ = false;
};

UpdateWindow::UpdateWindow(bool runner)
    : QWidget(nullptr, Qt::Window | Qt::WindowStaysOnTopHint |
                           Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                           Qt::WindowCloseButtonHint |
                           Qt::WindowMinimizeButtonHint),
      runner_(runner) {
  setWindowTitle(QString::fromWCharArray(names::kUpdateWindowTitle));
  setObjectName(QStringLiteral("update"));
  setAttribute(Qt::WA_StyledBackground, true);
  setStyleSheet(QStringLiteral(
      "QWidget#update { background:white; }"
      "QLabel#title { color:#1C202C; font-size:15px; font-weight:bold; }"
      "QLabel#body { color:#3A4152; font-size:13px; }"
      "QPushButton { padding:6px 14px; border-radius:6px; font-size:13px; }"
      "QPushButton#primary { background:#2F5BEA; color:white; "
      "font-weight:bold; border:none; }"
      "QPushButton#primary:disabled { background:#9DB0F0; }"
      "QPushButton#toggle { border:none; color:#5A6275; padding:2px 0; "
      "text-align:left; font-size:12px; }"
      "QPlainTextEdit { font-size:11px; color:#3A4152; }"));
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(18, 14, 18, 14);
  layout->setSpacing(8);
  title_ = new QLabel(this);
  title_->setObjectName(QStringLiteral("title"));
  title_->setWordWrap(true);
  body_ = new QLabel(this);
  body_->setObjectName(QStringLiteral("body"));
  body_->setWordWrap(true);
  bar_ = new ProgressLine(this);
  detail_toggle_ = new QPushButton(QStringLiteral("詳しく ▸"), this);
  detail_toggle_->setObjectName(QStringLiteral("toggle"));
  detail_toggle_->setFlat(true);
  detail_ = new QPlainTextEdit(this);
  detail_->setReadOnly(true);
  detail_->setMaximumHeight(90);
  detail_->setVisible(false);
  log_button_ = new QPushButton(QStringLiteral("インストールの記録を開く"), this);
  log_button_->setVisible(false);
  layout->addWidget(title_);
  layout->addWidget(body_);
  layout->addWidget(bar_);
  layout->addWidget(detail_toggle_);
  layout->addWidget(detail_);
  layout->addWidget(log_button_, 0, Qt::AlignLeft);
  buttons_ = new QHBoxLayout();
  buttons_->addStretch(1);
  layout->addLayout(buttons_);
  setFixedWidth(400);

  QObject::connect(detail_toggle_, &QPushButton::clicked, this, [this]() {
    const bool show = !detail_->isVisible();
    detail_->setVisible(show);
    log_button_->setVisible(show && !log_path_.empty() &&
                            ::GetFileAttributesW(log_path_.c_str()) !=
                                INVALID_FILE_ATTRIBUTES &&
                            log_button_->property("wanted").toBool());
    detail_toggle_->setText(show ? QStringLiteral("詳しく ▾")
                                 : QStringLiteral("詳しく ▸"));
    Reposition();
  });
  QObject::connect(log_button_, &QPushButton::clicked, this, [this]() {
    ::ShellExecuteW(nullptr, L"open", L"notepad.exe",
                    (L"\"" + log_path_ + L"\"").c_str(), nullptr,
                    SW_SHOWNORMAL);
  });
  ticker_ = new QTimer(this);
  QObject::connect(ticker_, &QTimer::timeout, this, [this]() {
    if (bar_->isVisible() && bar_->value() < 0) bar_->Tick();
  });
  ticker_->start(40);

  // One update window per logon session.
  running_mutex_ =
      ::CreateMutexW(nullptr, FALSE, names::kUpdateRunningMutexName);
  const std::wstring dir = UpdateDir();
  if (!dir.empty()) {
    msi_path_ = dir + L"sakiyomi.msi";
    log_path_ = dir + L"install.log";
  }
}

UpdateWindow::~UpdateWindow() {
  cancel_ = true;
  if (worker_.joinable()) worker_.join();
  Finish();
}

void UpdateWindow::Work(std::function<void()> work) {
  if (worker_.joinable()) worker_.join();
  busy_ = true;
  worker_ = std::thread(std::move(work));
}

void UpdateWindow::Post(std::function<void()> f) {
  QMetaObject::invokeMethod(this, std::move(f), Qt::QueuedConnection);
}

void UpdateWindow::Done(std::function<void()> next) {
  Post([this, next = std::move(next)]() {
    busy_ = false;
    if (closing_) {
      // Closed while working (the window is already hidden).
      Finish();
      QApplication::quit();
      return;
    }
    next();
  });
}

void UpdateWindow::Reposition() {
  adjustSize();
  QScreen* screen = QGuiApplication::primaryScreen();
  if (screen == nullptr) return;
  // Bottom right, like the other sakiyomi notices; follow the height as long
  // as the person did not move the window.
  // (A few pixels of difference come from the window frame becoming known
  // after the first show; that is not the person moving it.)
  if (anchored_ && (pos() - anchored_at_).manhattanLength() > 40) return;
  const QRect area = screen->availableGeometry();
  const QRect frame = frameGeometry();
  const QPoint target(area.right() - frame.width() - 16,
                      area.bottom() - frame.height() - 16);
  move(target);
  anchored_at_ = pos();
  anchored_ = true;
}

void UpdateWindow::Show(const QString& title, const QString& body, int bar,
                        const std::vector<Action>& actions,
                        const QString& detail, bool log_button) {
  title_->setText(title);
  body_->setText(body);
  body_->setVisible(!body.isEmpty());
  bar_->setVisible(bar != kBarHidden);
  if (bar != kBarHidden) bar_->SetValue(bar);
  detail_->setPlainText(detail);
  detail_toggle_->setVisible(!detail.isEmpty());
  detail_->setVisible(false);
  detail_toggle_->setText(QStringLiteral("詳しく ▸"));
  log_button_->setProperty("wanted", log_button);
  log_button_->setVisible(false);
  for (QPushButton* b : button_widgets_) {
    buttons_->removeWidget(b);
    b->deleteLater();
  }
  button_widgets_.clear();
  for (const Action& a : actions) {
    auto* b = new QPushButton(a.label, this);
    if (a.primary) {
      b->setObjectName(QStringLiteral("primary"));
      b->setDefault(true);
    }
    const std::function<void()> run = a.run;
    QObject::connect(b, &QPushButton::clicked, this, [run]() { run(); });
    buttons_->addWidget(b);
    button_widgets_.push_back(b);
  }
  Reposition();
}

void UpdateWindow::ShowMessage(const upd::Message& m, const QString& detail,
                               std::function<void()> retry, bool log_button) {
  phase_ = Phase::kAnswer;
  std::vector<Action> actions;
  if (m.retry && retry) {
    actions.push_back({QStringLiteral("もう一度試す"), retry, true});
  }
  if (m.browser) {
    actions.push_back(
        {QStringLiteral("ブラウザで開く"), [this]() { OpenDownloadPage(); }});
  }
  actions.push_back({QStringLiteral("閉じる"), [this]() { close(); }});
  Show(Q(m.title), Q(m.body), kBarHidden, actions, detail, log_button);
}

void UpdateWindow::OpenDownloadPage() {
  // The page that GitHub named for the release found just now (it has today's
  // user name in it), else the page under the name that this build knows.
  const std::string page =
      info_.page_url.empty() ? upd::kLatestReleasePageUrl : info_.page_url;
  ::ShellExecuteW(nullptr, L"open", Widen(page).c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
}

void UpdateWindow::Start() {
  show();
  Reposition();
  // The person just asked for this window: it may come to the front once.
  // It is never brought to the front again later.
  raise();
  activateWindow();
  StartCheck();
}

void UpdateWindow::StartCheck() {
  phase_ = Phase::kChecking;
  cancel_ = false;
  Show(QStringLiteral("更新があるか確認しています…"),
       QStringLiteral("送るのは「新しい版はありますか」という問い合わせだけです。"
                      "打った文字は送りません。"),
       -1, {{QStringLiteral("閉じる"), [this]() { close(); }}}, QString());
  Work([this]() {
    std::string json;
    std::string detail;
    HttpHooks hooks;
    hooks.cancel = &cancel_;
    const bool got = HttpGet(
        upd::kLatestReleaseApiUrl, L"Accept: application/vnd.github+json\r\n",
        [&json](const char* data, DWORD size) {
          if (json.size() + size > kMaxJsonBytes) return false;
          json.append(data, size);
          return true;
        },
        &detail, &hooks);
    const bool offline = !got && IsOffline();
    Done([this, got, json, detail, offline]() {
      OnChecked(got, json, detail, offline);
    });
  });
}

void UpdateWindow::OnChecked(bool got, const std::string& json,
                             const std::string& detail, bool offline) {
  upd::ReleaseInfo info;
  if (!got || !upd::ParseLatestRelease(json, &info)) {
    const std::string why = got ? "release data could not be read" : detail;
    ShowMessage(upd::CheckFailedMessage(offline),
                Q(Widen(why) + DetailContext()), [this]() { StartCheck(); });
    return;
  }
  const int offset = UtcOffsetMinutes();
  if (!upd::IsNewer(upd::CurrentBuildId(), info.tag)) {
    phase_ = Phase::kAnswer;
    Show(QStringLiteral("いま入っている版が最新です。"),
         QStringLiteral("今の版：") +
             Q(upd::BuildIdForPeople(upd::CurrentBuildId(), offset)),
         kBarHidden, {{QStringLiteral("閉じる"), [this]() { close(); }, true}},
         QString());
    return;
  }
  if (!upd::IsTrustedRelease(info)) {
    ShowMessage(upd::UntrustedDownloadMessage(),
                Q("download url: " + info.msi_url), nullptr);
    return;
  }
  info_ = info;
  phase_ = Phase::kAnswer;
  Show(QStringLiteral("新しい版があります。"),
       Q(upd::VersionChangeText(upd::CurrentBuildId(), info.tag, offset)) +
           QStringLiteral("\n\n入れるときは、開いている mio の設定画面などを"
                          "いったん閉じます。ふつうは Windows の再起動は要りません。"),
       kBarHidden,
       {{QStringLiteral("ダウンロードして入れる"), [this]() { StartDownload(); },
         true},
        {QStringLiteral("閉じる"), [this]() { close(); }}},
       Q("current " + std::string(upd::CurrentBuildId()) + " / latest " +
         info.tag));
}

void UpdateWindow::SetInstalling(bool on) {
  if (on && installing_mutex_ == nullptr) {
    installing_mutex_ =
        ::CreateMutexW(nullptr, FALSE, names::kUpdateInstallingMutexName);
  } else if (!on && installing_mutex_ != nullptr) {
    ::CloseHandle(installing_mutex_);
    installing_mutex_ = nullptr;
  }
}

// Results of the download (worker → window).
constexpr int kDownloadOk = 0;
constexpr int kDownloadFailed = 1;
constexpr int kDownloadCancelled = 2;
constexpr int kDownloadBadChecksum = 3;

void UpdateWindow::StartDownload() {
  if (msi_path_.empty()) {
    ShowMessage(upd::DownloadFailedMessage(false), QStringLiteral("no temp folder"),
                [this]() { StartDownload(); });
    return;
  }
  phase_ = Phase::kDownloading;
  cancel_ = false;
  SetInstalling(true);
  const uint64_t size = info_.msi_size;
  Show(Q(upd::DownloadProgressText(0, size)),
       QStringLiteral("そのまま、ほかの作業を続けられます。"),
       size > 0 ? 0 : -1,
       {{QStringLiteral("やめる"), [this]() {
          cancel_ = true;
          title_->setText(QStringLiteral("ダウンロードをやめています…"));
        }}},
       QString());
  const upd::ReleaseInfo info = info_;
  const std::wstring file = msi_path_;
  Work([this, info, file]() {
    int result = kDownloadFailed;
    std::string detail;
    HANDLE out = ::CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) {
      detail = Detail("CreateFile", ::GetLastError());
    } else {
      std::atomic<uint64_t> expected{info.msi_size};
      uint64_t total = 0;
      uint64_t shown = 0;
      ULONGLONG last_post = 0;
      const auto report = [&](uint64_t bytes) {
        if (bytes <= shown) return;
        shown = bytes;
        const ULONGLONG now = ::GetTickCount64();
        if (now - last_post < 200) return;
        last_post = now;
        const uint64_t done = shown;
        const uint64_t all = expected.load();
        Post([this, done, all]() {
          if (phase_ != Phase::kDownloading || cancel_) return;
          title_->setText(Q(upd::DownloadProgressText(done, all)));
          bar_->SetValue(upd::DownloadPercent(done, all));
        });
      };
      HttpHooks hooks;
      hooks.cancel = &cancel_;
      hooks.on_length = [&expected](uint64_t length) {
        if (expected.load() == 0) expected = length;
      };
      hooks.on_file_size = report;
      const bool downloaded = HttpGet(
          info.msi_url, L"",
          [&](const char* data, DWORD size) {
            if (cancel_) return false;
            total += size;
            if (total > kMaxMsiBytes) return false;
            DWORD written = 0;
            const bool ok = ::WriteFile(out, data, size, &written, nullptr) != 0 &&
                            written == size;
            report(total);
            return ok;
          },
          &detail, &hooks);
      ::CloseHandle(out);
      if (cancel_) {
        result = kDownloadCancelled;
      } else if (!downloaded || total == 0) {
        result = kDownloadFailed;
        if (downloaded) detail = "empty file";
      } else if (info.msi_size > 0 && total != info.msi_size) {
        result = kDownloadFailed;
        detail = "size " + std::to_string(total) + " / expected " +
                 std::to_string(info.msi_size);
      } else if (!info.msi_sha256.empty()) {
        // When GitHub gave a checksum, it must match.
        std::string actual;
        if (!Sha256OfFile(file, &actual) || actual != info.msi_sha256) {
          result = kDownloadBadChecksum;
          detail = "sha256 " + actual + " / expected " + info.msi_sha256;
        } else {
          result = kDownloadOk;
        }
      } else {
        result = kDownloadOk;
      }
      if (result != kDownloadOk) ::DeleteFileW(file.c_str());
    }
    const bool offline = result == kDownloadFailed && IsOffline();
    Done([this, result, detail, offline]() {
      OnDownloaded(result, detail, offline);
    });
  });
}

void UpdateWindow::OnDownloaded(int result, const std::string& detail,
                                bool offline) {
  if (result == kDownloadOk) {
    ShowReady();
    return;
  }
  SetInstalling(false);
  const auto retry = [this]() { StartDownload(); };
  switch (result) {
    case kDownloadCancelled:
      ShowMessage(upd::DownloadCancelledMessage(), QString(), retry);
      break;
    case kDownloadBadChecksum:
      ShowMessage(upd::ChecksumFailedMessage(), Q(detail), retry);
      break;
    default:
      ShowMessage(upd::DownloadFailedMessage(offline),
                  Q(Widen(detail) + DetailContext()), retry);
      break;
  }
}

void UpdateWindow::ShowReady() {
  phase_ = Phase::kReady;
  SetInstalling(true);
  Show(QStringLiteral("ダウンロードできました。"),
       QStringLiteral("次に Windows の確認画面が出ます。『はい』を押してください。\n"
                      "入れるあいだ、開いている mio の設定画面などはいったん閉じます。"),
       kBarHidden,
       {{QStringLiteral("インストールを始める"), [this]() { StartInstall(); },
         true},
        {QStringLiteral("閉じる"), [this]() { close(); }}},
       QString());
}

void UpdateWindow::StartInstall() {
  if (::GetFileAttributesW(msi_path_.c_str()) == INVALID_FILE_ATTRIBUTES) {
    // The file is gone (for example cleaned by Windows): download again.
    StartDownload();
    return;
  }
  phase_ = Phase::kPreparing;
  Show(QStringLiteral("更新の準備をしています…"),
       QStringLiteral("次に Windows の確認画面が出ます。『はい』を押してください。"),
       -1, {}, QString());
  Work([this]() {
    const StopReport report = StopSakiyomiProcesses();
    Done([this, report]() { LaunchInstaller(report); });
  });
}

void UpdateWindow::LaunchInstaller(const StopReport& report) {
  closed_tools_ = closed_tools_ || report.closed_tools;
  stop_detail_ = report.detail;
  ::DeleteFileW(log_path_.c_str());
  wchar_t system_dir[MAX_PATH] = {};
  ::GetSystemDirectoryW(system_dir, MAX_PATH);
  const std::wstring msiexec = std::wstring(system_dir) + L"\\msiexec.exe";
  // No Windows Installer window (/qn: this window shows the progress), no
  // restart (REBOOT=ReallySuppress), and Restart Manager must not try to
  // close the person's applications (the input method DLL is loaded in all
  // of them; sakiyomi's own programs were stopped above).
  const std::wstring params =
      L"/i \"" + msi_path_ +
      L"\" /qn /norestart REBOOT=ReallySuppress MSIRESTARTMANAGERCONTROL=Disable"
      L" /L*v \"" + log_path_ + L"\"";
  SHELLEXECUTEINFOW sei = {};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
  sei.hwnd = reinterpret_cast<HWND>(winId());
  sei.lpVerb = L"runas";
  sei.lpFile = msiexec.c_str();
  sei.lpParameters = params.c_str();
  sei.nShow = SW_HIDE;
  if (!::ShellExecuteExW(&sei) || sei.hProcess == nullptr) {
    const DWORD error = ::GetLastError();
    const DWORD code = error == ERROR_CANCELLED ? ERROR_CANCELLED
                       : error == 0             ? 1603
                                                : error;
    phase_ = Phase::kInstalling;
    Show(QStringLiteral("元に戻しています…"), QString(), -1, {}, QString());
    Work([this, code]() {
      RestartSakiyomiProcesses();
      Done([this, code]() {
        OnInstalled(code, "ShellExecuteEx runas " + std::to_string(code));
      });
    });
    return;
  }
  phase_ = Phase::kInstalling;
  // The owner's wording: say that sakiyomi is being updated (msiexec runs
  // with /qn, so Windows Installer shows no window of its own).
  Show(QStringLiteral("mio を更新しています…"),
       QStringLiteral("1分ほどで終わります。このまま待ってください。"), -1, {},
       QString());
  const HANDLE process = sei.hProcess;
  Work([this, process]() {
    ::WaitForSingleObject(process, 30 * 60 * 1000);
    DWORD code = 1603;
    if (!::GetExitCodeProcess(process, &code) || code == STILL_ACTIVE) {
      code = 1603;
    }
    ::CloseHandle(process);
    RestartSakiyomiProcesses();
    Done([this, code]() {
      OnInstalled(code, "msiexec exit code " + std::to_string(code));
    });
  });
}

void UpdateWindow::OnInstalled(DWORD code, const std::string& how) {
  SetInstalling(false);
  const upd::InstallOutcome outcome = upd::ClassifyInstallExitCode(code);
  upd::Message m = upd::InstallMessage(outcome);
  if (outcome == upd::InstallOutcome::kDone ||
      outcome == upd::InstallOutcome::kDoneCleanupAtRestart) {
    installed_ = true;
    ::DeleteFileW(msi_path_.c_str());
    ::DeleteFileW(log_path_.c_str());
    phase_ = Phase::kAnswer;
    std::vector<Action> actions;
    QString body = Q(m.body);
    if (closed_tools_) {
      body += QStringLiteral("\n開いていた mio の画面は閉じました。");
      actions.push_back({QStringLiteral("設定を開く"), [this]() {
                           Process::SpawnMozcProcess(kMozcTool,
                                                     "--mode=config_dialog");
                           close();
                         }});
    }
    actions.push_back({QStringLiteral("閉じる"), [this]() { close(); }, true});
    Show(Q(m.title), body, kBarHidden, actions,
         Q(how + (stop_detail_.empty() ? "" : " /" + stop_detail_)));
    return;
  }
  // Not installed. The downloaded file stays until the window closes, so
  // "もう一度試す" goes straight to the install.
  const bool has_log =
      ::GetFileAttributesW(log_path_.c_str()) != INVALID_FILE_ATTRIBUTES;
  std::wstring detail = Widen(how);
  if (has_log) detail += L"\n記録: " + log_path_;
  if (!stop_detail_.empty()) detail += L"\n" + Widen(stop_detail_);
  ShowMessage(m, Q(detail), [this]() { ShowReady(); }, has_log);
}

void UpdateWindow::closeEvent(QCloseEvent* event) {
  // While Windows Installer runs, the window stays (the install cannot be
  // stopped from here, and the result has to be shown).
  if (phase_ == Phase::kPreparing || phase_ == Phase::kInstalling) {
    event->ignore();
    return;
  }
  if (busy_) {
    // Checking or downloading: stop it, hide now, end when the worker ends.
    cancel_ = true;
    closing_ = true;
    hide();
    event->ignore();
    return;
  }
  event->accept();
  Finish();
  QApplication::quit();
}

void UpdateWindow::Finish() {
  if (finished_) return;
  finished_ = true;
  // The downloaded installer is not kept (success or not). The install log
  // is kept only when the install failed (it was deleted on success).
  if (!msi_path_.empty()) ::DeleteFileW(msi_path_.c_str());
  SetInstalling(false);
  if (running_mutex_ != nullptr) {
    ::CloseHandle(running_mutex_);
    running_mutex_ = nullptr;
  }
  if (runner_) {
    // This copy runs from %TEMP%\sakiyomi-update\run and cannot delete its
    // own files: the installed mozc_tool does it once this process ended.
    Process::SpawnMozcProcess(
        kMozcTool, "--mode=update_cleanup --update_wait_pid=" +
                       std::to_string(::GetCurrentProcessId()));
  }
}

// Another update window in this session: bring it to the front.
bool ShowExistingUpdateWindow() {
  HANDLE mutex =
      ::OpenMutexW(SYNCHRONIZE, FALSE, names::kUpdateRunningMutexName);
  if (mutex == nullptr) return false;
  ::CloseHandle(mutex);
  HWND hwnd = ::FindWindowW(nullptr, names::kUpdateWindowTitle);
  if (hwnd != nullptr) {
    if (::IsIconic(hwnd)) ::ShowWindow(hwnd, SW_RESTORE);
    ::SetForegroundWindow(hwnd);
  }
  return true;
}

// mozc_tool.exe and the Qt / C++ runtime files it needs, copied to
// %TEMP%\sakiyomi-update\run, and started from there. Then no file of the
// install folder is in use while Windows Installer replaces them (the update
// window itself would otherwise hold mozc_tool.exe and the Qt DLLs). Returns
// false when this did not work; the caller then shows the window itself.
bool StartRunnerCopy() {
  const std::wstring from = ExeDir();
  const std::wstring base = UpdateDir();
  if (from.empty() || base.empty()) return false;
  const std::wstring run = base + L"run";
  DeleteTree(run);
  ::CreateDirectoryW(run.c_str(), nullptr);
  const std::wstring exe = run + L"\\" + Widen(kMozcTool);
  if (!::CopyFileW((from + L"\\" + Widen(kMozcTool)).c_str(), exe.c_str(),
                   FALSE)) {
    return false;
  }
  const auto copy_matching = [](const std::wstring& src_dir,
                                const std::wstring& dst_dir,
                                const wchar_t* pattern) {
    WIN32_FIND_DATAW data = {};
    HANDLE find =
        ::FindFirstFileW((src_dir + L"\\" + pattern).c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return true;
    bool ok = true;
    do {
      if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      const std::wstring name = data.cFileName;
      if (!::CopyFileW((src_dir + L"\\" + name).c_str(),
                       (dst_dir + L"\\" + name).c_str(), FALSE)) {
        ok = false;
      }
    } while (::FindNextFileW(find, &data));
    ::FindClose(find);
    return ok;
  };
  bool ok = copy_matching(from, run, L"Qt*.dll") &&
            copy_matching(from, run, L"msvcp140*.dll") &&
            copy_matching(from, run, L"vcruntime140*.dll");
  for (const wchar_t* plugin_dir : {L"platforms", L"styles"}) {
    const std::wstring src = from + L"\\" + plugin_dir;
    if (::GetFileAttributesW(src.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
    const std::wstring dst = run + L"\\" + plugin_dir;
    ::CreateDirectoryW(dst.c_str(), nullptr);
    ok = copy_matching(src, dst, L"*.dll") && ok;
  }
  if (!ok) {
    DeleteTree(run);
    return false;
  }
  std::wstring cmd = L"\"" + exe + L"\" --mode=update_check --update_runner";
  std::vector<wchar_t> mutable_cmd(cmd.begin(), cmd.end());
  mutable_cmd.push_back(L'\0');
  STARTUPINFOW si = {};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi = {};
  // A missing DLL must end the copy quietly (then this process shows the
  // window), not show a Windows error box.
  const UINT old_mode =
      ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
  const BOOL created =
      ::CreateProcessW(exe.c_str(), mutable_cmd.data(), nullptr, nullptr,
                       FALSE, 0, nullptr, run.c_str(), &si, &pi);
  ::SetErrorMode(old_mode);
  if (!created) {
    DeleteTree(run);
    return false;
  }
  ::AllowSetForegroundWindow(pi.dwProcessId);
  ::CloseHandle(pi.hThread);
  // Wait until the copy shows its window (it then holds the running mutex).
  bool started = false;
  const ULONGLONG begin = ::GetTickCount64();
  while (::GetTickCount64() - begin < 30000) {
    HANDLE mutex =
        ::OpenMutexW(SYNCHRONIZE, FALSE, names::kUpdateRunningMutexName);
    if (mutex != nullptr) {
      ::CloseHandle(mutex);
      started = true;
      break;
    }
    if (::WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0) break;
  }
  if (!started &&
      ::WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
    started = true;  // still starting (slow PC): it will show the window
  }
  ::CloseHandle(pi.hProcess);
  return started;
}

}  // namespace

int RunUpdateCheck(int argc, char* argv[]) {
  const bool runner = absl::GetFlag(FLAGS_update_runner);
  if (runner) {
    // Started by StartRunnerCopy with error boxes switched off; back to the
    // normal behaviour for this process.
    ::SetErrorMode(0);
  }
  if (ShowExistingUpdateWindow()) return 0;
  // Two quick presses: only the first one starts a window.
  HANDLE starting = nullptr;
  if (!runner) {
    starting = ::CreateMutexW(nullptr, FALSE, L"Local\\SakiyomiUpdateStarting");
    if (starting != nullptr && ::GetLastError() == ERROR_ALREADY_EXISTS) {
      ::CloseHandle(starting);
      return 0;
    }
    if (StartRunnerCopy()) {
      if (starting != nullptr) ::CloseHandle(starting);
      return 0;
    }
  }
  // The copy could not be started: show the window from here. The install
  // then replaces this program's files while they are in use, which works
  // but may leave old files for the next restart (msiexec answers 3010).
  auto app = GuiUtil::InitQt(argc, argv);
  app->setQuitOnLastWindowClosed(false);
  UpdateWindow window(runner);
  window.Start();
  // The window holds the running mutex now.
  if (starting != nullptr) ::CloseHandle(starting);
  app->exec();
  return 0;
}

int RunUpdateCleanup() {
  const int pid = absl::GetFlag(FLAGS_update_wait_pid);
  if (pid > 0) {
    HANDLE process =
        ::OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (process != nullptr) {
      ::WaitForSingleObject(process, 60000);
      ::CloseHandle(process);
    }
  }
  // A new update started meanwhile: leave its files alone.
  HANDLE mutex =
      ::OpenMutexW(SYNCHRONIZE, FALSE, names::kUpdateRunningMutexName);
  if (mutex != nullptr) {
    ::CloseHandle(mutex);
    return 0;
  }
  const std::wstring dir = UpdateDir();
  if (dir.empty()) return 0;
  DeleteTree(dir + L"run");
  ::DeleteFileW((dir + L"sakiyomi.msi").c_str());
  // Removed only when empty (a failed install keeps install.log).
  ::RemoveDirectoryW(TrimSlash(dir).c_str());
  return 0;
}

// sakiyomi small AI: the "download the model" button. Asks first (size and
// source are shown), downloads to a .part file, checks size and SHA-256, and
// only then gives it its final name.
int RunSmallLmDownload() {
  namespace sm = ::mozc::small_lm_model;
  if (sm::Present()) {
    Say(L"小さなAIのモデルはすでに入っています。");
    return 0;
  }
  const int answer = ::MessageBoxW(
      nullptr,
      L"小さなAI（次の言葉の予測を良くする）のモデルをダウンロードします。\n\n"
      L"・大きさ: 約103MB\n"
      L"・入手先: GitHub（mio のページ）の small-lm-v1\n"
      L"  （llm-jp-3-150m, Apache-2.0）\n"
      L"・送るのは「ダウンロードしたい」という要求だけです。入力した文字は送りません。\n\n"
      L"ダウンロードしますか？",
      L"mio", MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND | MB_TOPMOST);
  if (answer != IDYES) return 0;

  mozc::FileUtil::CreateDirectory(sm::Directory()).IgnoreError();
  const std::wstring final_path = Widen(sm::Path());
  const std::wstring part_path = final_path + L".part";
  HANDLE out = ::CreateFileW(part_path.c_str(), GENERIC_WRITE, 0, nullptr,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (out == INVALID_HANDLE_VALUE) {
    Say(L"ダウンロードできませんでした。", MB_ICONWARNING);
    return 0;
  }
  // GitHub release downloads can take a while; the idle timeouts of HttpGet
  // still apply to each read.
  uint64_t total = 0;
  std::string detail;
  const bool downloaded = HttpGet(
      sm::kUrl, L"",
      [&](const char* data, DWORD size) {
        total += size;
        if (total > static_cast<uint64_t>(sm::kBytes)) return false;
        DWORD written = 0;
        return ::WriteFile(out, data, size, &written, nullptr) != 0 &&
               written == size;
      },
      &detail);
  ::CloseHandle(out);
  if (!downloaded || total != static_cast<uint64_t>(sm::kBytes)) {
    ::DeleteFileW(part_path.c_str());
    if (downloaded) detail = "size " + std::to_string(total);
    SayFailure(std::wstring(L"ダウンロードできませんでした。\n\n"
                            L"ネットワークを確認して、もう一度試してください。") +
                   DetailLine(detail),
               sm::kReleasePageUrl);
    return 0;
  }
  std::string actual;
  if (!Sha256OfFile(part_path, &actual) || actual != sm::kSha256) {
    ::DeleteFileW(part_path.c_str());
    Say(L"ダウンロードしたファイルを確認できませんでした。使わずに消しました。",
        MB_ICONWARNING);
    return 0;
  }
  if (!::MoveFileExW(part_path.c_str(), final_path.c_str(),
                     MOVEFILE_REPLACE_EXISTING)) {
    ::DeleteFileW(part_path.c_str());
    Say(L"保存できませんでした。", MB_ICONWARNING);
    return 0;
  }
  Say(L"ダウンロードできました。\n設定の「小さなAI」をオンにすると使われます。");
  return 0;
}

// sakiyomi small AI: the tray / language bar item. Switches the setting. When
// it is turned on and the model is missing, the download is offered first.
int RunSmallLmToggle() {
  namespace sm = ::mozc::small_lm_model;
  std::unique_ptr<mozc::client::ClientInterface> client =
      mozc::client::ClientFactory::NewClient();
  mozc::config::Config config;
  if (!client->CheckVersionOrRestartServer() || !client->GetConfig(&config)) {
    Say(L"設定を読めませんでした。", MB_ICONWARNING);
    return 0;
  }
  const mozc::config::Config before = config;
  const bool turn_on = !config.run_with_you_small_lm();
  if (turn_on && !sm::Present()) {
    RunSmallLmDownload();
    if (!sm::Present()) return 0;
  }
  config.set_run_with_you_small_lm(turn_on);
  mozc::config::Config committed;
  const auto result = client->CompareAndSetConfig(before, config, &committed);
  if (result != mozc::commands::Output::CONFIG_UPDATE_SUCCESS &&
      result != mozc::commands::Output::CONFIG_UPDATE_UNKNOWN) {
    Say(L"設定を保存できませんでした。", MB_ICONWARNING);
    return 0;
  }
  Say(turn_on ? L"小さなAIをオンにしました。\nこのPCで遅いと自動で止まります。"
              : L"小さなAIをオフにしました。");
  return 0;
}

// sakiyomi 標準変換: the language bar item. Switches the setting
// and says what it did. The other settings are not changed, so the sakiyomi
// features come back as they were when the mode is turned off.
int RunPlainModeToggle() {
  std::unique_ptr<mozc::client::ClientInterface> client =
      mozc::client::ClientFactory::NewClient();
  mozc::config::Config config;
  if (!client->CheckVersionOrRestartServer() || !client->GetConfig(&config)) {
    Say(L"設定を読めませんでした。", MB_ICONWARNING);
    return 0;
  }
  const mozc::config::Config before = config;
  const bool turn_on = !config.run_with_you_plain_mode();
  config.set_run_with_you_plain_mode(turn_on);
  mozc::config::Config committed;
  const auto result = client->CompareAndSetConfig(before, config, &committed);
  if (result != mozc::commands::Output::CONFIG_UPDATE_SUCCESS &&
      result != mozc::commands::Output::CONFIG_UPDATE_UNKNOWN) {
    Say(L"設定を保存できませんでした。", MB_ICONWARNING);
    return 0;
  }
  Say(turn_on
          ? L"標準変換にしました。\n"
            L"変換は Space だけで、mio の予測、グレーの文字、Zenz、"
            L"前に打った文の候補は出ません。\n"
            L"もう一度選ぶと元に戻ります。\n"
            L"英数キー（Caps Lock）や変換キーでも、"
            L"あ → A → 標準変換 の順に切り替えられます。"
          : L"標準変換を終わりにしました。\n"
            L"mio の機能は前の設定のとおりに戻っています。");
  return 0;
}

}  // namespace mozc::gui

#else  // _WIN32

namespace mozc::gui {
int RunUpdateCheck(int /*argc*/, char* /*argv*/[]) { return 1; }
int RunUpdateCleanup() { return 1; }
int RunSmallLmDownload() { return 1; }
int RunSmallLmToggle() { return 1; }
int RunPlainModeToggle() { return 1; }
}  // namespace mozc::gui

#endif  // _WIN32
