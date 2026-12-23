#include "site_permissions.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace island {
namespace {

constexpr SpaceId kWork{1};
constexpr SpaceId kHome{2};
constexpr std::string_view kPage = "https://meet.example.com/room";
constexpr std::string_view kOrigin = "https://meet.example.com";

const PermissionRequest kCameraOnly{.kinds = {PermissionKind::kCamera}};
const PermissionRequest kBoth{.kinds = {PermissionKind::kCamera, PermissionKind::kMicrophone}};

TEST(SitePermissionsTest, GivenAUrlWhenTheOriginIsTakenThenItKeepsSchemeHostAndPort) {
    EXPECT_EQ(PermissionOrigin("HTTPS://Example.com:443/a?b#c"), "https://example.com");
    EXPECT_EQ(PermissionOrigin("http://localhost:8080/"), "http://localhost:8080");
    EXPECT_EQ(PermissionOrigin("https://[::1]:8443/"), "https://[::1]:8443");
    EXPECT_EQ(PermissionOrigin("https://user@example.com/"), std::nullopt);
    EXPECT_EQ(PermissionOrigin("https://example.com:99999/"), std::nullopt);
    EXPECT_EQ(PermissionOrigin("data:text/html,x"), std::nullopt);
    EXPECT_EQ(PermissionOrigin("https:///path"), std::nullopt);
}

TEST(SitePermissionsTest, GivenNoAnswerWhenASiteAsksThenTheCardIsShown) {
    EXPECT_EQ(SitePermissions().Decide(kWork, kPage, kOrigin, kBoth), PermissionDecision::kAsk);
}

TEST(SitePermissionsTest, GivenAnUnlistedKindOrAForeignFrameWhenASiteAsksThenItIsRefused) {
    SitePermissions saved;
    saved.Remember(kWork, kOrigin, PermissionKind::kCamera, true);
    const PermissionRequest mixed{.kinds = {PermissionKind::kCamera}, .has_unlisted_kind = true};

    EXPECT_EQ(saved.Decide(kWork, kPage, kOrigin, mixed), PermissionDecision::kRefuse);
    EXPECT_EQ(saved.Decide(kWork, kPage, "https://ads.example.net", kCameraOnly),
              PermissionDecision::kRefuse);
    EXPECT_EQ(saved.Decide(kWork, kPage, kOrigin, {}), PermissionDecision::kRefuse);
}

TEST(SitePermissionsTest, GivenAnAnswerWhenAnotherKindOriginOrSpaceAsksThenItDoesNotApply) {
    SitePermissions saved;
    saved.Remember(kWork, kOrigin, PermissionKind::kCamera, true);

    EXPECT_EQ(saved.Decide(kWork, kPage, kOrigin, kCameraOnly), PermissionDecision::kAllow);
    EXPECT_EQ(saved.Decide(kWork, kPage, kOrigin, kBoth), PermissionDecision::kAsk);
    EXPECT_EQ(saved.Decide(kHome, kPage, kOrigin, kCameraOnly), PermissionDecision::kAsk);
    EXPECT_EQ(
        saved.Decide(kWork, "http://meet.example.com/", "http://meet.example.com", kCameraOnly),
        PermissionDecision::kAsk);
}

TEST(SitePermissionsTest, GivenABlockedKindWhenItIsAskedWithAnotherThenTheRequestIsBlocked) {
    SitePermissions saved;
    saved.Remember(kWork, kOrigin, PermissionKind::kMicrophone, false);

    EXPECT_EQ(saved.Decide(kWork, kPage, kOrigin, kBoth), PermissionDecision::kBlock);
    EXPECT_TRUE(saved.Forget(kWork, kOrigin, PermissionKind::kMicrophone));
    EXPECT_EQ(saved.Decide(kWork, kPage, kOrigin, kBoth), PermissionDecision::kAsk);
}

class SitePermissionsFileTest : public ::testing::Test {
  protected:
    void SetUp() override {
        directory_ = std::filesystem::temp_directory_path() /
                     ("island-permissions-" +
                      std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
        std::filesystem::remove_all(directory_);
        path_ = directory_ / "permissions.json";
    }
    void TearDown() override { std::filesystem::remove_all(directory_); }

    std::filesystem::path directory_;
    std::filesystem::path path_;
};

TEST_F(SitePermissionsFileTest, GivenSavedAnswersWhenLoadedThenTheyRoundTrip) {
    SitePermissions saved;
    saved.Remember(kWork, kOrigin, PermissionKind::kCamera, true);
    saved.Remember(kHome, "http://localhost:8080", PermissionKind::kMicrophone, false);
    ASSERT_EQ(SaveSitePermissions(path_, saved), SitePermissionsError::kNone);

    const SitePermissionsLoadResult loaded = LoadSitePermissions(path_);
    EXPECT_EQ(loaded.error, SitePermissionsError::kNone);
    EXPECT_EQ(loaded.permissions, saved);
    EXPECT_EQ(loaded.permissions.MaxSpaceKey(), 2U);
}

TEST_F(SitePermissionsFileTest, GivenNoFileWhenLoadedThenTheListIsEmptyWithoutError) {
    EXPECT_EQ(LoadSitePermissions(path_).error, SitePermissionsError::kNone);
}

TEST_F(SitePermissionsFileTest, GivenADamagedFileWhenLoadedThenNothingIsAllowed) {
    std::filesystem::create_directories(directory_);
    std::ofstream(path_)
        << R"({"version":1,"permissions":[{"space":1,"origin":"https://a.example",)"
        << R"("kind":"camera","allow":"yes"}]})";

    const SitePermissionsLoadResult loaded = LoadSitePermissions(path_);
    EXPECT_EQ(loaded.error, SitePermissionsError::kInvalid);
    EXPECT_TRUE(loaded.permissions.entries().empty());
}

TEST(SitePermissionsTest, GivenADeletedSpaceWhenItsAnswersAreRemovedThenOthersStay) {
    SitePermissions saved;
    saved.Remember(kWork, kOrigin, PermissionKind::kCamera, true);
    saved.Remember(kHome, kOrigin, PermissionKind::kCamera, true);
    saved.RemoveSpace(kWork);

    ASSERT_EQ(saved.entries().size(), 1U);
    EXPECT_EQ(saved.entries().front().space, kHome);
}

}  // namespace
}  // namespace island
