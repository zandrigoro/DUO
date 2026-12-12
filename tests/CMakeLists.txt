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
        target_sources(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src/app/duo.manifest) # as DUO itself
        # Let the test find the Qt DLLs without copying them.
        set_tests_properties(${name} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endfunction()

duo_add_test(tst_viewer)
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
duo_add_test(tst_file_actions)
duo_add_test(tst_undo)
duo_add_test(tst_hardening)
duo_add_test(tst_copy_file)
duo_add_test(tst_cloud_files)
if(WIN32)
    target_sources(tst_cloud_files PRIVATE windows_cloud_folder.h windows_cloud_folder.cpp)
    target_link_libraries(tst_cloud_files PRIVATE cldapi)
endif()
duo_add_test(tst_clipboard)
duo_add_test(tst_drag)
duo_add_test(tst_selection)
duo_add_test(tst_search)
duo_add_test(tst_filters)
# The texts of docs/TEXTS.md in every translations/duo_*.ts (task 033).
duo_add_test(tst_texts)
target_compile_definitions(tst_texts PRIVATE DUO_TRANSLATIONS_DIR="${PROJECT_SOURCE_DIR}/translations")

# The mouse and the keys of the selection in the two real views (task 023). The only test with
# widgets; it needs no screen (Qt's "offscreen" platform).
duo_add_test(tst_selection_views)
target_sources(tst_selection_views PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app/cell_pixmap_cache.cpp
    ${PROJECT_SOURCE_DIR}/src/app/column_menu.cpp
    ${PROJECT_SOURCE_DIR}/src/app/file_list_view.cpp
    ${PROJECT_SOURCE_DIR}/src/app/icon_list_view.cpp
    ${PROJECT_SOURCE_DIR}/src/app/list_icons.cpp
    ${PROJECT_SOURCE_DIR}/src/app/menu_check_style.cpp
    ${PROJECT_SOURCE_DIR}/src/app/navigation_keys.cpp
    ${PROJECT_SOURCE_DIR}/src/app/selection_look.cpp)
target_include_directories(tst_selection_views PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(tst_selection_views PRIVATE Qt6::Widgets)

# The real window, without a screen: all of the app but main() and the probes. tst_open_files (task
# 027) has a fake launcher, so no program is ever started; tst_drag_window drags files (task 031).
get_target_property(duo_app_sources duo SOURCES)
list(FILTER duo_app_sources INCLUDE REGEX "^[a-z_]+\\.(h|cpp)$")
list(FILTER duo_app_sources EXCLUDE REGEX "^main\\.cpp$|_probe\\.|^startup_|^font_warmup|^titlebar_fonts|^start_workspace")
list(TRANSFORM duo_app_sources PREPEND ${PROJECT_SOURCE_DIR}/src/app/)
foreach(name tst_open_files tst_drag_window tst_search_window)
    duo_add_test(${name})
    target_sources(${name} PRIVATE ${duo_app_sources})
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
    target_link_libraries(${name} PRIVATE Qt6::Widgets)
endforeach()

# The words of the filters by column (task 036), in English and Ukrainian.
duo_add_test(tst_filter_texts)
target_sources(tst_filter_texts PRIVATE ${PROJECT_SOURCE_DIR}/src/app/filter_texts.cpp)
target_include_directories(tst_filter_texts PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
qt_add_lrelease(
    TS_FILES ${PROJECT_SOURCE_DIR}/translations/duo_uk.ts ${PROJECT_SOURCE_DIR}/translations/duo_en.ts
    LRELEASE_TARGET tst_filter_texts_lrelease
    QM_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/i18n_filters
    QM_FILES_OUTPUT_VARIABLE tst_filter_texts_qm)
add_dependencies(tst_filter_texts tst_filter_texts_lrelease)
qt_add_resources(tst_filter_texts "tst_filter_texts_i18n"
    PREFIX "/i18n" BASE ${CMAKE_CURRENT_BINARY_DIR}/i18n_filters FILES ${tst_filter_texts_qm})

# DUO closes cleanly (task 034): the real program, started by the test, ends with 0.
duo_add_test(tst_quit)
add_dependencies(tst_quit duo)
target_compile_definitions(tst_quit PRIVATE DUO_PROGRAM="$<TARGET_FILE:duo>")
if(WIN32)
    target_link_libraries(tst_quit PRIVATE user32)
endif()

# The line of a transfer as it is painted, and the arrow of a submenu (task 030), without a screen.
duo_add_test(tst_transfer_line)
target_sources(tst_transfer_line PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app/file_action_texts.cpp
    ${PROJECT_SOURCE_DIR}/src/app/menu_check_style.cpp
    ${PROJECT_SOURCE_DIR}/src/app/selection_texts.cpp
    ${PROJECT_SOURCE_DIR}/src/app/text_fit.cpp
    ${PROJECT_SOURCE_DIR}/src/app/transfer_line.h
    ${PROJECT_SOURCE_DIR}/src/app/transfer_line.cpp
    ${PROJECT_SOURCE_DIR}/src/app/transfer_looks.h
    ${PROJECT_SOURCE_DIR}/src/app/transfer_looks.cpp
    ${PROJECT_SOURCE_DIR}/src/app/transfer_texts.cpp)
target_include_directories(tst_transfer_line PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(tst_transfer_line PRIVATE Qt6::Widgets)

# The keys (task 022): App code that needs Qt Gui (key events) but no widgets.
duo_add_test(tst_file_keys)
target_sources(tst_file_keys PRIVATE ${PROJECT_SOURCE_DIR}/src/app/navigation_keys.cpp)
target_include_directories(tst_file_keys PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(tst_file_keys PRIVATE Qt6::Gui)

# The result line texts (020-fix-11). TransferTexts is App code but uses Qt Core only (no
# widgets), so this one test compiles that file with DUO Core, and embeds the real .qm files
# so the English plural forms and the Ukrainian translation are checked as the app shows them.
duo_add_test(tst_transfer_texts)
target_sources(tst_transfer_texts PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app/file_action_texts.cpp
    ${PROJECT_SOURCE_DIR}/src/app/selection_texts.cpp
    ${PROJECT_SOURCE_DIR}/src/app/text_fit.cpp
    ${PROJECT_SOURCE_DIR}/src/app/transfer_texts.cpp
    ${PROJECT_SOURCE_DIR}/src/app/transfers_panel_state.cpp)
target_include_directories(tst_transfer_texts PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
qt_add_lrelease(
    TS_FILES ${PROJECT_SOURCE_DIR}/translations/duo_uk.ts ${PROJECT_SOURCE_DIR}/translations/duo_en.ts
    LRELEASE_TARGET tst_transfer_texts_lrelease
    QM_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/i18n
    QM_FILES_OUTPUT_VARIABLE tst_transfer_texts_qm)
add_dependencies(tst_transfer_texts tst_transfer_texts_lrelease)
qt_add_resources(tst_transfer_texts "tst_transfer_texts_i18n"
    PREFIX "/i18n" BASE ${CMAKE_CURRENT_BINARY_DIR}/i18n FILES ${tst_transfer_texts_qm})
