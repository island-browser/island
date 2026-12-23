#include "dev_capture.h"

#include <gtest/gtest.h>

#include <optional>
#include <string_view>
#include <vector>

namespace island {
namespace {

DevCaptureOptions ParseArgs(std::vector<std::string_view> arguments) {
    return DevCaptureOptions::Parse(arguments);
}

TEST(DevCaptureOptions, IsDisabledWithoutDevFlags) {
    const DevCaptureOptions options = ParseArgs({"island_browser", "--island-smoke-test"});
    EXPECT_FALSE(options.enabled());
    EXPECT_TRUE(options.actions.empty());
    EXPECT_TRUE(options.capture_path.empty());
    EXPECT_DOUBLE_EQ(options.delay_seconds, 3.0);
    EXPECT_FALSE(options.keep_open);
}

TEST(DevCaptureOptions, ParsesActionsCaptureDelayAndKeepOpen) {
    const DevCaptureOptions options = ParseArgs(
        {"island_browser", "--island-dev-actions=welcome,theme:dark,,command_palette",
         "--island-dev-capture=/tmp/shot.png", "--island-dev-delay=1.5", "--island-dev-keep-open"});
    EXPECT_TRUE(options.enabled());
    EXPECT_EQ(options.actions,
              (std::vector<std::string>{"welcome", "theme:dark", "command_palette"}));
    EXPECT_EQ(options.capture_path, "/tmp/shot.png");
    EXPECT_DOUBLE_EQ(options.delay_seconds, 1.5);
    EXPECT_TRUE(options.keep_open);
}

TEST(DevCaptureOptions, IgnoresMalformedOrOutOfRangeDelays) {
    EXPECT_DOUBLE_EQ(ParseArgs({"--island-dev-delay=abc"}).delay_seconds, 3.0);
    EXPECT_DOUBLE_EQ(ParseArgs({"--island-dev-delay=2s"}).delay_seconds, 3.0);
    EXPECT_DOUBLE_EQ(ParseArgs({"--island-dev-delay=-1"}).delay_seconds, 3.0);
    EXPECT_DOUBLE_EQ(ParseArgs({"--island-dev-delay=600"}).delay_seconds, 3.0);
    EXPECT_DOUBLE_EQ(ParseArgs({"--island-dev-delay=0"}).delay_seconds, 0.0);
}

TEST(DevCaptureActions, MenuBackedNamesMapToTheirSelectors) {
    EXPECT_EQ(DevActionSelectorName("command_palette"), "openCommandPalette:");
    EXPECT_EQ(DevActionSelectorName("space_menu"), "openSpaceMenu:");
    EXPECT_EQ(DevActionSelectorName("cheatsheet"), "showCheatsheet:");
    EXPECT_EQ(DevActionSelectorName("theme:dark"), "useDarkTheme:");
    EXPECT_TRUE(DevActionSelectorName("navigate:https://example.com").empty());
    EXPECT_TRUE(DevActionSelectorName("no_such_action").empty());
}

TEST(DevCaptureActions, SettingsActionOpensANamedSection) {
    EXPECT_EQ(DevSettingsSectionName("settings:shortcuts"), "shortcuts");
    EXPECT_EQ(DevSettingsSectionName("settings:appearance"), "appearance");
    EXPECT_TRUE(DevSettingsSectionName("settings:").empty());
    EXPECT_TRUE(DevSettingsSectionName("settings").empty());
    EXPECT_TRUE(DevSettingsSectionName("navigate:settings:shortcuts").empty());
}

TEST(DevCaptureActions, ParsesSpaceIconActions) {
    EXPECT_EQ(ParseDevSpaceIconAction("space_icon:1=briefcase"),
              (DevSpaceIconAction{.index = 1, .icon_id = "briefcase"}));
    EXPECT_EQ(ParseDevSpaceIconAction("space_icon:0=none"),
              (DevSpaceIconAction{.index = 0, .icon_id = ""}));
    EXPECT_FALSE(ParseDevSpaceIconAction("space_icon:x=home").has_value());
    EXPECT_FALSE(ParseDevSpaceIconAction("space_icon:0=unknown").has_value());
    EXPECT_FALSE(ParseDevSpaceIconAction("space_icon:0=").has_value());
}

}  // namespace
TEST(DevCaptureOptions, ParsesAgentFixtureConfirm) {
    EXPECT_EQ(DevAgentFixtureName("agent_fixture:confirm"), "confirm");
    EXPECT_TRUE(DevAgentFixtureName("agent_fixture:").empty());
    EXPECT_TRUE(DevAgentFixtureName("agent_fixture").empty());
    EXPECT_TRUE(DevAgentFixtureName("navigate:agent_fixture:confirm").empty());
    EXPECT_TRUE(DevActionSelectorName("agent_fixture:confirm").empty());
    const DevCaptureOptions options = ParseArgs(
        {"--island-dev-actions=theme:light,toggle_agent,agent_fixture:confirm"});
    EXPECT_EQ(options.actions.back(), "agent_fixture:confirm");
    EXPECT_EQ(DevAgentFixtureName("agent_fixture:queue"), "queue");
    EXPECT_EQ(DevAgentFixtureName("agent_fixture:thread"), "thread");
}

}  // namespace island

namespace island {
namespace {

TEST(DevCaptureOptions, RemoteDebuggingFlagParsesPortAndRejectsOutOfRange) {
    EXPECT_EQ(ParseArgs({"island_browser"}).remote_debugging_port, std::nullopt);
    EXPECT_EQ(ParseArgs({"island_browser", "--island-dev-remote-debugging"}).remote_debugging_port,
              9222);
    EXPECT_EQ(
        ParseArgs({"island_browser", "--island-dev-remote-debugging=9333"}).remote_debugging_port,
        9333);
    for (const std::string_view bad : {"--island-dev-remote-debugging=80",
                                       "--island-dev-remote-debugging=70000",
                                       "--island-dev-remote-debugging=abc",
                                       "--island-dev-remote-debugging="}) {
        EXPECT_EQ(ParseArgs({"island_browser", bad}).remote_debugging_port, std::nullopt) << bad;
    }
}

TEST(DevCaptureOptions, DisplayFlagKeepsItsValueEvenWhenMalformed) {
    EXPECT_EQ(ParseArgs({"island_browser"}).display, std::nullopt);
    EXPECT_EQ(ParseArgs({"--island-dev-display=3840,600"}).display, "3840,600");
    // Kept rather than ignored, so the launch is refused instead of using the main screen.
    EXPECT_EQ(ParseArgs({"--island-dev-display"}).display, "");
    EXPECT_EQ(ParseArgs({"--island-dev-display="}).display, "");
    EXPECT_FALSE(ParseArgs({"--island-dev-display=3840,600"}).enabled());
}

// A main display with a menu bar and a second display on its right.
const std::vector<DevDisplay> kDisplays = {
    {.bounds = {.x = 0, .y = 0, .width = 2560, .height = 1440},
     .work_area = {.x = 0, .y = 25, .width = 2560, .height = 1415}},
    {.bounds = {.x = 2560, .y = 0, .width = 2560, .height = 1440},
     .work_area = {.x = 2560, .y = 25, .width = 2560, .height = 1415}},
};

TEST(DevWindowBounds, CentersInTheWorkAreaOfTheDisplayContainingThePoint) {
    const DipRect second{.x = 3120, .y = 282, .width = 1440, .height = 900};
    EXPECT_EQ(DevWindowBounds("2560,0", kDisplays, 1440, 900), second);
    EXPECT_EQ(DevWindowBounds("5119,1439", kDisplays, 1440, 900), second);
    EXPECT_EQ(DevWindowBounds("2559,0", kDisplays, 1440, 900),
              (DipRect{.x = 560, .y = 282, .width = 1440, .height = 900}));
}

TEST(DevWindowBounds, ShrinksToASmallDisplayAndAcceptsNegativeCoordinates) {
    const std::vector<DevDisplay> left = {
        {.bounds = {.x = -1280, .y = -100, .width = 1280, .height = 720},
         .work_area = {.x = -1280, .y = -75, .width = 1280, .height = 695}}};
    EXPECT_EQ(DevWindowBounds("-1,-100", left, 1440, 900),
              (DipRect{.x = -1280, .y = -75, .width = 1280, .height = 695}));
}

TEST(DevWindowBounds, RejectsPointsOffEveryDisplayAndMalformedPoints) {
    for (const std::string_view bad :
         {"5120,0", "-1,0", "0,1440", "", ",", "2560", "2560,", ",0", "2560,0,0", "2560,0x",
          " 2560,0", "2560.5,0", "99999999999,0"}) {
        EXPECT_EQ(DevWindowBounds(bad, kDisplays, 1440, 900), std::nullopt) << bad;
    }
    EXPECT_EQ(DevWindowBounds("0,0", {}, 1440, 900), std::nullopt);
}

}  // namespace
}  // namespace island
