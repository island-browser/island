#ifndef ISLAND_AGENT_PLAIN_TEXT_H_
#define ISLAND_AGENT_PLAIN_TEXT_H_

#include <string>
#include <string_view>

namespace island::agent {

// For text that did not come from the person typing it, on its way into a prompt: a space after
// "@" where it starts a word or is followed by "/" or "~". E-mail addresses and URLs stay as they
// are, except that "@/" in a URL becomes "%40/".
[[nodiscard]] std::string PlainAtSigns(std::string_view text);

}  // namespace island::agent

#endif  // ISLAND_AGENT_PLAIN_TEXT_H_
