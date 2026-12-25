#ifndef ISLAND_MAIN_PDF_SAVE_H_
#define ISLAND_MAIN_PDF_SAVE_H_

#include <cstdint>
#include <string>

namespace island {

// What a tab or Peek holds: its address and how many documents it has started loading.
struct LoadedPage {
    std::string url;
    std::uint64_t load = 0;
    bool operator==(const LoadedPage&) const = default;
};

enum class PdfChoice { kCancelled, kWrite, kPageChanged, kPageGone };

// What to do once the save dialog closes. `now` is meaningless when the page is gone.
[[nodiscard]] inline PdfChoice DecidePdfSave(bool chose_a_file, bool page_alive,
                                             const LoadedPage& asked, const LoadedPage& now) {
    if (!chose_a_file) return PdfChoice::kCancelled;
    if (!page_alive) return PdfChoice::kPageGone;
    return asked == now ? PdfChoice::kWrite : PdfChoice::kPageChanged;
}

}  // namespace island

#endif  // ISLAND_MAIN_PDF_SAVE_H_
