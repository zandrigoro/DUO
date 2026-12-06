qt_add_executable(duo
    main.cpp
    font_warmup.h
    font_warmup.cpp
    main_window.h
    main_window.cpp
    startup_probe.h
    startup_probe.cpp)

set_target_properties(duo PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON)

target_link_libraries(duo PRIVATE duo_core Qt6::Widgets duo_warnings)

# English is the source language (duo_en.ts holds plural forms only);
# Ukrainian is the first full translation. The .qm files are embedded under :/i18n.
qt_add_translations(duo
    TS_FILES ${PROJECT_SOURCE_DIR}/translations/duo_uk.ts
    PLURALS_TS_FILE ${PROJECT_SOURCE_DIR}/translations/duo_en.ts)

if(WIN32)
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
