#ifndef ISLAND_SIDEBAR_STATE_H_
#define ISLAND_SIDEBAR_STATE_H_

#include <algorithm>

namespace island {

// The sidebar is expanded by default: the rail is the product's primary surface
// (tabs, address, spaces). Cmd/Ctrl+B collapses it to a narrow icon rail, so the open
// tabs stay one click away; Cmd/Ctrl+S hides it altogether.
inline constexpr bool kSidebarExpandedByDefault = true;

// Layout width of the collapsed icon rail: one 32 DIP icon button per tab with a
// 10 DIP gutter on each side. A hidden sidebar leaves no edge marker and has no hover
// reveal (expanding under the pointer would swap the target under the cursor and reflow
// the page).
inline constexpr int kCollapsedRailWidthDip = 52;

// The CEF-free sidebar state machine. Two persistent choices, both saved in the
// preferences: expanded or icon rail (Cmd/Ctrl+B), and hidden or shown (Cmd/Ctrl+S).
// A transient expansion overrides both only while the address field is being edited in
// the sidebar (Cmd/Ctrl+L), and is never persisted.
class SidebarState {
  public:
    SidebarState() = default;
    explicit SidebarState(bool expanded) : persistent_expanded_(expanded) {}

    // Cmd/Ctrl+B flips what is on screen: an expanded sidebar (persistent or
    // transient) collapses, a collapsed one expands. The result is the new persistent
    // choice and always ends any transient expansion.
    void Toggle();
    void SetExpanded(bool expanded);
    // Hides or shows the whole sidebar; the expanded/rail choice is kept.
    void SetHidden(bool hidden);

    // Expands a collapsed or hidden sidebar for the duration of an address edit. Returns true
    // when it changed the layout (false when the sidebar was already shown in full).
    bool BeginTransientExpand();
    // Returns true when a transient expansion ended (the layout changed).
    bool EndTransientExpand();

    // The persistent choice, as saved in the preferences.
    [[nodiscard]] bool persistent_expanded() const noexcept { return persistent_expanded_; }
    [[nodiscard]] bool transient_expanded() const noexcept { return transient_expanded_; }
    // Whether nothing of the sidebar is on screen.
    [[nodiscard]] bool hidden() const noexcept {
        return persistent_hidden_ && !transient_expanded_;
    }
    // The saved choice, whether or not an address edit is showing the sidebar just now.
    [[nodiscard]] bool persistent_hidden() const noexcept { return persistent_hidden_; }
    // Of a shown sidebar: the full width (true) or the icon rail (false).
    [[nodiscard]] bool expanded() const noexcept {
        return persistent_expanded_ || transient_expanded_;
    }

    // The rail's layout width: nothing while hidden, the full width while expanded, the
    // icon rail otherwise.
    [[nodiscard]] int RailWidthDip(int expanded_rail_width) const noexcept {
        if (hidden()) return 0;
        return expanded() ? expanded_rail_width
                          : std::min(kCollapsedRailWidthDip, expanded_rail_width);
    }

  private:
    bool persistent_expanded_ = kSidebarExpandedByDefault;
    bool persistent_hidden_ = false;
    bool transient_expanded_ = false;
};

}  // namespace island

#endif  // ISLAND_SIDEBAR_STATE_H_
