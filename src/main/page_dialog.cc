#include "page_dialog.h"

#include <utility>

#include "history_recorder.h"
#include "site_requests.h"

namespace island {
namespace {

constexpr std::size_t kLineCharacters = 56;
constexpr std::size_t kMaxLines = 8;
constexpr std::size_t kRealmCharacters = 40;

bool IsSiteQuestion(PageDialogKind kind) {
    return kind == PageDialogKind::kPassword || kind == PageDialogKind::kOpenLink;
}

// Always named, so a page cannot pass its words off as Island's: the host, with its port when
// that is not the usual one. It heads the card, which shortens a long name from the left.
std::string SiteName(const std::string& origin) {
    const std::size_t mark = origin.find("//");
    return mark == std::string::npos ? "This page" : origin.substr(mark + 2);
}

// Bytes of the UTF-8 character that starts at `at`.
std::size_t CharacterBytes(std::string_view text, std::size_t at) {
    std::size_t end = at + 1;
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) ++end;
    return end - at;
}

// scheme://host:port, without the path a page can change at will.
std::string Origin(const std::string& url) {
    const std::size_t scheme = url.find("://");
    return scheme == std::string::npos ? url : url.substr(0, url.find_first_of("/?#", scheme + 3));
}

}  // namespace

bool PageDialogs::Ask(int browser, PageDialog dialog, CefRefPtr<CefJSDialogCallback> callback,
                      CefRefPtr<CefJSDialogCallback>* displaced) {
    const Source source{browser, Origin(dialog.origin)};
    // Leaving a page is asked by the person's own navigation as often as by the page's.
    const bool counted =
        dialog.kind != PageDialogKind::kLeave && dialog.kind != PageDialogKind::kReload;
    if (counted && silenced_.contains(source)) {
        return false;
    }
    if (IsSiteQuestion(dialog.kind)) {
        // One at a time, and none from a page the person has just refused.
        if (pending_.contains(browser) || refused_.contains(browser)) {
            return false;
        }
        dialog.retry = dialog.kind == PageDialogKind::kPassword &&
                       answered_.contains({source, dialog.message});
    }
    dialog.can_stop = counted && ++count_[source] > 1;
    dialog.serial = ++serial_;
    // A frame of another process can ask while one question is still open. Refusing the older one
    // here would come back through Reset while the new one is being set up.
    if (const auto open = pending_.find(browser); open != pending_.end() && displaced != nullptr) {
        *displaced = std::move(open->second.callback);
        // Refusing a JavaScript dialog brings a reset; Island's own questions bring none.
        if (!IsSiteQuestion(open->second.dialog.kind)) {
            ignore_reset_.insert(browser);
        }
    }
    pending_[browser] = Asked{std::move(dialog), std::move(callback)};
    return true;
}

const PageDialog* PageDialogs::Pending(int browser) const {
    const auto found = pending_.find(browser);
    return found == pending_.end() ? nullptr : &found->second.dialog;
}

bool PageDialogs::Answer(int browser, std::uint64_t serial, bool ok, const std::string& input,
                         bool stop) {
    const auto found = pending_.find(browser);
    if (found == pending_.end() || found->second.dialog.serial != serial) {
        return false;
    }
    Asked asked = std::move(found->second);
    pending_.erase(found);
    if (stop) {
        silenced_.insert({browser, Origin(asked.dialog.origin)});
    }
    if (IsSiteQuestion(asked.dialog.kind)) {
        if (!ok) {
            refused_.insert(browser);
        } else if (asked.dialog.kind == PageDialogKind::kPassword) {
            answered_.insert({{browser, Origin(asked.dialog.origin)}, asked.dialog.message});
        }
    }
    asked.callback->Continue(ok, input);
    return true;
}

CefJSDialogCallback* PageDialogs::PendingCallback(int browser) const {
    const auto found = pending_.find(browser);
    return found == pending_.end() ? nullptr : found->second.callback.get();
}

void PageDialogs::DropSiteQuestion(int browser) {
    const auto found = pending_.find(browser);
    if (found != pending_.end() && IsSiteQuestion(found->second.dialog.kind)) {
        pending_.erase(found);
    }
}

void PageDialogs::DropPageQuestion(int browser) {
    const auto found = pending_.find(browser);
    if (found == pending_.end()) {
        return;
    }
    const PageDialogKind kind = found->second.dialog.kind;
    if (kind == PageDialogKind::kAlert || kind == PageDialogKind::kConfirm ||
        kind == PageDialogKind::kPrompt) {
        Discard(browser);
    }
}

void PageDialogs::Allow(int browser) {
    refused_.erase(browser);
    std::erase_if(answered_, [browser](const auto& entry) { return entry.first.first == browser; });
}

void PageDialogs::Reset(int browser) {
    if (ignore_reset_.erase(browser) == 0) {
        Discard(browser);
    }
}

void PageDialogs::Drop(int browser) { Discard(browser); }

// The entry leaves the map before it is destroyed: dropping its callback makes CEF answer it,
// which comes back here through Reset.
void PageDialogs::Discard(int browser) { const auto gone = pending_.extract(browser); }

void PageDialogs::AnswerAllForClosing() {
    // Taken first: each answer comes back through Reset.
    const std::map<int, Asked> open = std::exchange(pending_, {});
    for (const auto& [browser, asked] : open) {
        const PageDialogKind kind = asked.dialog.kind;
        asked.callback->Continue(kind == PageDialogKind::kLeave || kind == PageDialogKind::kReload,
                                 CefString());
    }
}

void PageDialogs::Forget(int browser) {
    Discard(browser);
    ignore_reset_.erase(browser);
    Allow(browser);
    std::erase_if(count_, [browser](const auto& entry) { return entry.first.first == browser; });
    std::erase_if(silenced_, [browser](const Source& source) { return source.first == browser; });
}

std::vector<std::string> WrapDialogText(std::string_view message, std::size_t width,
                                        std::size_t max_lines) {
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < message.size() && lines.size() < max_lines) {
        std::size_t end = at;
        std::size_t space = std::string_view::npos;
        for (std::size_t n = 0; n < width && end < message.size() && message[end] != '\n'; ++n) {
            if (message[end] == ' ') space = end;
            end += CharacterBytes(message, end);
        }
        std::size_t next = end;
        if (end < message.size() && (message[end] == '\n' || message[end] == ' ')) {
            ++next;
        } else if (end < message.size() && space != std::string_view::npos && space > at) {
            end = space;
            next = space + 1;
        }
        std::string line(message.substr(at, end - at));
        std::erase(line, '\r');
        lines.push_back(std::move(line));
        at = next;
    }
    if (at < message.size() && !lines.empty()) {
        lines.back() += "\xE2\x80\xA6";
    }
    return lines;
}

std::string FitTitle(const std::string& title,
                     const std::function<bool(const std::string&)>& fits) {
    std::string shown = title;
    for (std::size_t at = 0; at < title.size() && !fits(shown);) {
        at += CharacterBytes(title, at);
        shown = "\xE2\x80\xA6" + title.substr(at);
    }
    return shown;
}

PageDialogText MakePageDialogText(const PageDialog& dialog) {
    PageDialogText text;
    if (dialog.kind == PageDialogKind::kLeave || dialog.kind == PageDialogKind::kReload) {
        const bool reload = dialog.kind == PageDialogKind::kReload;
        text.title = reload ? "Reload this page?" : "Leave this page?";
        text.lines = {"Changes you made may not be saved."};
        text.confirm = reload ? "Reload" : "Leave";
        text.cancel = "Cancel";
        return text;
    }
    if (dialog.kind == PageDialogKind::kPassword) {
        text.title = SiteName(dialog.origin) +
                     (dialog.proxy ? " (proxy) asks for a password" : " asks for a password");
        if (!dialog.message.empty()) {
            text.lines.push_back("It calls this area \xE2\x80\x9C" +
                                 CardLine(dialog.message, kRealmCharacters) + "\xE2\x80\x9D.");
        }
        if (dialog.retry) {
            text.lines.push_back("Wrong name or password.");
        }
        if (dialog.proxy) {
            text.lines.push_back("The proxy may receive it without encryption.");
        } else if (dialog.origin.starts_with("http://")) {
            text.lines.push_back("The password is sent without encryption.");
        }
        text.confirm = "Sign in";
        text.cancel = "Cancel";
        return text;
    }
    if (dialog.kind == PageDialogKind::kOpenLink) {
        text.title = SiteName(dialog.origin) + " wants to open an app";
        text.lines = WrapDialogText(dialog.message, kLineCharacters, 2);
        text.confirm = "Open";
        text.cancel = "Cancel";
        return text;
    }
    // Always named, so a page cannot pass its words off as Island's.
    const std::optional<std::string> host = WebUrlHost(dialog.origin);
    text.title = host.value_or("This page") + " says";
    text.lines = WrapDialogText(dialog.message, kLineCharacters, kMaxLines);
    text.confirm = "OK";
    if (dialog.kind != PageDialogKind::kAlert) {
        text.cancel = "Cancel";
    }
    return text;
}

}  // namespace island
