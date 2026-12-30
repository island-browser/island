#ifndef ISLAND_AGENT_COMMANDS_H_
#define ISLAND_AGENT_COMMANDS_H_

// The person's own agent commands: a name and a text, typed as "/name" in the agent panel and
// kept in commands.json next to reports.json. CEF-free. A command only supplies text; it grants
// nothing.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace island {

struct AgentCommand {
    std::string name;  // without the leading "/"
    std::string text;

    bool operator==(const AgentCommand&) const = default;
};

inline constexpr std::size_t kMaxAgentCommands = 50;
inline constexpr std::size_t kMaxAgentCommandNameChars = 32;
inline constexpr std::size_t kMaxAgentCommandTextBytes = 4000;

enum class AgentCommandError : std::uint8_t {
    kNone = 0,
    kBadName,
    kDuplicate,
    kEmptyText,
    kTextTooLong,
    kTooMany,
    kNotFound,
};

// The sentence shown under the form.
[[nodiscard]] std::string_view AgentCommandErrorText(AgentCommandError error) noexcept;

// What a profile starts with, until the person first changes the list.
[[nodiscard]] std::vector<AgentCommand> DefaultAgentCommands();

// 1 to 32 letters (Latin or Cyrillic), digits and hyphens.
[[nodiscard]] bool IsValidAgentCommandName(std::string_view name);

// Null when no command has this name. Case does not matter.
[[nodiscard]] const AgentCommand* FindAgentCommand(const std::vector<AgentCommand>& commands,
                                                   std::string_view name);

// Adds a command, or replaces the one called `original` (which may rename it). A leading "/" on
// `name` and blank space around both values are dropped. `commands` changes only on kNone.
AgentCommandError SaveAgentCommand(std::vector<AgentCommand>& commands, std::string_view original,
                                   std::string_view name, std::string_view text);
bool RemoveAgentCommand(std::vector<AgentCommand>& commands, std::string_view name);

// "/name more words" for a known command: its text, then the words as their own paragraph.
// Nothing otherwise, so the message is sent as typed.
[[nodiscard]] std::optional<std::string> ExpandAgentCommand(
    const std::vector<AgentCommand>& commands, std::string_view message);

// True for a message that starts with "/word" and is not a path: a command of the agent's own,
// such as "/compact".
[[nodiscard]] bool LooksLikeSlashCommand(std::string_view message) noexcept;

struct AgentCommandLoadResult {
    // False when the file exists but cannot be read or is not a valid commands file.
    bool ok = true;
    // The defaults when there is no file or the list was never changed; empty when !ok.
    std::vector<AgentCommand> commands;
};

[[nodiscard]] AgentCommandLoadResult LoadAgentCommands(const std::filesystem::path& path);
bool SaveAgentCommands(const std::filesystem::path& path,
                       const std::vector<AgentCommand>& commands);
// Moves a damaged file aside so that a save does not destroy it. The new path, or nothing when the
// file could not be moved.
[[nodiscard]] std::optional<std::filesystem::path> KeepDamagedAgentCommands(
    const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path DefaultAgentCommandsFilePath();

}  // namespace island

#endif  // ISLAND_AGENT_COMMANDS_H_
