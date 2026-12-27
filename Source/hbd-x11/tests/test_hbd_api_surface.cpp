// Compile-only conformance probe: mirrors the exact MiniGUI idioms used by
// WebKitHBD 2.34.1's HBD port so header drift is caught at build time.
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <cairo.h>
#include <cassert>
#include <cstring>

namespace {

struct IntRectFake {
    int x, y, width, height;
    explicit IntRectFake(const RECT& r)
        : x(r.left), y(r.top), width(RECTW(r)), height(RECTH(r)) { }
};

struct FakeWebView {
    HWND m_window;
    HDC m_memdc;
    gal_pixel m_lastBrush;
};

LRESULT FakeWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    FakeWebView* view = reinterpret_cast<FakeWebView*>(GetWindowAdditionalData2(hWnd));
    switch (message) {
    case MSG_CREATE:
        IncludeWindowExStyle(hWnd, WS_EX_CLIPCHILDREN);
        ExcludeWindowStyle(hWnd, WS_HSCROLL);
        ExcludeWindowStyle(hWnd, WS_VSCROLL);
        return 0;
    case MSG_PAINT: {
        RECT rcPaint;
        GetUpdateRect(hWnd, &rcPaint);
        HDC hdc = BeginPaint(hWnd);
        if (!IsRectEmpty(&rcPaint) && view) {
            SetBrushColor(hdc, PIXEL_lightwhite);
            FillBox(hdc, rcPaint.left, rcPaint.top, RECTW(rcPaint), RECTH(rcPaint));
            if (view->m_memdc) {
                IntRectFake rect(rcPaint);
                BitBlt(view->m_memdc, rect.x, rect.y, rect.width, rect.height, hdc,
                       rect.x, rect.y, 0);
            }
        }
        EndPaint(hWnd, hdc);
        return 0;
    }
    case MSG_SIZECHANGING: {
        RECT* rc = reinterpret_cast<RECT*>(lParam);
        int width = RECTWP(rc);
        int height = RECTHP(rc);
        rc->right = rc->left + width;
        rc->bottom = rc->top + height;
        return 0;
    }
    case MSG_LBUTTONDOWN: {
        int x = LOSWORD(lParam);
        int y = HISWORD(lParam);
        ScreenToClient(hWnd, &x, &y);
        if (GetCapture() == HWND_NULL) {
            SetCapture(hWnd);
            SetFocus(hWnd);
        }
        return 0;
    }
    case MSG_LBUTTONUP:
        if (GetCapture() == hWnd)
            ReleaseCapture();
        return 0;
    case MSG_MOUSEMOVE:
    case MSG_LBUTTONDBLCLK:
    case MSG_RBUTTONDOWN:
    case MSG_RBUTTONUP:
    case MSG_MBUTTONDOWN:
    case MSG_MBUTTONUP:
        return 0;
    case MSG_KEYDOWN:
    case MSG_KEYUP:
    case MSG_CHAR:
    case MSG_SYSCHAR:
        return 0;
    case MSG_SETFOCUS:
    case MSG_KILLFOCUS:
    case MSG_SHOWWINDOW:
    case MSG_SETCURSOR:
    case MSG_TIMER:
    case MSG_HSCROLL:
    case MSG_VSCROLL:
    case MSG_COMMAND:
        return 0;
    default:
        return DefaultControlProc(hWnd, message, wParam, lParam);
    }
}

extern "C" void init_fake_webview(FakeWebView* view, HWND parent)
{
    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.spClassName = "HBDWebView";
    wc.dwStyle = WS_NONE;
    wc.dwExStyle = WS_EX_NONE;
    wc.hCursor = GetSystemCursor(IDC_ARROW);
    wc.iBkColor = PIXEL_lightwhite;
    wc.WinProc = FakeWndProc;
    RegisterWindowClass(&wc);

    view->m_window = CreateWindow("HBDWebView", "", WS_VISIBLE | WS_CHILD,
                                  100, 0, 0, 640, 480, parent, 0);
    SetWindowAdditionalData2(view->m_window, (DWORD)view);
    view->m_window = CreateWindowEx("HBDWebView", "", WS_VISIBLE | WS_CHILD | WS_CAPTION,
                                    WS_EX_USEPRIVATECDC, 101, 0, 0, 640, 480, parent, 0);
    SetWindowAdditionalData2(view->m_window, (DWORD)view);
}

extern "C" void init_main_window(const char* title, int x, int y, int w, int hh)
{
    MAINWINCREATE create_info;
    memset(&create_info, 0, sizeof(create_info));
    create_info.dwStyle = WS_VISIBLE | WS_CAPTION;
    create_info.dwExStyle = WS_EX_USEPRIVATECDC;
    create_info.spCaption = title;
    create_info.hMenu = 0;
    create_info.hCursor = GetSystemCursor(0);
    create_info.hIcon = 0;
    create_info.MainWindowProc = FakeWndProc;
    create_info.lx = x;
    create_info.ty = y;
    create_info.rx = x + w;
    create_info.by = y + hh;
    create_info.iBkColor = COLOR_lightwhite;
    create_info.dwAddData = 0;
    create_info.hHosting = HWND_DESKTOP;
    HWND hwnd = CreateMainWindow(&create_info);
    if (hwnd != HWND_INVALID) {
        SetWindowAdditionalData2(hwnd, 0);
        DestroyMainWindow(hwnd);
    }
}

extern "C" void menu_surface(HWND hwnd)
{
    MENUITEMINFO mii;
    memset(&mii, 0, sizeof(mii));
    mii.type = MFT_STRING;
    mii.id = 0;
    mii.typedata = (DWORD)"Select";
    HMENU hmnu = CreatePopupMenu(&mii);
    mii.mask = MIIM_STATE | MIIM_ID | MIIM_TYPE | MIIM_DATA;
    mii.type = MFT_STRING;
    mii.state = MFS_CHECKED;
    mii.id = MSG_SELECTION_ID_START;
    mii.typedata = (DWORD)"Item";
    InsertMenuItem(hmnu, 0, TRUE, &mii);
    TrackPopupMenu(hmnu, TPM_LEFTALIGN | TPM_LEFTBUTTON, 0, 0, hwnd);
    DestroyMenu(hmnu);
}

extern "C" void bitmap_surface(void)
{
    unsigned int pixels[4] = { 0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffffffu };
    MYBITMAP my_bmp = {
        flags: MYBMP_TYPE_RGB | MYBMP_FLOW_DOWN,
        frames: 1,
        depth: 32,
    };
    my_bmp.w = 2;
    my_bmp.h = 2;
    my_bmp.pitch = 8;
    my_bmp.bits = (unsigned char*)pixels;
    my_bmp.size = 16;
    HDC dc = CreateMemDCFromMyBitmap(&my_bmp, NULL);
    if (dc) {
        GAL_Color c = { 10, 20, 30, 255 };
        gal_pixel p = RGBA2Pixel(dc, c.r, c.g, c.b, c.a);
        gal_pixel old = SetBrushColor(dc, p);
        FillBox(dc, 0, 0, 1, 1);
        SetBrushColor(dc, old);
        DeleteMemDC(dc);
    }
}

extern "C" void etc_surface(void)
{
    char buff[16];
    GetValueFromEtcFile("/tmp/MiniGUI.cfg", "system", "gal_engine", buff, sizeof(buff));
    GetMgEtcValue("system", "gal_engine", buff, sizeof(buff));
    int dpi = 0;
    GetMgEtcIntValue("x11", "dpi", &dpi);
    DWORD state = GetShiftKeyStatus() & KS_CTRL;
    (void)state;
    (void)GetTickCount();
    (void)GetActiveWindow();
    (void)GetFocusChild(HWND_DESKTOP);
    (void)GetSystemCursor(IDC_ARROW);
    (void)GetSystemCursor(IDC_BUSY);
    (void)GetSystemCursor(IDC_COLOMN);
    (void)GetSystemCursor(IDC_CROSS);
    (void)GetSystemCursor(IDC_HAND_POINT);
    (void)GetSystemCursor(IDC_HAND_SELECT);
    (void)GetSystemCursor(IDC_HELP);
    (void)GetSystemCursor(IDC_IBEAM);
    (void)GetSystemCursor(IDC_MOVE);
    (void)GetSystemCursor(IDC_NODROP);
    (void)GetSystemCursor(IDC_NONE);
    (void)GetSystemCursor(IDC_PENCIL);
    (void)GetSystemCursor(IDC_ROW);
    (void)GetSystemCursor(IDC_SIZENESW);
    (void)GetSystemCursor(IDC_SIZENS);
    (void)GetSystemCursor(IDC_SIZENWSE);
    (void)GetSystemCursor(IDC_SIZEWE);
    (void)GetSystemCursor(IDC_WAIT);
}

} // namespace

int main()
{
    // Compile/link probe only; no X server is required for this translation unit.
    bitmap_surface();
    etc_surface();
    return 0;
}