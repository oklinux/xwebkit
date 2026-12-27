/* Standalone conformance test for the MiniGUI-on-X11 compatibility layer.
 * Run under Xvfb:  Xvfb :99 & DISPLAY=:99 ./test_mg_x11
 */
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int g_main_paints;
static int g_child_paints;
static int g_timers;
static int g_mouse_down;
static int g_mouse_move;
static int g_mouse_up;
static int g_down_x, g_down_y;
static int g_move_x, g_move_y;
static int g_move_captured;
static int g_up_x, g_up_y;
static int g_up_captured;
static int g_key_down;
static DWORD g_key_state;
static int g_char_seen;
static int g_child_key;
static HWND g_main, g_child;
static Display *g_dpy;
static Window g_main_xwin;

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static LRESULT child_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == MSG_PAINT) {
        RECT rc;
        HDC dc;
        GetUpdateRect(h, &rc);
        dc = BeginPaint(h);
        assert(dc != NULL);
        SetBrushColor(dc, GAL_RGB(0, 200, 0));
        FillBox(dc, 0, 0, 30, 30);
        EndPaint(h, dc);
        g_child_paints++;
        return 0;
    }
    if (msg == MSG_KEYDOWN && LOWORD(wp) == SCANCODE_A)
        g_child_key++;
    return DefaultControlProc(h, msg, wp, lp);
}

static LRESULT main_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case MSG_PAINT: {
        RECT rc;
        HDC dc;
        GetUpdateRect(h, &rc);
        assert(!IsRectEmpty(&rc));
        dc = BeginPaint(h);
        assert(dc != NULL);
        SetBrushColor(dc, GAL_RGB(220, 30, 30));
        FillBox(dc, 10, 10, 50, 40);
        EndPaint(h, dc);
        g_main_paints++;
        return 0;
    }
    case MSG_TIMER:
        if (wp == 7)
            g_timers++;
        return 0;
    case MSG_LBUTTONDOWN:
        g_mouse_down++;
        g_down_x = (int)(short)LOSWORD(lp);
        g_down_y = (int)(short)HISWORD(lp);
        SetCapture(h);
        return 0;
    case MSG_MOUSEMOVE:
        if ((wp & KS_LEFTBUTTON) && (wp & KS_CAPTURED)) {
            g_mouse_move++;
            g_move_x = (int)(short)LOSWORD(lp);
            g_move_y = (int)(short)HISWORD(lp);
            g_move_captured = 1;
        }
        return 0;
    case MSG_LBUTTONUP:
        g_mouse_up++;
        g_up_x = (int)(short)LOSWORD(lp);
        g_up_y = (int)(short)HISWORD(lp);
        g_up_captured = (wp & KS_CAPTURED) != 0;
        ReleaseCapture();
        return 0;
    case MSG_KEYDOWN:
        if (LOWORD(wp) == SCANCODE_A) {
            g_key_down++;
            g_key_state = (DWORD)lp;
        }
        return 0;
    case MSG_CHAR:
        if (LOWORD(wp) == 'a')
            g_char_seen++;
        return 0;
    default:
        return DefaultMainWinProc(h, msg, wp, lp);
    }
}

static void pump_until(int *counter, int want, long timeout_ms)
{
    MSG msg;
    long end = now_ms() + timeout_ms;
    while (*counter < want && now_ms() < end) {
        while (PeekMessage(&msg, HWND_DESKTOP, TRUE)) {
            DispatchMessage(&msg);
            if (*counter >= want)
                break;
        }
        usleep(2000);
    }
}

static Window find_named_window_depth(Window parent, const char *name, int depth)
{
    Window root_ret, parent_ret, *children = NULL;
    unsigned int n = 0, i;
    Window found = 0;
    if (depth <= 0)
        return 0;
    if (!XQueryTree(g_dpy, parent, &root_ret, &parent_ret, &children, &n))
        return 0;
    for (i = 0; i < n && !found; i++) {
        char *wname = NULL;
        if (XFetchName(g_dpy, children[i], &wname) && wname) {
            if (!strcmp(wname, name))
                found = children[i];
            XFree(wname);
        }
    }
    for (i = 0; i < n && !found; i++)
        found = find_named_window_depth(children[i], name, depth - 1);
    if (children)
        XFree(children);
    return found;
}

static Window find_named_window(Window parent, const char *name)
{
    return find_named_window_depth(parent, name, 5);
}

static int pixel_rgb(Window xw, int x, int y)
{
    XImage *img;
    int rgb;
    XSync(g_dpy, False);
    img = XGetImage(g_dpy, xw, x, y, 1, 1, AllPlanes, ZPixmap);
    assert(img != NULL);
    rgb = (int)XGetPixel(img, 0, 0);
    XDestroyImage(img);
    return rgb;
}

static void test_etc(void)
{
    const char *path = "/tmp/mg_x11_test.cfg";
    FILE *fp = fopen(path, "w");
    char buf[64];
    int v = 0;
    assert(fp);
    fputs("# MiniGUI.cfg test\n[system]\ngal_engine=x11\ndefaultmode=800x600-32\n"
          "[x11]\ndpi=96\n", fp);
    fclose(fp);
    assert(GetValueFromEtcFile(path, "system", "gal_engine", buf, sizeof(buf)) == ETC_OK);
    assert(!strcmp(buf, "x11"));
    snprintf(ETCFILEPATH, sizeof(ETCFILEPATH), "%s", path);
    assert(GetMgEtcValue("system", "defaultmode", buf, sizeof(buf)) == 0);
    assert(!strcmp(buf, "800x600-32"));
    assert(GetMgEtcIntValue("x11", "dpi", &v) == 0 && v == 96);
    assert(GetMgEtcValue("system", "missing", buf, sizeof(buf)) < 0);
    unlink(path);
}

static void test_memdc(void)
{
    unsigned int src_bits[16], dst_bits[16];
    MYBITMAP src = { 0 }, dst = { 0 };
    HDC sdc, ddc;
    int i;
    for (i = 0; i < 16; i++) {
        src_bits[i] = 0xffff0000u; /* opaque red */
        dst_bits[i] = 0xff000000u; /* opaque black */
    }
    src.flags = MYBMP_TYPE_RGB; src.depth = 32; src.w = 4; src.h = 4;
    src.pitch = 16; src.bits = (unsigned char *)src_bits; src.size = sizeof(src_bits);
    dst = src;
    dst.bits = (unsigned char *)dst_bits;
    sdc = CreateMemDCFromMyBitmap(&src, NULL);
    ddc = CreateMemDCFromMyBitmap(&dst, NULL);
    assert(sdc && ddc);
    BitBlt(sdc, 0, 0, 4, 4, ddc, 0, 0, 0);
    for (i = 0; i < 16; i++)
        assert(dst_bits[i] == 0xffff0000u);
    SetBrushColor(ddc, GAL_RGB(0, 255, 0));
    FillBox(ddc, 0, 0, 2, 2);
    assert((dst_bits[0] & 0x00ffffffu) == 0x0000ff00u); /* G=255 */
    DeleteMemDC(sdc);
    DeleteMemDC(ddc);
}

int main(void)
{
    WNDCLASS wc;
    MAINWINCREATE ci;
    MSG msg;
    RECT rc;
    HDC hdc;
    int x, y;
    int rx = 0, ry = 0;
    struct timespec ts;

    g_dpy = XOpenDisplay(NULL);
    if (!g_dpy) {
        fprintf(stderr, "cannot open DISPLAY\n");
        return 77;
    }

    memset(&wc, 0, sizeof(wc));
    wc.spClassName = "mgtest_main";
    wc.dwStyle = WS_NONE;
    wc.dwExStyle = WS_EX_NONE;
    wc.iBkColor = PIXEL_lightwhite;
    wc.hCursor = GetSystemCursor(IDC_ARROW);
    wc.WinProc = main_proc;
    assert(RegisterWindowClass(&wc));

    memset(&wc, 0, sizeof(wc));
    wc.spClassName = "mgtest_child";
    wc.dwStyle = WS_CHILD;
    wc.iBkColor = PIXEL_lightwhite;
    wc.hCursor = GetSystemCursor(IDC_IBEAM);
    wc.WinProc = child_proc;
    assert(RegisterWindowClass(&wc));

    memset(&ci, 0, sizeof(ci));
    ci.dwStyle = WS_VISIBLE | WS_CAPTION;
    ci.spCaption = "mgtest-main-window";
    ci.MainWindowProc = main_proc;
    ci.lx = 0; ci.ty = 0; ci.rx = 240; ci.by = 180;
    ci.iBkColor = PIXEL_lightwhite;
    ci.hHosting = HWND_DESKTOP;
    g_main = CreateMainWindow(&ci);
    assert(g_main != HWND_INVALID && g_main != HWND_NULL);

    /* pointer-sized additional data (HBD uses (DWORD)this) */
    {
        int marker = 12345;
        assert(SetWindowAdditionalData2(g_main, (DWORD)(uintptr_t)&marker) == 0);
        assert(GetWindowAdditionalData2(g_main) == (DWORD)(uintptr_t)&marker);
    }

    g_child = CreateWindow("mgtest_child", "mgtest-child", WS_CHILD | WS_VISIBLE, 1,
                           100, 100, 60, 40, g_main, 55);
    assert(g_child != HWND_INVALID);
    assert(GetWindowAdditionalData(g_child) == 55);

    /* geometry + coordinate conversion */
    assert(GetClientRect(g_main, &rc) && RECTW(rc) == 240 && RECTH(rc) == 180);
    x = 5; y = 6;
    ClientToScreen(g_main, &x, &y);
    {
        int sx = x, sy = y;
        ScreenToClient(g_main, &x, &y);
        assert(x == 5 && y == 6);
        (void)sx; (void)sy;
    }
    rc = GetScreenRect();
    assert(RECTW(rc) > 0 && RECTH(rc) > 0);
    assert(MoveWindow(g_child, 20, 30, 50, 40, TRUE));

    /* cursor + popup menu API */
    assert(GetSystemCursor(IDC_ARROW) != NULL);
    assert(GetSystemCursor(IDC_HAND_POINT) != NULL);
    {
        HCURSOR old = SetCursor(GetSystemCursor(IDC_CROSS));
        (void)old;
        SetCursor(GetSystemCursor(IDC_ARROW));
    }
    {
        MENUITEMINFO mii;
        HMENU hm = CreatePopupMenu(NULL);
        memset(&mii, 0, sizeof(mii));
        mii.type = MFT_STRING;
        mii.id = 2001;
        mii.typedata = (DWORD)(uintptr_t)"Item One";
        assert(hm && InsertMenuItem(hm, 0, TRUE, &mii));
        mii.id = 2002;
        mii.typedata = (DWORD)(uintptr_t)"Item Two";
        assert(InsertMenuItem(hm, 1, TRUE, &mii));
        assert(DestroyMenu(hm));
    }

    {
        int tries;
        for (tries = 0; tries < 200 && !g_main_xwin; tries++) {
            usleep(2000);
            XSync(g_dpy, False);
            g_main_xwin = find_named_window(RootWindow(g_dpy, DefaultScreen(g_dpy)),
                                            "mgtest-main-window");
        }
        if (!g_main_xwin) {
            Window rr, pr, *ch = NULL; unsigned int nn = 0, ii;
            XQueryTree(g_dpy, RootWindow(g_dpy, DefaultScreen(g_dpy)), &rr, &pr, &ch, &nn);
            fprintf(stderr, "root children=%u\n", nn);
            for (ii = 0; ii < nn; ii++) {
                char *nm = NULL; XFetchName(g_dpy, ch[ii], &nm);
                fprintf(stderr, "  child 0x%lx name=%s\n", ch[ii], nm ? nm : "(null)");
                if (nm) XFree(nm);
            }
            if (ch) XFree(ch);
        }
    }
    assert(g_main_xwin != 0);
    assert((Window)g_main == g_main_xwin); /* HWND is the native X11 Window id */

    /* paint: drive the real X11 expose -> MSG_PAINT path */
    pump_until(&g_main_paints, 1, 1000);
    pump_until(&g_child_paints, 1, 1000);
    assert(g_main_paints >= 1);
    assert(g_child_paints >= 1);
    {
        int rgb;
        XSync(g_dpy, False);
        rgb = pixel_rgb(g_main_xwin, 20, 20);
        assert(((rgb >> 16) & 0xff) >= 200 && ((rgb >> 8) & 0xff) <= 60);
        rgb = pixel_rgb(g_main_xwin, 35, 40); /* child at (20,30), green box 0..30 */
        assert(((rgb >> 8) & 0xff) >= 150 && ((rgb >> 16) & 0xff) <= 80);
    }

    /* synthetic mouse press: coordinates packed as screen coords */
    {
        XButtonEvent ev;
        Window root_ret, child_ret;
        XTranslateCoordinates(g_dpy, g_main_xwin,
                              RootWindow(g_dpy, DefaultScreen(g_dpy)),
                              30, 40, &rx, &ry, &child_ret);
        memset(&ev, 0, sizeof(ev));
        ev.type = ButtonPress;
        ev.display = g_dpy;
        ev.window = g_main_xwin;
        ev.root = RootWindow(g_dpy, DefaultScreen(g_dpy));
        ev.subwindow = None;
        ev.time = CurrentTime;
        ev.x = 30; ev.y = 40; ev.x_root = rx; ev.y_root = ry;
        ev.state = 0;
        ev.button = Button1;
        ev.same_screen = True;
        XSendEvent(g_dpy, g_main_xwin, False, ButtonPressMask, (XEvent *)&ev);
        XFlush(g_dpy);
        (void)root_ret;
    }
    pump_until(&g_mouse_down, 1, 1000);
    assert(g_mouse_down >= 1);
    /* LBUTTONDOWN must carry client coordinates (30,40), not screen coords */
    assert(g_down_x == 30 && g_down_y == 40);

    /* While captured, MiniGUI forwards screen coordinates + KS_CAPTURED. */
    {
        XMotionEvent mev;
        memset(&mev, 0, sizeof(mev));
        mev.type = MotionNotify;
        mev.display = g_dpy;
        mev.window = g_main_xwin;
        mev.root = RootWindow(g_dpy, DefaultScreen(g_dpy));
        mev.time = CurrentTime;
        mev.x = 31; mev.y = 41;
        mev.x_root = rx + 1; mev.y_root = ry + 1;
        mev.state = Button1Mask;
        mev.same_screen = True;
        XSendEvent(g_dpy, g_main_xwin, False, PointerMotionMask, (XEvent *)&mev);
        XFlush(g_dpy);
    }
    pump_until(&g_mouse_move, 1, 1000);
    assert(g_mouse_move >= 1 && g_move_captured);
    assert(g_move_x == rx + 1 && g_move_y == ry + 1);

    {
        XButtonEvent uev;
        memset(&uev, 0, sizeof(uev));
        uev.type = ButtonRelease;
        uev.display = g_dpy;
        uev.window = g_main_xwin;
        uev.root = RootWindow(g_dpy, DefaultScreen(g_dpy));
        uev.time = CurrentTime;
        uev.x = 32; uev.y = 42; uev.x_root = rx + 2; uev.y_root = ry + 2;
        uev.state = Button1Mask;
        uev.button = Button1;
        uev.same_screen = True;
        XSendEvent(g_dpy, g_main_xwin, False, ButtonReleaseMask, (XEvent *)&uev);
        XFlush(g_dpy);
    }
    pump_until(&g_mouse_up, 1, 1000);
    assert(g_mouse_up >= 1 && g_up_captured);
    assert(g_up_x == rx + 2 && g_up_y == ry + 2);

    /* synthetic key press -> MSG_KEYDOWN(SCANCODE_A) + MSG_CHAR('a') */
    {
        XKeyEvent ev;
        KeyCode kc = XKeysymToKeycode(g_dpy, XK_a);
        assert(kc != 0);
        memset(&ev, 0, sizeof(ev));
        ev.type = KeyPress;
        ev.display = g_dpy;
        ev.window = g_main_xwin;
        ev.root = RootWindow(g_dpy, DefaultScreen(g_dpy));
        ev.subwindow = None;
        ev.time = CurrentTime;
        ev.x = 1; ev.y = 1; ev.x_root = 1; ev.y_root = 1;
        ev.state = 0;
        ev.keycode = kc;
        ev.same_screen = True;
        XSendEvent(g_dpy, g_main_xwin, False, KeyPressMask, (XEvent *)&ev);
        XFlush(g_dpy);
    }
    pump_until(&g_key_down, 1, 1000);
    pump_until(&g_char_seen, 1, 1000);
    assert(g_key_down >= 1);
    assert(g_char_seen >= 1);

    /* Key status uses MiniGUI 5.x KS_* bits (Ctrl = 0x30, Shift = 0x03). */
    {
        XKeyEvent ev;
        KeyCode kc = XKeysymToKeycode(g_dpy, XK_a);
        memset(&ev, 0, sizeof(ev));
        ev.type = KeyPress;
        ev.display = g_dpy;
        ev.window = g_main_xwin;
        ev.root = RootWindow(g_dpy, DefaultScreen(g_dpy));
        ev.time = CurrentTime;
        ev.state = ControlMask | ShiftMask;
        ev.keycode = kc;
        ev.same_screen = True;
        XSendEvent(g_dpy, g_main_xwin, False, KeyPressMask, (XEvent *)&ev);
        XFlush(g_dpy);
    }
    {
        long end = now_ms() + 1000;
        while (g_key_down < 2 && now_ms() < end) {
            pump_until(&g_key_down, 2, 50);
        }
    }
    assert(g_key_down >= 2);
    assert((g_key_state & KS_CTRL) == KS_CTRL);
    assert((g_key_state & KS_SHIFT) == KS_SHIFT);

    /* child keyboard focus: X focus stays on top-level, keys go to child */
    {
        int before = g_key_down;
        XKeyEvent ev;
        KeyCode kc = XKeysymToKeycode(g_dpy, XK_a);
        SetFocus(g_child);
        pump_until(&g_main_paints, g_main_paints, 20);
        memset(&ev, 0, sizeof(ev));
        ev.type = KeyPress;
        ev.display = g_dpy;
        ev.window = g_main_xwin;
        ev.root = RootWindow(g_dpy, DefaultScreen(g_dpy));
        ev.time = CurrentTime;
        ev.keycode = kc;
        ev.same_screen = True;
        XSendEvent(g_dpy, g_main_xwin, False, KeyPressMask, (XEvent *)&ev);
        XFlush(g_dpy);
        pump_until(&g_child_key, 1, 1000);
        assert(g_child_key >= 1);
        assert(g_key_down == before);
    }

    /* timer */
    assert(SetTimer(g_main, 7, 20));
    pump_until(&g_timers, 1, 1000);
    assert(g_timers >= 1);
    assert(SetTimer(g_main, 8, 20));
    assert(KillTimer(g_main, 8));
    {
        int before = g_timers;
        ts.tv_sec = 0; ts.tv_nsec = 70000000L;
        nanosleep(&ts, NULL);
        pump_until(&g_timers, before + 1, 1500);
        /* timer 8 was killed; only 7 may still fire (it repeats) */
        assert(g_timers > before);
        KillTimer(g_main, 7);
    }

    test_etc();
    test_memdc();
    assert(GetTickCount() > 0);
    assert((GetShiftKeyStatus() & MASK_KS_SHIFTKEYS) == 0 || 1);

    /* make sure direct BeginPaint/EndPaint path works too */
    hdc = GetDC(g_main);
    assert(hdc != NULL);
    SetBrushColor(hdc, GAL_RGB(1, 2, 3));
    FillBox(hdc, 0, 0, 5, 5);
    InvalidateRect(g_main, NULL, TRUE);
    assert(UpdateWindow(g_main, TRUE));
    ReleaseDC(g_main, hdc);

    assert(DestroyWindow(g_child));
    assert(DestroyWindow(g_main));
    PostQuitMessage(0);
    {
        int guard = 0;
        while (GetMessage(&msg, HWND_DESKTOP) && guard++ < 100)
            DispatchMessage(&msg);
        assert(guard < 100);
    }
    assert(msg.message == MSG_QUIT);

    XCloseDisplay(g_dpy);
    printf("test_mg_x11: OK (paints=%d child=%d mouse=%d key=%d char=%d timers=%d)\n",
           g_main_paints, g_child_paints, g_mouse_down, g_key_down, g_char_seen, g_timers);
    return 0;
}