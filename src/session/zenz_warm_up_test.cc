#include "session/zenz_warm_up.h"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "absl/time/time.h"
#include "protocol/config.pb.h"
#include "session/zenz_client_factory.h"
#include "session/zenz_live_corrector.h"
#include "testing/gunit.h"
#include "zenz/zenz_score_prompt.h"

namespace mozc {
namespace session {
namespace {

struct Asked {
  std::mutex mu;
  std::condition_variable cv;
  std::vector<ZenzLiveRequest> requests;

  size_t WaitFor(size_t n) {
    std::unique_lock<std::mutex> lock(mu);
    cv.wait_for(lock, std::chrono::seconds(10),
                [&] { return requests.size() >= n; });
    return requests.size();
  }
};

class FakeClient : public ZenzClient {
 public:
  explicit FakeClient(Asked* asked) : asked_(asked) {}
  bool IsAvailable() const override { return true; }
  ZenzLiveResponse Convert(const ZenzLiveRequest& request) override {
    std::lock_guard<std::mutex> lock(asked_->mu);
    asked_->requests.push_back(request);
    asked_->cv.notify_all();
    return ZenzLiveResponse();
  }

 private:
  Asked* asked_;
};

class ZenzWarmUpTest : public ::testing::Test {
 protected:
  void SetUp() override {
    SetZenzClientFactoryOverrideForTesting(
        [this] { return std::make_unique<FakeClient>(&asked_); });
    config_.set_use_zenz_live_correction(true);
  }
  void TearDown() override { SetZenzClientFactoryOverrideForTesting({}); }

  Asked asked_;
  config::Config config_;
  const absl::Time start_ = absl::FromUnixSeconds(1700000000);
};

TEST_F(ZenzWarmUpTest, AsksAtOnceAndAgainOnlyAfterAPause) {
  ZenzWarmUp warm_up;
  EXPECT_TRUE(warm_up.Touch(config_, start_));
  ASSERT_EQ(asked_.WaitFor(1), 1);
  std::vector<zenz::ZenzScoreItem> items;
  EXPECT_TRUE(zenz::ParseZenzScorePrompt(asked_.requests[0].prompt, &items));

  // Typing without a pause: no more questions, however long it goes on.
  for (int minute = 1; minute <= 20; ++minute) {
    EXPECT_FALSE(warm_up.Touch(config_, start_ + absl::Minutes(minute)));
  }
  EXPECT_TRUE(warm_up.Touch(config_, start_ + absl::Minutes(25)));
  EXPECT_EQ(asked_.WaitFor(2), 2);
}

TEST_F(ZenzWarmUpTest, NothingStartsWithZenzOff) {
  config_.set_use_zenz_live_correction(false);
  ZenzWarmUp warm_up;
  EXPECT_FALSE(warm_up.Touch(config_, start_));
  // Switched on later: right away.
  config_.set_use_zenz_live_correction(true);
  EXPECT_TRUE(warm_up.Touch(config_, start_ + absl::Seconds(1)));
  EXPECT_EQ(asked_.WaitFor(1), 1);
}

TEST_F(ZenzWarmUpTest, AsksWhenTheClockWasPutBack) {
  ZenzWarmUp warm_up;
  EXPECT_TRUE(warm_up.Touch(config_, start_));
  EXPECT_TRUE(warm_up.Touch(config_, start_ - absl::Hours(1)));
}

}  // namespace
}  // namespace session
}  // namespace mozc
