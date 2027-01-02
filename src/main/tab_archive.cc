#include "tab_archive.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

#include "json_util.h"

namespace island {
namespace {

bool KeepDamaged(const std::filesystem::path& path) {
    std::error_code error;
    for (int number = 1; number <= 100; ++number) {
        std::filesystem::path kept = path.parent_path() / path.stem();
        kept += ".damaged-" + std::to_string(number) + path.extension().string();
        if (std::filesystem::exists(kept, error) || error) continue;
        std::filesystem::rename(path, kept, error);
        return !error;
    }
    return false;
}

}  // namespace

TabArchive TabArchive::Load(const std::filesystem::path& path) {
    TabArchive archive;
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        std::error_code error;
        archive.writable_ = !std::filesystem::exists(path, error) && !error;
        return archive;
    }
    const std::string content{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const std::optional<json::Value> root = json::Parse(content);
    const json::Value* tabs = root ? root->FindMember("tabs") : nullptr;
    if (tabs == nullptr || !tabs->IsArray()) {
        in.close();
        archive.writable_ = KeepDamaged(path);
        return archive;
    }
    for (const json::Value& item : tabs->array_val) {
        const json::Value* id = item.IsObject() ? item.FindMember("id") : nullptr;
        const json::Value* space = item.IsObject() ? item.FindMember("space_id") : nullptr;
        const json::Value* at = item.IsObject() ? item.FindMember("archived_ms") : nullptr;
        if (id == nullptr || !id->IsInt() || space == nullptr || !space->IsInt() || at == nullptr ||
            !at->IsInt()) {
            continue;
        }
        ArchivedTab tab{.id = static_cast<std::uint64_t>(id->int_val),
                        .space_id = static_cast<std::uint64_t>(space->int_val),
                        .url = std::string(item.StringOr("url", "")),
                        .title = std::string(item.StringOr("title", "")),
                        .archived_ms = at->int_val,
                        .custom_title = std::string(item.StringOr("custom_title", ""))};
        const bool web = tab.url.starts_with("http://") || tab.url.starts_with("https://");
        if (web && archive.tabs_.size() < kMaxEntries) {
            archive.tabs_.push_back(std::move(tab));
        }
    }
    return archive;
}

bool TabArchive::Save(const std::filesystem::path& path) const {
    using json::Value;
    if (!writable_) {
        return false;
    }
    Value tabs = Value::MakeArray();
    for (const ArchivedTab& tab : tabs_) {
        tabs.Push(Value::MakeObject()
                      .Set("id", Value::Int(static_cast<std::int64_t>(tab.id)))
                      .Set("space_id", Value::Int(static_cast<std::int64_t>(tab.space_id)))
                      .Set("url", Value::String(tab.url))
                      .Set("title", Value::String(tab.title))
                      .Set("archived_ms", Value::Int(tab.archived_ms))
                      .Set("custom_title", Value::String(tab.custom_title)));
    }
    std::filesystem::path partial = path;
    partial += ".tmp";
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    {
        std::ofstream out(partial, std::ios::binary | std::ios::trunc);
        out << json::Serialize(
            Value::MakeObject().Set("version", Value::Int(1)).Set("tabs", std::move(tabs)));
        out.flush();
        if (!out) {
            return false;
        }
    }
    std::filesystem::rename(partial, path, error);
    return !error;
}

void TabArchive::Add(ArchivedTab tab) {
    if (full()) {
        return;
    }
    std::uint64_t last = 0;
    for (const ArchivedTab& entry : tabs_) {
        last = std::max(last, entry.id);
    }
    tab.id = last + 1;
    tabs_.insert(tabs_.begin(), std::move(tab));
}

const ArchivedTab* TabArchive::Find(std::uint64_t id) const {
    const auto found = std::ranges::find(tabs_, id, &ArchivedTab::id);
    return found == tabs_.end() ? nullptr : &*found;
}

bool TabArchive::Remove(std::uint64_t id) {
    return std::erase_if(tabs_, [id](const ArchivedTab& tab) { return tab.id == id; }) > 0;
}

bool TabArchive::RemoveSpace(std::uint64_t space_id) {
    return std::erase_if(tabs_, [space_id](const ArchivedTab& tab) {
               return tab.space_id == space_id;
           }) > 0;
}

bool TabArchive::Prune(std::int64_t now_ms) {
    return std::erase_if(tabs_, [now_ms](const ArchivedTab& tab) {
               return now_ms - tab.archived_ms > kKeepMs;
           }) > 0;
}

void TabArchive::Clear(const std::filesystem::path& path) {
    tabs_.clear();
    std::error_code error;
    const std::string damaged = path.stem().string() + ".damaged-";
    std::vector<std::filesystem::path> files{path, std::filesystem::path(path) += ".tmp"};
    for (std::filesystem::directory_iterator entry(path.parent_path(), error), end;
         !error && entry != end; entry.increment(error)) {
        if (entry->path().filename().string().starts_with(damaged) &&
            entry->path().extension() == path.extension()) {
            files.push_back(entry->path());
        }
    }
    bool gone = !error;
    for (const std::filesystem::path& file : files) {
        std::filesystem::remove(file, error);
        gone = gone && !error;
    }
    writable_ = gone;
}

}  // namespace island
