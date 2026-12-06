add_executable(list-probe main.cpp)
target_compile_definitions(list-probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(list-probe PRIVATE duo_warnings user32 psapi winmm)
