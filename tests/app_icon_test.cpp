#include "app_icon.h"

#include <gtest/gtest.h>

namespace island {
namespace {

TEST(AppIconTest, UnknownAndEmptyMeanAutomatic) {
    EXPECT_EQ(NormalizeAppIcon("ink"), "ink");
    EXPECT_EQ(NormalizeAppIcon(""), "auto");
    EXPECT_EQ(NormalizeAppIcon("Ink"), "auto");
    EXPECT_EQ(NormalizeAppIcon("../paper"), "auto");
}

TEST(AppIconTest, FilesFollowTheAppearance) {
    const std::filesystem::path directory = "icons";
    EXPECT_EQ(AppIconFile(directory, "ink", false), directory / "ink-light.png");
    EXPECT_EQ(AppIconFile(directory, "ink", true), directory / "ink-dark.png");
    EXPECT_EQ(AppIconFile(directory, "auto", true), directory / "paper-dark.png");
    EXPECT_EQ(AppIconFile(directory, "ink", true, true), directory / "ink-dark-256.png");
}

}  // namespace
}  // namespace island
