cmake_minimum_required(VERSION 3.21)

if(APPLE AND (NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET OR "${CMAKE_OSX_DEPLOYMENT_TARGET}" STREQUAL ""))
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target" FORCE)
endif()

if(WIN32)
    # Match CEF's own CEF_RUNTIME_LIBRARY_FLAG (/MT) so every Windows target -
    # including GoogleTest, fetched below - links the same static CRT. Mixing
    # /MT and /MD across a link line trips LNK2005/LNK2038.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/island_version.cmake")
island_read_version("${CMAKE_CURRENT_SOURCE_DIR}")
project(island_browser VERSION ${ISLAND_VERSION_NUMERIC} LANGUAGES C CXX)
island_add_version_target("${CMAKE_CURRENT_SOURCE_DIR}")
message(STATUS "Island version ${ISLAND_VERSION}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE)
    enable_language(OBJCXX)
    if(CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "12.0")
        message(FATAL_ERROR "Island requires macOS 12.0 or later.")
    endif()
endif()

enable_testing()

set(CEF_ROOT "${CMAKE_SOURCE_DIR}/third_party/cef" CACHE PATH "Path to the CEF binary distribution")

if(NOT EXISTS "${CEF_ROOT}/cmake/cef_macros.cmake")
    message(FATAL_ERROR
        "CEF binary distribution not found at ${CEF_ROOT}.\n"
        "Run scripts/setup_deps.sh before configuring this project.")
endif()

set(ISLAND_FONT_RESOURCE_DIRECTORY "${CMAKE_SOURCE_DIR}/assets/fonts")
set(ISLAND_ICON_RESOURCE_DIRECTORY "${CMAKE_SOURCE_DIR}/resources/island/icons")
set(ISLAND_REQUIRED_FONT_RESOURCES
    Geist-Regular.ttf
    Geist-Medium.ttf
    Geist-SemiBold.ttf
    Geist-Bold.ttf
    GeistMono-Regular.ttf
    GeistMono-Medium.ttf
    GeistMono-SemiBold.ttf
    GeistMono-Bold.ttf
    OFL.txt
    LICENSE.txt
)

set(ISLAND_FONT_RESOURCE_PATHS)
foreach(_resource IN LISTS ISLAND_REQUIRED_FONT_RESOURCES)
    if(NOT EXISTS "${ISLAND_FONT_RESOURCE_DIRECTORY}/${_resource}")
        message(FATAL_ERROR
            "Missing required Geist resource: ${ISLAND_FONT_RESOURCE_DIRECTORY}/${_resource}.\n"
            "Run scripts/setup_deps.sh before configuring this project.")
    endif()
    list(APPEND ISLAND_FONT_RESOURCE_PATHS "${ISLAND_FONT_RESOURCE_DIRECTORY}/${_resource}")
endforeach()

set(ISLAND_ICON_MANIFEST "${ISLAND_ICON_RESOURCE_DIRECTORY}/manifest.json")
set(ISLAND_ICON_LICENSE "${ISLAND_ICON_RESOURCE_DIRECTORY}/LICENSE-LUCIDE-ISC-AND-FEATHER-MIT.txt")
if(NOT EXISTS "${ISLAND_ICON_MANIFEST}" OR NOT EXISTS "${ISLAND_ICON_LICENSE}")
    message(FATAL_ERROR
        "Missing required Island icon manifest or license under ${ISLAND_ICON_RESOURCE_DIRECTORY}.\n"
        "Run tools/icon_pipeline/run.sh verify to diagnose or restore committed icon resources.")
endif()

file(READ "${ISLAND_ICON_MANIFEST}" _island_icon_manifest_json)
string(JSON _island_icon_output_count LENGTH "${_island_icon_manifest_json}" outputs)
if(NOT _island_icon_output_count EQUAL 1080)
    message(FATAL_ERROR
        "Island icon manifest must declare exactly 1080 PNG resources; found ${_island_icon_output_count}.\n"
        "Run tools/icon_pipeline/run.sh verify to diagnose committed icon resources.")
endif()

set(ISLAND_ICON_PNG_RESOURCES)
math(EXPR _island_icon_output_last "${_island_icon_output_count} - 1")
foreach(_index RANGE ${_island_icon_output_last})
    string(JSON _resource GET "${_island_icon_manifest_json}" outputs ${_index} path)
    if(NOT _resource MATCHES "^resources/island/icons/png/[^/]+\\.png$")
        message(FATAL_ERROR "Island icon manifest contains an invalid runtime PNG path: ${_resource}")
    endif()
    if(NOT EXISTS "${CMAKE_SOURCE_DIR}/${_resource}")
        message(FATAL_ERROR
            "Missing declared Island icon resource: ${_resource}.\n"
            "Run tools/icon_pipeline/run.sh verify to diagnose committed icon resources.")
    endif()
    list(APPEND ISLAND_ICON_PNG_RESOURCES "${CMAKE_SOURCE_DIR}/${_resource}")
endforeach()

function(island_stage_chrome_resources target destination)
    add_custom_command(
        TARGET ${target}
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${destination}/fonts"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${destination}/icons/png"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ISLAND_FONT_RESOURCE_PATHS} "${destination}/fonts"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ISLAND_ICON_MANIFEST}" "${ISLAND_ICON_LICENSE}" "${destination}/icons"
        # Keep the Windows post-build command line bounded as the generated icon set grows.
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${ISLAND_ICON_RESOURCE_DIRECTORY}/png" "${destination}/icons/png"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/resources/brand/app-icons" "${destination}/icons/app"
        VERBATIM
    )
endfunction()

if(NOT DEFINED PROJECT_ARCH AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
   CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    # third_party/cef/cmake/cef_variables.cmake only recognizes a host processor
    # literally named "arm64" (as macOS reports it). Linux reports "aarch64",
    # so without this it silently falls back to x86_64 flags such as -m64.
    set(PROJECT_ARCH "arm64")
endif()

# Kept for the standalone src/search lane and compatibility with existing
# configure commands. The browser now always builds and links island_search.
option(ISLAND_ENABLE_SEARCH "Enable search modules (always on in browser-root builds)" OFF)

# Brave's adblock-rust engine is optional so contributors without a Rust
# toolchain still get a complete browser build with a no-op C++ implementation.
find_program(ISLAND_CARGO_EXECUTABLE cargo)
if(ISLAND_CARGO_EXECUTABLE)
    set(_island_content_blocker_default ON)
else()
    set(_island_content_blocker_default OFF)
endif()
option(ISLAND_ENABLE_CONTENT_BLOCKER "Build the native ad/tracker blocker" ${_island_content_blocker_default})

if(ISLAND_ENABLE_CONTENT_BLOCKER)
    if(NOT ISLAND_CARGO_EXECUTABLE)
        message(FATAL_ERROR
            "ISLAND_ENABLE_CONTENT_BLOCKER=ON requires cargo and rustc. Install Rust or configure with -DISLAND_ENABLE_CONTENT_BLOCKER=OFF.")
    endif()

    if(APPLE)
        if(CMAKE_OSX_ARCHITECTURES MATCHES ";")
            message(FATAL_ERROR "The Rust content blocker requires a single CMAKE_OSX_ARCHITECTURES value per build.")
        elseif(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64" OR
               (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64"))
            set(ISLAND_RUST_TARGET "x86_64-apple-darwin")
        else()
            set(ISLAND_RUST_TARGET "aarch64-apple-darwin")
        endif()
        set(ISLAND_RUST_STATICLIB "libisland_content_blocker_ffi.a")
    elseif(WIN32)
        if(CMAKE_GENERATOR_PLATFORM MATCHES "^(ARM64|arm64)$" OR
           CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
            set(ISLAND_RUST_TARGET "aarch64-pc-windows-msvc")
        else()
            set(ISLAND_RUST_TARGET "x86_64-pc-windows-msvc")
        endif()
        set(ISLAND_RUST_STATICLIB "island_content_blocker_ffi.lib")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
            set(ISLAND_RUST_TARGET "aarch64-unknown-linux-gnu")
        else()
            set(ISLAND_RUST_TARGET "x86_64-unknown-linux-gnu")
        endif()
        set(ISLAND_RUST_STATICLIB "libisland_content_blocker_ffi.a")
    endif()

    set(ISLAND_CONTENT_BLOCKER_MANIFEST
        "${CMAKE_SOURCE_DIR}/src/content_blocker_ffi/Cargo.toml")
    set(ISLAND_CONTENT_BLOCKER_ARCHIVE
        "${CMAKE_BINARY_DIR}/cargo/${ISLAND_RUST_TARGET}/release/${ISLAND_RUST_STATICLIB}")
    add_custom_command(
        OUTPUT "${ISLAND_CONTENT_BLOCKER_ARCHIVE}"
        COMMAND "${ISLAND_CARGO_EXECUTABLE}" build --release --locked
                --manifest-path "${ISLAND_CONTENT_BLOCKER_MANIFEST}"
                --target "${ISLAND_RUST_TARGET}"
                --target-dir "${CMAKE_BINARY_DIR}/cargo"
        DEPENDS
            "${ISLAND_CONTENT_BLOCKER_MANIFEST}"
            "${CMAKE_SOURCE_DIR}/src/content_blocker_ffi/Cargo.lock"
            "${CMAKE_SOURCE_DIR}/src/content_blocker_ffi/src/lib.rs"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/src/content_blocker_ffi"
        COMMENT "Building Brave adblock-rust content blocker (${ISLAND_RUST_TARGET})"
        VERBATIM
    )
    add_custom_target(island_content_blocker_rust DEPENDS "${ISLAND_CONTENT_BLOCKER_ARCHIVE}")
    add_library(island_content_blocker_ffi INTERFACE)
    add_dependencies(island_content_blocker_ffi island_content_blocker_rust)
    target_compile_definitions(island_content_blocker_ffi INTERFACE ISLAND_ENABLE_CONTENT_BLOCKER=1)
    target_link_libraries(island_content_blocker_ffi INTERFACE "${ISLAND_CONTENT_BLOCKER_ARCHIVE}")
    if(APPLE)
        target_link_libraries(island_content_blocker_ffi INTERFACE
            "-framework CoreFoundation" "-framework Security" "-framework SystemConfiguration"
            iconv resolv)
    elseif(WIN32)
        target_link_libraries(island_content_blocker_ffi INTERFACE
            advapi32 bcrypt ntdll synchronization userenv ws2_32)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(island_content_blocker_ffi INTERFACE dl m pthread)
    endif()
    message(STATUS "Native content blocker: ON (${ISLAND_RUST_TARGET})")
else()
    add_library(island_content_blocker_ffi INTERFACE)
    message(STATUS "Native content blocker: OFF (no-op implementation)")
endif()

list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)

# Embed the built-in pages (src/main/pages/*.html) and the reader assets (src/main/reader/) as byte
# arrays (string literals hit MSVC's length limit). Reconfigures when a page changes. A page
# may carry the line "// @@ISLAND_MARKDOWN@@": it is replaced by the shared safe
# Markdown renderer in src/main/pages/markdown.js (pages cannot load scripts, so
# the module is inlined here, once per page that renders agent text).
set(ISLAND_MARKDOWN_JS "${CMAKE_SOURCE_DIR}/src/main/pages/markdown.js")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ISLAND_MARKDOWN_JS}")
file(READ "${ISLAND_MARKDOWN_JS}" ISLAND_MARKDOWN_SOURCE)
string(REGEX REPLACE "\n+$" "" ISLAND_MARKDOWN_SOURCE "${ISLAND_MARKDOWN_SOURCE}")
# Settings carries the app icon previews inline for the same reason.
set(ISLAND_ICON_PREVIEWS_JS "${CMAKE_SOURCE_DIR}/resources/brand/app-icon-previews.js")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ISLAND_ICON_PREVIEWS_JS}")
file(READ "${ISLAND_ICON_PREVIEWS_JS}" ISLAND_ICON_PREVIEWS_SOURCE)
string(REGEX REPLACE "\n+$" "" ISLAND_ICON_PREVIEWS_SOURCE "${ISLAND_ICON_PREVIEWS_SOURCE}")
set(ISLAND_LOCAL_PAGE_SOURCES)
foreach(_island_page IN ITEMS "pages/agent.html:AgentPageHtml" "pages/settings.html:SettingsPageHtml"
                              "pages/tab_overview.html:TabOverviewPageHtml"
                              "pages/bookmarks.html:BookmarksPageHtml"
                              "pages/history.html:HistoryPageHtml"
                              "pages/start.html:StartPageHtml"
                              "pages/report.html:ReportPageHtml"
                              "pages/plan.html:PlanPageHtml"
                              "reader/reader_page.html:ReaderPageHtml"
                              "reader/reader_extract.js:ReaderExtractScript")
    string(REPLACE ":" ";" _island_page "${_island_page}")
    list(GET _island_page 0 ISLAND_PAGE_FILE)
    list(GET _island_page 1 ISLAND_PAGE_FUNCTION)
    set(_island_page_html "${CMAKE_SOURCE_DIR}/src/main/${ISLAND_PAGE_FILE}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_island_page_html}")
    file(READ "${_island_page_html}" _island_page_text)
    string(REPLACE "  // @@ISLAND_MARKDOWN@@" "${ISLAND_MARKDOWN_SOURCE}" _island_page_text
                   "${_island_page_text}")
    string(REPLACE "  // @@ISLAND_APP_ICON_PREVIEWS@@" "${ISLAND_ICON_PREVIEWS_SOURCE}"
                   _island_page_text "${_island_page_text}")
    set(_island_page_built "${CMAKE_BINARY_DIR}/generated/pages/${ISLAND_PAGE_FILE}")
    set(_island_page_previous "")
    if(EXISTS "${_island_page_built}")
        file(READ "${_island_page_built}" _island_page_previous)
    endif()
    if(NOT _island_page_previous STREQUAL _island_page_text)
        file(WRITE "${_island_page_built}" "${_island_page_text}")
    endif()
    file(READ "${_island_page_built}" _island_page_hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ISLAND_PAGE_BYTES "${_island_page_hex}")
    set(_island_page_cc "${CMAKE_BINARY_DIR}/generated/local_page_html_${ISLAND_PAGE_FUNCTION}.cc")
    configure_file("${CMAKE_SOURCE_DIR}/cmake/local_page_html.cc.in" "${_island_page_cc}" @ONLY)
    list(APPEND ISLAND_LOCAL_PAGE_SOURCES "${_island_page_cc}")
endforeach()

add_subdirectory(tests)

# The AI-agent kernel (MCP tools endpoint, ACP client) is CEF-free and always
# built; src/main links it.
add_subdirectory(src/agent)

# The on-device search kernel is pure C++20 and is now a browser dependency.
# src/search still requires ISLAND_ENABLE_SEARCH=ON when configured directly.
add_subdirectory(src/search)

if(NOT APPLE AND NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Island Phase 0 supports Apple, Windows, and Linux hosts only.")
endif()

add_subdirectory(src/main)
