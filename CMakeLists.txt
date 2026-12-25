cmake_minimum_required(VERSION 3.18)
project(BananaAssist LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

# 1. Скачивание Dear ImGui (архивом)
FetchContent_Declare(
    imgui
    URL https://github.com
)
FetchContent_MakeAvailable(imgui)

# 2. Скачивание Dobby (архивом)
set(DOBBY_GENERATE_SHARED OFF CACHE BOOL "" FORCE)
set(DOBBY_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(DOBBY_BUILD_TEST OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    dobby
    URL https://github.com
)
FetchContent_MakeAvailable(dobby)

# 3. Сборка нашей библиотеки libassist.so
add_library(assist SHARED
    ModMain.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_android.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)

target_include_directories(assist PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${dobby_SOURCE_DIR}/include
)

target_compile_definitions(assist PRIVATE
    IMGUI_IMPL_OPENGL_ES3
)

target_link_libraries(assist PRIVATE
    dobby
    EGL
    GLESv3
    android
    log
)
