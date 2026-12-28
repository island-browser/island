#ifndef ISLAND_MAIN_CERT_ERROR_PAGE_H_
#define ISLAND_MAIN_CERT_ERROR_PAGE_H_

#include <string>
#include <string_view>

namespace island {

// Chromium's certificate errors are the consecutive net error codes from -200.
[[nodiscard]] constexpr bool IsCertificateError(int error) noexcept {
    return error <= -200 && error > -220;
}

// The status the page is served with, which also keeps it out of history.
inline constexpr int kCertificatePageStatus = 495;

// The page stands at the site's address, so its title must not rename the site's history entry.
inline constexpr std::string_view kCertificatePageTitle = "Connection is not private";

// The page shown instead of a site whose certificate is not valid. It offers no way past it.
[[nodiscard]] std::string CertificateErrorPage(std::string_view url, int error);

}  // namespace island

#endif  // ISLAND_MAIN_CERT_ERROR_PAGE_H_
