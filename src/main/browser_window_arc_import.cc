#include "include/views/cef_window.h"

#include "browser_window.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "backup.h"
#include "data_paths.h"
#include "include/cef_browser.h"
#include "include/cef_dialog_handler.h"
#include "include/wrapper/cef_helpers.h"

namespace island {
namespace {

constexpr char kRestoreBlocksImport[] = "Finish restoring your backup before importing.";

std::string UrlKey(std::string_view url) {
    std::string key(url);
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return key;
}

class ArcFileDialogCallback final : public CefRunFileDialogCallback {
  public:
    explicit ArcFileDialogCallback(std::function<void(const std::filesystem::path&)> on_chosen)
        : on_chosen_(std::move(on_chosen)) {}

    void OnFileDialogDismissed(const std::vector<CefString>& paths) override {
        CEF_REQUIRE_UI_THREAD();
        if (!paths.empty()) {
            on_chosen_(std::filesystem::path(paths.front().ToString16()));
        }
    }

  private:
    std::function<void(const std::filesystem::path&)> on_chosen_;

    IMPLEMENT_REFCOUNTING(ArcFileDialogCallback);
};

}  // namespace

bool BrowserWindow::BrowserImportBlocked() const {
    return RestorePending(IslandDataDirectory());
}

std::size_t BrowserWindow::AddImportedSpaces(const std::vector<ImportedSpace>& imported,
                                            std::size_t* tab_count) {
    const ArcImportCounts counts = ImportArc(ArcImport{.spaces = imported});
    if (tab_count != nullptr) {
        *tab_count += counts.tabs_added;
    }
    return counts.spaces_added;
}

BrowserWindow::ArcImportCounts BrowserWindow::ImportArc(const ArcImport& imported) {
    CEF_REQUIRE_UI_THREAD();
    ArcImportCounts counts;
    if (closing_ || BrowserImportBlocked()) {
        counts.error = kRestoreBlocksImport;
        return counts;
    }

    std::vector<ImportedFolder> folders;
    for (const ImportedSpace& source : imported.spaces) {
        for (const ImportedFolder& folder : source.folders) {
            folders.push_back({"Arc · " + source.name + " · " + folder.path, folder.items});
        }
        const std::string key = source.arc_id.empty() ? std::string() : "arc:" + source.arc_id;
        const auto match = std::find_if(spaces_.begin(), spaces_.end(), [&key](const Space& space) {
            return !key.empty() && space.import_key() == key;
        });
        const bool merge = match != spaces_.end();
        const ArgbColor color =
            kSpaceMenuColorChoices[spaces_.size() % kSpaceMenuColorChoices.size()].color;
        Space fresh{merge ? SpaceId{} : NextSpaceId(), source.name,
                    ArgbColor{source.color_argb.value_or(color.argb)}};
        Space& destination = merge ? *match : fresh;
        const std::optional<TabId> selection =
            destination.has_active_tab() ? std::optional(destination.active_tab_id()) : std::nullopt;
        std::set<std::string> urls;
        for (const Tab& tab : destination.tabs()) {
            urls.insert(UrlKey(EffectiveUrl(tab)));
        }
        for (const BookmarkItem& item : source.pinned_tabs) {
            const ValidatedAddress address = address_validator_(item.url);
            if (!address.is_valid()) {
                continue;
            }
            if (!urls.insert(UrlKey(address.url)).second) {
                ++counts.tabs_skipped;
                continue;
            }
            Tab tab{NextTabId()};
            const TabId id = tab.id();
            tab.SetStartupUrl(address.url);
            destination.AppendTab(std::move(tab));
            static_cast<void>(destination.SetTabPinned(id, true));
            ++counts.tabs_added;
        }
        if (merge) {
            if (selection) {
                static_cast<void>(destination.SelectTab(*selection));
            }
            ++counts.spaces_merged;
            continue;
        }
        if (fresh.tab_count() == 0) {
            if (source.folders.empty() && imported.favorites.empty()) {
                continue;
            }
            fresh.AppendTab(Tab{NextTabId()});
        }
        static_cast<void>(fresh.SelectTabIndex(0));
        fresh.SetImportKey(key);
        AssignWebData(fresh);
        spaces_.push_back(std::move(fresh));
        ++counts.spaces_added;
    }

    if (!folders.empty() || !imported.favorites.empty()) {
        const auto& before = bookmarks_.state();
        const std::size_t bookmark_count = before.bookmarks.size();
        const std::size_t favorite_count = before.global_favorite_ids.size();
        const BookmarkResult mutation = RunBookmarkMutation(
            [this, folders = std::move(folders), favorites = imported.favorites] {
                for (const ImportedFolder& folder : folders) {
                    const BookmarkResult result = bookmarks_.Import(folder.path, folder.items);
                    if (!result.ok()) {
                        return result;
                    }
                }
                if (!favorites.empty()) {
                    const BookmarkResult result = bookmarks_.Import("Arc · Favorites", favorites);
                    if (!result.ok()) {
                        return result;
                    }
                }
                for (const BookmarkItem& favorite : favorites) {
                    const BookmarkResult result =
                        bookmarks_.AddFavoriteByUrl(std::nullopt, favorite.title, favorite.url);
                    if (!result.ok() && result.error != BookmarkError::kDuplicate) {
                        return result;
                    }
                }
                return BookmarkResult{};
            });
        counts.bookmarks_added = bookmarks_.state().bookmarks.size() - bookmark_count;
        counts.favorites_added = bookmarks_.state().global_favorite_ids.size() - favorite_count;
        if (!mutation.ok()) {
            counts.error = mutation.message;
        }
    } else if (counts.spaces_added > 0 || counts.tabs_added > 0) {
        UpdateChromeCollections();
    }
    return counts;
}

std::string BrowserWindow::ArcImportStatusText(const ArcImportCounts& counts) {
    std::vector<std::string> parts;
    const auto add = [&parts](std::size_t count, std::string_view unit) {
        if (count != 0) {
            parts.push_back(std::to_string(count) + " " + std::string(unit) +
                            (count == 1 ? "" : "s"));
        }
    };
    add(counts.spaces_added, "space");
    add(counts.tabs_added, "pinned tab");
    add(counts.bookmarks_added, "bookmark");
    add(counts.favorites_added, "favorite");
    std::string message;
    if (!parts.empty()) {
        message = "Imported " + parts.front();
        for (std::size_t index = 1; index < parts.size(); ++index) {
            message += index + 1 == parts.size() ? " and " : ", ";
            message += parts[index];
        }
        message += " from Arc.";
    }
    if (counts.tabs_skipped != 0) {
        if (!message.empty()) {
            message += " ";
        }
        message += std::to_string(counts.tabs_skipped) + " already there were skipped.";
    }
    if (!counts.error.empty()) {
        return message.empty() ? counts.error : message + " " + counts.error;
    }
    return message.empty() ? "No new items from Arc. Items already there were skipped." : message;
}

void BrowserWindow::ChooseArcSidebarFile() {
    CEF_REQUIRE_UI_THREAD();
    if (closing_) {
        return;
    }
    if (BrowserImportBlocked()) {
        import_status_ = kRestoreBlocksImport;
        return;
    }
    if (arc_file_chooser_for_test_) {
        if (const auto path = arc_file_chooser_for_test_()) {
            FinishArcSidebarFileImport(*path);
        }
        return;
    }
    const CefRefPtr<CefBrowser> source = ActiveBrowser();
    if (source == nullptr || source->GetHost() == nullptr) {
        return;
    }
    source->GetHost()->RunFileDialog(
        FILE_DIALOG_OPEN, "Choose Arc sidebar file", "", {".json"},
        new ArcFileDialogCallback([window = CefRefPtr<BrowserWindow>(this)](
                                      const std::filesystem::path& path) {
            window->FinishArcSidebarFileImport(path);
        }));
}

void BrowserWindow::FinishArcSidebarFileImport(const std::filesystem::path& path) {
    if (closing_) {
        return;
    }
    if (BrowserImportBlocked()) {
        import_status_ = kRestoreBlocksImport;
    } else {
        const auto imported = ImportArcFile(path);
        import_status_ = imported ? ArcImportStatusText(ImportArc(*imported))
                                  : "Could not read Arc's sidebar file.";
    }
    ScheduleLocalPagesRender();
}

}  // namespace island
