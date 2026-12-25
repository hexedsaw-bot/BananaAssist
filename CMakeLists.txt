cmake_minimum_required(VERSION 3.18)
project(BananaAssist LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/imgui)
set(HOOK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/And64InlineHook)

add_library(assist SHARED
    ModMain.cpp
    ${HOOK_DIR}/And64InlineHook.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_android.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

target_include_directories(assist PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${HOOK_DIR}
)

target_compile_definitions(assist PRIVATE
    IMGUI_IMPL_OPENGL_ES3
)

target_link_libraries(assist PRIVATE
    EGL
    GLESv3
    android
    log
)
