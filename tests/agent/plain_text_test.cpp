#include "plain_text.h"

#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "plan_edits.h"

namespace island::agent {
namespace {

TEST(PlainTextTest, AtSignsInOutsideTextStayText) {
    const std::pair<const char*, const char*> cases[] = {
        {"a @note.txt", "a @ note.txt"},
        {"@note.txt", "@ note.txt"},
        {"a\n@note.txt", "a\n@ note.txt"},
        {"\"@note.txt\"", "\"@ note.txt\""},
        {"see @\"note.txt\"", "see @ \"note.txt\""},
        {"see @/dir/note", "see @ /dir/note"},
        {"see @~/note", "see @ ~/note"},
        {"word@/dir", "word@ /dir"},
        {"a\xC2\xA0@note", "a\xC2\xA0@ note"},
        {"x://y\xE3\x80\x80@note", "x://y\xE3\x80\x80@ note"},
        {"@https://x.test", "@ https://x.test"},
    };
    for (const auto& [in, out] : cases) EXPECT_EQ(PlainAtSigns(in), out) << in;
}

TEST(PlainTextTest, AddressesAndUrlsAreLeftAlone) {
    for (const char* text : {"write to jo.doe+x@example.com today", "https://x.test/@user/post",
                             "https://user@x.test/", "trailing @", "a @ b", ""}) {
        EXPECT_EQ(PlainAtSigns(text), text);
    }
    EXPECT_EQ(PlainAtSigns("https://x.test/@/a"), "https://x.test/%40/a");
}

TEST(PlainTextTest, PlanMessagesKeepAtSignsAsText) {
    const std::vector<AcpPlanEntry> plan = {{.content = "Read @note.txt and @~/a"}};
    PlanEdits edits;
    const std::string run = BuildPlanRunMessage(plan, edits, std::nullopt);
    EXPECT_NE(run.find("Read @ note.txt and @ ~/a"), std::string::npos) << run;
    EXPECT_EQ(BuildExpandMessage("@/a"), "Expand step @ /a");
    EXPECT_EQ(BuildBranchFromMessage("@a"), "Add a branch after step @ a");
    EXPECT_EQ(BuildRetryMessage("@a"), "Retry step @ a.");
}

}  // namespace
}  // namespace island::agent
