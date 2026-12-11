cmake_minimum_required(VERSION 3.16)
project(willdo_desktop C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(COUCHDB_SYNC_C_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../couchdb_sync_c")
if(NOT EXISTS "${COUCHDB_SYNC_C_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "couchdb_sync_c not found at ${COUCHDB_SYNC_C_DIR}")
endif()
add_subdirectory("${COUCHDB_SYNC_C_DIR}" couchdb_sync_c)

find_package(nappgui REQUIRED)

include("${NAPPGUI_ROOT_PATH}/prj/NAppProject.cmake")
include("${NAPPGUI_ROOT_PATH}/prj/NAppCompilers.cmake")

nap_config_compiler()
nap_project_desktop_app(willdo_desktop src)
