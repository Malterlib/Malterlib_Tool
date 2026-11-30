# A static library that links by path an object that a command of another directory builds
add_library(s65 STATIC ../s65.c)
target_link_libraries(s65 PRIVATE "${CMAKE_BINARY_DIR}/gen65.o")
add_dependencies(s65 gen65)
