#include "retired_pages.h"

#include <memory>
#include <utility>

#include "gtest/gtest.h"

namespace island {
namespace {

bool Out(const std::shared_ptr<int>&) { return false; }

TEST(RetiredPagesTest, APageGoesAtTheNextReleaseAndOnlyThen) {
    RetiredPages<std::shared_ptr<int>> pages;
    auto page = std::make_shared<int>(0);
    const std::weak_ptr<int> alive = page;
    pages.Add(1, std::move(page), /*keeps_downloads=*/true);
    EXPECT_FALSE(alive.expired());

    static_cast<void>(pages.Take(Out, [](int) { return false; }));
    EXPECT_TRUE(alive.expired());
    EXPECT_TRUE(pages.empty());
}

TEST(RetiredPagesTest, APageWithADownloadStaysUntilTheDownloadIsOver) {
    RetiredPages<std::shared_ptr<int>> pages;
    pages.Add(1, std::make_shared<int>(1), true);
    pages.Add(2, std::make_shared<int>(2), true);
    pages.Add(3, std::make_shared<int>(3), false);
    const auto only_one_and_three = [](int id) { return id != 2; };

    const auto gone = pages.Take(Out, only_one_and_three);
    ASSERT_EQ(gone.size(), 2U);
    EXPECT_EQ(*gone[0], 2);
    EXPECT_EQ(*gone[1], 3);  // not kept for a download: its profile is being cleared
    EXPECT_FALSE(pages.empty());

    EXPECT_EQ(pages.Take(Out, [](int) { return false; }).size(), 1U);
    EXPECT_TRUE(pages.empty());
}

TEST(RetiredPagesTest, APageStillInTheWindowStays) {
    RetiredPages<std::shared_ptr<int>> pages;
    pages.Add(1, std::make_shared<int>(1), false);
    const auto in_window = [](const std::shared_ptr<int>&) { return true; };
    EXPECT_TRUE(pages.Take(in_window, [](int) { return false; }).empty());
    EXPECT_EQ(pages.Take(Out, [](int) { return false; }).size(), 1U);
}

TEST(RetirePlanTest, APageWithNoDialogAndNoDownloadIsDestroyedAsItIs) {
    const RetirePlan plan = PlanRetirement(false, false, false);
    EXPECT_FALSE(plan.empty);
    EXPECT_FALSE(plan.await_new_document);
}

TEST(RetirePlanTest, ADialogEmptiesThePageAndWaitsForItsNewDocument) {
    for (const bool download : {false, true}) {
        const RetirePlan plan = PlanRetirement(true, download, false);
        EXPECT_TRUE(plan.empty);
        EXPECT_TRUE(plan.await_new_document);
    }
}

TEST(RetirePlanTest, ADownloadAloneEmptiesThePageWithoutWaitingForIt) {
    const RetirePlan plan = PlanRetirement(false, true, false);
    EXPECT_TRUE(plan.empty);
    EXPECT_FALSE(plan.await_new_document);
}

TEST(RetirePlanTest, QuittingDestroysAtOnce) {
    const RetirePlan plan = PlanRetirement(true, true, true);
    EXPECT_FALSE(plan.empty);
    EXPECT_FALSE(plan.await_new_document);
}

TEST(RetiredPagesTest, ShutdownTakesEveryPage) {
    RetiredPages<std::shared_ptr<int>> pages;
    pages.Add(1, std::make_shared<int>(1), true);
    EXPECT_EQ(pages.TakeAll().size(), 1U);
    EXPECT_TRUE(pages.empty());
}

}  // namespace
}  // namespace island
