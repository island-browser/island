#include "lifecycle_config.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string_view>

TEST(WindowConfiguration, DefinesThePhaseZeroNativeWindow) {
    EXPECT_EQ(island::kWindowTitle, "Island");
    EXPECT_EQ(island::kWindowWidth, 1024);
    EXPECT_EQ(island::kWindowHeight, 768);
}

// R-C3: the production default closes the DevTools Protocol port; the phase-0 value 9222 is
// reachable only through --island-dev-remote-debugging.
TEST(WindowConfiguration, ProductionRemoteDebuggingPortIsZero) {
    EXPECT_EQ(island::kRemoteDebuggingPort, 0);
}

TEST(WindowConfiguration, NeverReachesTheMacOSKeychain) {
    // Without the mock keychain Chromium looks up "Chromium Safe Storage" in the
    // login keychain at startup and macOS answers with a "Keychain Not Found"
    // or access dialog.
    const bool mock_keychain =
        std::find(island::kBrowserProcessSwitches.begin(), island::kBrowserProcessSwitches.end(),
                  std::string_view("use-mock-keychain")) != island::kBrowserProcessSwitches.end();
#if defined(__APPLE__)
    EXPECT_TRUE(mock_keychain);
#else
    EXPECT_FALSE(mock_keychain);
#endif
}

TEST(WindowConfiguration, APageThatAsksForAPasswordReachesIsland) {
    // Without the switch CEF never calls GetAuthCredentials for a page's request.
    EXPECT_NE(
        std::find(island::kBrowserProcessSwitches.begin(), island::kBrowserProcessSwitches.end(),
                  std::string_view("disable-chrome-login-prompt")),
        island::kBrowserProcessSwitches.end());
}

TEST(WindowConfiguration, LinuxUsesBasicPasswordStore) {
    const bool uses_basic = std::find(island::kBrowserProcessSwitches.begin(),
                                      island::kBrowserProcessSwitches.end(),
                                      "password-store=basic") !=
                            island::kBrowserProcessSwitches.end();
#if defined(__linux__)
    EXPECT_TRUE(uses_basic);
#else
    EXPECT_FALSE(uses_basic);
#endif
}
