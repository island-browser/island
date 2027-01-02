#include <spawn.h>
#include <sys/wait.h>

#include <string>
#include <thread>

#include "reveal_file.h"

extern char** environ;

namespace island {

// There is no common way to select a file, so this opens the folder that holds it.
void RevealInFileManager(const std::filesystem::path& file) {
    char program[] = "xdg-open";
    std::string folder = file.parent_path().string();
    char* const arguments[] = {program, folder.data(), nullptr};
    pid_t child = 0;
    if (posix_spawnp(&child, program, nullptr, nullptr, arguments, environ) == 0) {
        std::thread([child] { waitpid(child, nullptr, 0); }).detach();
    }
}

}  // namespace island
