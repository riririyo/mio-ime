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

#include "rewriter/preferred_conversion.h"

#include <string>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "converter/attribute.h"
#include "converter/candidate.h"
#include "converter/segments.h"
#include "request/conversion_request.h"
#include "testing/gunit.h"

namespace mozc {
namespace {

void Add(Segments* segments, absl::string_view key,
         const std::vector<std::string>& values) {
  Segment* segment = segments->add_segment();
  segment->set_key(key);
  for (const std::string& value : values) {
    converter::Candidate* c = segment->add_candidate();
    c->key = std::string(key);
    c->content_key = c->key;
    c->value = value;
    c->content_value = value;
  }
}

Segments Sentence() {
  Segments segments;
  Add(&segments, "きしゃが", {"記者が", "汽車が"});
  Add(&segments, "きしゃで", {"汽車で", "記者で"});
  Add(&segments, "きしゃした", {"記者した", "帰社した"});
  return segments;
}

TEST(PreferredConversionTest, Align) {
  const auto places = AlignPreferred(Sentence(), "汽車が汽車で帰社した");
  ASSERT_EQ(places.size(), 3);
  EXPECT_EQ(places[0].value, "汽車が");
  EXPECT_EQ(places[2].value, "帰社した");
}

TEST(PreferredConversionTest, AlignWithAGap) {
  // きしゃで is no candidate as 喜捨で.
  auto places = AlignPreferred(Sentence(), "記者が喜捨で帰社した");
  ASSERT_EQ(places.size(), 3);
  EXPECT_EQ(places[1].segment, 1);
  EXPECT_EQ(places[1].count, 1);
  EXPECT_EQ(places[1].value, "喜捨で");
  EXPECT_TRUE(AlignPreferred(Sentence(), "").empty());
}

TEST(PreferredConversionTest, Apply) {
  const ConversionRequest request =
      ConversionRequestBuilder()
          .SetOptions({.request_type = ConversionRequest::CONVERSION})
          .Build();
  Segments segments = Sentence();
  // The user chose this one before.
  segments.mutable_conversion_segment(0)->mutable_candidate(0)->attributes |=
      converter::Attribute::USER_SEGMENT_HISTORY_REWRITER;
  EXPECT_FALSE(ApplyPreferred(request, &segments));  // nothing set
  PreferredConversion::Set("きしゃがきしゃできしゃした",
                           "汽車が喜捨で帰社した");
  EXPECT_TRUE(ApplyPreferred(request, &segments));
  EXPECT_EQ(segments.conversion_segment(0).candidate(0).value, "記者が");
  EXPECT_EQ(segments.conversion_segment(1).candidate(0).value, "喜捨で");
  EXPECT_EQ(segments.conversion_segment(1).candidate(1).value, "汽車で");
  EXPECT_EQ(segments.conversion_segment(2).candidate(0).value, "帰社した");
  PreferredConversion::Clear();
  EXPECT_EQ(PreferredConversion::Get("きしゃがきしゃできしゃした"), "");
}

// What is on the screen stays, also where something else was chosen before.
TEST(PreferredConversionTest, ShownBeforeAnEarlierChoice) {
  const ConversionRequest request =
      ConversionRequestBuilder()
          .SetOptions({.request_type = ConversionRequest::CONVERSION})
          .Build();
  Segments segments = Sentence();
  segments.mutable_conversion_segment(0)->mutable_candidate(0)->attributes |=
      converter::Attribute::USER_SEGMENT_HISTORY_REWRITER;
  const std::string key = "きしゃがきしゃできしゃした";
  PreferredConversion::Set(key, "汽車が汽車で帰社した");
  EXPECT_FALSE(ApplyPreferred(request, &segments, /*shown_only=*/true));
  PreferredConversion::Set(key, "汽車が汽車で帰社した", /*shown=*/true);
  EXPECT_TRUE(ApplyPreferred(request, &segments, /*shown_only=*/true));
  EXPECT_EQ(segments.conversion_segment(0).candidate(0).value, "汽車が");
  EXPECT_EQ(segments.conversion_segment(2).candidate(0).value, "帰社した");
  PreferredConversion::Clear();
  EXPECT_FALSE(PreferredConversion::IsShown());
}

}  // namespace
}  // namespace mozc
