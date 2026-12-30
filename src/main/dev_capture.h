#ifndef ISLAND_MAIN_DEV_CAPTURE_H_
#define ISLAND_MAIN_DEV_CAPTURE_H_

// Developer-only startup flags that drive the window into a state and save a
// PNG of it, so the native chrome can be reviewed without screen-recording
// permission (a process may always capture its own windows):
//
//   --island-dev-actions=welcome,theme:dark,command_palette
//       Runs each action in order, a short pause apart, once the window is up.
//       Besides the menu-backed names, `navigate:<address>` loads an address in the active
//       tab and `sidebar:expanded|collapsed` sets the persistent sidebar state. `peek:<address>`
//       opens the peek card, `sleep_tabs` puts eligible inactive tabs to sleep and
//       `sleep_report` logs the sleeping-tab count, `favorite:global:<i>` or
//       `favorite:space:<i>` shows the i-th (zero-based) sidebar favorite,
//       `focus:global_favorite:<i>` gives keyboard focus to the i-th global strip icon,
//       `wait:<seconds>`
//       pauses the sequence,
//       `research:<question>` starts a Research task and `open_report` opens the newest stored
//       report in a new tab, `plan_fixture` opens a Plan tab with the sample research plan
//       waiting for approval, `agent_pages:<count>[:<gap>]` opens that many agent pages through
//       the agent's open-tab path (after `plan_fixture`; gap `serial` or milliseconds), and
//       `cheatsheet` opens the shortcut cheatsheet. `agent_fixture:confirm` shows a sample agent
//       confirmation card in the panel. `agent_fixture:queue` shows one running and two queued
//       agent tasks in the panel. `agent_fixture:quote` shows a page chip with a quote chip.
//       `agent_fixture:collect` opens the Collect sheet. `agent_fixture:thread` fills the panel
//       with a sample conversation (a user message, three tool rows, a Markdown reply) and one
//       queued message. `agent_fixture:article` shows one finished question about an article
//       on tides. `agent_fixture:commands` opens the "/" command list and
//       `agent_fixture:command_form` the save form. After either, `settings:agent` shows the
//       commands group. `report_fixture:collection` opens a collection report with its Export
//       menu open.
//       `address_type:<text>` puts text in the address field. `press:<key>` (tab, shift_tab,
//       caps_tab, backspace, escape, return, down) and `type:<text>` send key events to the
//       window through the application, as a real key would arrive.
//       `bookmarks` opens the local Bookmarks page. `settings:<section>` opens Settings on one
//       section (appearance, shortcuts, ...). `appearance:<key>=<value>` (sidebar_tint,
//       sidebar_side, card_radius, density, font, card_shadow, full_bleed, reset) and
//       `space_color:<index>=#RRGGBB` run the Settings > Appearance path. `space_icon:<index>=<id>`
//       chooses a space icon.
//   --island-dev-capture=/tmp/shot.png
//       Saves the window (with any overlays) after the actions, then quits.
//   --island-dev-delay=4
//       Seconds to wait after the last action before capturing (default 3).
//   --island-dev-remote-debugging[=PORT]
//       Opens the DevTools Protocol port on 127.0.0.1 (default 9222). Off otherwise.
//   --island-dev-display=3840,600
//       Opens the window centered on the display that contains this point and keeps the app in the
//       background, so a test copy leaves the main screen and the keyboard alone. The point is in
//       DIP with the origin at the top left of the main display. A malformed point, or one on no
//       display, stops the launch with an error instead of opening on another screen. On macOS
//       launch the bundle with `open -g`, because plain `open` activates it from outside. `open`
//       also hides the exit status and the error; run the binary directly to see them. Windows and
//       Linux under X11 place the window the same way, but showing it can still take focus there.
//       Under Wayland an app cannot choose where its window opens.
//   --island-dev-keep-open
//       Do not quit after capturing.
//
// Run captures with a scratch HOME so theme actions never touch real prefs.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "chrome_snapshot.h"

namespace island {

struct DevCaptureOptions {
    std::vector<std::string> actions;
    std::string capture_path;
    double delay_seconds = 3.0;
    bool keep_open = false;
    // --island-dev-remote-debugging[=PORT] (PORT 1024-65535, bare flag 9222).
    std::optional<int> remote_debugging_port;
    // The unparsed --island-dev-display value (empty for the bare flag). Unlike the other flags a
    // bad value is not ignored: DevWindowBounds rejects it and the launch stops.
    std::optional<std::string> display;

    [[nodiscard]] bool enabled() const { return !actions.empty() || !capture_path.empty(); }

    // Unknown or malformed --island-dev-* values are ignored (with defaults
    // kept), never fatal: these flags must not be able to break a normal run.
    [[nodiscard]] static DevCaptureOptions Parse(std::span<const std::string_view> arguments);
};

struct DevDisplay {
    DipRect bounds;
    DipRect work_area;
};

// Where --island-dev-display=`point` ("X,Y") puts a `width` x `height` window: centered in the work
// area of the display containing the point, and no larger than it. Empty when the point is
// malformed or on none of `displays`.
[[nodiscard]] std::optional<DipRect> DevWindowBounds(std::string_view point,
                                                     std::span<const DevDisplay> displays,
                                                     int width, int height);

// The menu selector a menu-backed action name runs ("cheatsheet" -> "showCheatsheet:"), or ""
// for parameterized and unknown actions.
[[nodiscard]] std::string_view DevActionSelectorName(std::string_view action);

// The Settings section a `settings:<section>` action opens ("settings:shortcuts" -> "shortcuts"),
// or "" when the action is not one.
[[nodiscard]] std::string_view DevSettingsSectionName(std::string_view action);

// The fixture a `agent_fixture:<name>` action shows ("agent_fixture:confirm" -> "confirm"), or ""
// when the action is not one. `confirm` opens the agent panel with a sample confirmation card.
[[nodiscard]] std::string_view DevAgentFixtureName(std::string_view action);

struct DevSpaceIconAction {
    std::size_t index = 0;
    std::string icon_id;

    bool operator==(const DevSpaceIconAction&) const = default;
};

// Parses `space_icon:<index>=<known-id>`; `none` clears it. Malformed and unknown ids are ignored.
[[nodiscard]] std::optional<DevSpaceIconAction> ParseDevSpaceIconAction(std::string_view action);

}  // namespace island

#endif  // ISLAND_MAIN_DEV_CAPTURE_H_
