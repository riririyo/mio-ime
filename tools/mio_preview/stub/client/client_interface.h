#pragma once
#include <cstdlib>
#include <memory>
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
namespace mozc::client { struct ClientInterface { config::Config c; ClientInterface(){ if(getenv("MIO_OFF")) c.th=c.rec=false; }
 bool GetConfig(config::Config*o){*o=c;return true;} commands::Output::R CompareAndSetConfig(const config::Config&,const config::Config&n,config::Config*o){c=n;*o=n;return commands::Output::CONFIG_UPDATE_SUCCESS;}
 bool SendCommand(const commands::SessionCommand&,commands::Output*){return false;} bool CheckVersionOrRestartServer(){return true;} };
struct ClientFactory{ static std::unique_ptr<ClientInterface> NewClient(){return std::make_unique<ClientInterface>();} }; }
