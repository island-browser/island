#ifndef ISLAND_MAIN_PAGE_DIALOG_H_
#define ISLAND_MAIN_PAGE_DIALOG_H_

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "include/cef_jsdialog_handler.h"

namespace island {

// The questions a page can put to the person: alert, confirm, prompt, and leaving the page.
// The last two are Island's own questions about a page (site_requests.h).
enum class PageDialogKind { kAlert, kConfirm, kPrompt, kLeave, kReload, kPassword, kOpenLink };

struct PageDialog {
    PageDialogKind kind = PageDialogKind::kAlert;
    std::string origin;  // of the frame that asks; empty when it has none
    std::string message;
    std::string default_prompt;
    // The page has asked before, so the person can tell it to stop.
    bool can_stop = false;
    // Tells one question from the next.
    std::uint64_t serial = 0;
    // A password for a proxy, and one asked again after an answer.
    bool proxy = false;
    bool retry = false;
};

// The unanswered questions, one per browser. A page that keeps asking can be silenced: that holds
// for its tab and the site's origin until the tab closes, reloads included.
class PageDialogs {
  public:
    // False when the page was silenced; the callback is then left to the caller. A question
    // already open in the browser is handed to `displaced`, to be refused in a later task.
    [[nodiscard]] bool Ask(int browser, PageDialog dialog, CefRefPtr<CefJSDialogCallback> callback,
                           CefRefPtr<CefJSDialogCallback>* displaced = nullptr);
    [[nodiscard]] const PageDialog* Pending(int browser) const;
    [[nodiscard]] bool any() const noexcept { return !pending_.empty(); }
    [[nodiscard]] CefJSDialogCallback* PendingCallback(int browser) const;
    // Drops a password or link question: its page is leaving.
    void DropSiteQuestion(int browser);
    // Refuses an alert, confirm or prompt: the tab is going elsewhere, and the page's process
    // cannot take the new page while it waits.
    void DropPageQuestion(int browser);
    // The person moved on in this tab, so a page they said no to may ask again.
    void Allow(int browser);
    // Answers the page. `stop` silences it from now on. False when `serial` is no longer asked.
    bool Answer(int browser, std::uint64_t serial, bool ok, const std::string& input, bool stop);
    // CEF's reset. The one that refusing a displaced question brings is ignored.
    void Reset(int browser);
    // The document that asked is gone: there is nothing to answer.
    void Drop(int browser);
    // The window is closing: yes to leaving, no to everything else.
    void AnswerAllForClosing();
    // The tab's browser closed.
    void Forget(int browser);

  private:
    void Discard(int browser);

    struct Asked {
        PageDialog dialog;
        CefRefPtr<CefJSDialogCallback> callback;
    };
    using Source = std::pair<int, std::string>;

    std::map<int, Asked> pending_;
    std::map<Source, std::size_t> count_;
    std::set<Source> silenced_;
    std::set<int> ignore_reset_;
    // Said no to a password or link question, until Allow().
    std::set<int> refused_;
    // Password questions already answered, by browser, origin and realm.
    std::set<std::pair<Source, std::string>> answered_;
    std::uint64_t serial_ = 0;
};

// The text on the card.
struct PageDialogText {
    std::string title;
    std::vector<std::string> lines;
    std::string confirm;
    std::string cancel;  // empty: the card has no second button
};

[[nodiscard]] PageDialogText MakePageDialogText(const PageDialog& dialog);

// Whether the field of a prompt or password card may take the keyboard: only from the page that
// asks, or when nothing has it.
[[nodiscard]] constexpr bool MayTakeKeyboard(bool something_focused,
                                             bool asking_page_focused) noexcept {
    return !something_focused || asking_page_focused;
}

// On macOS a page takes every Cmd key before the menu and hands it back only once it answers,
// which a page waiting on a question never does. Any question, not only the one on screen: pages
// of one site can share a process.
[[nodiscard]] constexpr bool ShortcutsSkipPage(bool question_open,
                                               bool page_or_nothing_focused) noexcept {
    return question_open && page_or_nothing_focused;
}

// Shortens `title` from the left until `fits`.
[[nodiscard]] std::string FitTitle(const std::string& title,
                                   const std::function<bool(const std::string&)>& fits);

// Breaks `message` into at most `max_lines` lines of at most `width` characters, at spaces where
// it can, and ends the last one with an ellipsis when something was left out.
[[nodiscard]] std::vector<std::string> WrapDialogText(std::string_view message, std::size_t width,
                                                      std::size_t max_lines);

}  // namespace island

#endif  // ISLAND_MAIN_PAGE_DIALOG_H_
