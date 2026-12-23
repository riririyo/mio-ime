#include "session/zenz_warm_up.h"

#include <memory>
#include <utility>

#include "absl/time/time.h"
#include "protocol/config.pb.h"
#include "session/zenz_client_factory.h"
#include "session/zenz_live_corrector.h"
#include "zenz/zenz_score_prompt.h"

namespace mozc {
namespace session {
namespace {

constexpr absl::Duration kIdle = absl::Minutes(5);
// Shorter than the time the client gives a whole exchange (3500 msec).
constexpr uint32_t kTimeoutMsec = 3000;

}  // namespace

bool ZenzWarmUp::Touch(const config::Config& config, absl::Time now) {
  if (!config.use_zenz_live_correction()) return false;
  // Also when the clock was put back.
  const bool idle = now < last_ || now - last_ >= kIdle;
  last_ = now;
  if (!idle) return false;

  ZenzLiveRequest request;
  request.prompt = zenz::BuildZenzScorePrompt({{"", "テスト"}});
  request.generation = ++generation_;
  request.pipe_name = config.zenz_live_correction_pipe_name();
  request.timeout_msec = kTimeoutMsec;
  request.max_output_chars = 256;
  request.issued_at = now;
  if (corrector_ == nullptr) {
    corrector_ = std::make_unique<ZenzLiveCorrector>(CreateZenzClient());
  }
  corrector_->Submit(std::move(request));
  return true;
}

}  // namespace session
}  // namespace mozc
