#pragma once
#include <iostream>
#include <cstdlib>
struct ShimLog { bool die=false; std::ostream& s(){return std::cerr;} ~ShimLog(){ std::cerr<<"\n"; if(die) abort(); } template<class T> ShimLog& operator<<(const T&t){std::cerr<<t;return *this;} };
#define SHIM_INFO false
#define SHIM_WARNING false
#define SHIM_ERROR false
#define SHIM_FATAL true
#define SHIM_DFATAL false
#define LOG(x) ShimLog{SHIM_##x}
#define LOG_IF(x,c) if(c) ShimLog{SHIM_##x}
#define VLOG(x) if(false) ShimLog{}
#define DLOG(x) if(false) ShimLog{}
