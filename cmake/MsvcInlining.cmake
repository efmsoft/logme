# Override CMake's /Ob1 or /Ob2 only in the library subdirectory to avoid D9025.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND MSVC_VERSION GREATER_EQUAL 1920)
  foreach(config RELEASE RELWITHDEBINFO MINSIZEREL)
    string(REGEX REPLACE "(^|[ \t])[/-]Ob[0-3]([ \t]|$)" " "
      CMAKE_CXX_FLAGS_${config} "${CMAKE_CXX_FLAGS_${config}}")
    string(APPEND CMAKE_CXX_FLAGS_${config} " /Ob3")
  endforeach()
endif()
