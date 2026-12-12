qt_add_executable(duo
    main.cpp
    viewer_probe.cpp
    viewer_probe.h
    viewer.cpp
    viewer.h
    after_first_paint.h
    after_first_paint.cpp
    address_field.h
    address_field.cpp
    bulk_probe.h
    bulk_probe.cpp
    cell_pixmap_cache.h
    cell_pixmap_cache.cpp
    click_probe.h
    click_probe.cpp
    copy_name_box.h
    copy_name_box.cpp
    delete_question.h
    delete_question.cpp
    quit_question.h
    quit_question.cpp
    quit_probe.h
    quit_probe.cpp
    drop_hint.h
    drop_hint.cpp
    drop_target.h
    drop_target.cpp
    file_action_texts.h
    file_action_texts.cpp
    font_warmup.h
    font_warmup.cpp
    file_list_view.h
    file_list_view.cpp
    drop_arrow_button.h
    drop_arrow_button.cpp
    folder_popup.h
    folder_popup.cpp
    history_popup.h
    history_popup.cpp
    history_probe.h
    history_probe.cpp
    name_path_delegate.h
    name_path_delegate.cpp
    popup_replay.cpp
    popup_replay.h
    folder_tree_view.h
    folder_tree_view.cpp
    column_menu.h
    column_menu.cpp
    menu_check_style.h
    menu_check_style.cpp
    icon_list_view.h
    icon_list_view.cpp
    list_icons.h
    list_icons.cpp
    list_probe.h
    list_probe.cpp
    main_window.h
    main_window.cpp
    navigation_button.h
    navigation_button.cpp
    navigation_keys.h
    navigation_keys.cpp
    pane_drop.h
    pane_drop.cpp
    pane_widget.h
    qt_clipboard.h
    pane_widget.cpp
    rename_editor.h
    rename_editor.cpp
    resize_probe.h
    resize_probe.cpp
    selecting_view.h
    selection_look.h
    selection_look.cpp
    selection_texts.h
    selection_texts.cpp
    segment_bar.h
    segment_bar.cpp
    start_workspace.h
    start_workspace.cpp
    tab_bar.h
    tab_bar.cpp
    tab_list_popup.h
    tab_list_popup.cpp
    system_drop.h
    status_message.h
    status_message.cpp
    startup_probe.h
    startup_probe.cpp
    state_probe.h
    state_probe.cpp
    transfer_probe.h
    transfer_probe.cpp
    text_fit.h
    text_fit.cpp
    transfer_attention.h
    transfer_line.h
    transfer_line.cpp
    transfer_looks.h
    transfer_looks.cpp
    transfer_texts.h
    transfer_texts.cpp
    transfer_windows.h
    transfer_windows.cpp
    transfers_panel.h
    transfers_panel.cpp
    transfers_panel_state.h
    transfers_panel_state.cpp
    titlebar_fonts.h
    titlebar_fonts.cpp
    tree_button.h
    tree_button.cpp
    tree_probe.h
    tree_probe.cpp
    refresh_button.h
    refresh_button.cpp
    filter_chips.h
    filter_chips.cpp
    filter_popup.h
    filter_popup.cpp
    filter_texts.h
    filter_texts.cpp
    search_row.h
    search_row.cpp
    search_probe.h
    search_probe.cpp
    view_mode_button.h
    view_mode_button.cpp)

set_target_properties(duo PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON)

if(WIN32)
    target_sources(duo PRIVATE duo.manifest) # instead of the one Qt would add
    target_sources(duo PRIVATE windows_system_drop.cpp)
else()
    target_sources(duo PRIVATE other_system_drop.cpp)
endif()

target_link_libraries(duo PRIVATE duo_core Qt6::Widgets duo_warnings)

# English is the source language (duo_en.ts holds plural forms only);
# Ukrainian is the first full translation. The .qm files are embedded under :/i18n.
qt_add_translations(duo
    TS_FILES ${PROJECT_SOURCE_DIR}/translations/duo_uk.ts
    PLURALS_TS_FILE ${PROJECT_SOURCE_DIR}/translations/duo_en.ts)

if(WIN32)
    # Thin placeholder fonts for Qt's hidden title-bar image (see titlebar_fonts.h).
    # Made by tools/titlebar-font/make_titlebar_fonts.py.
    qt_add_resources(duo "titlebar_fonts"
        PREFIX "/fonts"
        BASE resources/fonts
        FILES
            resources/fonts/segoe-ui-thin.ttf
            resources/fonts/segoe-fluent-icons-thin.ttf
            resources/fonts/segoe-mdl2-assets-thin.ttf)

    # Copy the Qt DLLs and plugins next to duo.exe so it starts with a double click.
    option(DUO_DEPLOY_QT "Run windeployqt after building duo.exe" ON)
    if(DUO_DEPLOY_QT)
        add_custom_command(TARGET duo POST_BUILD
            COMMAND "$<TARGET_FILE:Qt6::windeployqt>"
                --no-translations --no-compiler-runtime --no-system-d3d-compiler
                --no-opengl-sw --verbose 0
                "$<TARGET_FILE:duo>"
            COMMENT "Copying Qt runtime next to duo.exe")
    endif()
endif()
