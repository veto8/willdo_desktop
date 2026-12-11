nap_desktop_app(willdo_desktop "" NRC_NONE)

target_include_directories(willdo_desktop PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(willdo_desktop couchdb_sync_c)
