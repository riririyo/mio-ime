#pragma once
#include <string>
#include <cstdint>
#include <cstdlib>
namespace mozc::config { struct Config { bool th=true; uint32_t m=getenv("MIO_MINUTES")?atoi(getenv("MIO_MINUTES")):1440; std::string ex="keepass.exe";
 bool rec=true; bool run_with_you_monthly_recap()const{return rec;}
 bool run_with_you_typing_history()const{return th;} void set_run_with_you_typing_history(bool b){th=b;}
 uint32_t run_with_you_typing_history_minutes()const{return m;}
 const std::string& run_with_you_typing_history_exclude_apps()const{return ex;} void set_run_with_you_typing_history_exclude_apps(const std::string&s){ex=s;} }; }
