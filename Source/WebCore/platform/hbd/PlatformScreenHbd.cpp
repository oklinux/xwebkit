/* 
 * Copyright (C) 2020, 2023 Beijing FMSoft Technologies Co., Ltd.
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 * 
 * Or,
 * 
 * As this component is a program released under LGPLv3, which claims
 * explicitly that the program could be modified by any end user
 * even if the program is conveyed in non-source form on the system it runs.
 * Generally, if you distribute this program in embedded devices,
 * you might not satisfy this condition. Under this situation or you can
 * not accept any condition of LGPLv3, you need to get a commercial license
 * from FMSoft, along with a patent license for the patents owned by FMSoft.
 * 
 * If you have got a commercial/patent license of this program, please use it
 * under the terms and conditions of the commercial license.
 * 
 * For more information about the commercial license and patent license,
 * please refer to
 * <https://hybridos.fmsoft.cn/blog/hybridos-licensing-policy/>.
 * 
 * Also note that the LGPLv3 license does not apply to any entity in the
 * Exception List published by Beijing FMSoft Technologies Co., Ltd.
 * 
 * If you are or the entity you represent is listed in the Exception List,
 * the above open source or free software license does not apply to you
 * or the entity you represent. Regardless of the purpose, you should not
 * use the software in any way whatsoever, including but not limited to
 * downloading, viewing, copying, distributing, compiling, and running.
 * If you have already downloaded it, you MUST destroy all of its copies.
 * 
 * The Exception List is published by FMSoft and may be updated
 * from time to time. For more information, please see
 * <https://www.fmsoft.cn/exception-list>.
 */ 

#include "config.h"
#include "PlatformScreen.h"

#include "FloatRect.h"
#include "FrameView.h"
#include "HostWindow.h"
#include "NotImplemented.h"
#include "Widget.h"

#include <cmath>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/glib/GUniquePtr.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

#include <sys/types.h>
#include <pwd.h>


#define LEN_ENGINE_NAME 10
#define LEN_MODE        255

#define DEFAULT_WIDTH  1920
#define DEFAULT_HEIGHT 1080
#define DEFAULT_DPI    GDCAP_DPI_DEFAULT
#define DEFAULT_DEPTH  32

#define MIN_DEPTH      24

namespace WebCore {

static bool s_screenInit = false;
static int s_screenWidth = DEFAULT_WIDTH;
static int s_screenHeight = DEFAULT_HEIGHT;
static int s_screenDpi = DEFAULT_DPI;
static int s_screenDepth = DEFAULT_DEPTH;

// Screen metrics read from the X11 display
// WebProcess does not initialize a window system connection
static BOOL LookForEtcFile(void)
{
    char etcfile [MAX_PATH + 1];
    char buff [10];
    char* etc_value = NULL;

    struct passwd *pwd;

    if ((etc_value = getenv ("MG_CFG_PATH"))) {
        int len = strlen(etc_value);
        if (etc_value[len-1] == '/')
            sprintf(etcfile, "%s%s", etc_value, ETCFILENAME);
        else
            sprintf(etcfile, "%s/%s", etc_value, ETCFILENAME);

        if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
                ==  ETC_OK) {
            strcpy (ETCFILEPATH, etcfile);
            return TRUE;
        }
    }


    if (getcwd (etcfile, MAX_PATH) == NULL) {
        return FALSE;
    }

    strcat (etcfile, "/");
    strcat (etcfile, ETCFILENAME);
    if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
                    ==  ETC_OK) {
        strcpy (ETCFILEPATH, etcfile);
        return TRUE;
    }

#ifndef __NOUNIX__
    if ((pwd = getpwuid (geteuid ())) != NULL) {
        strcpy (etcfile, pwd->pw_dir);
        if (etcfile [strlen (etcfile) - 1] != '/')
            strcat (etcfile, "/");
        strcat (etcfile, ".");
        strcat (etcfile, ETCFILENAME);

        if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
                        ==  ETC_OK) {
            strcpy (ETCFILEPATH, etcfile);
            return TRUE;
        }
    }

    strcpy (etcfile, "/usr/local/etc/" ETCFILENAME);
    if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
            ==  ETC_OK) {
        strcpy (ETCFILEPATH, etcfile);
        return TRUE;
    }

    strcpy (etcfile, "/etc/" ETCFILENAME);
    if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
            ==  ETC_OK) {
        strcpy (ETCFILEPATH, etcfile);
        return TRUE;
    }

    return FALSE;

#elif defined(WIN32)
    sprintf(etcfile, "c:\\windows\\%s", ETCFILENAME);
    if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
                    ==  ETC_OK) {
        strcpy (ETCFILEPATH, etcfile);
        return TRUE;
    }

    sprintf(etcfile, "c:\\%s", ETCFILENAME);
    if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
                    ==  ETC_OK) {
        strcpy (ETCFILEPATH, etcfile);
        return TRUE;
    }
    return FALSE;
#elif defined(__THREADX__)
    char etcpath[MAX_PATH]= "/flash/fhas2-cfg/";
    strcpy (etcfile, etcpath);
    strcat (etcfile, ETCFILENAME);
#endif

    if (GetValueFromEtcFile (etcfile, "system", "gal_engine", buff, 8)
                    ==  ETC_OK)
    {
        strcpy (ETCFILEPATH, etcfile);
        return TRUE;
    }
    return FALSE;
}

static int loadScreenInfo()
{
    char engine[LEN_ENGINE_NAME] = {0};
    char mode[LEN_MODE + 1] = {0};

    if (s_screenInit) {
        goto out;
    }

    if (ETCFILEPATH[0] == '\0') {
        if (!LookForEtcFile()) {
            goto load_failed;
        }
    }

    if (GetMgEtcValue("system", "gal_engine", engine, LEN_ENGINE_NAME) < 0) {
        goto load_failed;
    }

    if (GetMgEtcIntValue (engine, "dpi", &s_screenDpi) < 0) {
        s_screenDpi = DEFAULT_DPI;
    }
    else if (s_screenDpi < GDCAP_DPI_MINIMAL) {
        s_screenDpi = GDCAP_DPI_MINIMAL;
    }

    if (GetMgEtcValue (engine, "defaultmode", mode, LEN_MODE) < 0) {
        if (GetMgEtcValue ("system", "defaultmode", mode, LEN_MODE) < 0) {
            goto load_failed;
        }
    }
    mode[LEN_MODE] = '\0';

    for (int i = 0; i < LEN_MODE; i++) {
        if (mode[i] >= 'A' && mode[i] <= 'Z')
            mode[i] = mode[i] - 'A' + 'a';
    }

    s_screenWidth = atoi(mode);
    s_screenHeight = atoi(strchr (mode, 'x') + 1);
    s_screenDepth = atoi(strrchr (mode, '-') + 1);
    if (s_screenDepth < MIN_DEPTH) {
        s_screenDepth = MIN_DEPTH;
    }

load_failed:
    s_screenInit = true;

out:
    return 0;
}

static inline int getScreenWidth()
{
    loadScreenInfo();
    return s_screenWidth;
}

static inline int getScreenHeight()
{
    loadScreenInfo();
    return s_screenHeight;
}

static inline int getScreenDpi()
{
    loadScreenInfo();
    return s_screenDpi;
}

static inline int getScreenDepth()
{
    loadScreenInfo();
    return s_screenDepth;
}

int screenDepth(Widget*)
{
    return getScreenDepth();
}

int screenDepthPerComponent(Widget*)
{
    // FIXME
    return 8;
}

bool screenIsMonochrome(Widget* widget)
{
    return screenDepth(widget) < 2;
}

DestinationColorSpace screenColorSpace(Widget*)
{
    return DestinationColorSpace::SRGB();
}

bool screenHasInvertedColors()
{
    return false;
}

double screenDPI()
{
    return getScreenDpi();
}

static WTF::HashMap<void*, Function<void()>>& screenDPIObserverHandlersMap()
{
    static WTF::NeverDestroyed<WTF::HashMap<void*, Function<void()>>> handlersMap;
    return handlersMap;
}

static void gtkXftDPIChangedCallback()
{
    for (const auto& keyValuePair : screenDPIObserverHandlersMap())
        keyValuePair.value();
}

void setScreenDPIObserverHandler(Function<void()>&& handler, void* context)
{
    notImplementedHBD();
}

FloatRect screenRect(Widget*)
{
    int w = getScreenWidth();
    int h = getScreenHeight();
    return FloatRect(0, 0, w, h);
}

FloatRect screenAvailableRect(Widget*)
{
    int w = getScreenWidth();
    int h = getScreenHeight();
    return FloatRect(0, 0, w, h);
}

bool screenSupportsExtendedColor(Widget*)
{
    return false;
}

#if ENABLE(TOUCH_EVENTS)
bool screenHasTouchDevice()
{
    return true;
}

bool screenIsTouchPrimaryInputDevice()
{
    return true;
}
#endif // ENABLE(TOUCH_EVENTS)

} // namespace WebCore
