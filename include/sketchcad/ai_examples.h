#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sketchcad {

// A curated few-shot example for the model builder. Calls are canonical tool
// name / JSON argument pairs; the provider selects a small relevant subset for
// each request instead of hard-coding one recipe in the system prompt.
struct AiExample {
  std::string name;
  std::string goal;
  std::vector<std::string> tags;
  std::vector<std::pair<std::string, std::string>> calls;
};

const std::vector<AiExample>& ai_examples();

// Case-insensitive (ASCII and Cyrillic) tag matching; best matches first.
// At most `limit` examples are returned, never duplicates.
std::vector<const AiExample*> select_ai_examples(std::string_view goal,
                                                 std::size_t limit = 2);

// Markdown-ish block for the system prompt. Includes an explicit instruction
// to adapt the example rather than copy its dimensions.
std::string format_ai_examples(const std::vector<const AiExample*>& examples);

}  // namespace sketchcad
