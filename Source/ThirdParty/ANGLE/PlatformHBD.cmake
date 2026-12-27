# Allow building ANGLE on platforms which may not provide X11 headers.
list(APPEND ANGLE_DEFINITIONS USE_SYSTEM_EGL)

