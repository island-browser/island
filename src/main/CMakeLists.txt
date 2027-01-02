add_subdirectory("${CEF_LIBCEF_DLL_WRAPPER_PATH}" libcef_dll_wrapper)
find_package(SQLite3 QUIET)

add_library(island_browser_core STATIC
    ${ISLAND_LOCAL_PAGE_SOURCES}
    address_bar_model.cc
    address_suggestions.cc
    address_input.cc
    address_list.cc
    clean_link.cc
    agent_context.cc
    agent_navigation.cc
    local_page.cc
    address_policy.cc
    app_icon.cc
    app_resources.cc
    bookmark_import.cc
    bookmark_store.cc
    favorite_tabs.cc
    sidebar_collection.cc
    browser_import.cc
    app_runtime.cc
    browser_chrome.cc
    browser_window.cc
    certificate_policy.cc
    browser_window_session.cc
    browser_window_workflows.cc
    browser_window_backup.cc
    browser_window_commands.cc
    browser_window_print.cc
    browser_window_sound.cc
    notice_overlay.cc
    browser_window_web_data.cc
    browser_window_arc_import.cc
    browser_window_archive.cc
    browser_window_routing.cc
    browser_window_suggest.cc
    browser_window_research.cc
    cef_address_parser.cc
    cef_content_blocker.cc
    cef_update_fetcher.cc
    command_palette.cc
    command_palette_view.cc
    suggestion_overlay.cc
    content_blocker.cc
    content_blocker_policy.cc
    design_tokens.cc
    displayed_tab.cc
    row_raster.cc
    devtools_bridge.cc
    download_path.cc
    download_guard.cc
    download_list.cc
    downloads_card_overlay.cc
    browser_window_downloads.cc
    unsaved_probe.cc
    close_card_overlay.cc
    browser_window_dialogs.cc
    cert_error_page.cc
    page_dialog.cc
    page_dialog_overlay.cc
    browser_window_site_requests.cc
    site_requests.cc
    browser_window_close.cc
    browser_window_retire.cc
    icon_catalog.cc
    history_recorder.cc
    agent_commands.cc
    backup.cc
    island_app.cc
    remote_debugging.cc
    relaunch_args.cc
    browser_window_relaunch.cc
    keymap.cc
    find_bar_model.cc
    page_fullscreen.cc
    browser_window_fullscreen.cc
    browser_window_sleep.cc
    browser_window_rename.cc
    site_permissions.cc
    permission_prompts.cc
    permission_card_overlay.cc
    browser_window_permissions.cc
    cheatsheet_overlay.cc
    find_bar_overlay.cc
    reader_mode.cc
    browser_window_find_reader.cc
    browser_window_history.cc
    navigation_state.cc
    prefs_store.cc
    collect_prompt.cc
    data_paths.cc
    report_store.cc
    tab_archive.cc
    research_prompt.cc
    table_export.cc
    search_palette.cc
    search_palette_model.cc
    search_engine.cc
    site_search.cc
    system_locale.cc
    search_provider.cc
    start_tiles.cc
    session_save_scheduler.cc
    session_store.cc
    sha256.cc
    sidebar_state.cc
    space.cc
    space_routing.cc
    project_runs.cc
    project_workflow.cc
    workspace.cc
    peek_overlay.cc
    space_menu.cc
    link_open_policy.cc
    space_rename_overlay.cc
    startup_options.cc
    dev_capture.cc
    welcome_flow.cc
    web_color_scheme.cc
    web_data.cc
    window_agent_host.cc
    tab.cc
    updater.cc
)
target_compile_features(island_browser_core PUBLIC cxx_std_20)
# MSVC reads sources in the ANSI code page unless told otherwise, which turns the
# UTF-8 literals (em dashes in titles, Cyrillic test names) into mojibake.
target_compile_options(island_browser_core PUBLIC $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_include_directories(island_browser_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(island_browser_core PRIVATE libcef_dll_wrapper)
if(SQLite3_FOUND)
    target_compile_definitions(island_browser_core PRIVATE ISLAND_HAS_SQLITE3=1)
    target_link_libraries(island_browser_core PRIVATE SQLite::SQLite3)
endif()
target_link_libraries(island_browser_core PUBLIC island_agent island_search island_content_blocker_ffi)
SET_LIBRARY_TARGET_PROPERTIES(island_browser_core)

if(APPLE)

    target_sources(island_browser_core PRIVATE macos/bookmark_import_mac.mm
                                               macos/clipboard_mac.mm
                                               macos/dock_icon_mac.mm
                                               macos/fullscreen_hint_mac.mm
                                               macos/font_registry_mac.mm
                                               macos/keymap_menu_mac.mm
                                               macos/media_access_mac.mm
                                               macos/mouse_down_mac.mm
                                               macos/open_external_mac.mm
                                               macos/page_card_mac.mm
                                               macos/reveal_file_mac.mm)
    set_source_files_properties(macos/media_access_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(macos/dock_icon_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(macos/mouse_down_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(macos/page_card_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(macos/fullscreen_hint_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(island_browser_core PRIVATE "-framework CoreFoundation" "-framework CoreText"
                          "-framework Cocoa" "-framework QuartzCore" "-framework AVFoundation")

    set(CEF_TARGET island_browser)
    set(CEF_HELPER_TARGET island_browser_Helper)
    set(CEF_HELPER_OUTPUT_NAME "island_browser Helper")
    SET_CEF_TARGET_OUT_DIR()
    set(CEF_TARGET_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CEF_TARGET_OUT_DIR}")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CEF_TARGET_OUT_DIR}")

    set(CEF_APP "${CEF_TARGET_OUT_DIR}/${CEF_TARGET}.app")
    set(EXECUTABLE_NAME "${CEF_TARGET}")
    set(PRODUCT_NAME "Island")

    # The app icon (CFBundleIconFile "island" in Info.plist.in); generated by scripts/brand_icons.py.
    set(ISLAND_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/macos/island.icns")
    set_source_files_properties("${ISLAND_APP_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

    # Liquid Glass (macOS 26+): resources/brand/Island.icon compiled by actool into Assets.car,
    # named by CFBundleIconName, which Info.plist carries only when Assets.car is built.
    # Without an actool from Xcode 26 or later, or when it keeps failing, the bundle ships the
    # .icns only, with one warning. ISLAND_GLASS_REQUIRED (ci.yml) makes that an error.
    set(ISLAND_GLASS_ICON "${CMAKE_SOURCE_DIR}/resources/brand/Island.icon")
    set(_island_actool_ok FALSE)
    set(ISLAND_ICON_NAME_ENTRY "")
    # ISLAND_ACTOOL takes the icon compiler from another Xcode without changing the C++ compiler.
    set(ISLAND_ACTOOL "" CACHE FILEPATH "actool of Xcode 26 or later, if not the selected Xcode's")
    set(_island_actool_env "")
    if(ISLAND_ACTOOL)
        set(_island_actool "${ISLAND_ACTOOL}")
        set(_island_actool_status 0)
        # <Xcode>/Contents/Developer/usr/bin/actool: it needs its own Developer directory.
        get_filename_component(_island_developer_dir "${ISLAND_ACTOOL}/../../.." ABSOLUTE)
        set(_island_actool_env ${CMAKE_COMMAND} -E env "DEVELOPER_DIR=${_island_developer_dir}")
    else()
        execute_process(COMMAND xcrun --find actool OUTPUT_VARIABLE _island_actool
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _island_actool_status)
    endif()
    if(_island_actool_status EQUAL 0 AND _island_actool)
        execute_process(COMMAND ${_island_actool_env} "${_island_actool}" --version
            OUTPUT_VARIABLE _island_actool_version ERROR_QUIET)
        string(REGEX MATCH "<key>short-bundle-version</key>[ \t\r\n]*<string>([0-9]+)"
            _island_actool_match "${_island_actool_version}")
        if(_island_actool_match AND CMAKE_MATCH_1 GREATER_EQUAL 26)
            set(_island_actool_ok TRUE)
        endif()
    endif()
    set(ISLAND_GLASS_CAR "")
    if(_island_actool_ok)
        include("${CMAKE_SOURCE_DIR}/cmake/glass_icon.cmake")
        file(GLOB ISLAND_GLASS_INPUTS CONFIGURE_DEPENDS "${ISLAND_GLASS_ICON}/icon.json" "${ISLAND_GLASS_ICON}/Assets/*")
        # Compiled now, so an edited icon configures again.
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ISLAND_GLASS_INPUTS})
        message(STATUS "Compiling the Liquid Glass app icon")
        island_compile_glass_icon(ISLAND_GLASS_CAR
            ICON "${ISLAND_GLASS_ICON}" OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/glass-icon"
            ACTOOL ${_island_actool_env} "${_island_actool}"
            VERIFY xcrun assetutil --info)
        set(_island_glass_problem "actool failed on every attempt")
    elseif(ISLAND_ACTOOL)
        set(_island_glass_problem "ISLAND_ACTOOL is not an actool of Xcode 26 or later: ${ISLAND_ACTOOL}")
    else()
        set(_island_glass_problem "actool from Xcode 26 or later not found")
    endif()
    if(ISLAND_GLASS_CAR)
        set(ISLAND_ICON_NAME_ENTRY "    <key>CFBundleIconName</key>\n    <string>Island</string>\n")
        set_source_files_properties("${ISLAND_GLASS_CAR}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        set(ISLAND_APP_ICON ${ISLAND_APP_ICON} "${ISLAND_GLASS_CAR}")
    elseif(ISLAND_GLASS_REQUIRED)
        message(FATAL_ERROR "No Liquid Glass app icon, and ISLAND_GLASS_REQUIRED is set: "
                            "${_island_glass_problem}")
    else()
        message(WARNING "${_island_glass_problem}: building without the Liquid Glass app icon "
                        "(island.icns only)")
    endif()
    configure_file(Info.plist.in "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)
    add_executable(island_browser MACOSX_BUNDLE main_mac.mm ${ISLAND_APP_ICON})
    target_compile_features(island_browser PRIVATE cxx_std_20)
    target_link_libraries(island_browser PRIVATE island_browser_core ${CEF_STANDARD_LIBS})
    set_target_properties(island_browser PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    )
    SET_EXECUTABLE_TARGET_PROPERTIES(island_browser)
    island_stage_chrome_resources(island_browser "${CEF_APP}/Contents/Resources/island")

    # CEF's copy macro follows existing directory symlinks when recreating them.
    # Restage the generated framework so incremental links match a clean build.
    add_custom_command(TARGET island_browser POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -rf
            "${CEF_APP}/Contents/Frameworks/Chromium Embedded Framework.framework"
        VERBATIM
    )
    COPY_MAC_FRAMEWORK(island_browser "${CEF_BINARY_DIR}" "${CEF_APP}")

    # The Dock tile plug-in shows the chosen app icon while Island is not running.
    add_library(IslandDockTile MODULE macos/dock_tile_plugin.mm app_icon.cc)
    target_compile_features(IslandDockTile PRIVATE cxx_std_20)
    target_compile_options(IslandDockTile PRIVATE -fobjc-arc)
    target_include_directories(IslandDockTile PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(IslandDockTile PRIVATE "-framework Cocoa")
    configure_file(macos/DockTile-Info.plist.in "${CMAKE_CURRENT_BINARY_DIR}/DockTile-Info.plist" @ONLY)
    set_target_properties(IslandDockTile PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION docktileplugin
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/DockTile-Info.plist"
    )
    add_dependencies(island_browser IslandDockTile)
    # A change to the plug-in alone relinks the app, so the copy below runs again.
    set_property(TARGET island_browser APPEND PROPERTY LINK_DEPENDS
        "$<TARGET_FILE:IslandDockTile>" "${CMAKE_CURRENT_BINARY_DIR}/DockTile-Info.plist")
    add_custom_command(
        TARGET island_browser
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:IslandDockTile>"
                "${CEF_APP}/Contents/PlugIns/IslandDockTile.docktileplugin"
        VERBATIM
    )

    foreach(_suffix_list ${CEF_HELPER_APP_SUFFIXES})
        string(REPLACE ":" ";" _suffix_list "${_suffix_list}")
        list(GET _suffix_list 0 _name_suffix)
        list(GET _suffix_list 1 _target_suffix)
        list(GET _suffix_list 2 _plist_suffix)

        set(_helper_target "${CEF_HELPER_TARGET}${_target_suffix}")
        set(_helper_output_name "${CEF_HELPER_OUTPUT_NAME}${_name_suffix}")
        set(EXECUTABLE_NAME "${_helper_output_name}")
        set(PRODUCT_NAME "${_helper_output_name}")
        set(BUNDLE_ID_SUFFIX "${_plist_suffix}")
        configure_file(
            Helper-Info.plist.in
            "${CMAKE_CURRENT_BINARY_DIR}/Helper-Info${_target_suffix}.plist"
            @ONLY
        )

        add_executable(${_helper_target} MACOSX_BUNDLE process_helper_mac.cc)
        target_compile_features(${_helper_target} PRIVATE cxx_std_20)
        target_link_libraries(${_helper_target} PRIVATE libcef_dll_wrapper ${CEF_STANDARD_LIBS})
        add_dependencies(${_helper_target} libcef_dll_wrapper)
        set_target_properties(${_helper_target} PROPERTIES
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Helper-Info${_target_suffix}.plist"
            OUTPUT_NAME "${_helper_output_name}"
        )
        SET_EXECUTABLE_TARGET_PROPERTIES(${_helper_target})

        add_dependencies(island_browser ${_helper_target})
        add_custom_command(
            TARGET island_browser
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CEF_TARGET_OUT_DIR}/${_helper_output_name}.app"
                "${CEF_APP}/Contents/Frameworks/${_helper_output_name}.app"
            VERBATIM
        )
    endforeach()
elseif(WIN32)
    target_sources(island_browser_core PRIVATE windows/font_registry_win.cc windows/system_appearance_win.cc
        windows/open_external_win.cc
        windows/reveal_file_win.cc
                   bookmark_import_stub.cc clipboard_stub.cc)
    target_link_libraries(island_browser_core PRIVATE gdi32)
    include("${CMAKE_SOURCE_DIR}/cmake/platform/windows.cmake")
    island_add_windows_browser_target()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Fontconfig REQUIRED)
    target_sources(island_browser_core PRIVATE linux/font_registry_linux.cc linux/system_appearance_linux.cc
        linux/open_external_linux.cc
        linux/reveal_file_linux.cc
                   bookmark_import_stub.cc clipboard_stub.cc)
    target_link_libraries(island_browser_core PRIVATE Fontconfig::Fontconfig)
    include("${CMAKE_SOURCE_DIR}/cmake/platform/linux.cmake")
    island_add_linux_browser(island_browser)
else()
    message(FATAL_ERROR "src/main requires a supported Island desktop host.")
endif()

# The stdio MCP bridge sits beside the browser binary (Contents/MacOS in the
# app bundle) so ACP agents without MCP-over-HTTP can reach the browser tools.
add_dependencies(island_browser island_mcp_bridge)
add_custom_command(
    TARGET island_browser
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:island_mcp_bridge>"
            "$<TARGET_FILE_DIR:island_browser>"
    VERBATIM
)
