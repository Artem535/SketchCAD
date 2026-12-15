#include "sketchcad/ai_examples.h"

#include <gtest/gtest.h>

#include <set>
#include <string>

namespace sketchcad {
namespace {

TEST(AiExamples, BankHasExecutableToolSequences) {
  ASSERT_FALSE(ai_examples().empty());
  for (const auto& example : ai_examples()) {
    EXPECT_FALSE(example.name.empty());
    EXPECT_FALSE(example.goal.empty());
    EXPECT_FALSE(example.calls.empty());
    for (const auto& call : example.calls) {
      EXPECT_FALSE(call.first.empty());
      EXPECT_FALSE(call.second.empty());
    }
  }
}

TEST(AiExamples, SelectsByRussianAndEnglishTags) {
  const auto sheep = select_ai_examples(
      "Собери Барана из примитивов: тело, голова, уши, ноги, кольцо", 2);
  ASSERT_FALSE(sheep.empty());
  EXPECT_EQ(sheep.front()->name, "sheep keychain");

  const auto keychain =
      select_ai_examples("flat keychain from a photo", 2);
  ASSERT_FALSE(keychain.empty());
  EXPECT_EQ(keychain.front()->name, "flat keychain");

  const auto plate = select_ai_examples("пластина с отверстием", 2);
  ASSERT_FALSE(plate.empty());
  EXPECT_EQ(plate.front()->name, "plate");

  EXPECT_TRUE(select_ai_examples("something completely unrelated", 2).empty());
}

TEST(AiExamples, LimitAndNoDuplicates) {
  const auto examples = select_ai_examples(
      "sheep toy with wool and a ring", 2);
  ASSERT_FALSE(examples.empty());
  EXPECT_LE(examples.size(), 2u);
  std::set<const AiExample*> seen;
  for (const auto* example : examples) EXPECT_TRUE(seen.insert(example).second);
}

TEST(AiExamples, ScriptExampleLetsTheHostChooseBodies) {
  bool found_script = false;
  for (const auto& example : ai_examples()) {
    for (const auto& call : example.calls) {
      if (call.first != "script_import") continue;
      found_script = true;
      EXPECT_EQ(call.second.find("\"solid\""), std::string::npos)
          << example.name;
      EXPECT_EQ(call.second.find("\"all\""), std::string::npos)
          << example.name;
      EXPECT_EQ(call.second.find("\"count\""), std::string::npos)
          << example.name;
    }
  }
  EXPECT_TRUE(found_script);
}

TEST(AiExamples, FormattingCarriesAdaptationInstruction) {
  const auto selected = select_ai_examples("sheep", 1);
  ASSERT_EQ(selected.size(), 1u);
  const auto text = format_ai_examples(selected);
  EXPECT_NE(text.find("adapt"), std::string::npos);
  EXPECT_NE(text.find("Example: sheep keychain"), std::string::npos);
  EXPECT_NE(text.find("solid_primitive"), std::string::npos);
  EXPECT_TRUE(format_ai_examples({}).empty());
}


}  // namespace
}  // namespace sketchcad
