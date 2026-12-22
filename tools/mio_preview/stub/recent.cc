#include "prediction/recent_typed_text.h"
namespace mozc::prediction { RecentTypedText& RecentTypedText::Global(){ static RecentTypedText*t=new RecentTypedText(); return *t;} void RecentTypedText::Disable(){} void RecentTypedText::Replace(std::vector<Piece>,int64_t){} void RecentTypedText::SetExcludedApps(absl::string_view,ExcludeMatcher){} }
