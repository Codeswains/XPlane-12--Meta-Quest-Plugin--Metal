cmake_minimum_required(VERSION 3.20)

project(XPlaneVRPluginTests LANGUAGES CXX)

option(BUILD_PLUGIN_TESTS "Build regression tests for the plugin" ON)

if(BUILD_PLUGIN_TESTS)
    include(FetchContent)

    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.8.1
    )
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)

    set(XPSDK_ROOT "" CACHE PATH "Path to the X-Plane SDK root directory")
    if(NOT XPSDK_ROOT)
        set(XPSDK_ROOT "$ENV{XPSDK_ROOT}")
    endif()
    if(NOT XPSDK_ROOT)
        set(XPSDK_ROOT "$ENV{HOME}/Documents/XPlane SDK/SDK")
    endif()

    find_path(TURBOJPEG_INCLUDE_DIR
        NAMES turbojpeg.h
        HINTS /opt/homebrew/include /usr/local/include
    )
    find_library(TURBOJPEG_LIBRARY
        NAMES turbojpeg
        HINTS /opt/homebrew/lib /usr/local/lib
    )

    if(NOT TURBOJPEG_INCLUDE_DIR OR NOT TURBOJPEG_LIBRARY)
        message(FATAL_ERROR "libturbojpeg was not found. Install it or set TURBOJPEG_INCLUDE_DIR/TURBOJPEG_LIBRARY.")
    endif()

    add_executable(plugin_regression_tests
        EncodingQueue.cpp
        Helpers/ImageEncoding.cpp
        Tests/Fakes/LogBufferStub.cpp
        Tests/EncodingQueueTests.cpp
        Tests/ImageEncodingTests.cpp
    )

    target_compile_features(plugin_regression_tests PRIVATE cxx_std_17)
    target_compile_definitions(plugin_regression_tests PRIVATE
        APL=1
        IBM=0
        LIN=0
        XPLM200=1
        XPLM210=1
        XPLM300=1
        XPLM301=1
        XPLM302=1
        XPLM303=1
    )
    target_include_directories(plugin_regression_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/Helpers
        ${TURBOJPEG_INCLUDE_DIR}
        "${XPSDK_ROOT}/CHeaders/XPLM"
        "${XPSDK_ROOT}/CHeaders/Widgets"
    )
    target_link_libraries(plugin_regression_tests PRIVATE
        Catch2::Catch2WithMain
        ${TURBOJPEG_LIBRARY}
    )

    if(APPLE)
        target_link_libraries(plugin_regression_tests PRIVATE "-framework OpenGL")
    endif()

    include(CTest)
    include(Catch)
    catch_discover_tests(plugin_regression_tests)
endif()
