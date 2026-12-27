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
#include "WebKitWebViewBase.h"

#include "APIPageConfiguration.h"
#include "AcceleratedBackingStore.h"
#include "DragSource.h"
#include "DrawingAreaProxyCoordinatedGraphics.h"
#include "DropTarget.h"
#include "InputMethodFilter.h"
#include "KeyBindingTranslator.h"
#include "NativeWebKeyboardEvent.h"
#include "NativeWebMouseEvent.h"
#include "NativeWebWheelEvent.h"
#include "PageClientImpl.h"
//#include "PointerLockManager.h"
#include "ViewGestureController.h"
#include "WebEventFactory.h"
#include "WebInspectorUIProxy.h"
#include "WebKit2Initialize.h"
#include "WebKitEmojiChooser.h"
#include "WebKitInitialize.h"
//#include "WebKitInputMethodContextImplGtk.h"
#include "WebKitWebViewAccessible.h"
#include "WebKitWebViewBaseInternal.h"
#include "WebKitWebViewBasePrivate.h"
#include "WebPageGroup.h"
#include "WebPageProxy.h"
#include "WebPageMessages.h"
//#include "WebPopupMenuProxyGtk.h"
#include "WebPreferences.h"
#include "WebProcessPool.h"
#include "WebUserContentControllerProxy.h"
#include <WebCore/ActivityState.h>
#include <WebCore/CairoUtilities.h>
//#include <WebCore/GUniquePtrGtk.h>
//#include <WebCore/GtkUtilities.h>
//#include <WebCore/GtkVersioning.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/PlatformDisplay.h>
#include <WebCore/PlatformKeyboardEvent.h>
#include <WebCore/PointerEvent.h>
#include <WebCore/RefPtrCairo.h>
#include <WebCore/Region.h>
//#include <gdk/gdk.h>
//#include <gdk/gdkkeysyms.h>
#include <wtf/glib/HbdGettext.h>
#include <memory>
#include <pal/system/SleepDisabler.h>
#include <wtf/Compiler.h>
#include <wtf/HashMap.h>
#include <wtf/MathExtras.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/RunLoopSourcePriority.h>
#include <wtf/glib/WTFGType.h>
#include <wtf/text/CString.h>

#if ENABLE(FULLSCREEN_API)
#include "WebFullScreenManagerProxy.h"
#endif

#include <WebCore/NotImplemented.h>

#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

#include "WebViewHbd.h"

#define   WEBKIT_WEBVIEWHBD_CTRL   ("WebKitWebViewHbdCTRL")

using namespace WebKit;
using namespace WebCore;

typedef HashMap<HWND, IntRect> WebKitWebViewChildrenMap;

typedef HashMap<uint32_t, MSG*> TouchEventsMap;

enum {
    PROP_0,

    PROP_WEBVIEW_ID,
    PROP_WEBVIEW_RECT,
    PROP_WEBVIEW_PARENT_WINDOW,

    N_PROPERTIES,
};

static GParamSpec* sObjProperties[N_PROPERTIES] = { nullptr, };

struct _WebKitWebViewBasePrivate {
    _WebKitWebViewBasePrivate()
        : updateActivityStateTimer(RunLoop::main(), this, &_WebKitWebViewBasePrivate::updateActivityStateTimerFired)
    {
    }

    void updateActivityStateTimerFired()
    {
        if (!webViewHbd && webViewHbd->page())
            return;
        webViewHbd->page()->activityStateDidChange(activityStateFlagsToUpdate);
        activityStateFlagsToUpdate = { };
    }


    RefPtr<WebViewHbd> webViewHbd;
    int webViewId;
    RECT webViewRect;
    HWND webViewParent;
    bool drawDefaultBackground { true };

    WebKitWebViewChildrenMap children;

    std::unique_ptr<PageClientImpl> pageClient;
    IntSize viewSize { };
    bool shouldForwardNextKeyEvent { false };
    bool shouldForwardNextWheelEvent { false };

    //ClickCounter clickCounter;

    CString tooltipText;
    IntRect tooltipArea;
    WebHitTestResultData::IsScrollbar mouseIsOverScrollbar;
    HWND dialog { 0 };
    HWND inspectorView { 0 };
    AttachmentSide inspectorAttachmentSide { AttachmentSide::Bottom };
    unsigned inspectorViewSize { 0 };
    MSG contextMenuEvent;
//    WebContextMenuProxyHbd* activeContextMenuProxy { nullptr };
    InputMethodFilter inputMethodFilter;
    KeyBindingTranslator keyBindingTranslator;
    TouchEventsMap touchEvents;
    IntSize contentsSize;
//    std::optional<MotionEvent> lastMotionEvent;
    bool isBlank;
    bool shouldNotifyFocusEvents { true };

    HWND toplevelOnScreenWindow { 0 };
    unsigned long toplevelFocusInEventID { 0 };
    unsigned long toplevelFocusOutEventID { 0 };
    unsigned long toplevelWindowStateEventID { 0 };
    unsigned long toplevelWindowRealizedID { 0 };

    // View State.
    OptionSet<ActivityState::Flag> activityState;
    OptionSet<ActivityState::Flag> activityStateFlagsToUpdate;
    RunLoop::Timer<WebKitWebViewBasePrivate> updateActivityStateTimer;

#if ENABLE(FULLSCREEN_API)
    bool fullScreenModeActive { false };
    std::unique_ptr<PAL::SleepDisabler> sleepDisabler;
#endif

    std::unique_ptr<AcceleratedBackingStore> acceleratedBackingStore;

#if ENABLE(DRAG_SUPPORT)
    std::unique_ptr<DragSource> dragSource;
    std::unique_ptr<DropTarget> dropTarget;
#endif

    //GtkGesture* touchGestureGroup;
    std::unique_ptr<ViewGestureController> viewGestureController;
    bool isBackForwardNavigationGestureEnabled { false };

    // Touch gestures state
    FloatPoint dragOffset;
    bool isLongPressed;
    bool isBeingDragged;
    bool pageGrabbedTouch;

    //std::unique_ptr<PointerLockManager> pointerLockManager;
};

WEBKIT_DEFINE_TYPE(WebKitWebViewBase, webkit_web_view_base, G_TYPE_OBJECT)

void webkitWebViewBaseAddDialog(WebKitWebViewBase* webViewBase, HWND dialog)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseChildMoveResize(WebKitWebViewBase* webView, HWND child, const IntRect& childRect)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseAddWebInspector(WebKitWebViewBase* webViewBase, HWND inspector, AttachmentSide attachmentSide)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseRemoveWebInspector(WebKitWebViewBase* webViewBase, HWND inspector)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSetEnableBackForwardNavigationGesture(WebKitWebViewBase* webViewBase, bool enabled)
{
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    priv->isBackForwardNavigationGestureEnabled = enabled;

    if (auto* controller = webkitWebViewBaseViewGestureController(webViewBase))
        controller->setSwipeGestureEnabled(enabled);

    priv->webViewHbd->page()->setShouldRecordNavigationSnapshots(enabled);
}

ViewGestureController* webkitWebViewBaseViewGestureController(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->viewGestureController.get();
}

bool webkitWebViewBaseBeginBackSwipeForTesting(WebKitWebViewBase* webViewBase)
{
    if (auto* gestureController = webkitWebViewBaseViewGestureController(webViewBase))
        return gestureController->beginSimulatedSwipeInDirectionForTesting(ViewGestureController::SwipeDirection::Back);

    return FALSE;
}

bool webkitWebViewBaseCompleteBackSwipeForTesting(WebKitWebViewBase* webViewBase)
{
    if (auto* gestureController = webkitWebViewBaseViewGestureController(webViewBase))
        return gestureController->completeSimulatedSwipeInDirectionForTesting(ViewGestureController::SwipeDirection::Back);

    return FALSE;
}

static void webkitWebViewBaseConstructed(GObject* object)
{
    G_OBJECT_CLASS(webkit_web_view_base_parent_class)->constructed(object);
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(object);
    WebKitWebViewBasePrivate* priv = webView->priv;

    priv->webViewHbd = WebViewHbd::createForWebKitWebView(priv->webViewRect, priv->webViewParent, priv->webViewId, webView);
}

static void webkitWebViewBaseDispose(GObject* gobject)
{
    //WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(gobject);
}

static void webkitWebViewBaseSetProperty(GObject* gobject, guint propId, const GValue* value, GParamSpec* paramSpec)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(gobject);
    switch (propId) {
    case PROP_WEBVIEW_ID: {
        webView->priv->webViewId = g_value_get_int(value);
        break;
    }
    case PROP_WEBVIEW_RECT: {
        RECT* p = (RECT*)g_value_get_pointer(value);
        webView->priv->webViewRect = *p;
        break;
    }
    case PROP_WEBVIEW_PARENT_WINDOW: {
        webView->priv->webViewParent = (HWND)g_value_get_pointer(value);
        break;
    }
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(gobject, propId, paramSpec);
    }
}

static void webkitWebViewBaseGetProperty(GObject* gobject, guint propId, GValue* value, GParamSpec* paramSpec)
{
    WebKitWebViewBase* webView = WEBKIT_WEB_VIEW_BASE(gobject);
    switch (propId) {
    case PROP_WEBVIEW_ID:
        g_value_set_int(value, webView->priv->webViewId);
        break;
    case PROP_WEBVIEW_RECT:
        g_value_set_pointer(value, &webView->priv->webViewRect);
        break;
    case PROP_WEBVIEW_PARENT_WINDOW:
        g_value_set_pointer(value, (gpointer)(uintptr_t)webView->priv->webViewParent);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(gobject, propId, paramSpec);
    }
}

static void webkit_web_view_base_class_init(WebKitWebViewBaseClass* webkitWebViewBaseClass)
{
    GObjectClass* gobjectClass = G_OBJECT_CLASS(webkitWebViewBaseClass);
    gobjectClass->constructed = webkitWebViewBaseConstructed;
    gobjectClass->dispose = webkitWebViewBaseDispose;
    gobjectClass->set_property = webkitWebViewBaseSetProperty;
    gobjectClass->get_property = webkitWebViewBaseGetProperty;

    sObjProperties[PROP_WEBVIEW_ID] =
        g_param_spec_int(
            "web-view-id",
            _("webView id"),
            _("WebView HWND ID"),
            0, G_MAXINT, 0,
            static_cast<GParamFlags>(WEBKIT_PARAM_READWRITE | G_PARAM_CONSTRUCT));

    sObjProperties[PROP_WEBVIEW_RECT] =
        g_param_spec_pointer(
            "web-view-rect",
            _("webView Rect"),
            _("WebView HWND RECT"),
            static_cast<GParamFlags>(WEBKIT_PARAM_READWRITE | G_PARAM_CONSTRUCT));

    sObjProperties[PROP_WEBVIEW_PARENT_WINDOW] =
        g_param_spec_pointer(
            "web-view-parent",
            _("webView Parent"),
            _("WebView Parent HWND RECT"),
            static_cast<GParamFlags>(WEBKIT_PARAM_READWRITE | G_PARAM_CONSTRUCT));

    g_object_class_install_properties(gobjectClass, N_PROPERTIES, sObjProperties);

    // Before creating a WebKitWebViewBasePriv we need to be sure that WebKit is started.
    // Usually starting a context triggers webkitInitialize, but in case
    // we create a view without asking before for a default_context we get a crash.
    WebKit::webkitInitialize();

}

WebKitWebViewBase* webkitWebViewBaseCreate(const API::PageConfiguration& configuration)
{
    WebKitWebViewBase* webkitWebViewBase = WEBKIT_WEB_VIEW_BASE(g_object_new(WEBKIT_TYPE_WEB_VIEW_BASE, nullptr));
    webkitWebViewBaseCreateWebPage(webkitWebViewBase, configuration.copy());
    return webkitWebViewBase;
}

WebPageProxy* webkitWebViewBaseGetPage(WebKitWebViewBase* webkitWebViewBase)
{
    return webkitWebViewBase->priv->webViewHbd->page();
}

void webkitWebViewBaseCreateWebPage(WebKitWebViewBase* webkitWebViewBase, Ref<API::PageConfiguration>&& configuration)
{
    webkitWebViewBase->priv->webViewHbd->createWebPage(configuration.ptr());
}

void webkitWebViewBaseSetTooltipText(WebKitWebViewBase* webViewBase, const char* tooltip)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSetTooltipArea(WebKitWebViewBase* webViewBase, const IntRect& tooltipArea)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSetMouseIsOverScrollbar(WebKitWebViewBase* webViewBase, WebHitTestResultData::IsScrollbar isScrollbar)
{
    webViewBase->priv->mouseIsOverScrollbar = isScrollbar;
}

#if ENABLE(DRAG_SUPPORT)
void webkitWebViewBaseStartDrag(WebKitWebViewBase* webViewBase, SelectionData&& selectionData, OptionSet<DragOperation> dragOperationMask, RefPtr<ShareableBitmap>&& image)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidPerformDragControllerAction(WebKitWebViewBase* webViewBase)
{
    // TODO
    notImplementedHBD();
}
#endif // ENABLE(DRAG_SUPPORT)

void webkitWebViewBaseForwardNextKeyEvent(WebKitWebViewBase* webkitWebViewBase)
{
    webkitWebViewBase->priv->shouldForwardNextKeyEvent = TRUE;
}

void webkitWebViewBaseForwardNextWheelEvent(WebKitWebViewBase* webkitWebViewBase)
{
    webkitWebViewBase->priv->shouldForwardNextWheelEvent = true;
}

void webkitWebViewBaseEnterFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseExitFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

bool webkitWebViewBaseIsFullScreen(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
    return false;
}

void webkitWebViewBaseSetInspectorViewSize(WebKitWebViewBase* webkitWebViewBase, unsigned size)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSetActiveContextMenuProxy(WebKitWebViewBase* webkitWebViewBase, void* contextMenuProxy)
{
    // TODO
    notImplementedHBD();
}

WebKit::WebContextMenuProxyHbd* webkitWebViewBaseGetActiveContextMenuProxy(WebKitWebViewBase*)
{
    // TODO
    notImplementedHBD();
    return nullptr;
}

MSG* webkitWebViewBaseTakeContextMenuEvent(WebKitWebViewBase* webkitWebViewBase)
{
    return nullptr;
}

void webkitWebViewBaseSetFocus(WebKitWebViewBase* webViewBase, bool focused)
{
    // TODO
    notImplementedHBD();
}

IntSize webkitWebViewBaseGetViewSize(WebKitWebViewBase* webViewBase)
{
    // TODO
    WebKitWebViewBasePrivate* priv = webViewBase->priv;
    int width = RECTW(priv->webViewRect);
    int height = RECTH(priv->webViewRect);
    return IntSize(width, height);
}

bool webkitWebViewBaseIsInWindowActive(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->webViewHbd->isWindowActive();
}

bool webkitWebViewBaseIsFocused(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->webViewHbd->isFocused();
}

bool webkitWebViewBaseIsVisible(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->webViewHbd->isVisible();
}

bool webkitWebViewBaseIsInWindow(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->webViewHbd->isInWindow();
}

void webkitWebViewBaseSetInputMethodState(WebKitWebViewBase* webkitWebViewBase, std::optional<InputMethodState>&& state)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseUpdateTextInputState(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSetContentsSize(WebKitWebViewBase* webkitWebViewBase, const IntSize& contentsSize)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseResetClickCounter(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseEnterAcceleratedCompositingMode(WebKitWebViewBase* webkitWebViewBase, const LayerTreeContext& layerTreeContext)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseUpdateAcceleratedCompositingMode(WebKitWebViewBase* webkitWebViewBase, const LayerTreeContext& layerTreeContext)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseExitAcceleratedCompositingMode(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

bool webkitWebViewBaseMakeGLContextCurrent(WebKitWebViewBase* webkitWebViewBase)
{
    return false;
}

void webkitWebViewBaseWillSwapWebProcess(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidExitWebProcess(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidRelaunchWebProcess(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBasePageClosed(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

RefPtr<WebKit::ViewSnapshot> webkitWebViewBaseTakeViewSnapshot(WebKitWebViewBase* webkitWebViewBase, std::optional<IntRect>&& clipRect)
{

    WebKitWebViewBasePrivate* priv = webkitWebViewBase->priv;
    WebPageProxy* page = priv->webViewHbd->page();

    IntSize size = clipRect ? clipRect->size() : page->viewSize();
    float deviceScale = page->deviceScaleFactor();
    size.scale(deviceScale);

    RefPtr<cairo_surface_t> surface = adoptRef(cairo_image_surface_create(CAIRO_FORMAT_RGB24, size.width(), size.height()));
    cairo_surface_set_device_scale(surface.get(), deviceScale, deviceScale);

    RefPtr<cairo_t> cr = adoptRef(cairo_create(surface.get()));
    if (clipRect) {
        cairo_translate(cr.get(), -clipRect->x(), -clipRect->y());
        cairo_rectangle(cr.get(), clipRect->x(), clipRect->y(), clipRect->width(), clipRect->height());
        cairo_clip(cr.get());
    }
    //webkitWebViewBaseDraw(GTK_WIDGET(webkitWebViewBase), cr.get());

    return ViewSnapshot::create(WTFMove(surface));
}

void webkitWebViewBaseDidStartProvisionalLoadForMainFrame(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidFirstVisuallyNonEmptyLayoutForMainFrame(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidFinishNavigation(WebKitWebViewBase* webkitWebViewBase, API::Navigation* navigation)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidFailNavigation(WebKitWebViewBase* webkitWebViewBase, API::Navigation* navigation)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidSameDocumentNavigationForMainFrame(WebKitWebViewBase* webkitWebViewBase, SameDocumentNavigationType type)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidRestoreScrollPosition(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseShowEmojiChooser(WebKitWebViewBase* webkitWebViewBase, const IntRect& caretRect, CompletionHandler<void(String)>&& completionHandler)
{
    // TODO
    notImplementedHBD();
}

#if USE(WPE_RENDERER)
int webkitWebViewBaseRenderHostFileDescriptor(WebKitWebViewBase* webkitWebViewBase)
{
    // TODO
    notImplementedHBD();

    if (!webkitWebViewBase->priv->acceleratedBackingStore)
        return -1;
    return webkitWebViewBase->priv->acceleratedBackingStore->renderHostFileDescriptor();
}
#endif

void webkitWebViewBaseRequestPointerLock(WebKitWebViewBase* webViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseDidLosePointerLock(WebKitWebViewBase* webViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSetInputMethodContext(WebKitWebViewBase* webViewBase, WebKitInputMethodContext* context)
{
    // TODO
    notImplementedHBD();
}

WebKitInputMethodContext* webkitWebViewBaseGetInputMethodContext(WebKitWebViewBase* webViewBase)
{
    return nullptr;
}

void webkitWebViewBaseSynthesizeCompositionKeyPress(WebKitWebViewBase* webViewBase, const String& text, std::optional<Vector<CompositionUnderline>>&& underlines, std::optional<EditingRange>&& selectionRange)
{
    //webViewBase->priv->pageProxy->handleKeyboardEvent(NativeWebKeyboardEvent(text, WTFMove(underlines), WTFMove(selectionRange)));
}

static inline PointerID primaryPointerForType(const String& pointerType)
{
    if (pointerType == mousePointerEventType())
        return mousePointerID;

    if (pointerType == penPointerEventType())
        return 2;

    return mousePointerID;
}

void webkitWebViewBaseSynthesizeMouseEvent(WebKitWebViewBase* webViewBase, MouseEventType type, unsigned button, unsigned short buttons, int x, int y, unsigned modifiers, int clickCount, const String& pointerType)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSynthesizeKeyEvent(WebKitWebViewBase* webViewBase, KeyEventType type, unsigned keyval, unsigned modifiers, ShouldTranslateKeyboardState shouldTranslate)
{
    // TODO
    notImplementedHBD();
}

static inline WebWheelEvent::Phase toWebKitWheelEventPhase(WheelEventPhase phase)
{
    switch (phase) {
    case WheelEventPhase::NoPhase:
        return WebWheelEvent::Phase::PhaseNone;
    case WheelEventPhase::Began:
        return WebWheelEvent::Phase::PhaseBegan;
    case WheelEventPhase::Changed:
        return WebWheelEvent::Phase::PhaseChanged;
    case WheelEventPhase::Ended:
        return WebWheelEvent::Phase::PhaseEnded;
    case WheelEventPhase::Cancelled:
        return WebWheelEvent::Phase::PhaseCancelled;
    case WheelEventPhase::MayBegin:
        return WebWheelEvent::Phase::PhaseMayBegin;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

void webkitWebViewBaseSynthesizeWheelEvent(WebKitWebViewBase* webViewBase, const MSG* event, double deltaX, double deltaY, int x, int y, WheelEventPhase phase, WheelEventPhase momentumPhase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSynthesizeWheelEvent(WebKitWebViewBase* webViewBase, double deltaX, double deltaY, int x, int y, WheelEventPhase phase, WheelEventPhase momentumPhase)
{
    webkitWebViewBaseSynthesizeWheelEvent(webViewBase, nullptr, deltaX, deltaY, x, y, phase, momentumPhase);
}

void webkitWebViewBaseMakeBlank(WebKitWebViewBase* webViewBase, bool makeBlank)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBasePageGrabbedTouch(WebKitWebViewBase* webViewBase)
{
    // TODO
    notImplementedHBD();
}

void webkitWebViewBaseSetShouldNotifyFocusEvents(WebKitWebViewBase* webViewBase, bool shouldNotifyFocusEvents)
{
    // TODO
    notImplementedHBD();
}

HWND webkitWebViewBaseGetHWND(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->webViewHbd->window();
}

void webkitWebViewBaseSetDrawBackgroundCallback(WebKitWebViewBase* webViewBase,
        void (*callback)(HWND hWnd, HDC hdc, RECT rect))
{
    webViewBase->priv->webViewHbd->setDrawBackgroundCallback(callback);
}

void
webkitWebViewSetDisplaySuppressed(WebKitWebViewBase* webViewBase, bool v)
{
    webViewBase->priv->webViewHbd->setDisplaySuppressed(v);
}

bool
webkitWebViewGetDisplaySuppressed(WebKitWebViewBase* webViewBase)
{
    return webViewBase->priv->webViewHbd->getDisplaySuppressed();
}

void
webkitWebViewSetIntrinsicDeviceScaleFactor(WebKitWebViewBase *webViewBase,
        float scaleFactor)
{
    return webViewBase->priv->webViewHbd->setIntrinsicDeviceScaleFactor(
            scaleFactor);
}

float
webkitWebViewGetIntrinsicDeviceScaleFactor(WebKitWebViewBase *webViewBase)
{
    return webViewBase->priv->webViewHbd->getIntrinsicDeviceScaleFactor();
}

