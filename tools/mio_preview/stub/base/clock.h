#pragma once
#include "absl/time/clock.h"
#include "absl/time/time.h"
namespace mozc { struct Clock { static absl::TimeZone GetTimeZone(){ return absl::FixedTimeZone(9*3600);} static absl::Time GetAbslTime(){return absl::Now();} }; }
