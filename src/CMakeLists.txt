set(WILLDO_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/main.c"
)

set(WILLDO_HEADERS
  "${CMAKE_CURRENT_SOURCE_DIR}/store.h"
)

function(nap_source_files targetName dir group publicHeaders)
  if(NOT "${targetName}" STREQUAL "willdo_desktop")
    return()
  endif()
  set(${targetName}_SRCFILES "${WILLDO_SOURCES};${WILLDO_HEADERS}" CACHE INTERNAL "" FORCE)
  set(${targetName}_SRCSUBDIRS "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "" FORCE)
  set(${targetName}_PUBLICHEADERS "${WILLDO_HEADERS}" CACHE INTERNAL "" FORCE)
  source_group("src" FILES ${WILLDO_SOURCES} ${WILLDO_HEADERS})
  set_source_files_properties(${WILLDO_HEADERS} PROPERTIES HEADER_FILE_ONLY ON)
endfunction()

nap_desktop_app(willdo_desktop "" NRC_NONE)

target_include_directories(willdo_desktop PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

if(TARGET SQLite::SQLite3)
  set(WILLDO_SQLITE_TARGET SQLite::SQLite3)
else()
  set(WILLDO_SQLITE_TARGET SQLite3::SQLite3)
endif()

target_link_libraries(willdo_desktop couchdb_sync_c CURL::libcurl ${WILLDO_SQLITE_TARGET} ${CMAKE_DL_LIBS})
