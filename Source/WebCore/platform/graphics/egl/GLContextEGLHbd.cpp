/* 
 * Copyright (C) 2023 Beijing FMSoft Technologies Co., Ltd.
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
#include "GLContextEGL.h"

#if USE(EGL) && PLATFORM(HBD)
#include "PlatformDisplayHbd.h"
#include <EGL/egl.h>

#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

namespace WebCore {

static LRESULT eglWinProc (HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    return DefaultMainWinProc(hWnd, message, wParam, lParam);
}

static HWND hbdCreateOffscreenWindow(const char *title, int x, int y, int w, int h, void *ctxt)
{
    HWND    hWnd;
    MAINWINCREATE create_info;

    create_info.dwStyle = WS_VISIBLE | WS_CAPTION;
    create_info.dwExStyle = WS_EX_USEPRIVATECDC;
    create_info.spCaption = title;
    create_info.hMenu = 0;
    create_info.hCursor = 0;
    create_info.hCursor = GetSystemCursor(0);
    create_info.hIcon = 0;
    create_info.MainWindowProc = eglWinProc;
    create_info.lx = x;
    create_info.ty = y;
    create_info.rx = x + w;
    create_info.by = y + h;
    create_info.iBkColor = COLOR_lightwhite;
    create_info.dwAddData = (DWORD)ctxt;
    create_info.hHosting = HWND_DESKTOP;
    hWnd = CreateMainWindow(&create_info);

    return hWnd;
}

GLContextEGL::GLContextEGL(PlatformDisplay& display, EGLContext context, EGLSurface surface, EGLConfig config, HWND hwnd)
    : GLContext(display)
    , m_context(context)
    , m_surface(surface)
    , m_config(config)
    , m_type(WindowSurface)
    , m_hbdWindow(hwnd)
{
}

void GLContextEGL::destroyHbdWindow()
{
    if (m_hbdWindow) {
        DestroyWindow(m_hbdWindow);
    }
}

EGLSurface GLContextEGL::createWindowSurfaceHbd(EGLDisplay display, EGLConfig config, GLNativeWindowType window)
{
    HWND hwnd = (HWND) window;
    if (!hwnd || hwnd == HWND_INVALID) {
        RELEASE_LOG_INFO(Compositing, "Cannot create surface invalid hwnd 0x%x)\n", hwnd);
        return EGL_NO_SURFACE;
    }
    return eglCreateWindowSurface(display, config, static_cast<EGLNativeWindowType>(window), nullptr);
}

std::unique_ptr<GLContextEGL> GLContextEGL::createHbdContext(PlatformDisplay& platformDisplay, EGLContext sharingContext)
{
    EGLDisplay display = platformDisplay.eglDisplay();
    if (display == EGL_NO_DISPLAY) {
        RELEASE_LOG_INFO(Compositing, "Cannot create surfaceless EGL context: invalid display (last error: %s)\n", lastErrorString());
        return nullptr;
    }

    const char* extensions = eglQueryString(display, EGL_EXTENSIONS);
    if (!GLContext::isExtensionSupported(extensions, "EGL_KHR_surfaceless_context") && !GLContext::isExtensionSupported(extensions, "EGL_KHR_surfaceless_opengl")) {
        RELEASE_LOG_INFO(Compositing, "Cannot create surfaceless EGL context: required extensions missing.");
        return nullptr;
    }

    EGLConfig config;
    if (!getEGLConfig(display, &config, Surfaceless)) {
        RELEASE_LOG_INFO(Compositing, "Cannot obtain EGL surfaceless configuration: %s\n", lastErrorString());
        return nullptr;
    }

    EGLContext context = createContextForEGLVersion(platformDisplay, config, sharingContext);
    if (context == EGL_NO_CONTEXT) {
        RELEASE_LOG_INFO(Compositing, "Cannot create EGL surfaceless context: %s\n", lastErrorString());
        return nullptr;
    }

    RECT rc = GetScreenRect();
    HWND hwnd = hbdCreateOffscreenWindow("GLContextEGL", 0, 0, RECTW(rc), RECTH(rc), NULL);
    if (!hwnd || hwnd == HWND_INVALID) {
        RELEASE_LOG_INFO(Compositing, "Cannot create hwnd 0x%x)\n", hwnd);
        return std::unique_ptr<GLContextEGL>(new GLContextEGL(platformDisplay, context, EGL_NO_SURFACE, config, Surfaceless));
    }

    EGLSurface surface = eglCreateWindowSurface(display, config, static_cast<EGLNativeWindowType>((uintptr_t)hwnd), nullptr);
    if (surface == EGL_NO_SURFACE) {
        eglDestroyContext(display, context);
        DestroyWindow(hwnd);
        return nullptr;
    }

    return std::unique_ptr<GLContextEGL>(new GLContextEGL(platformDisplay, context, surface, config, hwnd));
}

} // namespace WebCore

#endif // USE(EGL) && PLATFORM(HBD)
