#include "relaunch_args.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace island {
namespace {

TEST(RelaunchArgs, ExtractsWebUrlsAndIgnoresSwitches) {
    const std::vector<std::string> arguments = {"--island-smoke-test", "https://a.test/x",
                                                "-psn_0_1", "b.test", "file:///etc/passwd"};
    EXPECT_EQ(RelaunchUrls(arguments), (std::vector<std::string>{"https://a.test/x", "b.test"}));
}

TEST(RelaunchArgs, CapsTheListAtTwentyUrls) {
    std::vector<std::string> arguments;
    for (int index = 0; index < 30; ++index) {
        arguments.push_back("https://a.test/" + std::to_string(index));
    }
    EXPECT_EQ(RelaunchUrls(arguments).size(), 20u);
}

// Characterization: these shapes are not hosts or are already explicit, and the parser has always
// handled them this way.
TEST(RelaunchArgs, KeepsHostsWithPortsPathsAndUpperCaseSchemes) {
    const std::vector<std::string> arguments = {"localhost:8080/x", "HTTPS://A.TEST"};
    EXPECT_EQ(RelaunchUrls(arguments), arguments);
}

TEST(RelaunchArgs, DropsMalformedHostsAndUserInfo) {
    const std::vector<std::string> arguments = {"a.test:", "a.test:x", "user@a.test"};
    EXPECT_TRUE(RelaunchUrls(arguments).empty());
}

// A shell that passes `island notes.txt` means a file, not https://notes.txt.
TEST(RelaunchArgs, DropsFileNamesThatLookLikeHosts) {
    const std::vector<std::string> arguments = {"notes.txt", "report.PDF", "page.html",
                                                "photo.jpeg", "data.json"};
    EXPECT_TRUE(RelaunchUrls(arguments).empty());
}

// Real top-level domains that share letters with file extensions stay addresses.
TEST(RelaunchArgs, KeepsTopLevelDomainsThatAreNotFileExtensions) {
    const std::vector<std::string> arguments = {"example.zip", "shop.mov", "site.py"};
    EXPECT_EQ(RelaunchUrls(arguments), arguments);
}

}  // namespace
}  // namespace island
