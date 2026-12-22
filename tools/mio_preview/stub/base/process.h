#pragma once
#include <string>
namespace mozc { struct Process { static bool SpawnMozcProcess(const std::string&,const std::string&){return true;} static bool OpenBrowser(const std::string&){return true;} }; }
