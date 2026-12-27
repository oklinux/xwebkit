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
#include "PageClientImpl.h"

#include "DrawingAreaProxyCoordinatedGraphics.h"
#include "NativeWebKeyboardEvent.h"
#include "NativeWebMouseEvent.h"
#include "NativeWebWheelEvent.h"
#include "ViewSnapshotStore.h"
#include "WebContextMenuProxyHbd.h"
#include "WebPopupMenuProxyHbd.h"
#include "WebEventFactory.h"
#include "WebPageProxy.h"
#include "WebProcessPool.h"
#include "WebViewHbd.h"
#include <WebCore/CairoUtilities.h>
#include <WebCore/Cursor.h>
#include <WebCore/DOMPasteAccess.h>
#include <WebCore/EventNames.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/RefPtrCairo.h>
#include <wtf/Compiler.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

namespace WebKit {
using namespace WebCore;

static constexpr float autoScrollTime { 1500 }; // ms
const float autoScrollTimerRepeating = 20; //ms
const int minAnimFrames = autoScrollTime / autoScrollTimerRepeating / 3;

PageClientImpl::PageClientImpl(WebViewHbd& view)
    : m_view(view)
    , m_autoScrollTimer(*this, &PageClientImpl::autoScrollTimerFired)
//    , m_timingFunction(CubicBezierTimingFunction::create(CubicBezierTimingFunction::TimingFunctionPreset::EaseOut))
    , m_timingFunction(CubicBezierTimingFunction::create(0.17, 0.89, 0.45, 1.0))
    , m_autoScrollTime(autoScrollTime)
{
}

// PageClient's pure virtual functions
std::unique_ptr<DrawingAreaProxy> PageClientImpl::createDrawingAreaProxy(WebProcessProxy& process)
{
    return std::make_unique<DrawingAreaProxyCoordinatedGraphics>(*m_view.page(), process);
}

void PageClientImpl::setViewNeedsDisplay(const WebCore::Region& region)
{
    m_view.setViewNeedsDisplay(region);
}

void PageClientImpl::requestScroll(const WebCore::FloatPoint&, const WebCore::IntPoint&)
{
    notImplementedHBD();
}

WebCore::FloatPoint PageClientImpl::viewScrollPosition()
{
    notImplementedHBD();
    return { };
}

WebCore::IntSize PageClientImpl::viewSize()
{
    return m_view.getSize();
}

bool PageClientImpl::isViewWindowActive()
{
    return m_view.isWindowActive();
}

bool PageClientImpl::isViewFocused()
{
    return m_view.isFocused();
}

bool PageClientImpl::isViewVisible()
{
    return m_view.isVisible();
}

bool PageClientImpl::isViewInWindow()
{
    return m_view.isInWindow();
}

void PageClientImpl::PageClientImpl::processWillSwap()
{
    notImplementedHBD();
}

void PageClientImpl::PageClientImpl::processDidExit()
{
    notImplementedHBD();
}

void PageClientImpl::didRelaunchProcess()
{
    notImplementedHBD();
}

void PageClientImpl::toolTipChanged(const String&, const String& newToolTip)
{
    m_view.setToolTip(newToolTip);
}

void PageClientImpl::setCursor(const WebCore::Cursor& cursor)
{
    m_view.setCursor(cursor);
}

void PageClientImpl::setCursorHiddenUntilMouseMoves(bool /* hiddenUntilMouseMoves */)
{
    notImplementedHBD();
}

void PageClientImpl::didChangeViewportProperties(const WebCore::ViewportAttributes&)
{
    notImplementedHBD();
}

void PageClientImpl::registerEditCommand(Ref<WebEditCommandProxy>&& command, UndoOrRedo undoOrRedo)
{
    m_undoController.registerEditCommand(WTFMove(command), undoOrRedo);
}

void PageClientImpl::clearAllEditCommands()
{
    m_undoController.clearAllEditCommands();
}

bool PageClientImpl::canUndoRedo(UndoOrRedo undoOrRedo)
{
    return m_undoController.canUndoRedo(undoOrRedo);
}

void PageClientImpl::executeUndoRedo(UndoOrRedo undoOrRedo)
{
    m_undoController.executeUndoRedo(undoOrRedo);
}

FloatRect PageClientImpl::convertToDeviceSpace(const FloatRect& viewRect)
{
    notImplementedHBD();
    return viewRect;
}

FloatRect PageClientImpl::convertToUserSpace(const FloatRect& viewRect)
{
    notImplementedHBD();
    return viewRect;
}

IntPoint PageClientImpl::screenToRootView(const IntPoint& point)
{
    return IntPoint();
}

IntRect PageClientImpl::rootViewToScreen(const IntRect& rect)
{
    return IntRect();
}

WebCore::IntPoint PageClientImpl::accessibilityScreenToRootView(const WebCore::IntPoint& point)
{
    return screenToRootView(point);
}

WebCore::IntRect PageClientImpl::rootViewToAccessibilityScreen(const WebCore::IntRect& rect)    
{
    return rootViewToScreen(rect);
}

void PageClientImpl::doneWithKeyEvent(const NativeWebKeyboardEvent& event, bool wasEventHandled)
{
    notImplementedHBD();
}

RefPtr<WebPopupMenuProxy> PageClientImpl::createPopupMenuProxy(WebPageProxy& page)
{
    return WebPopupMenuProxyHbd::create(m_view.window(), page);
}

Ref<WebContextMenuProxy> PageClientImpl::createContextMenuProxy(WebPageProxy& page, ContextMenuContextData&& context, const UserData& userData)
{
    return WebContextMenuProxyHbd::create(page, WTFMove(context), userData);
}

RefPtr<WebColorPicker> PageClientImpl::createColorPicker(WebPageProxy* page, const WebCore::Color& color, const WebCore::IntRect& rect, Vector<WebCore::Color>&&)
{
    notImplementedHBD();
    return nullptr;
}

#if ENABLE(DATE_AND_TIME_INPUT_TYPES)
RefPtr<WebDateTimePicker> PageClientImpl::createDateTimePicker(WebPageProxy& page)
{
    notImplementedHBD();
    return nullptr;
}
#endif

#if ENABLE(DATALIST_ELEMENT)
RefPtr<WebDataListSuggestionsDropdown> PageClientImpl::createDataListSuggestionsDropdown(WebPageProxy& page)
{
    notImplementedHBD();
    return nullptr;
}
#endif

void PageClientImpl::enterAcceleratedCompositingMode(const LayerTreeContext& layerTreeContext)
{
    m_view.enterAcceleratedCompositingMode(layerTreeContext);
}

void PageClientImpl::exitAcceleratedCompositingMode()
{
    m_view.exitAcceleratedCompositingMode();
}

void PageClientImpl::updateAcceleratedCompositingMode(const LayerTreeContext& layerTreeContext)
{
    m_view.updateAcceleratedCompositingMode(layerTreeContext);
}

void PageClientImpl::updateClientWindowInfo(int clientId, uintptr_t handle)
{
    m_view.updateClientWindowInfo(clientId, handle);
}

void PageClientImpl::pageClosed()
{
    notImplementedHBD();
}

void PageClientImpl::preferencesDidChange()
{
    notImplementedHBD();
}

void PageClientImpl::selectionDidChange()
{
    notImplementedHBD();
}

RefPtr<ViewSnapshot> PageClientImpl::takeViewSnapshot(std::optional<WebCore::IntRect>&& clipRect)
{
    notImplementedHBD();
    return nullptr;
}

void PageClientImpl::didChangeContentSize(const IntSize& size)
{
    notImplementedHBD();
}

#if ENABLE(DRAG_SUPPORT)
void PageClientImpl::startDrag(Ref<SelectionData>&& selection, DragOperation dragOperation, RefPtr<ShareableBitmap>&& dragImage)
{
    notImplementedHBD();
}

void PageClientImpl::didPerformDragControllerAction()
{
    notImplementedHBD();
}
#endif

void PageClientImpl::handleDownloadRequest(DownloadProxy& download)
{
    notImplementedHBD();
}

void PageClientImpl::didCommitLoadForMainFrame(const String& /* mimeType */, bool /* useCustomContentProvider */ )
{
    notImplementedHBD();
}

#if ENABLE(FULLSCREEN_API)
WebFullScreenManagerProxyClient& PageClientImpl::fullScreenManagerProxyClient()
{
    return *this;
}

void PageClientImpl::closeFullScreenManager()
{
    notImplementedHBD();
}

bool PageClientImpl::isFullScreen()
{
    notImplementedHBD();
    return false;
}

void PageClientImpl::enterFullScreen()
{
    notImplementedHBD();
}

void PageClientImpl::exitFullScreen()
{
    notImplementedHBD();
}

void PageClientImpl::beganEnterFullScreen(const IntRect& /* initialFrame */, const IntRect& /* finalFrame */)
{
    notImplementedHBD();
}

void PageClientImpl::beganExitFullScreen(const IntRect& /* initialFrame */, const IntRect& /* finalFrame */)
{
    notImplementedHBD();
}

#endif // ENABLE(FULLSCREEN_API)

#if ENABLE(TOUCH_EVENTS)
void PageClientImpl::doneWithTouchEvent(const NativeWebTouchEvent& event, bool wasEventHandled)
{
    if (wasEventHandled)
        return;

    stopAutoScroll();

    // GestureController handle
    auto& scrollGestureController = m_view.scrollGestureController();

    auto generatedEvent = scrollGestureController.handleEvent(event);
    WTF::switchOn(generatedEvent,
        [](ScrollGestureController::NoEvent&) { },
        [&](ScrollGestureController::ClickEvent& clickEvent)
        {
            // Mouse down on the point of the click.
            m_view.page()->handleMouseEvent(NativeWebMouseEvent(
                        clickEvent.downEvent.hwnd,
                        clickEvent.downEvent.message,
                        clickEvent.downEvent.wParam,
                        clickEvent.downEvent.lParam,
                        m_view.page()->deviceScaleFactor()
                        ));

            // Mouse up on the same location.
            m_view.page()->handleMouseEvent(NativeWebMouseEvent(
                        clickEvent.upEvent.hwnd,
                        clickEvent.upEvent.message,
                        clickEvent.upEvent.wParam,
                        clickEvent.upEvent.lParam,
                        m_view.page()->deviceScaleFactor()
                        ));
        },
        [&](ScrollGestureController::AxisEvent& axisEvent)
        {
            m_view.page()->handleWheelEvent(NativeWebWheelEvent(
                        axisEvent.event.hwnd,
                        axisEvent.event.message,
                        axisEvent.event.wParam,
                        axisEvent.event.lParam,
                        m_view.page()->deviceScaleFactor()
                        ));
        },
        [&](ScrollGestureController::AutoEvent& autoEvent)
        {
            doAutoScroll(autoEvent);
        });
}
#endif // ENABLE(TOUCH_EVENTS)

void PageClientImpl::wheelEventWasNotHandledByWebCore(const NativeWebWheelEvent& event)
{
#if 0
    if (m_isAutoScroll) {
        stopAutoScroll();
    }
#endif
}

void PageClientImpl::didFinishLoadingDataForCustomContentProvider(const String&, const IPC::DataReference&)
{
    notImplementedHBD();
}

void PageClientImpl::navigationGestureDidBegin()
{
    notImplementedHBD();
}

void PageClientImpl::navigationGestureWillEnd(bool, WebBackForwardListItem&)
{
    notImplementedHBD();
}

void PageClientImpl::navigationGestureDidEnd(bool, WebBackForwardListItem&)
{
    notImplementedHBD();
}

void PageClientImpl::navigationGestureDidEnd()
{
    notImplementedHBD();
}

void PageClientImpl::willRecordNavigationSnapshot(WebBackForwardListItem&)
{
    notImplementedHBD();
}

void PageClientImpl::didRemoveNavigationGestureSnapshot()
{
    notImplementedHBD();
}

void PageClientImpl::didStartProvisionalLoadForMainFrame()
{
//    if (WEBKIT_IS_WEB_VIEW(m_view))
//        webkitWebViewWillStartLoad(WEBKIT_WEB_VIEW(m_view));

//    webkitWebViewBaseDidStartProvisionalLoadForMainFrame(WEBKIT_WEB_VIEW_BASE(m_view));

//    notImplementedHBD();
}

void PageClientImpl::didFirstVisuallyNonEmptyLayoutForMainFrame()
{
    notImplementedHBD();
}

void PageClientImpl::didFinishNavigation(API::Navigation* navigation)
{
    notImplementedHBD();
}

void PageClientImpl::didFailNavigation(API::Navigation* navigation)
{
    notImplementedHBD();
}

void PageClientImpl::didSameDocumentNavigationForMainFrame(SameDocumentNavigationType type)
{
    notImplementedHBD();
}

void PageClientImpl::didRestoreScrollPosition()
{
    notImplementedHBD();
}

void PageClientImpl::didChangeBackgroundColor()
{
    notImplementedHBD();
}

void PageClientImpl::refView()
{
    notImplementedHBD();
}

void PageClientImpl::derefView()
{
    notImplementedHBD();
}

HWND PageClientImpl::viewWidget()
{
    return m_view.window();
}


void *PageClientImpl::webkitWebView()
{
    return m_view.webkitWebView();
}

#if ENABLE(VIDEO) && USE(GSTREAMER)
bool PageClientImpl::decidePolicyForInstallMissingMediaPluginsPermissionRequest(InstallMissingMediaPluginsPermissionRequest& request)
{
    notImplementedHBD();
    return false;
}
#endif

void PageClientImpl::requestDOMPasteAccess(const IntRect&, const String&, CompletionHandler<void(WebCore::DOMPasteAccessResponse)>&& completionHandler)
{
    completionHandler(WebCore::DOMPasteAccessResponse::DeniedForGesture);
}

UserInterfaceLayoutDirection PageClientImpl::userInterfaceLayoutDirection()
{
    notImplementedHBD();
    return UserInterfaceLayoutDirection::LTR;
}

bool PageClientImpl::effectiveAppearanceIsDark() const
{
    notImplementedHBD();
    return false;
}

#if USE(WPE_RENDERER)
IPC::Attachment PageClientImpl::hostFileDescriptor()
{
    notImplementedHBD();
    return -1;
}
#endif

void PageClientImpl::didChangeWebPageID() const
{
    notImplementedHBD();
}

void PageClientImpl::doAutoScroll(ScrollGestureController::AutoEvent& autoEvent)
{
    m_autoScrollOffsetX = autoEvent.offset_x;
    m_autoScrollDirectionX = autoEvent.direction_x;
    m_autoScrollLastPosX = 0;

    m_autoScrollOffsetY = autoEvent.offset_y;
    m_autoScrollDirectionY = autoEvent.direction_y;
    m_autoScrollLastPosY = 0;

    m_autoScrollPosition = autoEvent.position;

    if (m_autoScrollOffsetX > m_autoScrollOffsetY) {
        m_autoScrollTime = m_autoScrollOffsetX;
    }
    else {
        m_autoScrollTime = m_autoScrollOffsetY;
    }

    if (m_autoScrollTime > autoScrollTime) {
        m_autoScrollTime = autoScrollTime;
    }

    m_autoScrollStartTime = MonotonicTime::now();
    m_autoScrollStopTime = m_autoScrollStartTime + Seconds::fromMilliseconds(m_autoScrollTime);
    m_autoScrollTimer.startRepeating(Seconds::fromMilliseconds(autoScrollTimerRepeating));
    m_isAutoScroll = true;
    m_counter = 0;

    autoScrollTimerFired();
}

void PageClientImpl::stopAutoScroll()
{
    if (m_autoScrollTimer.isActive()) {
        m_autoScrollTimer.stop();
    }
    m_isAutoScroll = false;
    m_counter = 0;
}

void PageClientImpl::autoScrollTimerFired()
{
    m_counter++;
    MonotonicTime now = MonotonicTime::now();

    float elapsedTime = (now - m_autoScrollStartTime).value();
    float duration = Seconds::fromMilliseconds(m_autoScrollTime).value();
    float inputTime = elapsedTime / duration;
    double trans = m_timingFunction->transformTime(inputTime, duration);

    float pos, move;

    int x = 0;
    int y = 0;

    // x
    pos = m_autoScrollOffsetX * trans;
    move = pos - m_autoScrollLastPosX;
    if (fabs(move) < 1.0) {
        move = 0.0;
    }
    m_autoScrollLastPosX = m_autoScrollLastPosX + move;
    x = (m_autoScrollDirectionX == WebCore::ScrollLeft) ? move : -move;


    // y
    pos = m_autoScrollOffsetY * trans;
    move = pos - m_autoScrollLastPosY;
    if (fabs(move) < 1.0) {
        move = 0.0;
    }
    m_autoScrollLastPosY = m_autoScrollLastPosY + move;
    y = (m_autoScrollDirectionY == WebCore::ScrollUp) ? move : -move;

    m_view.page()->handleWheelEvent(NativeWebWheelEvent(
                HWND_NULL,
                0,
                MAKELONG(x, y),
                m_autoScrollPosition,
                m_view.page()->deviceScaleFactor()
                ));

    if (now > m_autoScrollStopTime ||
            (m_autoScrollLastPosX >= m_autoScrollOffsetX &&
            m_autoScrollLastPosY >= m_autoScrollOffsetY) ||
            (m_counter > minAnimFrames && x < 1  && y < 1)) {
        stopAutoScroll();
    }
}

} // namespace WebKit
