#pragma once
#include <string>
#include <fstream>
#include <sstream>
#include <cstdio>
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
namespace mozc { struct FileUtil {
 static absl::StatusOr<std::string> GetContents(const std::string&p){ std::ifstream f(p,std::ios::binary); if(!f) return absl::NotFoundError("x"); std::stringstream s; s<<f.rdbuf(); return s.str(); }
 static absl::Status SetContents(const std::string&p,absl::string_view c){ std::ofstream f(p,std::ios::binary); f<<c; return absl::OkStatus(); }
 static absl::Status AtomicRename(const std::string&a,const std::string&b){ rename(a.c_str(),b.c_str()); return absl::OkStatus(); }
 static absl::Status UnlinkIfExists(const std::string&p){ remove(p.c_str()); return absl::OkStatus(); }
 static absl::Status FileExists(const std::string&p){ std::ifstream f(p); return f?absl::OkStatus():absl::NotFoundError("x"); }
 static std::string JoinPath(absl::string_view a,absl::string_view b){ return std::string(a)+"/"+std::string(b);} }; }
