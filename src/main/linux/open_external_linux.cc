#include <spawn.h>
#include <sys/wait.h>

#include <thread>

#include "open_external.h"

extern char** environ;

namespace island {

void OpenInOtherApp(const std::string& url) {
    char program[] = "xdg-open";
    std::string target = url;
    char* const arguments[] = {program, target.data(), nullptr};
    pid_t child = 0;
    if (posix_spawnp(&child, program, nullptr, nullptr, arguments, environ) == 0) {
        std::thread([child] { waitpid(child, nullptr, 0); }).detach();
    }
}

}  // namespace island
