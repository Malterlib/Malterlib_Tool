# A build event that writes a file through the parent of a build directory whose name has a space, which a script argument names
add_executable(worker194 ../app109.c)
add_custom_command(TARGET worker194 POST_BUILD
  COMMAND ${CMAKE_COMMAND} "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/../written194.txt" -P "${CMAKE_CURRENT_SOURCE_DIR}/write194.cmake"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/../written194.txt"
  VERBATIM)
