// Gets Zenz ready before it is needed. The scorer used to be started by the
// first text typed after Windows had started (or after an update): loading the
// model took longer than that text, so its slips were not put right (0 of 15
// tries on a test Windows, all of the next 30).
#ifndef MOZC_SESSION_ZENZ_WARM_UP_H_
#define MOZC_SESSION_ZENZ_WARM_UP_H_

#include <cstdint>
#include <memory>

#include "absl/time/time.h"
#include "protocol/config.pb.h"
#include "session/zenz_live_corrector.h"

namespace mozc {
namespace session {

class ZenzWarmUp {
 public:
  ZenzWarmUp() = default;
  ZenzWarmUp(const ZenzWarmUp&) = delete;
  ZenzWarmUp& operator=(const ZenzWarmUp&) = delete;

  // Asks Zenz a fixed question, nothing of the user's, when Zenz is switched
  // on and Touch() was not called for a while: the scorer starts if it is not
  // running, and a model that Windows has moved out of memory comes back.
  // Returns at once; the answer is not looked at. True when it asked.
  bool Touch(const config::Config& config, absl::Time now);

 private:
  std::unique_ptr<ZenzLiveCorrector> corrector_;
  absl::Time last_ = absl::InfinitePast();
  uint32_t generation_ = 0;
};

}  // namespace session
}  // namespace mozc

#endif  // MOZC_SESSION_ZENZ_WARM_UP_H_
