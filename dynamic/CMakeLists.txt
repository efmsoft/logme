get_filename_component(LOGME_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE) 

file(TO_CMAKE_PATH ${LOGME_ROOT}/logme SRCROOT)
file(GLOB_RECURSE SOURCES ${SRCROOT}/*.cpp)
file(GLOB_RECURSE HEADERS ${SRCROOT}/*.h)

add_library(logmed SHARED ${SOURCES} ${HEADERS} ${LOGME_VERSION_RC})

if(NOT TARGET logme)
  set_target_properties(logmed PROPERTIES EXPORT_NAME logme)
endif()

target_compile_definitions(logmed PRIVATE _LOGME_DLL_BUILD_)

if (MSVC)
  include("../cmake/MsvcInlining.cmake")
  target_compile_options(logmed PRIVATE
    /GS-
    $<$<CONFIG:Release>:/Zi>
    $<$<CONFIG:Release>:/Zo>
    /wd4100  # unreferenced formal parameter
    /wd4101  # unreferenced local variable
  )
  # Keep the Release linker optimizations when generating a full PDB.
  set_property(TARGET logmed APPEND_STRING PROPERTY LINK_FLAGS_RELEASE " /DEBUG:FULL /OPT:REF /OPT:ICF")
else()
  target_compile_options(logmed PRIVATE
    -Wno-unused-parameter
    -Wno-unused-variable
  )
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
  # Visual Studio's IPO default uses /LTCG:incremental on Win32 and x64.
  foreach(config RELEASE RELWITHDEBINFO MINSIZEREL)
    string(APPEND CMAKE_CXX_FLAGS_${config} " /GL")
    set_property(TARGET logmed APPEND_STRING PROPERTY LINK_FLAGS_${config} " /INCREMENTAL:NO /LTCG")
  endforeach()
endif()

if(USE_JSONCPP)
  target_compile_definitions(logmed PUBLIC USE_JSONCPP)
endif()

if(USE_ZLIB)
  target_compile_definitions(logmed PRIVATE USE_ZLIB)
endif()

target_include_directories(logmed PUBLIC
  $<BUILD_INTERFACE:${SRCROOT}/include>
  $<INSTALL_INTERFACE:include>
)

target_include_directories(logmed PRIVATE
  ${ALLSTAT_INCLUDE_DIR}
)

target_compile_definitions(logmed PRIVATE _LOGME_DLL_BUILD_ _WINSOCK_DEPRECATED_NO_WARNINGS _CRT_SECURE_NO_WARNINGS _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)

if(LOGME_HAS_FWRITE_NOLOCK)
  target_compile_definitions(logmed PRIVATE LOGME_HAS_FWRITE_NOLOCK)
endif()

if(LOGME_HAS_FWRITE_UNLOCKED)
  target_compile_definitions(logmed PRIVATE LOGME_HAS_FWRITE_UNLOCKED)
endif()

if(MSVC)
  target_compile_options(logmed PRIVATE /EHsc)
endif()
if (LOGME_DISABLE_STD_FORMAT)
  target_compile_definitions(logmed PUBLIC LOGME_DISABLE_STD_FORMAT)
endif()
if (LOGME_USE_FMT_FORMAT)
  target_compile_definitions(logmed PUBLIC LOGME_USE_FMT_FORMAT)
  target_link_libraries(logmed PUBLIC fmt::fmt)
endif()
target_link_libraries(logmed LINK_PUBLIC ${ALLSTAT_LIBRARIES} ${JSONCPP_LIBRARIES})

if(USE_ZLIB)
  target_link_libraries(logmed PUBLIC ZLIB::ZLIB)
endif()

if(NOT WIN32)
  target_compile_options(logmed PRIVATE -fPIC -fvisibility=default)
endif()

if(WIN32)
  target_link_libraries(logmed PRIVATE Ws2_32 Advapi32)
else()
  target_link_libraries(logmed PRIVATE pthread dl) 
endif()
