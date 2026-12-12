#ifndef ISLAND_PROJECT_WORKFLOW_H_
#define ISLAND_PROJECT_WORKFLOW_H_

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "json_util.h"
#include "tab_id.h"

namespace island {

// Local snapshots only. No provider, network refresh or background service.
struct ProjectWorkflow {
    std::string id;
    std::string title;
    std::string trigger;
    TabId tab;
    std::string url;
    bool enabled = true;
    int last_day = 0;
    std::string digest;
    std::vector<std::string> log;

    [[nodiscard]] bool Due(const std::tm& local) const;
    [[nodiscard]] bool Changed(std::string_view text) const;
    void Record(std::string_view action, std::int64_t now_ms);
    void Complete(std::string_view text, const std::tm& local, std::int64_t now_ms);
    [[nodiscard]] json::Value Encode() const;
    static std::optional<ProjectWorkflow> Decode(const json::Value& data);
    static std::string Snapshot(std::string_view text);
    bool operator==(const ProjectWorkflow&) const = default;
};

}  // namespace island
#endif
