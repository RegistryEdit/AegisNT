cmake_minimum_required(VERSION 3.24)
project(AegisNTStandardUI LANGUAGES CXX)

find_package(Qt6 6.7 REQUIRED COMPONENTS Widgets OpenGL)
find_path(QFLUENT_INCLUDE_DIR QFluent/LineEdit.h REQUIRED)
find_library(QFLUENT_LIBRARY NAMES QFluent REQUIRED)

add_executable(StandardUI WIN32
    Main.cpp
    Source/UI/Common/RuntimeLanguage.cpp
    Source/UI/Common/Widgets/LiquidGlassRenderer.cpp)
target_compile_features(StandardUI PRIVATE cxx_std_20)
target_include_directories(StandardUI PRIVATE "${QFLUENT_INCLUDE_DIR}")
target_link_libraries(StandardUI PRIVATE Qt6::Widgets Qt6::OpenGL "${QFLUENT_LIBRARY}")
if(MSVC)
    target_compile_options(StandardUI PRIVATE /utf-8)
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME SettingsSearch COMMAND StandardUI --test)
    set_tests_properties(SettingsSearch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()
