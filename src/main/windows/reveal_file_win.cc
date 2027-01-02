// windows.h must come first: shellapi.h uses its types.
#include <windows.h>
//
#include <shellapi.h>

#include "reveal_file.h"

namespace island {

void RevealInFileManager(const std::filesystem::path& file) {
    // A Windows file name cannot hold a quote, so quoting the path is enough.
    const std::wstring arguments = L"/select,\"" + file.native() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
}

}  // namespace island
