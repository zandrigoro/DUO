cmake_minimum_required(VERSION 3.22)

project(DUO
    VERSION 0.1.0
    DESCRIPTION "Two-pane file manager"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 6.8: QStyleHints::setColorScheme (Light/Dark/System theme).
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Widgets Test LinguistTools)
qt_standard_project_setup(
    I18N_SOURCE_LANGUAGE en
    I18N_TRANSLATED_LANGUAGES uk)
# Keep each program in its own build folder (build/src/app/<Config>/duo.exe):
# the app folder then holds only the app and its Qt runtime.
unset(CMAKE_RUNTIME_OUTPUT_DIRECTORY)

# Warnings as errors on every compiler. Qt headers come from imported targets,
# so CMake marks them as system/external headers and they are not checked.
add_library(duo_warnings INTERFACE)
if(MSVC)
    target_compile_options(duo_warnings INTERFACE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
else()
    target_compile_options(duo_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()

enable_testing()

add_subdirectory(src/core)
add_subdirectory(src/app)
add_subdirectory(tests)

# Measurement tools (Windows only, not part of the app).
if(WIN32)
    option(DUO_BUILD_TOOLS "Build the Windows measurement tools in tools/" ON)
    if(DUO_BUILD_TOOLS)
        add_subdirectory(tools)
    endif()
endif()
