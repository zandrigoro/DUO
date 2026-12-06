add_executable(resize-probe main.cpp)
target_compile_definitions(resize-probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(resize-probe PRIVATE duo_warnings user32 gdi32 dwmapi winmm)
