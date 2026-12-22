#pragma once
#include "absl/strings/string_view.h"
namespace mozc { struct Util { static size_t CharsLen(absl::string_view s){ size_t n=0; for(unsigned char c:s) if((c&0xC0)!=0x80)++n; return n;} }; }
