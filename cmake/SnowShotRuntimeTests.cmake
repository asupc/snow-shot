# Keep production-kit acceptance independent of QtTest and unrelated UI tests.
# General and focused modes share these declarations and their runtime contracts.
function(snow_shot_add_diagnostics_crash_tests)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-bin")
    if(WIN32 OR APPLE)
        add_executable(snow-shot-diagnostics-crash-tests tests/diagnostics_crash_tests.cpp)
        snow_add_rust_static_library(snow_diagnostics_test
            PACKAGE snow-diagnostics-test
            MANIFEST_DIR "${SNOW_SHOT_CAPTURE_CRATES_DIR}"
            OUTPUT_NAME snow_diagnostics_test
            STRIP_MSVC_DIRECTIVES)
        target_link_libraries(snow-shot-diagnostics-crash-tests PRIVATE snow_diagnostics_test)
        target_link_libraries(snow-shot-diagnostics-crash-tests PRIVATE snow_shot_diagnostics snow_shot_crash_bridge)
        if(APPLE)
            target_link_libraries(snow-shot-diagnostics-crash-tests PRIVATE "-framework CoreVideo")
            set_property(TARGET snow-shot-diagnostics-crash-tests PROPERTY
                SNOW_RUST_BUNDLE_OVERRIDE snow_diagnostics_test)
        endif()
        target_compile_definitions(snow-shot-diagnostics-crash-tests PRIVATE
            SNOW_TEST_CRASHPAD_HANDLER="${SNOW_CRASHPAD_HANDLER}")
        add_test(NAME snow-shot-diagnostics-crash-tests COMMAND snow-shot-diagnostics-crash-tests)
        set_tests_properties(snow-shot-diagnostics-crash-tests PROPERTIES LABELS "unit;crash" TIMEOUT 180)
        if(APPLE)
            set_property(TEST snow-shot-diagnostics-crash-tests APPEND PROPERTY LABELS macos)
        else()
            set_property(TEST snow-shot-diagnostics-crash-tests APPEND PROPERTY LABELS windows)
        endif()
    endif()
endfunction()

if(SNOW_SHOT_BUILD_RUNTIME_TESTS AND NOT SNOW_SHOT_BUILD_TESTS)
    enable_testing()
    snow_shot_add_diagnostics_crash_tests()
endif()
