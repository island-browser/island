#include "include/views/cef_window.h"

#include "browser_window.h"

#include <cstdio>
#include <set>
#include <string>

#include "data_paths.h"
#include "web_data.h"

namespace island {

void BrowserWindow::InitializeSpaceWebData() {
    if (!persist_session_) {
        return;
    }
    web_data_root_ = IslandWebDataRoot();
    if (!EnsurePrivateDirectory(web_data_root_) ||
        !EnsurePrivateDirectory(web_data_root_ / "Spaces")) {
        web_data_root_.clear();
        std::fputs("Island will use in-memory site data because storage is unavailable.\n", stderr);
        return;
    }
    std::set<std::string> live;
    for (Space& space : spaces_) {
        if (!IsValidWebDataKey(space.web_data_key()) || live.contains(space.web_data_key())) {
            space.SetWebDataKey(NewWebDataKey());
            MarkSessionDirty();
        }
        live.insert(space.web_data_key());
    }
    const auto sweep = SweepWebData(web_data_root_, live, session_loaded_for_web_data_);
    for (const auto& key : sweep.removed) {
        std::fprintf(stderr, "Island removed deleted space storage %s.\n", key.c_str());
    }
    for (const auto& key : sweep.orphans) {
        std::fprintf(stderr, "Island retained unreferenced space storage %s.\n", key.c_str());
    }
    for (Space& space : spaces_) {
        AssignWebData(space);
    }
}

void BrowserWindow::AssignWebData(Space& space) {
    if (web_data_root_.empty()) {
        return;
    }
    if (!IsValidWebDataKey(space.web_data_key())) {
        space.SetWebDataKey(NewWebDataKey());
        MarkSessionDirty();
    }
    const auto path = SpaceWebDataPath(web_data_root_, space.web_data_key());
    if (EnsurePrivateDirectory(path)) {
        space.SetWebDataPath(path);
    } else {
        std::fprintf(stderr, "Island could not open storage for space %s.\n",
                     space.web_data_key().c_str());
    }
}

void BrowserWindow::TombstoneWebData(const Space& space) {
    if (!space.web_data_path().empty() &&
        !WriteWebDataTombstone(web_data_root_, space.web_data_key())) {
        std::fprintf(stderr, "Island could not mark space storage %s for deletion.\n",
                     space.web_data_key().c_str());
    }
}

}  // namespace island
