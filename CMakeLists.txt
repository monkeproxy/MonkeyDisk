cmake_minimum_required(VERSION 3.20)
project(MonkeyDisk VERSION 2.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Dear ImGui sources
set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)

# ImPlot sources
set(IMPLOT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/implot)
set(IMPLOT_SOURCES
    ${IMPLOT_DIR}/implot.cpp
    ${IMPLOT_DIR}/implot_items.cpp
)

# MonkeyDisk modular sources
set(MONKEYDISK_SOURCES
    src/main.cpp
    src/core/device/device_manager.cpp
    src/core/telemetry/telemetry.cpp
    src/core/safety/safety_guard.cpp
    src/core/metrics/metrics_store.cpp
    src/core/io_engine/io_engine.cpp
    src/core/io_engine/modes/test_modes.cpp
    src/core/updater/update_checker.cpp
    src/ui/top_bar/top_bar.cpp
    src/ui/sidebar/sidebar.cpp
    src/ui/perf_chart/perf_chart.cpp
    src/ui/timing_map/timing_map.cpp
    src/ui/modals/modals.cpp
    assets/resource.rc
)

add_executable(MonkeyDisk WIN32
    ${MONKEYDISK_SOURCES}
    ${IMGUI_SOURCES}
    ${IMPLOT_SOURCES}
)

target_include_directories(MonkeyDisk PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${IMPLOT_DIR}
)

target_compile_definitions(MonkeyDisk PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00
    MONKEYDISK_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    MONKEYDISK_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    MONKEYDISK_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    MONKEYDISK_VERSION_STR="${PROJECT_VERSION}"
)

if(MINGW)
    # 100% standalone portable EXE for Windows 10/11 and WinPE x64
    target_compile_options(MonkeyDisk PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
    target_link_options(MonkeyDisk PRIVATE
        -static
        -static-libgcc
        -static-libstdc++
        -mwindows
    )
    target_link_libraries(MonkeyDisk PRIVATE
        d3d11
        dxgi
        d3dcompiler_47
        dwmapi
        advapi32
        user32
        gdi32
        kernel32
    )
elseif(MSVC)
    set_property(TARGET MonkeyDisk PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_options(MonkeyDisk PRIVATE /O2 /W3 /utf-8)
    target_link_libraries(MonkeyDisk PRIVATE
        d3d11.lib
        dxgi.lib
        d3dcompiler.lib
        dwmapi.lib
        advapi32.lib
    )
endif()
