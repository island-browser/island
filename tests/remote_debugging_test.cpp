#include "remote_debugging.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace island {
namespace {

const std::vector<std::string> kUserDebuggingSwitches = {"remote-debugging-port",
                                                         "remote-debugging-pipe"};

// The plan always strips both switches, so a user-passed --remote-debugging-port or -pipe never
// reaches Chromium. The dev port (settings.remote_debugging_port) is the only source of the port.
TEST(RemoteDebuggingPlan, AlwaysStripsBothSwitchesAndAllowsOnlyTheLoopbackOriginWithAPort) {
    const RemoteDebuggingSwitchPlan off = PlanRemoteDebuggingSwitches(std::nullopt);
    EXPECT_EQ(off.remove, kUserDebuggingSwitches);
    EXPECT_TRUE(off.append.empty());

    const RemoteDebuggingSwitchPlan on = PlanRemoteDebuggingSwitches(9333);
    EXPECT_EQ(on.remove, kUserDebuggingSwitches);
    const std::vector<std::pair<std::string, std::string>> expected = {
        {"remote-debugging-port", "9333"}, {"remote-allow-origins", "http://127.0.0.1:9333"}};
    EXPECT_EQ(on.append, expected);
}

}  // namespace
}  // namespace island
