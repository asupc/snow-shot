snow_embed_sparkle(snow_shot_mini snow_shot_mini.app SnowShotMini)
set_target_properties(snow_shot_mini PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info-mini.plist.in"
    MACOSX_BUNDLE_ICON_FILE snow-shot.icns
    INSTALL_RPATH "@executable_path/../Frameworks" INSTALL_RPATH_USE_LINK_PATH TRUE)
target_sources(snow_shot_mini PRIVATE ${_snow_macos_icons})
foreach(_language IN ITEMS en zh-Hans zh-Hant ru)
    set(_strings "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/mini/${_language}.lproj/InfoPlist.strings")
    set_source_files_properties("${_strings}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/${_language}.lproj")
    target_sources(snow_shot_mini PRIVATE "${_strings}")
endforeach()
target_link_options(snow_shot_mini PRIVATE -Wl,-headerpad_max_install_names)
if(SNOW_SHOT_RELEASE_STATIC AND CMAKE_BUILD_TYPE STREQUAL "Release")
    # The shared OCR worker's dSYM is collected by the Full symbol rule.
    file(READ "${CMAKE_CURRENT_LIST_DIR}/GenerateSnowShotDiagnosticsSymbols.cmake.in" _mini_symbols)
    string(REGEX REPLACE "# Cargo.*$" "" _mini_symbols "${_mini_symbols}")
    string(REPLACE "snow_shot>" "snow_shot_mini>" _mini_symbols "${_mini_symbols}")
    string(REPLACE "snow_shot.dSYM" "snow_shot_mini.dSYM" _mini_symbols "${_mini_symbols}")
    string(CONFIGURE "${_mini_symbols}" _mini_symbols @ONLY)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/GenerateSnowShotMiniDiagnosticsSymbols-$<CONFIG>.cmake"
        CONTENT "${_mini_symbols}")
    add_custom_command(TARGET snow_shot_mini POST_BUILD COMMAND "${CMAKE_COMMAND}" -P
        "${CMAKE_CURRENT_BINARY_DIR}/GenerateSnowShotMiniDiagnosticsSymbols-$<CONFIG>.cmake"
        VERBATIM)
endif()
if(NOT SNOW_MACOS_CODESIGN_IDENTITY STREQUAL "-")
    add_custom_command(TARGET snow_shot_mini POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:snow_shot_mini>"
            "$<TARGET_FILE:snow_shot_mini>.snow-signing"
        COMMAND /usr/bin/codesign --force --sign "${SNOW_MACOS_CODESIGN_IDENTITY}"
            --identifier com.snowshot.snow_shot_mini "$<TARGET_FILE:snow_shot_mini>.snow-signing"
        COMMAND /usr/bin/codesign --verify --strict "$<TARGET_FILE:snow_shot_mini>.snow-signing"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:snow_shot_mini>.snow-signing"
            "$<TARGET_FILE:snow_shot_mini>"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "$<TARGET_FILE:snow_shot_mini>.snow-signing"
        VERBATIM)
endif()
if(NOT SNOW_SHOT_QT_STATIC)
    install(FILES "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>"
        DESTINATION "snow_shot_mini.app/Contents/PlugIns/platforms" COMPONENT SnowShotMini)
endif()
if(SNOW_SHOT_RELEASE_STATIC)
    install(DIRECTORY "${_snow_static_qt_licenses}/"
        DESTINATION "${_mini_datadir}/snow-shot-mini/licenses/third-party/qt" COMPONENT SnowShotMini)
    install(DIRECTORY "${SNOW_FFMPEG_ROOT}/share/"
        DESTINATION "${_mini_datadir}/snow-shot-mini/licenses/third-party/vcpkg"
        COMPONENT SnowShotMini FILES_MATCHING PATTERN copyright)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/SnowRustLicenses.cmake")
snow_install_rust_licenses(
    COMPONENT SnowShotMini
    DESTINATION "snow_shot_mini.app/Contents/Resources/snow-shot-mini/licenses/third-party/cargo"
    TARGETS snow_shot_rust_ffi_bundle)
file(READ "${CMAKE_CURRENT_LIST_DIR}/DeploySnowShotMacOS.cmake.in" _mini_deploy)
string(REPLACE "snow_shot.app" "snow_shot_mini.app" _mini_deploy "${_mini_deploy}")
string(APPEND _mini_deploy [==[
set(SNOW_SHOT_MINI_APP "${_app}")
set(SNOW_SHOT_MINI_STATIC @SNOW_SHOT_RELEASE_STATIC@)
include("@CMAKE_CURRENT_LIST_DIR@/AssertSnowShotMiniMacOSPayload.cmake")
]==])
string(CONFIGURE "${_mini_deploy}" _mini_deploy @ONLY)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/DeploySnowShotMiniMacOS.cmake" "${_mini_deploy}")
install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/DeploySnowShotMiniMacOS.cmake" COMPONENT SnowShotMini)
