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

project(willdo_desktop VERSION 1.0.0 LANGUAGES C CXX OBJC)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

foreach(_cfg DEBUG MINSIZEREL RELWITHDEBINFO)
    set(CMAKE_MAP_IMPORTED_CONFIG_${_cfg} "Release")
endforeach()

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

if(APPLE)
    add_executable(willdo_desktop MACOSX_BUNDLE
        src/main.c
    )
else()
    add_executable(willdo_desktop
        src/main.c
    )
endif()

target_include_directories(willdo_desktop PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${NAPPGUI_INCLUDE_PATH}"
    ${CURL_INCLUDE_DIRS}
    ${SQLite3_INCLUDE_DIRS}
)

target_link_libraries(willdo_desktop PRIVATE
    couchdb_sync_c
    nappgui::osapp
    nappgui::gui
    nappgui::osgui
    nappgui::draw2d
    nappgui::geom2d
    nappgui::core
    nappgui::osbs
    nappgui::sewer
    CURL::libcurl
    SQLite::SQLite3
)

if(APPLE)
    set_target_properties(willdo_desktop PROPERTIES
        LINKER_LANGUAGE CXX
        MACOSX_BUNDLE_BUNDLE_NAME "willdo_desktop"
        MACOSX_BUNDLE_GUI_IDENTIFIER "local.willdo_desktop"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
    target_link_libraries(willdo_desktop PRIVATE
        "-framework Cocoa"
        "-framework UniformTypeIdentifiers"
        "-framework WebKit"
    )
endif()
