include(FetchContent)
find_package(SQLite3 QUIET)

set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
# island_cef_tests links CEF, which forces the static CRT (/MT) on Windows.
# A shared-CRT GoogleTest build would mismatch it (LNK2005/LNK2038), so build
# GoogleTest with the same static CRT the rest of this project now uses.
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926
)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

add_executable(island_tests
    download_guard_test.cpp
    page_dialog_test.cpp
    pdf_save_test.cpp
    retired_pages_test.cpp
    address_bar_model_test.cpp
    address_indicators_test.cpp
    address_input_test.cpp
    address_list_test.cpp
    clean_link_test.cpp
    address_suggestions_test.cpp
    address_policy_test.cpp
    local_page_test.cpp
    bookmark_import_test.cpp
    bookmark_store_test.cpp
    favorite_tabs_test.cpp
    sidebar_collection_test.cpp
    browser_import_test.cpp
    browser_window_test.cpp
    browser_window_pages_test.cpp
    chrome/browser_chrome_contract_test.cpp
    chrome/browser_chrome_style_test.cpp
    appearance_test.cpp
    chrome/collapsed_rail_test.cpp
    chrome/welcome_flow_style_test.cpp
    command_palette_test.cpp
    content_blocker_policy_test.cpp
    content_blocker_test.cpp
    data_paths_test.cpp
    design_tokens_test.cpp
    displayed_tab_test.cpp
    download_path_test.cpp
    download_list_test.cpp
    favicon_policy_test.cpp
    history_recorder_test.cpp
    agent_commands_test.cpp
    backup_test.cpp
    find_bar_model_test.cpp
    page_fullscreen_test.cpp
    site_permissions_test.cpp
    permission_prompts_test.cpp
    agent_context_test.cpp
    keymap_test.cpp
    lifecycle_config_test.cpp
    navigation_state_test.cpp
    overlay_lifetime_test.cpp
    person_download_test.cpp
    peek_state_test.cpp
    peek_layout_test.cpp
    link_open_policy_test.cpp
    prefs_store_test.cpp
    site_requests_test.cpp
    app_icon_test.cpp
    reader_mode_test.cpp
    settings_focus_test.cpp
    collect_prompt_test.cpp
    report_store_test.cpp
    research_prompt_test.cpp
    table_export_test.cpp
    search_engine_test.cpp
    site_search_test.cpp
    search_palette_test.cpp
    search_provider_test.cpp
    start_tiles_test.cpp
    session_store_test.cpp
    session_save_scheduler_test.cpp
    sidebar_state_test.cpp
    space_icon_cache_test.cpp
    space_menu_test.cpp
    space_routing_test.cpp
    space_test.cpp
    startup_options_test.cpp
    dev_capture_test.cpp
    island_app_test.cpp
    relaunch_args_test.cpp
    remote_debugging_test.cpp
    icon_catalog_test.cpp
    tab_archive_test.cpp
    tab_sleep_policy_test.cpp
    tab_sound_test.cpp
    tab_test.cpp
    updater_test.cpp
    web_data_test.cpp
    window_agent_host_test.cpp

    "${CMAKE_SOURCE_DIR}/src/main/address_bar_model.cc"
    "${CMAKE_SOURCE_DIR}/src/main/address_suggestions.cc"
    "${CMAKE_SOURCE_DIR}/src/main/address_input.cc"
    "${CMAKE_SOURCE_DIR}/src/main/address_list.cc"
    "${CMAKE_SOURCE_DIR}/src/main/clean_link.cc"
    "${CMAKE_SOURCE_DIR}/src/main/address_policy.cc"
    "${CMAKE_SOURCE_DIR}/src/main/agent_context.cc"
    "${CMAKE_SOURCE_DIR}/src/main/agent_navigation.cc"
    "${CMAKE_SOURCE_DIR}/src/main/local_page.cc"
    ${ISLAND_LOCAL_PAGE_SOURCES}
    "${CMAKE_SOURCE_DIR}/src/main/app_resources.cc"
    "${CMAKE_SOURCE_DIR}/src/main/bookmark_import.cc"
    "${CMAKE_SOURCE_DIR}/src/main/bookmark_store.cc"
    "${CMAKE_SOURCE_DIR}/src/main/favorite_tabs.cc"
    "${CMAKE_SOURCE_DIR}/src/main/sidebar_collection.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_import.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_chrome.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_session.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_workflows.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_backup.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_commands.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_print.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_sound.cc"
    "${CMAKE_SOURCE_DIR}/src/main/notice_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_web_data.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_arc_import.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_archive.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_routing.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_suggest.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_research.cc"
    "${CMAKE_SOURCE_DIR}/src/main/cef_address_parser.cc"
    "${CMAKE_SOURCE_DIR}/src/main/cef_content_blocker.cc"
    "${CMAKE_SOURCE_DIR}/src/main/cef_update_fetcher.cc"
    "${CMAKE_SOURCE_DIR}/src/main/command_palette.cc"
    "${CMAKE_SOURCE_DIR}/src/main/command_palette_view.cc"
    "${CMAKE_SOURCE_DIR}/src/main/suggestion_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/content_blocker.cc"
    "${CMAKE_SOURCE_DIR}/src/main/content_blocker_policy.cc"
    "${CMAKE_SOURCE_DIR}/src/main/data_paths.cc"
    "${CMAKE_SOURCE_DIR}/src/main/design_tokens.cc"
    "${CMAKE_SOURCE_DIR}/src/main/displayed_tab.cc"
    "${CMAKE_SOURCE_DIR}/src/main/row_raster.cc"
    "${CMAKE_SOURCE_DIR}/src/main/devtools_bridge.cc"
    "${CMAKE_SOURCE_DIR}/src/main/download_path.cc"
    "${CMAKE_SOURCE_DIR}/src/main/download_guard.cc"
    "${CMAKE_SOURCE_DIR}/src/main/download_list.cc"
    "${CMAKE_SOURCE_DIR}/src/main/downloads_card_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_downloads.cc"
    "${CMAKE_SOURCE_DIR}/src/main/unsaved_probe.cc"
    "${CMAKE_SOURCE_DIR}/src/main/close_card_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_dialogs.cc"
    "${CMAKE_SOURCE_DIR}/src/main/cert_error_page.cc"
    "${CMAKE_SOURCE_DIR}/src/main/page_dialog.cc"
    "${CMAKE_SOURCE_DIR}/src/main/page_dialog_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_site_requests.cc"
    "${CMAKE_SOURCE_DIR}/src/main/site_requests.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_close.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_retire.cc"
    "${CMAKE_SOURCE_DIR}/src/main/icon_catalog.cc"
    "${CMAKE_SOURCE_DIR}/src/main/history_recorder.cc"
    "${CMAKE_SOURCE_DIR}/src/main/agent_commands.cc"
    "${CMAKE_SOURCE_DIR}/src/main/backup.cc"
    "${CMAKE_SOURCE_DIR}/src/main/keymap.cc"
    "${CMAKE_SOURCE_DIR}/src/main/find_bar_model.cc"
    "${CMAKE_SOURCE_DIR}/src/main/page_fullscreen.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_fullscreen.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_sleep.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_rename.cc"
    "${CMAKE_SOURCE_DIR}/src/main/site_permissions.cc"
    "${CMAKE_SOURCE_DIR}/src/main/permission_prompts.cc"
    "${CMAKE_SOURCE_DIR}/src/main/permission_card_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_permissions.cc"
    "${CMAKE_SOURCE_DIR}/src/main/cheatsheet_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/find_bar_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/reader_mode.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_find_reader.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_history.cc"
    "${CMAKE_SOURCE_DIR}/src/main/navigation_state.cc"
    "${CMAKE_SOURCE_DIR}/src/main/peek_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/link_open_policy.cc"
    "${CMAKE_SOURCE_DIR}/src/main/prefs_store.cc"
    "${CMAKE_SOURCE_DIR}/src/main/app_icon.cc"
    "${CMAKE_SOURCE_DIR}/src/main/collect_prompt.cc"
    "${CMAKE_SOURCE_DIR}/src/main/report_store.cc"
    "${CMAKE_SOURCE_DIR}/src/main/tab_archive.cc"
    "${CMAKE_SOURCE_DIR}/src/main/research_prompt.cc"
    "${CMAKE_SOURCE_DIR}/src/main/table_export.cc"
    "${CMAKE_SOURCE_DIR}/src/main/search_palette.cc"
    "${CMAKE_SOURCE_DIR}/src/main/search_palette_model.cc"
    "${CMAKE_SOURCE_DIR}/src/main/search_engine.cc"
    "${CMAKE_SOURCE_DIR}/src/main/site_search.cc"
    "${CMAKE_SOURCE_DIR}/src/main/system_locale.cc"
    "${CMAKE_SOURCE_DIR}/src/main/search_provider.cc"
    "${CMAKE_SOURCE_DIR}/src/main/start_tiles.cc"
    "${CMAKE_SOURCE_DIR}/src/main/session_save_scheduler.cc"
    "${CMAKE_SOURCE_DIR}/src/main/session_store.cc"
    "${CMAKE_SOURCE_DIR}/src/main/sha256.cc"
    "${CMAKE_SOURCE_DIR}/src/main/sidebar_state.cc"
    "${CMAKE_SOURCE_DIR}/src/main/space.cc"
    "${CMAKE_SOURCE_DIR}/src/main/certificate_policy.cc"
    "${CMAKE_SOURCE_DIR}/src/main/space_routing.cc"
    "${CMAKE_SOURCE_DIR}/src/main/project_runs.cc"
    "${CMAKE_SOURCE_DIR}/src/main/project_workflow.cc"
    "${CMAKE_SOURCE_DIR}/src/main/workspace.cc"
    "${CMAKE_SOURCE_DIR}/src/main/space_menu.cc"
    "${CMAKE_SOURCE_DIR}/src/main/space_rename_overlay.cc"
    "${CMAKE_SOURCE_DIR}/src/main/welcome_flow.cc"
    "${CMAKE_SOURCE_DIR}/src/main/startup_options.cc"
    "${CMAKE_SOURCE_DIR}/src/main/dev_capture.cc"
    "${CMAKE_SOURCE_DIR}/src/main/island_app.cc"
    "${CMAKE_SOURCE_DIR}/src/main/remote_debugging.cc"
    "${CMAKE_SOURCE_DIR}/src/main/relaunch_args.cc"
    "${CMAKE_SOURCE_DIR}/src/main/browser_window_relaunch.cc"
    "${CMAKE_SOURCE_DIR}/src/main/tab.cc"
    "${CMAKE_SOURCE_DIR}/src/main/updater.cc"
    "${CMAKE_SOURCE_DIR}/src/main/web_color_scheme.cc"
    "${CMAKE_SOURCE_DIR}/src/main/web_data.cc"
    "${CMAKE_SOURCE_DIR}/src/main/window_agent_host.cc"
)

target_compile_features(island_tests PRIVATE cxx_std_20)
target_compile_definitions(island_tests PRIVATE
    ISLAND_TEST_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures")
target_compile_options(island_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_include_directories(island_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/main"
                           "${CMAKE_SOURCE_DIR}/tests" "${CEF_ROOT}")
target_link_libraries(island_tests PRIVATE libcef_dll_wrapper ${CEF_STANDARD_LIBS} GTest::gtest_main
                      island_agent island_search island_content_blocker_ffi)
target_compile_definitions(island_tests PRIVATE
                           ISLAND_ARC_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/arc")
if(SQLite3_FOUND)
    target_compile_definitions(island_tests PRIVATE ISLAND_HAS_SQLITE3=1)
    target_link_libraries(island_tests PRIVATE SQLite::SQLite3)
endif()

# Compile the exact same wrapper without the Rust definition to prove the
# no-toolchain build remains an allow-all stub even when the main build has
# content blocking enabled.
add_executable(island_content_blocker_stub_tests
    content_blocker_stub_test.cpp
    "${CMAKE_SOURCE_DIR}/src/main/content_blocker.cc"
)
target_compile_features(island_content_blocker_stub_tests PRIVATE cxx_std_20)
target_include_directories(island_content_blocker_stub_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/main")
target_link_libraries(island_content_blocker_stub_tests PRIVATE GTest::gtest_main)
gtest_discover_tests(island_content_blocker_stub_tests)
# browser_window.cc references the platform bookmark-import and clipboard seams, so
# mirror src/main's split.
if(APPLE)
    target_sources(island_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/main/macos/bookmark_import_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/clipboard_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/dock_icon_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/fullscreen_hint_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/keymap_menu_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/media_access_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/mouse_down_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/open_external_mac.mm"
        "${CMAKE_SOURCE_DIR}/src/main/macos/reveal_file_mac.mm"
                    "${CMAKE_SOURCE_DIR}/src/main/macos/page_card_mac.mm"
                    keymap_menu_mac_test.mm)
    target_link_libraries(island_tests PRIVATE "-framework QuartzCore" "-framework AVFoundation")
    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/main/macos/media_access_mac.mm"
                                "${CMAKE_SOURCE_DIR}/src/main/macos/fullscreen_hint_mac.mm"
                                "${CMAKE_SOURCE_DIR}/src/main/macos/dock_icon_mac.mm"
                                "${CMAKE_SOURCE_DIR}/src/main/macos/mouse_down_mac.mm"
                                "${CMAKE_SOURCE_DIR}/src/main/macos/page_card_mac.mm"
                                PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
    target_sources(island_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/main/bookmark_import_stub.cc"
                    "${CMAKE_SOURCE_DIR}/src/main/clipboard_stub.cc")
    if(WIN32)
        target_sources(island_tests PRIVATE
                       "${CMAKE_SOURCE_DIR}/src/main/windows/open_external_win.cc"
                       "${CMAKE_SOURCE_DIR}/src/main/windows/reveal_file_win.cc"
                       "${CMAKE_SOURCE_DIR}/src/main/windows/system_appearance_win.cc")
    else()
        target_sources(island_tests PRIVATE
                       "${CMAKE_SOURCE_DIR}/src/main/linux/open_external_linux.cc"
                       "${CMAKE_SOURCE_DIR}/src/main/linux/reveal_file_linux.cc"
                       "${CMAKE_SOURCE_DIR}/src/main/linux/system_appearance_linux.cc")
    endif()
endif()
if(NOT APPLE)
    target_link_libraries(island_tests PRIVATE libcef_lib)
endif()
if(WIN32)
    # browser_chrome_contract_test.cpp pulls in CEF headers that call std::min/
    # std::max; without these defines windows.h's min/max macros clobber them.
    target_compile_definitions(island_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

gtest_discover_tests(island_tests)

add_executable(island_resource_tests
    resources/app_resources_test.cc
    "${CMAKE_SOURCE_DIR}/src/main/app_resources.cc"
)
target_compile_features(island_resource_tests PRIVATE cxx_std_20)
target_include_directories(island_resource_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/main")
add_test(NAME ResourcePaths COMMAND island_resource_tests)

if(APPLE)
    add_executable(island_cef_tests MACOSX_BUNDLE
        cef_address_parser_test.cpp
        web_color_scheme_cef_test.cpp
        certificate_policy_cef_test.cpp
        "${CMAKE_SOURCE_DIR}/src/main/certificate_policy.cc"
        "${CMAKE_SOURCE_DIR}/src/main/web_color_scheme.cc"
        "${CMAKE_SOURCE_DIR}/src/main/address_policy.cc"
        "${CMAKE_SOURCE_DIR}/src/main/cef_address_parser.cc"
    )
else()
    add_executable(island_cef_tests
        cef_address_parser_test.cpp
        web_color_scheme_cef_test.cpp
        certificate_policy_cef_test.cpp
        "${CMAKE_SOURCE_DIR}/src/main/certificate_policy.cc"
        "${CMAKE_SOURCE_DIR}/src/main/web_color_scheme.cc"
        "${CMAKE_SOURCE_DIR}/src/main/address_policy.cc"
        "${CMAKE_SOURCE_DIR}/src/main/cef_address_parser.cc"
    )
endif()
target_compile_features(island_cef_tests PRIVATE cxx_std_20)
target_include_directories(island_cef_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/main" "${CEF_ROOT}")
target_link_libraries(island_cef_tests PRIVATE libcef_dll_wrapper ${CEF_STANDARD_LIBS} GTest::gtest)
if(NOT APPLE)
    target_link_libraries(island_cef_tests PRIVATE libcef_lib)
endif()
SET_EXECUTABLE_TARGET_PROPERTIES(island_cef_tests)
if(APPLE)
    add_custom_command(
        TARGET island_cef_tests
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:island_cef_tests>/Contents/Frameworks"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CEF_BINARY_DIR}/Chromium Embedded Framework.framework"
            "$<TARGET_BUNDLE_DIR:island_cef_tests>/Contents/Frameworks/Chromium Embedded Framework.framework"
        VERBATIM
    )
else()
    # Unlike the packaged browser target, nothing else stages the CEF runtime
    # beside this test binary. Without both, CefInitialize either fails to
    # start the process (missing binaries: STATUS_DLL_NOT_FOUND on Windows /
    # missing .so on Linux) or starts and immediately fails to load ICU data
    # (missing resources: icudtl.dat, *.pak).
    COPY_FILES(island_cef_tests "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "$<TARGET_FILE_DIR:island_cef_tests>")
    COPY_FILES(island_cef_tests "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "$<TARGET_FILE_DIR:island_cef_tests>")
    if(OS_LINUX)
        set_target_properties(island_cef_tests PROPERTIES
            BUILD_WITH_INSTALL_RPATH TRUE
            INSTALL_RPATH "$ORIGIN"
        )
    endif()
endif()
# Concurrent macOS CEF initializations can be routed to an existing test process.
if(APPLE)
    gtest_discover_tests(island_cef_tests PROPERTIES RESOURCE_LOCK macos_cef_startup)
else()
    gtest_discover_tests(island_cef_tests)
endif()

include(GoogleTest)

add_executable(island_search_tests
    search/benchmark_corpus_test.cpp
    search/block_cache_test.cpp
    search/byte_lru_cache_test.cpp
    search/mem_sampler_test.cpp
    search/membench_checkpoints_test.cpp
    search/memtable_test.cpp
    search/query_parser_test.cpp
    search/ranker_test.cpp
    search/search_ci_contract_test.cpp
    search/search_index_test.cpp
    search/segment_test.cpp
    search/tokenizer_test.cpp
    search/varint_crc32c_test.cpp
    "${CMAKE_SOURCE_DIR}/bench/search/benchmark_corpus.cc"
)
target_compile_features(island_search_tests PRIVATE cxx_std_20)
target_compile_options(island_search_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
# benchmark_corpus_test.cpp includes search/benchmark_corpus.h, which lives
# under bench/search/, so expose the bench/ root for that include form.
target_include_directories(island_search_tests PRIVATE "${CMAKE_SOURCE_DIR}/bench")
target_link_libraries(island_search_tests PRIVATE island_search GTest::gtest_main)
target_compile_definitions(island_search_tests
    PRIVATE ISLAND_SEARCH_REPO_ROOT="${CMAKE_SOURCE_DIR}")
gtest_discover_tests(island_search_tests)

# Self-contained standalone regression harness with its own main(); not part
# of the GTest tree.
add_executable(island_search_posting_codec_harness
    search/posting_codec_test.cpp
)
target_compile_features(island_search_posting_codec_harness PRIVATE cxx_std_20)
target_link_libraries(island_search_posting_codec_harness PRIVATE island_search)
add_test(NAME PostingCodecStandaloneHarness COMMAND island_search_posting_codec_harness)
