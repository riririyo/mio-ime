#include "session/zenz_context_assembler.h"

#include <cstddef>
#include <string>

#include "absl/strings/string_view.h"
#include "base/util.h"

namespace mozc {
namespace session {

ZenzContextAssemblySide ZenzContextAssembler::ToAssemblySide(
    const ZenzContextSanitizationResult& result) {
  ZenzContextAssemblySide side;

  side.prompt_context =
      result.allowed_for_prompt
          ? result.sanitized_context
          : std::string();

  side.context_class = result.context_class;
  side.allowed_for_prompt = result.allowed_for_prompt;
  side.allowed_for_learning = result.allowed_for_learning;
  side.reason = result.reason;

  return side;
}

namespace {

bool EndsWithSentenceBreak(absl::string_view s) {
  for (const absl::string_view end :
       {"。", "、", "！", "？", "!", "?", "」", "』", "）", ")", "…", " ", "　"}) {
    if (s.size() >= end.size() && s.substr(s.size() - end.size()) == end) {
      return true;
    }
  }
  return false;
}

}  // namespace

// static
std::string ZenzContextAssembler::JoinHistory(absl::string_view history,
                                              size_t max_chars,
                                              bool before_field) {
  std::string joined;
  while (!history.empty()) {
    const size_t eol = history.find('\n');
    const absl::string_view line = history.substr(0, eol);
    history.remove_prefix(eol == absl::string_view::npos ? history.size()
                                                          : eol + 1);
    if (line.empty()) continue;
    if (!joined.empty() && !EndsWithSentenceBreak(joined)) joined += "。";
    joined.append(line.data(), line.size());
  }
  if (before_field && !joined.empty() && !EndsWithSentenceBreak(joined)) {
    joined += "。";
  }
  const size_t chars = Util::CharsLen(joined);
  if (chars > max_chars) {
    joined = std::string(
        Util::Utf8SubString(joined, chars - max_chars, max_chars));
  }
  return joined;
}

ZenzContextAssemblyResult ZenzContextAssembler::Assemble(
    const ZenzContextAssemblyInput& input) const {
  ZenzContextAssemblyResult result;

  const std::string selected_left =
      selector_.SelectLeft(
          input.preceding_text,
          input.left_max_chars);

  result.left = ToAssemblySide(
      sanitizer_.SanitizeForZenz(
          selected_left,
          input.left_max_chars));

  // sakiyomi: recent text of the same application in front of the field.
  // Only when the field's own text is fine for the prompt (or empty), so
  // that history never brings back what the sanitizer kept out.
  const size_t field_chars = Util::CharsLen(selected_left);
  if (!input.history_text.empty() && input.left_max_chars > field_chars + 4 &&
      (selected_left.empty() || result.left.allowed_for_prompt)) {
    const std::string history =
        JoinHistory(input.history_text, input.left_max_chars - field_chars,
                    /*before_field=*/!selected_left.empty());
    if (!history.empty()) {
      const ZenzContextAssemblySide joined = ToAssemblySide(
          sanitizer_.SanitizeForZenz(history + selected_left,
                                     input.left_max_chars));
      if (joined.allowed_for_prompt && !joined.prompt_context.empty()) {
        // Learning keeps the field's own class: history only helps the
        // prompt.
        result.left.prompt_context = joined.prompt_context;
        result.left.allowed_for_prompt = true;
        result.history_chars = Util::CharsLen(history);
      }
    }
  }

  const std::string selected_right =
      selector_.SelectRight(
          input.following_text,
          input.right_max_chars);

  result.right = ToAssemblySide(
      sanitizer_.SanitizeForZenz(
          selected_right,
          input.right_max_chars));

  return result;
}

}  // namespace session
}  // namespace mozc
