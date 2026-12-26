# Apply before Mini clones the Full targets so both editions use the same policy.
# These libraries contain configuration metadata and infrequent OS/network tasks.
# Mixed settings/storage libraries deliberately keep a speed policy:
# PNG preparation, clipboard decoding and global shortcuts live there.
# Cold UI/service wrappers additionally avoid inline expansion to keep code small.
set(SNOW_SHOT_RELEASE_SIZE_TARGETS
    snow_shot_settings_catalog snow_shot_settings_search
    snow_shot_login_item snow_shot_permissions snow_shot_crash_bridge
    snow_shot_runtime_activity snow_shot_distribution
    snow_shot_canvas_status_readout snow_shot_icons snow_shot_clipboard_files
    snow_shot_main_window_skin snow_shot_file_manager
    snow_shot_system_notification_controller snow_shot_airdrop snow_shot_print
    snow_shot_export_naming snow_shot_export_scheduling snow_shot_export_tasks
    snow_shot_window_presentation)
# Every static library linked into the application must opt into function-level
# linking (/Gy) and LTO (/GL) explicitly: the directory-level CMake IPO variable
# does not initialize INTERPROCEDURAL_OPTIMIZATION_RELEASE on these targets, and
# without it /OPT:REF can only discard whole translation-unit sections.
set(SNOW_SHOT_RELEASE_SPEED_TARGETS
    snow_shot snow_shot_storage snow_shot_settings snow_shot_shortcuts
    snow_shot_window_shortcuts snow_shot_diagnostics
    snow_shot_image_codec snow_shot_image_codec_backend
    snow_shot_presentation_geometry
    snow_shot_macos_clipboard snow_shot_macos_cursor snow_shot_macos_window_platform
    snow_draw_qt snow_image_static snow_canvas_image
    snow_shot_animation_playback snow_shot_canvas_color_sampling
    snow_shot_recording_effects_source snow_shot_selection_raster
    snow_shot_capture_exclusion_composition
    snow_shot_crosshair_cursor snow_shot_wheel_cursor)

# Serialization/import/export do not participate in image processing loops.
set(SNOW_SHOT_RELEASE_SIZE_STORAGE_SOURCES
    src/storage/applicationstorage.cpp
    src/storage/configurationarchive.cpp
    src/storage/configurationstore.cpp
    src/storage/configurationschema.cpp
    src/storage/exportfilename.cpp
    src/storage/exporttasks.cpp
    src/storage/persistedselectioncodec.cpp
    src/storage/persistedwindowgeometry.cpp
    src/storage/screenshotexportvariables.cpp
    src/storage/settingsadapters.cpp
    src/storage/storagedirectorychange.cpp
    src/storage/storagelogging.cpp
    src/storage/storageusagetracker.cpp
    src/storage/timevariables.cpp)

# Settings forms and schema adapters are cold; clipboard code,
# theme rendering and shortcut dispatch stay fast.
set(SNOW_SHOT_RELEASE_SIZE_SETTINGS_SOURCES
    src/presentation/components/actionrow.cpp
    src/presentation/components/formfields.cpp
    src/presentation/components/infotooltipicon.cpp
    src/presentation/components/pagecontainerwidget.cpp
    src/presentation/components/permissionguidewidget.cpp
    src/presentation/components/screenrecordingsettingsdialog.cpp
    src/presentation/components/sectionheaderwidget.cpp
    src/presentation/components/settingscustomwidget.cpp
    src/presentation/components/settingspagewidget.cpp
    src/presentation/components/shortcutconfigurationbutton.cpp
    src/presentation/components/shortcutkeyrow.cpp
    src/presentation/components/storagestatussettingswidget.cpp
    src/presentation/components/toollayouteditor.cpp
    src/presentation/settings/settingsbackend.cpp
    src/presentation/settings/settingsformfield.cpp
    src/presentation/settings/settingsruntimesession.cpp)

# The main executable mixes the shell with the latency-sensitive capture UI.
# Dialogs, tray menu construction and toolbar style builders are cold UI code;
# capture controllers, canvas renderers and pixel pipelines remain on speed.
set(SNOW_SHOT_RELEASE_SIZE_SHELL_SOURCES
    src/app/applicationrestart.cpp
    src/presentation/components/contentcardwidget.cpp
    src/presentation/components/maincontentheaderwidget.cpp
    src/presentation/components/sidebarwidget.cpp
    src/presentation/components/titlebarwidget.cpp
    src/presentation/selection/screenshotselectionresizemodalcontent.cpp
    src/presentation/services/imageexporteditor.cpp
    src/presentation/services/screenshotsaveasfiledialog.cpp
    src/presentation/services/systemtraycontroller.cpp
    src/presentation/tools/screenshottoolpalettestylecomponents.cpp
    src/presentation/tools/screenshottoolpalettestylecontrols.cpp)

if(SNOW_SHOT_ENABLE_AGGRESSIVE_RELEASE_OPTIMIZATION OR SNOW_SHOT_RELEASE_STATIC)
    foreach(_target IN LISTS SNOW_SHOT_RELEASE_SPEED_TARGETS SNOW_SHOT_RELEASE_SIZE_TARGETS)
        if(TARGET "${_target}")
            set(_policy speed)
            if(SNOW_APPS_ENABLE_RELEASE_SIZE_OPTIMIZATION AND
               _target IN_LIST SNOW_SHOT_RELEASE_SIZE_TARGETS)
                set(_policy size)
            endif()
            snow_apply_release_options("${_target}" POLICY "${_policy}")
        endif()
    endforeach()

    snow_apply_release_size_sources(snow_shot_storage SOURCES
        ${SNOW_SHOT_RELEASE_SIZE_STORAGE_SOURCES})

    snow_apply_release_size_sources(snow_shot_settings SOURCES
        ${SNOW_SHOT_RELEASE_SIZE_SETTINGS_SOURCES})

    snow_apply_release_size_sources(snow_shot SOURCES
        ${SNOW_SHOT_RELEASE_SIZE_SHELL_SOURCES})

    # Run extra COMDAT folding passes on the final link so identical template
    # instantiations merged by LTCG collapse to a single copy.
    if(MSVC AND TARGET snow_shot AND
       (NOT DEFINED SNOW_APPS_ENABLE_RELEASE_OPTIMIZATION OR SNOW_APPS_ENABLE_RELEASE_OPTIMIZATION))
        target_link_options(snow_shot PRIVATE "$<$<CONFIG:Release>:/OPT:ICF=5>")
    endif()
endif()

if(SNOW_SHOT_BUILD_TESTS)
    add_test(NAME snow-shot-release-optimization-policy-tests
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/test-release-optimization.py")
    set_tests_properties(snow-shot-release-optimization-policy-tests PROPERTIES
        LABELS unit TIMEOUT 60)
    if(WIN32)
        add_test(NAME snow-shot-release-optimization-pch-tests
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/test-release-optimization-pch.py")
        set_tests_properties(snow-shot-release-optimization-pch-tests PROPERTIES
            LABELS "unit;windows" TIMEOUT 120)
    endif()
endif()
