foreach(FILE IN LISTS CMAKE_ARGV3)
  file(TOUCH "${FILE}")
endforeach()
