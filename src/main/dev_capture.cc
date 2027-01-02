#include "dev_capture.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

#include "space_icon.h"

namespace island {
namespace {

constexpr std::string_view kActionsFlag = "--island-dev-actions=";
constexpr std::string_view kCaptureFlag = "--island-dev-capture=";
constexpr std::string_view kDelayFlag = "--island-dev-delay=";
constexpr std::string_view kKeepOpenFlag = "--island-dev-keep-open";
constexpr std::string_view kRemoteDebuggingFlag = "--island-dev-remote-debugging";
constexpr std::string_view kRemoteDebuggingFlagWithValue = "--island-dev-remote-debugging=";
constexpr std::string_view kDisplayFlag = "--island-dev-display";
constexpr std::string_view kDisplayFlagWithValue = "--island-dev-display=";
constexpr int kDefaultRemoteDebuggingPort = 9222;
constexpr double kMaxDelaySeconds = 60.0;

std::vector<std::string> SplitActions(std::string_view list) {
    std::vector<std::string> actions;
    while (!list.empty()) {
        const std::size_t comma = list.find(',');
        const std::string_view action = list.substr(0, comma);
        if (!action.empty()) {
            actions.emplace_back(action);
        }
        if (comma == std::string_view::npos) {
            break;
        }
        list.remove_prefix(comma + 1);
    }
    return actions;
}

std::optional<int> ParseCoordinate(std::string_view text) {
    int value = 0;
    const char* const end = text.data() + text.size();
    const auto [parsed, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc() || parsed != end) {
        return std::nullopt;
    }
    return value;
}

bool Contains(const DipRect& rect, int x, int y) {
    return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

}  // namespace

DevCaptureOptions DevCaptureOptions::Parse(std::span<const std::string_view> arguments) {
    DevCaptureOptions options;
    for (const std::string_view argument : arguments) {
        if (argument.starts_with(kActionsFlag)) {
            options.actions = SplitActions(argument.substr(kActionsFlag.size()));
        } else if (argument.starts_with(kCaptureFlag)) {
            options.capture_path = std::string(argument.substr(kCaptureFlag.size()));
        } else if (argument.starts_with(kDelayFlag)) {
            const std::string value(argument.substr(kDelayFlag.size()));
            char* end = nullptr;
            const double seconds = std::strtod(value.c_str(), &end);
            if (end != value.c_str() && *end == '\0' && seconds >= 0.0 &&
                seconds <= kMaxDelaySeconds) {
                options.delay_seconds = seconds;
            }
        } else if (argument == kRemoteDebuggingFlag) {
            options.remote_debugging_port = kDefaultRemoteDebuggingPort;
        } else if (argument.starts_with(kRemoteDebuggingFlagWithValue)) {
            const std::string value(argument.substr(kRemoteDebuggingFlagWithValue.size()));
            char* end = nullptr;
            const long port = std::strtol(value.c_str(), &end, 10);
            if (!value.empty() && *end == '\0' && port >= 1024 && port <= 65535) {
                options.remote_debugging_port = static_cast<int>(port);
            }
        } else if (argument == kDisplayFlag) {
            options.display = "";
        } else if (argument.starts_with(kDisplayFlagWithValue)) {
            options.display = std::string(argument.substr(kDisplayFlagWithValue.size()));
        } else if (argument == kKeepOpenFlag) {
            options.keep_open = true;
        }
    }
    return options;
}

std::optional<DipRect> DevWindowBounds(std::string_view point, std::span<const DevDisplay> displays,
                                       int width, int height) {
    const std::size_t comma = point.find(',');
    if (comma == std::string_view::npos) {
        return std::nullopt;
    }
    const std::optional<int> x = ParseCoordinate(point.substr(0, comma));
    const std::optional<int> y = ParseCoordinate(point.substr(comma + 1));
    if (!x.has_value() || !y.has_value()) {
        return std::nullopt;
    }
    for (const DevDisplay& display : displays) {
        if (!Contains(display.bounds, *x, *y)) {
            continue;
        }
        const DipRect& area = display.work_area;
        const int fitted_width = std::min(width, area.width);
        const int fitted_height = std::min(height, area.height);
        return DipRect{.x = area.x + (area.width - fitted_width) / 2,
                       .y = area.y + (area.height - fitted_height) / 2,
                       .width = fitted_width,
                       .height = fitted_height};
    }
    return std::nullopt;
}

std::string_view DevActionSelectorName(std::string_view action) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 22> kActions = {{
        {"welcome", "showWelcome:"},
        {"theme:system", "useSystemTheme:"},
        {"theme:light", "useLightTheme:"},
        {"theme:dark", "useDarkTheme:"},
        {"command_palette", "openCommandPalette:"},
        {"search_palette", "openSearchPalette:"},
        {"focus_address", "focusAddress:"},
        {"toggle_sidebar", "toggleSidebar:"},
        {"toggle_agent", "toggleAgentPanel:"},
        {"settings", "openSettings:"},
        {"bookmarks", "openBookmarks:"},
        {"tab_overview", "openTabOverview:"},
        {"new_tab", "newTab:"},
        {"next_tab", "selectNextTab:"},
        {"previous_tab", "selectPreviousTab:"},
        {"toggle_split", "toggleSplit:"},
        {"new_space", "newSpace:"},
        {"confirm_delete_space", "closeSpace:"},
        {"rename_space", "beginSpaceRenaming:"},
        {"rename_tab", "beginTabRenaming:"},
        {"space_menu", "openSpaceMenu:"},
        {"cheatsheet", "showCheatsheet:"},
    }};
    for (const auto& [name, selector] : kActions) {
        if (action == name) {
            return selector;
        }
    }
    return {};
}

std::string_view DevSettingsSectionName(std::string_view action) {
    constexpr std::string_view kPrefix = "settings:";
    if (!action.starts_with(kPrefix)) {
        return {};
    }
    return action.substr(kPrefix.size());
}

std::string_view DevAgentFixtureName(std::string_view action) {
    constexpr std::string_view kPrefix = "agent_fixture:";
    if (!action.starts_with(kPrefix)) {
        return {};
    }
    return action.substr(kPrefix.size());
}

std::optional<DevSpaceIconAction> ParseDevSpaceIconAction(std::string_view action) {
    constexpr std::string_view kPrefix = "space_icon:";
    if (!action.starts_with(kPrefix)) {
        return std::nullopt;
    }
    const std::string_view value = action.substr(kPrefix.size());
    const std::size_t equals = value.find('=');
    if (equals == std::string_view::npos || equals == 0 || equals + 1 >= value.size()) {
        return std::nullopt;
    }
    std::size_t index = 0;
    const char* const begin = value.data();
    const char* const end = value.data() + equals;
    const auto [parsed, error] = std::from_chars(begin, end, index);
    if (error != std::errc() || parsed != end) {
        return std::nullopt;
    }
    const std::string_view icon = value.substr(equals + 1);
    if (icon == "none") {
        return DevSpaceIconAction{.index = index, .icon_id = ""};
    }
    if (!IsKnownSpaceIconId(icon)) {
        return std::nullopt;
    }
    return DevSpaceIconAction{.index = index, .icon_id = std::string(icon)};
}

}  // namespace island
