// Copyright 2026 Run with you contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//     * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//     * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//     * Neither the name of Google Inc. nor the names of its
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


#include "prediction/topic_clusters.h"

#include "testing/gunit.h"

namespace mozc::prediction {
namespace {

TEST(TopicClustersTest, TableIsLoadedAndSorted) {
  EXPECT_GT(TopicClusters::Size(), 50000u);
  EXPECT_GE(TopicClusters::Lookup("新幹線").fine, 0);
  EXPECT_EQ(TopicClusters::Lookup("ぜったいにないことば").fine, -1);
}

TEST(TopicClustersTest, SameTopicHomophoneGetsABonus) {
  // 汽車 is about trains like 新幹線; 記者 is about news.
  const TopicEvidence trains = TopicClusters::BuildEvidence({{"新幹線", 1.0}});
  EXPECT_GT(TopicClusters::Bonus("汽車", trains), 2316);
  EXPECT_EQ(TopicClusters::Bonus("記者", trains), 0);
  // Old topic: nothing.
  const TopicEvidence old = TopicClusters::BuildEvidence({{"新幹線", 0.3}});
  EXPECT_EQ(TopicClusters::Bonus("汽車", old), 0);
  // The exact case: 文量 shares 文 with 文章.
  const TopicEvidence text = TopicClusters::BuildEvidence({{"文章", 1.0}});
  EXPECT_GT(TopicClusters::Bonus("文量", text), 2316);
  EXPECT_EQ(TopicClusters::Bonus("分量", text), 0);
}

TEST(TopicClustersTest, OrdinaryWordsAreNotReplaced) {
  // Real cases: typed one after the other, 近く became 知覚, 今 居間, 雪 行き.
  const TopicEvidence evidence = TopicClusters::BuildEvidence(
      {{"感覚", 1.0}, {"時間", 1.0}, {"銀行", 1.0}, {"変更", 1.0},
       {"変換", 1.0}, {"文章", 1.0}});
  EXPECT_EQ(TopicClusters::Bonus("知覚", evidence, "近く"), 0);
  EXPECT_EQ(TopicClusters::Bonus("居間", evidence, "今"), 0);
  EXPECT_EQ(TopicClusters::Bonus("行き", evidence, "雪"), 0);
  // 変事 starts like 変更, but 返事 is a very common word.
  EXPECT_EQ(TopicClusters::Bonus("変事", evidence, "返事", 4331), 0);
  EXPECT_GT(TopicClusters::Bonus("文量", evidence, "分量", 4974), 2316);
}

TEST(TopicClustersTest, OneWordAmongManyIsNoTopic) {
  std::vector<std::pair<std::string, double>> words = {{"新幹線", 1.0}};
  EXPECT_GT(TopicClusters::Bonus("汽車", TopicClusters::BuildEvidence(words)),
            0);
  for (const char* word : {"会議", "資料", "天気", "財布", "映画", "病院",
                           "領収書", "画面"}) {
    words.push_back({word, 1.0});
  }
  EXPECT_EQ(TopicClusters::Bonus("汽車", TopicClusters::BuildEvidence(words)),
            0);
}

}  // namespace
}  // namespace mozc::prediction
