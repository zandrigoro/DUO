add_executable(click-probe main.cpp)
target_compile_definitions(click-probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(click-probe PRIVATE duo_warnings user32)
