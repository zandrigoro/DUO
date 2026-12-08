# Tests link DUO Core only (plus Qt Test).
function(duo_add_test name)
    qt_add_executable(${name} ${name}.cpp test_support.h)
    # Console program, so the test results show in the log on Windows too.
    set_target_properties(${name} PROPERTIES WIN32_EXECUTABLE OFF MACOSX_BUNDLE OFF)
    target_link_libraries(${name} PRIVATE duo_core Qt6::Test duo_warnings)
    # "-o -,tap": results on stdout in TAP format, so the CI log shows each test and
    # the totals (the plain text logger of Qt 6.12 prints nothing on Windows here).
    add_test(NAME ${name} COMMAND ${name} -o -,tap)
    if(WIN32)
        # Let the test find the Qt DLLs without copying them.
        set_tests_properties(${name} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endfunction()

duo_add_test(tst_window_metrics)
duo_add_test(tst_model)
duo_add_test(tst_target_comparer)
duo_add_test(tst_tab_history)
duo_add_test(tst_folder_sources)
duo_add_test(tst_platform)
duo_add_test(tst_window_layout)
duo_add_test(tst_file_list)
duo_add_test(tst_folder_tree)
duo_add_test(tst_navigation)
duo_add_test(tst_refresh)
duo_add_test(tst_tabs)
duo_add_test(tst_state)
duo_add_test(tst_history)
duo_add_test(tst_transfers)
