// The CEF view types must be complete before browser_window.h: its delegate
// base classes define inline methods taking CefRefPtr<CefWindow> by value, and
// the window itself holds CefRefPtr<CefPanel>/CefRefPtr<CefOverlayController>
// members whose scoped_refptr operations need the full definitions.
#include "address_list.h"
#include "browser_window.h"
#include "window_agent_host.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bookmark_store.h"
#include "browser_chrome.h"
#include "browser_command.h"
#include "design_tokens.h"
#include "favorite_tabs.h"
#include "include/cef_image.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_window.h"
#include "json_util.h"
#include "navigation_state.h"
#include "rare_space_icons.h"
#include "row_raster.h"
#include "runtime_style.h"
#include "space.h"
#include "support/scoped_data_home.h"
#include "tab.h"
#include "tab_id.h"
#include "web_data.h"
#include "window_agent_host.h"
#include "zoom_policy.h"

// Headless BrowserWindow coverage for the Phase 3 window logic that needs no
// live CefBrowser: tab/space command dispatch, the direct-index and space
// bookkeeping methods, and the model state that UpdateChromeCollections
// projects into the tab strip and space switcher. The headless seam has no
// chrome and no window, so every path here must be exactly the code a real
// window runs before it reaches CEF views or browsers.

namespace island {
namespace {

constexpr std::string_view kDefaultSpaceName = "Default";
constexpr SpaceColor kDefaultSpaceColor{0xFF0090FF};
// browser_window.cc's kSpaceColorPalette entries 2 and 3: the second and third
// space created through New Space take these marks.
constexpr SpaceColor kSecondPaletteColor{0xFF30A46C};
constexpr SpaceColor kThirdPaletteColor{0xFFFFB224};

CefRefPtr<BrowserWindow> MakeWindow() {
    return BrowserWindow::CreateHeadlessForTest("data:text/html,Island");
}

void AppendTabs(BrowserWindow& window, std::size_t count) {
    for (std::size_t appended = 0; appended < count; ++appended) {
        window.ExecuteCommand(BrowserCommand::kNewTab);
    }
}

std::vector<TabId> ActiveSpaceTabIds(const BrowserWindow& window) {
    const Space* space = window.FindSpace(window.active_space_id());
    if (space == nullptr) {
        return {};
    }
    std::vector<TabId> ids;
    for (const Tab& tab : space->tabs()) {
        ids.push_back(tab.id());
    }
    return ids;
}

// The window keeps spaces_ private; the public FindSpace seam observes the
// active space's model state (split pairing included) in the tests below.
const Space& ActiveSpace(const BrowserWindow& window) {
    const Space* space = window.FindSpace(window.active_space_id());
    assert(space != nullptr);
    return *space;
}

const ChromeViewTreeNode* FindChromeView(const ChromeViewTreeNode& node, ChromeViewId id) {
    if (node.id == id) {
        return &node;
    }
    for (const ChromeViewTreeNode& child : node.children) {
        if (const ChromeViewTreeNode* found = FindChromeView(child, id); found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

// The model keeps spaces_ private, so order is probed through the selection:
// switch to |index|, read which space became active, restore. The detach /
// attach cycle this triggers is the same one a real switch runs.
SpaceId SpaceIdAtIndex(BrowserWindow& window, std::size_t index) {
    const std::size_t previous = window.active_space_index();
    if (!window.SelectSpaceIndex(index)) {
        return SpaceId{};
    }
    const SpaceId id = window.active_space_id();
    EXPECT_TRUE(window.SelectSpaceIndex(previous));
    return id;
}

class RecordingNavigationObserver final : public NavigationObserver {
  public:
    void OnNavigationChanged(const NavigationSnapshot& snapshot) override {
        snapshots_.push_back(snapshot);
    }

    [[nodiscard]] const std::vector<NavigationSnapshot>& snapshots() const noexcept {
        return snapshots_;
    }

  private:
    std::vector<NavigationSnapshot> snapshots_;
};

TEST(BrowserWindowTest, GivenNativeTokensWhenTabRowsResolveThenSelectionUsesNeutralFill) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);

    const RowColors selected =
        ResolveRowColors(tokens, /*selected=*/true, /*hovered=*/false, /*slept=*/false);
    const RowColors unselected =
        ResolveRowColors(tokens, /*selected=*/false, /*hovered=*/false, /*slept=*/false);

    EXPECT_EQ(selected.fill, MixColor(tokens.canvas, tokens.text, 0.10));
    EXPECT_EQ(selected.title, tokens.text);
    EXPECT_EQ(unselected.title, tokens.text);
}

TEST(BrowserWindowTest, GivenNativeRowStatesWhenResolvedThenHoverAndSleepUseTheirSlots) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kDark);

    const RowColors hovered =
        ResolveRowColors(tokens, /*selected=*/false, /*hovered=*/true, /*slept=*/false);
    const RowColors slept =
        ResolveRowColors(tokens, /*selected=*/false, /*hovered=*/false, /*slept=*/true);

    EXPECT_EQ(tokens.look, LookPreset::kNative);
    EXPECT_EQ(hovered.fill, tokens.hover);
    EXPECT_EQ(hovered.title, tokens.text);
    EXPECT_EQ(slept.title, tokens.text_tertiary);
}

TEST(BrowserWindowTest, GivenAGroupedTabThenItsSidebarMetricsMatchThePlanSpec) {
    EXPECT_EQ(BrowserChrome::GroupedTabIndentDip(Density::kComfortable), 16);
    EXPECT_EQ(BrowserChrome::GroupedTabIndentDip(Density::kCompact), 12);
    EXPECT_EQ(BrowserChrome::GroupedTabKickerFontPx(), 10);
}

TEST(BrowserWindowTest, GivenATabInANamedGroupThenItIsIndentedUnderTheGroupHeader) {
    const TabStripEntrySnapshot loose{.title = "Loose"};
    const TabStripEntrySnapshot grouped{.title = "Fixture", .collection = "Design"};
    const TabStripEntrySnapshot branch{.title = "A1", .group_parent = TabId{1}};
    const TabStripEntrySnapshot nested{
        .title = "A1", .group_parent = TabId{1}, .collection = "Design"};
    for (const Density density : {Density::kComfortable, Density::kCompact}) {
        const int step = BrowserChrome::GroupedTabIndentDip(density);
        EXPECT_EQ(BrowserChrome::TabRowIndentDip(loose, density), 0);
        EXPECT_EQ(BrowserChrome::TabRowIndentDip(grouped, density), step);
        EXPECT_EQ(BrowserChrome::TabRowIndentDip(branch, density), step);
        // A research branch inside a named group keeps both levels apart.
        EXPECT_EQ(BrowserChrome::TabRowIndentDip(nested, density), 2 * step);
    }
}

TEST(BrowserWindowTest, GivenARightChevronWhenRotatedClockwiseThenItPointsDown) {
    // 3 x 3 px, one byte value per pixel: the tip of ">" is the middle of the right column.
    const auto image = [](const std::vector<int>& cells) {
        std::vector<std::uint8_t> bgra;
        for (const int cell : cells) {
            bgra.insert(bgra.end(), 4, static_cast<std::uint8_t>(cell));
        }
        return bgra;
    };
    EXPECT_EQ(RotateClockwise(image({1, 0, 0,  //
                                     0, 2, 3,  //
                                     4, 0, 0}),
                              3, 3),
              image({4, 0, 1,  //
                     0, 2, 0,  //
                     0, 3, 0}));
    EXPECT_EQ(RotateClockwise(image({1, 2, 3, 4, 5, 6}), 3, 2), image({4, 1, 5, 2, 6, 3}));
}

TEST(BrowserWindowTest, GivenNativeAppearanceWhenLaidOutThenItHasTheSourceListAndToolbarMetrics) {
    const ChromeTokens tokens =
        ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight)
            .Customized(kDefaultSpaceColor, ChromeTheme::kLight, AppearanceSettings{});
    const ChromeGeometrySnapshot geometry =
        BrowserChrome::LayoutForBounds({.x = 0, .y = 0, .width = 1440, .height = 900}, tokens);

    EXPECT_EQ(tokens.rail_width_dip, 248);
    EXPECT_EQ(tokens.control_height_dip, 36);
    EXPECT_EQ(BrowserChrome::NativeToolbarHeightDip(), 52);
    EXPECT_EQ(BrowserChrome::NativeToolbarButtonDip(), 28);
    EXPECT_EQ(BrowserChrome::NativeAddressHeightDip(), 30);
    EXPECT_EQ(geometry.rail_bounds, (DipRect{.x = 0, .y = 0, .width = 248, .height = 900}));
    EXPECT_EQ(geometry.toolbar_bounds, (DipRect{.x = 248, .y = 0, .width = 1192, .height = 52}));
    EXPECT_EQ(geometry.toolbar_leading_inset_dip, tokens.spacing_3_dip);
    EXPECT_EQ(geometry.browser_content_bounds,
              (DipRect{.x = 248, .y = 52, .width = 1192, .height = 848}));
    EXPECT_EQ(geometry.browser_view_bounds, geometry.browser_content_bounds);
}

TEST(BrowserWindowTest, GivenNativeAddressWhenStyledThenItIsARoundedFillPlateWithATwoDipRingInset) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);

    const AddressPlateStyle style = BrowserChrome::AddressPlateStyleFor(tokens);

    EXPECT_EQ(style.fill, tokens.fill);
    EXPECT_EQ(style.outside, tokens.surface_secondary);
    EXPECT_EQ(style.outline_dip, 2);
    EXPECT_EQ(style.radius_dip, 8);
}

TEST(BrowserWindowTest,
     GivenNativeAddressWhenPatchedThenItIsRoundedOnTheToolbarInEverySidebarState) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const DipRect address = {.x = 320, .y = 11, .width = 600, .height = 30};

    for (const bool expanded : {true, false}) {
        const std::optional<CornerPatch> patch =
            BrowserChrome::AddressCornerPatch(tokens, address, expanded);
        ASSERT_TRUE(patch.has_value());
        EXPECT_EQ(*patch, (CornerPatch{.x = 320,
                                       .y = 11,
                                       .width = 600,
                                       .height = 30,
                                       .radius = 8,
                                       .outside = tokens.surface_secondary}));
    }
}

TEST(BrowserWindowTest, GivenArcAddressWhenPatchedThenItKeepsTheRailPillOnlyWhileExpanded) {
    const ChromeTokens tokens = ChromeTokens::ForTheme(ChromeTheme::kLight);
    const DipRect address = {.x = 12, .y = 40, .width = 260, .height = 32};

    const std::optional<CornerPatch> expanded =
        BrowserChrome::AddressCornerPatch(tokens, address, /*sidebar_expanded=*/true);
    ASSERT_TRUE(expanded.has_value());
    EXPECT_EQ(expanded->radius, BrowserChrome::AddressPlateStyleFor(tokens).radius_dip);
    EXPECT_EQ(expanded->outside, ArgbColor{});
    EXPECT_FALSE(
        BrowserChrome::AddressCornerPatch(tokens, address, /*sidebar_expanded=*/false).has_value());
}

TEST(BrowserWindowTest, GivenAnyLookWhenTheRingIsPatchedThenItsInnerEdgeFollowsTheOuterRadius) {
    for (const LookPreset look : {LookPreset::kNative, LookPreset::kArc, LookPreset::kGraphite}) {
        const ChromeTokens tokens = ChromeTokens::ForLook(look, ChromeTheme::kLight);
        const AddressPlateStyle style = BrowserChrome::AddressPlateStyleFor(tokens);
        const std::optional<CornerPatch> patch = BrowserChrome::AddressRingCornerPatch(
            tokens, {.x = 14, .y = 42, .width = 256, .height = 28}, /*focused=*/true);
        ASSERT_TRUE(patch.has_value());
        EXPECT_EQ(patch->radius, style.radius_dip - style.outline_dip);
        EXPECT_EQ(patch->outside, tokens.accent);
    }
}

TEST(BrowserWindowTest, GivenNativeAddressWhenFocusedThenATwoDipAccentRingIsPainted) {
    const ChromeTokens native = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kDark);
    const ChromeTokens arc = ChromeTokens::ForTheme(ChromeTheme::kDark);

    EXPECT_EQ(BrowserChrome::AddressOutlineColor(native, /*focused=*/false), native.fill);
    EXPECT_EQ(BrowserChrome::AddressOutlineColor(native, /*focused=*/true), native.accent);
    EXPECT_EQ(BrowserChrome::AddressOutlineColor(arc, /*focused=*/false), arc.border);
    EXPECT_EQ(BrowserChrome::AddressOutlineColor(arc, /*focused=*/true), arc.accent);
}

TEST(BrowserWindowTest, GivenAddressFocusWhenTextfieldRingResolvedThenItIsThePlateFillInEveryLook) {
    const ChromeTokens dark = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kDark);
    const ChromeTokens light = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const ChromeTokens arc = ChromeTokens::ForTheme(ChromeTheme::kDark);

    EXPECT_EQ(BrowserChrome::TextfieldFocusRingColor(dark, /*address_focused=*/true), dark.fill);
    EXPECT_EQ(BrowserChrome::TextfieldFocusRingColor(light, /*address_focused=*/true), light.fill);
    EXPECT_EQ(BrowserChrome::TextfieldFocusRingBackdrop(dark, /*address_focused=*/true),
              (ArgbColor{.argb = 0xFFFFFFFFU}));
    EXPECT_EQ(BrowserChrome::TextfieldFocusRingBackdrop(light, /*address_focused=*/true),
              (ArgbColor{.argb = 0xFF000000U}));
    EXPECT_EQ(BrowserChrome::TextfieldFocusRingBackdrop(dark, /*address_focused=*/false),
              dark.canvas);
    // Non-address focus rings (sidebar controls) are neutral, never the accent.
    EXPECT_EQ(BrowserChrome::TextfieldFocusRingColor(dark, /*address_focused=*/false),
              dark.text_secondary);
    // Arc and Graphite: the inner textfield ring is the well it sits on (one ring, the outer
    // pill's accent), and the outer ring stays the accent.
    EXPECT_EQ(BrowserChrome::TextfieldFocusRingColor(arc, /*address_focused=*/true), arc.well);
    EXPECT_EQ(BrowserChrome::TextfieldOutlineColor(arc, /*address_focused=*/true), arc.well);
    EXPECT_EQ(BrowserChrome::TextfieldOutlineColor(dark, /*address_focused=*/true), dark.fill);
    EXPECT_EQ(BrowserChrome::TextfieldOutlineColor(dark, /*address_focused=*/false), dark.border);
    EXPECT_EQ(BrowserChrome::TextfieldOutlineColor(arc, /*address_focused=*/false), arc.border);
    EXPECT_EQ(BrowserChrome::AddressOutlineColor(arc, /*focused=*/true), arc.accent);
    EXPECT_EQ(BrowserChrome::AddressOutlineColor(dark, /*focused=*/true), dark.accent);
}

TEST(BrowserWindowTest, CornerPatchPollKeepsASlowTickAfterTheQuietBurst) {
    // Inside the burst the poll ticks quickly; after it, scrolling (which CEF does not report) is
    // still followed by one slow tick, so the poll is never left without a next tick.
    const int quick =
        BrowserChrome::CornerPatchPollDelayMs({.unchanged_ticks = 0, .continue_polling = true});
    const int slow = BrowserChrome::CornerPatchPollDelayMs(
        {.unchanged_ticks = BrowserChrome::CornerPatchPollUnchangedLimit(),
         .continue_polling = false});
    EXPECT_GT(quick, 0);
    EXPECT_GT(slow, quick);
    EXPECT_LE(slow, 1000);
}

TEST(BrowserWindowTest, CornerPatchPollingStopsAfterAQuietStreakAndResetsOnChange) {
    BrowserChrome::CornerPatchPollState state;
    for (std::size_t tick = 0; tick < BrowserChrome::CornerPatchPollUnchangedLimit(); ++tick) {
        state = BrowserChrome::AdvanceCornerPatchPoll(state.unchanged_ticks,
                                                      /*patches_changed=*/false);
        EXPECT_EQ(state.continue_polling,
                  tick + 1 < BrowserChrome::CornerPatchPollUnchangedLimit());
    }

    EXPECT_EQ(
        BrowserChrome::AdvanceCornerPatchPoll(state.unchanged_ticks,
                                              /*patches_changed=*/true),
        (BrowserChrome::CornerPatchPollState{.unchanged_ticks = 0, .continue_polling = true}));
}

TEST(BrowserWindowTest, GivenNativeTreeWhenInspectedThenToolbarAndAddressIdsMatchRuntime) {
    const ChromeViewTreeNode tree = BrowserChrome::ViewTreeContract(LookPreset::kNative);
    const ChromeViewTreeNode* rail = FindChromeView(tree, ChromeViewId::kRail);
    const ChromeViewTreeNode* toolbar = FindChromeView(tree, ChromeViewId::kToolbar);
    const ChromeViewTreeNode* address = FindChromeView(tree, ChromeViewId::kAddressRow);

    ASSERT_NE(rail, nullptr);
    EXPECT_EQ(FindChromeView(*rail, ChromeViewId::kNavigationRow), nullptr);
    EXPECT_EQ(FindChromeView(*rail, ChromeViewId::kAddressRow), nullptr);
    ASSERT_NE(toolbar, nullptr);
    // Native's toolbar holds navigation, the address field and Share; the Agent entry lives at
    // the sidebar bottom (2026-10-16), so the toolbar has no Agent button.
    ASSERT_EQ(toolbar->children.size(), 3U);
    EXPECT_EQ(toolbar->children[0].id, ChromeViewId::kNavigationRow);
    EXPECT_EQ(toolbar->children[1].id, ChromeViewId::kAddressRow);
    EXPECT_EQ(toolbar->children[2].id, ChromeViewId::kToolbarShare);
    EXPECT_EQ(FindChromeView(tree, ChromeViewId::kToolbarAgent), nullptr);
    ASSERT_NE(address, nullptr);
    ASSERT_EQ(address->children.size(), 5U);
    EXPECT_EQ(address->children[1].id, ChromeViewId::kAddress);
    EXPECT_EQ(address->children[2].id, ChromeViewId::kAddressIdleLabel);
    EXPECT_NE(static_cast<int>(ChromeViewId::kAddress),
              static_cast<int>(ChromeViewId::kAddressIdleLabel));
}

TEST(BrowserWindowTest, GivenNativeLiveTreeWithASplitWhenProjectedThenThePaneJoinsBrowserContent) {
    const ChromeViewTreeNode tree =
        BrowserChrome::LiveViewTree({}, {}, LookPreset::kNative, /*split_active=*/true);
    const ChromeViewTreeNode* toolbar = FindChromeView(tree, ChromeViewId::kToolbar);
    const ChromeViewTreeNode* content = FindChromeView(tree, ChromeViewId::kBrowserContent);

    ASSERT_NE(toolbar, nullptr);
    EXPECT_EQ(FindChromeView(*toolbar, ChromeViewId::kSplitDivider), nullptr);
    ASSERT_NE(content, nullptr);
    ASSERT_EQ(content->children.size(), 3U);
    EXPECT_EQ(content->children[1].id, ChromeViewId::kSplitDivider);
    EXPECT_EQ(content->children[2].id, ChromeViewId::kBrowserView);
}

TEST(BrowserWindowTest, GivenEachLookWhenTheContractIsWalkedThenNoViewIdRepeats) {
    for (const LookPreset look : {LookPreset::kArc, LookPreset::kGraphite, LookPreset::kNative}) {
        std::vector<int> ids;
        const std::function<void(const ChromeViewTreeNode&)> walk =
            [&](const ChromeViewTreeNode& node) {
                ids.push_back(static_cast<int>(node.id));
                for (const ChromeViewTreeNode& child : node.children) {
                    walk(child);
                }
            };
        walk(BrowserChrome::ViewTreeContract(look));
        std::sort(ids.begin(), ids.end());
        EXPECT_EQ(std::adjacent_find(ids.begin(), ids.end()), ids.end());
    }
}

TEST(BrowserWindowTest, GivenNativeCollectionsWhenProjectedThenSectionHeadersAreInTheContract) {
    const std::vector<TabStripEntrySnapshot> tabs = {
        {.title = "Pinned", .pinned = true},
        {.title = "Regular"},
    };

    const ChromeViewTreeNode tree =
        BrowserChrome::CollectionCountContract(tabs, {}, LookPreset::kNative);
    const ChromeViewTreeNode* tab_strip = FindChromeView(tree, ChromeViewId::kTabStrip);

    ASSERT_NE(tab_strip, nullptr);
    // Pinned tabs follow the header. New tab always closes the list.
    ASSERT_EQ(tab_strip->children.size(), 4U);
    EXPECT_EQ(tab_strip->children[0].id, ChromeViewId::kTabsSectionHeader);
    EXPECT_EQ(tab_strip->children[1].id, ChromeViewId::kTabStripEntry);
    EXPECT_EQ(tab_strip->children[2].id, ChromeViewId::kTabStripEntry);
    EXPECT_EQ(tab_strip->children[3].id, ChromeViewId::kTabsNewTabRow);
}

TEST(BrowserWindowTest, GivenGroupedTabsWhenProjectedThenKickersSitUnderTheTabsHeader) {
    const TabId plan{1};
    const std::vector<TabStripEntrySnapshot> tabs = {
        {.title = "Plan", .pinned = true},
        {.title = "Favourite", .pinned = true},
        {.title = "A1", .group_parent = plan, .group_label = "Branch A"},
        {.title = "A2", .group_parent = plan, .group_label = "Branch A"},
        {.title = "B1", .group_parent = plan, .group_label = "Branch B"},
        {.title = "Regular"},
    };

    const ChromeViewTreeNode tree =
        BrowserChrome::CollectionCountContract(tabs, {}, LookPreset::kNative);
    const ChromeViewTreeNode* tab_strip = FindChromeView(tree, ChromeViewId::kTabStrip);

    ASSERT_NE(tab_strip, nullptr);
    std::vector<ChromeViewId> ids;
    for (const ChromeViewTreeNode& child : tab_strip->children) {
        ids.push_back(child.id);
    }
    const ChromeViewId entry = ChromeViewId::kTabStripEntry;
    const ChromeViewId kicker = ChromeViewId::kTabGroupKicker;
    // The tabs header comes before the first (pinned) row, so the pinned rows read as tabs, and
    // every kicker sits under it.
    EXPECT_EQ(ids, (std::vector<ChromeViewId>{ChromeViewId::kTabsSectionHeader, entry, entry,
                                              kicker, entry, entry, kicker, entry, entry,
                                              ChromeViewId::kTabsNewTabRow}));
}

TEST(BrowserWindowTest, GivenOnlyGroupedUnpinnedTabsThenTheTabsHeaderStillComesFirst) {
    const TabId plan{1};
    const std::vector<TabStripEntrySnapshot> tabs = {
        {.title = "Plan", .pinned = true},
        {.title = "A1", .group_parent = plan, .group_label = "Branch A"},
    };

    const ChromeViewTreeNode tree =
        BrowserChrome::CollectionCountContract(tabs, {}, LookPreset::kNative);
    const ChromeViewTreeNode* tab_strip = FindChromeView(tree, ChromeViewId::kTabStrip);

    ASSERT_NE(tab_strip, nullptr);
    ASSERT_EQ(tab_strip->children.size(), 5U);
    EXPECT_EQ(tab_strip->children[0].id, ChromeViewId::kTabsSectionHeader);
    EXPECT_EQ(tab_strip->children[1].id, ChromeViewId::kTabStripEntry);
    EXPECT_EQ(tab_strip->children[2].id, ChromeViewId::kTabGroupKicker);
    EXPECT_EQ(tab_strip->children[3].id, ChromeViewId::kTabStripEntry);
    EXPECT_EQ(tab_strip->children[4].id, ChromeViewId::kTabsNewTabRow);
}

TEST(BrowserWindowTest, GivenFramelessNativeToolbarWhenRailDoesNotClearLightsThenInsetDoes) {
    ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    tokens.titlebar_band_dip = BrowserChrome::TrafficLightBandDip();
    const DipRect root = {.x = 0, .y = 0, .width = 1440, .height = 900};

    tokens.sidebar_side = SidebarSide::kRight;
    const ChromeGeometrySnapshot right = BrowserChrome::LayoutForBounds(root, tokens);
    EXPECT_EQ(right.toolbar_bounds.x, 0);
    EXPECT_EQ(right.toolbar_leading_inset_dip, BrowserChrome::TrafficLightClearDip());

    tokens.sidebar_side = SidebarSide::kLeft;
    const ChromeGeometrySnapshot collapsed =
        BrowserChrome::LayoutForBounds(root, tokens, /*sidebar_expanded=*/false);
    EXPECT_EQ(collapsed.toolbar_bounds.x, kCollapsedRailWidthDip);
    EXPECT_EQ(collapsed.toolbar_leading_inset_dip,
              BrowserChrome::TrafficLightClearDip() - kCollapsedRailWidthDip);
    // The first toolbar button starts after the leading inset, so it is never under a traffic
    // light when the Native rail is collapsed.
    EXPECT_GE(collapsed.toolbar_bounds.x + collapsed.toolbar_leading_inset_dip,
              BrowserChrome::TrafficLightClearDip());
}

TEST(BrowserWindowTest, GivenSectionHeaderWhenFormattedThenItUsesTheParsedSemiBoldToken) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const auto ends_with = [](const std::string& text, std::string_view suffix) {
        return text.size() >= suffix.size() &&
               text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
    };

    // gfx::FontList::ParseDescription (Chromium 150.0.7871.129) accepts "Semi-Bold" for weight
    // 600 and rejects "SemiBold", which would drop the whole font list.
    const std::string header = BrowserChrome::SectionHeaderFontList(tokens);
    EXPECT_TRUE(ends_with(header, ", Semi-Bold 11px")) << header;
    EXPECT_EQ(header.find("SemiBold"), std::string::npos);

    // The weight comes from the parameter, never from the size.
    EXPECT_TRUE(ends_with(BrowserChrome::FontListForTokens(tokens, 13, ChromeFontWeight::kSemiBold),
                          ", Semi-Bold 13px"));
    EXPECT_TRUE(ends_with(BrowserChrome::FontListForTokens(tokens, 11, ChromeFontWeight::kMedium),
                          ", Medium 11px"));
    EXPECT_TRUE(ends_with(BrowserChrome::FontListForTokens(tokens, 11, ChromeFontWeight::kBold),
                          ", Bold 11px"));
    EXPECT_TRUE(ends_with(BrowserChrome::FontListForTokens(tokens, 11, ChromeFontWeight::kRegular),
                          ", 11px"));
}

TEST(BrowserWindowTest, GivenWindowsSystemFontsThenSegoeUiVariablePrecedesTheFallback) {
    EXPECT_EQ(BrowserChrome::WindowsSystemFontFamilies(), "Segoe UI Variable, Segoe UI");
}

TEST(BrowserWindowTest, GivenNativeSpaceChipsWhenResolvedThenTheyUseNoSpaceColorAccent) {
    const ChromeTokens tokens = ChromeTokens::ForLook(LookPreset::kNative, ChromeTheme::kLight);
    const BrowserChrome::EntryColors active = BrowserChrome::SpaceChipColors(tokens, true);
    const BrowserChrome::EntryColors idle = BrowserChrome::SpaceChipColors(tokens, false);

    // Native segments: the selected one is a neutral plate on the `fill` track.
    EXPECT_EQ(active.fill, tokens.segment_selected);
    // The selected plate carries the 1 DIP border_strong hairline (light and dark alike).
    EXPECT_EQ(active.outline, tokens.border_strong);
    EXPECT_EQ(active.title, tokens.text);
    EXPECT_EQ(idle.fill, tokens.fill);
    EXPECT_NE(active.fill, tokens.selection);
    EXPECT_NE(active.fill, tokens.accent);
}

TEST(BrowserWindowTest, GivenAHeadlessWindowWhenInspectedThenItStartsWithOneDefaultSpaceAndOneTab) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    ASSERT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->active_space_index(), 0U);
    const Space* space = window->FindSpace(window->active_space_id());
    ASSERT_NE(space, nullptr);
    EXPECT_EQ(space->name(), kDefaultSpaceName);
    EXPECT_EQ(space->color(), kDefaultSpaceColor);
    ASSERT_EQ(space->tab_count(), 1U);
    // Ids are process-unique starting at 1, never the zero TabId{}.
    EXPECT_NE(window->active_tab_id().value, 0U);
    EXPECT_EQ(window->active_tab_id(), space->active_tab_id());
}

TEST(BrowserWindowTest, GivenAHeadlessWindowWhenTheViewTreeIsRequestedThenItReportsTheEmptyShape) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    // No chrome exists headless, so the view tree snapshot is the empty node
    // and the navigation snapshot is the fresh active tab's default state.
    EXPECT_EQ(window->chrome_view_tree_snapshot(), ChromeViewTreeNode{});
    const NavigationSnapshot& snapshot = window->navigation_snapshot();
    EXPECT_TRUE(snapshot.url.empty());
    EXPECT_TRUE(snapshot.page_title.empty());
    EXPECT_EQ(snapshot.display_title, "Island");
    EXPECT_FALSE(snapshot.can_go_back);
    EXPECT_FALSE(snapshot.can_go_forward);
}

TEST(BrowserWindowTest, GivenInternalPagesWhenAddressEditingBeginsThenNoDataUrlIsExposed) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    window->SetStartPageUrlForTest("data:text/html,start");
    window->OnNavigationChanged(NavigationSnapshot{.url = "data:text/html,start"});
    window->BeginAddressEditing();
    EXPECT_TRUE(window->address_bar_snapshot().edit_text.empty());
    window->CancelAddressEditing();

    window->SetPlanPageUrlForTest("data:text/html,plan");
    window->OnNavigationChanged(NavigationSnapshot{.url = "data:text/html,plan"});
    window->BeginAddressEditing();
    EXPECT_EQ(window->address_bar_snapshot().edit_text, "island://plan");
    EXPECT_EQ(window->address_bar_snapshot().edit_text.find("data:"), std::string::npos);
    window->CancelAddressEditing();

    window->SetReportPageUrlForTest("data:text/html,report");
    window->OnNavigationChanged(NavigationSnapshot{.url = "data:text/html,report#r12"});
    window->BeginAddressEditing();
    EXPECT_EQ(window->address_bar_snapshot().edit_text, "island://report#r12");
    window->CancelAddressEditing();

    window->OnNavigationChanged(NavigationSnapshot{.url = "data:text/html,other"});
    window->BeginAddressEditing();
    EXPECT_EQ(window->address_bar_snapshot().edit_text, "island://local-page");
}

class FakeMediaCallback final : public CefMediaAccessCallback {
  public:
    void Continue(std::uint32_t allowed) override { answers.push_back(allowed); }
    void Cancel() override { answers.push_back(0); }

    std::vector<std::uint32_t> answers;

  private:
    IMPLEMENT_REFCOUNTING(FakeMediaCallback);
};

void RequestCamera(BrowserWindow& window, TabId tab, CefRefPtr<FakeMediaCallback> callback) {
    window.RequestMediaAccess(tab, "https://meet.example/room", "https://meet.example/",
                              CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE, callback);
}

TEST(BrowserWindowTest, GivenACameraRequestOnTheShownTabWhenAnsweredThenTheCallbackContinues) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    CefRefPtr<FakeMediaCallback> callback = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), callback);
    ASSERT_TRUE(window->permissions().pending().has_value());
    EXPECT_TRUE(callback->answers.empty());

    window->AnswerPermission(window->permissions().pending()->number, true);
    EXPECT_EQ(callback->answers,
              std::vector<std::uint32_t>{CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE});
}

TEST(BrowserWindowTest, GivenTheSystemRefusesTheCameraWhenTheCardIsAllowedThenThePageIsRefused) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetSystemMediaForTest(
        [](bool camera, bool microphone, const std::function<void(bool)>& done) {
            EXPECT_TRUE(camera);
            EXPECT_FALSE(microphone);
            done(false);
        });
    CefRefPtr<FakeMediaCallback> callback = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), callback);
    window->AnswerPermission(window->permissions().pending()->number, true);
    EXPECT_EQ(callback->answers, std::vector<std::uint32_t>{0});
}

TEST(BrowserWindowTest, GivenAWaitingCameraRequestWhenAnotherTabIsShownThenItIsRefused) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const TabId first = *window->shown_tab_id();
    CefRefPtr<FakeMediaCallback> callback = new FakeMediaCallback();
    RequestCamera(*window, first, callback);

    window->ExecuteCommand(BrowserCommand::kNewTab);
    EXPECT_FALSE(window->permissions().pending().has_value());
    EXPECT_EQ(callback->answers, std::vector<std::uint32_t>{0});

    CefRefPtr<FakeMediaCallback> hidden = new FakeMediaCallback();
    RequestCamera(*window, first, hidden);
    EXPECT_FALSE(window->permissions().pending().has_value());
    EXPECT_EQ(hidden->answers, std::vector<std::uint32_t>{0});
}

TEST(BrowserWindowTest, GivenADroppedCameraRequestWhenItsAnswerArrivesLateThenTheNextOneWaits) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    CefRefPtr<FakeMediaCallback> first = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), first);
    const std::uint64_t stale = window->permissions().pending()->number;

    window->ExecuteCommand(BrowserCommand::kNewTab);
    CefRefPtr<FakeMediaCallback> second = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), second);
    window->AnswerPermission(stale, true);

    EXPECT_TRUE(window->permissions().pending().has_value());
    EXPECT_TRUE(second->answers.empty());
}

// A window with a saved camera Allow for the test site in its first space.
CefRefPtr<BrowserWindow> MakeWindowWithSavedAllow() {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->GiveSpacesWebDataKeysForTest();
    CefRefPtr<FakeMediaCallback> callback = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), callback);
    window->AnswerPermission(window->permissions().pending()->number, true);
    return window;
}

// Whether the shown tab's camera request shows the card. Closes it without saving.
bool ShowsCard(BrowserWindow& window) {
    CefRefPtr<FakeMediaCallback> callback = new FakeMediaCallback();
    RequestCamera(window, *window.shown_tab_id(), callback);
    if (!window.permissions().pending()) {
        return false;
    }
    window.AnswerPermission(window.permissions().pending()->number, std::nullopt);
    return true;
}

TEST(BrowserWindowTest, GivenASavedAllowTheSystemRefusesThenTheCardShowsAgain) {
    const CefRefPtr<BrowserWindow> window = MakeWindowWithSavedAllow();
    window->SetSystemBlocksForTest(
        [](PermissionKind kind) { return kind == PermissionKind::kMicrophone; });
    // A device the page does not ask for does not matter.
    EXPECT_FALSE(ShowsCard(*window));

    window->SetSystemBlocksForTest(
        [](PermissionKind kind) { return kind == PermissionKind::kCamera; });
    EXPECT_TRUE(ShowsCard(*window));
}

TEST(BrowserWindowTest, GivenAnAgentActionLongAgoThenTheCardShowsUntilThePersonAnswers) {
    const CefRefPtr<BrowserWindow> window = MakeWindowWithSavedAllow();
    EXPECT_FALSE(ShowsCard(*window));

    window->NoteAgentAction(window->shown_tab_id());
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(600));
    EXPECT_TRUE(ShowsCard(*window));
    EXPECT_TRUE(ShowsCard(*window));

    CefRefPtr<FakeMediaCallback> callback = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), callback);
    window->AnswerPermission(window->permissions().pending()->number, true);
    EXPECT_FALSE(ShowsCard(*window));
}

TEST(BrowserWindowTest, GivenAMarkedTabWhenATabIsOpenedFromItThenTheNewTabIsMarked) {
    const CefRefPtr<BrowserWindow> window = MakeWindowWithSavedAllow();
    window->NoteAgentAction(window->shown_tab_id());
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(600));

    window->ExecuteCommand(BrowserCommand::kNewTab);
    EXPECT_TRUE(ShowsCard(*window));
}

TEST(BrowserWindowTest, GivenAnAgentSwitchesSpaceOrClosesATabThenTheTabThatAppearsIsMarked) {
    const CefRefPtr<BrowserWindow> window = MakeWindowWithSavedAllow();
    const TabId first = *window->shown_tab_id();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    WindowAgentHost host(*window);
    ASSERT_TRUE(host.CloseTab(1).ok);
    ASSERT_EQ(window->shown_tab_id(), first);
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(600));
    EXPECT_TRUE(ShowsCard(*window));

    ASSERT_TRUE(host.NewSpace("Work").ok);
    ASSERT_TRUE(host.SwitchSpace(0).ok);
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(600));
    EXPECT_TRUE(ShowsCard(*window));
}

TEST(BrowserWindowTest, GivenATypedAddressThenTheCardStaysUntilItsPageCommits) {
    const CefRefPtr<BrowserWindow> window = MakeWindowWithSavedAllow();
    const TabId tab = *window->shown_tab_id();
    window->NoteAgentAction(tab);
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(600));

    // Another page commits while the typed address waits.
    window->NoteTypedAddressForTest("https://other.test");
    window->NoteCommittedPage(tab, "https://meet.test/");
    window->NoteCommittedPage(tab, "about:blank");
    EXPECT_TRUE(ShowsCard(*window));

    // The typed load never committed and the old page went somewhere itself.
    window->NoteBrowseStart(tab, "https://meet.test/next", false);
    window->NoteCommittedPage(tab, "https://meet.test/next");
    EXPECT_TRUE(ShowsCard(*window));

    window->NoteTypedAddressForTest("https://other.test");
    window->NoteBrowseStart(tab, "https://other.test/", false);
    window->NoteBrowseStart(tab, "https://www.other.test/", true);
    window->NoteCommittedPage(tab, "https://www.other.test/#top");
    EXPECT_FALSE(ShowsCard(*window));
}

TEST(BrowserWindowTest, GivenAPersistingWindowWhenTheTabStateChangesThenTheSessionIsDirty) {
    const island::testing::ScopedDataHome home;
    const auto window = BrowserWindow::CreatePersistingForTest(
        "data:text/html,Island", SessionStore::DefaultSessionFilePath());
    const std::size_t before = window->SessionDirtyMarksForTest();

    window->NoteAgentAction(window->shown_tab_id());
    EXPECT_EQ(window->SessionDirtyMarksForTest(), before + 1);
    window->NoteAgentAction(window->shown_tab_id());
    EXPECT_EQ(window->SessionDirtyMarksForTest(), before + 1);
}

TEST(BrowserWindowTest, GivenTheExpandedConversationThenACardIsDroppedAndRequestsAreRefused) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->GiveSpacesWebDataKeysForTest();
    CefRefPtr<FakeMediaCallback> waiting = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), waiting);
    ASSERT_TRUE(window->permissions().pending());

    window->SetFullAgent(true);
    EXPECT_FALSE(window->permissions().pending());

    CefRefPtr<FakeMediaCallback> refused = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), refused);
    EXPECT_FALSE(window->permissions().pending());
}

TEST(BrowserWindowTest, GivenAMarkedTabWhenItIsClosedAndReopenedThenItIsStillMarked) {
    const CefRefPtr<BrowserWindow> window = MakeWindowWithSavedAllow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->NoteAgentAction(window->shown_tab_id());
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    ASSERT_TRUE(window->ReopenClosedTab());

    EXPECT_TRUE(ShowsCard(*window));
}

TEST(BrowserWindowTest, GivenASavedAnswerWhenItIsRemovedInSettingsThenTheSiteAsksAgain) {
    const CefRefPtr<BrowserWindow> window = MakeWindowWithSavedAllow();
    const json::Value saved = window->SitePermissionsJson();
    ASSERT_EQ(saved.array_val.size(), 1U);
    const json::Value& entry = saved.array_val[0];
    EXPECT_EQ(entry.StringOr("kind", ""), "camera");

    json::Value message = json::Value::MakeObject()
                              .Set("space_id", *entry.FindMember("space_id"))
                              .Set("origin", *entry.FindMember("origin"))
                              .Set("kind", json::Value::String("screen"));
    window->RemoveSitePermission(message);
    EXPECT_FALSE(ShowsCard(*window));

    message.Set("kind", json::Value::String("camera"));
    window->RemoveSitePermission(message);
    EXPECT_TRUE(window->SitePermissionsJson().array_val.empty());
    EXPECT_TRUE(ShowsCard(*window));
}

TEST(BrowserChromeGeometryTest, GivenAContentColumnWhenOffsettingAChildThenItIsInWindowCoordinates) {
    EXPECT_EQ(BrowserChrome::OffsetByColumn({.x = 248, .y = 0, .width = 1192, .height = 900},
                                            {.x = 0, .y = 52, .width = 1192, .height = 848}),
              (DipRect{.x = 248, .y = 52, .width = 1192, .height = 848}));
}

// A window with one running download and a card that counts as shown.
CefRefPtr<BrowserWindow> MakeDownloadingWindow() {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetCloseCardShownForTest(true);
    window->download_guard().Start(7, 1, "/nowhere/a.bin");
    return window;
}

TEST(BrowserWindowTest, GivenARunningDownloadThenClosingWaitsForTheAnswer) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    EXPECT_FALSE(window->CanClose(nullptr));
    EXPECT_TRUE(window->close_card_asking());
    EXPECT_TRUE(window->CanStopLoadingWithEscape());

    window->ExecuteCommand(BrowserCommand::kStopLoading);
    EXPECT_FALSE(window->close_card_asking());

    int closed = 0;
    EXPECT_FALSE(window->MayStopDownloads(false, [&] {
        EXPECT_TRUE(window->MayStopDownloads(false, {}));
        ++closed;
    }));
    window->AnswerCloseCard(true);
    EXPECT_EQ(closed, 1);
    // A close that did not happen asks again next time.
    EXPECT_FALSE(window->MayStopDownloads(false, [] {}));
}

TEST(BrowserWindowTest, GivenTheCloseCardWhenClosingAgainAfterThePauseThenItGoesOn) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    EXPECT_FALSE(window->MayStopDownloads(false, [] {}));
    EXPECT_FALSE(window->MayStopDownloads(false, [] {}));
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(1));
    EXPECT_TRUE(window->MayStopDownloads(false, [] {}));
    EXPECT_FALSE(window->close_card_asking());
}

TEST(BrowserWindowTest, GivenTheCloseCardWhenADownloadReportsThenTheWindowIsNotBroughtForward) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    EXPECT_FALSE(window->MayStopDownloads(false, [] {}));
    EXPECT_EQ(window->CloseCardFrontedForTest(), 1);
    window->RefreshCloseQuestionForTest();
    EXPECT_TRUE(window->close_card_asking());
    EXPECT_EQ(window->CloseCardFrontedForTest(), 1);
}

TEST(BrowserWindowTest, GivenNoWayToShowTheCloseCardThenClosingGoesOn) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    window->SetCloseCardShownForTest(false);
    EXPECT_TRUE(window->MayStopDownloads(false, [] {}));
    EXPECT_FALSE(window->close_card_asking());
}

TEST(BrowserWindowTest, GivenTheCloseCardThenAPageIsNotInFullScreen) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    window->EnterPageFullscreen(window->active_tab_id());

    EXPECT_FALSE(window->MayStopDownloads(false, [] {}));
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
    EXPECT_FALSE(window->MayEnterPageFullscreen(window->active_tab_id()));
    EXPECT_FALSE(window->EscapeLeavesPageFullscreen());

    window->AnswerCloseCard(false);
    EXPECT_TRUE(window->MayEnterPageFullscreen(window->active_tab_id()));
}

TEST(BrowserWindowTest, GivenACameraCardWhenClosingIsAskedThenItGoesAndNewRequestsAreRefused) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    window->GiveSpacesWebDataKeysForTest();
    CefRefPtr<FakeMediaCallback> waiting = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), waiting);
    ASSERT_TRUE(window->permissions().pending());

    EXPECT_FALSE(window->MayStopDownloads(false, [] {}));
    EXPECT_FALSE(window->permissions().pending());
    CefRefPtr<FakeMediaCallback> refused = new FakeMediaCallback();
    RequestCamera(*window, *window->shown_tab_id(), refused);
    EXPECT_FALSE(window->permissions().pending());
}

TEST(BrowserWindowTest, GivenAPageInFullScreenWhenTheCameraCardShowsThenItLeavesAndStaysOut) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->GiveSpacesWebDataKeysForTest();
    const TabId tab = *window->shown_tab_id();
    window->EnterPageFullscreen(tab);
    CefRefPtr<FakeMediaCallback> callback = new FakeMediaCallback();

    RequestCamera(*window, tab, callback);
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
    EXPECT_FALSE(window->MayEnterPageFullscreen(tab));
    EXPECT_FALSE(window->EscapeLeavesPageFullscreen());

    window->AnswerPermission(window->permissions().pending()->number, false);
    EXPECT_TRUE(window->MayEnterPageFullscreen(tab));
}

TEST(BrowserWindowTest, GivenTheCloseCardThenAgentInputIsRefused) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    EXPECT_FALSE(window->MayStopDownloads(false, [] {}));
    WindowAgentHost host(*window);
    std::string error;
    host.DevToolsCall(std::nullopt, "Input.dispatchKeyEvent", json::Value::MakeObject(),
                      [&error](agent::DevToolsReply reply) { error = reply.error; });
    EXPECT_NE(error.find("about closing"), std::string::npos) << error;
}

// A window whose pages answer about unsaved changes when the test says so.
struct UnsavedWindow {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    std::vector<std::pair<TabId, std::function<void(bool)>>> asked;

    UnsavedWindow() {
        window->SetCloseCardShownForTest(true);
        window->SetUnsavedProbeForTest([this](TabId tab, std::function<void(bool)> answer) {
            asked.emplace_back(tab, std::move(answer));
            return true;
        });
    }
    void Answer(bool unsaved) {
        const auto pending = std::exchange(asked, {});
        for (const auto& [tab, answer] : pending) {
            answer(unsaved);
        }
    }
};

TEST(BrowserWindowTest, GivenATabWithNothingUnsavedThenItClosesOnceThePageAnswers) {
    UnsavedWindow test;
    AppendTabs(*test.window, 1);
    test.window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 2U);

    test.Answer(false);
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 1U);
    EXPECT_FALSE(test.window->close_card_asking());
}

TEST(BrowserWindowTest, GivenATabWithUnsavedChangesThenClosingItAsksFirst) {
    UnsavedWindow test;
    AppendTabs(*test.window, 1);
    test.window->CloseTab(1);
    test.window->CloseTab(1);  // while the page has not answered: one question, not two
    EXPECT_EQ(test.asked.size(), 1U);

    test.Answer(true);
    EXPECT_TRUE(test.window->close_card_asking());
    EXPECT_EQ(test.window->close_card_text().confirm, "Close");
    test.window->AnswerCloseCard(false);
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 2U);

    test.window->CloseTab(1);
    test.Answer(true);
    test.window->AnswerCloseCard(true);
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 1U);
}

TEST(BrowserWindowTest, GivenTheUnsavedCardForATabThenClosingItAgainAfterThePauseGoesOn) {
    UnsavedWindow test;
    AppendTabs(*test.window, 1);
    test.window->ExecuteCommand(BrowserCommand::kCloseTab);
    test.Answer(true);
    test.window->ExecuteCommand(BrowserCommand::kCloseTab);  // too soon
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 2U);

    test.window->AdvanceConfirmationClockForTest(std::chrono::seconds(1));
    test.window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 1U);
    EXPECT_FALSE(test.window->close_card_asking());
}

TEST(BrowserWindowTest, GivenAPageWithUnsavedChangesThenQuittingAsksFirst) {
    UnsavedWindow test;
    int quit = 0;
    EXPECT_FALSE(test.window->MayStopDownloads(false, [&] { ++quit; }));
    test.Answer(true);
    EXPECT_TRUE(test.window->close_card_asking());
    EXPECT_EQ(test.window->close_card_text().title, "A page has unsaved changes");
    EXPECT_EQ(quit, 0);

    test.window->AnswerCloseCard(true);
    EXPECT_EQ(quit, 1);
}

TEST(BrowserWindowTest, GivenAPageThatDoesNotAnswerThenQuittingGoesOn) {
    UnsavedWindow test;
    int quit = 0;
    EXPECT_FALSE(test.window->MayStopDownloads(false, [&] { ++quit; }));
    test.window->FinishUnsavedProbe(1);
    EXPECT_EQ(quit, 1);
    test.Answer(true);  // too late
    EXPECT_FALSE(test.window->close_card_asking());
}

TEST(BrowserWindowTest, GivenATabBeingAskedWhenQuittingThenOnlyQuittingIsAsked) {
    UnsavedWindow test;
    AppendTabs(*test.window, 1);
    test.window->CloseTab(1);
    int quit = 0;
    EXPECT_FALSE(test.window->MayStopDownloads(false, [&] { ++quit; }));
    test.Answer(true);
    EXPECT_EQ(test.window->close_card_text().confirm, "Quit");
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 2U);

    test.window->CloseTab(1);  // while asked about quitting, a tab waits
    EXPECT_TRUE(test.asked.empty());
    EXPECT_EQ(test.window->close_card_text().confirm, "Quit");
}

TEST(BrowserWindowTest, GivenATabThatIsGoneBeforeItAnswersThenNoOtherTabCloses) {
    UnsavedWindow test;
    AppendTabs(*test.window, 2);
    test.window->CloseTab(1);
    ASSERT_TRUE(test.window->CloseActiveSpaceTabIndex(1));
    const std::vector<TabId> left = ActiveSpaceTabIds(*test.window);
    test.Answer(false);
    EXPECT_EQ(ActiveSpaceTabIds(*test.window), left);
}

TEST(BrowserWindowTest, GivenATabBeingAskedAboutThenTheAgentCannotCloseIt) {
    UnsavedWindow test;
    AppendTabs(*test.window, 1);
    WindowAgentHost host(*test.window);
    test.window->CloseTab(1);
    EXPECT_FALSE(host.CloseTab(1).ok);
    test.Answer(true);
    ASSERT_TRUE(test.window->close_card_asking());
    EXPECT_FALSE(host.CloseTab(0).ok);
    EXPECT_EQ(ActiveSpaceTabIds(*test.window).size(), 2U);
}

TEST(BrowserWindowTest, GivenACloseWaitingForADialogThenItIsNotAskedAboutAgain) {
    const CefRefPtr<BrowserWindow> window = MakeDownloadingWindow();
    window->SetCloseWaitingForDialogForTest();
    EXPECT_FALSE(window->CanClose(nullptr));  // still waiting
    EXPECT_FALSE(window->close_card_asking());
}

TEST(BrowserWindowTest, GivenADownloadInASpaceThenDeletingTheSpaceAsksFirst) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetCloseCardShownForTest(true);
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 2U);
    const SpaceId doomed = window->active_space_id();
    window->download_guard().Start(7, 1, "/nowhere/a.bin", doomed.value);
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });

    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    EXPECT_EQ(window->space_count(), 2U);
    EXPECT_TRUE(window->close_card_asking());
    EXPECT_EQ(window->close_card_text().confirm, "Delete");

    window->AnswerCloseCard(true);
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->download_guard().Running(), 0U);
    EXPECT_TRUE(window->MayStopDownloads(false, [] {}));  // nothing left to ask about
}

TEST(BrowserWindowTest, GivenADownloadInAnotherSpaceThenDeletingASpaceDoesNotAsk) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetCloseCardShownForTest(true);
    window->download_guard().Start(7, 1, "/nowhere/a.bin", window->active_space_id().value);
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });

    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_FALSE(window->close_card_asking());
}

TEST(BrowserWindowTest, GivenNewTabCommandsWhenExecutedThenTabsAppendAndSelectInTheActiveSpace) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const SpaceId default_space_id = window->active_space_id();
    const TabId first_tab_id = window->active_tab_id();

    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->ExecuteBrowserCommand(BrowserCommand::kNewTab);
    ASSERT_EQ(window->space_count(), 1U);
    const Space* space = window->FindSpace(default_space_id);
    ASSERT_NE(space, nullptr);
    ASSERT_EQ(space->tab_count(), 3U);

    // Both dispatch paths append at the end and select what they appended; the
    // first tab keeps its identity, so the second dispatch's tab is active.
    const std::vector<TabId> ids = ActiveSpaceTabIds(*window);
    ASSERT_EQ(ids.size(), 3U);
    EXPECT_EQ(ids[0], first_tab_id);
    EXPECT_EQ(ids[2], window->active_tab_id());
    EXPECT_NE(ids[0], ids[1]);
    EXPECT_NE(ids[1], ids[2]);
}

TEST(BrowserWindowTest, GivenMultipleTabsWhenCloseTabExecutesThenTheFallbackNeighborBecomesActive) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 3);
    const std::vector<TabId> original = ActiveSpaceTabIds(*window);
    ASSERT_EQ(original.size(), 4U);
    EXPECT_EQ(window->active_tab_id(), original[3]);

    // Closing the active last tab falls back to its left neighbor.
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_EQ(ActiveSpaceTabIds(*window),
              (std::vector<TabId>{original[0], original[1], original[2]}));
    EXPECT_EQ(window->active_tab_id(), original[2]);

    // Closing a tab before the active one keeps the active tab.
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    ASSERT_TRUE(window->CloseActiveSpaceTabIndex(1));
    EXPECT_EQ(ActiveSpaceTabIds(*window), (std::vector<TabId>{original[0], original[2]}));
    EXPECT_EQ(window->active_tab_id(), original[0]);

    // Closing the active tab at the front falls back to its right neighbor.
    ASSERT_TRUE(window->CloseActiveSpaceTabIndex(0));
    EXPECT_EQ(ActiveSpaceTabIds(*window), (std::vector<TabId>{original[2]}));
    EXPECT_EQ(window->active_tab_id(), original[2]);
}

TEST(BrowserWindowTest, ClosingThePlanTabConfirmsWhetherResearchStops) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetPlanPageUrlForTest("data:text/html,plan");
    window->OpenPlanFixtureTab();
    ASSERT_TRUE(window->research_running());
    ASSERT_EQ(ActiveSpace(*window).tab_count(), 2U);

    int confirmations = 0;
    window->SetPlanCloseConfirmationForTest([&confirmations](std::string_view title,
                                                             std::string_view stop,
                                                             std::string_view keep_running) {
        ++confirmations;
        EXPECT_EQ(title, "Stop the research?");
        EXPECT_EQ(stop, "Stop");
        EXPECT_EQ(keep_running, "Keep running");
        return false;
    });
    EXPECT_FALSE(window->CloseActiveSpaceTabIndex(0));
    EXPECT_EQ(confirmations, 1);
    EXPECT_EQ(ActiveSpace(*window).tab_count(), 2U);
    EXPECT_TRUE(window->research_running());

    window->SetPlanCloseConfirmationForTest(
        [&confirmations](std::string_view, std::string_view, std::string_view) {
            ++confirmations;
            return true;
        });
    EXPECT_TRUE(window->CloseActiveSpaceTabIndex(0));
    EXPECT_EQ(confirmations, 2);
    EXPECT_EQ(ActiveSpace(*window).tab_count(), 1U);
    EXPECT_FALSE(window->research_running());
}

TEST(BrowserWindowTest, ClosingLastTabKeepsSpaceWithStartTab) {
    const auto window = MakeWindow();
    const SpaceId front = window->active_space_id();
    const TabId front_tab = window->active_tab_id();
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const SpaceId back = window->active_space_id();
    const TabId back_tab = window->active_tab_id();

    ASSERT_TRUE(window->CloseTabAt(0, 0));
    ASSERT_EQ(window->space_count(), 2U);
    EXPECT_EQ(window->active_space_id(), back);
    ASSERT_EQ(window->FindSpace(front)->tab_count(), 1U);
    EXPECT_NE(window->FindSpace(front)->active_tab_id(), front_tab);

    window->ExecuteCommand(BrowserCommand::kCloseTab);
    ASSERT_EQ(window->space_count(), 2U);
    EXPECT_EQ(window->active_space_id(), back);
    ASSERT_EQ(window->FindSpace(back)->tab_count(), 1U);
    EXPECT_NE(window->active_tab_id(), back_tab);
    EXPECT_TRUE(window->FindSpace(back)->tabs().front().startup_url().empty());
}

TEST(BrowserWindowTest, ClosingLastTabKeepsSpaceFavorites) {
    const auto window = MakeWindow();
    const SpaceId id = window->active_space_id();
    ASSERT_TRUE(
        window->AddFavoriteByUrl(FavoriteScope{id.value}, "Example", "https://example.test/").ok());
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_EQ(window->active_space_id(), id);
    EXPECT_EQ(window->bookmarks().state().space_favorite_ids.at(id.value).size(), 1U);
}

TEST(BrowserWindowTest, GivenALuckyRollThenANewSpaceGetsARareIconAndOtherwiseNone) {
    const auto window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    EXPECT_TRUE(window->FindSpace(window->active_space_id())->icon_id().empty());

    window->SetRareIconRoll([] { return 2 * kRareSpaceIconOneIn; });
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    EXPECT_EQ(window->FindSpace(window->active_space_id())->icon_id(), kRareSpaceIconIds[2]);

    window->SetRareIconRoll([] { return 1U; });
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    EXPECT_TRUE(window->FindSpace(window->active_space_id())->icon_id().empty());
}

TEST(BrowserWindowTest, CloseSpaceCommandRequiresConfirmation) {
    const auto window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const SpaceId id = window->active_space_id();
    window->SetDeleteSpaceConfirmationForTest([](std::string_view title) {
        EXPECT_EQ(title, "Delete Space 2?");
        return false;
    });
    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    ASSERT_EQ(window->space_count(), 2U);
    EXPECT_EQ(window->active_space_id(), id);
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->FindSpace(id), nullptr);
}

TEST(BrowserWindowTest, GivenMultipleTabsWhenNextOrPreviousTabExecutesThenTheSelectionWraps) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    const std::vector<TabId> ids = ActiveSpaceTabIds(*window);
    ASSERT_EQ(ids.size(), 2U);
    ASSERT_EQ(window->active_tab_id(), ids[1]);

    window->ExecuteCommand(BrowserCommand::kNextTab);
    EXPECT_EQ(window->active_tab_id(), ids[0]);
    window->ExecuteCommand(BrowserCommand::kNextTab);
    EXPECT_EQ(window->active_tab_id(), ids[1]);
    window->ExecuteCommand(BrowserCommand::kPreviousTab);
    EXPECT_EQ(window->active_tab_id(), ids[0]);
    window->ExecuteCommand(BrowserCommand::kPreviousTab);
    EXPECT_EQ(window->active_tab_id(), ids[1]);
}

TEST(BrowserWindowTest, GivenASingleTabWhenNextOrPreviousTabExecutesThenTheSelectionDoesNotChange) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const TabId only_tab_id = window->active_tab_id();

    window->ExecuteCommand(BrowserCommand::kNextTab);
    EXPECT_EQ(window->active_tab_id(), only_tab_id);
    window->ExecuteCommand(BrowserCommand::kPreviousTab);
    EXPECT_EQ(window->active_tab_id(), only_tab_id);
}

TEST(BrowserWindowTest, GivenDirectIndexSelectionWhenInRangeThenTheRequestedTabBecomesActive) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 2);
    const std::vector<TabId> ids = ActiveSpaceTabIds(*window);
    ASSERT_EQ(ids.size(), 3U);
    ASSERT_EQ(window->active_tab_id(), ids[2]);

    EXPECT_TRUE(window->SelectActiveSpaceTabIndex(0));
    EXPECT_EQ(window->active_tab_id(), ids[0]);
    // Same index reports success and changes nothing.
    EXPECT_TRUE(window->SelectActiveSpaceTabIndex(0));
    EXPECT_EQ(window->active_tab_id(), ids[0]);
    // The chrome host's argument-carrying dispatch reaches the same method.
    window->SelectTab(1);
    EXPECT_EQ(window->active_tab_id(), ids[1]);
}

TEST(BrowserWindowTest,
     GivenOutOfRangeArgumentsWhenDirectMethodsRunThenTheyReturnFalseAndChangeNothing) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const TabId active_tab_before = window->active_tab_id();
    const SpaceId active_space_before = window->active_space_id();
    const Space* space = window->FindSpace(active_space_before);
    ASSERT_NE(space, nullptr);
    const std::string space_name_before = space->name();

    EXPECT_FALSE(window->SelectActiveSpaceTabIndex(1));
    EXPECT_FALSE(window->CloseActiveSpaceTabIndex(1));
    EXPECT_FALSE(window->SelectSpaceIndex(1));
    EXPECT_FALSE(window->RenameSpace(1, "Renamed"));
    EXPECT_FALSE(window->RenameSpace(0, ""));
    EXPECT_FALSE(window->MoveSpace(0, 1));
    EXPECT_FALSE(window->MoveSpace(1, 0));
    EXPECT_FALSE(window->MoveSpace(0, 0));
    EXPECT_FALSE(window->MoveActiveSpace(-1));
    EXPECT_FALSE(window->MoveActiveSpace(1));
    EXPECT_FALSE(window->MoveActiveSpace(0));

    // A same-index space selection is a no-op success, not a failure.
    EXPECT_TRUE(window->SelectSpaceIndex(0));

    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->active_space_index(), 0U);
    EXPECT_EQ(window->active_tab_id(), active_tab_before);
    EXPECT_EQ(window->active_space_id(), active_space_before);
    const Space* unchanged = window->FindSpace(active_space_before);
    ASSERT_NE(unchanged, nullptr);
    ASSERT_EQ(unchanged->tab_count(), 1U);
    EXPECT_EQ(unchanged->name(), space_name_before);
}

TEST(BrowserWindowTest,
     GivenANewSpaceCommandWhenExecutedThenItCreatesAndSelectsAUniqueNamedTabbedSpace) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const SpaceId default_space_id = window->active_space_id();

    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 2U);
    EXPECT_EQ(window->active_space_index(), 1U);
    const Space* created = window->FindSpace(window->active_space_id());
    ASSERT_NE(created, nullptr);
    EXPECT_EQ(created->name(), "Space 2");
    EXPECT_EQ(created->color(), kSecondPaletteColor);
    ASSERT_EQ(created->tab_count(), 1U);
    EXPECT_EQ(window->active_tab_id(), created->active_tab_id());
    EXPECT_NE(created->id(), default_space_id);

    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 3U);
    EXPECT_EQ(window->active_space_index(), 2U);
    created = window->FindSpace(window->active_space_id());
    ASSERT_NE(created, nullptr);
    EXPECT_EQ(created->name(), "Space 3");
    EXPECT_EQ(created->color(), kThirdPaletteColor);

    // Creation leaves the existing spaces untouched.
    const Space* untouched = window->FindSpace(default_space_id);
    ASSERT_NE(untouched, nullptr);
    EXPECT_EQ(untouched->name(), kDefaultSpaceName);
    ASSERT_EQ(untouched->tab_count(), 1U);
}

TEST(BrowserWindowTest, GivenSpacesWhenSwitchedThenEachSpaceKeepsItsOwnActiveTabSelection) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const SpaceId default_space_id = window->active_space_id();
    AppendTabs(*window, 1);
    const std::vector<TabId> default_space_tabs = ActiveSpaceTabIds(*window);
    ASSERT_EQ(default_space_tabs.size(), 2U);
    const TabId default_active_tab = window->active_tab_id();
    EXPECT_EQ(default_active_tab, default_space_tabs[1]);

    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const SpaceId created_space_id = window->active_space_id();
    const TabId created_active_tab = window->active_tab_id();
    ASSERT_NE(created_active_tab, default_active_tab);

    EXPECT_TRUE(window->SelectSpaceIndex(0));
    EXPECT_EQ(window->active_space_id(), default_space_id);
    // The chrome host's argument-carrying dispatch reaches the same method.
    window->SelectSpace(1);
    EXPECT_EQ(window->active_space_id(), created_space_id);
    EXPECT_EQ(window->active_tab_id(), created_active_tab);

    // Round-tripping back to the first space restores its own active tab.
    EXPECT_TRUE(window->SelectSpaceIndex(0));
    EXPECT_EQ(window->active_tab_id(), default_active_tab);
    const Space* first_space = window->FindSpace(window->active_space_id());
    ASSERT_NE(first_space, nullptr);
    EXPECT_EQ(ActiveSpaceTabIds(*window), default_space_tabs);
}

TEST(BrowserWindowTest,
     GivenCloseSpaceWhenExecutedThenThePreviousNeighborBecomesActiveOrTheNextOneAtTheFront) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 3U);
    const SpaceId front_space_id = SpaceIdAtIndex(*window, 0);
    const SpaceId middle_space_id = SpaceIdAtIndex(*window, 1);
    const SpaceId last_space_id = SpaceIdAtIndex(*window, 2);

    // Closing the last of three activates the previous neighbor.
    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    EXPECT_EQ(window->space_count(), 2U);
    EXPECT_EQ(window->active_space_index(), 1U);
    EXPECT_EQ(window->active_space_id(), middle_space_id);
    EXPECT_EQ(window->FindSpace(last_space_id), nullptr);

    // Closing the front space (no previous neighbor) hands over to the next
    // space, which is now at index 0.
    ASSERT_TRUE(window->SelectSpaceIndex(0));
    EXPECT_EQ(window->active_space_id(), front_space_id);
    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->active_space_index(), 0U);
    EXPECT_EQ(window->active_space_id(), middle_space_id);
    EXPECT_EQ(window->FindSpace(front_space_id), nullptr);
}

TEST(BrowserWindowTest,
     GivenTheLastRemainingSpaceWhenCloseSpaceExecutesThenAFreshDefaultSpaceIsRecreated) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
    const SpaceId original_space_id = window->active_space_id();

    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->active_space_index(), 0U);
    const Space* recreated = window->FindSpace(window->active_space_id());
    ASSERT_NE(recreated, nullptr);
    EXPECT_NE(window->active_space_id(), original_space_id);
    EXPECT_EQ(recreated->name(), kDefaultSpaceName);
    ASSERT_EQ(recreated->tab_count(), 1U);
}

TEST(BrowserWindowTest, GivenRenameSpaceWhenTheNameIsValidThenTheProjectionInputUpdates) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const SpaceId default_space_id = window->active_space_id();

    EXPECT_TRUE(window->RenameSpace(0, "Work"));
    const Space* renamed = window->FindSpace(default_space_id);
    ASSERT_NE(renamed, nullptr);
    EXPECT_EQ(renamed->name(), "Work");

    // The rename-commit seam routes to the active space by index.
    window->OnSpaceRenameCommitted("Personal");
    renamed = window->FindSpace(default_space_id);
    ASSERT_NE(renamed, nullptr);
    EXPECT_EQ(renamed->name(), "Personal");

    // An empty name is rejected and leaves the current name in place.
    EXPECT_FALSE(window->RenameSpace(0, ""));
    renamed = window->FindSpace(default_space_id);
    ASSERT_NE(renamed, nullptr);
    EXPECT_EQ(renamed->name(), "Personal");
}

TEST(BrowserWindowTest, GivenMoveSpaceWhenReorderedThenTheActiveSelectionFollowsItsSpace) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 3U);
    const SpaceId front_space_id = SpaceIdAtIndex(*window, 0);
    const SpaceId middle_space_id = SpaceIdAtIndex(*window, 1);
    const SpaceId last_space_id = SpaceIdAtIndex(*window, 2);

    // Move the front space to the back; the other two shift up.
    EXPECT_TRUE(window->MoveSpace(0, 2));
    EXPECT_EQ(SpaceIdAtIndex(*window, 0), middle_space_id);
    EXPECT_EQ(SpaceIdAtIndex(*window, 1), last_space_id);
    EXPECT_EQ(SpaceIdAtIndex(*window, 2), front_space_id);
    // Ids are never derived from vector position, so lookups still resolve.
    const Space* moved = window->FindSpace(front_space_id);
    ASSERT_NE(moved, nullptr);
    EXPECT_EQ(moved->name(), kDefaultSpaceName);

    // The active selection follows its space rather than the position.
    ASSERT_TRUE(window->SelectSpaceIndex(1));
    const SpaceId active_before = window->active_space_id();
    EXPECT_TRUE(window->MoveSpace(1, 0));
    EXPECT_EQ(window->active_space_id(), active_before);
    EXPECT_EQ(window->active_space_index(), 0U);
    EXPECT_EQ(SpaceIdAtIndex(*window, 1), middle_space_id);
    EXPECT_EQ(SpaceIdAtIndex(*window, 2), front_space_id);

    // The delta-based wrapper moves the active space and rejects edge moves.
    EXPECT_TRUE(window->MoveActiveSpace(1));
    EXPECT_EQ(window->active_space_id(), active_before);
    EXPECT_EQ(window->active_space_index(), 1U);
    EXPECT_FALSE(window->MoveActiveSpace(5));
    EXPECT_FALSE(window->MoveActiveSpace(0));
}

TEST(BrowserWindowTest, GivenNavigationCommandsWhenNoBrowserExistsThenTheyAreToleratedAsNoOps) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const TabId active_tab_before = window->active_tab_id();

    // Back/Forward/Reload dispatch to the tab's browser; headless tabs have
    // none, so the commands must be defined no-ops, not crashes.
    window->ExecuteCommand(BrowserCommand::kBack);
    window->ExecuteCommand(BrowserCommand::kForward);
    window->ExecuteCommand(BrowserCommand::kReload);
    EXPECT_EQ(window->active_tab_id(), active_tab_before);
    EXPECT_FALSE(window->navigation_snapshot().can_go_back);
    EXPECT_FALSE(window->navigation_snapshot().can_go_forward);
    EXPECT_FALSE(window->chrome_snapshot().back_enabled);
    EXPECT_FALSE(window->chrome_snapshot().forward_enabled);
}

TEST(BrowserWindowTest,
     GivenHeadlessWindowOverlaysWhenRequestedThenTheyAreToleratedWithoutAWindow) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    // Overlays attach to the CefWindow; without one these are defined no-ops.
    window->ShowSearchPalette();
    window->ShowCommandPalette();
    window->BeginSpaceRenaming();
    window->OnCommandPaletteDismissed();
    window->OnSearchPaletteDismissed();
    window->OnSpaceRenameCancelled();
    window->ToggleSidebar();
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->chrome_view_tree_snapshot(), ChromeViewTreeNode{});
}

TEST(BrowserWindowTest,
     GivenAMutationWhenTheActiveTabChangesThenTheNavigationObserverFollowsTheNewActiveTab) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    RecordingNavigationObserver observer;
    window->SetNavigationObserver(&observer);
    ASSERT_EQ(observer.snapshots().size(), 1U);

    // Every mutation re-attaches the projection to the (possibly new) active
    // tab, and each attach pushes one snapshot through the observer.
    window->ExecuteCommand(BrowserCommand::kNewTab);
    ASSERT_EQ(observer.snapshots().size(), 2U);
    EXPECT_TRUE(window->SelectActiveSpaceTabIndex(0));
    ASSERT_EQ(observer.snapshots().size(), 3U);
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    ASSERT_EQ(observer.snapshots().size(), 4U);
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(observer.snapshots().size(), 5U);
    EXPECT_TRUE(window->SelectSpaceIndex(0));
    ASSERT_EQ(observer.snapshots().size(), 6U);
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    ASSERT_EQ(observer.snapshots().size(), 7U);

    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_FALSE(window->navigation_snapshot().can_go_back);
}

TEST(BrowserWindowTest,
     GivenTheProjectionInputsWhenCollectionsAreProjectedThenRowsCarryIdsLabelsAndActiveFlags) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 2);
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 2U);
    ASSERT_TRUE(window->SelectSpaceIndex(0));
    ASSERT_EQ(ActiveSpaceTabIds(*window).size(), 3U);
    const std::vector<TabId> tabs = ActiveSpaceTabIds(*window);
    const TabId active_tab = window->active_tab_id();
    EXPECT_EQ(active_tab, tabs[2]);

    // UpdateChromeCollections projects one tab-strip row per tab of the active
    // space: the truncating label input falls back to "Island" while the page
    // title is still empty, and exactly the active tab's row is flagged. The
    // chrome-side rendering of these rows is covered by the chrome contract
    // tests with live views; headless coverage pins the row data itself.
    const Space* active_space = window->FindSpace(window->active_space_id());
    ASSERT_NE(active_space, nullptr);
    std::size_t active_rows = 0;
    for (const Tab& tab : active_space->tabs()) {
        const NavigationSnapshot& snapshot = tab.navigation_state().snapshot();
        EXPECT_TRUE(snapshot.page_title.empty());
        EXPECT_EQ(snapshot.page_title.empty() ? "Island" : snapshot.page_title, "Island");
        if (tab.id() == active_tab) {
            ++active_rows;
        }
    }
    EXPECT_EQ(active_rows, 1U);
    EXPECT_EQ(tabs.size(), 3U);

    // The space switcher projects every space in model order: name, color, and
    // the active flag of the selected index.
    EXPECT_EQ(active_space->name(), kDefaultSpaceName);
    EXPECT_EQ(active_space->color(), kDefaultSpaceColor);
    const Space* other_space = window->FindSpace(SpaceIdAtIndex(*window, 1));
    ASSERT_NE(other_space, nullptr);
    EXPECT_EQ(other_space->name(), "Space 2");
    EXPECT_EQ(other_space->color(), kSecondPaletteColor);
    EXPECT_NE(other_space->color(), active_space->color());
    EXPECT_NE(other_space->id(), active_space->id());
    EXPECT_EQ(window->active_space_index(), 0U);
}

// U6 split view. The headless window records the pairing in the Space model;
// chrome-side pane attachment needs live views and stays with the manual pass.
// Every case here pins exactly the code a real window runs before it reaches
// CEF views.

TEST(BrowserWindowTest, GivenTwoTabsWhenToggleSplitRunsThenTheActivePairIsRecorded) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    const Space& space = ActiveSpace(*window);
    ASSERT_EQ(space.tab_count(), 2U);
    ASSERT_EQ(space.active_tab_index(), 1U);

    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    ASSERT_TRUE(space.split().has_value());
    // The active tab is the first (left) pane; it pairs with its right
    // neighbor by default.
    EXPECT_EQ(space.split()->first, space.tabs()[1].id());
    EXPECT_EQ(space.split()->second, space.tabs()[0].id());

    // Toggling again tears the pair down.
    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    EXPECT_FALSE(space.split().has_value());
}

TEST(BrowserWindowTest, GivenTheLastTabActiveWhenToggleSplitRunsThenTheLeftNeighborPairs) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 2);
    const Space& space = ActiveSpace(*window);
    ASSERT_EQ(space.active_tab_index(), 2U);

    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    ASSERT_TRUE(space.split().has_value());
    EXPECT_EQ(space.split()->first, space.tabs()[2].id());
    EXPECT_EQ(space.split()->second, space.tabs()[1].id());
}

TEST(BrowserWindowTest, GivenASingleTabWhenToggleSplitRunsThenNothingPairs) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const Space& space = ActiveSpace(*window);
    ASSERT_EQ(space.tab_count(), 1U);

    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    EXPECT_FALSE(space.split().has_value());
}

TEST(BrowserWindowTest, GivenTabsFromDifferentSpacesWhenSplitTabsRunsThenItIsRejected) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    const TabId default_space_tab = window->active_tab_id();
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const TabId other_space_tab = window->active_tab_id();
    const Space& active_space = ActiveSpace(*window);
    ASSERT_FALSE(active_space.split().has_value());

    // The other space's tab must be rejected, never silently pulled in.
    EXPECT_FALSE(window->SplitTabs(default_space_tab, other_space_tab));
    EXPECT_FALSE(window->SplitTabs(other_space_tab, default_space_tab));
    EXPECT_FALSE(active_space.split().has_value());
    EXPECT_EQ(window->active_tab_id(), other_space_tab);
}

TEST(BrowserWindowTest, GivenDegeneratePairingsWhenSplitTabsRunsThenTheyAreRejected) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    const Space& space = ActiveSpace(*window);
    const TabId active_id = window->active_tab_id();

    // Same id twice, and unknown ids, are rejected without model changes.
    EXPECT_FALSE(window->SplitTabs(active_id, active_id));
    EXPECT_FALSE(window->SplitTabs(active_id, TabId{9999}));
    EXPECT_FALSE(window->SplitTabs(TabId{9999}, active_id));
    EXPECT_FALSE(space.split().has_value());

    // A real pairing replaces any previous one. AppendTabs selected the second
    // tab, so the other member is the first one.
    const TabId other_id = space.tabs()[0].id();
    EXPECT_TRUE(window->SplitTabs(active_id, other_id));
    ASSERT_TRUE(space.split().has_value());
    EXPECT_EQ(space.split()->first, active_id);
    EXPECT_EQ(space.split()->second, other_id);
    EXPECT_TRUE(window->SplitTabs(other_id, active_id));
    ASSERT_TRUE(space.split().has_value());
    EXPECT_EQ(space.split()->first, other_id);
    EXPECT_EQ(space.split()->second, active_id);
}

TEST(BrowserWindowTest, GivenASplitPairWhenEitherHalfClosesThenTheSurvivorIsFullWidth) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    const Space& space = ActiveSpace(*window);
    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    ASSERT_TRUE(space.split().has_value());
    // The pair is {first=tabs[1] (active), second=tabs[0]}; closing the active
    // first half leaves the second half as the full-width survivor.
    const TabId survivor_id = space.split()->second;

    EXPECT_TRUE(window->CloseActiveSpaceTabIndex(1));
    EXPECT_FALSE(space.split().has_value());
    EXPECT_EQ(window->active_tab_id(), survivor_id);
    EXPECT_EQ(space.tab_count(), 1U);

    // And a fresh split whose first half closes behaves the same.
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId active_id = window->active_tab_id();
    EXPECT_TRUE(window->SplitTabs(survivor_id, active_id));
    ASSERT_TRUE(space.split().has_value());
    EXPECT_TRUE(window->SelectActiveSpaceTabIndex(0));
    EXPECT_TRUE(window->CloseActiveSpaceTabIndex(0));
    EXPECT_FALSE(space.split().has_value());
    EXPECT_EQ(window->active_tab_id(), active_id);
}

TEST(BrowserWindowTest, GivenASplitPairWhenTheSelectionLeavesThePairThenTheSplitClears) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 2);
    const Space& space = ActiveSpace(*window);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    ASSERT_TRUE(space.split().has_value());
    ASSERT_EQ(space.split()->first, space.tabs()[0].id());
    ASSERT_EQ(space.split()->second, space.tabs()[1].id());

    // Selecting the other member keeps the pair.
    EXPECT_TRUE(window->SelectActiveSpaceTabIndex(1));
    EXPECT_TRUE(space.split().has_value());

    // Selecting a third tab tears it down.
    EXPECT_TRUE(window->SelectActiveSpaceTabIndex(2));
    EXPECT_FALSE(space.split().has_value());
}

TEST(BrowserWindowTest, GivenASplitPairWhenANewTabOpensThenTheNewTabIsShownAlone) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    const Space& space = ActiveSpace(*window);
    ASSERT_TRUE(space.split().has_value());

    window->ExecuteCommand(BrowserCommand::kNewTab);

    EXPECT_FALSE(space.split().has_value());
    const auto panes = window->ShownPanesForTest();
    ASSERT_TRUE(panes.has_value());
    EXPECT_EQ(panes->first, window->active_tab_id());
    EXPECT_FALSE(panes->second.has_value());
}

TEST(BrowserWindowTest, GivenSpacesWhenSwitchedThenEachKeepsItsOwnSplitPairing) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    const std::optional<SplitPairing> default_split =
        window->FindSpace(window->active_space_id())->split();
    ASSERT_TRUE(default_split.has_value());

    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const Space& created = ActiveSpace(*window);
    EXPECT_FALSE(created.split().has_value());

    EXPECT_TRUE(window->SelectSpaceIndex(0));
    EXPECT_EQ(window->FindSpace(window->active_space_id())->split(), default_split);
    EXPECT_TRUE(window->SelectSpaceIndex(1));
    EXPECT_FALSE(ActiveSpace(*window).split().has_value());
}

TEST(BrowserWindowTest, GivenUnsplitOrClosingStatesWhenUnsplitRunsThenItReportsAccordingly) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);

    EXPECT_FALSE(window->UnsplitActiveSpace());
    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    const Space& space = ActiveSpace(*window);
    ASSERT_TRUE(space.split().has_value());
    EXPECT_TRUE(window->UnsplitActiveSpace());
    EXPECT_FALSE(space.split().has_value());
    EXPECT_FALSE(window->UnsplitActiveSpace());
}

TEST(BrowserWindowTest, GivenRatiosWhenSetSplitRatioRunsThenTheyClampIntoTheUsableBand) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    EXPECT_DOUBLE_EQ(window->split_ratio(), BrowserChrome::SplitRatioDefault());
    // Out-of-band ratios clamp into the usable band; only closing fails.
    EXPECT_TRUE(window->SetSplitRatio(-1.0));
    EXPECT_DOUBLE_EQ(window->split_ratio(), BrowserChrome::SplitRatioMin());
    EXPECT_TRUE(window->SetSplitRatio(0.6));
    EXPECT_DOUBLE_EQ(window->split_ratio(), 0.6);
    EXPECT_TRUE(window->SetSplitRatio(5.0));
    EXPECT_DOUBLE_EQ(window->split_ratio(), BrowserChrome::SplitRatioMax());

    // The divider commands nudge by SplitRatioStep from the clamped state.
    window->ExecuteCommand(BrowserCommand::kMoveDividerLeft);
    EXPECT_DOUBLE_EQ(window->split_ratio(),
                     BrowserChrome::SplitRatioMax() - BrowserChrome::SplitRatioStep());
    window->ExecuteCommand(BrowserCommand::kMoveDividerRight);
    window->ExecuteCommand(BrowserCommand::kMoveDividerRight);
    EXPECT_DOUBLE_EQ(window->split_ratio(), BrowserChrome::SplitRatioMax());
}

TEST(BrowserWindowTest, GivenTheHeadlessSeamWhenWelcomeAndThemeSeamsRunThenTheyAreInMemoryOnly) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_EQ(window->theme_preference(), ThemePreference::kSystem);

    // No window exists headless, so every welcome seam is a defined no-op that
    // only moves in-memory state; the prefs file is never read or written.
    window->ShowWelcomeFlow();
    window->OnWelcomeThemeChanged(ThemePreference::kDark);
    EXPECT_EQ(window->theme_preference(), ThemePreference::kDark);
    window->OnWelcomeCompleted({});
    window->ShowWelcomeFlow();
    EXPECT_TRUE(window->SetThemePreference(ThemePreference::kLight));
    EXPECT_EQ(window->theme_preference(), ThemePreference::kLight);
    EXPECT_EQ(window->space_count(), 1U);
}

// Regression: the window hosts several CefBrowserViews (tabs, split view, agent
// panel, local pages), which CEF only supports for Alloy style views. The Chrome
// default crashed inside CEF when the app was deactivated (NSWindow resign-key)
// and on quit, so the window and its browser views must never fall back to it.
TEST(BrowserWindowTest, GivenAHeadlessWindowWhenTheRuntimeStyleIsRequestedThenItIsAlloyNotChrome) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_EQ(kIslandRuntimeStyle, CEF_RUNTIME_STYLE_ALLOY);
    EXPECT_EQ(window->GetWindowRuntimeStyle(), CEF_RUNTIME_STYLE_ALLOY);
    EXPECT_EQ(window->GetBrowserRuntimeStyle(), CEF_RUNTIME_STYLE_ALLOY);
}

// Accepts absolute https URLs without whitespace, standing in for
// CefParseURL, which is unavailable headless.
ValidatedAddress AcceptHttps(std::string_view text) {
    if (text.substr(0, 8) != "https://" || text.find(' ') != std::string_view::npos) {
        return {.url = {}, .error = AddressError::kNotAbsolute};
    }
    return {.url = std::string(text), .error = std::nullopt};
}

CefRefPtr<BrowserWindow> MakeWebWindow() {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetAddressValidatorForTest(&AcceptHttps);
    return window;
}

TEST(BrowserWindowTest, GivenAClosedWebTabWhenReopenedThenItReturnsWithItsURLInTheActiveSpace) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->OpenNewTab("https://example.com/a"));
    ASSERT_EQ(ActiveSpaceTabIds(*window).size(), 2U);
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    ASSERT_EQ(ActiveSpaceTabIds(*window).size(), 1U);
    EXPECT_EQ(window->closed_tab_count(), 1U);

    window->ExecuteCommand(BrowserCommand::kReopenClosedTab);
    EXPECT_EQ(ActiveSpaceTabIds(*window).size(), 2U);
    EXPECT_EQ(ActiveSpace(*window).tabs().back().startup_url(), "https://example.com/a");
    EXPECT_EQ(window->active_tab_id(), ActiveSpaceTabIds(*window).back());
    EXPECT_EQ(window->closed_tab_count(), 0U);

    // An empty stack changes nothing.
    window->ExecuteCommand(BrowserCommand::kReopenClosedTab);
    EXPECT_EQ(ActiveSpaceTabIds(*window).size(), 2U);
}

TEST(BrowserWindowTest, GivenMoreThanTwentyClosedTabsThenTheStackKeepsTheNewestTwenty) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 25);
    ASSERT_EQ(ActiveSpaceTabIds(*window).size(), 26U);
    for (int closed = 0; closed < 25; ++closed) {
        window->ExecuteCommand(BrowserCommand::kCloseTab);
    }
    EXPECT_EQ(ActiveSpaceTabIds(*window).size(), 1U);
    EXPECT_EQ(window->closed_tab_count(), 20U);
}

TEST(BrowserWindowTest, GivenSeveralTabsWhenSelectLastTabRunsThenTheLastTabBecomesActive) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 3);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    window->ExecuteCommand(BrowserCommand::kSelectLastTab);
    EXPECT_EQ(window->active_tab_id(), ActiveSpaceTabIds(*window).back());
    // Already on the last tab: still the last tab.
    window->ExecuteCommand(BrowserCommand::kSelectLastTab);
    EXPECT_EQ(window->active_tab_id(), ActiveSpaceTabIds(*window).back());
}

TEST(BrowserWindowTest, GivenTheAlternateTabKeysWhenRunThenTheySelectNextAndPreviousTabs) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 2);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    window->RunKeyAction(KeyAction::kNextTabAlternate);
    EXPECT_EQ(window->active_tab_id(), ActiveSpaceTabIds(*window)[1]);
    window->RunKeyAction(KeyAction::kPreviousTabAlternate);
    EXPECT_EQ(window->active_tab_id(), ActiveSpaceTabIds(*window)[0]);
}

TEST(BrowserWindowTest, GivenSpacesWhenNextAndPreviousSpaceRunThenTheyWrapAround) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->CreateSpace("Work"));
    ASSERT_TRUE(window->CreateSpace("Notes"));
    ASSERT_EQ(window->space_count(), 3U);
    ASSERT_TRUE(window->SelectSpaceIndex(2));

    window->ExecuteCommand(BrowserCommand::kNextSpace);
    EXPECT_EQ(window->active_space_index(), 0U);
    window->ExecuteCommand(BrowserCommand::kPreviousSpace);
    EXPECT_EQ(window->active_space_index(), 2U);
    window->ExecuteCommand(BrowserCommand::kPreviousSpace);
    EXPECT_EQ(window->active_space_index(), 1U);
}

TEST(BrowserWindowTest, GivenASingleSpaceWhenNextSpaceRunsThenNothingChanges) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNextSpace);
    window->ExecuteCommand(BrowserCommand::kPreviousSpace);
    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->active_space_index(), 0U);
}

TEST(BrowserWindowTest, GivenAWebTabWhenCopyTabUrlRunsThenItsURLGoesToTheClipboardWriter) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    std::vector<std::string> copied;
    window->SetClipboardWriterForTest([&copied](std::string_view text) {
        copied.emplace_back(text);
        return true;
    });

    // The startup page has no web URL, so there is nothing to copy.
    window->ExecuteCommand(BrowserCommand::kCopyTabUrl);
    EXPECT_TRUE(copied.empty());

    ASSERT_TRUE(window->OpenNewTab("https://example.com/copy"));
    window->ExecuteCommand(BrowserCommand::kCopyTabUrl);
    ASSERT_EQ(copied.size(), 1U);
    EXPECT_EQ(copied[0], "https://example.com/copy");
}

TEST(BrowserWindowTest, GivenAPastedListWhenSubmittedThenEachAddressGetsATab) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    window->SubmitAddressDraft("https://example.com/one\nhttps://example.com/two\n");
    EXPECT_EQ(ActiveSpace(*window).tab_count(), before + 2U);
}

TEST(BrowserWindowTest, GivenThreeAddressesWhenSubmittedThenTheTabsKeepThePastedOrder) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    window->SubmitAddressDraft(
        "https://example.com/c\nhttps://example.com/a\nhttps://example.com/b");
    const auto& tabs = ActiveSpace(*window).tabs();
    ASSERT_EQ(tabs.size(), before + 3U);
    EXPECT_EQ(tabs[before].startup_url(), "https://example.com/c");
    EXPECT_EQ(tabs[before + 1].startup_url(), "https://example.com/a");
    EXPECT_EQ(tabs[before + 2].startup_url(), "https://example.com/b");
}

TEST(BrowserWindowTest, GivenASiteRuleWhenAListIsSubmittedThenEveryTabOpensWhereItWasPasted) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const SpaceId source = window->active_space_id();
    ASSERT_TRUE(window->CreateSpace("Work"));
    const SpaceId target = window->active_space_id();
    ASSERT_TRUE(window->AlwaysOpenHostInActiveSpace("https://example.test/"));
    ASSERT_TRUE(window->SelectSpaceIndex(0));
    const std::size_t in_source = window->FindSpace(source)->tab_count();
    const std::size_t in_target = window->FindSpace(target)->tab_count();

    window->SubmitAddressDraft("https://example.test/one\nhttps://example.com/two");

    EXPECT_EQ(window->active_space_id(), source);
    EXPECT_EQ(window->FindSpace(source)->tab_count(), in_source + 2U);
    EXPECT_EQ(window->FindSpace(target)->tab_count(), in_target);
}

TEST(BrowserWindowTest, GivenARefusedAddressInAListWhenSubmittedThenNoTabsOpen) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    window->SubmitAddressDraft(
        "https://example.com/one\nhttp://192.168.1.1/\nhttps://example.com/two");
    EXPECT_EQ(ActiveSpace(*window).tab_count(), before);
}

TEST(BrowserWindowTest, GivenAnEditWhenAListIsSubmittedThenTheFieldRests) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->BeginAddressEditing();
    window->SubmitAddressDraft("https://example.com/one\nhttps://example.com/two");
    EXPECT_EQ(window->address_bar_snapshot().mode, AddressBarMode::kResting);
}

TEST(BrowserWindowTest, GivenAnEditWhenTooManyAddressesAreSubmittedThenTheFieldSaysWhy) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->BeginAddressEditing();
    std::string list;
    for (std::size_t index = 0; index < kMaxAddressListLength + 1; ++index) {
        list += "https://example.com/" + std::to_string(index) + "\n";
    }
    window->SubmitAddressDraft(list);
    EXPECT_EQ(window->address_bar_snapshot().validation_error, AddressError::kTooManyAddresses);
}

TEST(BrowserWindowTest, GivenMoreThanFiveAddressesWhenSubmittedThenNothingOpensYet) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    std::string list;
    for (std::size_t index = 0; index < kAddressListConfirmAbove + 1; ++index) {
        list += "https://example.com/" + std::to_string(index) + "\n";
    }
    window->SubmitAddressDraft(list);
    EXPECT_EQ(ActiveSpace(*window).tab_count(), before);
}

TEST(BrowserWindowTest, GivenMoreThanThirtyAddressesWhenSubmittedThenNothingOpens) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    std::string list;
    for (std::size_t index = 0; index < kMaxAddressListLength + 1; ++index) {
        list += "https://example.com/" + std::to_string(index) + "\n";
    }
    window->SubmitAddressDraft(list);
    EXPECT_EQ(ActiveSpace(*window).tab_count(), before);
}

TEST(BrowserWindowTest, GivenTextAmongTheAddressesWhenSubmittedThenNoListOpens) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    window->SubmitAddressDraft("https://example.com/one\nnot an address\nhttps://example.com/two");
    EXPECT_EQ(ActiveSpace(*window).tab_count(), before);
}

TEST(BrowserWindowTest, GivenABareSchemeLineWhenSubmittedThenNoListOpens) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    window->SubmitAddressDraft("https://\nhttps://example.com/two");
    EXPECT_EQ(ActiveSpace(*window).tab_count(), before);
}

TEST(BrowserWindowTest, GivenTrackingParametersWhenCleanCopyIsAskedThenTheyAreLeftOut) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    std::vector<std::string> copied;
    window->SetClipboardWriterForTest([&copied](std::string_view text) {
        copied.emplace_back(text);
        return true;
    });

    ASSERT_TRUE(window->OpenNewTab("https://example.com/copy?utm_source=x&id=7"));
    window->ExecuteCommand(BrowserCommand::kCopyCleanTabUrl);
    ASSERT_EQ(copied.size(), 1U);
    EXPECT_EQ(copied[0], "https://example.com/copy?id=7");
}

TEST(BrowserWindowTest, GivenNoLoadingPageWhenStopLoadingIsAskedThenItIsUnavailable) {
    CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_FALSE(window->CanStopLoading());
    EXPECT_FALSE(window->CanStopLoadingWithEscape());
    // Stop with no browser is a tolerated no-op.
    window->ExecuteCommand(BrowserCommand::kStopLoading);
    EXPECT_FALSE(window->CanStopLoading());
}

TEST(BrowserWindowTest, GivenZoomStepsWhenSteppedThenTheyClampToTheUsableRange) {
    EXPECT_DOUBLE_EQ(SteppedZoomLevel(0.0, 1), 0.5);
    EXPECT_DOUBLE_EQ(SteppedZoomLevel(0.0, -1), -0.5);
    EXPECT_DOUBLE_EQ(SteppedZoomLevel(kZoomLevelMax, 1), kZoomLevelMax);
    EXPECT_DOUBLE_EQ(SteppedZoomLevel(kZoomLevelMin, -3), kZoomLevelMin);
    EXPECT_DOUBLE_EQ(SteppedZoomLevel(8.0, 1), kZoomLevelMax);
}
}  // namespace
}  // namespace island

namespace island {
namespace {

TEST(BrowserWindowTest, GivenTabsWithDifferentBlockedCountsWhenSelectingThenTheIndicatorsFollow) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 1);
    const std::vector<TabId> ids = ActiveSpaceTabIds(*window);
    ASSERT_EQ(ids.size(), 2U);
    for (int i = 0; i < 5; ++i) {
        window->RecordBlockedRequestForTab(ids[0]);
    }
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    EXPECT_TRUE(window->address_indicators().show_shield);
    EXPECT_EQ(window->address_indicators().shield_label, "5");

    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(1));
    EXPECT_FALSE(window->address_indicators().show_shield);

    window->RecordBlockedRequestForTab(ids[0]);
    EXPECT_FALSE(window->address_indicators().show_shield);
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    EXPECT_EQ(window->address_indicators().shield_label, "6");
}

// Favorites: the sidebar projection, virtual favorite tabs and their session record (Task 2 of
// 0.9). Headless windows keep their bookmarks in memory, so no test touches bookmarks.json.
TEST(BrowserWindowTest, GivenGlobalAndSpaceFavoritesThenTheProjectionFollowsTheActiveSpace) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const SpaceId first = window->active_space_id();
    ASSERT_TRUE(window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/").ok());
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const SpaceId second = window->active_space_id();
    ASSERT_TRUE(
        window->AddFavoriteByUrl(FavoriteScope{second.value}, "Docs", "https://docs.test/").ok());
    ASSERT_TRUE(
        window->AddFavoriteByUrl(FavoriteScope{first.value}, "Notes", "https://n.test/").ok());

    SidebarCollectionSnapshot snapshot = window->BuildSidebarCollection();
    ASSERT_EQ(snapshot.global_favorites.size(), 1U);
    EXPECT_EQ(snapshot.global_favorites[0].title, "Mail");
    EXPECT_EQ(snapshot.global_favorites[0].url, "https://mail.test/");
    EXPECT_FALSE(snapshot.global_favorites[0].scope.has_value());
    ASSERT_EQ(snapshot.space_favorites.size(), 1U);
    EXPECT_EQ(snapshot.space_favorites[0].title, "Docs");
    EXPECT_EQ(snapshot.space_favorites[0].scope, FavoriteScope{second.value});
    EXPECT_EQ(snapshot.tabs.size(), ActiveSpaceTabIds(*window).size());

    // Switching spaces changes the scoped list only; the global strip stays put.
    window->SelectSpace(0);
    snapshot = window->BuildSidebarCollection();
    ASSERT_EQ(snapshot.global_favorites.size(), 1U);
    ASSERT_EQ(snapshot.space_favorites.size(), 1U);
    EXPECT_EQ(snapshot.space_favorites[0].title, "Notes");
}

TEST(BrowserWindowTest, GivenAFavoriteSpaceWhenItIsDeletedThenOnlyItsListAndVirtualTabGoAway) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const SpaceId first = window->active_space_id();
    ASSERT_TRUE(window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/").ok());
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const SpaceId second = window->active_space_id();
    const BookmarkResult docs =
        window->AddFavoriteByUrl(FavoriteScope{second.value}, "Docs", "https://docs.test/");
    ASSERT_TRUE(docs.ok());
    ASSERT_TRUE(
        window->AddFavoriteByUrl(FavoriteScope{first.value}, "Notes", "https://n.test/").ok());
    ASSERT_TRUE(window->ActivateFavorite(FavoriteScope{second.value}, docs.id));
    ASSERT_NE(window->FavoriteTabRecordFor(FavoriteTabKey{FavoriteScope{second.value}, docs.id}),
              nullptr);

    window->CloseFavoriteTab();
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
    window->ExecuteCommand(BrowserCommand::kCloseSpace);
    ASSERT_EQ(window->FindSpace(second), nullptr);
    const BookmarkState& state = window->bookmarks().state();
    EXPECT_EQ(state.space_favorite_ids.count(second.value), 0U);
    EXPECT_EQ(state.space_favorite_ids.count(first.value), 1U);
    EXPECT_EQ(state.global_favorite_ids.size(), 1U);
    EXPECT_EQ(window->FavoriteTabRecordFor(FavoriteTabKey{FavoriteScope{second.value}, docs.id}),
              nullptr);
    EXPECT_FALSE(window->displayed_favorite().has_value());
}

TEST(BrowserWindowTest, GivenAFavoriteWhenActivatedThenItsVirtualTabShowsWithoutTouchingTabs) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    AppendTabs(*window, 1);
    const std::vector<TabId> before = ActiveSpaceTabIds(*window);
    const TabId selected = window->active_tab_id();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    // A scoped list of a space that does not exist cannot open either.
    EXPECT_FALSE(window->ActivateFavorite(FavoriteScope{999999}, mail.id));

    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    ASSERT_TRUE(window->displayed_favorite().has_value());
    EXPECT_EQ(*window->displayed_favorite(), (FavoriteTabKey{std::nullopt, mail.id}));
    EXPECT_EQ(ActiveSpaceTabIds(*window), before);
    EXPECT_EQ(window->active_tab_id(), selected);
    const SidebarCollectionSnapshot snapshot = window->BuildSidebarCollection();
    ASSERT_EQ(snapshot.global_favorites.size(), 1U);
    EXPECT_TRUE(snapshot.global_favorites[0].displayed);
    // R15: the selected ordinary tab is the one behind the shown favorite, so it is not accented.
    ASSERT_FALSE(snapshot.tabs.empty());
    for (const TabStripEntrySnapshot& tab : snapshot.tabs) {
        EXPECT_FALSE(tab.behind_favorite && !tab.active);
    }
    EXPECT_TRUE(std::any_of(
        snapshot.tabs.begin(), snapshot.tabs.end(),
        [](const TabStripEntrySnapshot& tab) { return tab.active && tab.behind_favorite; }));

    // Activating again keeps one virtual tab; closing it returns the slot to the ordinary tab.
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    EXPECT_EQ(ActiveSpaceTabIds(*window), before);
    window->CloseFavoriteTab();
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_EQ(window->active_tab_id(), selected);
    EXPECT_FALSE(window->BuildSidebarCollection().global_favorites[0].displayed);
    // Closing clears the R15 flag on the selected tab.
    for (const TabStripEntrySnapshot& tab : window->BuildSidebarCollection().tabs) {
        EXPECT_FALSE(tab.behind_favorite);
    }
    const FavoriteTabRecord* record =
        window->FavoriteTabRecordFor(FavoriteTabKey{std::nullopt, mail.id});
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->last_url, record->reset_url);
    EXPECT_EQ(record->reset_url, "https://mail.test/");
}

TEST(BrowserWindowTest, GivenNoOrdinaryTabWhenAFavoriteActivatesThenItsObserverStaysAttached) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    window->ClearActiveSpaceTabsForTest();
    RecordingNavigationObserver observer;
    window->SetNavigationObserver(&observer);

    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    NavigationState* favorite = window->DisplayedNavigationForTest();
    ASSERT_NE(favorite, nullptr);
    favorite->SetAddress("https://mail.test/inbox");

    ASSERT_FALSE(observer.snapshots().empty());
    EXPECT_EQ(observer.snapshots().back().url, "https://mail.test/inbox");
}

TEST(BrowserWindowTest,
     GivenADisplayedFavoriteWhenSettingsOpensThenTheSettingsTabReplacesItAndTheAddressLeavesIt) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://hidden.test/"));
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    window->DisplayedNavigationForTest()->SetAddress("https://mail.test/inbox");

    // The public snapshot and the observer's initial push describe the favorite, not the tab
    // hidden behind it.
    EXPECT_EQ(window->navigation_snapshot().url, "https://mail.test/inbox");
    RecordingNavigationObserver observer;
    window->SetNavigationObserver(&observer);
    ASSERT_EQ(observer.snapshots().size(), 1U);
    EXPECT_EQ(observer.snapshots()[0].url, "https://mail.test/inbox");
    window->SetNavigationObserver(nullptr);

    // Settings is an ordinary tab: selecting it ends the favorite's display, and neither the
    // favorite's address nor the tab hidden behind it stays in the address field.
    window->SetSettingsPageUrlForTest("data:text/html,settings-document");
    window->OpenSettings();
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_NE(window->address_bar_snapshot().display_text, "https://mail.test/inbox");
    EXPECT_NE(window->address_bar_snapshot().display_text, "https://hidden.test/");
    EXPECT_NE(window->navigation_snapshot().url, "https://mail.test/inbox");
}

TEST(BrowserWindowTest,
     GivenADisplayedFavoriteWhenTheAgentPanelStateIsBuiltThenItNamesTheFavorite) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://hidden.test/"));
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    window->DisplayedNavigationForTest()->SetAddress("https://mail.test/inbox");

    const std::optional<json::Value> state = json::Parse(window->AgentPanelStateJson());
    ASSERT_TRUE(state.has_value());
    const json::Value* context = state->FindMember("context");
    ASSERT_NE(context, nullptr);
    ASSERT_TRUE(context->IsObject());
    EXPECT_EQ(context->StringOr("url", ""), "https://mail.test/inbox");
}

TEST(BrowserWindowTest,
     GivenADisplayedFavoriteWhenTheCurrentPageIsAddedThenTheFavoritesPageIsUsed) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://hidden.test/"));
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    window->DisplayedNavigationForTest()->SetAddress("https://mail.test/inbox");
    window->DisplayedNavigationForTest()->OnTitleChange("Inbox");

    // Whatever the library does with the shown page, the hidden tab's URL never reaches it.
    window->AddCurrentPageToGlobalFavorites();
    for (const FavoriteEntrySnapshot& entry : window->BuildSidebarCollection().global_favorites) {
        EXPECT_EQ(entry.url.find("hidden.test"), std::string::npos) << entry.url;
    }
}

TEST(BrowserWindowTest, GivenADisplayedFavoriteWhenAnOrdinaryTabIsSelectedThenItReturns) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    AppendTabs(*window, 1);
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    ASSERT_TRUE(window->displayed_favorite().has_value());

    // Choosing the tab that is already selected still brings the ordinary page back.
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    EXPECT_FALSE(window->displayed_favorite().has_value());

    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(1));
    EXPECT_FALSE(window->displayed_favorite().has_value());
}

TEST(BrowserWindowTest, GivenADisplayedFavoriteWhenItIsRemovedThenTheSlotReturnsToTheTab) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const TabId selected = window->active_tab_id();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));

    ASSERT_TRUE(window->RemoveFavorite(std::nullopt, mail.id).ok());
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_EQ(window->FavoriteTabRecordFor(FavoriteTabKey{std::nullopt, mail.id}), nullptr);
    EXPECT_EQ(window->active_tab_id(), selected);
    EXPECT_TRUE(window->BuildSidebarCollection().global_favorites.empty());
}

TEST(BrowserWindowTest, GivenAVirtualFavoriteTabWhenSessionIsSavedAndRestoredThenItsRecordReturns) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    const SessionState saved = window->BuildSessionState();
    ASSERT_EQ(saved.favorite_tabs.size(), 1U);
    EXPECT_FALSE(saved.favorite_tabs[0].space_id.has_value());
    EXPECT_EQ(saved.favorite_tabs[0].bookmark_id, mail.id);
    EXPECT_EQ(saved.favorite_tabs[0].reset_url, "https://mail.test/");

    // A fresh window has the same favorite (the same bookmark ID in a new in-memory library).
    const CefRefPtr<BrowserWindow> restored = MakeWebWindow();
    const BookmarkResult again =
        restored->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_EQ(again.id, mail.id);
    ASSERT_TRUE(restored->RestoreSessionStateForTest(saved));
    const FavoriteTabRecord* record =
        restored->FavoriteTabRecordFor(FavoriteTabKey{std::nullopt, mail.id});
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->reset_url, "https://mail.test/");
    EXPECT_EQ(record->last_url, "https://mail.test/");
    // The display itself is not persisted: the restored window shows its ordinary tab.
    EXPECT_FALSE(restored->displayed_favorite().has_value());
}

TEST(BrowserWindowTest, GivenAFavoriteScopedToAnotherLiveSpaceThenItOpensOnlyAfterSwitchingBack) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const SpaceId first = window->active_space_id();
    const BookmarkResult notes =
        window->AddFavoriteByUrl(FavoriteScope{first.value}, "Notes", "https://n.test/");
    ASSERT_TRUE(notes.ok());
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_NE(window->active_space_id(), first);
    ASSERT_NE(window->FindSpace(first), nullptr);

    // The first space is alive, but its list is not the one the sidebar shows here.
    EXPECT_FALSE(window->ActivateFavorite(FavoriteScope{first.value}, notes.id));
    EXPECT_FALSE(window->displayed_favorite().has_value());

    window->SelectSpace(0);
    ASSERT_EQ(window->active_space_id(), first);
    ASSERT_TRUE(window->ActivateFavorite(FavoriteScope{first.value}, notes.id));
    EXPECT_TRUE(window->displayed_favorite().has_value());
}

TEST(BrowserWindowTest, GivenAShownFavoriteThenCloseTabClosesOnlyTheVirtualTab) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    AppendTabs(*window, 1);
    const std::vector<TabId> before = ActiveSpaceTabIds(*window);
    const TabId ordinary = window->active_tab_id();
    EXPECT_EQ(window->shown_tab_id(), std::optional<TabId>(ordinary));
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));

    // The person sees the favorite, so the shown tab is its virtual tab, not the ordinary one.
    ASSERT_TRUE(window->shown_tab_id().has_value());
    EXPECT_NE(*window->shown_tab_id(), ordinary);

    window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_EQ(window->shown_tab_id(), std::optional<TabId>(ordinary));
    EXPECT_EQ(window->active_tab_id(), ordinary);
    EXPECT_EQ(ActiveSpaceTabIds(*window), before);
    // The favorite stays in the sidebar, and its record returns to the favorite URL.
    const FavoriteTabRecord* record =
        window->FavoriteTabRecordFor(FavoriteTabKey{std::nullopt, mail.id});
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->last_url, record->reset_url);
    EXPECT_EQ(window->BuildSidebarCollection().global_favorites.size(), 1U);
}

TEST(BrowserWindowTest, GivenAShownFavoriteWhenItsSpaceIsChosenAgainThenTheOrdinaryTabReturns) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const TabId ordinary = window->active_tab_id();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    ASSERT_TRUE(window->displayed_favorite().has_value());

    window->SelectSpace(0);
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_EQ(window->shown_tab_id(), std::optional<TabId>(ordinary));
}

// A favicon image without the CEF runtime: CefImage::CreateImage() needs an initialized CEF.
namespace {
class StubFavicon final : public CefImage {
  public:
    bool IsEmpty() override { return false; }
    bool IsSame(CefRefPtr<CefImage> that) override { return that.get() == this; }
    bool AddBitmap(float, int, int, cef_color_type_t, cef_alpha_type_t, const void*,
                   size_t) override {
        return false;
    }
    bool AddPNG(float, const void*, size_t) override { return false; }
    bool AddJPEG(float, const void*, size_t) override { return false; }
    size_t GetWidth() override { return 16; }
    size_t GetHeight() override { return 16; }
    bool HasRepresentation(float) override { return false; }
    bool RemoveRepresentation(float) override { return false; }
    bool GetRepresentationInfo(float, float&, int&, int&) override { return false; }
    CefRefPtr<CefBinaryValue> GetAsBitmap(float, cef_color_type_t, cef_alpha_type_t, int&,
                                          int&) override {
        return nullptr;
    }
    CefRefPtr<CefBinaryValue> GetAsPNG(float, bool, int&, int&) override { return nullptr; }
    CefRefPtr<CefBinaryValue> GetAsJPEG(float, int, int&, int&) override { return nullptr; }

  private:
    IMPLEMENT_REFCOUNTING(StubFavicon);
};
}  // namespace

TEST(BrowserWindowTest, GivenAShownFavoriteWhenItsIconArrivesThenTheSidebarProjectsIt) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    const std::optional<TabId> virtual_tab = window->shown_tab_id();
    ASSERT_TRUE(virtual_tab.has_value());

    // The download resolves through the virtual tab (it is in no space), then the sidebar shows it.
    CefRefPtr<CefImage> image = new StubFavicon();
    window->CompleteFaviconDownloadForTest(*virtual_tab, "https://mail.test/icon.png", image);
    const SidebarCollectionSnapshot snapshot = window->BuildSidebarCollection();
    ASSERT_EQ(snapshot.global_favorites.size(), 1U);
    EXPECT_NE(snapshot.global_favorites[0].favicon.get(), nullptr);
}

TEST(BrowserWindowTest,
     GivenAFavoriteWhenActivatedThenTheAddressFieldShowsItsUrlThroughAFailedLoad) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://example.net/"));
    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());

    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    EXPECT_EQ(window->navigation_snapshot().url, "https://mail.test/");
    EXPECT_EQ(window->address_bar_snapshot().display_text, "https://mail.test/");

    // A failed load reports no address of its own; the field keeps the favorite's URL.
    NavigationState* shown = window->DisplayedNavigationForTest();
    ASSERT_NE(shown, nullptr);
    shown->OnLoadError(-105);
    EXPECT_EQ(window->address_bar_snapshot().display_text, "https://mail.test/");

    // The hidden ordinary tab navigating meanwhile does not reach the field.
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://example.org/"));
    EXPECT_EQ(window->address_bar_snapshot().display_text, "https://mail.test/");

    window->CloseFavoriteTab();
    EXPECT_EQ(window->address_bar_snapshot().display_text, "https://example.org/");
}

TEST(BrowserWindowTest, GivenAShownFavoriteThenFocusAndBadgeFollowTheVirtualTab) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const TabId selected = window->active_tab_id();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    const std::optional<TabId> shown = window->shown_tab_id();
    ASSERT_TRUE(shown.has_value());
    ASSERT_NE(*shown, selected);

    // FocusBrowserView must reach the virtual tab's view, never the hidden selected tab's.
    EXPECT_EQ(window->FocusTargetTabIdForTest(), shown);

    window->RecordBlockedRequestForTab(*shown);
    window->RecordBlockedRequestForTab(*shown);
    EXPECT_TRUE(window->address_indicators().show_shield);
    EXPECT_EQ(window->address_indicators().shield_label, "2");

    window->CloseFavoriteTab();
    EXPECT_EQ(window->FocusTargetTabIdForTest(), std::optional<TabId>(selected));
    EXPECT_FALSE(window->address_indicators().show_shield);
}

TEST(BrowserWindowTest, GivenAFailedBookmarkMutationThenItIsRetryableUntilDismissedOrSucceeds) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    // A missing item fails the same way every time, so its status is shown without Retry.
    const BookmarkResult failed = window->RemoveFavorite(std::nullopt, 999);
    ASSERT_FALSE(failed.ok());
    std::optional<BookmarkStatusSnapshot> status = window->BuildSidebarCollection().bookmark_status;
    ASSERT_TRUE(status.has_value());
    EXPECT_EQ(status->text, failed.message);
    EXPECT_FALSE(status->retryable);
    EXPECT_FALSE(window->RetryLastBookmarkMutation().ok());
    EXPECT_TRUE(window->BuildSidebarCollection().bookmark_status.has_value());

    window->DismissBookmarkStatus();
    EXPECT_FALSE(window->BuildSidebarCollection().bookmark_status.has_value());

    // A later successful mutation clears a status it does not own.
    ASSERT_FALSE(window->RemoveFavorite(std::nullopt, 999).ok());
    ASSERT_TRUE(window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/").ok());
    EXPECT_FALSE(window->BuildSidebarCollection().bookmark_status.has_value());
}

TEST(BrowserWindowTest, GivenCurrentWebPageWhenFavoriteTogglesThenScopesUseOneCanonicalBookmark) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://Example.test/path"));

    ASSERT_TRUE(window->ToggleGlobalFavoriteForCurrentPage().ok());
    const std::optional<std::uint64_t> id =
        window->bookmarks().FindBookmarkByUrl("https://example.test/path");
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(window->bookmarks().state().global_favorite_ids, (std::vector<std::uint64_t>{*id}));
    ASSERT_TRUE(window->ToggleSpaceFavoriteForCurrentPage().ok());
    ASSERT_EQ(window->BuildSidebarCollection().space_favorites.size(), 1U);

    ASSERT_TRUE(window->ToggleGlobalFavoriteForCurrentPage().ok());
    EXPECT_TRUE(window->bookmarks().state().global_favorite_ids.empty());
    ASSERT_TRUE(window->ToggleSpaceFavoriteForCurrentPage().ok());
    EXPECT_TRUE(window->BuildSidebarCollection().space_favorites.empty());
}

TEST(BrowserWindowTest, GivenALocalPageWhenFavoriteToggleRunsThenItDoesNotAddABookmark) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    const BookmarkResult result = window->ToggleGlobalFavoriteForCurrentPage();

    EXPECT_FALSE(result.ok());
    EXPECT_TRUE(window->bookmarks().state().bookmarks.empty());
}

std::optional<PaletteCommandEntry> FindCommand(const std::vector<PaletteCommandEntry>& commands,
                                               std::string_view id) {
    const auto found =
        std::find_if(commands.begin(), commands.end(),
                     [id](const PaletteCommandEntry& command) { return command.id == id; });
    return found == commands.end() ? std::nullopt : std::optional<PaletteCommandEntry>(*found);
}

BookmarkCommandState BookmarkStateFor(std::string space_name, bool page_bookmarkable) {
    return BookmarkCommandState{.space_name = std::move(space_name),
                                .page_bookmarkable = page_bookmarkable};
}

std::vector<std::uint64_t> GlobalFavorites(const BrowserWindow& window) {
    return window.bookmarks().state().global_favorite_ids;
}

std::vector<std::uint64_t> SpaceFavoriteIds(const BrowserWindow& window, SpaceId space) {
    const auto& lists = window.bookmarks().state().space_favorite_ids;
    const auto found = lists.find(space.value);
    return found == lists.end() ? std::vector<std::uint64_t>{} : found->second;
}

TEST(BrowserWindowTest, GivenBookmarkPaletteCommandsThenTheyIncludeLibraryActionsAndScopeLabels) {
    BookmarkCommandState state = BookmarkStateFor("Work", /*page_bookmarkable=*/true);
    state.global_position = 0;
    state.global_count = 1;
    const std::vector<PaletteCommandEntry> commands = BrowserWindow::PaletteCommands(state);

    const std::optional<PaletteCommandEntry> open = FindCommand(commands, "open_bookmarks");
    ASSERT_TRUE(open.has_value());
    EXPECT_EQ(open->title, "Open Bookmarks");
    ASSERT_TRUE(FindCommand(commands, "add_bookmark").has_value());
    const auto global = FindCommand(commands, "toggle_global_favorite");
    ASSERT_TRUE(global.has_value());
    EXPECT_EQ(global->title, "Remove global favorite");
    const auto space = FindCommand(commands, "toggle_space_favorite");
    ASSERT_TRUE(space.has_value());
    EXPECT_EQ(space->title, "Add Work favorite");
    EXPECT_TRUE(FindCommand(commands, "new_bookmark_folder").has_value());
    EXPECT_TRUE(FindCommand(commands, "import_bookmarks").has_value());
    // The "show all" promise was dropped: nothing here opens a view it cannot focus.
    EXPECT_FALSE(FindCommand(commands, "show_global_favorites").has_value());
    // Every bookmark command is in the Bookmarks group, not the general Commands group.
    for (const PaletteCommandEntry& command : commands) {
        if (command.id == "open_history" || command.id == "sleep_inactive_tabs" ||
            command.id == "agent_tasks" || command.id == "summarize_page" ||
            command.id == "ask_about_page" || command.id == "collect_from_tabs" ||
            command.id == "print_page" || command.id == "save_pdf" || command.id == "rename_tab" ||
            command.id == "downloads" || command.id == "copy_clean_url" ||
            command.id == std::string(kChangeSpaceIconCommandId)) {
            EXPECT_FALSE(command.bookmark_group) << command.id;
        } else {
            EXPECT_TRUE(command.bookmark_group) << command.id;
        }
    }
}

TEST(BrowserWindowTest, GivenAPageThatCannotBeBookmarkedThenThePageRowsAreLeftOut) {
    const std::vector<PaletteCommandEntry> commands =
        BrowserWindow::PaletteCommands(BookmarkStateFor("Work", /*page_bookmarkable=*/false));

    EXPECT_FALSE(FindCommand(commands, "add_bookmark").has_value());
    EXPECT_FALSE(FindCommand(commands, "toggle_global_favorite").has_value());
    EXPECT_FALSE(FindCommand(commands, "toggle_space_favorite").has_value());
    // The library commands do not depend on the page.
    EXPECT_TRUE(FindCommand(commands, "open_bookmarks").has_value());
    EXPECT_TRUE(FindCommand(commands, "new_bookmark_folder").has_value());
}

TEST(BrowserWindowTest, GivenAFavoriteNotAtAnEndThenOnlyTheMoveRowsThatCanRunAreListed) {
    BookmarkCommandState state = BookmarkStateFor("Work", /*page_bookmarkable=*/true);
    state.global_position = 0;
    state.global_count = 3;
    state.space_position = 1;
    state.space_count = 2;
    const std::vector<PaletteCommandEntry> middle = BrowserWindow::PaletteCommands(state);
    EXPECT_FALSE(FindCommand(middle, "move_global_favorite_left").has_value());
    EXPECT_TRUE(FindCommand(middle, "move_global_favorite_right").has_value());
    EXPECT_TRUE(FindCommand(middle, "move_space_favorite_up").has_value());
    EXPECT_FALSE(FindCommand(middle, "move_space_favorite_down").has_value());
    ASSERT_TRUE(FindCommand(middle, "move_space_favorite_up").has_value());
    EXPECT_EQ(FindCommand(middle, "move_space_favorite_up")->title, "Move Work favorite up");

    // A page that is not a favorite has no reorder rows at all.
    const std::vector<PaletteCommandEntry> none =
        BrowserWindow::PaletteCommands(BookmarkStateFor("Work", /*page_bookmarkable=*/true));
    EXPECT_FALSE(FindCommand(none, "move_global_favorite_right").has_value());
    EXPECT_FALSE(FindCommand(none, "move_space_favorite_up").has_value());
}

TEST(BrowserWindowTest, GivenTheDisplayedFavoriteWhenBookmarkCommandsRunThenTheyActOnThatPage) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    // The ordinary tab stays on its own page while a favorite's virtual tab is displayed.
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://ordinary.test/"));
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));

    // Add bookmark finds the displayed page's bookmark, not the hidden ordinary tab.
    window->RunPaletteCommand("add_bookmark");
    EXPECT_FALSE(window->bookmarks().FindBookmarkByUrl("https://ordinary.test/").has_value());
    EXPECT_EQ(window->bookmarks().FindBookmarkByUrl("https://mail.test/"), mail.id);

    // The state the palette shows describes the displayed page too.
    const BookmarkCommandState state = window->CurrentBookmarkCommandState();
    EXPECT_TRUE(state.page_bookmarkable);
    EXPECT_TRUE(state.global_favorite());
    EXPECT_FALSE(state.space_favorite());

    // Removing the displayed favorite drops its virtual tab; the slot returns to the ordinary tab.
    window->RunPaletteCommand("toggle_global_favorite");
    EXPECT_TRUE(GlobalFavorites(*window).empty());
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_FALSE(window->bookmarks().FindBookmarkByUrl("https://ordinary.test/").has_value());
}

TEST(BrowserWindowTest, GivenALocalPageOnScreenWhenBookmarkCommandRunsThenTheStatusSaysWhy) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://ordinary.test/"));
    window->ToggleInternalPageForSwapTest(LocalPageKind::kBookmarks);

    EXPECT_FALSE(window->CurrentBookmarkCommandState().page_bookmarkable);
    const BookmarkResult result = window->ToggleGlobalFavoriteForCurrentPage();
    EXPECT_FALSE(result.ok());
    EXPECT_TRUE(window->bookmarks().state().bookmarks.empty());
    const std::optional<BookmarkStatusSnapshot> status =
        window->BuildSidebarCollection().bookmark_status;
    ASSERT_TRUE(status.has_value());
    EXPECT_EQ(status->text, "Only web pages can be favorites.");
    EXPECT_FALSE(status->retryable);
}

TEST(BrowserWindowTest, GivenAFavoriteWhenMovedThenTheListOrderChangesAndTheEndsRefuse) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult first = window->AddFavoriteByUrl(std::nullopt, "A", "https://a.test/");
    const BookmarkResult second = window->AddFavoriteByUrl(std::nullopt, "B", "https://b.test/");
    ASSERT_TRUE(first.ok());
    ASSERT_TRUE(second.ok());
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, second.id));
    ASSERT_EQ(GlobalFavorites(*window), (std::vector<std::uint64_t>{first.id, second.id}));

    window->RunPaletteCommand("move_global_favorite_left");
    EXPECT_EQ(GlobalFavorites(*window), (std::vector<std::uint64_t>{second.id, first.id}));
    // B is now at the front, so a second left move is refused and reported.
    window->RunPaletteCommand("move_global_favorite_left");
    EXPECT_EQ(GlobalFavorites(*window), (std::vector<std::uint64_t>{second.id, first.id}));
    const std::optional<BookmarkStatusSnapshot> status =
        window->BuildSidebarCollection().bookmark_status;
    ASSERT_TRUE(status.has_value());
    EXPECT_EQ(status->text, "This favorite is already at that end.");
}

TEST(BrowserWindowTest, GivenAMoveThenTheStatusAnnouncesTheNewPlaceUntilDismissed) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult first = window->AddFavoriteByUrl(std::nullopt, "A", "https://a.test/");
    const BookmarkResult second = window->AddFavoriteByUrl(std::nullopt, "B", "https://b.test/");
    ASSERT_TRUE(first.ok());
    ASSERT_TRUE(second.ok());
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, second.id));

    window->RunPaletteCommand("move_global_favorite_left");
    std::optional<BookmarkStatusSnapshot> status = window->BuildSidebarCollection().bookmark_status;
    ASSERT_TRUE(status.has_value());
    EXPECT_TRUE(status->ok);
    EXPECT_FALSE(status->retryable);
    EXPECT_EQ(status->text, "Moved b.test to position 1 of 2");

    window->DismissFailedBookmarkStatus();
    EXPECT_FALSE(window->BuildSidebarCollection().bookmark_status.has_value());
}

TEST(BrowserWindowTest, GivenAFailedFavoriteWhenThePageChangesThenRetryActsOnTheFailedPage) {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "island_bookmark_retry_page_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "bookmarks.json.tmp");
    BookmarkStore library(dir / "bookmarks.json");
    static_cast<void>(library.Load());

    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://a.test/"));
    window->RunPaletteCommand("toggle_global_favorite");
    ASSERT_TRUE(window->BuildSidebarCollection().bookmark_status->retryable);

    // The person goes to another page before pressing Retry; the retry still favorites A.
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://b.test/"));
    std::filesystem::remove_all(dir / "bookmarks.json.tmp");
    EXPECT_TRUE(window->RetryLastBookmarkMutation().ok());

    EXPECT_TRUE(window->bookmarks().FindBookmarkByUrl("https://a.test/").has_value());
    EXPECT_FALSE(window->bookmarks().FindBookmarkByUrl("https://b.test/").has_value());
    EXPECT_EQ(GlobalFavorites(*window).size(), 1U);
    std::filesystem::remove_all(dir);
}

TEST(BrowserWindowTest, GivenAFailedRemovalThenRetryRepeatsTheRemovalNotTheOppositeChange) {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "island_bookmark_retry_direction_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    BookmarkStore library(dir / "bookmarks.json");
    static_cast<void>(library.Load());
    ASSERT_TRUE(library.AddFavoriteByUrl(std::nullopt, "A", "https://a.test/").ok());

    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://a.test/"));
    ASSERT_EQ(GlobalFavorites(*window).size(), 1U);

    // The removal cannot be saved, so it fails and offers Retry.
    std::filesystem::create_directories(dir / "bookmarks.json.tmp");
    window->RunPaletteCommand("toggle_global_favorite");
    ASSERT_TRUE(window->BuildSidebarCollection().bookmark_status->retryable);

    std::filesystem::remove_all(dir / "bookmarks.json.tmp");
    EXPECT_TRUE(window->RetryLastBookmarkMutation().ok());
    EXPECT_TRUE(GlobalFavorites(*window).empty());
    std::filesystem::remove_all(dir);
}

TEST(BrowserWindowTest, GivenEachBookmarkPaletteCommandWhenRunThenItRunsItsAction) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://ordinary.test/"));
    const SpaceId space = window->active_space_id();

    window->RunPaletteCommand("add_bookmark");
    const std::optional<std::uint64_t> id =
        window->bookmarks().FindBookmarkByUrl("https://ordinary.test/");
    ASSERT_TRUE(id.has_value());

    window->RunPaletteCommand("toggle_global_favorite");
    EXPECT_EQ(GlobalFavorites(*window), (std::vector<std::uint64_t>{*id}));
    window->RunPaletteCommand("toggle_global_favorite");
    EXPECT_TRUE(GlobalFavorites(*window).empty());

    window->RunPaletteCommand("toggle_space_favorite");
    EXPECT_EQ(SpaceFavoriteIds(*window, space), (std::vector<std::uint64_t>{*id}));
    window->RunPaletteCommand("toggle_space_favorite");
    EXPECT_TRUE(SpaceFavoriteIds(*window, space).empty());

    window->RunPaletteCommand("new_bookmark_folder");
    const BookmarkState& state = window->bookmarks().state();
    EXPECT_TRUE(
        std::any_of(state.folders.begin(), state.folders.end(),
                    [](const BookmarkFolder& folder) { return folder.name == "New folder"; }));

    // A headless window has no chrome to show the Bookmarks page in, so opening it is a no-op
    // here; the page itself is checked by the captures. Neither command touches the library.
    const std::size_t folders = window->bookmarks().state().folders.size();
    window->RunPaletteCommand("open_bookmarks");
    window->RunPaletteCommand("import_bookmarks");
    EXPECT_EQ(window->bookmarks().state().folders.size(), folders);
}

TEST(BrowserWindowTest, GivenTwoBookmarksThenThePaletteRowsKeepTheLibraryFolderOrder) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    static_cast<void>(window->AddFavoriteByUrl(std::nullopt, "Second", "https://second.test/"));
    static_cast<void>(window->AddFavoriteByUrl(std::nullopt, "First", "https://first.test/"));

    const std::vector<PaletteBookmarkEntry> rows = window->PaletteBookmarkEntries();
    const std::vector<FlatBookmark> flat = window->bookmarks().Flattened();
    ASSERT_EQ(rows.size(), 2U);
    ASSERT_EQ(flat.size(), 2U);
    for (std::size_t index = 0; index < rows.size(); ++index) {
        EXPECT_EQ(rows[index].title, flat[index].title);
        EXPECT_EQ(rows[index].folder_path, flat[index].folder_name);
        EXPECT_NE(rows[index].id, 0U);
    }
}

TEST(BrowserWindowTest, GivenAFavoriteInTwoListsThenItIsOneRowLabelledWithEachListOnce) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    const std::string space_name = ActiveSpace(*window).name();
    ASSERT_TRUE(window
                    ->AddFavoriteByUrl(FavoriteScope{window->active_space_id().value}, "Mail",
                                       "https://mail.test/")
                    .ok());
    // A list of a space that no longer exists is kept in the library but not presented.
    ASSERT_TRUE(window->AddFavoriteByUrl(FavoriteScope{999999}, "Mail", "https://mail.test/").ok());

    const std::vector<PaletteBookmarkEntry> rows = window->PaletteBookmarkEntries();
    ASSERT_EQ(rows.size(), 1U);
    EXPECT_EQ(rows[0].scope_label, "Global, " + space_name);
}

TEST(BrowserWindowTest, GivenABookmarkTheAllowListRejectsThenThePaletteLeavesTheTabUnchanged) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://ordinary.test/"));
    const BookmarkResult plain =
        window->AddFavoriteByUrl(std::nullopt, "Plain", "http://plain.test/");
    ASSERT_TRUE(plain.ok());

    // The selected bookmark still goes through the one validator, which rejects it.
    int validations = 0;
    window->SetAddressValidatorForTest([&validations](std::string_view text) {
        ++validations;
        return AcceptHttps(text);
    });
    window->OpenPaletteBookmarkForTest(window->PaletteBookmarkEntries().front());

    EXPECT_EQ(validations, 1);
    EXPECT_EQ(window->spaces()[0].tabs()[0].navigation_state().snapshot().url,
              "https://ordinary.test/");
}

TEST(BrowserWindowTest, APaletteBookmarkIsSubmittedWhileTheAddressFieldIsAtRest) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_EQ(window->address_bar_snapshot().mode, AddressBarMode::kResting);
    PaletteBookmarkEntry bookmark;
    bookmark.url = "https://saved.test/";

    window->OpenPaletteBookmarkForTest(bookmark);

    EXPECT_EQ(window->address_bar_snapshot().display_text, "https://saved.test/");
    EXPECT_EQ(window->address_bar_snapshot().mode, AddressBarMode::kResting);
}

TEST(BrowserWindowTest, GivenAFailedWriteThenItIsRetryableUntilTheLibraryCanBeSaved) {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "island_bookmark_write_retry_test";
    std::filesystem::remove_all(dir);
    // A directory where the atomic write's temporary file goes makes every save fail.
    std::filesystem::create_directories(dir / "bookmarks.json.tmp");
    BookmarkStore library(dir / "bookmarks.json");
    static_cast<void>(library.Load());

    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    const BookmarkResult failed =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_EQ(failed.error, BookmarkError::kFileWriteError);
    std::optional<BookmarkStatusSnapshot> status = window->BuildSidebarCollection().bookmark_status;
    ASSERT_TRUE(status.has_value());
    EXPECT_TRUE(status->retryable);

    EXPECT_FALSE(window->RetryLastBookmarkMutation().ok());
    EXPECT_TRUE(window->BuildSidebarCollection().bookmark_status->retryable);

    // Once the library can be written, the retry saves the favorite and clears the status.
    std::filesystem::remove_all(dir / "bookmarks.json.tmp");
    EXPECT_TRUE(window->RetryLastBookmarkMutation().ok());
    EXPECT_FALSE(window->BuildSidebarCollection().bookmark_status.has_value());
    EXPECT_EQ(window->BuildSidebarCollection().global_favorites.size(), 1U);
    std::filesystem::remove_all(dir);
}

TEST(BrowserWindowTest, GivenALibraryWithAHighSpaceKeyThenNewSpaceIdsStayAboveIt) {
    // The counter only goes up, so the key is past whatever this process has already handed out.
    const std::uint64_t key = NextSpaceId().value + 1000;
    BookmarkStore library;
    ASSERT_TRUE(library.AddFavoriteByUrl(FavoriteScope{key}, "Docs", "https://docs.test/").ok());
    ASSERT_TRUE(library.AddFavoriteByUrl(FavoriteScope{key + 1}, "Gone", "https://g.test/").ok());

    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    EXPECT_GT(NextSpaceId().value, key);
    const SessionState saved = window->BuildSessionState();
    ASSERT_TRUE(window->RestoreSessionStateForTest(saved));
    EXPECT_GT(NextSpaceId().value, key);
}

TEST(BrowserWindowTest, GivenAScopedListOfAnAbsentSpaceThenItIsKeptButNotProjected) {
    const std::uint64_t absent = NextSpaceId().value + 1000;
    BookmarkStore library;
    const BookmarkResult docs =
        library.AddFavoriteByUrl(FavoriteScope{absent}, "Docs", "https://docs.test/");
    ASSERT_TRUE(docs.ok());

    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    // The library keeps the list, but no space is shown with it.
    EXPECT_EQ(window->bookmarks().state().space_favorite_ids.count(absent), 1U);
    EXPECT_EQ(window->FindSpace(SpaceId{absent}), nullptr);
    const SidebarCollectionSnapshot snapshot = window->BuildSidebarCollection();
    EXPECT_TRUE(snapshot.space_favorites.empty());
    EXPECT_TRUE(snapshot.global_favorites.empty());
    EXPECT_FALSE(window->ActivateFavorite(FavoriteScope{absent}, docs.id));
}

// Favorite virtual tabs under sleep, split, invalid URLs, Peek, ownership and removal failures.

TabSleepInput SleepInputFor(const BrowserWindow& window, TabId id) {
    for (const TabSleepInput& input : window.SleepInputsForTest()) {
        if (input.id == id) {
            return input;
        }
    }
    ADD_FAILURE() << "no sleep input for tab " << id.value;
    return {};
}

TEST(BrowserWindowTest, GivenARenamedTabThenTheNameStaysUntilItIsCleared) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const TabId id = window->active_tab_id();

    window->ExecuteCommand(BrowserCommand::kRenameTab);
    ASSERT_EQ(window->renaming_tab_for_test(), id);
    EXPECT_FALSE(window->CanStopLoadingWithEscape());  // Escape belongs to the name field
    window->OnTabRenameFinished("  Standup\nnotes ", /*refocus_page=*/false);
    EXPECT_EQ(window->renaming_tab_for_test(), std::nullopt);
    EXPECT_EQ(ActiveSpace(*window).tabs()[0].ShownName(), "Standup notes");

    window->ExecuteCommand(BrowserCommand::kRenameTab);
    window->OnTabRenameFinished(std::nullopt, /*refocus_page=*/false);  // Escape
    EXPECT_EQ(ActiveSpace(*window).tabs()[0].custom_title(), "Standup notes");

    window->ExecuteCommand(BrowserCommand::kRenameTab);
    window->OnTabRenameFinished("", /*refocus_page=*/false);
    EXPECT_EQ(ActiveSpace(*window).tabs()[0].custom_title(), "");

    // Leaving the page's own title as it is does not freeze it.
    window->ExecuteCommand(BrowserCommand::kRenameTab);
    window->OnTabRenameFinished(ActiveSpace(*window).tabs()[0].DisplayTitle(),
                                /*refocus_page=*/false);
    EXPECT_EQ(ActiveSpace(*window).tabs()[0].custom_title(), "");
}

TEST(BrowserWindowTest, GivenARenameWhenItsTabStopsBeingShownThenItEndsAndKeepsWhatWasTyped) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    AppendTabs(*window, 2);
    const TabId renamed = window->active_tab_id();
    const auto name_of = [&window](TabId id) {
        for (const Tab& tab : ActiveSpace(*window).tabs()) {
            if (tab.id() == id) return tab.custom_title();
        }
        return std::string("no such tab");
    };

    window->ExecuteCommand(BrowserCommand::kRenameTab);
    window->OnTabRenameEdited("Typed");
    window->ExecuteCommand(BrowserCommand::kNextTab);
    EXPECT_EQ(window->renaming_tab_for_test(), std::nullopt);
    EXPECT_EQ(name_of(renamed), "Typed");

    window->ExecuteCommand(BrowserCommand::kRenameTab);
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_EQ(window->renaming_tab_for_test(), std::nullopt);

    window->ExecuteCommand(BrowserCommand::kRenameTab);
    ASSERT_TRUE(window->renaming_tab_for_test().has_value());
    ASSERT_TRUE(window->CreateSpace("Other"));
    EXPECT_EQ(window->renaming_tab_for_test(), std::nullopt);
}

TEST(BrowserWindowTest, GivenAnUntouchedNameFieldThenTheTabKeepsFollowingItsPage) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const auto title = [&window](const std::string& text) {
        window->DisplayedNavigationForTest()->OnTitleChange(text);
    };
    const std::string long_title(100, 'a');
    for (const std::string& start : {long_title, std::string("two  spaces")}) {
        title(start);
        window->ExecuteCommand(BrowserCommand::kRenameTab);
        window->OnTabRenameFinished(start.substr(0, 80), /*refocus_page=*/false);
        EXPECT_EQ(ActiveSpace(*window).tabs()[0].custom_title(), "") << start;
    }

    title("Inbox");
    window->ExecuteCommand(BrowserCommand::kRenameTab);
    title("(1) Inbox");
    window->OnTabRenameFinished("Inbox", /*refocus_page=*/false);
    EXPECT_EQ(ActiveSpace(*window).tabs()[0].custom_title(), "");
}

TEST(BrowserWindowTest, GivenARenameWhenTheAddressIsEditedThenTheSidebarStaysOpenForIt) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->DisableUiTaskPostingForTest();
    window->SetSidebarExpanded(false);

    window->ExecuteCommand(BrowserCommand::kRenameTab);
    ASSERT_TRUE(window->sidebar_expanded());
    window->BeginAddressEditing();
    window->OnTabRenameFinished(std::nullopt, /*refocus_page=*/false);  // the field lost focus
    EXPECT_TRUE(window->sidebar_expanded());

    window->CancelAddressEditing();
    window->FinishTransientSidebarCollapseForTest();
    EXPECT_FALSE(window->sidebar_expanded());
}

TEST(BrowserWindowTest, GivenAnEndedAddressEditWhenARenameStartsThenTheSidebarClosesAfterIt) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->DisableUiTaskPostingForTest();
    window->SetSidebarExpanded(false);

    window->BeginAddressEditing();
    window->ExecuteCommand(BrowserCommand::kRenameTab);
    window->CancelAddressEditing();
    window->FinishTransientSidebarCollapseForTest();  // the edit's delayed close
    EXPECT_TRUE(window->sidebar_expanded());
    EXPECT_TRUE(window->renaming_tab_for_test().has_value());

    window->OnTabRenameFinished(std::nullopt, /*refocus_page=*/false);
    EXPECT_FALSE(window->sidebar_expanded());
}

TEST(BrowserWindowTest, GivenASplitWhenAFavoriteIsShownThenItFillsOnlyTheFocusedPane) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    AppendTabs(*window, 1);
    const std::vector<TabId> tabs = ActiveSpaceTabIds(*window);
    ASSERT_EQ(tabs.size(), 2U);
    const TabId first = tabs[0];
    const TabId second = tabs[1];
    ASSERT_TRUE(window->SplitTabs(first, second));
    window->SelectTab(0);  // the focused pane is the first one
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());

    std::optional<BrowserWindow::ShownPanes> panes = window->ShownPanesForTest();
    ASSERT_TRUE(panes.has_value());
    EXPECT_EQ(panes->first, first);
    ASSERT_TRUE(panes->second.has_value());
    EXPECT_EQ(*panes->second, second);

    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    ASSERT_TRUE(window->shown_tab_id().has_value());
    const TabId shown = *window->shown_tab_id();
    panes = window->ShownPanesForTest();
    ASSERT_TRUE(panes.has_value());
    EXPECT_EQ(panes->first, shown);     // the focused pane shows the favorite
    EXPECT_EQ(*panes->second, second);  // the other pane keeps its ordinary tab

    // Selecting the other pane's tab ends the display; activating there moves the favorite.
    window->SelectTab(1);
    EXPECT_FALSE(window->displayed_favorite().has_value());
    panes = window->ShownPanesForTest();
    ASSERT_TRUE(panes.has_value());
    EXPECT_EQ(panes->first, first);
    EXPECT_EQ(*panes->second, second);

    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    EXPECT_EQ(window->shown_tab_id(), std::optional<TabId>(shown));
    panes = window->ShownPanesForTest();
    ASSERT_TRUE(panes.has_value());
    EXPECT_EQ(panes->first, first);  // never in both panes
    EXPECT_EQ(*panes->second, shown);

    // Cmd+W resets the favorite and returns only its pane; the split and both tabs stay.
    const std::vector<TabId> before_close = ActiveSpaceTabIds(*window);
    window->ExecuteCommand(BrowserCommand::kCloseTab);
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_EQ(ActiveSpaceTabIds(*window), before_close);
    panes = window->ShownPanesForTest();
    ASSERT_TRUE(panes.has_value());
    EXPECT_EQ(panes->first, first);
    EXPECT_EQ(*panes->second, second);
}

TEST(BrowserWindowTest, GivenAShownFavoriteWhenSleepRunsThenItIsNotEligibleButAHiddenOneSleeps) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    ASSERT_TRUE(window->shown_tab_id().has_value());
    const TabId virtual_tab = *window->shown_tab_id();

    EXPECT_TRUE(SleepInputFor(*window, virtual_tab).active);
    EXPECT_FALSE(window->SleepTab(virtual_tab));
    EXPECT_FALSE(SleepInputFor(*window, virtual_tab).sleeping);

    // Choosing the ordinary tab hides the favorite; now the virtual tab follows the sleep policy.
    window->SelectTab(0);
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_FALSE(SleepInputFor(*window, virtual_tab).active);
    EXPECT_TRUE(window->SleepTab(virtual_tab));
    EXPECT_TRUE(SleepInputFor(*window, virtual_tab).sleeping);
    // Sleep releases the browser but keeps the session record and the last URL.
    ASSERT_NE(window->FavoriteTabRecordFor(FavoriteTabKey{std::nullopt, mail.id}), nullptr);
    EXPECT_EQ(window->TabStartupUrlForTest(virtual_tab), "https://mail.test/");

    // Activation after sleep reuses the same virtual tab, which restores from its last URL.
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    EXPECT_EQ(window->shown_tab_id(), std::optional<TabId>(virtual_tab));
    EXPECT_EQ(window->TabStartupUrlForTest(virtual_tab), "https://mail.test/");
}

ValidatedAddress AcceptHttpsExceptBadTest(std::string_view text) {
    if (text.find("bad.test") != std::string_view::npos) {
        return {.url = {}, .error = AddressError::kNotAbsolute};
    }
    return AcceptHttps(text);
}

TEST(BrowserWindowTest, GivenAFavoriteWithAnInvalidStoredUrlWhenActivatedThenItResetsAndOpens) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    SessionState state = window->BuildSessionState();
    state.favorite_tabs.push_back(FavoriteTabState{.space_id = std::nullopt,
                                                   .bookmark_id = mail.id,
                                                   .reset_url = "https://mail.test/",
                                                   .last_url = "not a url"});
    ASSERT_TRUE(window->RestoreSessionStateForTest(state));

    // The stored last URL does not validate, so the record goes back to the favorite URL and the
    // favorite opens there. A favorite that could never open again would be lost to the person.
    const FavoriteTabKey key{std::nullopt, mail.id};
    EXPECT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    EXPECT_EQ(window->displayed_favorite(), std::optional<FavoriteTabKey>(key));
    ASSERT_TRUE(window->shown_tab_id().has_value());
    EXPECT_EQ(window->TabStartupUrlForTest(*window->shown_tab_id()), "https://mail.test/");
    const FavoriteTabRecord* record = window->FavoriteTabRecordFor(key);
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->last_url, "https://mail.test/");
    EXPECT_FALSE(window->BuildSidebarCollection().bookmark_status.has_value());
}

TEST(BrowserWindowTest, GivenAFavoriteWithAnInvalidBookmarkUrlWhenActivatedThenItIsANoOp) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult bad = window->AddFavoriteByUrl(std::nullopt, "Bad", "https://bad.test/");
    ASSERT_TRUE(bad.ok());
    window->SetAddressValidatorForTest(&AcceptHttpsExceptBadTest);
    const FavoriteTabKey key{std::nullopt, bad.id};

    EXPECT_FALSE(window->ActivateFavorite(std::nullopt, bad.id));
    EXPECT_FALSE(window->displayed_favorite().has_value());
    // Nothing is created: no record and no virtual tab. The person is told, without a retry.
    EXPECT_EQ(window->FavoriteTabRecordFor(key), nullptr);
    const std::optional<BookmarkStatusSnapshot> status =
        window->BuildSidebarCollection().bookmark_status;
    ASSERT_TRUE(status.has_value());
    EXPECT_FALSE(status->text.empty());
    EXPECT_FALSE(status->retryable);
}

TEST(BrowserWindowTest, GivenAPendingRetryWhenAnInvalidFavoriteIsActivatedThenTheRetryIsKept) {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "island_favorite_activation_keeps_retry_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    BookmarkStore library(dir / "bookmarks.json");
    static_cast<void>(library.Load());
    const BookmarkResult mail =
        library.AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    const BookmarkResult bad = library.AddFavoriteByUrl(std::nullopt, "Bad", "https://bad.test/");
    ASSERT_TRUE(mail.ok());
    ASSERT_TRUE(bad.ok());
    // A directory where the atomic write's temporary file goes makes the next save fail.
    std::filesystem::create_directories(dir / "bookmarks.json.tmp");

    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    window->SetAddressValidatorForTest(&AcceptHttpsExceptBadTest);
    const BookmarkResult failed = window->RemoveFavorite(std::nullopt, mail.id);
    ASSERT_EQ(failed.error, BookmarkError::kFileWriteError);
    ASSERT_TRUE(window->BuildSidebarCollection().bookmark_status.has_value());
    ASSERT_TRUE(window->BuildSidebarCollection().bookmark_status->retryable);

    // An activation failure is not a library write: the pending Retry must survive it.
    EXPECT_FALSE(window->ActivateFavorite(std::nullopt, bad.id));
    const std::optional<BookmarkStatusSnapshot> status =
        window->BuildSidebarCollection().bookmark_status;
    ASSERT_TRUE(status.has_value());
    EXPECT_TRUE(status->retryable);

    std::filesystem::remove_all(dir);
}

TEST(BrowserWindowTest, GivenAFavoriteWhenPeekedThenItsUrlOpensWithoutTouchingItsVirtualTab) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    const BookmarkResult docs =
        window->AddFavoriteByUrl(std::nullopt, "Docs", "https://docs.test/");
    ASSERT_TRUE(mail.ok());
    ASSERT_TRUE(docs.ok());
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, docs.id));
    const FavoriteTabKey shown{std::nullopt, docs.id};
    const std::optional<TabId> shown_id = window->shown_tab_id();
    const FavoriteTabRecord before = *window->FavoriteTabRecordFor(shown);

    EXPECT_EQ(window->FavoritePeekUrl(std::nullopt, mail.id),
              std::optional<std::string>("https://mail.test/"));
    EXPECT_FALSE(window->FavoritePeekUrl(FavoriteScope{999999}, mail.id).has_value());
    EXPECT_FALSE(window->FavoritePeekUrl(std::nullopt, 999999).has_value());
    // Peek is its own card: the displayed favorite, its tab and its record are unchanged, and the
    // peeked favorite gets no virtual tab of its own.
    EXPECT_EQ(window->displayed_favorite(), std::optional<FavoriteTabKey>(shown));
    EXPECT_EQ(window->shown_tab_id(), shown_id);
    EXPECT_EQ(*window->FavoriteTabRecordFor(shown), before);
    EXPECT_EQ(window->FavoriteTabRecordFor(FavoriteTabKey{std::nullopt, mail.id}), nullptr);
}

TEST(BrowserWindowTest, GivenAShownFavoriteThenItIsThePersonsTabNotTheAgentsOne) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->CreateSpace("Agent", /*opened_by_agent=*/true));
    const TabId agent_tab = window->active_tab_id();
    ASSERT_TRUE(window->AgentOwnsTab(agent_tab));

    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    ASSERT_TRUE(window->shown_tab_id().has_value());
    EXPECT_FALSE(window->AgentOwnsTab(*window->shown_tab_id()));
    // The agent's ordinary tab, hidden behind the favorite, keeps its ownership.
    EXPECT_TRUE(window->AgentOwnsTab(agent_tab));
}

TEST(BrowserWindowTest, GivenAShownFavoriteWhenItsBookmarkIsDeletedThenEveryVirtualTabOfItGoes) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const TabId ordinary = window->active_tab_id();
    const SpaceId space = window->active_space_id();
    const BookmarkResult mail =
        window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    // The same page in the space list is the same bookmark, so it has two virtual tabs.
    const BookmarkResult scoped =
        window->AddFavoriteByUrl(FavoriteScope{space.value}, "Mail", "https://mail.test/");
    ASSERT_EQ(scoped.id, mail.id);
    ASSERT_TRUE(window->ActivateFavorite(FavoriteScope{space.value}, mail.id));
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    const FavoriteTabKey global_key{std::nullopt, mail.id};
    const FavoriteTabKey space_key{FavoriteScope{space.value}, mail.id};
    ASSERT_NE(window->FavoriteTabRecordFor(space_key), nullptr);

    ASSERT_TRUE(window->DeleteBookmark(mail.id).ok());
    EXPECT_EQ(window->FavoriteTabRecordFor(global_key), nullptr);
    EXPECT_EQ(window->FavoriteTabRecordFor(space_key), nullptr);
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_EQ(window->shown_tab_id(), std::optional<TabId>(ordinary));
    EXPECT_TRUE(window->BuildSidebarCollection().global_favorites.empty());
    EXPECT_TRUE(window->BuildSidebarCollection().space_favorites.empty());
}

TEST(BrowserWindowTest, GivenAShownFavoriteWhenItsRemovalFailsThenItStaysShownAndRetryable) {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "island_favorite_remove_retry_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    BookmarkStore library(dir / "bookmarks.json");
    static_cast<void>(library.Load());
    const BookmarkResult mail =
        library.AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/");
    ASSERT_TRUE(mail.ok());
    // A directory where the atomic write's temporary file goes makes the next save fail.
    std::filesystem::create_directories(dir / "bookmarks.json.tmp");

    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->ReplaceBookmarkLibraryForTest(std::move(library));
    ASSERT_TRUE(window->ActivateFavorite(std::nullopt, mail.id));
    const FavoriteTabKey key{std::nullopt, mail.id};
    const std::optional<TabId> shown = window->shown_tab_id();

    const BookmarkResult failed = window->RemoveFavorite(std::nullopt, mail.id);
    EXPECT_EQ(failed.error, BookmarkError::kFileWriteError);
    // The rollback keeps the favorite, its displayed tab and its record.
    EXPECT_EQ(window->displayed_favorite(), std::optional<FavoriteTabKey>(key));
    EXPECT_EQ(window->shown_tab_id(), shown);
    EXPECT_NE(window->FavoriteTabRecordFor(key), nullptr);
    ASSERT_TRUE(window->BuildSidebarCollection().bookmark_status.has_value());
    EXPECT_TRUE(window->BuildSidebarCollection().bookmark_status->retryable);

    std::filesystem::remove_all(dir / "bookmarks.json.tmp");
    EXPECT_TRUE(window->RetryLastBookmarkMutation().ok());
    EXPECT_FALSE(window->displayed_favorite().has_value());
    EXPECT_EQ(window->FavoriteTabRecordFor(key), nullptr);
    EXPECT_TRUE(window->BuildSidebarCollection().global_favorites.empty());
    std::filesystem::remove_all(dir);
}

TEST(BrowserWindowTest, GivenASpaceMenuFlagLeftOverWhenTheCommandPaletteOpensThenItsRowsRun) {
    // Regression (OF-C): the menu's mode flag outlived the menu, so a normal palette submit was
    // read as a menu row and dropped. Opening the palette now clears the flag first.
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId first_tab = window->active_tab_id();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    ASSERT_NE(window->active_tab_id(), first_tab);

    window->SetSpaceMenuOpenForTest(true);
    window->ShowCommandPalette();
    PaletteSelection selection;
    selection.kind = PaletteEntryKind::kTab;
    selection.tab.id = first_tab;
    window->OnCommandPaletteSubmitted(selection, "");

    EXPECT_EQ(window->active_tab_id(), first_tab);
}

TEST(BrowserWindowTest, GivenASpaceMenuOpenWhenAnOrdinarySelectionIsSubmittedThenItFailsClosed) {
    // While the menu is up, only its rows act: a tab row or a typed address is swallowed.
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId first_tab = window->active_tab_id();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    const TabId second_tab = window->active_tab_id();

    window->SetSpaceMenuOpenForTest(true);
    PaletteSelection selection;
    selection.kind = PaletteEntryKind::kTab;
    selection.tab.id = first_tab;
    window->OnCommandPaletteSubmitted(selection, "");
    EXPECT_EQ(window->active_tab_id(), second_tab);

    window->SetSpaceMenuOpenForTest(true);
    window->OnCommandPaletteSubmitted(PaletteSelection{}, "https://example.com/");
    EXPECT_EQ(window->active_tab_id(), second_tab);
}

TEST(BrowserWindowTest, GivenTheActiveSpaceSegmentWhenClickedThenItsMenuOpensNotAnotherSpace) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 2U);
    ASSERT_EQ(window->active_space_index(), 1U);
    const std::size_t shows_before = window->SpaceMenuShowsForTest();

    window->ShowSpaceMenu(0);
    EXPECT_EQ(window->SpaceMenuShowsForTest(), shows_before);
    EXPECT_EQ(window->active_space_index(), 1U);

    window->ShowSpaceMenu(1);
    EXPECT_EQ(window->SpaceMenuShowsForTest(), shows_before + 1);
}

TEST(BrowserWindowTest, GivenASpaceMenuColourWhenChosenThenTheHeadlessSessionIsNotSaved) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const std::size_t saves_before = window->SessionSaveRequestsForTest();
    const SpaceMenuColorChoice& red = kSpaceMenuColorChoices[3];
    ASSERT_EQ(red.name, "Red");

    window->RunSpaceMenuCommand(
        SpaceMenuCommand{.action = SpaceMenuAction::kSetColor, .hex = std::string(red.hex)});

    const Space* space = window->FindSpace(window->active_space_id());
    ASSERT_NE(space, nullptr);
    EXPECT_EQ(space->color(), red.color);
    EXPECT_EQ(window->SessionSaveRequestsForTest(), saves_before);
}

TEST(BrowserWindowTest, NewTabAndPeekRouteWhileLinkAndAgentTabsStayInTheirSpace) {
    const auto window = MakeWebWindow();
    const SpaceId source = window->active_space_id();
    ASSERT_TRUE(window->CreateSpace("Work"));
    const SpaceId target = window->active_space_id();
    ASSERT_TRUE(window->AlwaysOpenHostInActiveSpace("https://example.test/"));
    ASSERT_TRUE(window->SelectSpaceIndex(0));

    ASSERT_TRUE(window->OpenLinkTab("https://example.test/link"));
    EXPECT_EQ(window->active_space_id(), source);
    ASSERT_TRUE(window->OpenNewTab("https://example.test/agent", /*route=*/false));
    EXPECT_EQ(window->active_space_id(), source);
    const auto source_count = window->FindSpace(source)->tab_count();

    ASSERT_TRUE(window->OpenNewTab("https://example.test/routed"));
    EXPECT_EQ(window->active_space_id(), target);
    EXPECT_EQ(window->FindSpace(target)->tabs().back().startup_url(),
              "https://example.test/routed");
    EXPECT_EQ(window->FindSpace(source)->tab_count(), source_count);
    ASSERT_TRUE(window->SelectSpaceIndex(0));
    window->OnPeekOpenAsTab("https://example.test/peek");
    EXPECT_EQ(window->active_space_id(), target);
    EXPECT_EQ(window->FindSpace(target)->tabs().back().startup_url(), "https://example.test/peek");

    const auto saved = window->BuildSessionState();
    ASSERT_EQ(saved.spaces[1].routes, (std::vector<std::string>{"example.test"}));
    ASSERT_TRUE(window->StopRoutingHost("example.test"));
    EXPECT_TRUE(window->BuildSessionState().spaces[1].routes.empty());
}

TEST(BrowserWindowTest, ResetSpaceWebDataRotatesKeyAndTombstonesOld) {
    const island::testing::ScopedDataHome home;
    const auto window = BrowserWindow::CreatePersistingForTest(
        "data:text/html,Island", SessionStore::DefaultSessionFilePath());
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    const auto old_key = window->spaces()[0].web_data_key();
    const auto old_path = window->spaces()[0].web_data_path();
    const auto other_key = window->spaces()[1].web_data_key();
    const auto marks = window->SessionDirtyMarksForTest();
    ASSERT_TRUE(window->ResetSpaceWebData(0));
    EXPECT_TRUE(IsValidWebDataKey(window->spaces()[0].web_data_key()));
    EXPECT_NE(window->spaces()[0].web_data_key(), old_key);
    EXPECT_EQ(window->spaces()[1].web_data_key(), other_key);
    EXPECT_TRUE(std::filesystem::exists(old_path / ".island-delete"));
    EXPECT_GT(window->SessionDirtyMarksForTest(), marks);
}

TEST(BrowserWindowTest, RestoredSpaceWithoutKeyGetsOneAndMarksDirty) {
    const island::testing::ScopedDataHome home;
    const auto path = SessionStore::DefaultSessionFilePath();
    const auto initial = MakeWindow();
    ASSERT_EQ(SessionStore::Save(path, initial->BuildSessionState()), SessionError::kNone);
    const auto restored = BrowserWindow::CreatePersistingForTest("data:text/html,Island", path);
    const Space& space = restored->spaces().front();
    EXPECT_TRUE(IsValidWebDataKey(space.web_data_key()));
    EXPECT_TRUE(std::filesystem::is_directory(space.web_data_path()));
    EXPECT_GT(restored->SessionDirtyMarksForTest(), 0U);
    EXPECT_TRUE(initial->spaces().front().web_data_path().empty());
}

TEST(BrowserWindowTest, SweepSkippedAfterSessionLoadError) {
    const island::testing::ScopedDataHome home;
    const auto path = SessionStore::DefaultSessionFilePath();
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << "{not json";
    const auto root = path.parent_path() / "scratch-web";
    const auto key = NewWebDataKey();
    ASSERT_TRUE(WriteWebDataTombstone(root, key));
    island::testing::ScopedDataHome::SetEnv("ISLAND_DEV_CACHE_DIR", root.string());
    const auto window = BrowserWindow::CreatePersistingForTest("data:text/html,Island", path);
    EXPECT_TRUE(std::filesystem::exists(SpaceWebDataPath(root, key) / ".island-delete"));
    EXPECT_NE(window->spaces().front().web_data_key(), key);
}

TEST(BrowserWindowTest, SpaceIconChangeInSmokeShapeWritesNoSession) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->SetSpaceIcon(0, "briefcase"));
    EXPECT_EQ(window->SessionSaveRequestsForTest(), 0U);
    EXPECT_EQ(window->SessionDirtyMarksForTest(), 0U);
}

TEST(BrowserWindowTest, SessionChangesDebounceAndReloadFromTheInjectedPath) {
    const island::testing::ScopedDataHome home;
    const auto path = SessionStore::DefaultSessionFilePath().parent_path() / "custom.json";
    const auto window = BrowserWindow::CreatePersistingForTest("data:text/html,Island", path);
    window->AdvanceSessionSaveClockForTest(std::chrono::milliseconds(0));

    const auto expect_dirty = [&window](auto change) {
        const auto before = window->SessionDirtyMarksForTest();
        change();
        EXPECT_GT(window->SessionDirtyMarksForTest(), before);
    };
    expect_dirty([&] { window->ExecuteCommand(BrowserCommand::kNewTab); });
    expect_dirty([&] { window->ExecuteCommand(BrowserCommand::kCloseTab); });
    expect_dirty([&] { ASSERT_TRUE(window->RenameSpace(0, "Research")); });
    expect_dirty([&] { window->ExecuteCommand(BrowserCommand::kNewSpace); });
    expect_dirty([&] { ASSERT_TRUE(window->SetSpaceIcon(0, "briefcase")); });

    window->AdvanceSessionSaveClockForTest(std::chrono::milliseconds(1999));
    EXPECT_EQ(window->SessionSaveRequestsForTest(), 0U);
    window->AdvanceSessionSaveClockForTest(std::chrono::milliseconds(1));
    ASSERT_EQ(window->SessionSaveRequestsForTest(), 1U);
    window->AdvanceSessionSaveClockForTest(std::chrono::seconds(10));
    EXPECT_EQ(window->SessionSaveRequestsForTest(), 1U);
    EXPECT_FALSE(std::filesystem::exists(SessionStore::DefaultSessionFilePath()));

    const auto restored = BrowserWindow::CreatePersistingForTest("data:text/html,Island", path);
    ASSERT_EQ(restored->space_count(), 2U);
    EXPECT_EQ(restored->spaces()[0].name(), "Research");
    EXPECT_EQ(restored->spaces()[0].icon_id(), "briefcase");
}

TEST(BrowserWindowTest, CorruptSessionPreservedAsInvalidBakBeforeFirstSave) {
    const island::testing::ScopedDataHome home;
    const auto path = SessionStore::DefaultSessionFilePath();
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << "{not json";
    const auto window = BrowserWindow::CreatePersistingForTest("data:text/html,Island", path);
    ASSERT_TRUE(window->RenameSpace(0, "Fresh"));
    window->AdvanceSessionSaveClockForTest(std::chrono::seconds(2));

    auto backup_path = path;
    backup_path += ".invalid.bak";
    std::ifstream backup(backup_path, std::ios::binary);
    ASSERT_TRUE(backup.is_open());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(backup), {}), "{not json");
    const auto loaded = SessionStore::Load(path);
    ASSERT_EQ(loaded.error, SessionError::kNone);
    ASSERT_EQ(loaded.state.spaces.size(), 1U);
    EXPECT_EQ(loaded.state.spaces[0].name, "Fresh");
}

TEST(BrowserWindowTest, GivenOneSpaceWhenTheMenuDeletesItThenTheSameSpaceStays) {
    // Closing the last space would replace it with a fresh default space (new id, no name), so
    // the menu must not offer or run that: the space and its name survive.
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    ASSERT_TRUE(window->RenameSpace(0, "Work"));
    const SpaceId before = window->active_space_id();

    window->RunSpaceMenuCommand(SpaceMenuCommand{.action = SpaceMenuAction::kDeleteSpace});

    EXPECT_EQ(window->space_count(), 1U);
    EXPECT_EQ(window->active_space_id(), before);
    EXPECT_EQ(window->FindSpace(before)->name(), "Work");
}

TEST(BrowserWindowTest, GivenTwoSpacesWhenTheMenuDeletesTheActiveOneThenItIsRemoved) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->SetDeleteSpaceConfirmationForTest([](std::string_view) { return true; });
    window->ExecuteCommand(BrowserCommand::kNewSpace);
    ASSERT_EQ(window->space_count(), 2U);

    window->RunSpaceMenuCommand(SpaceMenuCommand{.action = SpaceMenuAction::kDeleteSpace});

    EXPECT_EQ(window->space_count(), 1U);
}

TEST(BrowserWindowTest, GivenAFullscreenPageWhenACommandNeedsTheChromeThenFullscreenEnds) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->EnterPageFullscreen(window->active_tab_id());

    window->ExecuteCommand(BrowserCommand::kZoomIn);
    EXPECT_TRUE(window->page_fullscreen_tab().has_value());

    window->ExecuteCommand(BrowserCommand::kNewTab);
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
}

TEST(BrowserWindowTest, GivenAFullscreenPageThenEscapeIsTakenForItUnlessSomethingIsAbove) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    EXPECT_FALSE(window->EscapeLeavesPageFullscreen());
    window->EnterPageFullscreen(window->active_tab_id());
    EXPECT_TRUE(window->EscapeLeavesPageFullscreen());
    window->OnPageWindowTransition(/*window_fullscreen=*/true);
    EXPECT_FALSE(window->EscapeLeavesPageFullscreen());
}

TEST(BrowserWindowTest, GivenTheFindBarOverAFullscreenPageThenTheFirstEscapeClosesOnlyIt) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->EnterPageFullscreen(window->active_tab_id());
    window->ExecuteCommand(BrowserCommand::kFindInPage);
    ASSERT_TRUE(window->find_bar_open());

    window->RunEscapeShortcut();
    EXPECT_FALSE(window->find_bar_open());
    EXPECT_TRUE(window->page_fullscreen_tab().has_value());
    window->RunEscapeShortcut();
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
}

TEST(BrowserWindowTest, GivenAFullscreenPageWhenAnotherTabIsSelectedThenFullscreenEnds) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->EnterPageFullscreen(window->active_tab_id());

    ASSERT_TRUE(window->SelectActiveSpaceTabIndex(0));
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
}

TEST(BrowserWindowTest, GivenAHiddenTabWhenItsPageAsksForFullscreenThenItIsRefused) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const TabId first = window->active_tab_id();
    window->ExecuteCommand(BrowserCommand::kNewTab);

    EXPECT_FALSE(window->MayEnterPageFullscreen(first));
    EXPECT_TRUE(window->MayEnterPageFullscreen(window->active_tab_id()));
}

TEST(BrowserWindowTest, GivenAWaitingAgentCardWhenThePageAsksForFullscreenThenItIsRefused) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ShowConfirmation({.id = "c1"}, [](agent::ConfirmationAnswer) {});
    ASSERT_TRUE(window->HasPendingConfirmation());

    EXPECT_FALSE(window->MayEnterPageFullscreen(window->active_tab_id()));
}

TEST(BrowserWindowTest, GivenTheAgentJustUsedThePageWhenItAsksForFullscreenThenItIsRefused) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->NoteAgentPageCall(window->active_tab_id());
    EXPECT_FALSE(window->MayEnterPageFullscreen(window->active_tab_id()));

    window->AdvanceConfirmationClockForTest(std::chrono::seconds(6));
    EXPECT_TRUE(window->MayEnterPageFullscreen(window->active_tab_id()));
}

TEST(BrowserWindowTest, GivenAFullscreenPageWhenEscapeIsPressedThenFullscreenEndsOnEveryRoute) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->EnterPageFullscreen(window->active_tab_id());
    // Enabled although nothing is loading, so the menu and accelerator routes reach it.
    EXPECT_TRUE(window->CanStopLoadingWithEscape());
    window->RunEscapeShortcut();
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());

    window->EnterPageFullscreen(window->active_tab_id());
    CefKeyEvent escape;
    escape.type = KEYEVENT_RAWKEYDOWN;
    escape.windows_key_code = 0x1B;
    EXPECT_TRUE(window->OnPreKeyEvent(nullptr, escape, {}, nullptr));
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
}

TEST(BrowserWindowTest, GivenEscapeBeforeThePageIsFullscreenThenItsRequestIsRefusedOnEveryRoute) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    const TabId tab = window->active_tab_id();
    CefKeyEvent escape;
    escape.type = KEYEVENT_RAWKEYDOWN;
    escape.windows_key_code = 0x1B;

    EXPECT_FALSE(window->OnPreKeyEvent(nullptr, escape, {}, nullptr));
    EXPECT_FALSE(window->MayEnterPageFullscreen(tab));
    window->AdvanceConfirmationClockForTest(std::chrono::seconds(1));
    EXPECT_TRUE(window->MayEnterPageFullscreen(tab));

    window->RunEscapeShortcut();
    EXPECT_FALSE(window->MayEnterPageFullscreen(tab));
}

TEST(BrowserWindowTest, GivenAFullscreenPageWhenTheAgentAsksThePersonThenFullscreenEnds) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->EnterPageFullscreen(window->active_tab_id());

    window->ShowConfirmation({.id = "c1"}, [](agent::ConfirmationAnswer) {});
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
}

TEST(BrowserWindowTest, GivenAFullscreenPageWhenSplitViewIsToggledThenFullscreenEnds) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->ExecuteCommand(BrowserCommand::kNewTab);
    window->EnterPageFullscreen(window->active_tab_id());

    window->ExecuteCommand(BrowserCommand::kToggleSplit);
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
}

TEST(BrowserWindowTest, GivenTheExpandedConversationThenPageFullscreenEndsAndIsRefused) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    window->EnterPageFullscreen(window->active_tab_id());

    window->SetFullAgent(true);
    EXPECT_FALSE(window->page_fullscreen_tab().has_value());
    EXPECT_FALSE(window->MayEnterPageFullscreen(window->active_tab_id()));

    window->SetFullAgent(false);
    EXPECT_TRUE(window->MayEnterPageFullscreen(window->active_tab_id()));
}

TEST(BrowserWindowTest, GivenAPeekWhenItsPageDownloadsThenTheWindowSavesTheFile) {
    // Alloy style cancels a download that no handler takes, so the card must have one.
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    EXPECT_EQ(window->PeekDownloadHandler().get(), window->GetDownloadHandler().get());
    EXPECT_NE(window->PeekDownloadHandler().get(), nullptr);
}

TEST(BrowserWindowTest, GivenATabThatBecameAudibleWhenNoElementPlaysThenItStaysAwake) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 2);
    const TabId first = window->SleepInputsForTest()[0].id;
    const TabId second = window->SleepInputsForTest()[1].id;

    window->FinishSoundCheck(first, true);  // a video element: the sleep probe covers it
    EXPECT_FALSE(SleepInputFor(*window, first).playing_audio);

    window->FinishSoundCheck(first, false);          // a script or a frame
    window->FinishSoundCheck(second, std::nullopt);  // the page did not answer
    EXPECT_TRUE(SleepInputFor(*window, first).playing_audio);
    EXPECT_TRUE(SleepInputFor(*window, second).playing_audio);
}

TEST(BrowserWindowTest, GivenAudibleAndMutedTabsThenMuteOthersAndCloseKeepTheStateRight) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 3);
    const auto id = [&](std::size_t index) { return window->SleepInputsForTest()[index].id; };
    const auto indicator = [&](std::size_t index) {
        return window->BuildSidebarCollection().tabs[index].sound;
    };
    window->SelectTab(0);
    window->OnTabAudible(id(0));
    window->OnTabAudible(id(1));
    EXPECT_EQ(indicator(1), TabSoundIndicator::kPlaying);

    window->ExecuteCommand(BrowserCommand::kMuteOtherTabs);
    EXPECT_EQ(indicator(0), TabSoundIndicator::kPlaying);  // the tab on screen
    EXPECT_EQ(indicator(1), TabSoundIndicator::kMuted);
    EXPECT_EQ(indicator(2), TabSoundIndicator::kNone);  // silent tabs are left alone

    window->ExecuteCommand(BrowserCommand::kToggleTabMute);
    EXPECT_EQ(indicator(0), TabSoundIndicator::kMuted);
    window->ToggleTabSoundMuted(0);
    EXPECT_EQ(indicator(0), TabSoundIndicator::kPlaying);
    EXPECT_EQ(window->SleepInputsForTest()[0].id, id(0));  // the button does not select or close

    window->CloseTab(1);
    EXPECT_EQ(indicator(1), TabSoundIndicator::kNone);
}

TEST(BrowserWindowTest, GivenSoundRoundsThenOnlyAnsweredOnesDropTheIcon) {
    const CefRefPtr<BrowserWindow> window = MakeWindow();
    AppendTabs(*window, 2);
    const TabId first = window->SleepInputsForTest()[0].id;
    const auto indicator = [&] { return window->BuildSidebarCollection().tabs[0].sound; };

    window->OnTabAudible(first);
    window->OnSoundAnswer(first, true);
    window->RunSoundRound();
    window->RunSoundRound();  // no answer: a busy page
    window->RunSoundRound();
    EXPECT_EQ(indicator(), TabSoundIndicator::kPlaying);

    for (int round = 0; round < kQuietRoundsBeforeSilent; ++round) {
        window->OnSoundAnswer(first, false);
        window->RunSoundRound();
    }
    EXPECT_EQ(indicator(), TabSoundIndicator::kNone);
    window->OnSoundAnswer(first, true);  // late
    EXPECT_EQ(indicator(), TabSoundIndicator::kPlaying);
}

TEST(BrowserWindowTest, GivenAMutedTabThenSleepNavigationAndAMoveKeepItMuted) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const SpaceId source = window->active_space_id();
    ASSERT_TRUE(window->OpenNewTab("https://example.com/a"));
    ASSERT_TRUE(window->OpenNewTab("https://example.com/b"));
    const auto inputs = window->SleepInputsForTest();
    const TabId muted = inputs[1].id;
    window->SetTabMuted(muted, true);

    ASSERT_TRUE(window->SleepTab(muted));
    EXPECT_EQ(window->BuildSidebarCollection().tabs[1].sound, TabSoundIndicator::kMuted);
    window->SelectTab(1);
    ASSERT_TRUE(window->NavigateTab(std::nullopt, "https://example.com/c"));
    EXPECT_EQ(window->BuildSidebarCollection().tabs[1].sound, TabSoundIndicator::kMuted);

    ASSERT_TRUE(window->CreateSpace("Other"));
    ASSERT_TRUE(window->MoveTabToSpace(0, 1, 1));
    EXPECT_EQ(window->FindSpace(window->active_space_id())->tabs().back().sound().indicator(),
              TabSoundIndicator::kMuted);

    window->OnTabAudible(window->SleepInputsForTest()[0].id);  // in the space not on screen
    ASSERT_NE(window->active_space_id(), source);
    window->ExecuteCommand(BrowserCommand::kMuteOtherTabs);
    EXPECT_EQ(window->FindSpace(source)->tabs()[0].sound().indicator(), TabSoundIndicator::kMuted);
}

TEST(BrowserWindowTest, GivenAPeekWhenItsPageLoadsThenTheWindowsBlockerSeesTheRequests) {
    // The card has its own client; without this handler nothing in it is blocked.
    const CefRefPtr<BrowserWindow> window = MakeWindow();

    EXPECT_EQ(window->PeekRequestHandler().get(), window->GetRequestHandler().get());
    EXPECT_NE(window->PeekRequestHandler().get(), nullptr);
}

TEST(BrowserWindowTest, GivenFullscreenWhenTheTitlebarInsetResolvesThenItIsZeroUntilExit) {
    // The traffic-light inset follows fullscreen: macOS hides the lights there, so the tokens
    // reserve no band; on exit the band returns (frameless platforms only).
    const CefRefPtr<BrowserWindow> window = MakeWindow();
#if defined(__APPLE__)
    const int windowed = BrowserChrome::TrafficLightBandDip();
#else
    const int windowed = 0;  // no frameless titlebar off macOS, so no inset either way
#endif

    window->SetFullscreenForTest(true);
    EXPECT_EQ(window->TitlebarBandDipForTest(), 0);

    window->SetFullscreenForTest(false);
    EXPECT_EQ(window->TitlebarBandDipForTest(), windowed);
}

}  // namespace

}  // namespace island

namespace island {
namespace {

TEST(BrowserWindowTest, RelaunchOpensHandedOverUrlInNewTab) {
    CefRefPtr<BrowserWindow> window = MakeWebWindow();
    const std::size_t before = ActiveSpace(*window).tab_count();
    window->HandleRelaunch({});
    EXPECT_EQ(ActiveSpace(*window).tab_count(), before);
    window->HandleRelaunch({"https://a.test/x"});
    ASSERT_EQ(ActiveSpace(*window).tab_count(), before + 1);
    EXPECT_EQ(ActiveSpace(*window).tabs().back().startup_url(), "https://a.test/x");
    EXPECT_EQ(ActiveSpace(*window).active_tab_index(), before);
}

TEST(BrowserWindowTest, AddressSuggestionsFollowTypingAndEndWithTheEdit) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    static_cast<void>(window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/"));
    window->BeginAddressEditing();
    // Nothing is highlighted, so Return and Escape keep their meaning while there is no list.
    EXPECT_FALSE(window->AcceptAddressSuggestion());
    EXPECT_FALSE(window->MoveAddressSuggestion(1));
    EXPECT_FALSE(window->CloseAddressSuggestions());

    window->OnAddressTextEdited("mai");
    ASSERT_EQ(window->address_suggestions().rows().size(), 1U);
    EXPECT_EQ(window->address_suggestions().rows()[0].kind, SuggestionKind::kFavorite);
    EXPECT_FALSE(window->AcceptAddressSuggestion());

    EXPECT_TRUE(window->CloseAddressSuggestions());
    // The same text does not bring the list back; the next change does.
    window->OnAddressTextEdited("mai");
    EXPECT_TRUE(window->address_suggestions().rows().empty());
    window->OnAddressTextEdited("mail");
    EXPECT_EQ(window->address_suggestions().rows().size(), 1U);

    window->CancelAddressEditing();
    EXPECT_TRUE(window->address_suggestions().rows().empty());
}

TEST(BrowserWindowTest, TabOnASiteNameTakesAQueryForThatSite) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    // Tab means nothing until the field is being edited and names a site.
    EXPECT_FALSE(window->EnterSiteSearch("youtube"));
    window->BeginAddressEditing();
    // Text that is in the field with no hint (a kept search query) leaves Tab alone.
    EXPECT_FALSE(window->EnterSiteSearch("youtube"));
    window->OnAddressTextEdited("youtu");
    EXPECT_EQ(window->site_search_hint(), "");
    EXPECT_FALSE(window->EnterSiteSearch("youtu"));
    window->OnAddressTextEdited("youtube");
    EXPECT_EQ(window->site_search_hint(), "YouTube");

    ASSERT_TRUE(window->EnterSiteSearch("youtube"));
    EXPECT_EQ(window->site_search_name(), "YouTube");
    EXPECT_EQ(window->site_search_hint(), "");
    // Nothing is suggested for the query, and a second Tab is an ordinary Tab.
    window->OnAddressTextEdited("wiki");
    EXPECT_TRUE(window->address_suggestions().rows().empty());
    EXPECT_EQ(window->site_search_hint(), "");
    EXPECT_FALSE(window->EnterSiteSearch("wiki"));

    // A blank query goes nowhere and keeps the chip.
    window->SubmitAddressDraft("  ");
    EXPECT_EQ(window->site_search_name(), "YouTube");

    window->SubmitAddressDraft("кот");
    EXPECT_EQ(window->site_search_name(), "");
    EXPECT_EQ(window->address_bar_snapshot().display_text,
              "https://www.youtube.com/results?search_query=%D0%BA%D0%BE%D1%82");
}

TEST(BrowserWindowTest, LeavingSiteSearchBringsTheTypedTextAndHintBack) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    EXPECT_FALSE(window->LeaveSiteSearch());
    window->BeginAddressEditing();
    window->OnAddressTextEdited("gh");
    ASSERT_TRUE(window->EnterSiteSearch("gh"));

    EXPECT_TRUE(window->LeaveSiteSearch());
    EXPECT_EQ(window->site_search_name(), "");
    EXPECT_EQ(window->site_search_hint(), "GitHub");
    EXPECT_FALSE(window->LeaveSiteSearch());
}

TEST(BrowserWindowTest, TheSiteChipEndsWithTheEditAndWithItsTab) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->BeginAddressEditing();
    window->OnAddressTextEdited("gh");
    ASSERT_TRUE(window->EnterSiteSearch("gh"));
    window->CancelAddressEditing();
    EXPECT_EQ(window->site_search_name(), "");
    EXPECT_EQ(window->site_search_hint(), "");

    window->BeginAddressEditing();
    window->OnAddressTextEdited("yt");
    ASSERT_TRUE(window->EnterSiteSearch("yt"));
    ASSERT_TRUE(window->OpenNewTab("https://second.test/"));
    EXPECT_EQ(window->site_search_name(), "");
}

TEST(BrowserWindowTest, AcceptingASuggestedTabSwitchesToItWithoutListingTheShownOne) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->SetTabAddressForTest(0, 0, "https://first.test/"));
    ASSERT_TRUE(window->OpenNewTab("https://second.test/"));
    ASSERT_TRUE(window->SetTabAddressForTest(0, 1, "https://second.test/"));
    const TabId first = window->spaces()[0].tabs()[0].id();
    ASSERT_NE(window->active_tab_id(), first);

    window->BeginAddressEditing();
    window->OnAddressTextEdited("second");
    EXPECT_TRUE(window->address_suggestions().rows().empty());
    window->OnAddressTextEdited("first");
    ASSERT_TRUE(window->MoveAddressSuggestion(1));
    EXPECT_TRUE(window->AcceptAddressSuggestion());

    EXPECT_EQ(window->active_tab_id(), first);
    EXPECT_TRUE(window->address_suggestions().rows().empty());
}

TEST(BrowserWindowTest, ALateHistoryAnswerDoesNotReopenAClosedSuggestionList) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    window->BeginAddressEditing();
    window->OnAddressTextEdited("mai");
    const std::uint64_t request = window->SuggestionRequestForTest();
    const std::vector<HistoryResult> answer = {{.url = "https://mail.test/", .title = "Mail"}};
    window->ApplySuggestionHistoryForTest(request, answer);
    ASSERT_EQ(window->address_suggestions().rows().size(), 1U);

    // Nothing was listed yet or it is now: closing ends the request either way.
    static_cast<void>(window->CloseAddressSuggestions());
    window->ApplySuggestionHistoryForTest(request, answer);
    EXPECT_TRUE(window->address_suggestions().rows().empty());

    window->OnAddressTextEdited("mail");
    const std::uint64_t submitted = window->SuggestionRequestForTest();
    window->SubmitAddressDraft("mail");
    window->ApplySuggestionHistoryForTest(submitted, answer);
    EXPECT_TRUE(window->address_suggestions().rows().empty());
}

TEST(BrowserWindowTest, TypingOnDropsThePickedSuggestionButLateHistoryKeepsIt) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    static_cast<void>(window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/"));
    window->BeginAddressEditing();
    window->OnAddressTextEdited("mai");
    ASSERT_TRUE(window->MoveAddressSuggestion(1));
    window->ApplySuggestionHistoryForTest(window->SuggestionRequestForTest(),
                                          {{.url = "https://mail.test/old", .title = "Old mail"}});
    EXPECT_EQ(window->address_suggestions().highlighted(), 0U);

    window->OnAddressTextEdited("mail");
    ASSERT_FALSE(window->address_suggestions().rows().empty());
    EXPECT_FALSE(window->address_suggestions().highlighted().has_value());
    EXPECT_FALSE(window->AcceptAddressSuggestion());
}

TEST(BrowserWindowTest, APickedAddressOpensThoughTheFieldAlreadyLostFocus) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    static_cast<void>(window->AddFavoriteByUrl(std::nullopt, "Mail", "https://mail.test/"));
    window->BeginAddressEditing();
    window->OnAddressTextEdited("mai");
    ASSERT_EQ(window->address_suggestions().rows().size(), 1U);
    const AddressSuggestion picked = window->address_suggestions().rows()[0];
    window->CancelAddressEditing();

    window->OpenAddressSuggestionForTest(picked);

    EXPECT_EQ(window->address_bar_snapshot().display_text, "https://mail.test/");
    EXPECT_EQ(window->address_bar_snapshot().mode, AddressBarMode::kResting);
}

TEST(BrowserWindowTest, AnotherSpacesFavoriteIsSuggestedAsABookmarkAndSwitchingClosesTheList) {
    const CefRefPtr<BrowserWindow> window = MakeWebWindow();
    ASSERT_TRUE(window->CreateSpace("Other"));
    ASSERT_TRUE(window->SelectSpaceIndex(1));
    static_cast<void>(window->AddFavoriteByUrl(FavoriteScope{window->spaces()[1].id().value},
                                               "Mail", "https://mail.test/"));
    window->BeginAddressEditing();
    window->OnAddressTextEdited("mai");
    ASSERT_EQ(window->address_suggestions().rows().size(), 1U);
    EXPECT_EQ(window->address_suggestions().rows()[0].kind, SuggestionKind::kFavorite);

    ASSERT_TRUE(window->SelectSpaceIndex(0));
    EXPECT_TRUE(window->address_suggestions().rows().empty());

    window->OnAddressTextEdited("mail");
    ASSERT_EQ(window->address_suggestions().rows().size(), 1U);
    EXPECT_EQ(window->address_suggestions().rows()[0].kind, SuggestionKind::kBookmark);
}

}  // namespace
}  // namespace island
