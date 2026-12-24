#ifndef ISLAND_MAIN_LIFECYCLE_CONFIG_H_
#define ISLAND_MAIN_LIFECYCLE_CONFIG_H_

#include <array>
#include <string_view>

namespace island {

inline constexpr std::string_view kWindowTitle = "Island";
inline constexpr int kWindowWidth = 1024;
inline constexpr int kWindowHeight = 768;
inline constexpr int kRemoteDebuggingPort = 0;  // closed unless --island-dev-remote-debugging

// Chromium switches appended to the browser process's command line.
//
// use-mock-keychain (macOS): Chromium keeps the key that encrypts its stored
// data in the login keychain as "Chromium Safe Storage", and reaching it raises
// system dialogs ("Keychain Not Found" when no keychain is available, an access
// prompt otherwise). Island keeps site data in owner-only directories and uses
// Chromium's mock keychain on macOS and basic password store on Linux.
#if defined(__APPLE__)
inline constexpr std::array<std::string_view, 2> kBrowserProcessSwitches = {
    "use-mock-keychain", "disable-chrome-login-prompt"};
#elif defined(__linux__)
inline constexpr std::array<std::string_view, 2> kBrowserProcessSwitches = {
    "password-store=basic", "disable-chrome-login-prompt"};
#else
inline constexpr std::array<std::string_view, 1> kBrowserProcessSwitches = {
    "disable-chrome-login-prompt"};
#endif

}  // namespace island

#endif
