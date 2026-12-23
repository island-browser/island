#include "project_runs.h"

#include <algorithm>
#include <utility>

#include "agent_context.h"

namespace island {
using json::Value;

void ProjectRuns::Run::Stop() {
    agent_name = session->agent_name();
    session->Stop();
}

std::string ProjectRuns::Run::State() const {
    if (!outcome.empty()) return outcome;
    if (session->state() == agent::AcpState::kFailed) return "failed";
    if (session->pending_permission_count()) return "waiting";
    if (session->busy()) return "running";
    const auto& reason = session->transcript().last_turn_end();
    if (reason == "cancelled") return "cancelled";
    if (!session->error().empty() || reason == "error") return "failed";
    return "done";
}

void ProjectRuns::Start(SpaceId space, std::string project, std::string question,
                        std::string context, std::vector<std::string> sources,
                        agent::AgentSessionConfig config, agent::AgentSession::Dispatcher dispatch,
                        agent::AgentSession::ChangeCallback changed) {
    config.mcp_servers.clear();
    auto session = std::make_unique<agent::AgentSession>(std::move(dispatch), std::move(changed));
    session->Configure(std::move(config));
    selected_ = "project-" + std::to_string(next_id_++);
    auto& run = runs_[selected_];
    run = {space, std::move(project), std::move(question), std::move(session), {}, {},
           {},    std::move(sources)};
    if (!run.session->Send(run.question, std::move(context))) run.outcome = "failed";
}

std::optional<ProjectRuns::Answer> ProjectRuns::ReadAnswer(std::string_view id) const {
    const auto it = runs_.find(id);
    if (it == runs_.end() || it->second.session->busy()) return std::nullopt;
    const auto& run = it->second;
    Answer answer{run.space, run.project, run.question, {}, run.sources};
    for (const auto& item : run.session->transcript().items()) {
        if (item.kind != agent::TranscriptItem::Kind::kAgent) continue;
        if (!answer.markdown.empty()) answer.markdown += "\n\n";
        answer.markdown += item.text;
    }
    if (answer.markdown.empty()) return std::nullopt;
    return answer;
}

void ProjectRuns::Saved(std::string report_id) {
    if (auto it = runs_.find(selected_); it != runs_.end())
        it->second.report_id = std::move(report_id);
}

// Called after the ACP callback has unwound. A completed answer remains
// available for review without keeping an idle provider process alive.
void ProjectRuns::Reap() {
    for (auto& [id, run] : runs_) {
        if (!run.outcome.empty() ||
            (run.session->busy() && run.session->state() != agent::AcpState::kFailed))
            continue;
        run.outcome = run.State();
        run.Stop();
    }
}

bool ProjectRuns::Open(SpaceId space, std::string_view id) {
    const auto it = runs_.find(id);
    if (it == runs_.end() || it->second.space != space) return false;
    selected_ = id;
    return true;
}

void ProjectRuns::Handle(const Value& message) {
    const auto action = message.StringOr("action", "");
    const auto it = runs_.find(message.StringOr("id", ""));
    if (it == runs_.end()) return;
    auto& run = it->second;
    if (action == "open") {
        selected_ = it->first;
    } else if (action == "stop" && run.session->busy()) {
        run.outcome = "cancelled";
        run.session->Cancel();
        run.Stop();
    } else if (selected_ == it->first) {
        if (action == "close") {
            CloseDetails();
        } else if (action == "remove" && !run.session->busy()) {
            CloseDetails();
            runs_.erase(it);
        } else if (action == "permission" && run.session->pending_permission_count()) {
            const auto request = message.IntOr("request", -1);
            const auto option = message.StringOr("option", "");
            for (const auto& item : run.session->transcript().items()) {
                if (item.kind != agent::TranscriptItem::Kind::kPermission ||
                    !item.resolution.empty() || item.request_id != request)
                    continue;
                if (std::any_of(item.options.begin(), item.options.end(),
                                [&](const auto& value) { return value.id == option; })) {
                    run.session->ResolvePermission(request, std::string(option));
                }
                return;
            }
        }
    }
}

void ProjectRuns::Rename(SpaceId space, std::string_view original, std::string_view name) {
    for (auto& [id, run] : runs_) {
        if (run.space == space && run.project == original) run.project = name;
    }
}

void ProjectRuns::Remove(SpaceId space, std::string_view project) {
    std::erase_if(runs_, [&](const auto& entry) {
        const auto& run = entry.second;
        return run.space == space && (project.empty() || run.project == project);
    });
    if (!runs_.contains(selected_)) CloseDetails();
}

void ProjectRuns::Append(Value& list, SpaceId space, bool live_only) const {
    for (const auto& [id, run] : runs_) {
        if (live_only && (space != run.space || !run.session->busy())) continue;
        list.Push(Value::MakeObject()
                      .Set("id", Value::String(id))
                      .Set("space_id", Value::String(std::to_string(run.space.value)))
                      .Set("project", Value::String(run.project))
                      .Set("title", Value::String(std::string(ClipUtf8(run.question, 160))))
                      .Set("state", Value::String(run.State()))
                      .Set("independent", Value::Bool(true)));
    }
}

Value ProjectRuns::Details() const {
    const auto it = runs_.find(selected_);
    if (it == runs_.end()) return Value::Null();
    const auto& run = it->second;
    auto items = json::Parse(run.session->transcript().ToJson()).value_or(Value::MakeArray());
    std::erase_if(items.array_val,
                  [](const Value& item) { return item.StringOr("kind", "") == "thought"; });
    return Value::MakeObject()
        .Set("id", Value::String(selected_))
        .Set("space_id", Value::String(std::to_string(run.space.value)))
        .Set("question", Value::String(run.question))
        .Set("report_id", Value::String(run.report_id))
        .Set("project", Value::String(run.project))
        .Set("state", Value::String(run.State()))
        .Set("agent",
             Value::String(run.agent_name.empty() ? run.session->agent_name() : run.agent_name))
        .Set("error", Value::String(run.session->error()))
        .Set("items", std::move(items));
}

}  // namespace island
