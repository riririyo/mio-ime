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

// mio: the conversion of a whole reading that Zenz gave, put into the ordinary
// conversion (Space). The ordinary conversion chooses every phrase by the
// dictionary; Zenz has read the whole sentence. Its choice becomes the first
// candidate of each phrase, and all the other candidates stay where they are.

#ifndef MOZC_REWRITER_PREFERRED_CONVERSION_H_
#define MOZC_REWRITER_PREFERRED_CONVERSION_H_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "absl/strings/string_view.h"
#include "converter/segments.h"
#include "request/conversion_request.h"
#include "rewriter/rewriter_interface.h"

namespace mozc {

// What the next conversion of `key` should prefer. Set by the session just
// before a conversion and cleared after it. Thread safe.
class PreferredConversion {
 public:
  // `shown`: the value is what the user sees now, so it goes before what was
  // chosen for these readings earlier, too.
  static void Set(absl::string_view key, absl::string_view value,
                  bool shown = false);
  static void Clear();
  // "" when nothing is set for this key.
  static std::string Get(absl::string_view key);
  static bool IsShown();
};

struct PreferredPlace {
  size_t segment = 0;  // the first segment
  size_t count = 1;    // more than 1: they have to become one
  std::string value;
};

// How `value` spreads over the segments: one place for every segment or for a
// run of segments that has no such candidates. Empty when it does not fit.
std::vector<PreferredPlace> AlignPreferred(const Segments& segments,
                                           absl::string_view value);

// The rewriter parts (see RunWithYouRewriter).
std::optional<RewriterInterface::ResizeSegmentsRequest> ResizeForPreferred(
    const ConversionRequest& request, const Segments& segments);
// `shown_only`: the second time, after what the user chose before.
bool ApplyPreferred(const ConversionRequest& request, Segments* segments,
                    bool shown_only = false);

}  // namespace mozc

#endif  // MOZC_REWRITER_PREFERRED_CONVERSION_H_
