add_library(o29 OBJECT IMPORTED)
set_property(TARGET o29 PROPERTY IMPORTED_OBJECTS "${CMAKE_CURRENT_SOURCE_DIR}/missing29.o")
add_executable(app29 app29.c)
target_link_libraries(app29 PRIVATE i29)
