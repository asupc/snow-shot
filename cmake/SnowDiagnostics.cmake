set(SNOW_DIAGNOSTICS_NATIVE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostics/native")
if(WIN32 OR APPLE)
    find_package(crashpad CONFIG REQUIRED)
    find_program(SNOW_CRASHPAD_HANDLER NAMES crashpad_handler
        PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/crashpad"
              "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools"
        NO_DEFAULT_PATH REQUIRED)
endif()

set(_snow_bridge_source "${SNOW_DIAGNOSTICS_NATIVE_DIR}/diagnosticsbridge.cpp")
if(APPLE)
    set(_snow_bridge_source "${SNOW_DIAGNOSTICS_NATIVE_DIR}/diagnosticsbridge_macos.cpp")
endif()
add_library(snow_shot_crash_bridge STATIC "${_snow_bridge_source}")
if(APPLE)
    target_link_libraries(snow_shot_crash_bridge PUBLIC crashpad::crashpad)
endif()
target_include_directories(snow_shot_crash_bridge PUBLIC "${SNOW_DIAGNOSTICS_NATIVE_DIR}")
if(WIN32)
    target_link_libraries(snow_shot_crash_bridge PUBLIC crashpad::crashpad dbghelp winhttp rpcrt4 version)
endif()

execute_process(COMMAND git rev-parse --short=12 HEAD
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE SNOW_DIAGNOSTICS_REVISION
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT SNOW_DIAGNOSTICS_REVISION)
    set(SNOW_DIAGNOSTICS_REVISION unknown)
endif()
target_compile_definitions(snow_shot_crash_bridge PRIVATE
    SNOW_DIAGNOSTICS_BUILD="$<CONFIG>" SNOW_DIAGNOSTICS_REVISION="${SNOW_DIAGNOSTICS_REVISION}")
add_library(snow_shot_diagnostics STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/diagnostics/diagnostics.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostics/diagnostics.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostics/crashcollector.cpp")
target_include_directories(snow_shot_diagnostics PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(snow_shot_diagnostics PUBLIC Qt6::Core
    PRIVATE snow_shot_crash_bridge MINIZIP::minizip-ng)
if(WIN32)
    target_sources(snow_shot_diagnostics PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostics/windowsevents.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostics/windowssession.cpp")
    target_link_libraries(snow_shot_diagnostics PRIVATE wevtapi)
endif()
if(APPLE)
    target_link_libraries(snow_shot_diagnostics PRIVATE snow_shot_rust_ffi_selector)
endif()
target_compile_definitions(snow_shot_diagnostics PUBLIC QT_MESSAGELOGCONTEXT)
target_compile_definitions(snow_shot_diagnostics PRIVATE
    SNOW_DIAGNOSTICS_VERSION="${SNOW_SHOT_VERSION}"
    SNOW_DIAGNOSTICS_REVISION="${SNOW_DIAGNOSTICS_REVISION}")
if(MSVC)
    target_compile_options(snow_shot_diagnostics PRIVATE $<$<CONFIG:Release>:/Z7>)
    target_compile_options(snow_shot_crash_bridge PRIVATE $<$<CONFIG:Release>:/Z7>)
endif()
