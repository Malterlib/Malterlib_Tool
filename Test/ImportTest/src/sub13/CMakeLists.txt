add_library(prebuilt13 OBJECT IMPORTED)
set_target_properties(prebuilt13 PROPERTIES IMPORTED_OBJECTS "${CMAKE_CURRENT_SOURCE_DIR}/../prebuilt/p13.o")
add_library(i13 INTERFACE)
target_link_libraries(i13 INTERFACE $<TARGET_OBJECTS:prebuilt13>)
