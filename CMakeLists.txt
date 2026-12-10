cmake_minimum_required(VERSION 3.20)
project(delta_hawk VERSION 0.9.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(DH_USE_SYSTEM_IMGUI "Use system-installed imgui instead of FetchContent" OFF)

# ---------------------------------------------------------------- core sources
set(DH_CORE_SOURCES
    src/core/math.cpp
    src/core/config.cpp
    src/core/process.cpp
    src/engine/engine.cpp
    src/features/esp.cpp
    src/features/aimbot.cpp
)

# ---------------------------------------------------------------- imGui
find_package(OpenGL QUIET)

if(DH_USE_SYSTEM_IMGUI)
    find_package(imgui REQUIRED)
    set(DH_IMGUI_TARGET imgui::imgui)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/imgui.cpp")
    add_library(dh_imgui STATIC
        third_party/imgui/imgui.cpp
        third_party/imgui/imgui_draw.cpp
        third_party/imgui/imgui_tables.cpp
        third_party/imgui/imgui_widgets.cpp
        third_party/imgui/backends/imgui_impl_dx11.cpp
        third_party/imgui/backends/imgui_impl_win32.cpp
    )
    target_include_directories(dh_imgui PUBLIC third_party/imgui third_party/imgui/backends)
    set(DH_IMGUI_TARGET dh_imgui)
else()
    include(FetchContent)
    FetchContent_Declare(
        imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.90.9
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(imgui)
    add_library(dh_imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    )
    target_include_directories(dh_imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    set(DH_IMGUI_TARGET dh_imgui)
endif()

# ---------------------------------------------------------------- executable
if(WIN32)
    enable_language(RC)
    add_executable(delta-hawk
        src/main.cpp
        ${DH_CORE_SOURCES}
        src/overlay/d3d11_overlay.cpp
        src/overlay/menu.cpp
        resources/delta-hawk.rc
    )
    set_source_files_properties(resources/delta-hawk.rc PROPERTIES
        COMPILE_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/resources")
    target_include_directories(delta-hawk PRIVATE include)
    target_link_libraries(delta-hawk PRIVATE ${DH_IMGUI_TARGET} d3d11 dxgi dwmapi)
    target_compile_definitions(delta-hawk PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)

    if(MSVC)
        target_compile_options(delta-hawk PRIVATE /W4 /permissive- /utf-8)
        set_target_properties(delta-hawk PROPERTIES LINK_FLAGS "/SUBSYSTEM:CONSOLE")
    else()
        # MinGW 交叉编译。注意：入口是 char** main()，不能加 -municode
        # （-municode 会要求 wmain/wWinMain，导致 undefined reference to WinMain）
        target_compile_options(delta-hawk PRIVATE -Wall -Wextra)
        target_link_options(delta-hawk PRIVATE
            -static -static-libgcc -static-libstdc++
            -Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic)
        target_link_libraries(delta-hawk PRIVATE
            d3d11 dxgi dxguid dwmapi d3dcompiler psapi gdi32 user32 shell32)
    endif()
else()
    message(STATUS "非 Windows 平台：仅构建数学/配置库与单元测试（Overlay 需 Windows + DX11）")
endif()

# ---------------------------------------------------------------- tests
enable_testing()

add_executable(test_math tests/test_math.cpp src/core/math.cpp)
target_include_directories(test_math PRIVATE include)
add_test(NAME math COMMAND test_math)

