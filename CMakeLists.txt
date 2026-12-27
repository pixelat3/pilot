cmake_minimum_required(VERSION 3.21)
project(Pilot VERSION 0.3.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32)
    add_executable(Pilot WIN32
        src/settings.cpp
        src/settings_win.cpp
        src/data_folder.cpp
        src/data_folder_win.cpp
        src/logger.cpp
        src/clicker_engine.cpp
        src/key_presser_engine.cpp
        src/main_window.cpp
        src/settings_window.cpp
        src/main.cpp
        resources/app.rc
    )

    target_include_directories(Pilot PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )

    target_compile_definitions(Pilot PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0A00
        NTDDI_VERSION=0x0A000000
    )

    target_link_libraries(Pilot PRIVATE
        d2d1
        dwrite
        dwmapi
        winmm
        ole32
        uuid
        user32
        gdi32
        shell32
        advapi32
    )

    if(MINGW)
        target_compile_options(Pilot PRIVATE -Wall -Wextra -Wpedantic -O2)
        target_link_options(Pilot PRIVATE
            -municode
            -static
            -static-libgcc
            -static-libstdc++
            -Wl,--gc-sections
            -s
        )
    elseif(MSVC)
        target_compile_options(Pilot PRIVATE /W4 /O2 /MT)
    endif()
endif()
