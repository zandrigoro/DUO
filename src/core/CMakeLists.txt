# Core: state and logic. Qt Core only: no Qt Gui, no Qt Widgets, no other UI library.
add_library(duo_core STATIC
    include/duo/core/window_metrics.h
    window_metrics.cpp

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
    include/duo/core/targets/tab_history.h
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

    # Platform layer: the only place with OS-specific code
    include/duo/core/platform/platform_os.h
    include/duo/core/platform/path_case.h
    include/duo/core/platform/not_implemented_error.h
    include/duo/core/platform/trash.h
    include/duo/core/platform/default_app_launcher.h
    include/duo/core/platform/file_icon_provider.h
    include/duo/core/platform/volume_provider.h
    include/duo/core/platform/credential_store.h
    include/duo/core/platform/file_identity_provider.h
    include/duo/core/platform/cloud_file_state_provider.h
    include/duo/core/platform/file_attributes_provider.h
    include/duo/core/platform/shell_integration.h
    include/duo/core/platform/platform_services.h
    platform/platform_os.cpp
    platform/platform_services.cpp
    platform/not_implemented_stubs.h
    platform/not_implemented_stubs.cpp
    platform/qt_volume_provider.h
    platform/qt_volume_provider.cpp)

if(WIN32)
    target_sources(duo_core PRIVATE
        platform/windows/windows_file_attributes_provider.h
        platform/windows/windows_file_attributes_provider.cpp)
else()
    target_sources(duo_core PRIVATE
        platform/qt_file_attributes_provider.h
        platform/qt_file_attributes_provider.cpp)
endif()

target_include_directories(duo_core PUBLIC include)
target_link_libraries(duo_core
    PUBLIC Qt6::Core
    PRIVATE duo_warnings)
