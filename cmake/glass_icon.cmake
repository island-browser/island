# Compiles resources/brand/Island.icon into Assets.car with actool, at configure time, so that
# Info.plist can name the icon only when the file really is there. actool of Xcode 26 now and then
# crashes on a runner, so it is tried several times, each time into an empty folder.

# island_compile_glass_icon(<result var> ICON <dir> OUTPUT_DIR <dir> ACTOOL <command>...
#                           VERIFY <command>... [ATTEMPTS <n>] [PAUSE <seconds>])
# <result var> is the verified Assets.car, or empty when every attempt failed. VERIFY gets the
# compiled file as its last argument and must list the icon named Island.
function(island_compile_glass_icon result)
    cmake_parse_arguments(GLASS "" "ICON;OUTPUT_DIR;ATTEMPTS;PAUSE" "ACTOOL;VERIFY" ${ARGN})
    if(NOT GLASS_ATTEMPTS)
        set(GLASS_ATTEMPTS 8)
    endif()
    if(NOT DEFINED GLASS_PAUSE)
        set(GLASS_PAUSE 10)
    endif()
    set(car "${GLASS_OUTPUT_DIR}/Assets.car")
    file(REMOVE_RECURSE "${GLASS_OUTPUT_DIR}")
    set(${result} "" PARENT_SCOPE)
    foreach(attempt RANGE 1 ${GLASS_ATTEMPTS})
        set(work "${GLASS_OUTPUT_DIR}/attempt-${attempt}")
        file(MAKE_DIRECTORY "${work}")
        execute_process(
            COMMAND ${GLASS_ACTOOL} "${GLASS_ICON}" --compile "${work}"
                --platform macosx --minimum-deployment-target 26.0 --app-icon Island
                --output-partial-info-plist "${work}/partial.plist"
            RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE output TIMEOUT 60)
        set(problem "actool ended with '${status}'")
        if(status STREQUAL "0")
            set(problem "it wrote no Assets.car")
            if(EXISTS "${work}/Assets.car")
                execute_process(COMMAND ${GLASS_VERIFY} "${work}/Assets.car"
                    RESULT_VARIABLE verified OUTPUT_VARIABLE listing ERROR_QUIET TIMEOUT 300)
                set(problem "its Assets.car cannot be read or has no icon named Island")
                if(verified STREQUAL "0" AND listing MATCHES "\"Name\" : \"Island\"")
                    file(RENAME "${work}/Assets.car" "${car}")
                    file(REMOVE_RECURSE "${work}")
                    set(${result} "${car}" PARENT_SCOPE)
                    return()
                endif()
            endif()
        endif()
        file(REMOVE_RECURSE "${work}")
        # A crash starts with many lines from dyld that would fill the part that is kept.
        string(REGEX REPLACE "\ndyld\\[[^\n]* missing from root [^\n]*" "" output "\n${output}")
        string(STRIP "${output}" output)
        string(LENGTH "${output}" length)
        if(length GREATER 2000)
            string(SUBSTRING "${output}" 0 2000 output)
        endif()
        message(STATUS "Liquid Glass icon, attempt ${attempt} of ${GLASS_ATTEMPTS}: ${problem}\n${output}")
        if(attempt LESS GLASS_ATTEMPTS)
            execute_process(COMMAND ${CMAKE_COMMAND} -E sleep ${GLASS_PAUSE})
        endif()
    endforeach()
endfunction()
