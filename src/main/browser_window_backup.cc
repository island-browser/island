#include "include/views/cef_window.h"

#include "browser_window.h"

#include <chrono>
#include <functional>
#include <utility>

#include "data_paths.h"
#include "include/cef_browser.h"
#include "include/cef_dialog_handler.h"
#include "include/wrapper/cef_helpers.h"
#include "island_version.h"

namespace island {
namespace {

class BackupPathCallback final : public CefRunFileDialogCallback {
  public:
    explicit BackupPathCallback(std::function<void(const std::filesystem::path&)> complete)
        : complete_(std::move(complete)) {}

    void OnFileDialogDismissed(const std::vector<CefString>& paths) override {
        CEF_REQUIRE_UI_THREAD();
        complete_(paths.empty() ? std::filesystem::path{} :
                                  std::filesystem::path(paths.front().ToString16()));
    }

  private:
    std::function<void(const std::filesystem::path&)> complete_;
    IMPLEMENT_REFCOUNTING(BackupPathCallback);
};

constexpr std::string_view kRestoreStaged = "Restart Island to finish restoring.";

json::Value Strings(const std::vector<std::string>& values) {
    auto result = json::Value::MakeArray();
    for (const auto& value : values) {
        result.Push(json::Value::String(value));
    }
    return result;
}

}  // namespace

json::Value BrowserWindow::BackupSettingsJson() const {
    using json::Value;
    auto state = Value::MakeObject()
                     .Set("status", Value::String(backup_status_))
                     .Set("pending", Value::Bool(RestorePending(IslandDataDirectory())))
                     .Set("last_backup_at", Value::Int(prefs_.last_backup_at.value_or(0)));
    if (restore_summary_) {
        const auto& summary = *restore_summary_;
        state.Set("summary", Value::MakeObject()
                  .Set("spaces", Value::Int(summary.spaces))
                  .Set("tabs", Value::Int(summary.tabs))
                  .Set("bookmarks", Value::Int(summary.bookmarks))
                  .Set("reports", Value::Int(summary.reports))
                  .Set("changed_prefs", Strings(summary.changed_prefs))
                  .Set("agent_command", Value::String(summary.agent_command))
                  .Set("trusted_sites", Strings(summary.trusted_sites))
                  .Set("has_mcp_config", Value::Bool(summary.has_mcp_config)));
    }
    return state;
}

void BrowserWindow::ChooseBackupPath(bool restore) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || backup_dialog_open_) {
        return;
    }
    if (RestorePending(IslandDataDirectory())) {
        backup_status_ = kRestoreStaged;
        return;
    }
    const auto& chooser = restore ? restore_path_chooser_for_test_ : backup_path_chooser_for_test_;
    if (chooser) {
        if (const auto path = chooser()) {
            FinishBackupPathChoice(restore, *path);
        }
        return;
    }
    const auto browser = ActiveBrowser();
    if (browser == nullptr) {
        return;
    }
    backup_dialog_open_ = true;
    const auto today = std::chrono::year_month_day(
        std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()));
    const auto filename = "Island Backup " + std::to_string(int(today.year())) + "-" +
        std::to_string(unsigned(today.month()) + 100).substr(1) + "-" +
        std::to_string(unsigned(today.day()) + 100).substr(1) + ".islandbackup";
    browser->GetHost()->RunFileDialog(
        restore ? FILE_DIALOG_OPEN : FILE_DIALOG_SAVE,
        restore ? "Choose an Island backup" : "Back up Island",
        restore ? "" : filename, {".islandbackup"},
        new BackupPathCallback([window = CefRefPtr<BrowserWindow>(this), restore](
                                   const std::filesystem::path& path) {
            window->FinishBackupPathChoice(restore, path);
        }));
}

void BrowserWindow::FinishBackupPathChoice(bool restore, const std::filesystem::path& path) {
    backup_dialog_open_ = false;
    if (closing_ || path.empty() || RestorePending(IslandDataDirectory())) {
        return;
    }
    CancelBackupRestore();
    if (restore) {
        auto result = InspectBackup(path, IslandDataDirectory());
        if (auto* summary = std::get_if<RestoreSummary>(&result)) {
            chosen_backup_ = path;
            restore_summary_ = std::move(*summary);
        } else {
            backup_status_ = std::get<std::string>(std::move(result));
        }
    } else if (!SaveSession()) {
        backup_status_ = "Could not save the current session for backup.";
    } else {
        auto destination = path;
        if (destination.extension().empty()) {
            destination += ".islandbackup";
        }
        bool left_out = false;
        const auto error =
            WriteBackup(IslandDataDirectory(), destination, ISLAND_VERSION_STRING, &left_out);
        backup_status_ = error.value_or(
            left_out ? "Backup saved without your agent commands: their file is damaged."
                     : "Backup saved.");
        if (!error) {
            prefs_.last_backup_at = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            SavePrefs();
        }
    }
    ScheduleLocalPagesRender();
}

void BrowserWindow::ConfirmBackupRestore(const RestoreChoices& choices) {
    if (closing_ || !restore_summary_ || chosen_backup_.empty()) {
        return;
    }
    const auto error = StageRestore(chosen_backup_, IslandDataDirectory(), choices,
                                    restore_summary_->source_sha256);
    if (!error) {
        CancelBackupRestore();
    }
    backup_status_ = error.value_or(std::string(kRestoreStaged));
    ScheduleLocalPagesRender();
}

void BrowserWindow::CancelBackupRestore() {
    chosen_backup_.clear();
    restore_summary_.reset();
    backup_status_.clear();
}

}  // namespace island
