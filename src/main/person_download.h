#pragma once

#include <chrono>
#include <map>
#include <string>
#include <string_view>

namespace island {

// Tells a download the person asked for from any other, by the last navigation of its browser.
// Everything is refused unless that navigation had a click of the person's and led, redirects
// included, to the very address being downloaded.
// What to call a download before it has a file name: the last part of its address, or the site.
[[nodiscard]] inline std::string DownloadName(std::string_view url) {
    if (url.starts_with("data:") || url.starts_with("blob:")) return "a file made by the page";
    url = url.substr(0, url.find_first_of("?#"));
    if (const std::size_t scheme = url.find("://"); scheme != std::string_view::npos) {
        url.remove_prefix(scheme + 3);
    }
    while (url.ends_with('/')) url.remove_suffix(1);
    return std::string(url.substr(url.rfind('/') + 1));
}

class PersonDownload {
  public:
    using Time = std::chrono::steady_clock::time_point;
    // A click right after the agent's own input may be the agent's.
    static constexpr std::chrono::seconds kAfterAgentInput{10};

    void AgentInput(int browser, Time now) { agent_input_[browser] = now; }

    void Forget(int browser) {
        clicked_.erase(browser);
        agent_input_.erase(browser);
    }

    // A main-frame navigation, or one redirect of the current one.
    void Navigation(int browser, const std::string& url, bool gesture, bool redirect, Time now) {
        if (redirect) {
            if (const auto it = clicked_.find(browser); it != clicked_.end()) {
                it->second = WithoutFragment(url);
            }
            return;
        }
        clicked_.erase(browser);
        const auto input = agent_input_.find(browser);
        const bool after_agent =
            input != agent_input_.end() && now - input->second < kAfterAgentInput;
        if (gesture && !after_agent) clicked_[browser] = WithoutFragment(url);
    }

    // Whether this download is the person's. A yes is given once.
    [[nodiscard]] bool Take(int browser, const std::string& url) {
        const auto it = clicked_.find(browser);
        if (it == clicked_.end() || it->second != WithoutFragment(url)) return false;
        clicked_.erase(it);
        return true;
    }

  private:
    static std::string WithoutFragment(const std::string& url) {
        return url.substr(0, url.find('#'));
    }

    std::map<int, std::string> clicked_;
    std::map<int, Time> agent_input_;
};

}  // namespace island
