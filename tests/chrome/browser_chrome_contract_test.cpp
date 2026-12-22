#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "browser_chrome.h"
#include "design_tokens.h"
#include "sidebar_collection.h"

namespace island {
namespace {

const ChromeViewTreeNode* FindChild(const ChromeViewTreeNode& node, ChromeViewId id) {
    for (const ChromeViewTreeNode& child : node.children) {
        if (child.id == id) {
            return &child;
        }
        if (const ChromeViewTreeNode* match = FindChild(child, id); match != nullptr) {
            return match;
        }
    }
    return nullptr;
}

TEST(BrowserChromeContractTest, GivenTheChromeTreeWhenInspectedThenItHasOneRailAndOneBrowserView) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract();

    ASSERT_EQ(tree.id, ChromeViewId::kRoot);
    // Rail, page content, and the (zero-width while closed) agent panel column.
    ASSERT_EQ(tree.children.size(), 3U);
    EXPECT_EQ(tree.children[0].id, ChromeViewId::kRail);
    EXPECT_EQ(tree.children[1].id, ChromeViewId::kBrowserContent);
    EXPECT_EQ(tree.children[2].id, ChromeViewId::kAgentPanel);
    EXPECT_TRUE(tree.children[2].children.empty());
    ASSERT_NE(FindChild(tree, ChromeViewId::kBrowserContent), nullptr);
    const ChromeViewTreeNode* browser_content = FindChild(tree, ChromeViewId::kBrowserContent);
    ASSERT_EQ(browser_content->children.size(), 1U);
    EXPECT_EQ(browser_content->children[0].id, ChromeViewId::kBrowserView);
}

TEST(BrowserChromeContractTest,
     GivenTheAddressControlWhenInspectedThenItContainsLocationReloadAndReader) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract();
    const ChromeViewTreeNode* rail = FindChild(tree, ChromeViewId::kRail);
    ASSERT_NE(rail, nullptr);
    const ChromeViewTreeNode* navigation_row = FindChild(*rail, ChromeViewId::kNavigationRow);
    const ChromeViewTreeNode* address_row = FindChild(*rail, ChromeViewId::kAddressRow);

    ASSERT_NE(navigation_row, nullptr);
    ASSERT_EQ(navigation_row->children.size(), 2U);
    EXPECT_EQ(navigation_row->children[0].id, ChromeViewId::kBack);
    EXPECT_EQ(navigation_row->children[1].id, ChromeViewId::kForward);
    ASSERT_NE(address_row, nullptr);
    ASSERT_EQ(address_row->children.size(), 4U);
    EXPECT_EQ(address_row->children[0].id, ChromeViewId::kAddressLocationIcon);
    EXPECT_EQ(address_row->children[1].id, ChromeViewId::kAddress);
    EXPECT_EQ(address_row->children[2].id, ChromeViewId::kReload);
    EXPECT_EQ(address_row->children[3].id, ChromeViewId::kReaderButton);
}

TEST(BrowserChromeContractTest, GivenTheCurrentPageWhenInspectedThenItHasFallbackAndIndicator) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract();
    const ChromeViewTreeNode* rail = FindChild(tree, ChromeViewId::kRail);
    ASSERT_NE(rail, nullptr);
    const ChromeViewTreeNode* active_page = FindChild(*rail, ChromeViewId::kActivePage);

    ASSERT_NE(FindChild(*rail, ChromeViewId::kNavigationRow), nullptr);
    ASSERT_NE(FindChild(*rail, ChromeViewId::kAddressRow), nullptr);
    ASSERT_NE(FindChild(*rail, ChromeViewId::kValidationMessage), nullptr);
    ASSERT_NE(FindChild(*rail, ChromeViewId::kSpacer), nullptr);
    ASSERT_NE(FindChild(*rail, ChromeViewId::kDivider), nullptr);
    ASSERT_NE(active_page, nullptr);
    ASSERT_EQ(active_page->children.size(), 3U);
    EXPECT_EQ(active_page->children[0].id, ChromeViewId::kActivePageFallbackFavicon);
    EXPECT_EQ(active_page->children[1].id, ChromeViewId::kActiveTab);
    EXPECT_EQ(active_page->children[2].id, ChromeViewId::kActivePageIndicator);
}

TEST(BrowserChromeContractTest,
     GivenTheRailWhenInspectedThenItExposesTabStripAndSpaceSwitcherCollections) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract();
    const ChromeViewTreeNode* rail = FindChild(tree, ChromeViewId::kRail);
    ASSERT_NE(rail, nullptr);

    const ChromeViewTreeNode* tab_strip = FindChild(*rail, ChromeViewId::kTabStrip);
    ASSERT_NE(tab_strip, nullptr);
    EXPECT_EQ(tab_strip->children.size(), 0U);

    const ChromeViewTreeNode* space_switcher = FindChild(*rail, ChromeViewId::kSpaceSwitcher);
    ASSERT_NE(space_switcher, nullptr);
    EXPECT_EQ(space_switcher->children.size(), 0U);
}

TEST(BrowserChromeContractTest, GivenTabStripEntriesWhenProjectedThenEachEntryHasTheTabItemShape) {
    const std::vector<TabStripEntrySnapshot> tabs = {
        {.title = "Island"},
        {.title = "A very long page title that must truncate in the rail"},
    };
    const std::vector<SpaceSwitcherEntrySnapshot> spaces = {
        {.color = ArgbColor{0xFF336699}, .name = "Personal"}};
    const ChromeViewTreeNode tree = BrowserChrome::CollectionCountContract(tabs, spaces);
    const ChromeViewTreeNode* tab_strip = FindChild(tree, ChromeViewId::kTabStrip);
    ASSERT_NE(tab_strip, nullptr);

    // The New tab row leads the list when there is no tabs header (Arc without favorites).
    ASSERT_EQ(tab_strip->children.size(), tabs.size() + 1);
    EXPECT_EQ(tab_strip->children.back().id, ChromeViewId::kTabsNewTabRow);
    for (const ChromeViewTreeNode& entry : tab_strip->children) {
        if (entry.id == ChromeViewId::kTabsNewTabRow) {
            EXPECT_TRUE(entry.children.empty());
            continue;
        }
        EXPECT_EQ(entry.id, ChromeViewId::kTabStripEntry);
        ASSERT_EQ(entry.children.size(), 3U);
        EXPECT_EQ(entry.children[0].id, ChromeViewId::kTabStripEntryFavicon);
        EXPECT_EQ(entry.children[1].id, ChromeViewId::kTabStripEntryTitle);
        EXPECT_EQ(entry.children[2].id, ChromeViewId::kTabStripEntryClose);
        for (const ChromeViewTreeNode& child : entry.children) {
            EXPECT_TRUE(child.children.empty());
        }
    }
}

TEST(BrowserChromeContractTest,
     GivenSpaceSwitcherEntriesWhenProjectedThenEachEntryHasTheSpaceItemShape) {
    const std::vector<TabStripEntrySnapshot> tabs = {{.title = "Island"}};
    const std::vector<SpaceSwitcherEntrySnapshot> spaces = {
        {.color = ArgbColor{0xFF336699}, .name = "Personal"},
        {.color = ArgbColor{0xFF993366},
         .name = "A very long space name that must truncate in the rail"},
    };
    const ChromeViewTreeNode tree = BrowserChrome::CollectionCountContract(tabs, spaces);
    const ChromeViewTreeNode* space_switcher = FindChild(tree, ChromeViewId::kSpaceSwitcher);
    ASSERT_NE(space_switcher, nullptr);

    ASSERT_EQ(space_switcher->children.size(), spaces.size());
    for (const ChromeViewTreeNode& entry : space_switcher->children) {
        EXPECT_EQ(entry.id, ChromeViewId::kSpaceSwitcherEntry);
        ASSERT_EQ(entry.children.size(), 2U);
        EXPECT_EQ(entry.children[0].id, ChromeViewId::kSpaceSwitcherEntryColorMark);
        EXPECT_EQ(entry.children[1].id, ChromeViewId::kSpaceSwitcherEntryName);
        for (const ChromeViewTreeNode& child : entry.children) {
            EXPECT_TRUE(child.children.empty());
        }
    }
}

TEST(BrowserChromeContractTest,
     GivenNoTabsOrSpacesWhenProjectedThenBothCollectionsAreEmptyAndFixedRegionsRemain) {
    const ChromeViewTreeNode tree = BrowserChrome::CollectionCountContract({}, {});
    const ChromeViewTreeNode* tab_strip = FindChild(tree, ChromeViewId::kTabStrip);
    const ChromeViewTreeNode* space_switcher = FindChild(tree, ChromeViewId::kSpaceSwitcher);
    ASSERT_NE(tab_strip, nullptr);
    ASSERT_NE(space_switcher, nullptr);
    // The New tab row is the list's only child when there are no tabs.
    ASSERT_EQ(tab_strip->children.size(), 1U);
    EXPECT_EQ(tab_strip->children[0].id, ChromeViewId::kTabsNewTabRow);
    EXPECT_TRUE(space_switcher->children.empty());

    const ChromeViewTreeNode* rail = FindChild(tree, ChromeViewId::kRail);
    ASSERT_NE(rail, nullptr);
    EXPECT_NE(FindChild(*rail, ChromeViewId::kNavigationRow), nullptr);
    EXPECT_NE(FindChild(*rail, ChromeViewId::kAddressRow), nullptr);
    EXPECT_NE(FindChild(*rail, ChromeViewId::kActivePage), nullptr);
    const ChromeViewTreeNode* browser_content = FindChild(tree, ChromeViewId::kBrowserContent);
    ASSERT_NE(browser_content, nullptr);
    ASSERT_EQ(browser_content->children.size(), 1U);
    EXPECT_EQ(browser_content->children[0].id, ChromeViewId::kBrowserView);
}

// The floating-canvas layout insets the browser view inside the browser_content
// panel by BrowserContentPaddingDip() on every side, so browser_view_bounds is now a
// strict inset of browser_content_bounds rather than equal to it. These tests pin the
// new geometry: the rail stays fixed at 286 DIP, the content panel keeps the remaining
// width, and the view is the content panel shrunk by the gutter (clamped at zero so the
// card never inverts on narrow windows). The ID/tree contract is untouched.
TEST(BrowserChromeContractTest, GivenReferenceWindowBoundsWhenLaidOutThenRailStaysFixed) {
    ChromeTokens tokens;
    tokens.rail_width_dip = 286;
    const ChromeGeometrySnapshot geometry = BrowserChrome::LayoutForBounds(
        DipRect{.x = 0, .y = 0, .width = 1440, .height = 900}, tokens);
    const int pad = BrowserChrome::BrowserContentPaddingDip();

    EXPECT_EQ(geometry.rail_bounds, (DipRect{.x = 0, .y = 0, .width = 286, .height = 900}));
    EXPECT_EQ(geometry.browser_content_bounds,
              (DipRect{.x = 286, .y = 0, .width = 1154, .height = 900}));
    // Flush with the sidebar on its left; inset on the top, right and bottom.
    EXPECT_EQ(geometry.browser_view_bounds,
              (DipRect{.x = 286, .y = pad, .width = 1154 - pad, .height = 900 - 2 * pad}));
}

TEST(BrowserChromeContractTest, GivenMinimumWindowBoundsWhenLaidOutThenBrowserViewStaysNonzero) {
    ChromeTokens tokens;
    tokens.rail_width_dip = 286;
    const ChromeGeometrySnapshot geometry = BrowserChrome::LayoutForBounds(
        DipRect{.x = 0, .y = 0, .width = 800, .height = 560}, tokens);
    const int pad = BrowserChrome::BrowserContentPaddingDip();

    EXPECT_EQ(geometry.rail_bounds, (DipRect{.x = 0, .y = 0, .width = 286, .height = 560}));
    EXPECT_EQ(geometry.browser_content_bounds,
              (DipRect{.x = 286, .y = 0, .width = 514, .height = 560}));
    EXPECT_EQ(geometry.browser_view_bounds,
              (DipRect{.x = 286, .y = pad, .width = 514 - pad, .height = 560 - 2 * pad}));
    EXPECT_GT(geometry.browser_view_bounds.width, 0);
    EXPECT_GT(geometry.browser_view_bounds.height, 0);
}

TEST(BrowserChromeContractTest, GivenNarrowBoundsWhenLaidOutThenBrowserContentClampsAtZero) {
    ChromeTokens tokens;
    tokens.rail_width_dip = 286;
    const ChromeGeometrySnapshot geometry = BrowserChrome::LayoutForBounds(
        DipRect{.x = 0, .y = 0, .width = 200, .height = 560}, tokens);

    EXPECT_EQ(geometry.rail_bounds, (DipRect{.x = 0, .y = 0, .width = 200, .height = 560}));
    EXPECT_EQ(geometry.browser_content_bounds,
              (DipRect{.x = 200, .y = 0, .width = 0, .height = 560}));
    EXPECT_EQ(geometry.browser_view_bounds.width, 0);
    EXPECT_GE(geometry.browser_view_bounds.height, 0);
}

TEST(BrowserChromeContractTest, HiddenNewTabSidebarLeavesNoGutter) {
    auto tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const DipRect root{.width = 1250, .height = 800};
    for (const auto side : {SidebarSide::kLeft, SidebarSide::kRight}) {
        tokens.sidebar_side = side;
        for (const bool expanded : {true, false}) {
            const auto full =
                BrowserChrome::LayoutForBounds(root, tokens, expanded, false, false, false);
            EXPECT_EQ(full.rail_bounds.width, 0);
            EXPECT_EQ(full.browser_view_bounds, root);
            const auto agent =
                BrowserChrome::LayoutForBounds(root, tokens, expanded, true, false, false);
            EXPECT_EQ(agent.agent_panel_bounds.width, BrowserChrome::AgentPanelWidthDip());
            EXPECT_EQ(agent.browser_content_bounds.width + agent.agent_panel_bounds.width,
                      root.width);
            const auto editing =
                BrowserChrome::LayoutForBounds(root, tokens, expanded, false, true, false);
            EXPECT_EQ(editing.toolbar_bounds.width, root.width);
        }
    }
}

TEST(BrowserChromeContractTest, GivenZeroBoundsWhenLaidOutThenEveryChildIsZeroSized) {
    ChromeTokens tokens;
    tokens.rail_width_dip = 286;
    const ChromeGeometrySnapshot geometry = BrowserChrome::LayoutForBounds(DipRect{}, tokens);

    EXPECT_EQ(geometry.rail_bounds, DipRect{});
    EXPECT_EQ(geometry.browser_content_bounds, DipRect{});
    EXPECT_EQ(geometry.browser_view_bounds, DipRect{});
}

TEST(BrowserChromeContractTest, GivenAnAlreadyAppliedGeometryWhenLayoutRepeatsThenItIsANoOp) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const ChromeGeometrySnapshot geometry =
        BrowserChrome::LayoutForBounds({.width = 1440, .height = 900}, tokens);

    const ManagedChromeBounds actual = {
        .rail = geometry.rail_bounds,
        .toolbar = geometry.toolbar_bounds,
        .browser_content = geometry.browser_content_bounds,
        .agent_panel = geometry.agent_panel_bounds,
    };

    EXPECT_TRUE(BrowserChrome::NeedsRelayout(std::nullopt, geometry, actual));
    EXPECT_FALSE(BrowserChrome::NeedsRelayout(geometry, geometry, actual));

    ChromeGeometrySnapshot resized = geometry;
    ++resized.root_bounds.width;
    EXPECT_TRUE(BrowserChrome::NeedsRelayout(geometry, resized, actual));
}

TEST(BrowserChromeContractTest, GivenClobberedChildBoundsWhenGeometryRepeatsThenItIsReapplied) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const ChromeGeometrySnapshot geometry =
        BrowserChrome::LayoutForBounds({.width = 1440, .height = 900}, tokens);
    ManagedChromeBounds actual = {
        .rail = geometry.rail_bounds,
        .toolbar = geometry.toolbar_bounds,
        .browser_content = geometry.browser_content_bounds,
        .agent_panel = geometry.agent_panel_bounds,
    };

    EXPECT_FALSE(BrowserChrome::NeedsRelayout(geometry, geometry, actual));

    actual.browser_content = geometry.root_bounds;
    EXPECT_TRUE(BrowserChrome::NeedsRelayout(geometry, geometry, actual));
}

TEST(BrowserChromeContractTest, GivenTheChromeIdsWhenComparedThenTheyRemainStable) {
    EXPECT_EQ(static_cast<int>(ChromeViewId::kRoot), 1001);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kBack), 1004);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kForward), 1005);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kAddress), 1007);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kReload), 1008);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kActiveTab), 1012);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kBrowserView), 1014);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kAddressLocationIcon), 1015);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kActivePage), 1016);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kActivePageFallbackFavicon), 1017);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kActivePageIndicator), 1018);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kFindBar), 1060);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kReaderButton), 1067);
}

TEST(BrowserChromeContractTest, GivenTheCollectionIdsWhenComparedThenTheyStartAfter1018) {
    EXPECT_GT(static_cast<int>(ChromeViewId::kTabStrip),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kTabStripEntry),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kTabStripEntryFavicon),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kTabStripEntryTitle),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kTabStripEntryClose),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kSpaceSwitcher),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kSpaceSwitcherEntry),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kSpaceSwitcherEntryColorMark),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
    EXPECT_GT(static_cast<int>(ChromeViewId::kSpaceSwitcherEntryName),
              static_cast<int>(ChromeViewId::kActivePageIndicator));
}

TEST(BrowserChromeContractTest, GivenACollapsedSidebarWhenLaidOutThenTheRailKeepsTheIconRailWidth) {
    ChromeTokens tokens = ChromeTokens::ForTheme(ChromeTheme::kLight);
    tokens.rail_width_dip = 286;
    const DipRect root = {.x = 0, .y = 0, .width = 1440, .height = 900};

    const ChromeGeometrySnapshot collapsed =
        BrowserChrome::LayoutForBounds(root, tokens, /*sidebar_expanded=*/false);
    const ChromeGeometrySnapshot expanded =
        BrowserChrome::LayoutForBounds(root, tokens, /*sidebar_expanded=*/true);

    EXPECT_EQ(collapsed.rail_bounds.width, kCollapsedRailWidthDip);
    EXPECT_EQ(collapsed.browser_content_bounds.x, kCollapsedRailWidthDip);
    EXPECT_EQ(collapsed.browser_content_bounds.width, 1440 - kCollapsedRailWidthDip);
    EXPECT_EQ(expanded.rail_bounds.width, 286);
    EXPECT_EQ(expanded.browser_content_bounds.x, 286);
    EXPECT_EQ(expanded.browser_content_bounds.width, 1440 - 286);
    // The two-argument overload is the expanded layout, so every existing
    // caller and contract assertion keeps its meaning.
    EXPECT_EQ(BrowserChrome::LayoutForBounds(root, tokens), expanded);
}

TEST(BrowserChromeContractTest, GivenTheOverlayIdsWhenComparedThenTheyStartAfter1027) {
    EXPECT_EQ(static_cast<int>(ChromeViewId::kHoverSliver), 1028);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kSearchPalette), 1029);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kSearchPaletteQuery), 1030);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kSearchPaletteProvider), 1031);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kSearchPaletteProviderName), 1032);
    EXPECT_GT(static_cast<int>(ChromeViewId::kHoverSliver),
              static_cast<int>(ChromeViewId::kSpaceSwitcherEntryName));
}

TEST(BrowserChromeContractTest, GivenTheOverlayIdsWhenTheTreeIsInspectedThenNoneOfThemAppear) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract();

    // The retired sliver id and the palette are window-level regions reported
    // through CefOverlayController, so the chrome view tree keeps its exact
    // Phase 2/3 shape and never gains an overlay node.
    EXPECT_EQ(FindChild(tree, ChromeViewId::kHoverSliver), nullptr);
    EXPECT_EQ(FindChild(tree, ChromeViewId::kSearchPalette), nullptr);
    EXPECT_EQ(FindChild(tree, ChromeViewId::kSearchPaletteQuery), nullptr);
    EXPECT_EQ(FindChild(tree, ChromeViewId::kSearchPaletteProvider), nullptr);
    EXPECT_EQ(FindChild(tree, ChromeViewId::kSearchPaletteProviderName), nullptr);
    ASSERT_EQ(tree.children.size(), 3U);
}

TEST(BrowserChromeContractTest, GivenTheArcRailWhenInspectedThenItHasNoNewTabRowAndAFooter) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract();
    const ChromeViewTreeNode* rail = FindChild(tree, ChromeViewId::kRail);
    ASSERT_NE(rail, nullptr);
    std::vector<ChromeViewId> order;
    for (const ChromeViewTreeNode& child : rail->children) {
        order.push_back(child.id);
    }
    // Top to bottom: navigation, address, the tab list, then the bottom group (divider, space
    // bar, footer); the current-page card stays last and collapsed. The rail has no New Tab
    // control of its own: the expanded tab list carries the "+ New tab" row, and ⌘T (Ctrl+T),
    // the Browser menu and the palette open tabs too.
    EXPECT_EQ(order,
              (std::vector<ChromeViewId>{ChromeViewId::kNavigationRow, ChromeViewId::kAddressRow,
                                         ChromeViewId::kValidationMessage, ChromeViewId::kTabStrip,
                                         ChromeViewId::kSpacer, ChromeViewId::kDivider,
                                         ChromeViewId::kSpaceSwitcher, ChromeViewId::kRailFooter,
                                         ChromeViewId::kActivePage}));
    const ChromeViewTreeNode* footer = FindChild(*rail, ChromeViewId::kRailFooter);
    ASSERT_NE(footer, nullptr);
    ASSERT_EQ(footer->children.size(), 4U);
    EXPECT_EQ(footer->children[0].id, ChromeViewId::kRailAgentButton);
    EXPECT_EQ(footer->children[1].id, ChromeViewId::kRailTabsButton);
    EXPECT_EQ(footer->children[2].id, ChromeViewId::kRailSettingsButton);
    EXPECT_EQ(footer->children[3].id, ChromeViewId::kRailNewSpaceButton);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kRailNewSpaceButton), 1045);
}

TEST(BrowserChromeContractTest, GivenSpacePillsWhenLabeledThenOnlyTheActiveOneShowsItsName) {
    EXPECT_EQ(BrowserChrome::SpacePillLabel({.name = "research", .active = false}), "R");
    EXPECT_EQ(BrowserChrome::SpacePillLabel({.name = "Research", .active = true}), "Research");
    EXPECT_EQ(BrowserChrome::SpacePillLabel({.name = "\xC3\xA9t\xC3\xA9", .active = false}),
              "\xC3\xA9");
    EXPECT_EQ(BrowserChrome::SpacePillLabel({.name = "", .active = false}), "?");
}

TEST(BrowserChromeContractTest, ExpandedConversationUsesAllSpaceOutsideTheSidebar) {
    auto tokens = ChromeTokens::ForTheme(ChromeTheme::kLight);
    const DipRect root = {.x = 0, .y = 0, .width = 1240, .height = 800};
    for (auto side : {SidebarSide::kLeft, SidebarSide::kRight}) {
        tokens.sidebar_side = side;
        for (bool visible : {true, false}) {
            const auto view =
                BrowserChrome::LayoutForBounds(root, tokens, true, true, true, visible, true);
            EXPECT_EQ(view.agent_panel_bounds.width, root.width - view.rail_bounds.width);
            EXPECT_EQ(view.agent_panel_bounds.x,
                      side == SidebarSide::kLeft ? view.rail_bounds.width : 0);
            EXPECT_EQ(view.agent_panel_bounds.height, root.height);
            EXPECT_EQ(view.browser_content_bounds.width, 0);
            EXPECT_EQ(view.toolbar_bounds.height, 0);
        }
    }
}

TEST(BrowserChromeContractTest, GivenAnOpenAgentPanelWhenLaidOutThenItTakesTheRightColumn) {
    ChromeTokens tokens = ChromeTokens::ForTheme(ChromeTheme::kLight);
    const DipRect root = {.x = 0, .y = 0, .width = 1440, .height = 900};
    const int panel = BrowserChrome::AgentPanelWidthDip();

    const ChromeGeometrySnapshot open = BrowserChrome::LayoutForBounds(root, tokens, true, true);
    EXPECT_EQ(open.agent_panel_bounds,
              (DipRect{.x = 1440 - panel, .y = 0, .width = panel, .height = 900}));
    EXPECT_EQ(open.browser_content_bounds,
              (DipRect{.x = 286, .y = 0, .width = 1440 - 286 - panel, .height = 900}));

    const ChromeGeometrySnapshot closed = BrowserChrome::LayoutForBounds(root, tokens, true, false);
    EXPECT_EQ(closed.agent_panel_bounds, (DipRect{.x = 1440, .y = 0, .width = 0, .height = 900}));
    EXPECT_EQ(closed, BrowserChrome::LayoutForBounds(root, tokens));
}

TEST(BrowserChromeContractTest,
     GivenANarrowWindowWhenTheAgentPanelOpensThenThePageKeepsItsMinimum) {
    ChromeTokens tokens = ChromeTokens::ForTheme(ChromeTheme::kLight);
    const ChromeGeometrySnapshot compact = BrowserChrome::LayoutForBounds(
        DipRect{.x = 0, .y = 0, .width = 800, .height = 560}, tokens, true, true);
    EXPECT_EQ(compact.browser_content_bounds.width, BrowserChrome::MinimumBrowserContentWidthDip());
    EXPECT_EQ(compact.agent_panel_bounds.width, 800 - 286 - 320);

    const ChromeGeometrySnapshot tiny = BrowserChrome::LayoutForBounds(
        DipRect{.x = 0, .y = 0, .width = 500, .height = 560}, tokens, true, true);
    EXPECT_EQ(tiny.agent_panel_bounds.width, 0);
    EXPECT_EQ(tiny.browser_content_bounds.width, 500 - 286);
}

// Native (2026-10-16 owner request): one Agent entry at the sidebar bottom, no toolbar Agent,
// no New Tab row, and a switcher row with the space segments.
std::vector<ChromeViewId> ChildIds(const ChromeViewTreeNode& node) {
    std::vector<ChromeViewId> ids;
    for (const ChromeViewTreeNode& child : node.children) {
        ids.push_back(child.id);
    }
    return ids;
}

TEST(BrowserChromeNativeContractTest, GivenNativeLookWhenInspectedThenTheToolbarHasNoAgentButton) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract(LookPreset::kNative);
    const ChromeViewTreeNode* toolbar = FindChild(tree, ChromeViewId::kToolbar);
    ASSERT_NE(toolbar, nullptr);
    EXPECT_EQ(ChildIds(*toolbar),
              (std::vector<ChromeViewId>{ChromeViewId::kNavigationRow, ChromeViewId::kAddressRow,
                                         ChromeViewId::kToolbarShare}));
    EXPECT_EQ(FindChild(tree, ChromeViewId::kToolbarAgent), nullptr);
}

TEST(BrowserChromeNativeContractTest, GivenNativeRailWhenInspectedThenBottomHoldsAgentAndSwitcher) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract(LookPreset::kNative);
    const ChromeViewTreeNode* rail = FindChild(tree, ChromeViewId::kRail);
    ASSERT_NE(rail, nullptr);
    // There is no New Tab row: the rail holds the tab list and no row above it.
    EXPECT_EQ(ChildIds(*rail),
              (std::vector<ChromeViewId>{ChromeViewId::kValidationMessage, ChromeViewId::kTabStrip,
                                         ChromeViewId::kSpacer, ChromeViewId::kDivider,
                                         ChromeViewId::kRailFooter, ChromeViewId::kActivePage}));
    const ChromeViewTreeNode* footer = FindChild(*rail, ChromeViewId::kRailFooter);
    ASSERT_NE(footer, nullptr);
    // kDivider is the one-DIP hairline immediately above the footer. Top to bottom inside it:
    // the switcher row, then the aligned Agent row at the very bottom.
    EXPECT_EQ(ChildIds(*footer), (std::vector<ChromeViewId>{ChromeViewId::kRailSwitcherRow,
                                                            ChromeViewId::kRailAgentRow}));
    const ChromeViewTreeNode* agent_row = FindChild(*footer, ChromeViewId::kRailAgentRow);
    ASSERT_NE(agent_row, nullptr);
    EXPECT_EQ(ChildIds(*agent_row), (std::vector<ChromeViewId>{ChromeViewId::kRailAgentButton,
                                                               ChromeViewId::kRailAgentMeta,
                                                               ChromeViewId::kRailAgentKeycap}));
    const ChromeViewTreeNode* switcher_row = FindChild(*footer, ChromeViewId::kRailSwitcherRow);
    ASSERT_NE(switcher_row, nullptr);
    EXPECT_EQ(ChildIds(*switcher_row),
              (std::vector<ChromeViewId>{
                  ChromeViewId::kSpaceSwitcher, ChromeViewId::kRailNewSpaceButton,
                  ChromeViewId::kRailTabsButton, ChromeViewId::kRailSettingsButton}));
    EXPECT_EQ(static_cast<int>(ChromeViewId::kRailSwitcherRow), 1076);
}

TEST(BrowserChromeNativeContractTest, GivenNativeTabsWhenProjectedThenTheNewTabRowFollowsAllTabs) {
    // 0.9 owner feedback (2026-10-26) brings the "+ New tab" row back: exactly one, directly under
    // the tabs header and before the first tab row.
    const std::vector<SpaceSwitcherEntrySnapshot> spaces = {{.name = "Default", .active = true}};
    for (const std::size_t count : {std::size_t{0}, std::size_t{1}, std::size_t{3}}) {
        std::vector<TabStripEntrySnapshot> tabs(count, TabStripEntrySnapshot{.title = "Island"});
        const ChromeViewTreeNode tree =
            BrowserChrome::CollectionCountContract(tabs, spaces, LookPreset::kNative);
        const ChromeViewTreeNode* tab_strip = FindChild(tree, ChromeViewId::kTabStrip);
        ASSERT_NE(tab_strip, nullptr);
        // The list holds only tab rows, section headers, kickers and the New tab row.
        std::size_t new_tab_rows = 0;
        for (const ChromeViewTreeNode& child : tab_strip->children) {
            EXPECT_TRUE(child.id == ChromeViewId::kTabStripEntry ||
                        child.id == ChromeViewId::kTabsSectionHeader ||
                        child.id == ChromeViewId::kFavoritesSectionHeader ||
                        child.id == ChromeViewId::kTabGroupKicker ||
                        child.id == ChromeViewId::kTabsNewTabRow);
            new_tab_rows += child.id == ChromeViewId::kTabsNewTabRow ? 1U : 0U;
        }
        EXPECT_EQ(new_tab_rows, 1U);
        const std::size_t position = count == 0 ? 0U : count + 1U;
        ASSERT_LT(position, tab_strip->children.size());
        EXPECT_EQ(tab_strip->children[position].id, ChromeViewId::kTabsNewTabRow);
        EXPECT_EQ(tab_strip->children[position].name, "New tab");
    }
}

TEST(BrowserChromeNativeContractTest, GivenNativeSpacesWhenProjectedThenEachSegmentHasNoColorMark) {
    const std::vector<TabStripEntrySnapshot> tabs = {{.title = "Island"}};
    const std::vector<SpaceSwitcherEntrySnapshot> spaces = {{.name = "Default", .active = true},
                                                            {.name = "Work"}};
    const ChromeViewTreeNode tree =
        BrowserChrome::CollectionCountContract(tabs, spaces, LookPreset::kNative);
    const ChromeViewTreeNode* switcher = FindChild(tree, ChromeViewId::kSpaceSwitcher);
    ASSERT_NE(switcher, nullptr);
    ASSERT_EQ(switcher->children.size(), spaces.size());
    for (const ChromeViewTreeNode& segment : switcher->children) {
        EXPECT_EQ(ChildIds(segment),
                  (std::vector<ChromeViewId>{ChromeViewId::kSpaceSwitcherEntryName}));
    }
}

TEST(BrowserChromeContractTest, GivenAnIconThenItReplacesTheArcColorMark) {
    const std::vector<SpaceSwitcherEntrySnapshot> spaces = {
        {.name = "Work", .icon_id = "briefcase", .active = true}};
    const ChromeViewTreeNode tree = BrowserChrome::CollectionCountContract({}, spaces);
    const ChromeViewTreeNode* switcher = FindChild(tree, ChromeViewId::kSpaceSwitcher);
    ASSERT_NE(switcher, nullptr);
    ASSERT_EQ(switcher->children.size(), 1U);
    EXPECT_EQ(ChildIds(switcher->children[0]),
              (std::vector<ChromeViewId>{ChromeViewId::kSpaceSwitcherEntryName}));
}

TEST(BrowserChromeNativeContractTest, GivenIconSegmentsThenTheyShowOnlyTheIcon) {
    for (const bool active : {false, true}) {
        const SpaceSwitcherEntrySnapshot icon = {
            .name = "Work", .icon_id = "briefcase", .active = active};
        EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(icon, 2, LookPreset::kNative), "");
        EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(icon, 5, LookPreset::kNative), "");
    }
    // Arc and Graphite: an icon never sits beside a lone initial. Its name shows when the chips
    // fit; otherwise the icon stands alone and the name stays in the tooltip.
    const SpaceSwitcherEntrySnapshot arc = {.name = "Work", .icon_id = "briefcase"};
    EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(arc, 5, LookPreset::kArc), "");
    EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(arc, 5, LookPreset::kArc, /*chip_names_fit=*/true),
              "Work");
}

TEST(BrowserChromeNativeContractTest, GivenArcAndGraphiteChipsThenNamesShowWhenTheyFit) {
    const SpaceSwitcherEntrySnapshot inactive = {.name = "Space 2", .active = false};
    for (const LookPreset look : {LookPreset::kArc, LookPreset::kGraphite}) {
        EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(inactive, 3, look, /*chip_names_fit=*/true),
                  "Space 2");
        EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(inactive, 3, look), "S");
    }
}

TEST(BrowserChromeNativeContractTest, GivenSegmentsWithoutIconsThenNameOrInitialNeverLoneEllipsis) {
    const SpaceSwitcherEntrySnapshot shorty = {.name = "Home", .active = false};
    const SpaceSwitcherEntrySnapshot longer = {.name = "Personal projects", .active = false};
    const SpaceSwitcherEntrySnapshot lower = {.name = "École supérieure", .active = false};
    EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(shorty, 1, LookPreset::kNative), "Home");
    EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(shorty, 5, LookPreset::kNative), "H");
    EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(longer, 2, LookPreset::kNative), "P");
    EXPECT_EQ(BrowserChrome::SpaceSegmentLabel(longer, 4, LookPreset::kNative), "P");
    for (std::size_t count = 1; count <= 8; ++count) {
        for (const SpaceSwitcherEntrySnapshot* entry : {&shorty, &longer, &lower}) {
            const std::string label =
                BrowserChrome::SpaceSegmentLabel(*entry, count, LookPreset::kNative);
            EXPECT_NE(label, "\xE2\x80\xA6");
            EXPECT_FALSE(label.empty());
        }
    }
}

TEST(BrowserChromeNativeContractTest, GivenNativeAgentEntryWhenPaintedThenOpenAndClosedDiffer) {
    const ChromeTokens light = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const ChromeTokens dark = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kDark);
    const auto open =
        BrowserChrome::NativeAgentEntryColors(light, /*open=*/true, /*hovered=*/false);
    EXPECT_EQ(open.fill, light.segment_selected);
    EXPECT_EQ(open.text, light.text);
    const auto closed =
        BrowserChrome::NativeAgentEntryColors(light, /*open=*/false, /*hovered=*/false);
    EXPECT_EQ(closed.fill, light.canvas);
    EXPECT_EQ(closed.text, light.text);
    EXPECT_EQ(closed.sparkle, light.accent);
    const auto hover =
        BrowserChrome::NativeAgentEntryColors(dark, /*open=*/false, /*hovered=*/true);
    EXPECT_EQ(hover.fill, dark.hover);
}

// Arc and Graphite (owner request, 0.8.0): the Agent plate is neutral in every state, so no
// accent fill or label is ever painted behind or on it.
TEST(BrowserChromeContractTest, GivenAgentNeedsYouBadgeWhenColoredThenItIsAmberNotAccent) {
    for (const ChromeTheme theme : {ChromeTheme::kLight, ChromeTheme::kDark}) {
        for (const LookPreset look :
             {LookPreset::kNative, LookPreset::kArc, LookPreset::kGraphite}) {
            const ChromeTokens tokens = ChromeTokens::ForLook(look, theme);
            EXPECT_EQ(BrowserChrome::AgentNeedsYouBadgeColor(tokens), tokens.warning_text);
            EXPECT_NE(BrowserChrome::AgentNeedsYouBadgeColor(tokens), tokens.accent);
        }
    }
}

TEST(BrowserChromeContractTest, GivenFooterAgentPlateWhenStatedThenItIsNeutralInEveryState) {
    const ArgbColor rail{.argb = 0xFF123456U};
    for (const ChromeTheme theme : {ChromeTheme::kLight, ChromeTheme::kDark}) {
        for (const LookPreset look : {LookPreset::kArc, LookPreset::kGraphite}) {
            const ChromeTokens tokens = ChromeTokens::ForLook(look, theme);
            EXPECT_EQ(BrowserChrome::FooterAgentPlate(tokens, false, false, rail), rail);
            EXPECT_EQ(BrowserChrome::FooterAgentPlate(tokens, false, true, rail), tokens.hover);
            EXPECT_EQ(BrowserChrome::FooterAgentPlate(tokens, true, false, rail),
                      tokens.segment_selected);
            EXPECT_EQ(BrowserChrome::FooterAgentPlate(tokens, true, true, rail),
                      tokens.segment_selected);
            EXPECT_NE(BrowserChrome::FooterAgentPlate(tokens, true, false, rail), tokens.accent);
        }
    }
}

TEST(BrowserChromeNativeContractTest, GivenNativeSwitcherWhenSizedThenSegmentsFitTheTrack) {
    const BrowserChrome::NativeSwitcherMetrics sizes = BrowserChrome::NativeSwitcherSizes();
    // Footer polish: same-height controls on an 8 DIP rhythm; segments inset in the track.
    EXPECT_EQ(sizes.row_dip, 28);
    EXPECT_EQ(sizes.button_dip, sizes.row_dip);
    EXPECT_EQ(sizes.agent_dip, sizes.row_dip);
    EXPECT_EQ(sizes.footer_gap_dip, 8);
    EXPECT_EQ(sizes.track_inset_dip, 2);
    EXPECT_EQ(sizes.segment_dip, 24);
    EXPECT_EQ(sizes.segment_dip + 2 * sizes.track_inset_dip, sizes.row_dip);
}

TEST(BrowserChromeNativeContractTest, GivenNativeSegmentsWhenPaintedThenSelectedIsNeutral) {
    const ChromeTokens light = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const auto active = BrowserChrome::NativeSegmentColors(light, /*active=*/true);
    EXPECT_EQ(active.fill.argb, 0xFFE3E3E8U);
    // Light gets the same 1 DIP hairline as dark so the raised plate reads on the track.
    EXPECT_EQ(active.outline, light.border_strong);
    EXPECT_EQ(active.title, light.text);
    const auto idle = BrowserChrome::NativeSegmentColors(light, /*active=*/false);
    EXPECT_EQ(idle.fill, light.fill);
    EXPECT_EQ(idle.title, light.text_secondary);
    EXPECT_EQ(idle.track, light.fill);

    const ChromeTokens dark = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kDark);
    const auto dark_active = BrowserChrome::NativeSegmentColors(dark, /*active=*/true);
    EXPECT_EQ(dark_active.fill.argb, 0xFF3A3A3DU);
    EXPECT_EQ(dark_active.outline, dark.border_strong);
    EXPECT_NE(dark_active.fill, dark.accent);
}

TEST(BrowserChromeNativeContractTest, GivenNativeKeycapsThenLightPlateIsStrongerThanTheFill) {
    const ChromeTokens light = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const auto light_keycap = BrowserChrome::NativeKeycapColors(light);
    EXPECT_EQ(light_keycap.fill, light.border_strong);
    EXPECT_NE(light_keycap.fill, light.fill);
    EXPECT_EQ(light_keycap.text, light.text);

    const ChromeTokens dark = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kDark);
    const auto dark_keycap = BrowserChrome::NativeKeycapColors(dark);
    EXPECT_EQ(dark_keycap.fill, dark.fill);
    EXPECT_EQ(dark_keycap.text, dark.text_secondary);
}

TEST(BrowserChromeNativeContractTest, GivenNavigationButtonsThenTheirRowSharesTheirSurface) {
    for (const ChromeTheme theme : {ChromeTheme::kLight, ChromeTheme::kDark}) {
        const ChromeTokens native = ChromeTokens::ForLook(LookPreset::kNative, theme);
        EXPECT_EQ(BrowserChrome::NavigationRowSurface(native), native.surface_secondary);

        const ChromeTokens arc = ChromeTokens::ForLook(LookPreset::kArc, theme);
        EXPECT_EQ(BrowserChrome::NavigationRowSurface(arc), arc.canvas);

        const ChromeTokens graphite = ChromeTokens::ForLook(LookPreset::kGraphite, theme);
        EXPECT_EQ(BrowserChrome::NavigationRowSurface(graphite), graphite.canvas);
    }
}

}  // namespace
TEST(BrowserChromeContractTest, GivenAFixedWidthColumnWhenSizedThenNeitherDimensionIsZero) {
    // CEF ignores a delegate size with a zero dimension, which let the agent panel's content
    // pick its own width and cover the page.
    const auto open = BrowserChrome::FixedWidthColumnFor(BrowserChrome::AgentPanelWidthDip());
    EXPECT_EQ(open.width, BrowserChrome::AgentPanelWidthDip());
    EXPECT_GT(open.min_height, 0);
    EXPECT_GT(open.max_height, open.min_height);

    EXPECT_EQ(BrowserChrome::FixedWidthColumnFor(0), BrowserChrome::FixedWidthColumn{});
}

}  // namespace island

namespace island {
namespace {

TEST(BrowserChromeNativeContractTest, GivenAgentStatusWhenLabeledThenQueueProgressReplacesTheName) {
    AgentEntryStatus status{.provider_name = "Claude Code"};
    EXPECT_EQ(BrowserChrome::AgentEntryMetaText(status), "Claude Code");
    status.activity = AgentActivity::kWorking;
    status.queue_done = 3;
    status.queue_total = 7;
    EXPECT_EQ(BrowserChrome::AgentEntryMetaText(status), "3/7");
    status.queue_done = 9;  // never "9/7"
    EXPECT_EQ(BrowserChrome::AgentEntryMetaText(status), "7/7");
    EXPECT_EQ(BrowserChrome::AgentEntryDescription(status), "Claude Code, working, task 7/7");
    status.queue_total = 0;
    status.queued_count = 2;
    EXPECT_EQ(BrowserChrome::AgentEntryMetaText(status), "2 queued");
    EXPECT_EQ(BrowserChrome::AgentEntryDescription(status), "Claude Code, working, 2 queued");
    const AgentEntryStatus longer{.provider_name = "A very long provider name"};
    // The full name; the view fits it to the measured room (see FitAgentEntryText).
    EXPECT_EQ(BrowserChrome::AgentEntryMetaText(longer), "A very long provider name");
    EXPECT_EQ(BrowserChrome::AgentEntryDescription({.activity = AgentActivity::kNeedsYou}),
              "Agent, needs you");
}

TEST(BrowserChromeNativeContractTest, GivenAgentActivityWhenColoredThenEachStateIsDistinct) {
    for (const ChromeTheme theme : {ChromeTheme::kLight, ChromeTheme::kDark}) {
        const ChromeTokens tokens = ChromeTokens::ForTheme(theme);
        const ArgbColor idle = BrowserChrome::AgentStatusDotColor(tokens, AgentActivity::kIdle);
        const ArgbColor working =
            BrowserChrome::AgentStatusDotColor(tokens, AgentActivity::kWorking);
        const ArgbColor needs =
            BrowserChrome::AgentStatusDotColor(tokens, AgentActivity::kNeedsYou);
        EXPECT_NE(idle.argb, working.argb);
        EXPECT_NE(working.argb, needs.argb);
        EXPECT_NE(idle.argb, needs.argb);
    }
}

}  // namespace
}  // namespace island

namespace island {
namespace {

// Fake measure: seven DIP per code point, so the expectations below count code points.
int CodePointWidth(std::string_view text) {
    int width = 0;
    for (const char byte : text) {
        if ((static_cast<unsigned char>(byte) & 0xC0U) != 0x80U) {
            width += 7;
        }
    }
    return width;
}

TEST(BrowserChromeNativeContractTest, GivenANameThatFitsWhenFittedThenItIsKept) {
    EXPECT_EQ(BrowserChrome::FitAgentEntryText("Claude Code", 77, CodePointWidth), "Claude Code");
}

TEST(BrowserChromeNativeContractTest, GivenANameThatDoesNotFitThenItEndsWithAnEllipsisInside) {
    // Nine code points plus the ellipsis is 70 DIP: "A very lo" and the ellipsis.
    EXPECT_EQ(BrowserChrome::FitAgentEntryText("A very long provider name", 70, CodePointWidth),
              "A very lo\xE2\x80\xA6");
    // A multi-byte character is never split.
    EXPECT_EQ(BrowserChrome::FitAgentEntryText("\xCE\xA9mega sphere", 49, CodePointWidth),
              "\xCE\xA9mega\xE2\x80\xA6");
}

TEST(BrowserChromeNativeContractTest, GivenNoRoomThenOnlyTheEllipsisRemains) {
    EXPECT_EQ(BrowserChrome::FitAgentEntryText("Claude Code", 0, CodePointWidth), "\xE2\x80\xA6");
}

// Bookmarks 0.9 sidebar collection (spec §3, §3.1, §6). The projections below go through the same
// decision functions the runtime builder calls (ComputeGlobalStripLayout, TabsHeaderBeforeFirstRow,
// the header titles), so an ordering rule changed in the builder changes these answers too.

std::vector<ChromeViewId> ChildIdsOf(const ChromeViewTreeNode& node) {
    std::vector<ChromeViewId> ids;
    for (const ChromeViewTreeNode& child : node.children) {
        ids.push_back(child.id);
    }
    return ids;
}

FavoriteEntrySnapshot GlobalFavorite(std::string title) {
    return {.scope = std::nullopt, .title = std::move(title)};
}

FavoriteEntrySnapshot SpaceFavorite(std::string title) {
    return {.scope = FavoriteScope{std::uint64_t{1}}, .title = std::move(title)};
}

// The ids of the rail nodes, in order (the names are checked by their own test).
std::vector<ChromeViewId> RailIds(const std::vector<ChromeViewTreeNode>& nodes) {
    std::vector<ChromeViewId> ids;
    for (const ChromeViewTreeNode& node : nodes) {
        ids.push_back(node.id);
    }
    return ids;
}

SidebarCollectionSnapshot Collection(std::size_t globals, std::size_t spaces, std::size_t tabs,
                                     bool pinned_tabs = false, bool add_visible = false) {
    SidebarCollectionSnapshot collection;
    for (std::size_t i = 0; i < globals; ++i) {
        collection.global_favorites.push_back(GlobalFavorite("G" + std::to_string(i)));
    }
    for (std::size_t i = 0; i < spaces; ++i) {
        collection.space_favorites.push_back(SpaceFavorite("S" + std::to_string(i)));
    }
    for (std::size_t i = 0; i < tabs; ++i) {
        collection.tabs.push_back({.title = "Tab " + std::to_string(i), .pinned = pinned_tabs});
    }
    collection.add_current_page_available = add_visible;
    return collection;
}

const std::vector<SpaceSwitcherEntrySnapshot> kWorkSpace = {{.name = "Work", .active = true}};

TEST(BrowserChromeFavoritesContractTest, GivenFavoritesWhenProjectedThenTheStripLeadsTheTabs) {
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(/*globals=*/8, /*spaces=*/2, /*tabs=*/3), kWorkSpace, LookPreset::kNative);

    // Section order: global strip, current space's favorites, tabs, then (outside this tree) the
    // footer. Every header sits before the rows it names.
    const std::vector<ChromeViewId> expected = {ChromeViewId::kGlobalFavoritesHeaderRow,
                                                ChromeViewId::kGlobalFavoritesStrip,
                                                ChromeViewId::kFavoritesSectionHeader,
                                                ChromeViewId::kSpaceFavoriteRow,
                                                ChromeViewId::kSpaceFavoriteRow,
                                                ChromeViewId::kTabsSectionHeader,

                                                ChromeViewId::kTabStripEntry,
                                                ChromeViewId::kTabStripEntry,
                                                ChromeViewId::kTabStripEntry,
                                                ChromeViewId::kTabsNewTabRow};
    EXPECT_EQ(ChildIdsOf(strip), expected);
}

TEST(BrowserChromeFavoritesContractTest, GivenEightGlobalFavoritesThenSixIconsAndPlusTwoShow) {
    const ChromeViewTreeNode strip =
        BrowserChrome::SidebarCollectionContract(Collection(8, 0, 0), kWorkSpace, LookPreset::kArc);
    const ChromeViewTreeNode* global_strip = FindChild(strip, ChromeViewId::kGlobalFavoritesStrip);
    ASSERT_NE(global_strip, nullptr);

    const std::vector<ChromeViewId> expected = {
        ChromeViewId::kGlobalFavoriteIcon, ChromeViewId::kGlobalFavoriteIcon,
        ChromeViewId::kGlobalFavoriteIcon, ChromeViewId::kGlobalFavoriteIcon,
        ChromeViewId::kGlobalFavoriteIcon, ChromeViewId::kGlobalFavoriteIcon,
        ChromeViewId::kGlobalFavoritesMore};
    EXPECT_EQ(ChildIdsOf(*global_strip), expected);
}

TEST(BrowserChromeFavoritesContractTest, GivenTheAddControlThenItTrailsTheGlobalHeaderNotTheStrip) {
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(8, 0, 0, /*pinned_tabs=*/false, /*add_visible=*/true), kWorkSpace,
        LookPreset::kNative);
    const ChromeViewTreeNode* header_row =
        FindChild(strip, ChromeViewId::kGlobalFavoritesHeaderRow);
    const ChromeViewTreeNode* global_strip = FindChild(strip, ChromeViewId::kGlobalFavoritesStrip);
    ASSERT_NE(header_row, nullptr);
    ASSERT_NE(global_strip, nullptr);

    // Ruling a: "+" is the trailing child of the global header row; the strip holds only icons
    // and "+N".
    EXPECT_EQ(ChildIdsOf(*header_row),
              (std::vector<ChromeViewId>{ChromeViewId::kGlobalFavoritesHeader,
                                         ChromeViewId::kGlobalFavoritesAdd}));
    EXPECT_EQ(FindChild(*global_strip, ChromeViewId::kGlobalFavoritesAdd), nullptr);
}

TEST(BrowserChromeFavoritesContractTest, GivenFavoritesWhenProjectedThenEachButtonIsNamed) {
    // The names are the ones the runtime buttons carry (AddFavoriteSections,
    // AddCollapsedFavorites).
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(8, 1, 1, /*pinned_tabs=*/false, /*add_visible=*/true), kWorkSpace,
        LookPreset::kArc);
    const ChromeViewTreeNode* header_row =
        FindChild(strip, ChromeViewId::kGlobalFavoritesHeaderRow);
    const ChromeViewTreeNode* global_strip = FindChild(strip, ChromeViewId::kGlobalFavoritesStrip);
    const ChromeViewTreeNode* space_row = FindChild(strip, ChromeViewId::kSpaceFavoriteRow);
    ASSERT_NE(header_row, nullptr);
    ASSERT_NE(global_strip, nullptr);
    ASSERT_NE(space_row, nullptr);

    // Arc holds six icons, then "+N" for the other two.
    ASSERT_EQ(global_strip->children.size(), 7U);
    EXPECT_EQ(global_strip->children.front().name, "Global favorite: G0 (1 of 8)");
    EXPECT_EQ(FindChild(*header_row, ChromeViewId::kGlobalFavoritesAdd)->name,
              "Add current page as a global favorite");
    EXPECT_EQ(space_row->name, "Favorite: S0");
}

TEST(BrowserChromeFavoritesContractTest, GivenMoreThanTheStripHoldsThenMoreNamesCountHidden) {
    const ChromeViewTreeNode strip =
        BrowserChrome::SidebarCollectionContract(Collection(8, 0, 0), kWorkSpace, LookPreset::kArc);
    const ChromeViewTreeNode* global_strip = FindChild(strip, ChromeViewId::kGlobalFavoritesStrip);
    ASSERT_NE(global_strip, nullptr);
    EXPECT_EQ(global_strip->children.back().id, ChromeViewId::kGlobalFavoritesMore);
    EXPECT_EQ(global_strip->children.back().name, "Show 2 more global favorites");
}

TEST(BrowserChromeFavoritesContractTest, GivenTheCollapsedRailThenEachFavoriteCarriesItsScope) {
    const std::vector<ChromeViewTreeNode> rail =
        BrowserChrome::CollapsedRailOrder(Collection(1, 1, 0));
    // Global, the hairline, the space favorite, then the rail's "+" New tab icon (no tabs here).
    ASSERT_EQ(rail.size(), 4U);
    EXPECT_EQ(rail[0].name, "Global favorite: G0 (1 of 1)");
    EXPECT_EQ(rail[1].id, ChromeViewId::kCollapsedRailSeparator);
    EXPECT_EQ(rail[2].name, "Favorite: S0");
    EXPECT_EQ(rail[3].id, ChromeViewId::kCollapsedRailNewTab);
}

TEST(BrowserChromeFavoritesContractTest, GivenNoAcceptablePageThenNoAddControlShows) {
    const ChromeViewTreeNode strip =
        BrowserChrome::SidebarCollectionContract(Collection(2, 0, 0), kWorkSpace, LookPreset::kArc);

    EXPECT_EQ(FindChild(strip, ChromeViewId::kGlobalFavoritesAdd), nullptr);
    EXPECT_NE(FindChild(strip, ChromeViewId::kGlobalFavoritesStrip), nullptr);
}

TEST(BrowserChromeFavoritesContractTest, GivenOnlyTheAddControlThenTheHeaderRowHasLabelAndAddOnly) {
    // No favorite yet: the row keeps its label and "+" so the person can add the page; no strip.
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(0, 0, 0, /*pinned_tabs=*/false, /*add_visible=*/true), kWorkSpace,
        LookPreset::kArc);

    EXPECT_EQ(ChildIdsOf(strip), (std::vector<ChromeViewId>{ChromeViewId::kGlobalFavoritesHeaderRow,
                                                            ChromeViewId::kTabsNewTabRow}));
    EXPECT_NE(FindChild(strip, ChromeViewId::kGlobalFavoritesAdd), nullptr);
    EXPECT_EQ(FindChild(strip, ChromeViewId::kGlobalFavoritesStrip), nullptr);
}

TEST(BrowserChromeFavoritesContractTest, GivenOnlyTheAddControlThenArcShowsNoTabsLabel) {
    // Ruling c counts favorites, not the add control: the header row alone is not a scope.
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(0, 0, 2, /*pinned_tabs=*/false, /*add_visible=*/true), kWorkSpace,
        LookPreset::kArc);

    EXPECT_EQ(FindChild(strip, ChromeViewId::kTabsSectionHeader), nullptr);
}

TEST(BrowserChromeFavoritesContractTest, GivenNativePinnedTabsThenTheTabsHeaderPrecedesThem) {
    // Spec §6: a pinned ordinary tab never sits under the space-favorites header.
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(0, 1, 2, /*pinned_tabs=*/true), kWorkSpace, LookPreset::kNative);

    const std::vector<ChromeViewId> expected = {
        ChromeViewId::kFavoritesSectionHeader, ChromeViewId::kSpaceFavoriteRow,
        ChromeViewId::kTabsSectionHeader,      ChromeViewId::kTabStripEntry,
        ChromeViewId::kTabStripEntry,          ChromeViewId::kTabsNewTabRow};
    EXPECT_EQ(ChildIdsOf(strip), expected);
}

TEST(BrowserChromeFavoritesContractTest, GivenAllTabsPinnedInNativeThenNoHeaderTrailsTheRows) {
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(0, 0, 2, /*pinned_tabs=*/true), kWorkSpace, LookPreset::kNative);

    const std::vector<ChromeViewId> children = ChildIdsOf(strip);
    ASSERT_FALSE(children.empty());
    EXPECT_EQ(children.front(), ChromeViewId::kTabsSectionHeader);
    EXPECT_EQ(children.back(), ChromeViewId::kTabsNewTabRow);
}

TEST(BrowserChromeFavoritesContractTest, GivenNoTabsThenNoTabsHeaderIsProjected) {
    for (const LookPreset look : {LookPreset::kNative, LookPreset::kArc, LookPreset::kGraphite}) {
        const ChromeViewTreeNode strip =
            BrowserChrome::SidebarCollectionContract(Collection(0, 0, 0), kWorkSpace, look);
        EXPECT_EQ(FindChild(strip, ChromeViewId::kTabsSectionHeader), nullptr);
    }
}

TEST(BrowserChromeFavoritesContractTest, GivenArcWithoutFavoritesThenNoTabsLabelShows) {
    // Ruling c: the "Tabs" label appears in Arc and Graphite only when favorites precede the tabs.
    const ChromeViewTreeNode plain =
        BrowserChrome::SidebarCollectionContract(Collection(0, 0, 2), kWorkSpace, LookPreset::kArc);
    EXPECT_EQ(FindChild(plain, ChromeViewId::kTabsSectionHeader), nullptr);

    const ChromeViewTreeNode with_space =
        BrowserChrome::SidebarCollectionContract(Collection(0, 1, 2), kWorkSpace, LookPreset::kArc);
    const std::vector<ChromeViewId> expected = {
        ChromeViewId::kFavoritesSectionHeader, ChromeViewId::kSpaceFavoriteRow,
        ChromeViewId::kTabsSectionHeader,      ChromeViewId::kTabStripEntry,
        ChromeViewId::kTabStripEntry,          ChromeViewId::kTabsNewTabRow};
    EXPECT_EQ(ChildIdsOf(with_space), expected);
}

TEST(BrowserChromeFavoritesContractTest, GivenNoFavoritesThenTheCollectionIsTheNewTabRowAlone) {
    // No favorites and no tabs: no header, just the New tab row (the one way to open a tab here).
    const ChromeViewTreeNode strip =
        BrowserChrome::SidebarCollectionContract(Collection(0, 0, 0), kWorkSpace, LookPreset::kArc);
    EXPECT_EQ(ChildIdsOf(strip), (std::vector<ChromeViewId>{ChromeViewId::kTabsNewTabRow}));
}

TEST(BrowserChromeFavoritesContractTest, GivenTheFavoriteIdsWhenComparedThenTheyAppendAfter1080) {
    EXPECT_EQ(static_cast<int>(ChromeViewId::kGlobalFavoritesHeader), 1081);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kGlobalFavoritesStrip), 1082);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kGlobalFavoriteIcon), 1083);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kGlobalFavoritesMore), 1084);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kGlobalFavoritesAdd), 1085);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kSpaceFavoriteRow), 1086);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kBookmarkStatusRow), 1087);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kBookmarkStatusText), 1088);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kBookmarkStatusRetry), 1089);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kBookmarkStatusDismiss), 1090);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kCollapsedRailGlobalFavorite), 1091);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kCollapsedRailSpaceFavorite), 1092);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kGlobalFavoritesHeaderRow), 1093);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kTabsNewTabRow), 1094);
    EXPECT_EQ(static_cast<int>(ChromeViewId::kCollapsedRailNewTab), 1095);
    // 1052 stays reserved for the retired collapsed New Tab control; no view carries it.
    EXPECT_EQ(static_cast<int>(ChromeViewId::kCollapsedRailNewTabRetired), 1052);
}

TEST(BrowserChromeFavoritesContractTest, GivenFavoritesWhenProjectedThenOneNewTabControlPerLook) {
    // The expanded row follows all tabs; the collapsed "+" closes the rail's list. The
    // retired 1052 id never reappears.
    const ChromeViewTreeNode strip = BrowserChrome::SidebarCollectionContract(
        Collection(8, 2, 3), kWorkSpace, LookPreset::kNative);
    const std::vector<ChromeViewId> collapsed =
        RailIds(BrowserChrome::CollapsedRailOrder(Collection(8, 2, 3)));

    ASSERT_FALSE(collapsed.empty());
    EXPECT_EQ(collapsed.back(), ChromeViewId::kCollapsedRailNewTab);
    EXPECT_EQ(std::count(collapsed.begin(), collapsed.end(), ChromeViewId::kCollapsedRailNewTab),
              1);
    EXPECT_EQ(
        std::count(collapsed.begin(), collapsed.end(), ChromeViewId::kCollapsedRailNewTabRetired),
        0);
    EXPECT_EQ(std::count_if(strip.children.begin(), strip.children.end(),
                            [](const ChromeViewTreeNode& child) {
                                return child.id == ChromeViewId::kTabsNewTabRow;
                            }),
              1);
}

TEST(BrowserChromeFavoritesContractTest, GivenTheCollapsedRailThenGlobalsSeparateFromSpaces) {
    const std::vector<ChromeViewId> order =
        RailIds(BrowserChrome::CollapsedRailOrder(Collection(2, 2, 2)));

    // Same logical order as the expanded sidebar: global icons, a hairline, space favorites,
    // then the tab icons, and the "+" New tab icon last.
    const std::vector<ChromeViewId> expected = {ChromeViewId::kCollapsedRailGlobalFavorite,
                                                ChromeViewId::kCollapsedRailGlobalFavorite,
                                                ChromeViewId::kCollapsedRailSeparator,
                                                ChromeViewId::kCollapsedRailSpaceFavorite,
                                                ChromeViewId::kCollapsedRailSpaceFavorite,
                                                ChromeViewId::kCollapsedRailTab,
                                                ChromeViewId::kCollapsedRailTab,
                                                ChromeViewId::kCollapsedRailNewTab};
    EXPECT_EQ(order, expected);
}

TEST(BrowserChromeFavoritesContractTest, GivenNoStatusThenTheFailureRowIsAbsent) {
    EXPECT_TRUE(BrowserChrome::BookmarkStatusContract(std::nullopt).empty());
}

TEST(BrowserChromeFavoritesContractTest, GivenAFailedWriteThenTheStatusRowShowsRetryAndDismiss) {
    const BookmarkStatusSnapshot retryable{.text = "Could not save.", .retryable = true};
    EXPECT_EQ(BrowserChrome::BookmarkStatusContract(retryable),
              (std::vector<ChromeViewId>{
                  ChromeViewId::kBookmarkStatusRow, ChromeViewId::kBookmarkStatusText,
                  ChromeViewId::kBookmarkStatusRetry, ChromeViewId::kBookmarkStatusDismiss}));
}

TEST(BrowserChromeFavoritesContractTest, GivenAnInvalidInputStatusThenNoRetryIsOffered) {
    const BookmarkStatusSnapshot final_status{.text = "bookmarks.json could not be read.",
                                              .retryable = false};
    const std::vector<ChromeViewId> row = BrowserChrome::BookmarkStatusContract(final_status);
    EXPECT_EQ(std::count(row.begin(), row.end(), ChromeViewId::kBookmarkStatusRetry), 0);
    EXPECT_EQ(row.back(), ChromeViewId::kBookmarkStatusDismiss);
}

TEST(BrowserChromeFavoritesContractTest, GivenStripHeadersThenEachLookNamesItsScope) {
    const ChromeViewTreeNode native = BrowserChrome::SidebarCollectionContract(
        Collection(0, 1, 0), kWorkSpace, LookPreset::kNative);
    const ChromeViewTreeNode graphite = BrowserChrome::SidebarCollectionContract(
        Collection(0, 1, 0), kWorkSpace, LookPreset::kGraphite);
    EXPECT_EQ(ChildIdsOf(native).front(), ChromeViewId::kFavoritesSectionHeader);
    EXPECT_EQ(ChildIdsOf(graphite).front(), ChromeViewId::kFavoritesSectionHeader);
    EXPECT_EQ(SpaceFavoritesHeaderTitle(LookPreset::kGraphite, "Work"), "Favorites");
}

TEST(BrowserChromeContractTest, GivenASpaceSegmentWhenClickedThenOnlyTheActiveSpaceOpensItsMenu) {
    // The active segment opens the space menu; any other segment selects its space.
    EXPECT_EQ(BrowserChrome::SpaceSegmentClickFor(/*is_active_space=*/true),
              BrowserChrome::SpaceSegmentClick::kOpenMenu);
    EXPECT_EQ(BrowserChrome::SpaceSegmentClickFor(/*is_active_space=*/false),
              BrowserChrome::SpaceSegmentClick::kSelectSpace);
}

TEST(BrowserChromeContractTest, GivenAHoveredNewTabRowThenItsCornersAndFillMatchTheTabRows) {
    // Regression (OF-C): the "+ New tab" row hovered as a square plate beside rounded tab rows.
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const DipRect bounds{.x = 12, .y = 40, .width = 200, .height = 30};

    const std::optional<CornerPatch> patch =
        BrowserChrome::NewTabCornerPatch(bounds, /*hovered=*/true);
    ASSERT_TRUE(patch.has_value());
    // 8 DIP: the tab rows' fill radius (kRowFillRadiusDip in browser_chrome.cc).
    EXPECT_EQ(patch->radius, 8);
    EXPECT_EQ(patch->x, bounds.x);
    EXPECT_EQ(patch->y, bounds.y);
    EXPECT_EQ(patch->width, bounds.width);
    EXPECT_EQ(patch->height, bounds.height);

    // Idle, the row is the canvas the rows sit on: no patch, and the fill is the idle tab fill.
    EXPECT_FALSE(BrowserChrome::NewTabCornerPatch(bounds, /*hovered=*/false).has_value());
    EXPECT_EQ(BrowserChrome::NewTabRowFill(tokens, /*hovered=*/true),
              TabRowFill(tokens, /*active=*/false, /*pinned=*/false, /*hovered=*/true,
                         /*behind_favorite=*/false)
                  .value_or(tokens.canvas));
    EXPECT_EQ(BrowserChrome::NewTabRowFill(tokens, /*hovered=*/false),
              TabRowFill(tokens, false, false, false, false).value_or(tokens.canvas));
}

}  // namespace

}  // namespace island
