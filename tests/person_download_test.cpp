#include "person_download.h"

#include <gtest/gtest.h>

namespace island {
namespace {

using std::chrono::seconds;

const PersonDownload::Time kStart = PersonDownload::Time{} + seconds(1000);

TEST(PersonDownloadTest, RefusesByDefault) {
    PersonDownload downloads;
    EXPECT_FALSE(downloads.Take(1, "https://a.test/f"));
    downloads.Navigation(1, "https://a.test/f", /*gesture=*/false, /*redirect=*/false, kStart);
    EXPECT_FALSE(downloads.Take(1, "https://a.test/f"));
}

TEST(PersonDownloadTest, AllowsTheClickedAddressOnce) {
    PersonDownload downloads;
    downloads.Navigation(1, "https://a.test/f", true, false, kStart);
    EXPECT_FALSE(downloads.Take(1, "https://a.test/other"));
    EXPECT_FALSE(downloads.Take(2, "https://a.test/f"));
    EXPECT_TRUE(downloads.Take(1, "https://a.test/f"));
    EXPECT_FALSE(downloads.Take(1, "https://a.test/f"));
}

TEST(PersonDownloadTest, IgnoresTheFragment) {
    PersonDownload downloads;
    downloads.Navigation(1, "https://a.test/f#x", true, false, kStart);
    EXPECT_TRUE(downloads.Take(1, "https://a.test/f"));
}

TEST(PersonDownloadTest, ForgetsAClosedBrowser) {
    PersonDownload downloads;
    downloads.Navigation(1, "https://a.test/f", true, false, kStart);
    downloads.Forget(1);
    EXPECT_FALSE(downloads.Take(1, "https://a.test/f"));
}

TEST(PersonDownloadTest, NamesADownloadByItsAddress) {
    EXPECT_EQ(DownloadName("https://a.test/docs/plan.pdf?x=1#y"), "plan.pdf");
    EXPECT_EQ(DownloadName("https://a.test/"), "a.test");
    EXPECT_EQ(DownloadName("blob:https://a.test/1234"), "a file made by the page");
}

TEST(PersonDownloadTest, FollowsRedirects) {
    PersonDownload downloads;
    downloads.Navigation(1, "https://a.test/go", true, false, kStart);
    downloads.Navigation(1, "https://cdn.test/f", false, true, kStart);
    EXPECT_FALSE(downloads.Take(1, "https://a.test/go"));
    EXPECT_TRUE(downloads.Take(1, "https://cdn.test/f"));
}

TEST(PersonDownloadTest, ForgetsTheClickAtTheNextNavigation) {
    PersonDownload downloads;
    downloads.Navigation(1, "https://a.test/f", true, false, kStart);
    downloads.Navigation(1, "https://a.test/page", false, false, kStart);
    EXPECT_FALSE(downloads.Take(1, "https://a.test/f"));
}

TEST(PersonDownloadTest, IgnoresAClickRightAfterTheAgentsInput) {
    PersonDownload downloads;
    downloads.AgentInput(1, kStart);
    downloads.Navigation(1, "https://a.test/f", true, false, kStart + seconds(9));
    EXPECT_FALSE(downloads.Take(1, "https://a.test/f"));
    downloads.Navigation(1, "https://a.test/f", true, false, kStart + seconds(10));
    EXPECT_TRUE(downloads.Take(1, "https://a.test/f"));
}

}  // namespace
}  // namespace island
