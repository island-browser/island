#include "agent_commands.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "support/scoped_data_home.h"

namespace island {
namespace {

namespace fs = std::filesystem;
using Error = AgentCommandError;

void Write(const fs::path& path, std::string_view bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}

std::string Read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), {});
}

TEST(AgentCommandsTest, NamesAreLettersDigitsAndHyphensUpTo32Characters) {
    for (const char* name : {"a", "compare-tabs", "v2", "Кратко", "Проверить-факты", "Ёж", "été"}) {
        EXPECT_TRUE(IsValidAgentCommandName(name)) << name;
    }
    for (const char* name : {"", "two words", "a_b", "a/b", "a.b", "×", "日本", "\xD0"}) {
        EXPECT_FALSE(IsValidAgentCommandName(name)) << name;
    }
    std::string cyrillic;
    for (int i = 0; i < 32; ++i) cyrillic += "я";
    EXPECT_TRUE(IsValidAgentCommandName(cyrillic));
    EXPECT_FALSE(IsValidAgentCommandName(cyrillic + "я"));
}

TEST(AgentCommandsTest, NamesDoNotRepeatWhateverTheCase) {
    std::vector<AgentCommand> commands;
    EXPECT_EQ(SaveAgentCommand(commands, "", "Ёлка", "one"), Error::kNone);
    EXPECT_EQ(SaveAgentCommand(commands, "", "ёЛКА", "two"), Error::kDuplicate);
    EXPECT_EQ(SaveAgentCommand(commands, "", "Note", "three"), Error::kNone);
    EXPECT_EQ(SaveAgentCommand(commands, "", "nOTE", "four"), Error::kDuplicate);
    EXPECT_EQ(SaveAgentCommand(commands, "Note", "ёлка", "five"), Error::kDuplicate);
    // Changing only the case of a command's own name is a rename, not a duplicate.
    EXPECT_EQ(SaveAgentCommand(commands, "note", "NOTE", "six"), Error::kNone);
    EXPECT_EQ(commands, (std::vector<AgentCommand>{{"Ёлка", "one"}, {"NOTE", "six"}}));
}

TEST(AgentCommandsTest, LimitsAndRefusalsLeaveTheListAlone) {
    std::vector<AgentCommand> commands;
    EXPECT_EQ(SaveAgentCommand(commands, "", "  /trim  ", "  text \n"), Error::kNone);
    EXPECT_EQ(commands, (std::vector<AgentCommand>{{"trim", "text"}}));
    const auto before = commands;
    EXPECT_EQ(SaveAgentCommand(commands, "", "bad name", "text"), Error::kBadName);
    EXPECT_EQ(SaveAgentCommand(commands, "", "empty", " \n "), Error::kEmptyText);
    EXPECT_EQ(SaveAgentCommand(commands, "", "long", std::string(4001, 'x')), Error::kTextTooLong);
    EXPECT_EQ(SaveAgentCommand(commands, "gone", "new", "text"), Error::kNotFound);
    EXPECT_EQ(commands, before);
    EXPECT_EQ(SaveAgentCommand(commands, "", "full", std::string(4000, 'x')), Error::kNone);

    while (commands.size() < kMaxAgentCommands) {
        ASSERT_EQ(SaveAgentCommand(commands, "", "c" + std::to_string(commands.size()), "t"),
                  Error::kNone);
    }
    EXPECT_EQ(SaveAgentCommand(commands, "", "one-more", "t"), Error::kTooMany);
    EXPECT_EQ(SaveAgentCommand(commands, "trim", "trim", "edited"), Error::kNone);
    EXPECT_TRUE(RemoveAgentCommand(commands, "TRIM"));
    EXPECT_FALSE(RemoveAgentCommand(commands, "trim"));
}

TEST(AgentCommandsTest, ExpandsAKnownCommandAndLeavesEverythingElseAlone) {
    const std::vector<AgentCommand> commands{{"Кратко", "Be brief."}};
    EXPECT_EQ(ExpandAgentCommand(commands, "/кратко"), "Be brief.");
    EXPECT_EQ(ExpandAgentCommand(commands, "/КРАТКО "), "Be brief.");
    EXPECT_EQ(ExpandAgentCommand(commands, "/Кратко only the prices"),
              "Be brief.\n\nonly the prices");
    EXPECT_EQ(ExpandAgentCommand(commands, "/Кратко\nline one\nline two"),
              "Be brief.\n\nline one\nline two");
    for (const char* message :
         {"/compact", "/Краткость", "say /Кратко", "/", "// comment", "/ Кратко", "Кратко"}) {
        EXPECT_FALSE(ExpandAgentCommand(commands, message).has_value()) << message;
    }
}

TEST(AgentCommandsTest, TellsAnAgentCommandFromAPath) {
    EXPECT_TRUE(LooksLikeSlashCommand("/compact"));
    EXPECT_TRUE(LooksLikeSlashCommand("/mcp__server__prompt with arguments"));
    EXPECT_FALSE(LooksLikeSlashCommand("/etc/hosts is wrong"));
    EXPECT_FALSE(LooksLikeSlashCommand("/ spaced"));
    EXPECT_FALSE(LooksLikeSlashCommand("plain"));
}

TEST(AgentCommandsTest, DefaultsComeBackOnlyWhileTheListWasNeverChanged) {
    const testing::ScopedDataHome home;
    const fs::path path = DefaultAgentCommandsFilePath();
    auto loaded = LoadAgentCommands(path);
    ASSERT_TRUE(loaded.ok);
    ASSERT_EQ(loaded.commands, DefaultAgentCommands());
    ASSERT_EQ(loaded.commands.size(), 3U);
    for (const AgentCommand& command : loaded.commands) {
        EXPECT_TRUE(IsValidAgentCommandName(command.name)) << command.name;
    }

    // Deleting all of them is a change: they stay deleted.
    ASSERT_TRUE(SaveAgentCommands(path, {}));
    loaded = LoadAgentCommands(path);
    ASSERT_TRUE(loaded.ok);
    EXPECT_TRUE(loaded.commands.empty());

    const std::vector<AgentCommand> mine{{"Кратко", "Quotes \" and\nlines\tand \\ too."}};
    ASSERT_TRUE(SaveAgentCommands(path, mine));
    EXPECT_EQ(LoadAgentCommands(path).commands, mine);

    Write(path, R"({"version":1})");
    EXPECT_EQ(LoadAgentCommands(path).commands, DefaultAgentCommands());
}

TEST(AgentCommandsTest, ADamagedFileIsReportedAndKept) {
    const testing::ScopedDataHome home;
    const fs::path path = DefaultAgentCommandsFilePath();
    for (const char* bytes :
         {"{", "[]", R"({"version":2,"commands":[]})", R"({"version":1,"commands":{}})",
          R"({"version":1,"commands":[{"name":"a b","text":"t"}]})",
          R"({"version":1,"commands":[{"name":"a","text":"t"},{"name":"A","text":"t"}]})"}) {
        Write(path, bytes);
        const auto loaded = LoadAgentCommands(path);
        EXPECT_FALSE(loaded.ok) << bytes;
        EXPECT_TRUE(loaded.commands.empty()) << bytes;
        EXPECT_EQ(Read(path), bytes);
    }

    Write(path, "first");
    const auto first = KeepDamagedAgentCommands(path);
    Write(path, "second");
    const auto second = KeepDamagedAgentCommands(path);
    ASSERT_TRUE(first && second);
    EXPECT_NE(*first, *second);
    EXPECT_EQ(Read(*first), "first");
    EXPECT_EQ(Read(*second), "second");
    EXPECT_FALSE(fs::exists(path));
}

}  // namespace
}  // namespace island
