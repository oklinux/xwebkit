list(APPEND PAL_PUBLIC_HEADERS
    system/glib/SleepDisablerGLib.h
)

list(APPEND PAL_SOURCES
    crypto/hbd/CryptoDigestHBD.cpp

    system/ClockGeneric.cpp

    system/glib/SleepDisablerGLib.cpp

    system/hbd/SoundHbd.cpp

    text/KillRing.cpp

    unix/LoggingUnix.cpp
)

if (ENABLE_WEB_CRYPTO)
    list(APPEND PAL_PUBLIC_HEADERS
        crypto/tasn1/Utilities.h
    )

    list(APPEND PAL_SOURCES
        crypto/tasn1/Utilities.cpp
    )
endif ()

list(APPEND PAL_SYSTEM_INCLUDE_DIRECTORIES
    ${GLIB_INCLUDE_DIRS}
)
