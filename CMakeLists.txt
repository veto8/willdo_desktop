cmake_minimum_required(VERSION 3.16)

if(APPLE)
    set(DEPLOYMENT_TARGET_OSX "13.6" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "${DEPLOYMENT_TARGET_OSX}" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "x86_64" CACHE STRING "Target architecture")
    if(NOT CMAKE_OSX_SYSROOT)
        execute_process(
            COMMAND xcrun --show-sdk-path
            OUTPUT_VARIABLE _osx_sdk
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(_osx_sdk)
            set(CMAKE_OSX_SYSROOT "${_osx_sdk}" CACHE STRING "macOS SDK")
        endif()
    endif()
endif()

project(willdo_desktop VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(COUCHDB_SYNC_C_DIR "" CACHE PATH "Path to couchdb_sync_c")
if(NOT COUCHDB_SYNC_C_DIR)
    foreach(_candidate
        "${CMAKE_CURRENT_SOURCE_DIR}/../couchdb_sync_c"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../webs/github/couchdb_sync_c")
        if(EXISTS "${_candidate}/CMakeLists.txt")
            set(COUCHDB_SYNC_C_DIR "${_candidate}")
            break()
        endif()
    endforeach()
endif()
if(NOT EXISTS "${COUCHDB_SYNC_C_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "couchdb_sync_c not found. Set COUCHDB_SYNC_C_DIR to the couchdb_sync_c directory.")
endif()
add_subdirectory("${COUCHDB_SYNC_C_DIR}" couchdb_sync_c)

if(NOT nappgui_DIR AND EXISTS "/usr/local/nappgui/cmake/nappgui-config.cmake")
    set(nappgui_DIR "/usr/local/nappgui/cmake" CACHE PATH "NAppGUI CMake package")
endif()

find_package(nappgui REQUIRED)
find_package(CURL REQUIRED)
find_package(SQLite3 REQUIRED)

include("${NAPPGUI_ROOT_PATH}/prj/NAppProject.cmake")
include("${NAPPGUI_ROOT_PATH}/prj/NAppCompilers.cmake")

nap_config_compiler()
nap_project_desktop_app(willdo_desktop src)
