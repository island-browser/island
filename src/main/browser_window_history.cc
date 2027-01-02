// BrowserWindow's History page. The declarations live in browser_window.h; the saved visits are
// HistoryRecorder's and the document is pages/history.html.

#include <string>
#include <utility>
#include <vector>

// First: browser_window.h alone leaves CefWindow incomplete.
#include "browser_window.h"
#include "cef_address_parser.h"
#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/views/cef_window.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {
namespace {

constexpr std::size_t kHistoryPageStep = 200;
constexpr std::size_t kMaxHistoryQueryBytes = 800;

}  // namespace

void BrowserWindow::OpenHistoryPage() {
    CEF_REQUIRE_UI_THREAD();
    EndFullAgent();
    if (internal_page_ == LocalPageKind::kHistory) {
        if (history_page_ != nullptr) {
            history_page_->Focus();
        }
        return;
    }
    // The page opens with an empty search box, so the list starts unfiltered.
    history_query_.clear();
    history_message_.clear();
    history_limit_ = kHistoryPageStep;
    history_entries_.clear();
    history_has_more_ = false;
    ++history_openings_;
    // The page asks for itself only when its document first loads; a kept page must be given
    // the list again. Asked before it is shown, so its first state says "loading", not "empty".
    RequestHistoryList();
    ToggleInternalPage(LocalPageKind::kHistory);
}

std::string BrowserWindow::HistoryStateJson() const {
    using json::Value;
    Value entries = Value::MakeArray();
    for (const HistoryResult& visit : history_entries_) {
        entries.Push(
            Value::MakeObject()
                .Set("title", Value::String(visit.title))
                .Set("url", Value::String(visit.url))
                .Set("host", Value::String(WebUrlHost(visit.url).value_or("")))
                .Set("visited_at", Value::Int(static_cast<std::int64_t>(visit.visited_at_ms))));
    }
    Value result = Value::MakeObject()
                       .Set("theme", ThemeJson())
                       .Set("query", Value::String(history_query_))
                       .Set("opened", Value::Int(static_cast<std::int64_t>(history_openings_)))
                       .Set("entries", std::move(entries))
                       .Set("has_more", Value::Bool(history_has_more_))
                       .Set("loading", Value::Bool(history_loading_))
                       .Set("remember", Value::Bool(prefs_.remember_history));
    if (history_message_.empty()) {
        result.Set("message", Value::Null());
    } else {
        result.Set("message",
                   Value::MakeObject()
                       .Set("kind", Value::String(history_message_is_error_ ? "error" : "ok"))
                       .Set("text", Value::String(history_message_)));
    }
    return json::Serialize(result);
}

void BrowserWindow::HandleHistoryMessage(const json::Value& message) {
    CEF_REQUIRE_UI_THREAD();
    const std::string_view type = message.StringOr("type", "");
    if (type == "ready") {
        RequestHistoryList();
        return;
    }
    if (type == "search") {
        const json::Value* query = message.FindMember("query");
        if (query == nullptr || !query->IsString() ||
            query->string_val.size() > kMaxHistoryQueryBytes) {
            return;
        }
        history_query_ = query->string_val;
        history_limit_ = kHistoryPageStep;
        history_message_.clear();
        RequestHistoryList();
        return;
    }
    if (type == "more") {
        if (history_has_more_) {
            history_limit_ += kHistoryPageStep;
            RequestHistoryList();
        }
        return;
    }
    if (type == "clear") {
        if (history_ == nullptr) {
            return;
        }
        ClearTabArchive();
        history_->ClearAsync([window = CefRefPtr<BrowserWindow>(this)](bool ok) {
            CefPostTask(TID_UI, CefCreateClosureTask(
                                    base::BindOnce(&BrowserWindow::FinishHistoryDeletion, window,
                                                   ok, std::string("History cleared."))));
        });
        return;
    }
    const json::Value* url = message.FindMember("url");
    if (url == nullptr || !url->IsString()) {
        return;
    }
    // Only an address the page was given can be opened or forgotten.
    bool listed = false;
    for (const HistoryResult& visit : history_entries_) {
        listed = listed || visit.url == url->string_val;
    }
    if (!listed) {
        return;
    }
    const std::string address_text = url->string_val;
    if (type == "forget") {
        if (history_ != nullptr) {
            history_->ForgetAsync(address_text, [window = CefRefPtr<BrowserWindow>(this)](bool ok) {
                CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                                        &BrowserWindow::FinishHistoryDeletion, window, ok,
                                        std::string("Page removed from history."))));
            });
        }
    } else if (type == "open" || type == "open-new-tab") {
        const ValidatedAddress address =
            address_validator_ ? address_validator_(address_text) : ParseAndValidate(address_text);
        if (!address.is_valid()) {
            return;
        }
        if (type == "open-new-tab") {
            // One view swap, to the new tab: hiding the page first would attach the old tab and
            // drop it again in the same task, which crashes CEF. The tab starts on the address,
            // as its browser may not exist yet to be told to load.
            ClearInternalPage();
            static_cast<void>(OpenNewTab(address_text));
            return;
        }
        HideInternalPage();
        SubmitPaletteUrl(address_text, address);
    }
}

void BrowserWindow::RequestHistoryList() {
    CEF_REQUIRE_UI_THREAD();
    const std::uint64_t request = ++history_request_;
    if (history_ == nullptr) {
        history_loading_ = false;
        ScheduleLocalPagesRender();
        return;
    }
    history_loading_ = true;
    history_->ListAsync(history_query_, history_limit_,
                        [window = CefRefPtr<BrowserWindow>(this), request](
                            std::vector<HistoryResult> visits, bool more) {
                            CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                                                    &BrowserWindow::ApplyHistoryList, window,
                                                    request, std::move(visits), more)));
                        });
}

void BrowserWindow::ApplyHistoryList(std::uint64_t request, std::vector<HistoryResult> visits,
                                     bool more) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_ || request != history_request_) {
        return;
    }
    history_entries_ = std::move(visits);
    history_has_more_ = more;
    history_loading_ = false;
    ScheduleLocalPagesRender();
}

void BrowserWindow::FinishHistoryDeletion(bool ok, std::string done) {
    CEF_REQUIRE_UI_THREAD();
    if (closing_) {
        return;
    }
    history_message_is_error_ = !ok;
    history_message_ = ok ? std::move(done) : "History could not be rewritten.";
    // The start page's tiles come from the same visits.
    start_tiles_.clear();
    RefreshStartTiles();
    RenderStartPages();
    RequestHistoryList();
}

}  // namespace island
