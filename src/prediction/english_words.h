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

// mio: a large list of English words with how common they are, for romaji that
// was meant as an English word (いぇｓ -> yes). The words come from SCOWL
// (data/english/words.txt, tools/english/make_english_words.py).

#ifndef MOZC_PREDICTION_ENGLISH_WORDS_H_
#define MOZC_PREDICTION_ENGLISH_WORDS_H_

#include <string>

#include "absl/strings/string_view.h"

namespace mozc::prediction {

class EnglishLexicon {
 public:
  // SCOWL size of a lower case word: 10 (most common) to 55, 0 = not a word.
  static int Size(absl::string_view word);
  // How a lower case word is written: youtube -> YouTube, yes -> yes.
  static std::string Written(absl::string_view word);
  // The cost of a word, comparable to a conversion cost, or 0 (not a word).
  static int WordCost(absl::string_view word);
  // How unlikely lower case letters are as an English word that is not in the
  // list (names, new words), as a cost. From the letters of the list.
  static int SpellingCost(absl::string_view letters);
};

}  // namespace mozc::prediction

#endif  // MOZC_PREDICTION_ENGLISH_WORDS_H_
