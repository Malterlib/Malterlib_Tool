# A launcher with an argument that the shell expands, which names a configured file whose name starts with the name of an
# executable beside it
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/../input124.txt" "${CMAKE_CURRENT_BINARY_DIR}/config-data.txt" COPYONLY)
add_executable(config ../app109.c)
set_property(DIRECTORY PROPERTY RULE_LAUNCH_CUSTOM "env DATA182=${CMAKE_CURRENT_BINARY_DIR}/config-data.txt:$HOME")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen182.c"
  COMMAND sh -c "test -f \"\${DATA182%%:*}\" && cp \"$0\" \"$1\"" "${CMAKE_CURRENT_SOURCE_DIR}/../lib116.c"
    "${CMAKE_CURRENT_BINARY_DIR}/gen182.c"
  VERBATIM)
add_library(lib182 STATIC "${CMAKE_CURRENT_BINARY_DIR}/gen182.c")
