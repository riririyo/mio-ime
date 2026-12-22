#include "session/typing_history_crypto.h"
#include <cstdio>
namespace mozc::session { bool SealTypingHistory(absl::string_view p,std::string*s){*s=std::string(p);return true;} bool OpenTypingHistory(absl::string_view s,std::string*p){*p=std::string(s);return true;} void SecureDeleteFile(const std::string&p){remove(p.c_str());} }
