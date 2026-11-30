add_executable(prod119 ../app109.c)
add_custom_command(TARGET prod119 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/post119.txt"
  BYPRODUCTS "${CMAKE_BINARY_DIR}/post119.txt")
