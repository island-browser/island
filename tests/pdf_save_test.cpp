#include "pdf_save.h"

#include <gtest/gtest.h>

namespace island {
namespace {

TEST(PdfSaveTest, WritesOnlyThePageThePersonAskedFor) {
    const LoadedPage asked{.url = "https://a.example/", .load = 3};
    EXPECT_EQ(DecidePdfSave(true, true, asked, asked), PdfChoice::kWrite);
    EXPECT_EQ(DecidePdfSave(false, true, asked, asked), PdfChoice::kCancelled);
    EXPECT_EQ(DecidePdfSave(true, false, asked, {}), PdfChoice::kPageGone);
    EXPECT_EQ(DecidePdfSave(true, true, asked, {.url = "https://b.example/", .load = 4}),
              PdfChoice::kPageChanged);
    // The same address loaded again is another document.
    EXPECT_EQ(DecidePdfSave(true, true, asked, {.url = asked.url, .load = 4}),
              PdfChoice::kPageChanged);
}

}  // namespace
}  // namespace island
