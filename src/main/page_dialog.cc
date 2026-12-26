#include "page_dialog.h"

#include <utility>

#include "history_recorder.h"

namespace island {
namespace {

constexpr std::size_t kLineCharacters = 56;
constexpr std::size_t kMaxLines = 8;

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
    dialog.can_stop = counted && ++count_[source] > 1;
    dialog.serial = ++serial_;
    // A frame of another process can ask while one question is still open. Refusing the older one
    // here would come back through Reset while the new one is being set up.
    if (const auto open = pending_.find(browser); open != pending_.end() && displaced != nullptr) {
        *displaced = std::move(open->second.callback);
        ignore_reset_.insert(browser);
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
    asked.callback->Continue(ok, input);
    return true;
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
