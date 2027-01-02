#ifndef ISLAND_WORKSPACE_H_
#define ISLAND_WORKSPACE_H_

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "project_workflow.h"
#include "tab_id.h"

namespace island {
namespace json {
struct Value;
}

struct ReportState;

struct ProjectMemory {
    bool automatic = false;
    std::vector<std::string> entries;
    std::vector<std::string> history;

    bool Apply(std::string_view action, std::string_view text);
    bool operator==(const ProjectMemory&) const = default;
};

// Membership refers to ordinary tab IDs, independently of research parentage.
struct TabCollection {
    std::string name;
    bool project = false;
    bool collapsed = false;
    // A folder of pinned tabs. It is not a group or a project, and a tab is in only one of them.
    bool folder = false;
    std::set<TabId> members;
    std::string notes;
    std::set<std::string> reports;
    ProjectMemory memory;
    std::vector<ProjectWorkflow> workflows;
    std::int64_t last_used = 0;

    bool operator==(const TabCollection&) const = default;
};

class Workspace {
  public:
    [[nodiscard]] const TabCollection* Find(std::string_view name) const;
    [[nodiscard]] const TabCollection* ForTab(TabId id) const;
    [[nodiscard]] bool Apply(const json::Value& change, const std::set<TabId>& available);
    bool RememberQuestion(std::string_view name, std::string_view question);
    bool LinkReport(std::string_view name, const ReportState& reports, const std::string& id);
    std::vector<ProjectWorkflow>* WorkflowsFor(std::string_view project);
    bool TouchProject(std::string_view name);
    [[nodiscard]] std::vector<const TabCollection*> RecentProjects() const;
    // Folders share the names and the one-collection-per-tab rule with groups and projects.
    // MoveToFolder creates the folder when no collection has the name.
    bool MoveToFolder(TabId id, std::string_view name);
    bool RemoveFromFolder(TabId id);
    bool RenameFolder(std::string_view name, std::string_view next);
    bool DeleteFolder(std::string_view name);
    // Takes out of every folder the tabs that are not in `pinned`.
    void KeepFolderMembers(const std::set<TabId>& pinned);
    [[nodiscard]] std::vector<std::string> FolderNames() const;
    // A name no collection has: "New folder", "New folder 2", ...
    [[nodiscard]] std::string NewFolderName() const;
    void Detach(TabId id);
    void Retain(const std::set<TabId>& available);
    [[nodiscard]] json::Value Encode() const;
    static Workspace Decode(const json::Value& data, const std::set<TabId>& available);
    bool operator==(const Workspace&) const = default;

  private:
    void DropEmpty();

    std::vector<TabCollection> collections_;
};

}  // namespace island
#endif
