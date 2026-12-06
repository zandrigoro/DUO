add_executable(startup-probe main.cpp)
target_compile_definitions(startup-probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(startup-probe PRIVATE duo_warnings)
