#include "project_workflow.h"

#include <algorithm>
#include <charconv>
#include <utility>

#include "agent_context.h"
#include "sha256.h"
#include "start_tiles.h"

namespace island {
namespace {
int Day(const std::tm& local) {
    return (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
}
constexpr std::size_t kMaxEvents = 30;
}  // namespace

bool ProjectWorkflow::Due(const std::tm& local) const {
    if (!enabled) return false;
    if (trigger == "change") return true;
    if (local.tm_hour < 9 || Day(local) <= last_day) return false;
    return trigger == "daily" || (trigger == "monday" && local.tm_wday == 1);
}

bool ProjectWorkflow::Changed(std::string_view text) const {
    return trigger != "change" || digest != Sha256::HexOf(text);
}

void ProjectWorkflow::Record(std::string_view action, std::int64_t now_ms) {
    log.push_back(std::to_string(now_ms) + " " + std::string(action));
    if (log.size() > kMaxEvents) log.erase(log.begin());
}

void ProjectWorkflow::Complete(std::string_view text, const std::tm& local, std::int64_t now_ms) {
    last_day = Day(local);
    digest = Sha256::HexOf(text);
    Record("Saved report", now_ms);
}

std::string ProjectWorkflow::Snapshot(std::string_view text) {
    // Treat captured text as literal content even if the page includes Markdown.
    const auto excerpt = ClipUtf8(text, 64 * 1024);
    std::size_t width = 3;
    std::size_t run = 0;
    for (char c : excerpt) {
        run = c == '`' ? run + 1 : 0;
        width = std::max(width, run + 1);
    }
    const std::string fence(width, '`');
    auto markdown = fence + "\n" + std::string(excerpt) + "\n" + fence;
    if (excerpt.size() < text.size()) markdown += "\n\nExcerpt limited to 64 KiB.";
    return markdown;
}

json::Value ProjectWorkflow::Encode() const {
    using json::Value;
    auto history = Value::MakeArray();
    for (const auto& event : log) history.Push(Value::String(event));
    return Value::MakeObject()
        .Set("id", Value::String(id))
        .Set("title", Value::String(title))
        .Set("trigger", Value::String(trigger))
        .Set("tab", Value::String(std::to_string(tab.value)))
        .Set("url", Value::String(url))
        .Set("enabled", Value::Bool(enabled))
        .Set("last_day", Value::Int(last_day))
        .Set("digest", Value::String(digest))
        .Set("log", std::move(history));
}

std::optional<ProjectWorkflow> ProjectWorkflow::Decode(const json::Value& data) {
    ProjectWorkflow result;
    result.id = data.StringOr("id", "");
    result.title = data.StringOr("title", "");
    result.trigger = data.StringOr("trigger", "");
    result.url = data.StringOr("url", "");
    result.enabled = data.BoolOr("enabled", false);
    const auto day = data.IntOr("last_day", 0);
    result.digest = data.StringOr("digest", "");
    const auto tab = data.StringOr("tab", "");
    if (tab.empty() || result.id.empty() || result.id.size() > 64 || result.title.size() > 160 ||
        result.title.find_first_not_of(" \t\r\n") == std::string::npos ||
        result.url.size() > 8192 || !IsWebTileUrl(result.url) ||
        (result.trigger != "change" && result.trigger != "daily" && result.trigger != "monday") ||
        day < 0 || day > 99991231 || result.digest.size() > 64)
        return std::nullopt;
    const auto parsed = std::from_chars(tab.data(), tab.data() + tab.size(), result.tab.value);
    if (parsed.ec != std::errc{} || parsed.ptr != tab.data() + tab.size() || !result.tab.value)
        return std::nullopt;
    result.last_day = static_cast<int>(day);
    if (const auto* events = data.FindMember("log"); events && events->IsArray()) {
        for (const auto& event : events->array_val) {
            if (result.log.size() == kMaxEvents) break;
            if (event.IsString() && event.string_val.size() <= 120)
                result.log.push_back(event.string_val);
        }
    }
    return result;
}
}  // namespace island
