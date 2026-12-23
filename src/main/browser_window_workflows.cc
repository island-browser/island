#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

#include "browser_window.h"
#include "include/base/cef_bind.h"
#include "include/cef_string_visitor.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"

namespace island {
namespace {
std::int64_t Timestamp() {
    using Clock = std::chrono::system_clock;
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
        .count();
}

std::tm LocalTime() {
    const auto now = std::time(nullptr);
    std::tm result{};
#ifdef _WIN32
    localtime_s(&result, &now);
#else
    localtime_r(&now, &result);
#endif
    return result;
}

class SnapshotVisitor final : public CefStringVisitor {
  public:
    explicit SnapshotVisitor(std::function<void(std::string)> callback)
        : callback_(std::move(callback)) {}
    void Visit(const CefString& text) override {
        CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                                [](std::function<void(std::string)> callback, std::string value) {
                                    callback(std::move(value));
                                },
                                callback_, text.ToString())));
    }

  private:
    std::function<void(std::string)> callback_;
    IMPLEMENT_REFCOUNTING(SnapshotVisitor);
};

CefRefPtr<CefFrame> ApprovedFrame(Space& space, const TabCollection& project,
                                  const ProjectWorkflow& workflow) {
    if (!project.members.contains(workflow.tab)) return nullptr;
    auto* tab = space.FindTab(workflow.tab);
    if (!tab || !tab->browser() || tab->browser()->IsLoading()) return nullptr;
    auto frame = tab->browser()->GetMainFrame();
    if (!frame || !frame->IsValid() || frame->GetURL().ToString() != workflow.url) return nullptr;
    return frame;
}
}  // namespace

bool BrowserWindow::HandleWorkflow(const json::Value& message, std::string id) {
    if (closing_ || spaces_.empty()) return false;
    auto& space = active_space();
    if (message.StringOr("space_id", "") != std::to_string(space.id().value)) return false;
    const auto name = message.StringOr("original", "");
    const auto* project = space.workspace().Find(name);
    auto* rows = space.workspace().WorkflowsFor(name);
    if (!project || !rows) return false;
    const auto action = message.StringOr("action", "");
    if (action == "create") {
        using json::Value;
        if (!message.BoolOr("allow", false) || rows->size() >= 16) return false;
        auto data =
            Value::MakeObject().Set("id", Value::String(id)).Set("enabled", Value::Bool(true));
        for (const auto* key : {"tab", "trigger", "title", "url"})
            data.Set(key, Value::String(std::string(message.StringOr(key, ""))));
        auto row = ProjectWorkflow::Decode(data);
        if (!row || !ApprovedFrame(space, *project, *row)) return false;
        row->Record("Created", Timestamp());
        rows->push_back(std::move(*row));
        if (rows->back().trigger == "change") CaptureWorkflow(space, *project, rows->back(), false);
    } else {
        const std::string key(message.StringOr("id", ""));
        auto it =
            std::find_if(rows->begin(), rows->end(), [&](const auto& w) { return w.id == key; });
        if (it == rows->end()) return false;
        if (action == "run") {
            if (!it->enabled || !ApprovedFrame(space, *project, *it)) return false;
            CaptureWorkflow(space, *project, *it, true);
            return true;
        }
        if (action == "remove") {
            rows->erase(it);
        } else if (action == "pause" || action == "resume") {
            if (action == "resume" && !ApprovedFrame(space, *project, *it)) return false;
            it->enabled = action == "resume";
            it->Record(it->enabled ? "Resumed" : "Paused", Timestamp());
        } else
            return false;
        workflow_requests_.erase(key);
    }
    MarkSessionDirty();
    return true;
}

void BrowserWindow::CheckWorkflows() {
    const auto local = LocalTime();
    for (auto& space : spaces_) {
        for (const auto& tab : space.tabs()) {
            const auto* group = space.workspace().ForTab(tab.id());
            if (!group || !group->project) continue;
            for (const auto& row : group->workflows)
                if (row.tab == tab.id() && row.Due(local))
                    CaptureWorkflow(space, *group, row, false);
        }
    }
}

void BrowserWindow::CaptureWorkflow(Space& space, const TabCollection& project,
                                    const ProjectWorkflow& workflow, bool manual) {
    auto frame = ApprovedFrame(space, project, workflow);
    if (!frame) return;
    const auto token = ++next_workflow_request_;
    workflow_requests_[workflow.id] = token;
    frame->GetText(
        new SnapshotVisitor([self = CefRefPtr<BrowserWindow>(this), space_id = space.id(),
                             name = project.name, workflow, token, manual](std::string text) {
            self->FinishWorkflow(space_id, name, workflow, token, manual, std::move(text));
        }));
}

void BrowserWindow::FinishWorkflow(SpaceId space_id, std::string project, ProjectWorkflow workflow,
                                   std::uint64_t token, bool manual, std::string text) {
    auto pending = workflow_requests_.find(workflow.id);
    if (closing_ || pending == workflow_requests_.end() || pending->second != token) return;
    workflow_requests_.erase(pending);
    for (auto& space : spaces_) {
        if (space.id() != space_id) continue;
        auto* rows = space.workspace().WorkflowsFor(project);
        if (!rows || !ApprovedFrame(space, *space.workspace().Find(project), workflow)) return;
        for (auto& row : *rows) {
            if (row.id != workflow.id || !row.enabled || row.tab != workflow.tab ||
                row.url != workflow.url)
                continue;
            if (!manual && !row.Changed(text)) return;
            const auto now = Timestamp();
            if (text.empty() || reports_.reports.size() >= ReportState::kMaxReports) {
                row.enabled = false;
                row.Record(text.empty() ? "Paused: empty page" : "Paused: reports full", now);
            } else {
                ResearchReport report;
                report.title = row.title;
                report.question = row.url;
                ReportStore::AddSource(report.sources, row.url);
                report.created_ms = now;
                report.markdown = ProjectWorkflow::Snapshot(text);
                auto next = reports_;
                const auto saved = ReportStore::Add(next, std::move(report));
                if (reports_path_.empty() ||
                    ReportStore::Save(reports_path_, next) != ReportError::kNone) {
                    row.enabled = false;
                    row.Record("Paused: save failed", now);
                } else {
                    reports_ = std::move(next);
                    space.workspace().LinkReport(project, reports_, saved);
                    row.Complete(text, LocalTime(), now);
                }
            }
            MarkSessionDirty();
            ScheduleLocalPagesRender();
            return;
        }
    }
}
}  // namespace island
