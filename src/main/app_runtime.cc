#include "app_runtime.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "data_paths.h"
#include "font_registry.h"
#include "island_app.h"
#include "lifecycle_config.h"
#include "remote_debugging.h"
#include "web_data.h"

namespace island {

int RunIslandMainProcess(const CefMainArgs& main_args, CefRefPtr<IslandApp>&& app,
                         IslandAppReleaseObserver* release_observer, void* sandbox_info,
                         std::optional<int> remote_debugging_port) {
    FontRegistry font_registry = FontRegistry::ForCurrentProcess();
    font_registry.Register();

    CefSettings settings;
    SetActiveRemoteDebuggingPort(remote_debugging_port);
    settings.remote_debugging_port = remote_debugging_port.value_or(kRemoteDebuggingPort);
    if (remote_debugging_port.has_value()) {
        std::fprintf(stderr, std::string(kRemoteDebuggingWarningFormat).append("\n").c_str(),
                     *remote_debugging_port);
    }
    const auto web_data_root = IslandWebDataRoot();
    const auto cef_cache_root = SpaceWebDataRoot(web_data_root);
    if (!EnsurePrivateDirectory(web_data_root) || !EnsurePrivateDirectory(cef_cache_root)) {
        std::fputs("Island could not create a private web-data directory.\n", stderr);
        font_registry.Unregister();
        return EXIT_FAILURE;
    }
    CefString(&settings.root_cache_path) = cef_cache_root.u16string();
    // Ordinary spaces opt in to persistent session cookies per context.
    settings.persist_session_cookies = false;
#if !defined(CEF_USE_SANDBOX) && !defined(CEF_USE_BOOTSTRAP)
    settings.no_sandbox = true;
#endif

    if (!CefInitialize(main_args, settings, app, sandbox_info)) {
        font_registry.Unregister();
        return CefGetExitCode();
    }

    CefRunMessageLoop();
    if (release_observer != nullptr) {
        release_observer->OnBeforeIslandAppRelease();
    }
    const int exit_code = app->dev_display_refused() ? EXIT_FAILURE : EXIT_SUCCESS;
    app = nullptr;
    CefShutdown();
    font_registry.Unregister();
    return exit_code;
}

}  // namespace island
