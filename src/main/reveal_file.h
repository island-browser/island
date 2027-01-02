#ifndef ISLAND_MAIN_REVEAL_FILE_H_
#define ISLAND_MAIN_REVEAL_FILE_H_

#include <filesystem>

namespace island {

// Shows the file in the system's file manager, selected where the system can do that. Never
// opens the file.
void RevealInFileManager(const std::filesystem::path& file);

}  // namespace island

#endif  // ISLAND_MAIN_REVEAL_FILE_H_
