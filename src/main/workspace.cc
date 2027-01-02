#include "workspace.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <utility>

#include "json_util.h"
#include "report_store.h"

namespace island {
namespace {
using json::Value;

constexpr std::size_t kMaxEntries = 32;
constexpr std::size_t kMaxHistory = 50;

std::int64_t NowMillis() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

bool ValidEntry(std::string_view text) {
    return text.size() <= 1024 && text.find_first_not_of(" \t\n\r") != std::string_view::npos &&
           text.find('\0') == std::string_view::npos;
}

Value Strings(const std::vector<std::string>& values) {
    auto result = Value::MakeArray();
    for (const auto& text : values) result.Push(Value::String(text));
    return result;
}

ProjectMemory ReadMemory(const Value& record) {
    ProjectMemory result;
    result.automatic = record.BoolOr("auto_memory", false);
    if (const auto* entries = record.FindMember("memory"); entries && entries->IsArray()) {
        for (const auto& entry : entries->array_val) {
            if (result.entries.size() >= kMaxEntries) break;
            if (entry.IsString() && ValidEntry(entry.string_val) &&
                std::find(result.entries.begin(), result.entries.end(), entry.string_val) ==
                    result.entries.end())
                result.entries.push_back(entry.string_val);
        }
    }
    if (const auto* log = record.FindMember("memory_log"); log && log->IsArray()) {
        for (const auto& event : log->array_val) {
            if (result.history.size() >= kMaxHistory) break;
            if (event.IsString() && event.string_val.size() <= 64)
                result.history.push_back(event.string_val);
        }
    }
    return result;
}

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

bool ProjectMemory::Apply(std::string_view action, std::string_view text) {
    const auto it = std::find(entries.begin(), entries.end(), text);
    if (action == "approve" || action == "automatic") {
        if ((action == "automatic" && !automatic) || !ValidEntry(text) ||
            entries.size() >= kMaxEntries || it != entries.end())
            return false;
        entries.emplace_back(text);
    } else if (action == "forget") {
        if (it == entries.end()) return false;
        entries.erase(it);
    } else if (action == "enable" || action == "disable") {
        automatic = action == "enable";
    } else {
        return false;
    }
    // Never keep a second copy of deleted content in the activity log.
    history.push_back(std::to_string(NowMillis()) + " " + std::string(action));
    if (history.size() > kMaxHistory) history.erase(history.begin());
    return true;
}

bool Workspace::RememberQuestion(std::string_view name, std::string_view question) {
    for (auto& group : collections_) {
        if (group.project && group.name == name) return group.memory.Apply("automatic", question);
    }
    return false;
}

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

static void PauseMissingSources(TabCollection& group) {
    for (auto& workflow : group.workflows) {
        if (workflow.enabled && !group.members.contains(workflow.tab)) {
            workflow.enabled = false;
            workflow.Record("Source removed", NowMillis());
        }
    }
}

void Workspace::Retain(const std::set<TabId>& available) {
    for (auto& group : collections_) {
        std::erase_if(group.members, [&](TabId id) { return !available.contains(id); });
        PauseMissingSources(group);
    }
    std::erase_if(collections_, [](const auto& g) { return !g.project && g.members.empty(); });
}

bool Workspace::LinkReport(std::string_view name, const ReportState& reports,
                           const std::string& id) {
    if (!ReportStore::Find(reports, id)) return false;
    for (auto& group : collections_) {
        if (!group.project || group.name != name) continue;
        std::erase_if(group.reports,
                      [&](const auto& old) { return !ReportStore::Find(reports, old); });
        group.reports.insert(id);
        group.last_used = NowMillis();
        return true;
    }
    return false;
}

std::vector<ProjectWorkflow>* Workspace::WorkflowsFor(std::string_view project) {
    for (auto& group : collections_) {
        if (group.project && group.name == project) return &group.workflows;
    }
    return nullptr;
}

bool Workspace::TouchProject(std::string_view name) {
    for (auto& group : collections_) {
        if (group.project && group.name == name) {
            group.last_used = NowMillis();
            return true;
        }
    }
    return false;
}

std::vector<const TabCollection*> Workspace::RecentProjects() const {
    std::vector<const TabCollection*> projects;
    for (const auto& group : collections_) {
        if (group.project) projects.push_back(&group);
    }
    std::stable_sort(projects.begin(), projects.end(),
                     [](auto* a, auto* b) { return a->last_used > b->last_used; });
    if (projects.size() > 3) projects.resize(3);
    return projects;
}

void Workspace::DropEmpty() {
    std::erase_if(collections_, [](const auto& g) { return !g.project && g.members.empty(); });
}

bool Workspace::MoveToFolder(TabId id, std::string_view name) {
    const TabCollection* target = Find(name);
    if (!ValidName(name) || (target != nullptr && !target->folder)) return false;
    if (target == nullptr) {
        TabCollection folder;
        folder.name = name;
        folder.folder = true;
        collections_.push_back(std::move(folder));
    }
    for (auto& group : collections_) {
        if (group.name == name) {
            group.members.insert(id);
        } else {
            group.members.erase(id);
            PauseMissingSources(group);
        }
    }
    DropEmpty();
    return true;
}

bool Workspace::RemoveFromFolder(TabId id) {
    const TabCollection* group = ForTab(id);
    if (group == nullptr || !group->folder) return false;
    Detach(id);
    return true;
}

bool Workspace::RenameFolder(std::string_view name, std::string_view next) {
    if (!ValidName(next) || (next != name && Find(next) != nullptr)) return false;
    for (auto& group : collections_) {
        if (group.folder && group.name == name) {
            group.name = next;
            return true;
        }
    }
    return false;
}

bool Workspace::DeleteFolder(std::string_view name) {
    return std::erase_if(collections_,
                         [&](const auto& g) { return g.folder && g.name == name; }) != 0;
}

void Workspace::KeepFolderMembers(const std::set<TabId>& pinned) {
    for (auto& group : collections_) {
        if (group.folder) {
            std::erase_if(group.members, [&](TabId id) { return !pinned.contains(id); });
        }
    }
    DropEmpty();
}

std::vector<std::string> Workspace::FolderNames() const {
    std::vector<std::string> names;
    for (const auto& group : collections_) {
        if (group.folder) names.push_back(group.name);
    }
    return names;
}

std::string Workspace::NewFolderName() const {
    std::string name = "New folder";
    for (int number = 2; Find(name) != nullptr; ++number) {
        name = "New folder " + std::to_string(number);
    }
    return name;
}

void Workspace::Detach(TabId id) {
    for (auto& group : collections_) {
        group.members.erase(id);
        PauseMissingSources(group);
    }
    std::erase_if(collections_, [](const auto& g) { return !g.project && g.members.empty(); });
}

bool Workspace::Apply(const Value& change, const std::set<TabId>& available) {
    const auto operation = change.StringOr("action", "");
    const auto old = change.StringOr("original", "");
    auto found = std::find_if(collections_.begin(), collections_.end(),
                              [&](const auto& g) { return g.name == old; });
    if (!old.empty() && found == collections_.end()) return false;
    if (operation == "memory") {
        const auto method = change.StringOr("method", "");
        return found != collections_.end() && found->project && method != "automatic" &&
               found->memory.Apply(method, change.StringOr("text", ""));
    }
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
    if (found != collections_.end()) {
        next.collapsed = found->collapsed;
        next.folder = found->folder;
        next.memory = found->memory;
        next.workflows = found->workflows;
    }
    if (next.project) {
        next.notes = change.StringOr("notes", "");
        next.last_used = NowMillis();
    }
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
        auto workflows = Value::MakeArray();
        for (const auto& workflow : group.workflows) workflows.Push(workflow.Encode());
        result.Push(Value::MakeObject()
                        .Set("workflows", std::move(workflows))
                        .Set("last_used", Value::Int(group.last_used))
                        .Set("auto_memory", Value::Bool(group.memory.automatic))
                        .Set("memory", Strings(group.memory.entries))
                        .Set("memory_log", Strings(group.memory.history))
                        .Set("reports", std::move(reports))
                        .Set("name", Value::String(group.name))
                        .Set("project", Value::Bool(group.project))
                        .Set("collapsed", Value::Bool(group.collapsed))
                        .Set("folder", Value::Bool(group.folder))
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
    std::set<std::string> workflow_ids;
    for (const auto& record : data.array_val) {
        if (!record.IsObject()) continue;
        TabCollection group;
        group.name = record.StringOr("name", "");
        group.project = record.BoolOr("project", false);
        if (group.project) {
            group.memory = ReadMemory(record);
            group.last_used = record.IntOr("last_used", 0);
        }
        group.collapsed = record.BoolOr("collapsed", false);
        group.folder = !group.project && record.BoolOr("folder", false);
        if (group.project) group.notes = record.StringOr("notes", "");
        if (!ValidName(group.name) || group.notes.size() > 32768 ||
            !ReadMembers(record, available, group, true) || !names.insert(group.name).second)
            continue;
        std::erase_if(group.members, [&](TabId id) { return !assigned.insert(id).second; });
        if (const auto* rows = record.FindMember("workflows");
            group.project && rows && rows->IsArray()) {
            for (const auto& row : rows->array_val) {
                auto workflow = ProjectWorkflow::Decode(row);
                if (workflow && workflow_ids.insert(workflow->id).second) {
                    if (!group.members.contains(workflow->tab)) workflow->enabled = false;
                    group.workflows.push_back(std::move(*workflow));
                }
            }
        }
        if (group.project || !group.members.empty())
            result.collections_.push_back(std::move(group));
    }
    return result;
}
}  // namespace island
