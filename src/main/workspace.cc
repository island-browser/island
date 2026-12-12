#include "workspace.h"

#include <algorithm>
#include <charconv>
#include <utility>

#include "json_util.h"
#include "report_store.h"

namespace island {
namespace {
using json::Value;

bool ValidName(std::string_view name) {
    return !name.empty() && name.size() <= 160 && name.front() != ' ' && name.back() != ' ' &&
           std::none_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32; });
}

// Decimal strings preserve all bits when crossing the JavaScript bridge.
bool ReadMembers(const Value& data, const std::set<TabId>& available, TabCollection& out,
                 bool restoring) {
    const auto* members = data.FindMember("members");
    if (!members || !members->IsArray()) return false;
    for (const auto& member : members->array_val) {
        if (!member.IsString()) return false;
        TabId id;
        const auto& text = member.string_val;
        const auto* end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, id.value);
        if (result.ec != std::errc{} || result.ptr != end || id.value == 0) return false;
        if (available.contains(id)) {
            out.members.insert(id);
        } else if (!restoring) {
            return false;
        }
    }
    if (const auto* links = data.FindMember("reports"); links && out.project) {
        if (!links->IsArray() || links->array_val.size() > ReportState::kMaxReports) return false;
        for (const auto& link : links->array_val) {
            if (!link.IsString() || !ReportStore::IsValidId(link.string_val)) return false;
            out.reports.insert(link.string_val);
        }
    }
    return out.project || !out.members.empty();
}
}  // namespace

const TabCollection* Workspace::Find(std::string_view name) const {
    for (const auto& group : collections_) {
        if (group.name == name) return &group;
    }
    return nullptr;
}

const TabCollection* Workspace::ForTab(TabId id) const {
    for (const auto& group : collections_) {
        if (group.members.contains(id)) return &group;
    }
    return nullptr;
}

void Workspace::Retain(const std::set<TabId>& available) {
    for (auto& group : collections_) {
        std::erase_if(group.members, [&](TabId id) { return !available.contains(id); });
    }
    std::erase_if(collections_, [](const auto& g) { return !g.project && g.members.empty(); });
}

void Workspace::Detach(TabId id) {
    for (auto& group : collections_) group.members.erase(id);
    std::erase_if(collections_, [](const auto& g) { return !g.project && g.members.empty(); });
}

bool Workspace::Apply(const Value& change, const std::set<TabId>& available) {
    const auto operation = change.StringOr("action", "");
    const auto old = change.StringOr("original", "");
    auto found = std::find_if(collections_.begin(), collections_.end(),
                              [&](const auto& g) { return g.name == old; });
    if (!old.empty() && found == collections_.end()) return false;
    if (operation == "remove" || operation == "fold") {
        if (found == collections_.end()) return false;
        if (operation == "remove") {
            collections_.erase(found);
        } else {
            found->collapsed = !found->collapsed;
        }
        return true;
    }
    if (operation != "save") return false;
    TabCollection next;
    next.name = change.StringOr("name", "");
    next.project = found == collections_.end() ? change.BoolOr("project", false) : found->project;
    if (found != collections_.end()) next.collapsed = found->collapsed;
    if (next.project) next.notes = change.StringOr("notes", "");
    if (!ValidName(next.name) || next.notes.size() > 32768 ||
        !ReadMembers(change, available, next, false))
        return false;
    for (const auto& group : collections_) {
        if (group.name == next.name && group.name != old) return false;
    }
    // Validate the entire edit before moving any tab out of its previous collection.
    for (auto& group : collections_) {
        for (TabId id : next.members) group.members.erase(id);
    }
    if (found == collections_.end()) {
        collections_.push_back(std::move(next));
    } else {
        *found = std::move(next);
    }
    Retain(available);
    return true;
}

Value Workspace::Encode() const {
    auto result = Value::MakeArray();
    for (const auto& group : collections_) {
        auto members = Value::MakeArray();
        for (TabId id : group.members) members.Push(Value::String(std::to_string(id.value)));
        auto reports = Value::MakeArray();
        for (const auto& id : group.reports) reports.Push(Value::String(id));
        result.Push(Value::MakeObject()
                        .Set("reports", std::move(reports))
                        .Set("name", Value::String(group.name))
                        .Set("project", Value::Bool(group.project))
                        .Set("collapsed", Value::Bool(group.collapsed))
                        .Set("notes", Value::String(group.notes))
                        .Set("members", std::move(members)));
    }
    return result;
}

Workspace Workspace::Decode(const Value& data, const std::set<TabId>& available) {
    Workspace result;
    if (!data.IsArray()) return result;
    std::set<std::string> names;
    std::set<TabId> assigned;
    for (const auto& record : data.array_val) {
        if (!record.IsObject()) continue;
        TabCollection group;
        group.name = record.StringOr("name", "");
        group.project = record.BoolOr("project", false);
        group.collapsed = record.BoolOr("collapsed", false);
        if (group.project) group.notes = record.StringOr("notes", "");
        if (!ValidName(group.name) || group.notes.size() > 32768 ||
            !ReadMembers(record, available, group, true) || !names.insert(group.name).second)
            continue;
        std::erase_if(group.members, [&](TabId id) { return !assigned.insert(id).second; });
        if (group.project || !group.members.empty())
            result.collections_.push_back(std::move(group));
    }
    return result;
}
}  // namespace island
