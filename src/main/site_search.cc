#include "site_search.h"

#include <algorithm>
#include <array>
#include <cstddef>

#include "search_provider.h"

namespace island {
namespace {

constexpr std::array<std::string_view, 4> kYouTube = {"youtube", "yt", "youtube.com", "ютуб"};
constexpr std::array<std::string_view, 3> kGitHub = {"github", "gh", "github.com"};
constexpr std::array<std::string_view, 4> kWikipedia = {"wikipedia", "wiki", "wikipedia.org",
                                                        "википедия"};
constexpr std::array<std::string_view, 2> kReddit = {"reddit", "reddit.com"};
constexpr std::array<std::string_view, 5> kMaps = {"google maps", "maps", "gmaps",
                                                   "maps.google.com", "google.com/maps"};
constexpr std::array<std::string_view, 4> kStackOverflow = {"stack overflow", "stackoverflow",
                                                            "so", "stackoverflow.com"};
constexpr std::array<std::string_view, 2> kAmazon = {"amazon", "amazon.com"};
constexpr std::array<std::string_view, 4> kKinopoisk = {"кинопоиск", "kinopoisk", "kp",
                                                        "kinopoisk.ru"};
constexpr std::array<std::string_view, 3> kOzon = {"ozon", "озон", "ozon.ru"};
constexpr std::array<std::string_view, 3> kHabr = {"habr", "хабр", "habr.com"};

constexpr std::array<SiteSearchSite, 10> kSites = {{
    {"YouTube", "https://www.youtube.com/results?search_query=", kYouTube},
    {"GitHub", "https://github.com/search?q=", kGitHub},
    {"Wikipedia", "https://{lang}.wikipedia.org/w/index.php?search=", kWikipedia},
    {"Reddit", "https://www.reddit.com/search/?q=", kReddit},
    {"Google Maps", "https://www.google.com/maps/search/?api=1&query=", kMaps},
    {"Stack Overflow", "https://stackoverflow.com/search?q=", kStackOverflow},
    {"Amazon", "https://www.amazon.com/s?k=", kAmazon},
    {"Кинопоиск", "https://www.kinopoisk.ru/index.php?kp_query=", kKinopoisk},
    {"Ozon", "https://www.ozon.ru/search/?text=", kOzon},
    {"Habr", "https://habr.com/ru/search/?q=", kHabr},
}};

// Wikipedia editions with a large enough article count to be worth opening.
constexpr std::array<std::string_view, 62> kWikipediaLanguages = {
    "af", "ar", "az", "be", "bg", "bn", "ca", "cs", "cy", "da", "de", "el", "en",
    "es", "et", "eu", "fa", "fi", "fr", "ga", "gl", "he", "hi", "hr", "hu", "hy",
    "id", "is", "it", "ja", "ka", "kk", "ko", "lt", "lv", "mk", "ml", "mr", "ms",
    "nl", "no", "pl", "pt", "ro", "ru", "sk", "sl", "sq", "sr", "sv", "sw", "ta",
    "te", "th", "tl", "tr", "uk", "ur", "uz", "vi", "zh", "la"};

// Lower case for ASCII and the basic Cyrillic capitals, which is all the keywords use.
std::string Fold(std::string_view text) {
    std::string folded;
    folded.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if (byte >= 'A' && byte <= 'Z') {
            folded.push_back(static_cast<char>(byte - 'A' + 'a'));
            continue;
        }
        if (byte == 0xD0 && i + 1 < text.size()) {
            const auto next = static_cast<unsigned char>(text[i + 1]);
            if (next >= 0x90 && next <= 0x9F) {  // А-П -> а-п
                folded.push_back(static_cast<char>(0xD0));
                folded.push_back(static_cast<char>(next + 0x20));
                ++i;
                continue;
            }
            if (next >= 0xA0 && next <= 0xAF) {  // Р-Я -> р-я
                folded.push_back(static_cast<char>(0xD1));
                folded.push_back(static_cast<char>(next - 0x20));
                ++i;
                continue;
            }
            if (next == 0x81) {  // Ё -> ё
                folded.push_back(static_cast<char>(0xD1));
                folded.push_back(static_cast<char>(0x91));
                ++i;
                continue;
            }
        }
        folded.push_back(text[i]);
    }
    return folded;
}

std::string_view Trim(std::string_view text) {
    constexpr std::string_view kSpaces = " \t\r\n\f\v";
    const std::size_t first = text.find_first_not_of(kSpaces);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
}

}  // namespace

std::span<const SiteSearchSite> SiteSearchSites() noexcept { return kSites; }

const SiteSearchSite* MatchSiteSearch(std::string_view typed) {
    const std::string folded = Fold(Trim(typed));
    if (folded.empty()) {
        return nullptr;
    }
    for (const SiteSearchSite& site : kSites) {
        if (std::ranges::find(site.keywords, std::string_view(folded)) != site.keywords.end()) {
            return &site;
        }
    }
    return nullptr;
}

std::string WikipediaLanguage(std::string_view locale) {
    std::string code = Fold(locale.substr(0, locale.find_first_of("-_.@")));
    // Older codes and the Bokmal edition, which lives at "no".
    if (code == "iw") {
        code = "he";
    } else if (code == "in") {
        code = "id";
    } else if (code == "nb") {
        code = "no";
    } else if (code == "fil") {
        code = "tl";
    }
    const bool listed =
        std::ranges::find(kWikipediaLanguages, std::string_view(code)) != kWikipediaLanguages.end();
    return listed ? code : std::string("en");
}

std::string BuildSiteSearchUrl(const SiteSearchSite& site, std::string_view query,
                               std::string_view locale) {
    const std::string_view trimmed = Trim(query);
    if (trimmed.empty()) {
        return {};
    }
    std::string url(site.url_prefix);
    constexpr std::string_view kLanguage = "{lang}";
    if (const std::size_t at = url.find(kLanguage); at != std::string::npos) {
        url.replace(at, kLanguage.size(), WikipediaLanguage(locale));
    }
    url.append(PercentEncodeQuery(trimmed));
    return url;
}

}  // namespace island
