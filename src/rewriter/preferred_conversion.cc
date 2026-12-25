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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>  // NOLINT
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "base/util.h"
#include "converter/attribute.h"
#include "converter/candidate.h"
#include "converter/segments.h"
#include "request/conversion_request.h"
#include "rewriter/rewriter_interface.h"

namespace mozc {
namespace {

struct State {
  std::mutex mutex;
  std::string key;
  std::string value;
  bool shown = false;
};
State& GetState() {
  static State* state = new State();
  return *state;
}

std::string KeyOf(const Segments& segments) {
  std::string key;
  for (const Segment& segment : segments.conversion_segments()) {
    absl::StrAppend(&key, segment.key());
  }
  return key;
}

// The ends (byte offsets in `text`) a segment that starts at `begin` can have.
template <typename Add>
void ForEachEnd(const Segment& segment, absl::string_view text, size_t begin,
                Add add) {
  const absl::string_view rest = text.substr(begin);
  const auto offer = [&](absl::string_view value) {
    if (!value.empty() && rest.starts_with(value)) add(begin + value.size());
  };
  for (size_t i = 0; i < segment.candidates_size(); ++i) {
    offer(segment.candidate(i).value);
  }
  offer(segment.key());
}

}  // namespace

// static
void PreferredConversion::Set(absl::string_view key, absl::string_view value,
                              bool shown) {
  State& state = GetState();
  std::lock_guard<std::mutex> lock(state.mutex);
  state.key = std::string(key);
  state.value = std::string(value);
  state.shown = shown;
}

// static
bool PreferredConversion::IsShown() {
  State& state = GetState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.shown;
}

// static
void PreferredConversion::Clear() { Set("", ""); }

// static
std::string PreferredConversion::Get(absl::string_view key) {
  State& state = GetState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return !key.empty() && state.key == key ? state.value : "";
}

std::vector<PreferredPlace> AlignPreferred(const Segments& segments,
                                           absl::string_view value) {
  const size_t n = segments.conversion_segments_size();
  if (n == 0 || value.empty()) return {};
  // before[i]: where segment i can begin; after[i]: where it can begin so that
  // the rest fits too.
  std::vector<std::set<size_t>> before(n + 1), after(n + 1);
  before[0].insert(0);
  for (size_t i = 0; i < n; ++i) {
    for (const size_t begin : before[i]) {
      ForEachEnd(segments.conversion_segment(i), value, begin,
                 [&](size_t end) { before[i + 1].insert(end); });
    }
  }
  after[n].insert(value.size());
  for (size_t i = n; i-- > 0;) {
    for (size_t begin = 0; begin < value.size(); ++begin) {
      if ((static_cast<unsigned char>(value[begin]) & 0xC0) == 0x80) continue;
      ForEachEnd(segments.conversion_segment(i), value, begin,
                 [&](size_t end) {
                   if (after[i + 1].count(end) > 0) after[i].insert(begin);
                 });
    }
  }
  std::vector<PreferredPlace> places;
  // Segments [first, last) whose text `value[begin, end)` is no candidate.
  size_t first = n, last = n, gap_begin = 0, gap_end = 0;
  if (after[0].count(0) == 0) {
    size_t best = n + 1;
    for (size_t i = 0; i <= n; ++i) {
      if (before[i].empty()) break;
      for (size_t j = i + 1; j <= n && j - i < best; ++j) {
        for (const size_t begin : before[i]) {
          const auto end = after[j].upper_bound(begin);
          if (end == after[j].end()) continue;
          best = j - i;
          first = i;
          last = j;
          gap_begin = begin;
          gap_end = *end;
          break;
        }
      }
    }
    if (best > n) return {};
  }
  // Walk back from the gap to the start, then from the gap to the end.
  size_t at = 0;
  std::vector<std::string> head(first == n ? 0 : first);
  size_t end = gap_begin;
  for (size_t i = head.size(); i-- > 0;) {
    bool found = false;
    for (const size_t begin : before[i]) {
      ForEachEnd(segments.conversion_segment(i), value, begin, [&](size_t e) {
        if (!found && e == end) {
          head[i] = std::string(value.substr(begin, end - begin));
          found = true;
        }
      });
      if (found) {
        end = begin;
        break;
      }
    }
    if (!found) return {};
  }
  for (size_t i = 0; i < head.size(); ++i) {
    places.push_back({i, 1, std::move(head[i])});
  }
  size_t next = 0;
  if (first != n) {
    places.push_back({first, last - first,
                      std::string(value.substr(gap_begin, gap_end - gap_begin))});
    next = last;
    at = gap_end;
  }
  for (size_t i = next; i < n; ++i) {
    size_t chosen = 0;
    ForEachEnd(segments.conversion_segment(i), value, at, [&](size_t e) {
      if (chosen == 0 && after[i + 1].count(e) > 0) chosen = e;
    });
    if (chosen == 0) return {};
    places.push_back({i, 1, std::string(value.substr(at, chosen - at))});
    at = chosen;
  }
  return places;
}

std::optional<RewriterInterface::ResizeSegmentsRequest> ResizeForPreferred(
    const ConversionRequest& request, const Segments& segments) {
  if (request.request_type() != ConversionRequest::CONVERSION ||
      segments.resized() || segments.conversion_segments_size() < 2) {
    return std::nullopt;
  }
  const std::string value = PreferredConversion::Get(KeyOf(segments));
  if (value.empty()) return std::nullopt;
  for (const PreferredPlace& place : AlignPreferred(segments, value)) {
    if (place.count < 2) continue;
    size_t chars = 0;
    for (size_t i = 0; i < place.count; ++i) {
      chars += Util::CharsLen(
          segments.conversion_segment(place.segment + i).key());
    }
    if (chars > UINT8_MAX) return std::nullopt;
    RewriterInterface::ResizeSegmentsRequest resize;
    resize.segment_index = place.segment;
    resize.segment_sizes = {static_cast<uint8_t>(chars), 0, 0, 0, 0, 0, 0, 0};
    return resize;
  }
  return std::nullopt;
}

bool ApplyPreferred(const ConversionRequest& request, Segments* segments,
                    bool shown_only) {
  if (shown_only && !PreferredConversion::IsShown()) return false;
  if (request.request_type() != ConversionRequest::CONVERSION) return false;
  const std::string value = PreferredConversion::Get(KeyOf(*segments));
  if (value.empty()) return false;
  bool changed = false;
  for (const PreferredPlace& place : AlignPreferred(*segments, value)) {
    if (place.count != 1) continue;
    Segment* segment = segments->mutable_conversion_segment(place.segment);
    if (segment->candidates_size() == 0) continue;
    const converter::Candidate& top = segment->candidate(0);
    if (top.value == place.value) continue;
    // What the user chose before is stronger.
    constexpr uint32_t kUsersChoice =
        converter::Attribute::USER_SEGMENT_HISTORY_REWRITER |
        converter::Attribute::RERANKED | converter::Attribute::USER_DICTIONARY |
        converter::Attribute::COMMAND_CANDIDATE;
    if (!shown_only && (top.attributes & kUsersChoice)) continue;
    bool listed = false;
    for (size_t i = 1; i < segment->candidates_size(); ++i) {
      if (segment->candidate(i).value == place.value) {
        segment->move_candidate(static_cast<int>(i), 0);
        listed = true;
        break;
      }
    }
    if (!listed) {
      converter::Candidate* inserted = segment->insert_candidate(0);
      if (inserted == nullptr) continue;
      const converter::Candidate& base = segment->candidate(1);
      inserted->key = segment->key();
      inserted->content_key = segment->key();
      inserted->value = place.value;
      inserted->content_value = place.value;
      inserted->lid = base.lid;
      inserted->rid = base.rid;
      inserted->cost = base.cost;
      inserted->wcost = base.wcost;
      inserted->structure_cost = base.structure_cost;
      inserted->attributes |= converter::Attribute::NO_VARIANTS_EXPANSION |
                              converter::Attribute::NO_MODIFICATION;
    }
    changed = true;
  }
  return changed;
}

}  // namespace mozc
