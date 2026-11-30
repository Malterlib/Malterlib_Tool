if(NOT EXISTS "${FILE}.stamp")
  message(FATAL_ERROR "No stamp beside ${FILE}")
endif()
