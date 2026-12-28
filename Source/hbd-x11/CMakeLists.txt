find_package(X11 REQUIRED)

add_library(HBDX11 SHARED
    src/hbd_x11_window.c
    src/hbd_x11_gdi.c
    src/hbd_x11_misc.c
)

target_include_directories(HBDX11 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_include_directories(HBDX11 PRIVATE
    ${X11_INCLUDE_DIR}
)

target_link_libraries(HBDX11 PUBLIC
    ${X11_LIBRARIES}
    ${CMAKE_DL_LIBS}
)

target_compile_definitions(HBDX11 PRIVATE _POSIX_C_SOURCE=200809L)

set_target_properties(HBDX11 PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
