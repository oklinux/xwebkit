set(DERIVED_SOURCES_JSLIB_DIR "${CMAKE_BINARY_DIR}/DerivedSources/jshybridos")

file(MAKE_DIRECTORY ${DERIVED_SOURCES_JSLIB_DIR})

set(JSHybridOS_SYSTEM_INCLUDE_DIRECTORIES
    ${GLIB_INCLUDE_DIRS}
    ${LIBSOUP_INCLUDE_DIRS}
    ${GSTREAMER_INCLUDE_DIRS}
)

set(JSHybridOS_LIBRARIES
    ${JavaScriptCore_LIBRARY_NAME}
    WebKit
    ${GLIB_LIBRARIES}
    ${LIBSOUP_LIBRARIES}
    ${GSTREAMER_LIBRARIES}
    hibox
    hibus
)

if (DEVELOPER_MODE)
    add_definitions(-DWEBKIT_INJECTED_BUNDLE_PATH="${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
endif ()

add_definitions(-DHBD_VERSION_MIN_REQUIRED=HBD_VERSION_1_0)

include_directories(SYSTEM ${JSHybridOS_SYSTEM_INCLUDE_DIRECTORIES})
include_directories(SYSTEM "${CMAKE_SOURCE_DIR}/Source/JavaScriptCore/API")
add_library(jshybridos SHARED jshybridos.cpp)
target_link_libraries(jshybridos ${JSHybridOS_LIBRARIES})

WEBKIT_ADD_TARGET_CXX_FLAGS(jshybridos -Wno-unused-parameter)
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--no-as-needed")

install(TARGETS jshybridos DESTINATION "${LIBEXEC_INSTALL_DIR}")
