// What keeps a busy tab awake: camera or microphone capture, and the agent's current task. The
// rules of tab sleep live in tab_sleep_policy.h.

#include <algorithm>
#include <vector>

#include "browser_window.h"
#include "include/wrapper/cef_helpers.h"

namespace island {

void BrowserWindow::OnMediaAccessChange(CefRefPtr<CefBrowser> browser, bool has_video_access,
                                        bool has_audio_access) {
    CEF_REQUIRE_UI_THREAD();
    Tab* tab = closing_ ? nullptr : FindTabByBrowser(browser);
    if (tab == nullptr) {
        return;
    }
    const bool capturing = has_video_access || has_audio_access;
    if (tab->capturing() && !capturing) {
        // The idle time counts from the end of the call, not from when the tab was last shown.
        sleep_policy_.Touch(tab->id(), TabSleepPolicy::Clock::now());
    }
    tab->SetCapturing(capturing);
}

void BrowserWindow::NoteAgentTaskTab(TabId tab) {
    agent_task_tabs_.insert(tab.value);
    sleep_policy_.Touch(tab, TabSleepPolicy::Clock::now());
}

bool BrowserWindow::AgentTaskUses(TabId tab) const {
    // The tabs a person chose for "Collect from tabs" are needed before the agent reads them,
    // also while the task waits its turn.
    for (const agent::AgentTask& task : agent_queue_.tasks()) {
        const bool live = task.state == agent::TaskState::kQueued ||
                          task.state == agent::TaskState::kRunning ||
                          task.state == agent::TaskState::kWaitingForYou;
        const auto chosen = collect_tabs_.find(task.context);
        if (live && task.kind == agent::TaskKind::kCollect && chosen != collect_tabs_.end() &&
            std::ranges::find(chosen->second, tab) != chosen->second.end()) {
            return true;
        }
    }
    if (agent_queue_.current() == nullptr && !AgentTurnOpen()) {
        return false;
    }
    if (agent_task_tabs_.contains(tab.value) || agent_tab_id_ == tab) {
        return true;
    }
    // A research reads its branch pages long after it opened them in the background.
    return research_.has_value() && std::ranges::any_of(plan_node_tabs_, [tab](const auto& entry) {
               return entry.second == tab;
           });
}

std::vector<TabId> BrowserWindow::ExpiredSleepTabs(TabSleepPolicy::Clock::time_point now) {
    for (const TabSleepInput& input : CollectSleepInputs()) {
        // A busy tab's idle time starts when it stops being busy.
        if (input.capturing || input.agent_busy) {
            sleep_policy_.Touch(input.id, now);
        }
    }
    return sleep_policy_.Expired(CollectSleepInputs(), now);
}

}  // namespace island
