#include "tab_folders.h"

#include <utility>

namespace island {
namespace {

constexpr std::string_view kNew = "folder:new";
constexpr std::string_view kRemove = "folder:remove";
constexpr std::string_view kMove = "folder:move:";
constexpr std::string_view kRename = "folder:rename:";
constexpr std::string_view kDelete = "folder:delete:";

PaletteCommandEntry Row(std::string id, std::string title) {
    return {.id = std::move(id), .title = std::move(title)};
}

}  // namespace

std::vector<PaletteCommandEntry> FolderPaletteCommands(const Workspace& workspace,
                                                       std::optional<TabId> tab) {
    const std::vector<std::string> folders = workspace.FolderNames();
    std::vector<PaletteCommandEntry> rows;
    if (tab.has_value()) {
        const TabCollection* current = workspace.ForTab(*tab);
        const bool in_folder = current != nullptr && current->folder;
        rows.push_back(Row(std::string(kNew), "Move tab to new folder"));
        for (const std::string& name : folders) {
            if (!in_folder || current->name != name) {
                rows.push_back(Row(std::string(kMove) + name, "Move tab to folder " + name));
            }
        }
        if (in_folder) {
            rows.push_back(Row(std::string(kRemove), "Remove tab from folder"));
        }
    }
    for (const std::string& name : folders) {
        rows.push_back(Row(std::string(kRename) + name, "Rename folder " + name));
        rows.push_back(Row(std::string(kDelete) + name, "Delete folder " + name));
    }
    return rows;
}

std::optional<FolderCommand> ParseFolderCommandId(std::string_view id) {
    if (id == kNew) {
        return FolderCommand{.action = FolderAction::kNew};
    }
    if (id == kRemove) {
        return FolderCommand{.action = FolderAction::kRemove};
    }
    for (const auto& [prefix, action] :
         {std::pair{kMove, FolderAction::kMove}, std::pair{kRename, FolderAction::kRename},
          std::pair{kDelete, FolderAction::kDelete}}) {
        if (id.starts_with(prefix) && id.size() > prefix.size()) {
            return FolderCommand{.action = action, .name = std::string(id.substr(prefix.size()))};
        }
    }
    return std::nullopt;
}

}  // namespace island
