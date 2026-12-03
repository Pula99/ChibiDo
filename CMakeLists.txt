cmake_minimum_required(VERSION 3.20)
project(ChibiDo LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    # Static CRT so ChibiDo.exe runs standalone with zero VC++ Redistributable DLLs
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_executable(ChibiDo WIN32
    src/main.cpp
    src/storage.cpp
    src/desktop_pin.cpp
    src/samurai_renderer.cpp
    src/widget_window.cpp
    src/app.rc
)

target_include_directories(ChibiDo PRIVATE src)
target_compile_definitions(ChibiDo PRIVATE UNICODE _UNICODE NOMINMAX)

if(MSVC)
    target_compile_options(ChibiDo PRIVATE /utf-8 /Os /O1 /GL /W4 /guard:cf /GS)
    target_link_options(ChibiDo PRIVATE /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS /MANIFEST:NO /GUARD:CF /CETCOMPAT /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT)
endif()

# Strictly offline: zero networking libraries linked.
target_link_libraries(ChibiDo PRIVATE
    user32
    gdi32
    d2d1
    dwrite
    windowscodecs
    ole32
    shell32
    advapi32
    kernel32
)
