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
#include "WebViewHbd.h"

#include "APIPageConfiguration.h"
#include "DrawingAreaProxyCoordinatedGraphics.h"
#include "Logging.h"
#include "NativeWebKeyboardEvent.h"
#include "NativeWebMouseEvent.h"
#include "WKAPICast.h"
#include "WebEditCommandProxy.h"
#include "WebEventFactory.h"
#include "WebPageGroup.h"
#include "WebPageProxy.h"
#include "WebProcessPool.h"
#include "WebPageMessages.h"
#include <WebCore/Cursor.h>
#include <WebCore/Editor.h>
#include <WebCore/FloatRect.h>
#include <WebCore/IntRect.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/Region.h>
#include <cairo.h>
#include <cairo.h>

#ifdef CAIRO_HAS_DRM_SURFACE
#include <cairo/cairo-drm.h>
#endif

#include <wtf/FileSystem.h>
#include <wtf/text/StringBuffer.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/WTFString.h>

// For generate-forwarding-headers.pl
//#include <WebKit/WKBaseHbd.h>
#include <WebKit/WebKitDefines.h>
#include <WebKit/WKRetainPtr.h>
#include <WebKit/WebKit2_C.h>
#include <WebKit/WKAuthenticationDecisionListener.h>
#include <WebKit/WKAuthenticationChallenge.h>
#include <WebKit/WKProtectionSpace.h>
#include <WebKit/WKProtectionSpaceTypes.h>
#include <WebKit/WKCredential.h>
#include <WebKit/WKInspector.h>

#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

#include "NativeWebWheelEvent.h"
#include "ScrollGestureController.h"

//#define PRINT_PAINT_TIME

namespace WebKit {
using namespace WebCore;

static const int kMaxToolTipWidth = 250;

enum {
    UpdateActiveStateTimer = 1,
};

bool WebViewHbd::m_haveRegisteredWindowClass = false;

LRESULT WebViewHbd::WebViewWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (WebViewHbd* webView = reinterpret_cast<WebViewHbd*>(GetWindowAdditionalData2(hWnd)))
        return webView->wndProc(hWnd, message, wParam, lParam);

    if (message == MSG_CREATE) {
        IncludeWindowExStyle(hWnd, WS_EX_CLIPCHILDREN);
        ExcludeWindowStyle (hWnd, WS_HSCROLL);
        ExcludeWindowStyle (hWnd, WS_VSCROLL);

        return 0;
    }

    return DefaultControlProc(hWnd, message, wParam, lParam);
}

LRESULT WebViewHbd::wndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    LRESULT lResult = 0;
    bool handled = true;

    switch (message) {
    case MSG_CLOSE:
        {
            if(m_page->tryClose())
            {
                m_page->closePage();
            }
        }
        break;

    case MSG_DESTROY:
        m_isBeingDestroyed = true;
        close();
        break;

    case MSG_ERASEBKGND:
        lResult = 0;
        break;

    case MSG_PAINT:
        lResult = onPaintEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_MOUSEMOVE:
    case MSG_LBUTTONDOWN:
    case MSG_MBUTTONDOWN:
    case MSG_RBUTTONDOWN:
    case MSG_LBUTTONDBLCLK:
    case MSG_MBUTTONDBLCLK:
    case MSG_RBUTTONDBLCLK:
    case MSG_LBUTTONUP:
    case MSG_MBUTTONUP:
    case MSG_RBUTTONUP:
        lResult = onMouseEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_HSCROLL:
        lResult = onHorizontalScroll(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_VSCROLL:
        lResult = onVerticalScroll(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_SYSKEYDOWN:
    case MSG_KEYDOWN:
    case MSG_SYSCHAR:
    case MSG_CHAR:
    case MSG_SYSKEYUP:
    case MSG_KEYUP:
        lResult = onKeyEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_SIZECHANGING:
        lResult = onSizeEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_SETFOCUS:
        lResult = onSetFocusEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_KILLFOCUS:
        lResult = onKillFocusEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_TIMER:
        lResult = onTimerEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_SHOWWINDOW:
        lResult = onShowWindowEvent(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_SETCURSOR:
        lResult = onSetCursor(hWnd, message, wParam, lParam, handled);
        break;

    case MSG_COMMAND:
        if((int)wParam >= MSG_SELECTION_ID_START)
        {
            int select = (int)wParam - MSG_SELECTION_ID_START;
            m_page->process().send(Messages::WebPage::DidChangeSelectedIndexForActivePopupMenu(select), m_page->webPageID());
        }
        break;

    default:
        handled = false;
        break;
    }

    if (!handled)
        lResult = DefaultControlProc(hWnd, message, wParam, lParam);

    return lResult;
}

bool WebViewHbd::registerWebViewWindowClass()
{
    if (WebViewHbd::m_haveRegisteredWindowClass)
        return true;

    WebViewHbd::m_haveRegisteredWindowClass = true;

    WNDCLASS WebViewHbdClass;
    WebViewHbdClass.spClassName = WEBVIEWHBD_CTRL;
    WebViewHbdClass.dwStyle = WS_NONE;
    WebViewHbdClass.dwExStyle = WS_EX_NONE;
    WebViewHbdClass.hCursor = GetSystemCursor (IDC_ARROW);
#ifdef _MGSCHEMA_COMPOSITING
    WebViewHbdClass.dwBkColor = COLOR_lightwhite;
#else
    WebViewHbdClass.iBkColor  = PIXEL_lightwhite;
#endif
    WebViewHbdClass.WinProc = WebViewHbd::WebViewWndProc;

    return RegisterWindowClass (&WebViewHbdClass);
}

bool WebViewHbd::unregisterWebViewWindowClass()
{
    if (!WebViewHbd::m_haveRegisteredWindowClass)
        return false;

    bool ret =  UnregisterWindowClass (WEBVIEWHBD_CTRL);
    if (ret) {
        WebViewHbd::m_haveRegisteredWindowClass = false;
    }
    return ret;
}

static void defaultDrawBackgroundCallback(HWND hwnd, HDC dc, RECT rect)
{
    gal_pixel oldBrushColor = SetBrushColor(dc, PIXEL_lightwhite);
    ::FillBox(dc, rect.left, rect.top, RECTW(rect), RECTH(rect));
    SetBrushColor(dc, oldBrushColor);
}

WebViewHbd::WebViewHbd(RECT rect, const API::PageConfiguration& configuration, HWND parentWindow, LINT id, bool autoCreateWebPage)
    : m_parentWindow(parentWindow)
    , m_pageClient(std::make_unique<PageClientImpl>(*this))
    , m_scrollGestureController(makeUnique<ScrollGestureController>())
    , m_drawBackgroundCallback(defaultDrawBackgroundCallback)
    , m_acceleratedCompositingTimer(RunLoop::main(), this, &WebViewHbd::checkNeedsPaint)
{
    registerWebViewWindowClass();

    m_window = CreateWindow (WEBVIEWHBD_CTRL,
            "",
            WS_VISIBLE | WS_CHILD,
            id,
            rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, parentWindow, 0);

    SetWindowAdditionalData2(m_window, (DWORD)this);
    m_scrollGestureController->setWindow(m_window);
    m_rect = rect;
    m_size = IntRect(m_rect).size();

    if (autoCreateWebPage) {
        createWebPage(&configuration);
    }

}

WebViewHbd::WebViewHbd(RECT rect, HWND parentWindow, LINT id, bool autoCreateWebPage)
    : m_parentWindow(parentWindow)
    , m_pageClient(std::make_unique<PageClientImpl>(*this))
    , m_scrollGestureController(makeUnique<ScrollGestureController>())
    , m_drawBackgroundCallback(defaultDrawBackgroundCallback)
    , m_acceleratedCompositingTimer(RunLoop::main(), this, &WebViewHbd::checkNeedsPaint)
{
    registerWebViewWindowClass();

    m_window = CreateWindow (WEBVIEWHBD_CTRL,
            "",
            WS_VISIBLE | WS_CHILD,
            id,
            rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, parentWindow, 0);

    SetWindowAdditionalData2(m_window, (DWORD)this);
    m_scrollGestureController->setWindow(m_window);
    m_rect = rect;
    m_size = IntRect(m_rect).size();

    if (autoCreateWebPage) {
        //ASSERT(m_isVisible == IsWindowVisible(m_window));

        auto preferences = WebPreferences::create(String(), "WebKit2.", "WebKit2.");

        auto pageGroup = WebPageGroup::create("HbdMiniBrowser");
        auto pageConfiguration = API::PageConfiguration::create();
        auto procPool = WebKit::WebProcessPool::create(API::ProcessPoolConfiguration::create());
        pageConfiguration->setProcessPool(procPool.ptr());
        pageConfiguration->setPreferences(preferences.ptr());
        pageConfiguration->setPageGroup(pageGroup.ptr());


        createWebPage(pageConfiguration.ptr());
    }

}

void WebViewHbd::createWebPage(const API::PageConfiguration* configuration)
{
    if (m_page) {
        return;
    }

    auto pageConfiguration = configuration->copy();
    auto* preferences = pageConfiguration->preferences();
    if (!preferences && pageConfiguration->pageGroup()) {
        preferences = &pageConfiguration->pageGroup()->preferences();
        pageConfiguration->setPreferences(preferences);
    }

    WebProcessPool* processPool = pageConfiguration->processPool();
    m_page = processPool->createWebPage(*m_pageClient, WTFMove(pageConfiguration));
    m_acceleratedBackingStore = AcceleratedBackingStore::create(*m_page);
    m_page->initializeWebPage();
    m_page->setIntrinsicDeviceScaleFactor(m_intrinsicDeviceScaleFactor);
    m_size.scale( 1 / m_intrinsicDeviceScaleFactor);

    if (m_page->drawingArea()) {
        m_page->drawingArea()->setSize(m_size);
    }

    setIsInWindow(true);
    setIsVisible(true);
    updateActiveState();
}

WebViewHbd::~WebViewHbd()
{
}

void WebViewHbd::initialize()
{
}

LRESULT WebViewHbd::onMouseEvent(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, bool& handled)
{
    bool isTouchEvent = false;
    switch (message) {
    case MSG_LBUTTONDOWN:
        if(GetCapture() == HWND_NULL) {
            SetCapture(m_window);
        }
        SetFocus(m_window);
        isTouchEvent = true;
        m_isCapture = true;
        break;

    case MSG_LBUTTONUP:
        if(GetCapture() == m_window) {
            ReleaseCapture();
            //we must transfer the x,y coordinate
            //or when click link ,it may not response(the mouse postion is not correct
            int mouseX = LOWORD(lParam);
            int mouseY = HIWORD(lParam);
            ScreenToClient (m_window, &mouseX, &mouseY);
            lParam = MAKELONG(mouseX, mouseY);
        }
        isTouchEvent = true;
        m_isCapture = false;
        break;

    case MSG_MOUSEMOVE:
        if ((BOOL)wParam)
        {
            startTrackingMouseLeave();
        }
        else
        {
            stopTrackingMouseLeave();
        }
        if ((wParam & KS_LEFTBUTTON) && m_isCapture)
        {
            //we must transfer the x,y coordinate
            //or when click link ,it may not response(the mouse postion is not correct
            int mouseX = LOWORD(lParam);
            int mouseY = HIWORD(lParam);
            ScreenToClient (m_window, &mouseX, &mouseY);
            lParam = MAKELONG(mouseX, mouseY);
            isTouchEvent = true;

            if (m_scrollGestureController->gesturedEvent() ==
                    ScrollGestureController::GesturedEvent::Axis) {
                auto generatedEvent = m_scrollGestureController->handleEvent(
                        NativeWebTouchEvent(hWnd, message, wParam, lParam, m_page->deviceScaleFactor()));
                WTF::switchOn(generatedEvent,
                        [](ScrollGestureController::NoEvent&) { },
                        [&](ScrollGestureController::ClickEvent& clickEvent) { },
                        [&](ScrollGestureController::AutoEvent& autoEvent) { },
                        [&](ScrollGestureController::AxisEvent& axisEvent)
                        {
                            m_page->handleWheelEvent(NativeWebWheelEvent(
                                        axisEvent.event.hwnd,
                                        axisEvent.event.message,
                                        axisEvent.event.wParam,
                                        axisEvent.event.lParam,
                                        m_page->deviceScaleFactor()
                                        ));
                        });
                goto out;
            }
        }
        break;

    default:
        //ASSERT_NOT_REACHED();
        isTouchEvent = false;
        break;
    }

    if (m_isTouchEnabled)
    {
        if (isTouchEvent)
        {
            NativeWebTouchEvent event = NativeWebTouchEvent(hWnd, message, wParam, lParam, m_page->deviceScaleFactor());
            m_page->handleTouchEvent(event);
        }
    }
    else
    {
        NativeWebMouseEvent mouseEvent = NativeWebMouseEvent(hWnd, message, wParam, lParam, m_page->deviceScaleFactor());
        m_page->handleMouseEvent(mouseEvent);
    }

out:
    handled = true;
    return 0;
}

LRESULT WebViewHbd::onHorizontalScroll(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, bool& handled)
{
    ScrollDirection direction;
    ScrollGranularity granularity;
    switch (LOWORD(wParam)) {
    case SB_LINELEFT:
        granularity = ScrollByLine;
        direction = ScrollLeft;
        break;
    case SB_LINERIGHT:
        granularity = ScrollByLine;
        direction = ScrollRight;
        break;
    case SB_PAGELEFT:
        granularity = ScrollByDocument;
        direction = ScrollLeft;
        break;
    case SB_PAGERIGHT:
        granularity = ScrollByDocument;
        direction = ScrollRight;
        break;
    default:
        handled = false;
        return 0;
    }

    m_page->scrollBy(direction, granularity);

    handled = true;
    return 0;
}

LRESULT WebViewHbd::onVerticalScroll(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, bool& handled)
{
    ScrollDirection direction;
    ScrollGranularity granularity;
    switch (LOWORD(wParam)) {
    case SB_LINEDOWN:
        granularity = ScrollByLine;
        direction = ScrollDown;
        break;
    case SB_LINEUP:
        granularity = ScrollByLine;
        direction = ScrollUp;
        break;
    case SB_PAGEDOWN:
        granularity = ScrollByDocument;
        direction = ScrollDown;
        break;
    case SB_PAGEUP:
        granularity = ScrollByDocument;
        direction = ScrollUp;
        break;
    default:
        handled = false;
        return 0;
    }

    m_page->scrollBy(direction, granularity);

    handled = true;
    return 0;
}

LRESULT WebViewHbd::onKeyEvent(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, bool& handled)
{
    m_page->handleKeyboardEvent(NativeWebKeyboardEvent(hWnd, message, wParam, lParam));
    handled = true;
    return 0;
}

static void drawPageBackground(HDC dc, const WebPageProxy* page, const RECT& rect)
{
    auto& backgroundColor = page->backgroundColor();
    if (!backgroundColor || backgroundColor.value().isVisible())
        return;

    GAL_Color c = backgroundColor.value();
    gal_pixel newBrushColor = RGBA2Pixel(dc, c.r, c.g, c.b, c.a);
    gal_pixel oldBrushColor = SetBrushColor(dc, newBrushColor);
    ::FillBox(dc, rect.left, rect.top, RECTW(rect), RECTH(rect));
    SetBrushColor(dc, oldBrushColor);
}

void WebViewHbd::paint(HDC hdc, const IntRect& dirtyRect)
{
#ifdef PRINT_PAINT_TIME
    double begin = WallTime::now().secondsSinceEpoch().milliseconds();
    _WRN_PRINTF("%s|begin|now=%f\n",  __func__, begin);
#endif

    if (dirtyRect.isEmpty())
        return;

    m_page->endPrinting();

    int paintState = 0;
    if (auto* drawingArea = static_cast<DrawingAreaProxyCoordinatedGraphics*>(m_page->drawingArea())) {
        if (drawingArea->isInAcceleratedCompositingMode()) {
            if (!m_acceleratedBackingStore->paint(hdc, dirtyRect)) {
                paintState = -1;
            }
        }
        else {
            Region unpaintedRegion;
            paintState = drawingArea->paint(hdc, dirtyRect, unpaintedRegion);
            auto unpaintedRects = unpaintedRegion.rects();
            for (auto& rect : unpaintedRects) {
                drawPageBackground(hdc, m_page.get(), rect);
            }
        }
    }

    if (paintState == -1 && m_drawBackgroundCallback) {
        m_drawBackgroundCallback(m_window, hdc, dirtyRect);
    }

#ifdef PRINT_PAINT_TIME
    double end = WallTime::now().secondsSinceEpoch().milliseconds();
    _WRN_PRINTF("%s|end|now=%f|used=%fms\n\n",  __func__, end, (end-begin));
#endif
}

LRESULT WebViewHbd::onPaintEvent(HWND hWnd, UINT message, WPARAM, LPARAM, bool& handled)
{
    RECT rcPaint;
    GetUpdateRect(m_window, &rcPaint);
    int w = RECTW(rcPaint);
    int h = RECTH(rcPaint);

    HDC hdc = BeginPaint(m_window);
    if (!IsRectEmpty(&rcPaint) && !m_displaySuppressed && w < INT_MAX && h < INT_MAX) {
        paint(hdc, rcPaint);
    }
    EndPaint(m_window, hdc);

    handled = true;
    return 0;
}

LRESULT WebViewHbd::onSizeEvent(HWND, UINT, WPARAM, LPARAM lParam, bool& handled)
{
    RECT* rc = (RECT*)lParam;
    int width = RECTWP(rc);
    int height = RECTHP(rc);

    float scale = m_page->deviceScaleFactor();
    m_size.setWidth(width);
    m_size.setHeight(height);
    m_size.scale( 1 / scale);

    if (m_page && m_page->drawingArea()) {
        m_page->drawingArea()->setSize(m_size, m_nextResizeScrollOffset);
        m_nextResizeScrollOffset = IntSize();
    }

    handled = true;
    return 0;
}

LRESULT WebViewHbd::onSetFocusEvent(HWND, UINT, WPARAM, LPARAM lParam, bool& handled)
{
    m_page->activityStateDidChange(ActivityState::IsFocused);
    handled = true;
    return 0;
}

LRESULT WebViewHbd::onKillFocusEvent(HWND, UINT, WPARAM, LPARAM lParam, bool& handled)
{
    m_page->activityStateDidChange(ActivityState::IsFocused);
    handled = true;
    return 0;
}

LRESULT WebViewHbd::onTimerEvent(HWND hWnd, UINT, WPARAM wParam, LPARAM, bool& handled)
{
    switch (wParam) {
    case UpdateActiveStateTimer:
        KillTimer(hWnd, UpdateActiveStateTimer);
        updateActiveState();
        break;
    }

    handled = true;
    return 0;
}

LRESULT WebViewHbd::onShowWindowEvent(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, bool& handled)
{
    setIsVisible(wParam);
    handled = false;
    return 0;
}

LRESULT WebViewHbd::onSetCursor(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, bool& handled)
{
    if (!m_lastCursorSet) {
        handled = false;
        return 0;
    }

    ::SetCursor(m_lastCursorSet);
    return 0;
}

void WebViewHbd::updateActiveState()
{
    m_page->activityStateDidChange(ActivityState::WindowIsActive);
}

void WebViewHbd::updateActiveStateSoon()
{
    SetTimer(m_window, UpdateActiveStateTimer, 0);
}

void WebViewHbd::startTrackingMouseLeave()
{
    if (m_trackingMouseLeave)
        return;
    m_trackingMouseLeave = true;
}

void WebViewHbd::stopTrackingMouseLeave()
{
    if (!m_trackingMouseLeave)
        return;
    m_trackingMouseLeave = false;
}

void WebViewHbd::close()
{
    if (m_window) {
        if (!m_isBeingDestroyed)
            DestroyWindow(m_window);
        m_window = 0;
    }
    m_page->close();
}

HCURSOR WebViewHbd::cursorToShow() const
{
    if (!m_page->hasRunningProcess())
        return 0;

    static HCURSOR arrowCursor = GetSystemCursor(IDC_ARROW);
    if (m_overrideCursor && m_webCoreCursor == arrowCursor)
        return m_overrideCursor;

    return m_webCoreCursor;
}

void WebViewHbd::setCursor(const WebCore::Cursor& cursor)
{
    if (!cursor.platformCursor())
        return;

    m_webCoreCursor = cursor.platformCursor();
    updateNativeCursor();
}

void WebViewHbd::updateNativeCursor()
{
    m_lastCursorSet = cursorToShow();
    if (!m_lastCursorSet)
        return;
    ::SetCursor(m_lastCursorSet);
}

void WebViewHbd::setOverrideCursor(HCURSOR overrideCursor)
{
    m_overrideCursor = overrideCursor;
    updateNativeCursor();
}

void WebViewHbd::setIsInWindow(bool isInWindow)
{
    m_isInWindow = isInWindow;
    if (m_page) {
        m_page->activityStateDidChange(ActivityState::IsInWindow);
    }
}


void WebViewHbd::setIsVisible(bool isVisible)
{
    m_isVisible = isVisible;
    if (m_page) {
        m_page->activityStateDidChange(ActivityState::IsVisible);
    }
}

bool WebViewHbd::isWindowActive()
{
    HWND activeWindow = GetActiveWindow();
    return (activeWindow && m_window);
}

bool WebViewHbd::isFocused()
{
    return GetFocusChild(m_parentWindow) == m_window;
}

bool WebViewHbd::isVisible()
{
    return m_isVisible;
}

bool WebViewHbd::isInWindow()
{
    return m_isInWindow;
}

void WebViewHbd::setScrollOffsetOnNextResize(const IntSize& scrollOffset)
{
    m_nextResizeScrollOffset = scrollOffset;
}

void WebViewHbd::setViewNeedsDisplay(const WebCore::Region& region)
{
    if (m_displaySuppressed) {
        return;
    }

    if (m_paintAll) {
        m_paintAll = false;
        UpdateWindow(m_window, false);
        return;
    }

#if 0
    const RECT r = region.bounds();
    InvalidateRect(m_window, &r, true);
#else
    /* NOTE: optimized by VW 20230617 */
    float scale = m_page->deviceScaleFactor();
    for (const auto& rect : region.rects()) {
        IntRect int_rc = rect;
        int_rc.scale(scale);
        RECT rc = int_rc;
        InvalidateRect(m_window, &rc, false);
    }
#endif
}

void WebViewHbd::didCommitLoadForMainFrame(bool useCustomRepresentation)
{
}

void WebViewHbd::didFinishLoadingDataForCustomRepresentation(const String& suggestedFilename, const IPC::DataReference&)
{
}

double WebViewHbd::customRepresentationZoomFactor()
{
    return 1;
}

void WebViewHbd::setCustomRepresentationZoomFactor(double)
{
}

void WebViewHbd::findStringInCustomRepresentation(const String&, FindOptions, unsigned)
{
}

void WebViewHbd::countStringMatchesInCustomRepresentation(const String&, FindOptions, unsigned)
{
}

HWND WebViewHbd::nativeWindow()
{
    return m_window;
}

void WebViewHbd::setToolTip(const String& toolTip)
{
}

void WebViewHbd::enterAcceleratedCompositingMode(const LayerTreeContext& layerTreeContext)
{
    m_acceleratedCompositingTimer.startRepeating(10_ms);
    m_acceleratedBackingStore->update(layerTreeContext);
}

void WebViewHbd::exitAcceleratedCompositingMode()
{
    m_acceleratedCompositingTimer.stop();
    m_acceleratedBackingStore->update(LayerTreeContext());
}

void WebViewHbd::updateAcceleratedCompositingMode(const LayerTreeContext& layerTreeContext)
{
    m_acceleratedBackingStore->update(layerTreeContext);
}

void WebViewHbd::updateClientWindowInfo(int clientId, uintptr_t handle)
{
    m_acceleratedBackingStore->updateClientWindowInfo(clientId, handle);
}

void WebViewHbd::checkNeedsPaint()
{
    if (m_acceleratedBackingStore->needsPaint()) {
        UpdateWindow(m_window, false);
    }
}

void WebViewHbd::setIntrinsicDeviceScaleFactor(float scaleFactor)
{
    m_intrinsicDeviceScaleFactor = scaleFactor;
    if (m_page) {
        m_page->setIntrinsicDeviceScaleFactor(m_intrinsicDeviceScaleFactor);
        m_size.scale( 1 / m_intrinsicDeviceScaleFactor);

        if (m_page->drawingArea()) {
            m_page->drawingArea()->setSize(m_size);
        }
    }
}

} // namespace WebKit
