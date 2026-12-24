#ifndef ISLAND_MAIN_RETIRED_PAGES_H_
#define ISLAND_MAIN_RETIRED_PAGES_H_

// CEF-free list of the pages that were given up and are waiting to be destroyed.

#include <functional>
#include <utility>
#include <vector>

namespace island {

// What happens to a page that is given up.
struct RetirePlan {
    // Move it off its document before it is destroyed or kept.
    bool empty = false;
    // Keep it until it has a new document: its dialog must be gone before it is destroyed.
    bool await_new_document = false;
};

// Quitting destroys at once; BrowserWindow::CanClose has already waited for pages with a dialog.
[[nodiscard]] constexpr RetirePlan PlanRetirement(bool showed_dialog, bool keeps_download,
                                                  bool quitting) noexcept {
    if (quitting) {
        return {};
    }
    return {.empty = showed_dialog || keeps_download, .await_new_document = showed_dialog};
}

// `View` owns the page: destroying the last copy destroys it. A page stays on the list while its
// view is still in the window, and, if it keeps a download alive, until the download is over.
template <typename View>
class RetiredPages {
  public:
    void Add(int browser_id, View view, bool keeps_downloads) {
        pages_.push_back({browser_id, std::move(view), keeps_downloads});
    }

    // Removes the pages with no reason to stay. The caller destroys them by dropping the result.
    [[nodiscard]] std::vector<View> Take(const std::function<bool(const View&)>& in_window,
                                         const std::function<bool(int)>& downloading) {
        std::vector<View> gone;
        std::vector<Page> staying;
        for (Page& page : pages_) {
            if (in_window(page.view) || (page.keeps_downloads && downloading(page.browser_id))) {
                staying.push_back(std::move(page));
            } else {
                gone.push_back(std::move(page.view));
            }
        }
        pages_ = std::move(staying);
        return gone;
    }

    [[nodiscard]] std::vector<View> TakeAll() {
        return Take([](const View&) { return false; }, [](int) { return false; });
    }

    [[nodiscard]] bool empty() const noexcept { return pages_.empty(); }

  private:
    struct Page {
        int browser_id = 0;
        View view;
        bool keeps_downloads = false;
    };

    std::vector<Page> pages_;
};

}  // namespace island

#endif  // ISLAND_MAIN_RETIRED_PAGES_H_
