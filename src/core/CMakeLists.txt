# Core: state and logic. Qt Core only: no Qt Gui, no Qt Widgets, no other UI library.
add_library(duo_core STATIC
    include/duo/core/window_metrics.h
    window_metrics.cpp
    viewer.cpp
    include/duo/core/viewer.h

    # Window layout state: pane mode, active pane, theme (the window only shows it)
    include/duo/core/layout/window_layout_state.h
    layout/window_layout_state.cpp

    # Model: workspace -> pane -> tab set -> tab -> target
    include/duo/core/model/target.h
    include/duo/core/model/target_availability.h
    include/duo/core/model/view_state.h
    include/duo/core/model/tab.h
    include/duo/core/model/workspace.h
    include/duo/core/model/model_json.h
    model/target.cpp
    model/target_availability.cpp
    model/tab.cpp
    model/model_json.cpp

    # Targets: the one equality decision, per-tab history
    include/duo/core/targets/target_comparer.h
    include/duo/core/targets/path_set.h
    include/duo/core/targets/tab_history.h
    targets/path_set.cpp
    targets/target_comparer.cpp
    targets/tab_history.cpp

    # Folder contract
    include/duo/core/folders/folder_item.h
    include/duo/core/folders/folder_capabilities.h
    include/duo/core/folders/folder_read_result.h
    include/duo/core/folders/folder_source.h
    include/duo/core/folders/folder_source_registry.h
    include/duo/core/folders/local_folder_source.h
    folders/folder_read_result.cpp
    folders/folder_source_registry.cpp
    folders/local_folder_source.cpp

    # File list of a pane: model (rows, sort, hidden filter), reading, settings
    include/duo/core/list/file_list_column.h
    include/duo/core/list/file_list_model.h
    include/duo/core/list/file_list_columns.h
    include/duo/core/list/list_settings.h
    include/duo/core/list/pane_list.h
    include/duo/core/list/folder_refresh.h
    list/folder_refresh.cpp
    list/file_list_model.cpp
    list/file_list_selection.cpp
    list/file_list_columns.cpp
    list/list_settings.cpp
    list/pane_list.cpp
    list/pane_list_search.cpp

    # Search (task 035): the name filter and the search in subfolders
    include/duo/core/search/column_filters.h
    include/duo/core/search/name_matcher.h
    include/duo/core/search/subfolder_search.h
    search/column_filters.cpp
    search/name_matcher.cpp
    search/subfolder_search.cpp

    # Folder tree of a pane: roots, model (lazy reading), state and following
    include/duo/core/tree/folder_tree_roots.h
    include/duo/core/tree/folder_tree_model.h
    include/duo/core/tree/pane_tree.h
    tree/folder_tree_roots.cpp
    tree/folder_tree_model.cpp
    tree/pane_tree.cpp

    # Tabs of a pane: titles, the "All tabs" list
    include/duo/core/tabs/tab_list.h
    tabs/tab_list.cpp

    # Saved state: workspace, layout, window, settings in one file (task 017)
    include/duo/core/state/json_file_store.h
    include/duo/core/state/saved_state.h
    include/duo/core/state/state_store.h
    state/json_file_store.cpp
    state/saved_state.cpp
    state/state_store.cpp

    # History journal: places visited in both panes, kept in history.json (task 018)
    include/duo/core/history/history_journal.h
    include/duo/core/history/history_store.h
    history/history_journal.cpp
    history/history_store.cpp

    # Navigation of a pane: open, back, forward, up, typed path, address segments
    include/duo/core/navigation/pane_navigator.h
    include/duo/core/navigation/typed_path.h
    include/duo/core/navigation/address_segments.h
    include/duo/core/navigation/folder_drop_down.h
    include/duo/core/navigation/short_path.h
    navigation/pane_navigator.cpp
    navigation/typed_path.cpp
    navigation/address_segments.cpp
    navigation/folder_drop_down.cpp
    navigation/short_path.cpp

    # Transfer queue: copy and move in the background, conflicts, safe publish (task 020)
    include/duo/core/transfers/transfer_types.h
    include/duo/core/transfers/action_step.h
    include/duo/core/transfers/transfer_names.h
    include/duo/core/transfers/transfer_times.h
    include/duo/core/transfers/transfer_queue.h
    include/duo/core/transfers/conflict_list_model.h
    transfers/conflict_list_model.cpp
    transfers/action_step.cpp
    transfers/transfer_names.cpp
    transfers/undo_worker.h
    transfers/undo_worker.cpp
    transfers/transfer_times.cpp
    transfers/transfer_queue.cpp
    transfers/transfer_files.h
    transfers/delete_worker.h
    transfers/delete_worker.cpp
    transfers/transfer_worker.h
    transfers/transfer_worker.cpp

    # Delete, rename, new folder (task 022), new file and open (task 027)
    include/duo/core/actions/item_name.h
    include/duo/core/actions/action_history.h
    include/duo/core/actions/file_actions.h
    include/duo/core/actions/file_clipboard.h
    include/duo/core/actions/file_drag.h
    include/duo/core/actions/file_opener.h
    actions/item_name.cpp
    actions/action_history.cpp
    actions/file_actions.cpp
    actions/file_clipboard.cpp
    actions/file_drag.cpp
    actions/file_opener.cpp

    # Platform layer: the only place with OS-specific code
    include/duo/core/platform/platform_os.h
    include/duo/core/platform/path_case.h
    include/duo/core/platform/clipboard_files.h
    include/duo/core/platform/not_implemented_error.h
    include/duo/core/platform/trash.h
    include/duo/core/platform/default_app_launcher.h
    include/duo/core/platform/file_icon_provider.h
    include/duo/core/platform/volume_provider.h
    include/duo/core/platform/known_folders.h
    include/duo/core/platform/credential_store.h
    include/duo/core/platform/file_identity_provider.h
    include/duo/core/platform/cloud_file_state_provider.h
    include/duo/core/platform/file_attributes_provider.h
    include/duo/core/platform/shell_integration.h
    include/duo/core/platform/platform_services.h
    include/duo/core/platform/directory_lister.h
    include/duo/core/platform/folder_watcher.h
    include/duo/core/platform/volume_root.h
    include/duo/core/platform/app_data_folder.h
    include/duo/core/platform/transfer_file_system.h
    include/duo/core/platform/shortcut_file.h
    include/duo/core/platform/file_templates.h
    platform/folder_file_templates.cpp
    platform/transfer_os.h
    platform/local_transfer_file_system.cpp
    platform/platform_os.cpp
    platform/clipboard_files.cpp
    platform/qt_app_data_folder.cpp
    platform/platform_services.cpp
    platform/not_implemented_stubs.h
    platform/not_implemented_stubs.cpp
    platform/qt_volume_provider.h
    platform/qt_volume_provider.cpp
    platform/qt_known_folders_provider.h
    platform/qt_known_folders_provider.cpp
    platform/qt_volume_root.cpp)

if(WIN32)
    target_sources(duo_core PRIVATE
        platform/windows/windows_file_attributes_provider.h
        platform/windows/windows_file_attributes_provider.cpp
        platform/windows/windows_default_app_launcher.cpp
        platform/windows/windows_directory_lister.cpp
        platform/windows/windows_path.h
        platform/windows/windows_folder_watcher.cpp
        platform/windows/windows_shortcut_file.cpp
        platform/windows/windows_file_templates.cpp
        platform/windows/windows_transfer_os.cpp)
else()
    target_sources(duo_core PRIVATE
        platform/qt_file_attributes_provider.h
        platform/qt_file_attributes_provider.cpp
        platform/qt_directory_lister.cpp
        platform/qt_folder_watcher.cpp
        platform/unix_open_command.h
        platform/unix_open_command.cpp
        platform/unix_transfer_os.cpp)
    if(APPLE)
        target_sources(duo_core PRIVATE
            platform/macos_copy_file.cpp
            platform/macos_default_app_launcher.cpp
            platform/macos_file_templates.cpp)
    else()
        target_sources(duo_core PRIVATE
            platform/linux_copy_file.cpp
            platform/linux_default_app_launcher.cpp
            platform/linux_file_templates.cpp)
    endif()
endif()

target_include_directories(duo_core PUBLIC include)
target_link_libraries(duo_core
    PUBLIC Qt6::Core
    PRIVATE duo_warnings)
if(WIN32)
    target_link_libraries(duo_core PRIVATE shell32 ole32 advapi32)
endif()
