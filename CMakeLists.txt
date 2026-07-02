cmake_minimum_required(VERSION 3.16)

project(uvc_udp_sender_daemon VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(UVC_SENDER_REQUIRE_GSTREAMER "Fail configure when GStreamer is not available" OFF)

find_package(PkgConfig QUIET)
set(UVC_SENDER_HAVE_GSTREAMER 0)
if(PkgConfig_FOUND)
    pkg_check_modules(GSTREAMER QUIET gstreamer-1.0)
    if(GSTREAMER_FOUND)
        set(UVC_SENDER_HAVE_GSTREAMER 1)
    endif()
endif()

if(UVC_SENDER_REQUIRE_GSTREAMER AND NOT UVC_SENDER_HAVE_GSTREAMER)
    message(FATAL_ERROR "GStreamer 1.0 was not found through pkg-config")
endif()

if(NOT UVC_SENDER_HAVE_GSTREAMER)
    message(WARNING "GStreamer 1.0 was not found through pkg-config; building pure C++ tests with runtime GStreamer stubs")
endif()

file(GLOB_RECURSE UVC_SENDER_CORE_SOURCES CONFIGURE_DEPENDS src/*.cpp)
list(FILTER UVC_SENDER_CORE_SOURCES EXCLUDE REGEX ".*/main\\.cpp$")

if(UVC_SENDER_CORE_SOURCES)
    add_library(uvc_sender_core STATIC ${UVC_SENDER_CORE_SOURCES})
    target_include_directories(uvc_sender_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(uvc_sender_core PUBLIC UVC_SENDER_HAVE_GSTREAMER=${UVC_SENDER_HAVE_GSTREAMER})
    if(UVC_SENDER_HAVE_GSTREAMER)
        target_include_directories(uvc_sender_core PUBLIC ${GSTREAMER_INCLUDE_DIRS})
        target_link_directories(uvc_sender_core PUBLIC ${GSTREAMER_LIBRARY_DIRS})
        target_link_libraries(uvc_sender_core PUBLIC ${GSTREAMER_LIBRARIES})
        target_compile_options(uvc_sender_core PUBLIC ${GSTREAMER_CFLAGS_OTHER})
    endif()
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
    add_executable(uvc-udp-sender src/main.cpp)
    target_include_directories(uvc-udp-sender PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(uvc-udp-sender PRIVATE UVC_SENDER_HAVE_GSTREAMER=${UVC_SENDER_HAVE_GSTREAMER})
    if(TARGET uvc_sender_core)
        target_link_libraries(uvc-udp-sender PRIVATE uvc_sender_core)
    endif()
endif()

enable_testing()

file(GLOB UVC_SENDER_TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
add_executable(uvc_sender_tests ${UVC_SENDER_TEST_SOURCES})
target_include_directories(uvc_sender_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(uvc_sender_tests PRIVATE UVC_SENDER_HAVE_GSTREAMER=${UVC_SENDER_HAVE_GSTREAMER})
target_compile_definitions(uvc_sender_tests PRIVATE UVC_SENDER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
if(TARGET uvc_sender_core)
    target_link_libraries(uvc_sender_tests PRIVATE uvc_sender_core)
endif()

add_test(NAME uvc_sender_tests COMMAND uvc_sender_tests)
