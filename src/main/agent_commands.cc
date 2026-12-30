#include "agent_commands.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <utility>

#include "data_paths.h"
#include "json_util.h"

namespace island {
namespace {

namespace fs = std::filesystem;

constexpr int kSchemaVersion = 1;
constexpr std::string_view kBlank = " \t\r\n\f\v";
// Far above what 50 commands of 4000 bytes can take, even fully escaped.
constexpr std::uintmax_t kMaxFileBytes = 2U * 1024U * 1024U;

std::string_view Trimmed(std::string_view text) {
    const std::size_t first = text.find_first_not_of(kBlank);
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(kBlank) - first + 1);
}

// The next code point of a name. Names hold only one- and two-byte UTF-8, so anything longer or
// malformed is returned as 0, which no rule accepts.
char32_t NextNameChar(std::string_view text, std::size_t& index) {
    const auto lead = static_cast<unsigned char>(text[index++]);
    if (lead < 0x80U) return lead;
    if (lead < 0xC2U || lead > 0xDFU || index >= text.size()) return 0;
    const auto tail = static_cast<unsigned char>(text[index]);
    if ((tail & 0xC0U) != 0x80U) return 0;
    ++index;
    return ((lead & 0x1FU) << 6U) | (tail & 0x3FU);
}

bool IsNameChar(char32_t c) {
    if ((c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= U'0' && c <= U'9') ||
        c == U'-') {
        return true;
    }
    // Latin-1 and Latin Extended-A letters.
    if (c >= 0xC0 && c <= 0x17F) return c != 0xD7 && c != 0xF7;
    // Cyrillic, without the combining and number signs at U+0482..U+0489.
    return c >= 0x400 && c <= 0x4FF && !(c >= 0x482 && c <= 0x489);
}

char32_t Lower(char32_t c) {
    if (c >= U'A' && c <= U'Z') return c + 0x20;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 0x20;
    // Latin Extended-A: capitals are even up to U+0137 and from U+014A, odd between them.
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) return c | 1U;
    if (((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) && (c & 1U) != 0) return c + 1;
    if (c == 0x178) return 0xFF;
    if (c >= 0x400 && c <= 0x40F) return c + 0x50;
    if (c >= 0x410 && c <= 0x42F) return c + 0x20;
    if ((c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x4FF)) {
        return c | 1U;
    }
    if (c == 0x4C0) return 0x4CF;
    if (c >= 0x4C1 && c <= 0x4CE && (c & 1U) != 0) return c + 1;
    return c;
}

std::u32string Folded(std::string_view name) {
    std::u32string result;
    for (std::size_t index = 0; index < name.size();) {
        result.push_back(Lower(NextNameChar(name, index)));
    }
    return result;
}

auto FindByName(const std::vector<AgentCommand>& commands, std::string_view name) {
    const std::u32string folded = Folded(name);
    return std::find_if(commands.begin(), commands.end(),
                        [&](const AgentCommand& item) { return Folded(item.name) == folded; });
}

// Where the "/word" that opens `message` ends, or nothing when it does not open with one.
std::optional<std::size_t> SlashWordEnd(std::string_view message) {
    if (message.size() < 2 || message.front() != '/') return std::nullopt;
    const std::size_t end = std::min(message.find_first_of(kBlank), message.size());
    if (end == 1) return std::nullopt;
    return end;
}

std::optional<std::vector<AgentCommand>> Parse(std::string_view content) {
    const std::optional<json::Value> root = json::Parser(content).Parse();
    if (!root || !root->IsObject() || root->IntOr("version", 0) != kSchemaVersion) {
        return std::nullopt;
    }
    const json::Value* list = root->FindMember("commands");
    if (list == nullptr) return DefaultAgentCommands();  // never changed
    if (!list->IsArray() || list->array_val.size() > kMaxAgentCommands) return std::nullopt;
    std::vector<AgentCommand> commands;
    for (const json::Value& item : list->array_val) {
        if (!item.IsObject() || !item.HasRequiredString("name") ||
            !item.HasRequiredString("text")) {
            return std::nullopt;
        }
        if (SaveAgentCommand(commands, "", item.FindMember("name")->string_val,
                             item.FindMember("text")->string_val) != AgentCommandError::kNone) {
            return std::nullopt;
        }
    }
    return commands;
}

}  // namespace

std::string_view AgentCommandErrorText(AgentCommandError error) noexcept {
    switch (error) {
        case AgentCommandError::kNone:
            return "";
        case AgentCommandError::kBadName:
            return "Use 1 to 32 letters, digits or hyphens for the name.";
        case AgentCommandError::kDuplicate:
            return "A command with this name already exists.";
        case AgentCommandError::kEmptyText:
            return "Write the text the command sends.";
        case AgentCommandError::kTextTooLong:
            return "The text is too long. The limit is 4000 bytes.";
        case AgentCommandError::kTooMany:
            return "You have 50 commands, which is the limit. Delete one first.";
        case AgentCommandError::kNotFound:
            return "That command no longer exists.";
    }
    return "";
}

std::vector<AgentCommand> DefaultAgentCommands() {
    return {
        {"summarize",
         "Summarize in five short bullet points, with the conclusion first. If I attached a "
         "selection, summarize the selection."},
        {"compare-tabs",
         "Compare the pages in my open tabs. Read each one, then list what they have in common "
         "and where they differ, as a table if that helps."},
        {"fact-check",
         "Check the factual claims on this page, or in the selection if I attached one. For each "
         "claim say whether other sources confirm it, contradict it, or you could not verify it, "
         "and link the sources."},
    };
}

bool IsValidAgentCommandName(std::string_view name) {
    std::size_t count = 0;
    for (std::size_t index = 0; index < name.size(); ++count) {
        if (!IsNameChar(NextNameChar(name, index))) return false;
    }
    return count >= 1 && count <= kMaxAgentCommandNameChars;
}

const AgentCommand* FindAgentCommand(const std::vector<AgentCommand>& commands,
                                     std::string_view name) {
    if (!IsValidAgentCommandName(name)) return nullptr;
    const auto found = FindByName(commands, name);
    return found == commands.end() ? nullptr : &*found;
}

AgentCommandError SaveAgentCommand(std::vector<AgentCommand>& commands, std::string_view original,
                                   std::string_view name, std::string_view text) {
    name = Trimmed(name);
    if (name.starts_with('/')) name.remove_prefix(1);
    text = Trimmed(text);
    if (!IsValidAgentCommandName(name)) return AgentCommandError::kBadName;
    if (text.empty()) return AgentCommandError::kEmptyText;
    if (text.size() > kMaxAgentCommandTextBytes) return AgentCommandError::kTextTooLong;
    auto edited = commands.cend();
    if (!original.empty()) {
        edited = FindByName(commands, original);
        if (edited == commands.cend()) return AgentCommandError::kNotFound;
    }
    const auto same_name = FindByName(commands, name);
    if (same_name != commands.cend() && same_name != edited) return AgentCommandError::kDuplicate;
    AgentCommand command{std::string(name), std::string(text)};
    if (edited != commands.cend()) {
        commands[static_cast<std::size_t>(edited - commands.cbegin())] = std::move(command);
    } else {
        if (commands.size() >= kMaxAgentCommands) return AgentCommandError::kTooMany;
        commands.push_back(std::move(command));
    }
    return AgentCommandError::kNone;
}

bool RemoveAgentCommand(std::vector<AgentCommand>& commands, std::string_view name) {
    const auto found = FindByName(commands, name);
    if (found == commands.cend()) return false;
    commands.erase(found);
    return true;
}

std::optional<std::string> ExpandAgentCommand(const std::vector<AgentCommand>& commands,
                                              std::string_view message) {
    const std::optional<std::size_t> end = SlashWordEnd(message);
    if (!end) return std::nullopt;
    const AgentCommand* command = FindAgentCommand(commands, message.substr(1, *end - 1));
    if (command == nullptr) return std::nullopt;
    std::string expanded = command->text;
    if (const std::string_view rest = Trimmed(message.substr(*end)); !rest.empty()) {
        expanded.append("\n\n").append(rest);
    }
    return expanded;
}

bool LooksLikeSlashCommand(std::string_view message) noexcept {
    const std::optional<std::size_t> end = SlashWordEnd(message);
    return end && message.substr(1, *end - 1).find('/') == std::string_view::npos;
}

AgentCommandLoadResult LoadAgentCommands(const fs::path& path) {
    std::error_code error;
    const bool exists = fs::exists(path, error);
    if (!error && !exists) return {true, DefaultAgentCommands()};
    const std::uintmax_t size = fs::file_size(path, error);
    if (error || size > kMaxFileBytes) return {false, {}};
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return {false, {}};
    const std::string content{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (in.bad()) return {false, {}};
    auto commands = Parse(content);
    if (!commands) return {false, {}};
    return {true, std::move(*commands)};
}

bool SaveAgentCommands(const fs::path& path, const std::vector<AgentCommand>& commands) {
    std::ostringstream stream;
    json::Writer writer(stream);
    writer.StartObject();
    writer.Key("version");
    writer.UintValue(static_cast<std::uint32_t>(kSchemaVersion));
    writer.Key("commands");
    writer.StartArray();
    for (const AgentCommand& command : commands) {
        writer.ArrayElement();
        writer.StartObject();
        writer.Key("name");
        writer.StringValue(command.name);
        writer.Key("text");
        writer.StringValue(command.text);
        writer.EndObject();
    }
    writer.EndArray();
    writer.EndObject();
    stream << '\n';

    fs::path temporary = path;
    temporary += ".tmp";
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (error) return false;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out << stream.str();
        out.close();
        if (!out) return false;
    }
    fs::rename(temporary, path, error);
    if (error) {
        fs::remove(temporary, error);
        return false;
    }
    return true;
}

std::optional<fs::path> KeepDamagedAgentCommands(const fs::path& path) {
    std::error_code error;
    for (int number = 1; number <= 100; ++number) {
        fs::path kept = path.parent_path() / path.stem();
        kept += ".damaged-" + std::to_string(number) + path.extension().string();
        if (fs::exists(kept, error) || error) continue;
        fs::rename(path, kept, error);
        if (error) return std::nullopt;
        return kept;
    }
    return std::nullopt;
}

fs::path DefaultAgentCommandsFilePath() { return IslandDataDirectory() / "commands.json"; }

}  // namespace island
