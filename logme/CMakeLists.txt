file(GLOB_RECURSE SOURCES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "source/*.cpp")
file(GLOB_RECURSE HEADERS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "*.h")
add_library(logme STATIC ${SOURCES} ${HEADERS}) 

target_compile_definitions(logme PUBLIC _LOGME_STATIC_BUILD_)

if (MSVC)
  include("../cmake/MsvcInlining.cmake")
  target_compile_options(logme PRIVATE
    /GS-
    $<$<CONFIG:Release>:/Zi>
    $<$<CONFIG:Release>:/Zo>
    /wd4100  # unreferenced formal parameter
    /wd4101  # unreferenced local variable
  )
else()
  target_compile_options(logme PRIVATE
    -Wno-unused-parameter
    -Wno-unused-variable
  )
endif()

if(USE_JSONCPP)
  target_compile_definitions(logme PUBLIC USE_JSONCPP)
  target_link_libraries(logme PUBLIC JsonCpp::JsonCpp)
endif()

if(USE_ZLIB)
  target_compile_definitions(logme PRIVATE USE_ZLIB)
  target_link_libraries(logme PUBLIC ZLIB::ZLIB)
endif()

target_include_directories(logme PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_include_directories(logme PRIVATE
  ${ALLSTAT_INCLUDE_DIR}
)

target_compile_definitions(logme PRIVATE _WINSOCK_DEPRECATED_NO_WARNINGS _CRT_SECURE_NO_WARNINGS _LOGME_STATIC_BUILD_)

if(LOGME_HAS_FWRITE_NOLOCK)
  target_compile_definitions(logme PRIVATE LOGME_HAS_FWRITE_NOLOCK)
endif()

if(LOGME_HAS_FWRITE_UNLOCKED)
  target_compile_definitions(logme PRIVATE LOGME_HAS_FWRITE_UNLOCKED)
endif()

if(MSVC)
  target_compile_options(logme PRIVATE /EHsc)
endif()
if (LOGME_DISABLE_STD_FORMAT)
  target_compile_definitions(logme PUBLIC LOGME_DISABLE_STD_FORMAT)
endif()
if (LOGME_USE_FMT_FORMAT)
  target_compile_definitions(logme PUBLIC LOGME_USE_FMT_FORMAT)
  target_link_libraries(logme PUBLIC fmt::fmt)
endif()
if(WIN32)
  target_link_libraries(logme PUBLIC Advapi32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(logme PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()
