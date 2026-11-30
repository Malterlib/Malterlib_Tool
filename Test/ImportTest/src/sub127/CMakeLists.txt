set_property(DIRECTORY PROPERTY RULE_LAUNCH_CUSTOM "env LAUNCH127=\"$LAUNCH127\"")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen127.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/../lib116.c" "${CMAKE_CURRENT_BINARY_DIR}/gen127.c")
add_library(lib127 STATIC "${CMAKE_CURRENT_BINARY_DIR}/gen127.c")
add_executable(app127 ../app109.c)
target_link_libraries(app127 PRIVATE lib127)
add_custom_command(TARGET app127 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:app127>.stamp)
