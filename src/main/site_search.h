#ifndef ISLAND_SITE_SEARCH_H_
#define ISLAND_SITE_SEARCH_H_

#include <span>
#include <string>
#include <string_view>

namespace island {

// A site the address field can search directly: typing one of its names and pressing Tab sends
// the next query to that site. Separate from SearchEngines() (the default web search) and from
// SearchProviders() (the search palette).
struct SiteSearchSite {
    std::string_view name;
    // HTTPS URL up to and including "<param>=". "{lang}" stands for the Wikipedia language.
    std::string_view url_prefix;
    // What the person may type, lower case: the name, short names and addresses.
    std::span<const std::string_view> keywords;
};

[[nodiscard]] std::span<const SiteSearchSite> SiteSearchSites() noexcept;

// The site `typed` names exactly (edge ASCII spaces trimmed, ASCII and Cyrillic case ignored), or
// nullptr. A prefix is not a match: Tab must keep its usual meaning for ordinary text.
[[nodiscard]] const SiteSearchSite* MatchSiteSearch(std::string_view typed);

// The Wikipedia edition for a system locale ("ru-RU", "zh_Hans_CN", "nb_NO.UTF-8"): its
// subdomain when that edition is on the list, else "en".
[[nodiscard]] std::string WikipediaLanguage(std::string_view locale);

// The results address for `query` (percent encoded with BuildSearchUrl's rules). Empty for a
// blank query. `locale` picks the Wikipedia edition.
[[nodiscard]] std::string BuildSiteSearchUrl(const SiteSearchSite& site, std::string_view query,
                                             std::string_view locale);

// The person's preferred language as the system reports it, e.g. "ru-RU". Empty when unknown.
[[nodiscard]] std::string SystemLocale();

}  // namespace island

#endif  // ISLAND_SITE_SEARCH_H_
