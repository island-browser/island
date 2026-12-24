#include <shellapi.h>
#include <windows.h>

#include "open_external.h"

namespace island {

void OpenInOtherApp(const std::string& url) {
    // IsExternalAppLink lets ASCII only through, so widening byte by byte is exact.
    const std::wstring target(url.begin(), url.end());
    ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace island
