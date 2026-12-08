cmake_minimum_required(VERSION 3.21)

project(SoHModLoader
    VERSION 1.3.0
    DESCRIPTION "Minimal external plugin loader skeleton for Ship of Harkinian"
    LANGUAGES C CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "This project targets Windows only.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Configure this project with a 64-bit generator (x64).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# The menu functions take std::string and std::function, so the runtime must match the game's (static, /MT).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(soh_plugin_api INTERFACE)
target_include_directories(soh_plugin_api INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

add_library(version_proxy SHARED
    src/version_proxy.cpp
    src/menu_tabs.cpp
    src/mod_list.cpp
    src/package_loader.cpp
    src/version_proxy.def
)
set_target_properties(version_proxy PROPERTIES
    OUTPUT_NAME "version"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package"
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)
target_compile_definitions(version_proxy PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
target_compile_options(version_proxy PRIVATE /W4 /EHsc /permissive-)
target_link_libraries(version_proxy PRIVATE soh_plugin_api)

add_library(miniz STATIC
    third_party/miniz/miniz.c
    third_party/miniz/miniz_tdef.c
    third_party/miniz/miniz_tinfl.c
    third_party/miniz/miniz_zip.c
)
target_include_directories(miniz PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz"
)
target_compile_definitions(miniz PRIVATE MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
target_compile_options(miniz PRIVATE /W4)
target_link_libraries(version_proxy PRIVATE miniz)

# Test driver for the zip handling (tests/test_package_loader.py).
add_executable(package_loader_harness EXCLUDE_FROM_ALL
    tests/package_loader_harness.cpp
    src/package_loader.cpp
)
target_include_directories(package_loader_harness PRIVATE src)
target_compile_features(package_loader_harness PRIVATE cxx_std_20)
target_compile_definitions(package_loader_harness PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(package_loader_harness PRIVATE miniz)

# Tests of the mod list drawn in the game menu.
add_executable(mod_list_test EXCLUDE_FROM_ALL
    tests/mod_list_test.cpp
    src/mod_list.cpp
)
target_include_directories(mod_list_test PRIVATE src)
target_compile_features(mod_list_test PRIVATE cxx_std_20)
target_compile_definitions(mod_list_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(mod_list_test PRIVATE /W4 /EHsc /permissive-)

add_executable(menu_tabs_test EXCLUDE_FROM_ALL
    tests/menu_tabs_test.cpp
    src/menu_tabs.cpp
    src/mod_list.cpp
)
target_include_directories(menu_tabs_test PRIVATE src include)
target_compile_features(menu_tabs_test PRIVATE cxx_std_20)
target_compile_definitions(menu_tabs_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(menu_tabs_test PRIVATE /W4 /EHsc /permissive-)

# Example of include/soh_menu_api.h, and a badly behaved mod to test the loader in the game.
add_library(menu_example_plugin SHARED plugins/04_MenuExample.cpp)
set_target_properties(menu_example_plugin PROPERTIES
    OUTPUT_NAME "04_MenuExample"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/menu-example/plugins"
)
add_library(menu_bad_plugin SHARED EXCLUDE_FROM_ALL tests/menu_bad_plugin.cpp)
set_target_properties(menu_bad_plugin PROPERTIES
    OUTPUT_NAME "90_MenuBadMod"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/menu-tests"
)
add_library(menu_second_plugin SHARED EXCLUDE_FROM_ALL tests/menu_second_plugin.cpp)
set_target_properties(menu_second_plugin PROPERTIES
    OUTPUT_NAME "70_MenuSecond"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/menu-tests"
)
foreach(target menu_example_plugin menu_bad_plugin menu_second_plugin)
    target_compile_definitions(${target} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(${target} PRIVATE /W4 /EHsc /permissive-)
    target_link_libraries(${target} PRIVATE soh_plugin_api)
endforeach()

add_library(hello_plugin SHARED
    plugins/00_HelloWorld.cpp
)
set_target_properties(hello_plugin PROPERTIES
    OUTPUT_NAME "00_HelloWorld"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/plugins"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/plugins"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/plugins"
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/plugins"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)
target_compile_definitions(hello_plugin PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
target_compile_options(hello_plugin PRIVATE /W4 /EHsc /permissive-)
target_link_libraries(hello_plugin PRIVATE soh_plugin_api)

add_library(visible_notification_plugin SHARED
    plugins/01_VisibleNotification.cpp
)
set_target_properties(visible_notification_plugin PROPERTIES
    OUTPUT_NAME "01_VisibleNotification"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/visible-mod/plugins"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/visible-mod/plugins"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/visible-mod/plugins"
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/visible-mod/plugins"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/visible-mod/lib"
)
target_compile_definitions(visible_notification_plugin PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
target_compile_options(visible_notification_plugin PRIVATE /W4 /EHsc /permissive-)
target_link_libraries(visible_notification_plugin PRIVATE
    soh_plugin_api
    opengl32
    gdi32
    user32
    psapi
    d3d11
    d3dcompiler
    dxgi
    d2d1
    dwrite
)

add_library(input_diagnostic_plugin SHARED
    plugins/02_InputDiagnostic.cpp
)
set_target_properties(input_diagnostic_plugin PROPERTIES
    OUTPUT_NAME "02_InputDiagnostic"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/plugins"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/plugins"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/plugins"
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/plugins"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)
target_compile_definitions(input_diagnostic_plugin PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
)
target_compile_options(input_diagnostic_plugin PRIVATE /W4 /EHsc /permissive-)
target_link_libraries(input_diagnostic_plugin PRIVATE
    soh_plugin_api
    d3d11
    dxgi
    user32
    shcore
)

add_library(vanilla_mouse_keyboard_plugin SHARED
    plugins/03_VanillaMouseKeyboard.cpp
    plugins/vanilla_runtime_bridge.cpp
)
set_target_properties(vanilla_mouse_keyboard_plugin PROPERTIES
    OUTPUT_NAME "03_VanillaMouseKeyboard"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/plugins"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/plugins"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/plugins"
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/plugins"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)
target_compile_definitions(vanilla_mouse_keyboard_plugin PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
)
target_compile_options(vanilla_mouse_keyboard_plugin PRIVATE /W4 /EHsc /permissive-)
target_link_libraries(vanilla_mouse_keyboard_plugin PRIVATE
    soh_plugin_api
    user32
)

add_custom_target(package ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/package/scripts/autorun"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/README.md"
        "${CMAKE_BINARY_DIR}/package/README.md"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/autorun/example.lua"
        "${CMAKE_BINARY_DIR}/package/scripts/autorun/example.lua"
    DEPENDS version_proxy hello_plugin input_diagnostic_plugin vanilla_mouse_keyboard_plugin
    COMMENT "Assembling the runnable package layout"
)
