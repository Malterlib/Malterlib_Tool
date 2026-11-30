# The command that builds the object that a target in another directory links by path
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen60.o"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/../pre60.o" "${CMAKE_CURRENT_BINARY_DIR}/gen60.o"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../pre60.o")
add_custom_target(gen60 DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/gen60.o")
