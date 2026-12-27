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
#include "RemoteWebInspectorUIProxy.h"

#if ENABLE(REMOTE_INSPECTOR)

#include "APIPageConfiguration.h"
#include "WebPageGroup.h"
#include "WebPageProxy.h"
#include "RemoteWebInspectorUIMessages.h"
#include "WebInspectorUIProxy.h"
#include "WebPageGroup.h"

#include "WebViewHbd.h"
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <WebCore/IntRect.h>
#include <WebCore/CertificateInfo.h>
#include <wtf/text/Base64.h>

namespace WebKit {

const char* RemoteWebInspectorUIProxyClassName = "RemoteWebInspectorUIProxyClass";

LRESULT RemoteWebInspectorUIProxy::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (RemoteWebInspectorUIProxy* client = reinterpret_cast<RemoteWebInspectorUIProxy*>(GetWindowAdditionalData2(hWnd)))
    {
        switch (msg) {
            case MSG_SIZECHANGING:
                return client->sizeChange();
            case MSG_CLOSE:
                return client->onClose();
            default:
                break;
        }
    }

    return DefaultControlProc(hWnd, msg, wParam, lParam);
}

static bool registerWindowClass()
{
    static bool haveRegisteredWindowClass = false;
    if (haveRegisteredWindowClass)
        return true;

    WNDCLASS wcex;
    wcex.spClassName = RemoteWebInspectorUIProxyClassName;
    wcex.dwStyle = WS_NONE;
    wcex.dwExStyle = WS_EX_NONE;
    wcex.hCursor = GetSystemCursor (IDC_ARROW);
#ifdef _MGSCHEMA_COMPOSITING
    wcex.dwBkColor = COLOR_lightwhite;
#else
    wcex.iBkColor  = PIXEL_lightwhite;
#endif
    wcex.WinProc = RemoteWebInspectorUIProxy::WndProc;

    return RegisterWindowClass (&wcex);
}

LRESULT RemoteWebInspectorUIProxy::sizeChange()
{
    if (!m_webView)
        return 0;

    RECT rect;
    ::GetClientRect(m_frontendHandle, &rect);
    ::MoveWindow(m_webView->window(), rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, true);
    return 0;
}

LRESULT RemoteWebInspectorUIProxy::onClose()
{
    ::ShowWindow(m_frontendHandle, SW_HIDE);
    frontendDidClose();
    return 0;
}

WebPageProxy* RemoteWebInspectorUIProxy::platformCreateFrontendPageAndWindow()
{
    auto preferences = WebPreferences::create(String(), "WebKit2.", "WebKit2.");
    preferences->setAllowFileAccessFromFileURLs(true);

#if ENABLE(DEVELOPER_MODE)
    // Allow developers to inspect the Web Inspector in debug builds without changing settings.
    preferences->setDeveloperExtrasEnabled(true);
    preferences->setLogsPageMessagesToSystemConsoleEnabled(true);
#endif

    auto pageGroup = WebPageGroup::create(WebKit::defaultInspectorPageGroupIdentifierForPage(nullptr));

    auto pageConfiguration = API::PageConfiguration::create();
    pageConfiguration->setProcessPool(&WebKit::defaultInspectorProcessPool(inspectorLevelForPage(nullptr)));
    pageConfiguration->setPreferences(preferences.ptr());
    pageConfiguration->setPageGroup(pageGroup.ptr());

    WebCore::IntRect rect(60, 200, 1500, 1000);
    registerWindowClass();
    // FIXME: parentWindow
    m_frontendHandle = CreateWindow (RemoteWebInspectorUIProxyClassName,
            "",
            WS_VISIBLE | WS_CHILD,
            101,
            rect.x(), rect.y(), rect.width(), rect.height(), NULL, 0);

    SetWindowAdditionalData2(m_frontendHandle, (DWORD)this);
    ShowWindow(m_frontendHandle, SW_SHOW);

    RECT r;
    ::GetClientRect(m_frontendHandle, &r);
    m_webView = WebViewHbd::create(r, pageConfiguration, m_frontendHandle, 102);
    return m_webView->page();
}

void RemoteWebInspectorUIProxy::platformCloseFrontendPageAndWindow()
{
    ::DestroyWindow(m_frontendHandle);
}

void RemoteWebInspectorUIProxy::platformResetState()
{
}

void RemoteWebInspectorUIProxy::platformBringToFront()
{
    // TODO
}

void RemoteWebInspectorUIProxy::platformSave(const String& suggestedURL, const String& content, bool base64Encoded, bool forceSaveDialog)
{
}

void RemoteWebInspectorUIProxy::platformAppend(const String&, const String&)
{
}

void RemoteWebInspectorUIProxy::platformSetSheetRect(const WebCore::FloatRect&)
{
}

void RemoteWebInspectorUIProxy::platformSetForcedAppearance(WebCore::InspectorFrontendClient::Appearance)
{
}

void RemoteWebInspectorUIProxy::platformStartWindowDrag()
{
}

void RemoteWebInspectorUIProxy::platformOpenURLExternally(const String&)
{
}

void RemoteWebInspectorUIProxy::platformShowCertificate(const WebCore::CertificateInfo&)
{
}

} // namespace WebKit

#endif // ENABLE(REMOTE_INSPECTOR)
