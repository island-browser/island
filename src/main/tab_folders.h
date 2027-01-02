#ifndef ISLAND_TAB_FOLDERS_H_
#define ISLAND_TAB_FOLDERS_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "command_palette.h"
#include "tab_id.h"
#include "workspace.h"

namespace island {

// The command palette rows for folders of pinned tabs in one space. `tab` is the tab the "move"
// and "remove" rows act on; without it only the rows that act on a folder are listed.
[[nodiscard]] std::vector<PaletteCommandEntry> FolderPaletteCommands(const Workspace& workspace,
                                                                     std::optional<TabId> tab);

enum class FolderAction { kNew, kMove, kRemove, kRename, kDelete };

struct FolderCommand {
    FolderAction action = FolderAction::kNew;
    // The folder a kMove, kRename or kDelete row names; empty otherwise.
    std::string name;
};

[[nodiscard]] std::optional<FolderCommand> ParseFolderCommandId(std::string_view id);

}  // namespace island

#endif  // ISLAND_TAB_FOLDERS_H_
