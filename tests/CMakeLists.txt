# Tests link DUO Core only (plus Qt Test).
qt_add_executable(tst_window_metrics tst_window_metrics.cpp)
# Console program, so the test results show in the log on Windows too.
set_target_properties(tst_window_metrics PROPERTIES WIN32_EXECUTABLE OFF MACOSX_BUNDLE OFF)
target_link_libraries(tst_window_metrics PRIVATE duo_core Qt6::Test duo_warnings)
# "-o -,tap": results on stdout in TAP format, so the CI log shows each test and
# the totals (the plain text logger of Qt 6.12 prints nothing on Windows here).
add_test(NAME tst_window_metrics COMMAND tst_window_metrics -o -,tap)

if(WIN32)
    # Let the test find the Qt DLLs without copying them.
    set_tests_properties(tst_window_metrics PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
