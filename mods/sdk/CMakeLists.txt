cmake_minimum_required(VERSION 3.20)
project(dsr_mod_sdk VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DSR_SDK_BUILD_TESTS "Build standalone host unit tests for dsr_sdk" ON)

include(FetchContent)

FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG        c3fcafdc10146beb5919319d0683e44e3c30d537 # v1.3.4
    GIT_SHALLOW    TRUE
)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.8
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(minhook imgui)

add_library(imgui_dx11 STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui_dx11
    PUBLIC
        ${imgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui_dx11
    PUBLIC
        d3d11
        d3dcompiler
        dxgi
        dwmapi
)

# Reusable static SDK core library (used by dinput8.dll and tests)
add_library(dsr_sdk_core STATIC
    src/core/config.cpp
    src/core/hook.cpp
    src/core/log.cpp
    src/core/memory.cpp
    src/core/rtti.cpp
    src/core/sdk.cpp
    src/net/p2p_session.cpp
)

target_include_directories(dsr_sdk_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(dsr_sdk_core
    PUBLIC
        minhook
        psapi
        ws2_32
)

target_compile_definitions(dsr_sdk_core
    PUBLIC
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
)

if(MINGW)
    target_compile_options(dsr_sdk_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# In-process dinput8.dll proxy + built-in SDK modules
add_library(dinput8 SHARED
    src/dllmain.cpp
    src/proxy/dinput8_proxy.cpp
    src/proxy/dinput8.def
    src/core/overlay.cpp
    src/modules/diagnostics_mod.cpp
    src/modules/session_16p_mod.cpp
    src/modules/server_browser_mod.cpp
)

set_target_properties(dinput8 PROPERTIES
    OUTPUT_NAME "dinput8"
    PREFIX ""
    SUFFIX ".dll"
)

target_link_libraries(dinput8
    PRIVATE
        dsr_sdk_core
        imgui_dx11
)

if(MINGW)
    # Statically embed libgcc/libstdc++/winpthread so dinput8.dll has zero MinGW runtime DLL deps
    target_link_options(dinput8 PRIVATE
        -static
        -Wl,--enable-stdcall-fixup
    )
endif()

if(DSR_SDK_BUILD_TESTS)
    enable_testing()
    add_executable(dsr_sdk_tests
        tests/sdk_tests.cpp
    )
    target_link_libraries(dsr_sdk_tests PRIVATE dsr_sdk_core)
    if(MINGW)
        target_link_options(dsr_sdk_tests PRIVATE
            -static
        )
    endif()
    add_test(NAME dsr_sdk_tests COMMAND dsr_sdk_tests)
endif()
