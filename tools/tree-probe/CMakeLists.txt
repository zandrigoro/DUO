add_executable(tree-probe main.cpp)
target_compile_definitions(tree-probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(tree-probe PRIVATE duo_warnings user32 psapi winmm)
