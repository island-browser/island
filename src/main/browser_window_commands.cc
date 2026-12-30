// The person's own agent commands in the window: loading, the Settings and agent panel messages,
// and turning "/name" into the command's text on send. Storage and rules: agent_commands.h.
#include <string>
#include <utility>

#include "browser_window.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

void BrowserWindow::LoadAgentCommandsFrom(std::filesystem::path path) {
    agent_commands_path_ = std::move(path);
    AgentCommandLoadResult loaded = LoadAgentCommands(agent_commands_path_);
    agent_commands_damaged_ = !loaded.ok;
    agent_commands_ = std::move(loaded.commands);
}

json::Value BrowserWindow::AgentCommandsStateJson() const {
    json::Value list = json::Value::MakeArray();
    for (const AgentCommand& command : agent_commands_) {
        list.Push(json::Value::MakeObject()
                      .Set("name", json::Value::String(command.name))
                      .Set("text", json::Value::String(command.text)));
    }
    return json::Value::MakeObject()
        .Set("fixture", json::Value::String(command_fixture_))
        .Set("list", std::move(list))
        .Set("problem", json::Value::String(
                            agent_commands_damaged_
                                ? "The commands file could not be read. Saving a command keeps "
                                  "the old file under another name."
                                : ""))
        .Set("result", json::Value::MakeObject()
                           .Set("request", json::Value::String(agent_command_request_))
                           .Set("error", json::Value::String(agent_command_error_)));
}

bool BrowserWindow::HandleAgentCommandMessage(std::string_view type, const json::Value& message) {
    CEF_REQUIRE_UI_THREAD();
    if (type != "save_command" && type != "delete_command") {
        return false;
    }
    std::vector<AgentCommand> next = agent_commands_;
    AgentCommandError error = AgentCommandError::kNone;
    if (type == "save_command") {
        error = SaveAgentCommand(next, message.StringOr("original", ""),
                                 message.StringOr("name", ""), message.StringOr("text", ""));
    } else if (!RemoveAgentCommand(next, message.StringOr("name", ""))) {
        error = AgentCommandError::kNotFound;
    }
    agent_command_request_ = std::string(message.StringOr("request", ""));
    agent_command_error_ = std::string(AgentCommandErrorText(error));
    if (error == AgentCommandError::kNone) {
        // Headless and smoke windows have no path and keep the list in memory.
        bool saved = true;
        if (!agent_commands_path_.empty()) {
            if (agent_commands_damaged_) {
                saved = KeepDamagedAgentCommands(agent_commands_path_).has_value();
                // Moved aside: there is nothing left to move if the save below fails.
                agent_commands_damaged_ = !saved;
            }
            saved = saved && SaveAgentCommands(agent_commands_path_, next);
        }
        if (saved) {
            agent_commands_ = std::move(next);
            agent_commands_damaged_ = false;
        } else {
            agent_command_error_ = "Island could not save the commands file.";
        }
    }
    ScheduleLocalPagesRender();
    return true;
}

void BrowserWindow::ShowCommandsFixtureForDev(bool form) {
    EnsureAgentSession();
    SetAgentPanelOpen(true);
    command_fixture_ = form ? "form" : "list";
    ScheduleLocalPagesRender();
}

void BrowserWindow::SubmitTypedAgentPrompt(std::string text, bool include_context) {
    if (std::optional<std::string> expanded = ExpandAgentCommand(agent_commands_, text)) {
        text = std::move(*expanded);
    }
    // A slash command of the agent's own ("/compact") is recognised only at the very start of a
    // prompt, so the page context does not go with it, whether it was typed or a saved command
    // holds it. A chip the person attached still does.
    if (LooksLikeSlashCommand(text) && !context_chip_.has_value()) {
        include_context = false;
    }
    static_cast<void>(SubmitAgentPrompt(std::move(text), include_context, /*typed=*/true));
}

}  // namespace island
