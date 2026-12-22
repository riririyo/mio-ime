#pragma once
#include <string>
#include <cstdlib>
namespace mozc { struct SystemUtil { static std::string GetUserProfileDirectory(){ const char*p=getenv("MIO_PROFILE"); return p?p:"/tmp/mio-profile";} }; }
