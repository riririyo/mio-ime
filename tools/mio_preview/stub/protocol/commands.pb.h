#pragma once
#include <cstdint>
namespace mozc::commands { struct SessionCommand { enum T{RECORD_TYPING_HISTORY}; void set_type(T){} void set_monthly_recap_clear(bool){} void set_typing_history_delete_start_ms(int64_t){} void set_typing_history_clear(bool){} };
struct Output { enum R{CONFIG_UPDATE_SUCCESS,CONFIG_UPDATE_UNKNOWN,CONFIG_UPDATE_CONFLICT}; }; }
