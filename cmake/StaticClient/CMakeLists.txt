cmake_minimum_required(VERSION 3.24)
project(AegisNTStatic LANGUAGES C CXX RC)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The static client requires Windows x64 and MSVC.")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
option(AEGISNT_BUILD_GLASS_TESTS "Build the isolated production-window glass preview" OFF)
get_filename_component(AEGISNT_PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
foreach(_path AEGISNT_QT_ROOT AEGISNT_QFLUENT_SOURCE AEGISNT_QWINDOWKIT_SOURCE
        AEGISNT_OPENSSL_ROOT AEGISNT_SOURCES_FILE AEGISNT_OUTPUT_DIR)
    file(TO_CMAKE_PATH "${${_path}}" ${_path})
endforeach()

find_package(Qt6 6.7.3 EXACT REQUIRED COMPONENTS Core Gui Widgets Network Svg Xml OpenGL)
get_target_property(_qt_type Qt6::Core TYPE)
if(NOT _qt_type STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR "A dynamic Qt installation was selected. Run build_static.cmd -Stage deps.")
endif()
if(NOT AEGISNT_SOURCES_FILE OR NOT EXISTS "${AEGISNT_SOURCES_FILE}")
    message(FATAL_ERROR "Run build_static.cmd -Stage app to import the vcxproj source list.")
endif()
include("${AEGISNT_SOURCES_FILE}")

# QFluent's upstream project hardcodes SHARED and dllimport. Make a private
# source/header overlay rather than modifying the user's QFluent checkout.
set(_fluent "${CMAKE_CURRENT_BINARY_DIR}/qfluent")
file(COPY "${AEGISNT_QFLUENT_SOURCE}/QFluent/src/" DESTINATION "${_fluent}/src"
    PATTERN "FluentGlobal.h" EXCLUDE)
file(READ "${AEGISNT_QFLUENT_SOURCE}/QFluent/src/FluentGlobal.h" _global)
if(NOT _global MATCHES "QFLUENT_STATIC")
    if(NOT _global MATCHES "#if defined\\(QFLUENT_LIBRARY\\)")
        message(FATAL_ERROR "QFluent export header changed; review the static overlay.")
    endif()
    string(REPLACE "#if defined(QFLUENT_LIBRARY)"
        "#if defined(QFLUENT_STATIC)\n#  define QFLUENT_EXPORT\n#elif defined(QFLUENT_LIBRARY)"
        _global "${_global}")
endif()
set(_old_global "")
if(EXISTS "${_fluent}/src/FluentGlobal.h")
    file(READ "${_fluent}/src/FluentGlobal.h" _old_global)
endif()
if(NOT _old_global STREQUAL _global)
    file(WRITE "${_fluent}/src/FluentGlobal.h" "${_global}")
endif()
# Forward to canonical source headers: copying pragma-once headers into a
# second include tree causes duplicate declarations when both forms are used.
file(GLOB_RECURSE _fluent_headers RELATIVE "${_fluent}/src" CONFIGURE_DEPENDS
    "${_fluent}/src/*.h" "${_fluent}/src/*.hpp")
foreach(_header IN LISTS _fluent_headers)
    string(REGEX REPLACE "^QFluent/" "" _include_name "${_header}")
    set(_forward "${_fluent}/include/QFluent/${_include_name}")
    get_filename_component(_forward_dir "${_forward}" DIRECTORY)
    file(MAKE_DIRECTORY "${_forward_dir}")
    set(_forward_text "#pragma once\n#include \"${_fluent}/src/${_header}\"\n")
    set(_old_forward "")
    if(EXISTS "${_forward}")
        file(READ "${_forward}" _old_forward)
    endif()
    if(NOT _old_forward STREQUAL _forward_text)
        file(WRITE "${_forward}" "${_forward_text}")
    endif()
endforeach()
file(GLOB_RECURSE _fluent_sources CONFIGURE_DEPENDS
    "${_fluent}/src/*.cpp" "${_fluent}/src/*.c" "${_fluent}/src/*.cc"
    "${_fluent}/src/*.h" "${_fluent}/src/*.hpp")
add_library(AegisQFluent STATIC ${_fluent_sources}
    "${AEGISNT_QFLUENT_SOURCE}/QFluent/res/res.qrc")
# The bundled table styles still refer to the old /qfluentwidgets prefix.
set(_table_icons "${AEGISNT_QFLUENT_SOURCE}/QFluent/res/images/table_view")
qt_add_resources(AegisQFluent "table_sort_arrows"
    PREFIX "/qfluentwidgets/images/table_view" BASE "${_table_icons}"
    FILES "${_table_icons}/Down_black.svg" "${_table_icons}/Up_black.svg"
          "${_table_icons}/Down_white.svg" "${_table_icons}/Up_white.svg")
target_compile_definitions(AegisQFluent PUBLIC QFLUENT_STATIC)
target_compile_options(AegisQFluent PRIVATE /utf-8)
target_include_directories(AegisQFluent PUBLIC "${_fluent}/include" "${_fluent}/src")
target_link_libraries(AegisQFluent PUBLIC Qt6::Widgets Qt6::Svg Qt6::Xml)

set(QWINDOWKIT_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(QWINDOWKIT_BUILD_WIDGETS ON CACHE BOOL "" FORCE)
set(QWINDOWKIT_BUILD_QUICK OFF CACHE BOOL "" FORCE)
set(QWINDOWKIT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(QWINDOWKIT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(QWINDOWKIT_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${AEGISNT_QWINDOWKIT_SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/qwindowkit")

add_library(AegisOpenSSLCrypto STATIC IMPORTED)
set_target_properties(AegisOpenSSLCrypto PROPERTIES
    IMPORTED_LOCATION "${AEGISNT_OPENSSL_ROOT}/lib/VC/x64/MT/libcrypto_static.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${AEGISNT_OPENSSL_ROOT}/include"
    INTERFACE_LINK_LIBRARIES "crypt32;ws2_32;advapi32;user32;bcrypt")
add_library(AegisOpenSSLSSL STATIC IMPORTED)
set_target_properties(AegisOpenSSLSSL PROPERTIES
    IMPORTED_LOCATION "${AEGISNT_OPENSSL_ROOT}/lib/VC/x64/MT/libssl_static.lib"
    INTERFACE_LINK_LIBRARIES AegisOpenSSLCrypto)

qt_add_executable(AegisNT WIN32 ${AEGISNT_CLIENT_SOURCES} StaticResources.cpp)
# Match Qt/MSBuild's separate moc translation units. Combining all of them
# lets Windows macros from one header collide with Qt/QFluent enums in another.
set_target_properties(AegisNT PROPERTIES AUTOMOC OFF)
qt6_wrap_cpp(_aegis_moc ${AEGISNT_MOC_HEADERS} TARGET AegisNT)
target_sources(AegisNT PRIVATE ${_aegis_moc})
target_compile_definitions(AegisNT PRIVATE UNICODE _UNICODE _WINDOWS _CRT_SECURE_NO_WARNINGS)
target_compile_options(AegisNT PRIVATE /utf-8 /bigobj /GS- /W0)
target_include_directories(AegisNT PRIVATE "${AEGISNT_PROJECT_ROOT}" "${AEGISNT_PROJECT_ROOT}/External/ImGui")
target_link_libraries(AegisNT PRIVATE AegisQFluent QWindowKit::Widgets Qt6::Network Qt6::OpenGL
    AegisOpenSSLSSL dwmapi tdh iphlpapi ws2_32 wintrust crypt32 d3d11 dxgi d2d1 dwrite)
target_link_options(AegisNT PRIVATE /MANIFESTUAC:level='requireAdministrator')
set_target_properties(AegisNT PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${AEGISNT_OUTPUT_DIR}")

# DLL 形态：同一套源码（含 AegisNT.cpp——其 main() 在 AEGIS_DLL_BUILD 下
# 不编译，AegisApplicationMain 即 DLL 的应用入口）+ AegisDllEntry.cpp。
# 自包含静态构建，供注入器 LoadLibraryW/反射注入加载进 explorer.exe。
# 基目录锚定在 DLL 自身所在目录（RuntimePaths），无 UAC 清单（DLL 不支持）。
add_library(AegisNTDll SHARED ${AEGISNT_CLIENT_SOURCES}
    "${AEGISNT_PROJECT_ROOT}/Source/Core/Runtime/AegisDllEntry.cpp"
    StaticResources.cpp)
set_target_properties(AegisNTDll PROPERTIES AUTOMOC OFF)
# 复用 AegisNT 的 moc 输出（同一份头文件、同样的 Qt 定义）——
# 各自生成会产生同名 moc_*.cpp 命令冲突。
target_sources(AegisNTDll PRIVATE ${_aegis_moc})
target_compile_definitions(AegisNTDll PRIVATE AEGIS_DLL_BUILD UNICODE _UNICODE _WINDOWS _CRT_SECURE_NO_WARNINGS)
target_compile_options(AegisNTDll PRIVATE /utf-8 /bigobj /GS- /W0)
target_include_directories(AegisNTDll PRIVATE "${AEGISNT_PROJECT_ROOT}" "${AEGISNT_PROJECT_ROOT}/External/ImGui")
target_link_libraries(AegisNTDll PRIVATE AegisQFluent QWindowKit::Widgets Qt6::Network Qt6::OpenGL
    AegisOpenSSLSSL dwmapi tdh iphlpapi ws2_32 wintrust crypt32 d3d11 dxgi d2d1 dwrite dbghelp ntdll)
set_target_properties(AegisNTDll PROPERTIES
    OUTPUT_NAME AegisNT PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${AEGISNT_OUTPUT_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${AEGISNT_OUTPUT_DIR}")

# Exercises resources, SVG, platform and TLS plugins without running the
# application's driver/module/account startup operations.
qt_add_executable(AegisStaticRuntimeProbe StaticRuntimeProbe.cpp StaticResources.cpp
    "${AEGISNT_PROJECT_ROOT}/Source/UI/Common/Widgets/LiquidGlassRenderer.cpp")
target_link_libraries(AegisStaticRuntimeProbe PRIVATE AegisQFluent QWindowKit::Widgets Qt6::Network Qt6::OpenGL)
target_compile_options(AegisStaticRuntimeProbe PRIVATE /utf-8)
set_target_properties(AegisStaticRuntimeProbe PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/probe")

set(_runtime_targets AegisNT AegisStaticRuntimeProbe)
if(AEGISNT_BUILD_GLASS_TESTS)
    set(_glass_sources ${AEGISNT_CLIENT_SOURCES})
    list(REMOVE_ITEM _glass_sources "${AEGISNT_PROJECT_ROOT}/AegisNT.cpp")
    qt_add_executable(AegisGlassIntegration WIN32 ${_glass_sources} ${_aegis_moc}
        "${AEGISNT_PROJECT_ROOT}/Tests/GuiStartupIntegration.cpp" StaticResources.cpp)
    set_target_properties(AegisGlassIntegration PROPERTIES AUTOMOC OFF
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/glass-tests")
    target_compile_definitions(AegisGlassIntegration PRIVATE UNICODE _UNICODE _WINDOWS _CRT_SECURE_NO_WARNINGS
        IMGUI_ENABLE_TEST_ENGINE AEGISNT_LOCAL_SERVICE_ENDPOINTS)
    target_compile_options(AegisGlassIntegration PRIVATE /utf-8 /bigobj /GS- /W0)
    target_include_directories(AegisGlassIntegration PRIVATE "${AEGISNT_PROJECT_ROOT}" "${AEGISNT_PROJECT_ROOT}/External/ImGui")
    target_link_libraries(AegisGlassIntegration PRIVATE AegisQFluent QWindowKit::Widgets
        Qt6::Network Qt6::OpenGL AegisOpenSSLSSL dwmapi tdh iphlpapi ws2_32 wintrust
        crypt32 d3d11 dxgi d2d1 dwrite)
    list(APPEND _runtime_targets AegisGlassIntegration)
endif()
foreach(_target IN LISTS _runtime_targets)
    qt_import_plugins(${_target} INCLUDE Qt6::QWindowsIntegrationPlugin Qt6::QSchannelBackendPlugin
        Qt6::QSvgPlugin Qt6::QSvgIconPlugin)
endforeach()
qt_import_plugins(AegisNTDll INCLUDE Qt6::QWindowsIntegrationPlugin Qt6::QSchannelBackendPlugin
    Qt6::QSvgPlugin Qt6::QSvgIconPlugin)

add_custom_command(TARGET AegisNT POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${AEGISNT_OUTPUT_DIR}/Data"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${AEGISNT_PROJECT_ROOT}/Data/en_US.json" "${AEGISNT_PROJECT_ROOT}/Data/zh_CN.json"
        "${AEGISNT_OUTPUT_DIR}/Data")
add_custom_command(TARGET AegisNTDll POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${AEGISNT_OUTPUT_DIR}/Data"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${AEGISNT_PROJECT_ROOT}/Data/en_US.json" "${AEGISNT_PROJECT_ROOT}/Data/zh_CN.json"
        "${AEGISNT_OUTPUT_DIR}/Data")
# Preserve any existing user configuration when rebuilding.
file(MAKE_DIRECTORY "${AEGISNT_OUTPUT_DIR}/Data")
if(NOT EXISTS "${AEGISNT_OUTPUT_DIR}/Data/Config.json")
    configure_file("${AEGISNT_PROJECT_ROOT}/Data/Config.json"
        "${AEGISNT_OUTPUT_DIR}/Data/Config.json" COPYONLY)
endif()
