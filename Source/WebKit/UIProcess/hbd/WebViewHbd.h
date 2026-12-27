/* 
 * Copyright (C) 2020 Beijing FMSoft Technologies Co., Ltd.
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

#pragma once

#include "APIObject.h"
#include "PageClientImpl.h"
#include "AcceleratedBackingStore.h"
#include "WKView.h"
#include "WebPageProxy.h"
#include <HBDX11.h>
#include <wtf/Forward.h>
#include <wtf/RefPtr.h>
#include <WebCore/IntSize.h>


#define   WEBVIEWHBD_CTRL   ("WebViewHbdCTRL")

namespace WebKit {
class ScrollGestureController;

#define MSG_SELECTION_ID_START  1050

class DrawingAreaProxy;

class WebViewHbd
    : public API::ObjectImpl<API::Object::Type::View> {
public:
    static bool registerWebViewWindowClass();
    static bool unregisterWebViewWindowClass();
    static bool m_haveRegisteredWindowClass;

    static Ref<WebViewHbd> create(RECT rect, const API::PageConfiguration& configuration, HWND parentWindow, LINT id)
    {
        auto webView = adoptRef(*new WebViewHbd(rect, configuration, parentWindow, id, true));
        webView->initialize();
        return webView;
    }
    static Ref<WebViewHbd> create(RECT rect, HWND parentWindow, LINT id)
    {
        auto webView = adoptRef(*new WebViewHbd(rect, parentWindow, id, true));
        webView->initialize();
        return webView;
    }

    static Ref<WebViewHbd> createForWebKitWebView(RECT rect, HWND parentWindow, LINT id, void *webkitWebView)
    {
        auto webView = adoptRef(*new WebViewHbd(rect, parentWindow, id, false));
        webView->initialize();
        webView->setTouchEnabled(true);
        webView->m_webkitWebView = webkitWebView;
        return webView;
    }
    ~WebViewHbd();

    HWND window() const { return m_window; }
    void setIsInWindow(bool);
    void setIsVisible(bool);
    bool isWindowActive();
    bool isFocused();
    bool isVisible();
    bool isInWindow();
    void setCursor(const WebCore::Cursor&);
    void setOverrideCursor(HCURSOR);
    void setScrollOffsetOnNextResize(const WebCore::IntSize&);
    void initialize();
    void setToolTip(const String&);

    void setViewNeedsDisplay(const WebCore::Region&);

    void createWebPage(const API::PageConfiguration* configuration);
    WebPageProxy* page() const { return m_page.get(); }
    void* webkitWebView() { return m_webkitWebView; }

    DrawingAreaProxy* drawingArea() { return page() ? page()->drawingArea() : nullptr; }
    WebKit::ScrollGestureController& scrollGestureController() const { return *m_scrollGestureController; }

    void setTouchEnabled(bool enable) { m_isTouchEnabled = enable; }
    bool isTouchEnabled() { return m_isTouchEnabled; }

    void setDrawBackgroundCallback(void (*callback)(HWND hWnd, HDC hdc, RECT rect)) { m_drawBackgroundCallback = callback; }

    void setDisplaySuppressed(bool v) { m_displaySuppressed = v;  m_paintAll = !m_displaySuppressed; }
    bool getDisplaySuppressed() { return m_displaySuppressed; }

    void enterAcceleratedCompositingMode(const LayerTreeContext&);
    void exitAcceleratedCompositingMode();
    void updateAcceleratedCompositingMode(const LayerTreeContext&);
    void updateClientWindowInfo(int clientId, uintptr_t handle);
    float getIntrinsicDeviceScaleFactor(void) { return m_intrinsicDeviceScaleFactor; }
    void setIntrinsicDeviceScaleFactor(float scaleFactor);
    WebCore::IntSize getSize(void) { return m_size; }

private:
    WebViewHbd(RECT, const API::PageConfiguration&, HWND parentWindow, LINT id, bool autoCreateWebPage);
    WebViewHbd(RECT, HWND parentWindow, LINT id, bool autoCreateWebPage);

    static LRESULT WebViewWndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT wndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

    LRESULT onMouseEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onHorizontalScroll(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onVerticalScroll(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onKeyEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onPaintEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onSizeEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onSetFocusEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onKillFocusEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onTimerEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onShowWindowEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);
    LRESULT onSetCursor(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled);

    void paint(HDC, const WebCore::IntRect& dirtyRect);

    void updateActiveState();
    void updateActiveStateSoon();

    void startTrackingMouseLeave();
    void stopTrackingMouseLeave();

    void close();

    HCURSOR cursorToShow() const;
    void updateNativeCursor();

    void didCommitLoadForMainFrame(bool useCustomRepresentation);
    void didFinishLoadingDataForCustomRepresentation(const String& suggestedFilename, const IPC::DataReference&);
    virtual double customRepresentationZoomFactor();
    virtual void setCustomRepresentationZoomFactor(double);

    virtual void findStringInCustomRepresentation(const String&, FindOptions, unsigned maxMatchCount);
    virtual void countStringMatchesInCustomRepresentation(const String&, FindOptions, unsigned maxMatchCount);

    virtual HWND nativeWindow();

    void checkNeedsPaint();

    HWND m_parentWindow { 0 };
    HWND m_window { 0 };
    HWND m_topLevelParentWindow { 0 };
    WTF::String m_toolTip;

    WebCore::IntSize m_nextResizeScrollOffset;

    HCURSOR m_lastCursorSet { nullptr };
    HCURSOR m_webCoreCursor { nullptr };
    HCURSOR m_overrideCursor { nullptr };

    bool m_isInWindow { false };
    bool m_isVisible { false };
    bool m_trackingMouseLeave { false };
    bool m_isBeingDestroyed { false };

    bool m_isTouchEnabled { false };
    bool m_isCapture { false };
    bool m_displaySuppressed { false };
    bool m_paintAll { false };
    float m_intrinsicDeviceScaleFactor { 1 };

    std::unique_ptr<WebKit::PageClientImpl> m_pageClient;
    RefPtr<WebPageProxy> m_page;
    std::unique_ptr<WebKit::ScrollGestureController> m_scrollGestureController;

    RECT m_rect;
    WebCore::IntSize m_size;
    void *m_webkitWebView;
    void (*m_drawBackgroundCallback)(HWND hWnd, HDC hdc, RECT rect);

    std::unique_ptr<AcceleratedBackingStore> m_acceleratedBackingStore;

    RunLoop::Timer<WebViewHbd> m_acceleratedCompositingTimer;
};

} // namespace WebKit
