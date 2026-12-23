#ifndef ISLAND_PROJECT_RUNS_H_
#define ISLAND_PROJECT_RUNS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "agent_session.h"
#include "json_util.h"
#include "tab_id.h"

namespace island {

// Each independent question owns a separate ACP connection. These sessions
// never receive the sidebar's browser endpoint or its task-scoped grants.
class ProjectRuns {
  public:
    void Start(SpaceId space, std::string project, std::string question, std::string context,
               std::vector<std::string> sources, agent::AgentSessionConfig config,
               agent::AgentSession::Dispatcher dispatch,
               agent::AgentSession::ChangeCallback changed);
    struct Answer {
        SpaceId space;
        std::string project;
        std::string question;
        std::string markdown;
        std::vector<std::string> sources;
    };
    [[nodiscard]] std::optional<Answer> ReadAnswer(std::string_view id) const;
    bool Selects(std::string_view id) const { return selected_ == id; }
    void Saved(std::string report_id);
    void Reap();
    bool Open(SpaceId space, std::string_view id);
    void Handle(const json::Value& message);
    void Rename(SpaceId space, std::string_view original, std::string_view name);
    void Remove(SpaceId space, std::string_view project = {});
    void CloseDetails() { selected_.clear(); }
    void Append(json::Value& list, SpaceId space, bool live_only) const;
    [[nodiscard]] json::Value Details() const;
    [[nodiscard]] bool empty() const { return runs_.empty(); }

  private:
    struct Run {
        SpaceId space;
        std::string project;
        std::string question;
        std::unique_ptr<agent::AgentSession> session;
        std::string outcome;
        std::string report_id;
        std::string agent_name;
        std::vector<std::string> sources;
        void Stop();
        [[nodiscard]] std::string State() const;
    };
    std::map<std::string, Run, std::less<>> runs_;
    std::string selected_;
    std::size_t next_id_ = 1;
};

}  // namespace island
#endif
