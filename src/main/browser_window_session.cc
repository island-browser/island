#include "include/views/cef_window.h"

#include "browser_window.h"

#include <chrono>
#include <filesystem>
#include <utility>

#include "include/base/cef_bind.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

CefRefPtr<BrowserWindow> BrowserWindow::CreatePersistingForTest(
    std::string initial_url, std::filesystem::path session_path) {
    CEF_REQUIRE_UI_THREAD();
    return CefRefPtr<BrowserWindow>(new BrowserWindow(
        std::move(initial_url), true, std::move(session_path), /*enable_ui_tasks=*/false));
}

bool BrowserWindow::RestoreSession() {
    const LoadResult loaded = SessionStore::Load(session_path_);
    if (loaded.error != SessionError::kNone) {
        std::error_code error;
        const bool exists = std::filesystem::exists(session_path_, error);
        session_loaded_for_web_data_ =
            loaded.error == SessionError::kFileReadError && !exists && !error;
    }
    if (loaded.error == SessionError::kParseError || loaded.error == SessionError::kSchemaError ||
        loaded.error == SessionError::kVersionMismatch) {
        session_load_error_ = loaded.error;
    }
    return loaded.error == SessionError::kNone && !loaded.state.spaces.empty() &&
           RestoreSessionState(loaded.state);
}

bool BrowserWindow::SaveSession() {
    ++session_save_requests_;
    if (session_load_error_.has_value()) {
        auto backup = session_path_;
        backup += ".invalid.bak";
        auto temporary = backup;
        temporary += ".tmp";
        std::error_code error;
        std::filesystem::copy_file(session_path_, temporary,
                                   std::filesystem::copy_options::overwrite_existing, error);
        if (!error) {
            std::filesystem::rename(temporary, backup, error);
        }
        if (error) {
            std::filesystem::remove(temporary, error);
            return false;
        }
        session_load_error_.reset();
    }
    return SessionStore::Save(session_path_, BuildSessionState()) == SessionError::kNone;
}

void BrowserWindow::MarkSessionDirty() {
    if (!persist_session_ || closing_) {
        return;
    }
    ++session_dirty_marks_;
    session_save_scheduler_.MarkDirty(
        session_save_time_for_test_.value_or(SessionSaveScheduler::Clock::now()));
    ScheduleSessionSave();
}

void BrowserWindow::ScheduleSessionSave() {
    const auto deadline = session_save_scheduler_.deadline();
    if (!deadline || session_save_task_pending_ || !ui_tasks_enabled_for_test_) {
        return;
    }
    const auto delay = std::chrono::ceil<std::chrono::milliseconds>(
        *deadline - SessionSaveScheduler::Clock::now());
    session_save_task_pending_ = CefPostDelayedTask(
        TID_UI, CefCreateClosureTask(base::BindOnce(&BrowserWindow::RunSessionSave,
                                                  CefRefPtr<BrowserWindow>(this))),
        delay.count());
}

void BrowserWindow::RunSessionSave() {
    session_save_task_pending_ = false;
    if (closing_) {
        return;
    }
    const auto now = session_save_time_for_test_.value_or(SessionSaveScheduler::Clock::now());
    if (session_save_scheduler_.Due(now)) {
        session_save_scheduler_.SaveFinished(SaveSession());
    }
    ScheduleSessionSave();
}

void BrowserWindow::AdvanceSessionSaveClockForTest(std::chrono::milliseconds elapsed) {
    session_save_time_for_test_ =
        session_save_time_for_test_.value_or(SessionSaveScheduler::Clock::now()) + elapsed;
    RunSessionSave();
}

}  // namespace island
