include_guard(DIRECTORY)

function(snow_shot_apply_clipboard_test_resources)
    if(NOT WIN32)
        return()
    endif()

    # The Windows image publisher uses the system clipboard even with the offscreen QPA.
    # Keep every alias of the shared hosts together.
    set(_clipboard_test_families
        "^snow-shot-export-(coordinator|scheduling|queue)-tests$"
        "^snow-shot-clipboard-lifecycle-")
    get_property(_tests DIRECTORY PROPERTY TESTS)
    foreach(_test IN LISTS _tests)
        foreach(_family IN LISTS _clipboard_test_families)
            if(_test MATCHES "${_family}")
                set_property(TEST "${_test}" APPEND PROPERTY RESOURCE_LOCK
                    snow-shot-system-clipboard)
                break()
            endif()
        endforeach()
    endforeach()
endfunction()

# Also cover aliases registered later in the directory or by an included test module.
cmake_language(DEFER CALL snow_shot_apply_clipboard_test_resources)
