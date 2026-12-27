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
#include "AcceleratedSurfaceHbd.h"

#include "WebPage.h"
#include <wtf/UniStdExtras.h>

#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

namespace WebKit {
using namespace WebCore;

extern int g_mg_client_id;

LRESULT AcceleratedSurfaceHbd::eglWinProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (AcceleratedSurfaceHbd* surface =
            reinterpret_cast<AcceleratedSurfaceHbd*>(GetWindowAdditionalData2(hWnd))) {
        return surface->winProc(hWnd, message, wParam, lParam);
    }
    return DefaultMainWinProc(hWnd, message, wParam, lParam);
}

LRESULT AcceleratedSurfaceHbd::winProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    return DefaultMainWinProc(hWnd, message, wParam, lParam);
}

HWND AcceleratedSurfaceHbd::initWindow(const char *title, int x, int y, int w, int h, void *ctxt)
{
#if USE(OPENGL_OR_ES) && USE(TEXTURE_MAPPER)
#ifdef _MGRM_PROCESSES
    MAINWINCREATE create_info;

    create_info.dwStyle = WS_VISIBLE;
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

    m_window = CreateMainWindow(&create_info);
    if (m_window && m_window != HWND_INVALID) {
        SetWindowAdditionalData2(m_window, (DWORD)this);
    }
#endif
#endif

    return m_window;
}

std::unique_ptr<AcceleratedSurfaceHbd> AcceleratedSurfaceHbd::create(WebPage& webPage, Client& client)
{
    return std::unique_ptr<AcceleratedSurfaceHbd>(new AcceleratedSurfaceHbd(webPage, client));
}

AcceleratedSurfaceHbd::AcceleratedSurfaceHbd(WebPage& webPage, Client& client)
    : AcceleratedSurface(webPage, client)
{
    const char *value = getenv("WEBKIT_SHOW_BACKEND_WINDOW");
    if (value && strcmp(value, "0")) {
        m_show_backend_window = true;
    }
}

AcceleratedSurfaceHbd::~AcceleratedSurfaceHbd()
{
}

void AcceleratedSurfaceHbd::initialize()
{
#if USE(OPENGL_OR_ES) && USE(TEXTURE_MAPPER)
#ifdef _MGRM_PROCESSES
    int w = m_size.width();
    int h = m_size.height();
    int x;
    int y;

    if (m_show_backend_window) {
        x = 0;
        y = 0;
    }
    else {
        x = 0 - 2 * w;
        y = 0 - 2 * h;
    }

    initWindow("AcceleratedSurface", x, y, w, h, NULL);
#endif
#endif
}

void AcceleratedSurfaceHbd::finalize()
{
    if (m_window) {
        DestroyMainWindow(m_window);
    }
}

void AcceleratedSurfaceHbd::clientResize(const IntSize& size)
{
    UNUSED_PARAM(size);
}

void AcceleratedSurfaceHbd::willRenderFrame()
{
}

void AcceleratedSurfaceHbd::didRenderFrame()
{
    m_client.frameComplete();
}

int AcceleratedSurfaceHbd::getClientId()
{
    return g_mg_client_id;
}

} // namespace WebKit

