cmake_minimum_required(VERSION 3.24)
project(DesktopCompanion VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Use static MSVC runtime (/MT) for zero VC++ redistributable dependency
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(COMPANION_SOURCES
    src/main.cpp
    src/app.cpp
    src/json_lite.cpp
    src/settings.cpp
    src/wic_loader.cpp
    src/animation_loader.cpp
    src/movement.cpp
    src/state_machine.cpp
    src/overlay_window.cpp
    src/tray_icon.cpp
    src/settings_dialog.cpp
)

set(COMPANION_LIBS
    user32
    gdi32
    shell32
    ole32
    advapi32
    shlwapi
    windowscodecs
    wtsapi32
    comctl32
    shcore
)

function(configure_companion_target target_name embed_assets)
    add_executable(${target_name} WIN32
        ${COMPANION_SOURCES}
        resources/app.rc
    )

    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/resources
    )

    target_compile_definitions(${target_name} PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        WINVER=0x0A00
        _WIN32_WINNT=0x0A00
    )

    if(embed_assets)
        target_compile_definitions(${target_name} PRIVATE EMBED_OPTIMIZED_ASSETS=1)
        set_source_files_properties(resources/app.rc PROPERTIES
            OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets_optimized/animations.json"
        )
    endif()

    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            /W4
            /permissive-
            /utf-8
            /EHsc
            $<$<CONFIG:Release>:/O2 /Oi /GL /Gy /Gw /DNDEBUG>
        )
        target_link_options(${target_name} PRIVATE
            /SUBSYSTEM:WINDOWS
            /MANIFEST:NO
            $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
        )
    endif()

    target_link_libraries(${target_name} PRIVATE ${COMPANION_LIBS})
endfunction()

# Portable executable (loads optimized assets from ./assets/ or ./assets_optimized/)
configure_companion_target(DesktopCompanion OFF)

# Single-file executable (embeds optimized PNG atlases & animations.json as RCDATA)
option(BUILD_SINGLE_EXE "Build single-executable distribution with embedded assets" ON)
if(BUILD_SINGLE_EXE)
    configure_companion_target(DesktopCompanionSingle ON)
endif()
