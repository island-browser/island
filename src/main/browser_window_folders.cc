// Folders of pinned tabs: what the palette and the Tab menu do to them.
#include <utility>

#include "browser_window.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "tab_folders.h"

namespace island {

void BrowserWindow::RunFolderCommand(const FolderCommand& command) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || spaces_.empty()) {
        return;
    }
    Space& space = active_space();
    const Tab* tab = active_tab();
    switch (command.action) {
        case FolderAction::kNew:
        case FolderAction::kMove:
            if (tab == nullptr ||
                !space.MoveTabToFolder(tab->id(), command.action == FolderAction::kNew
                                                      ? space.workspace().NewFolderName()
                                                      : command.name)) {
                return;
            }
            break;
        case FolderAction::kRemove:
            if (tab == nullptr || !space.workspace().RemoveFromFolder(tab->id())) {
                return;
            }
            break;
        case FolderAction::kDelete:
            if (!space.workspace().DeleteFolder(command.name)) {
                return;
            }
            break;
        case FolderAction::kRename:
            renaming_folder_ = {space.id(), command.name};
            ShowRenameOverlay(command.name, "Folder name");
            return;
    }
    MarkSessionDirty();
    UpdateChromeCollections();
    ScheduleLocalPagesRender();
}

// The overlay keeps the name it was made with, so each rename makes its own.
void BrowserWindow::ShowRenameOverlay(const std::string& current, const std::string& label) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || window_ == nullptr) {
        return;
    }
    if (space_rename_overlay_ != nullptr) {
        space_rename_overlay_->Detach();
    }
    space_rename_overlay_ = std::make_unique<SpaceRenameOverlay>(
        *this, window_, ResolvedTokens(ResolvedChromeTheme()), current, label);
    space_rename_overlay_->Show();
}

// Renaming opens a field, which has to wait for the palette to be done with the keyboard.
void BrowserWindow::ScheduleFolderCommand(FolderCommand command) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_) {
        return;
    }
    if (!ui_tasks_enabled_for_test_) {
        RunFolderCommand(command);
        return;
    }
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                            [](CefRefPtr<BrowserWindow> window, FolderCommand queued) {
                                window->RunFolderCommand(queued);
                            },
                            CefRefPtr<BrowserWindow>(this), std::move(command))));
}

bool BrowserWindow::CommitFolderRename(const std::string& name) {
    const auto renaming = std::exchange(renaming_folder_, std::nullopt);
    if (!renaming.has_value()) {
        return false;
    }
    for (Space& space : spaces_) {
        if (space.id() != renaming->first) {
            continue;
        }
        if (space.workspace().RenameFolder(renaming->second, name)) {
            MarkSessionDirty();
            UpdateChromeCollections();
            ScheduleLocalPagesRender();
        } else {
            ShowNotice("Folder not renamed",
                       space.workspace().Find(name) != nullptr
                           ? "A folder, tab group or project already has this name."
                           : "Use a shorter name.");
        }
    }
    return true;
}

}  // namespace island
