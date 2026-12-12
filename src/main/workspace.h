#ifndef ISLAND_WORKSPACE_H_
#define ISLAND_WORKSPACE_H_

#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "tab_id.h"

namespace island {
namespace json {
struct Value;
}

// Membership refers to ordinary tab IDs, independently of research parentage.
struct TabCollection {
    std::string name;
    bool project = false;
    bool collapsed = false;
    std::set<TabId> members;
    std::string notes;
    std::set<std::string> reports;

    bool operator==(const TabCollection&) const = default;
};

class Workspace {
  public:
    [[nodiscard]] const TabCollection* Find(std::string_view name) const;
    [[nodiscard]] const TabCollection* ForTab(TabId id) const;
    [[nodiscard]] bool Apply(const json::Value& change, const std::set<TabId>& available);
    void Detach(TabId id);
    void Retain(const std::set<TabId>& available);
    [[nodiscard]] json::Value Encode() const;
    static Workspace Decode(const json::Value& data, const std::set<TabId>& available);
    bool operator==(const Workspace&) const = default;

  private:
    std::vector<TabCollection> collections_;
};

}  // namespace island
#endif
