# Core: state and logic. Qt Core only: no Qt Gui, no Qt Widgets, no other UI library.
add_library(duo_core STATIC
    include/duo/core/window_metrics.h
    window_metrics.cpp)

target_include_directories(duo_core PUBLIC include)
target_link_libraries(duo_core
    PUBLIC Qt6::Core
    PRIVATE duo_warnings)
