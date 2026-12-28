#include "permission_prompts.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "permission_card_overlay.h"

namespace island {
namespace {

constexpr const char* kKey = "0123456789abcdef0123456789abcdef";
constexpr const char* kPage = "https://meet.example/room";

class PermissionPromptsTest : public ::testing::Test {
  protected:
    void SetUp() override {
        directory_ = std::filesystem::temp_directory_path() /
                     ("island-permission-prompts-" +
                      std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
        std::filesystem::remove_all(directory_);
        std::filesystem::create_directories(directory_);
    }
    void TearDown() override { std::filesystem::remove_all(directory_); }

    [[nodiscard]] std::filesystem::path File() const { return directory_ / "permissions.json"; }

    PermissionAsk Ask(std::vector<PermissionKind> kinds = {PermissionKind::kCamera},
                      bool shown = true) {
        return {.tab = TabId{1},
                .space_key = kKey,
                .page_url = kPage,
                .requesting_url = "https://meet.example/",
                .request = {.kinds = std::move(kinds), .has_unlisted_kind = false},
                .tab_is_shown = shown,
                .resolve = [this](bool allow) { answers_.push_back(allow); }};
    }

    std::filesystem::path directory_;
    std::vector<bool> answers_;
};

TEST_F(PermissionPromptsTest, WaitsForThePersonAndRemembersTheAnswer) {
    PermissionPrompts prompts(File());
    prompts.Submit(Ask());
    ASSERT_TRUE(prompts.pending().has_value());
    EXPECT_EQ(prompts.pending()->origin, "https://meet.example");
    EXPECT_TRUE(answers_.empty());

    prompts.Choose(true);
    EXPECT_FALSE(prompts.pending().has_value());
    EXPECT_EQ(answers_, std::vector<bool>{true});

    PermissionPrompts reopened(File());
    reopened.Submit(Ask());
    EXPECT_FALSE(reopened.pending().has_value());
    EXPECT_EQ(answers_, (std::vector<bool>{true, true}));
}

TEST_F(PermissionPromptsTest, AppliesASavedAllowOnlyToTheTabOnScreen) {
    PermissionPrompts prompts{std::filesystem::path()};
    prompts.Submit(Ask());
    prompts.Choose(true);
    prompts.Submit(Ask({PermissionKind::kCamera}, /*shown=*/false));
    EXPECT_FALSE(prompts.pending().has_value());
    EXPECT_EQ(answers_, (std::vector<bool>{true, false}));
}

TEST_F(PermissionPromptsTest, ShowsTheCardDespiteASavedAllowWhenToldTo) {
    PermissionPrompts prompts{std::filesystem::path()};
    prompts.Submit(Ask());
    const std::uint64_t first = prompts.pending()->number;
    prompts.Choose(true);

    PermissionAsk ask = Ask();
    ask.ask_again = true;
    prompts.Submit(std::move(ask));
    ASSERT_TRUE(prompts.pending().has_value());
    EXPECT_GT(prompts.pending()->number, first);
    EXPECT_EQ(answers_, std::vector<bool>{true});
}

TEST(PermissionRemovalTest, ReportsARemovalThatCannotBeWritten) {
    const auto dir = std::filesystem::temp_directory_path() / "island_permission_unwritable";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "sub");
    PermissionPrompts prompts(dir / "sub" / "permissions.json");
    prompts.Submit({.tab = TabId{1},
                    .space_key = std::string(32, 'a'),
                    .page_url = "https://meet.test/",
                    .requesting_url = "https://meet.test/",
                    .request = {.kinds = {PermissionKind::kCamera}},
                    .tab_is_shown = true,
                    .resolve = [](bool) {}});
    prompts.Choose(true);
    ASSERT_EQ(prompts.permissions().entries().size(), 1U);

    // A file where the folder was: nothing below it can be written.
    std::filesystem::remove_all(dir / "sub");
    std::ofstream(dir / "sub") << "x";
    EXPECT_FALSE(
        prompts.Forget(std::string(32, 'a'), "https://meet.test", PermissionKind::kCamera));
    EXPECT_TRUE(prompts.permissions().entries().empty());
    std::filesystem::remove_all(dir);
}

TEST(PermissionPressTest, AnIgnoredPressStartsTheDelayAgain) {
    using std::chrono::milliseconds;
    const std::chrono::steady_clock::time_point shown{};
    PermissionPressGate gate;
    gate.Start(shown);
    EXPECT_FALSE(gate.Press(shown + milliseconds(400)));
    EXPECT_FALSE(gate.Press(shown + milliseconds(600)));
    EXPECT_FALSE(gate.Press(shown + milliseconds(900)));
    EXPECT_TRUE(gate.Press(shown + milliseconds(1400)));
}

TEST(PermissionCardOrderTest, ACameraRequestWaitsUnderEveryOtherCard) {
    EXPECT_TRUE(MayShowPermissionCard(true, false, false));
    EXPECT_FALSE(MayShowPermissionCard(true, true, false));
    EXPECT_FALSE(MayShowPermissionCard(true, false, true));
    EXPECT_FALSE(MayShowPermissionCard(false, false, false));
}

TEST(PermissionPressTest, AMovedCardStartsTheDelayAgain) {
    using std::chrono::milliseconds;
    const std::chrono::steady_clock::time_point shown{};
    const DipRect first{.x = 12, .y = 12, .width = 320, .height = 96};
    PermissionPressGate gate;
    gate.Start(shown);
    gate.Place(first, shown);
    gate.Place(first, shown + milliseconds(400));  // same place: the delay goes on
    EXPECT_TRUE(gate.Press(shown + milliseconds(600)));

    gate.Place({.x = 260, .y = 64, .width = 320, .height = 96}, shown + milliseconds(2000));
    EXPECT_FALSE(gate.Press(shown + milliseconds(2300)));
}

TEST(PermissionPressTest, IgnoresPressesRightAfterTheQuestionAppears) {
    EXPECT_FALSE(PermissionPressCounts(std::chrono::milliseconds(0)));
    EXPECT_FALSE(PermissionPressCounts(std::chrono::milliseconds(499)));
    EXPECT_TRUE(PermissionPressCounts(std::chrono::milliseconds(500)));
}

TEST_F(PermissionPromptsTest, DismissRefusesAndSavesNothing) {
    PermissionPrompts prompts(File());
    prompts.Submit(Ask());
    prompts.Dismiss();
    EXPECT_EQ(answers_, std::vector<bool>{false});
    EXPECT_TRUE(prompts.permissions().entries().empty());
    EXPECT_FALSE(std::filesystem::exists(File()));
}

TEST_F(PermissionPromptsTest, RefusesAHiddenTabAndASecondRequest) {
    PermissionPrompts prompts(File());
    prompts.Submit(Ask({PermissionKind::kCamera}, /*shown=*/false));
    EXPECT_FALSE(prompts.pending().has_value());
    prompts.Submit(Ask());
    prompts.Submit(Ask({PermissionKind::kMicrophone}));
    EXPECT_EQ(answers_, (std::vector<bool>{false, false}));
    ASSERT_TRUE(prompts.pending().has_value());
    EXPECT_EQ(prompts.pending()->kinds, std::vector<PermissionKind>{PermissionKind::kCamera});
}

TEST_F(PermissionPromptsTest, DestroyingRefusesTheWaitingRequest) {
    {
        PermissionPrompts prompts(File());
        prompts.Submit(Ask());
    }
    EXPECT_EQ(answers_, std::vector<bool>{false});
}

TEST_F(PermissionPromptsTest, WritesNoFileWithoutAPath) {
    PermissionPrompts prompts{std::filesystem::path()};
    prompts.Submit(Ask());
    prompts.Choose(false);
    prompts.Submit(Ask());
    EXPECT_EQ(answers_, (std::vector<bool>{false, false}));
    EXPECT_EQ(prompts.permissions().entries().size(), 1U);
    EXPECT_TRUE(std::filesystem::is_empty(directory_));
}

TEST_F(PermissionPromptsTest, ForgetsRemovedSpaces) {
    PermissionPrompts prompts(File());
    prompts.Submit(Ask());
    prompts.Choose(true);
    prompts.RetainSpaces({kKey});
    EXPECT_EQ(prompts.permissions().entries().size(), 1U);
    prompts.RetainSpaces({});
    EXPECT_TRUE(prompts.permissions().entries().empty());
    EXPECT_TRUE(PermissionPrompts(File()).permissions().entries().empty());
}

TEST_F(PermissionPromptsTest, KeepsACopyOfAnUnreadableFileBeforeReplacingIt) {
    std::ofstream(File()) << "not json";
    PermissionPrompts prompts(File());
    prompts.Submit(Ask());
    ASSERT_TRUE(prompts.pending().has_value());
    prompts.Choose(true);

    std::ifstream copy(File().string() + ".invalid.bak");
    std::string text;
    std::getline(copy, text);
    EXPECT_EQ(text, "not json");
    EXPECT_EQ(PermissionPrompts(File()).permissions().entries().size(), 1U);
}

TEST(PermissionCardTextTest, NamesTheSiteTheDevicesAndASystemRefusal) {
    const PermissionCardText both = MakePermissionCardText(
        "https://meet.example", {PermissionKind::kCamera, PermissionKind::kMicrophone}, false,
        false);
    EXPECT_EQ(both.site, "meet.example");
    EXPECT_EQ(both.wants, "wants to use your camera and microphone");
    EXPECT_TRUE(both.note.empty());

    const PermissionCardText blocked =
        MakePermissionCardText("http://localhost:3000", {PermissionKind::kMicrophone}, true, true);
    EXPECT_EQ(blocked.site, "http://localhost:3000");
    EXPECT_EQ(blocked.wants, "wants to use your microphone");
    EXPECT_EQ(blocked.note, "macOS blocks the microphone for Island.");
}

TEST(PermissionCardTextTest, KeepsTheEndOfALongHost) {
    const std::string host = std::string(60, 'a') + ".evil.example";
    const PermissionCardText text =
        MakePermissionCardText("https://" + host, {PermissionKind::kCamera}, false, false);
    EXPECT_EQ(text.site, "…" + host.substr(host.size() - 40));
}

}  // namespace
}  // namespace island
