#include "hbd_x11_internal.h"
#include <unistd.h>
#include <poll.h>

/* ---------------------------------------------------------------------- */
/* global state                                                           */
/* ---------------------------------------------------------------------- */
static Display *g_dpy;
static int g_screen;
static Window g_root;
static HWND g_main_window;
static int g_sw, g_sh;
static int g_dpy_tried;
static Atom g_wm_delete;

static MgWindow *g_windows;
static MgClass *g_classes;
static int g_nclasses, g_capclasses;

static HWND g_focus;
static HWND g_active;
static HWND g_capture;

typedef struct MgMsgNode {
    MSG msg;
    struct MgMsgNode *next;
} MgMsgNode;
static MgMsgNode *g_qhead, *g_qtail;
static int g_qcount;

static int g_quit;
static int g_quit_code;

static uint64_t g_start_ms;

/* ---------------------------------------------------------------------- */
/* small helpers                                                          */
/* ---------------------------------------------------------------------- */
uint64_t mg_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static uint64_t since_start_ms(void)
{
    if (!g_start_ms)
        g_start_ms = mg_now_ms();
    return mg_now_ms() - g_start_ms;
}

static int x_error_handler(Display *dpy, XErrorEvent *ev)
{
    (void)dpy;
    (void)ev;
    return 0;
}

Display *mg_display(void)
{
    if (g_dpy_tried)
        return g_dpy;
    g_dpy_tried = 1;
    const char *name = getenv("DISPLAY");
    if (!name || !*name)
        return NULL;
    g_dpy = XOpenDisplay(name);
    if (!g_dpy)
        return NULL;
    XSetErrorHandler(x_error_handler);
    g_screen = DefaultScreen(g_dpy);
    g_root = RootWindow(g_dpy, g_screen);
    g_sw = DisplayWidth(g_dpy, g_screen);
    g_sh = DisplayHeight(g_dpy, g_screen);
    g_wm_delete = XInternAtom(g_dpy, "WM_DELETE_WINDOW", False);
    return g_dpy;
}

struct MgWindow *mg_find_window(HWND hWnd)
{
    struct MgWindow *w;
    if (!hWnd || hWnd == HWND_DESKTOP || hWnd == HWND_INVALID)
        return NULL;
    for (w = g_windows; w; w = w->next) {
        if (w->handle == hWnd && w->magic == MG_WINDOW_MAGIC && !w->dead)
            return w;
    }
    return NULL;
}

static struct MgWindow *find_by_xwin(Window xw)
{
    return mg_find_window((HWND)xw);
}

uint32_t mg_to_argb(gal_pixel p) { return (uint32_t)p; }
gal_pixel mg_from_argb(uint32_t p) { return (gal_pixel)p; }

static void queue_msg_fields(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, MSG *out)
{
    memset(out, 0, sizeof(*out));
    out->hwnd = hWnd;
    out->message = message;
    out->wParam = wParam;
    out->lParam = lParam;
    out->time = (DWORD)since_start_ms();
}

void mg_queue_push(const MSG *msg)
{
    MgMsgNode *n = (MgMsgNode *)calloc(1, sizeof(*n));
    if (!n)
        return;
    n->msg = *msg;
    if (g_qtail)
        g_qtail->next = n;
    else
        g_qhead = n;
    g_qtail = n;
    g_qcount++;
}

static void enqueue_msg(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    MSG m;
    queue_msg_fields(hWnd, message, wParam, lParam, &m);
    mg_queue_push(&m);
}

static BOOL is_descendant(HWND hWnd, HWND ancestor)
{
    struct MgWindow *w;
    while (hWnd && hWnd != HWND_DESKTOP && hWnd != HWND_INVALID) {
        if (hWnd == ancestor)
            return TRUE;
        w = mg_find_window(hWnd);
        if (!w)
            break;
        hWnd = w->parent;
    }
    return FALSE;
}

BOOL mg_queue_pop(MSG *out, HWND filter, BOOL remove)
{
    MgMsgNode *prev = NULL, *n;
    for (n = g_qhead; n; prev = n, n = n->next) {
        BOOL match = FALSE;
        if (!filter || filter == HWND_DESKTOP || filter == HWND_NULL)
            match = TRUE;
        else if (n->msg.hwnd == filter || is_descendant(n->msg.hwnd, filter))
            match = TRUE;
        if (!match)
            continue;
        if (out)
            *out = n->msg;
        if (remove) {
            if (prev)
                prev->next = n->next;
            else
                g_qhead = n->next;
            if (n == g_qtail)
                g_qtail = prev;
            free(n);
            g_qcount--;
        }
        return TRUE;
    }
    return FALSE;
}

/* ---------------------------------------------------------------------- */
/* classes                                                                */
/* ---------------------------------------------------------------------- */
static MgClass *find_class(const char *name)
{
    static MgClass builtins[3];
    static int builtins_ready;
    int i;
    if (!name)
        return NULL;
    if (!builtins_ready) {
        const char *names[3] = { CTRL_EDIT, CTRL_BUTTON, CTRL_STATIC };
        for (i = 0; i < 3; i++) {
            snprintf(builtins[i].name, sizeof(builtins[i].name), "%s", names[i]);
            builtins[i].proc = DefaultControlProc;
            builtins[i].style = WS_CHILD | WS_VISIBLE;
            builtins[i].bkcolor = PIXEL_lightwhite;
        }
        builtins_ready = 1;
    }
    for (i = 0; i < g_nclasses; i++) {
        if (!strcmp(g_classes[i].name, name))
            return &g_classes[i];
    }
    for (i = 0; i < 3; i++) {
        if (!strcmp(builtins[i].name, name))
            return &builtins[i];
    }
    return NULL;
}

BOOL RegisterWindowClass(PWNDCLASS pWndClass)
{
    MgClass *c;
    if (!pWndClass || !pWndClass->spClassName || !pWndClass->WinProc)
        return FALSE;
    c = find_class(pWndClass->spClassName);
    if (!c) {
        if (g_nclasses == g_capclasses) {
            int cap = g_capclasses ? g_capclasses * 2 : 16;
            MgClass *nc = (MgClass *)realloc(g_classes, (size_t)cap * sizeof(*nc));
            if (!nc)
                return FALSE;
            g_classes = nc;
            g_capclasses = cap;
        }
        c = &g_classes[g_nclasses++];
        memset(c, 0, sizeof(*c));
        snprintf(c->name, sizeof(c->name), "%s", pWndClass->spClassName);
    }
    c->proc = pWndClass->WinProc;
    c->style = pWndClass->dwStyle;
    c->exstyle = pWndClass->dwExStyle;
    c->bkcolor = pWndClass->iBkColor ? pWndClass->iBkColor : PIXEL_lightwhite;
    c->cursor = pWndClass->hCursor;
    return TRUE;
}

BOOL UnregisterWindowClass(const char *spClassName)
{
    int i;
    if (!spClassName)
        return FALSE;
    for (i = 0; i < g_nclasses; i++) {
        if (!strcmp(g_classes[i].name, spClassName)) {
            memmove(&g_classes[i], &g_classes[i + 1],
                    (size_t)(g_nclasses - i - 1) * sizeof(*g_classes));
            g_nclasses--;
            return TRUE;
        }
    }
    return FALSE;
}

/* ---------------------------------------------------------------------- */
/* backbuffer and invalidation                                            */
/* ---------------------------------------------------------------------- */
/* Return the parts of AREA not covered by visible direct child X windows.
   HBDX11 windows are real X11 child windows, so parent pixels behind them are
   never visible; touching/blitting only these rects avoids faulting in the
   whole parent backbuffer (MiniBrowser's main window is screen-sized). */
int mg_window_visible_rects(struct MgWindow *w, const RECT *area, RECT *out, int maxOut)
{
    RECT child[64];
    int nchild = 0;
    int xs[130];
    int nxs = 0;
    int ys[130];
    int nys = 0;
    int nb = 0;
    struct MgWindow *c;
    RECT a;
    if (!w || !area || maxOut <= 0)
        return 0;
    a = *area;
    if (a.left < 0) a.left = 0;
    if (a.top < 0) a.top = 0;
    if (a.right > w->w) a.right = w->w;
    if (a.bottom > w->h) a.bottom = w->h;
    if (a.right <= a.left || a.bottom <= a.top)
        return 0;
    for (c = g_windows; c && nchild < 64; c = c->next) {
        RECT r;
        if (c->dead || c->parent != w->handle)
            continue;
        if (!(c->mapped || (c->style & WS_VISIBLE)))
            continue;
        if (c->w <= 0 || c->h <= 0)
            continue;
        r.left = c->x; r.top = c->y;
        r.right = c->x + c->w; r.bottom = c->y + c->h;
        if (r.left < a.left) r.left = a.left;
        if (r.top < a.top) r.top = a.top;
        if (r.right > a.right) r.right = a.right;
        if (r.bottom > a.bottom) r.bottom = a.bottom;
        if (r.right <= r.left || r.bottom <= r.top)
            continue;
        child[nchild++] = r;
    }
    if (!nchild) {
        out[0] = a;
        return 1;
    }
    xs[nxs++] = a.left; xs[nxs++] = a.right;
    ys[nys++] = a.top; ys[nys++] = a.bottom;
    for (int i = 0; i < nchild; i++) {
        if (child[i].left > a.left && child[i].left < a.right) xs[nxs++] = child[i].left;
        if (child[i].right > a.left && child[i].right < a.right) xs[nxs++] = child[i].right;
        if (child[i].top > a.top && child[i].top < a.bottom) ys[nys++] = child[i].top;
        if (child[i].bottom > a.top && child[i].bottom < a.bottom) ys[nys++] = child[i].bottom;
    }
    /* sort + unique xs and ys (small arrays) */
    for (int pass = 0; pass < 2; pass++) {
        int *arr = pass ? ys : xs;
        int *n = pass ? &nys : &nxs;
        for (int i = 1; i < *n; i++) {
            int v = arr[i], j = i - 1;
            while (j >= 0 && arr[j] > v) { arr[j + 1] = arr[j]; j--; }
            arr[j + 1] = v;
        }
        int u = 0;
        for (int i = 0; i < *n; i++) {
            if (!u || arr[i] != arr[u - 1])
                arr[u++] = arr[i];
        }
        *n = u;
    }
    for (int yi = 0; yi + 1 < nys; yi++) {
        int y0 = ys[yi], y1 = ys[yi + 1];
        if (y1 <= y0)
            continue;
        /* x intervals still visible on this band */
        int iv_l[130], iv_r[130], niv = 1;
        iv_l[0] = a.left; iv_r[0] = a.right;
        for (int i = 0; i < nchild; i++) {
            int cl = child[i].left, cr = child[i].right;
            if (child[i].top > y0 || child[i].bottom <= y0)
                continue;
            int nl[130], nr[130], nn = 0;
            for (int k = 0; k < niv; k++) {
                if (cr <= iv_l[k] || cl >= iv_r[k]) {
                    nl[nn] = iv_l[k]; nr[nn] = iv_r[k]; nn++;
                } else {
                    if (cl > iv_l[k]) { nl[nn] = iv_l[k]; nr[nn] = cl; nn++; }
                    if (cr < iv_r[k]) { nl[nn] = cr; nr[nn] = iv_r[k]; nn++; }
                }
            }
            if (nn > 126) nn = 126;
            niv = nn;
            for (int k = 0; k < niv; k++) { iv_l[k] = nl[k]; iv_r[k] = nr[k]; }
        }
        for (int k = 0; k < niv; k++) {
            RECT r;
            if (iv_r[k] <= iv_l[k])
                continue;
            r.left = iv_l[k]; r.right = iv_r[k]; r.top = y0; r.bottom = y1;
            /* merge with previous rect of same x span and adjacent rows */
            if (nb > 0 && out[nb - 1].left == r.left && out[nb - 1].right == r.right && out[nb - 1].bottom == r.top)
                out[nb - 1].bottom = r.bottom;
            else if (nb < maxOut)
                out[nb++] = r;
            else
                return nb;
        }
    }
    (void)nb;
    return nb;
}

void mg_clear_window_visible(struct MgWindow *w, const RECT *area, gal_pixel color)
{
    RECT rects[128];
    int n;
    if (!w || !w->backbuf || !area)
        return;
    w->opaque_hint_valid = 0;
    n = mg_window_visible_rects(w, area, rects, 128);
    uint32_t c = (uint32_t)color;
    for (int i = 0; i < n; i++) {
        for (int y = rects[i].top; y < rects[i].bottom; y++) {
            uint32_t *row = w->backbuf + (size_t)y * (size_t)w->w;
            for (int x = rects[i].left; x < rects[i].right; x++)
                row[x] = c;
        }
    }
}

void mg_ensure_backbuf(struct MgWindow *w)
{
    size_t need;
    if (!w || w->w <= 0 || w->h <= 0)
        return;
    need = (size_t)w->w * (size_t)w->h;
    if (mg_shm_ensure_backbuf(w)) {
        if (w->paint_dc) {
            w->paint_dc->pixels = w->backbuf;
            w->paint_dc->width = w->w;
            w->paint_dc->height = w->h;
            w->paint_dc->stride = w->w;
        }
        return;
    }
    if (need > w->backbuf_cap) {
        uint32_t *nb = (uint32_t *)realloc(w->backbuf, need * sizeof(uint32_t));
        if (!nb)
            return;
        w->backbuf = nb;
        w->backbuf_cap = need;
    }
    if (w->paint_dc) {
        w->paint_dc->pixels = w->backbuf;
        w->paint_dc->width = w->w;
        w->paint_dc->height = w->h;
        w->paint_dc->stride = w->w;
    }
    (void)need;
}

void mg_mark_invalid(HWND hWnd, const RECT *rc, BOOL erase)
{
    struct MgWindow *w = mg_find_window(hWnd);
    RECT r;
    if (!w)
        return;
    if (rc) {
        r = *rc;
        if (r.left < 0) r.left = 0;
        if (r.top < 0) r.top = 0;
        if (r.right > w->w) r.right = w->w;
        if (r.bottom > w->h) r.bottom = w->h;
        if (r.right <= r.left || r.bottom <= r.top)
            return;
    } else {
        r.left = 0; r.top = 0; r.right = w->w; r.bottom = w->h;
        if (r.right <= 0 || r.bottom <= 0)
            return;
    }
    if (!w->has_update) {
        w->update_rect = r;
        w->has_update = 1;
    } else {
        if (r.left < w->update_rect.left) w->update_rect.left = r.left;
        if (r.top < w->update_rect.top) w->update_rect.top = r.top;
        if (r.right > w->update_rect.right) w->update_rect.right = r.right;
        if (r.bottom > w->update_rect.bottom) w->update_rect.bottom = r.bottom;
    }
    if (erase)
        w->erase_pending = 1;
    if (!w->paint_queued) {
        w->paint_queued = 1;
        enqueue_msg(hWnd, MSG_PAINT, 0, 0);
    }
}

void mg_queue_paint(HWND hWnd)
{
    mg_mark_invalid(hWnd, NULL, FALSE);
}

static void clear_rect(struct MgWindow *w, const RECT *r, gal_pixel color)
{
    int y;
    uint32_t c = (uint32_t)color;
    int x0 = r->left, y0 = r->top, x1 = r->right, y1 = r->bottom;
    w->opaque_hint_valid = 0;
    if (!w->backbuf)
        return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w->w) x1 = w->w;
    if (y1 > w->h) y1 = w->h;
    for (y = y0; y < y1; y++) {
        uint32_t *row = w->backbuf + (size_t)y * (size_t)w->w;
        int x;
        for (x = x0; x < x1; x++)
            row[x] = c;
    }
}

void mg_update_paint_dc(struct MgWindow *w)
{
    if (!w->paint_dc) {
        w->paint_dc = (struct MgDC *)calloc(1, sizeof(struct MgDC));
        if (!w->paint_dc)
            return;
        w->paint_dc->magic = MG_DC_MAGIC;
        w->paint_dc->kind = 1;
        w->paint_dc->hwnd = w->handle;
        w->paint_dc->brush = PIXEL_lightwhite;
        w->paint_dc->text_color = PIXEL_black;
        w->paint_dc->bk_color = PIXEL_lightwhite;
        w->paint_dc->bk_mode = 1;
    }
    w->paint_dc->pixels = w->backbuf;
    w->paint_dc->width = w->w;
    w->paint_dc->height = w->h;
    w->paint_dc->stride = w->w;
}

void mg_send_paint(struct MgWindow *w)
{
    HWND h;
    if (!w || w->dead || !w->proc)
        return;
    if (!w->has_update) {
        /* Still allow an explicit refresh from callers. */
        w->update_rect.left = 0; w->update_rect.top = 0;
        w->update_rect.right = w->w; w->update_rect.bottom = w->h;
        w->has_update = 1;
    }
    h = w->handle;
    w->paint_queued = 0;
    w->in_paint = 1;
    w->paint_flushed = 0;
    mg_ensure_backbuf(w);
    mg_update_paint_dc(w);
    if (w->erase_pending)
        clear_rect(w, &w->update_rect, w->bkcolor);
    w->proc(h, MSG_PAINT, 0, 0);
    w->in_paint = 0;
    w->erase_pending = 0;
    if (!w->paint_flushed)
        mg_flush_window(w);
    w->has_update = 0;
}

void mg_flush_window(struct MgWindow *w)
{
    if (!w || w->dead)
        return;
    w->paint_flushed = 1;
    mg_blit_window(w);
    if (g_dpy)
        XFlush(g_dpy);
}

void mg_flush_window_rect(struct MgWindow *w, int x, int y1, int w1, int h1)
{
    RECT r;
    r.left = x; r.top = y1; r.right = x + w1; r.bottom = y1 + h1;
    if (!w || w->dead)
        return;
    w->paint_flushed = 1;
    mg_blit_window_rect(w, &r);
    if (g_dpy)
        XFlush(g_dpy);
}

/* ---------------------------------------------------------------------- */
/* timers                                                                 */
/* ---------------------------------------------------------------------- */
BOOL SetTimer(HWND hWnd, LINT id, unsigned int ms)
{
    struct MgWindow *w = mg_find_window(hWnd);
    int i;
    MgTimer *t = NULL;
    if (!w)
        return FALSE;
    for (i = 0; i < w->n_timers; i++) {
        if (w->timers[i].id == id) {
            t = &w->timers[i];
            break;
        }
    }
    if (!t) {
        if (w->n_timers == w->cap_timers) {
            int cap = w->cap_timers ? w->cap_timers * 2 : 4;
            MgTimer *nt = (MgTimer *)realloc(w->timers, (size_t)cap * sizeof(*nt));
            if (!nt)
                return FALSE;
            w->timers = nt;
            w->cap_timers = cap;
        }
        t = &w->timers[w->n_timers++];
        memset(t, 0, sizeof(*t));
        t->id = id;
    }
    t->ms = ms;
    t->due_ms = mg_now_ms();
    t->active = 1;
    return TRUE;
}

BOOL KillTimer(HWND hWnd, LINT id)
{
    struct MgWindow *w = mg_find_window(hWnd);
    int i;
    if (!w)
        return FALSE;
    for (i = 0; i < w->n_timers; i++) {
        if (w->timers[i].id == id) {
            w->timers[i].active = 0;
            return TRUE;
        }
    }
    return FALSE;
}

static int fire_timers(void)
{
    struct MgWindow *w;
    uint64_t now = mg_now_ms();
    int fired = 0;
    for (w = g_windows; w; w = w->next) {
        int i;
        if (w->dead)
            continue;
        for (i = 0; i < w->n_timers; i++) {
            MgTimer *t = &w->timers[i];
            if (t->active && now >= t->due_ms) {
                if (t->ms == 0)
                    t->active = 0;
                else
                    t->due_ms = now + t->ms;
                enqueue_msg(w->handle, MSG_TIMER, (WPARAM)t->id, 0);
                fired++;
            }
        }
    }
    return fired;
}

static int next_timer_timeout(void)
{
    struct MgWindow *w;
    uint64_t now = mg_now_ms();
    uint64_t best = 0;
    int have = 0;
    for (w = g_windows; w; w = w->next) {
        int i;
        if (w->dead)
            continue;
        for (i = 0; i < w->n_timers; i++) {
            MgTimer *t = &w->timers[i];
            if (!t->active)
                continue;
            if (!have || t->due_ms < best) {
                best = t->due_ms;
                have = 1;
            }
        }
    }
    if (!have)
        return -1;
    if (best <= now)
        return 0;
    return (int)(best - now);
}

/* ---------------------------------------------------------------------- */
/* event translation                                                      */
/* ---------------------------------------------------------------------- */
static WPARAM query_shift_state(void)
{
    char keys[32];
    WPARAM state = 0;
    KeyCode kc;
    if (!mg_display())
        return 0;
    XQueryKeymap(g_dpy, keys);
#define KEY_DOWN(kc_) (kc_ && (keys[(kc_) >> 3] & (1 << ((kc_) & 7))))
    kc = XKeysymToKeycode(g_dpy, XK_Shift_L);
    if (KEY_DOWN(kc)) state |= KS_LEFTSHIFT;
    kc = XKeysymToKeycode(g_dpy, XK_Shift_R);
    if (KEY_DOWN(kc)) state |= KS_RIGHTSHIFT;
    kc = XKeysymToKeycode(g_dpy, XK_Control_L);
    if (KEY_DOWN(kc)) state |= KS_LEFTCTRL;
    kc = XKeysymToKeycode(g_dpy, XK_Control_R);
    if (KEY_DOWN(kc)) state |= KS_RIGHTCTRL;
    kc = XKeysymToKeycode(g_dpy, XK_Alt_L);
    if (KEY_DOWN(kc)) state |= KS_LEFTALT;
    kc = XKeysymToKeycode(g_dpy, XK_Alt_R);
    if (KEY_DOWN(kc)) state |= KS_RIGHTALT;
    kc = XKeysymToKeycode(g_dpy, XK_Meta_L);
    if (KEY_DOWN(kc)) state |= KS_LEFTMETA;
    kc = XKeysymToKeycode(g_dpy, XK_Meta_R);
    if (KEY_DOWN(kc)) state |= KS_RIGHTMETA;
    kc = XKeysymToKeycode(g_dpy, XK_Caps_Lock);
    if (KEY_DOWN(kc)) state |= KS_CAPSLOCK;
    kc = XKeysymToKeycode(g_dpy, XK_Num_Lock);
    if (KEY_DOWN(kc)) state |= KS_NUMLOCK;
    kc = XKeysymToKeycode(g_dpy, XK_Scroll_Lock);
    if (KEY_DOWN(kc)) state |= KS_SCROLLLOCK;
#undef KEY_DOWN
    return state;
}

DWORD GetShiftKeyStatus(void)
{
    return (DWORD)query_shift_state();
}

BOOL IsKeyInDownState(int key)
{
    return (GetShiftKeyStatus() & (DWORD)key) != 0;
}

DWORD GetTickCount(void)
{
    return (DWORD)since_start_ms();
}

static int keysym_to_scancode(KeySym ks)
{
#define MAP(k, s) case k: return s
    switch (ks) {
    case XK_Escape: return SCANCODE_ESCAPE;
    case XK_1: case XK_exclam: return SCANCODE_1;
    case XK_2: case XK_at: return SCANCODE_2;
    case XK_3: case XK_numbersign: return SCANCODE_3;
    case XK_4: case XK_dollar: return SCANCODE_4;
    case XK_5: case XK_percent: return SCANCODE_5;
    case XK_6: case XK_asciicircum: return SCANCODE_6;
    case XK_7: case XK_ampersand: return SCANCODE_7;
    case XK_8: case XK_asterisk: return SCANCODE_8;
    case XK_9: case XK_parenleft: return SCANCODE_9;
    case XK_0: case XK_parenright: return SCANCODE_0;
    case XK_minus: case XK_underscore: return SCANCODE_MINUS;
    case XK_equal: case XK_plus: return SCANCODE_EQUAL;
    case XK_BackSpace: return SCANCODE_BACKSPACE;
    case XK_Tab: return SCANCODE_TAB;
    case XK_q: case XK_Q: return SCANCODE_Q;
    case XK_w: case XK_W: return SCANCODE_W;
    case XK_e: case XK_E: return SCANCODE_E;
    case XK_r: case XK_R: return SCANCODE_R;
    case XK_t: case XK_T: return SCANCODE_T;
    case XK_y: case XK_Y: return SCANCODE_Y;
    case XK_u: case XK_U: return SCANCODE_U;
    case XK_i: case XK_I: return SCANCODE_I;
    case XK_o: case XK_O: return SCANCODE_O;
    case XK_p: case XK_P: return SCANCODE_P;
    case XK_bracketleft: case XK_braceleft: return SCANCODE_BRACKET_LEFT;
    case XK_bracketright: case XK_braceright: return SCANCODE_BRACKET_RIGHT;
    case XK_Return: return SCANCODE_ENTER;
    case XK_Control_L: return SCANCODE_CONTROL;
    case XK_a: case XK_A: return SCANCODE_A;
    case XK_s: case XK_S: return SCANCODE_S;
    case XK_d: case XK_D: return SCANCODE_D;
    case XK_f: case XK_F: return SCANCODE_F;
    case XK_g: case XK_G: return SCANCODE_G;
    case XK_h: case XK_H: return SCANCODE_H;
    case XK_j: case XK_J: return SCANCODE_J;
    case XK_k: case XK_K: return SCANCODE_K;
    case XK_l: case XK_L: return SCANCODE_L;
    case XK_semicolon: case XK_colon: return SCANCODE_SEMICOLON;
    case XK_apostrophe: case XK_quotedbl: return SCANCODE_APOSTROPHE;
    case XK_grave: case XK_asciitilde: return SCANCODE_QUOTELEFT;
    case XK_Shift_L: return SCANCODE_LEFTSHIFT;
    case XK_backslash: case XK_bar: return SCANCODE_BACKSLASH;
    case XK_z: case XK_Z: return SCANCODE_Z;
    case XK_x: case XK_X: return SCANCODE_X;
    case XK_c: case XK_C: return SCANCODE_C;
    case XK_v: case XK_V: return SCANCODE_V;
    case XK_b: case XK_B: return SCANCODE_B;
    case XK_n: case XK_N: return SCANCODE_N;
    case XK_m: case XK_M: return SCANCODE_M;
    case XK_comma: case XK_less: return SCANCODE_COMMA;
    case XK_period: case XK_greater: return SCANCODE_PERIOD;
    case XK_slash: case XK_question: return SCANCODE_SLASH;
    case XK_Shift_R: return SCANCODE_RIGHTSHIFT;
    case XK_KP_Multiply: return SCANCODE_KEYPADMULTIPLY;
    case XK_Alt_L: return SCANCODE_LEFTALT;
    case XK_space: return SCANCODE_SPACE;
    case XK_Caps_Lock: return SCANCODE_CAPSLOCK;
    case XK_F1: return SCANCODE_F1;
    case XK_F2: return SCANCODE_F2;
    case XK_F3: return SCANCODE_F3;
    case XK_F4: return SCANCODE_F4;
    case XK_F5: return SCANCODE_F5;
    case XK_F6: return SCANCODE_F6;
    case XK_F7: return SCANCODE_F7;
    case XK_F8: return SCANCODE_F8;
    case XK_F9: return SCANCODE_F9;
    case XK_F10: return SCANCODE_F10;
    case XK_Num_Lock: return SCANCODE_NUMLOCK;
    case XK_Scroll_Lock: return SCANCODE_SCROLLLOCK;
    case XK_KP_7: case XK_KP_Home: return SCANCODE_KEYPAD7;
    case XK_KP_8: case XK_KP_Up: return SCANCODE_KEYPAD8;
    case XK_KP_9: case XK_KP_Prior: return SCANCODE_KEYPAD9;
    case XK_KP_Subtract: return SCANCODE_KEYPADMINUS;
    case XK_KP_4: case XK_KP_Left: return SCANCODE_KEYPAD4;
    case XK_KP_5: return SCANCODE_KEYPAD5;
    case XK_KP_6: case XK_KP_Right: return SCANCODE_KEYPAD6;
    case XK_KP_Add: return SCANCODE_KEYPADPLUS;
    case XK_KP_1: case XK_KP_End: return SCANCODE_KEYPAD1;
    case XK_KP_2: case XK_KP_Down: return SCANCODE_KEYPAD2;
    case XK_KP_3: case XK_KP_Next: return SCANCODE_KEYPAD3;
    case XK_KP_0: case XK_KP_Insert: return SCANCODE_KEYPAD0;
    case XK_KP_Decimal: case XK_KP_Delete: return SCANCODE_KEYPADPERIOD;
    case XK_F11: return SCANCODE_F11;
    case XK_F12: return SCANCODE_F12;
    case XK_KP_Enter: return SCANCODE_KEYPADENTER;
    case XK_Control_R: return SCANCODE_RIGHTCONTROL;
    case XK_KP_Divide: return SCANCODE_KEYPADDIVIDE;
    case XK_Print: return SCANCODE_PRINTSCREEN;
    case XK_Alt_R: case XK_Mode_switch: return SCANCODE_RIGHTALT;
    case XK_Home: return SCANCODE_HOME;
    case XK_Up: return SCANCODE_UP;
    case XK_Page_Up: return SCANCODE_PAGEUP;
    case XK_Left: return SCANCODE_LEFT;
    case XK_Right: return SCANCODE_RIGHT;
    case XK_End: return SCANCODE_END;
    case XK_Down: return SCANCODE_DOWN;
    case XK_Page_Down: return SCANCODE_PAGEDOWN;
    case XK_Insert: return SCANCODE_INSERT;
    case XK_Delete: return SCANCODE_DELETE;
    case XK_Super_L: return SCANCODE_LEFTWIN;
    case XK_Super_R: return SCANCODE_RIGHTWIN;
    case XK_Menu: return SCANCODE_MENU;
    case XK_Pause: return SCANCODE_PAUSE;
    case XK_F13: return SCANCODE_F13;
    case XK_F14: return SCANCODE_F14;
    case XK_F15: return SCANCODE_F15;
    case XK_F16: return SCANCODE_F16;
    case XK_F17: return SCANCODE_F17;
    case XK_F18: return SCANCODE_F18;
    case XK_F19: return SCANCODE_F19;
    case XK_F20: return SCANCODE_F20;
    case XK_F21: return SCANCODE_F21;
    case XK_F22: return SCANCODE_F22;
    case XK_F23: return SCANCODE_F23;
    case XK_F24: return SCANCODE_F24;
    case XK_Help: return SCANCODE_HELP;
    case XK_Clear: return SCANCODE_CLEAR;
    case XK_Execute: return SCANCODE_EXECUTE;
    case XK_Select: return SCANCODE_SELECT;
    case XK_Cancel: return SCANCODE_CANCEL;
    default: break;
    }
#undef MAP
    return 0;
}

static WPARAM event_shift_state(unsigned int xstate);

static void handle_key(struct MgWindow *w, XKeyEvent *ev)
{
    KeySym base = XLookupKeysym(ev, 0);
    int sc = keysym_to_scancode(base);
    WPARAM state = event_shift_state(ev->state);
    char buf[16];
    KeySym ks = NoSymbol;
    int n;
    MSG m;
    HWND target = g_focus;
    if (!sc)
        return;
    /* X input focus stays on the top-level window; HBD X11 keyboard focus
     * may live on a child, so route keys to g_focus within this subtree. */
    if (target && target != w->handle && is_descendant(target, w->handle)) {
        struct MgWindow *fw = mg_find_window(target);
        if (fw && !fw->dead)
            w = fw;
    }
    n = XLookupString(ev, buf, (int)sizeof(buf), &ks, NULL);
    queue_msg_fields(w->handle, ev->type == KeyPress ? MSG_KEYDOWN : MSG_KEYUP,
                     (WPARAM)sc, (LPARAM)state, &m);
    mg_queue_push(&m);
    if (ev->type == KeyPress && n == 1) {
        unsigned char c = (unsigned char)buf[0];
        if (c >= 0x20 && c != 0x7f) {
            BOOL sys = (state & KS_ALT) != 0;
            queue_msg_fields(w->handle, sys ? MSG_SYSCHAR : MSG_CHAR,
                             (WPARAM)c, (LPARAM)state, &m);
            mg_queue_push(&m);
        }
    }
}

/* Modifier state carried by the X event itself (authoritative at event time). */
static WPARAM event_shift_state(unsigned int xstate)
{
    WPARAM s = query_shift_state() &
               ~(WPARAM)(KS_SHIFT | KS_CTRL | KS_ALT | KS_META);
    if (xstate & ShiftMask)   s |= KS_SHIFT;
    if (xstate & ControlMask) s |= KS_CTRL;
    if (xstate & Mod1Mask)    s |= KS_ALT;
    if (xstate & Mod4Mask)    s |= KS_META;
    return s;
}

static WPARAM mouse_wparam(unsigned int xstate)
{
    WPARAM s = event_shift_state(xstate);
    if (xstate & Button1Mask) s |= KS_LEFTBUTTON;
    if (xstate & Button2Mask) s |= KS_MIDDLEBUTTON;
    if (xstate & Button3Mask) s |= KS_RIGHTBUTTON;
    return s;
}

/*
 * HBD X11 semantics: normal mouse messages carry client coordinates in
 * lParam.  While a window holds the mouse capture, the server forwards
 * raw screen coordinates and sets KS_CAPTURED in wParam; this is exactly
 * what WebKitHBD's onMouseEvent() expects (it calls ScreenToClient() only
 * for captured move/up events).
 */
static LPARAM mouse_lparam(struct MgWindow *w, int x, int y,
                           int root_x, int root_y, WPARAM *wp, int *captured)
{
    (void)w;
    if (g_capture) {
        *wp |= KS_CAPTURED;
        *captured = 1;
        return (LPARAM)MAKELONG(root_x, root_y);
    }
    *captured = 0;
    return (LPARAM)MAKELONG(x, y);
}

static void handle_button(struct MgWindow *w, XButtonEvent *ev)
{
    WPARAM wp = mouse_wparam(ev->state);
    LPARAM lp;
    int captured = 0;
    static Time last_time;
    static HWND last_hwnd;
    static unsigned int last_button;
    lp = mouse_lparam(w, ev->x, ev->y, ev->x_root, ev->y_root, &wp, &captured);

    if (ev->button == Button4 || ev->button == Button5) {
        if (ev->type == ButtonPress)
            enqueue_msg(w->handle, MSG_VSCROLL,
                        ev->button == Button4 ? SB_LINEUP : SB_LINEDOWN, lp);
        return;
    }
    if (ev->button == 6 || ev->button == 7) {
        if (ev->type == ButtonPress)
            enqueue_msg(w->handle, MSG_HSCROLL,
                        ev->button == 6 ? SB_LINELEFT : SB_LINERIGHT, lp);
        return;
    }
    if (ev->button < Button1 || ev->button > Button3)
        return;
    if (ev->type == ButtonPress) {
        UINT msg;
        HWND h = w->handle;
        if (last_hwnd == h && last_button == ev->button &&
            ev->time - last_time < 300) {
            msg = ev->button == Button1 ? MSG_LBUTTONDBLCLK :
                  ev->button == Button2 ? MSG_MBUTTONDBLCLK : MSG_RBUTTONDBLCLK;
            last_time = 0;
        } else {
            msg = ev->button == Button1 ? MSG_LBUTTONDOWN :
                  ev->button == Button2 ? MSG_MBUTTONDOWN : MSG_RBUTTONDOWN;
            last_time = ev->time;
            last_hwnd = h;
            last_button = ev->button;
        }
        if (!(w->style & WS_CHILD) || g_active != h) {
            g_active = h;
        }
        if (g_focus != h)
            SetFocus(h);
        enqueue_msg(h, msg, wp, lp);
    } else if (ev->type == ButtonRelease) {
        UINT msg = ev->button == Button1 ? MSG_LBUTTONUP :
                   ev->button == Button2 ? MSG_MBUTTONUP : MSG_RBUTTONUP;
        enqueue_msg(w->handle, msg, wp, lp);
    }
}

static void handle_motion(struct MgWindow *w, XMotionEvent *ev)
{
    WPARAM wp = mouse_wparam(ev->state);
    LPARAM lp;
    int captured = 0;
    lp = mouse_lparam(w, ev->x, ev->y, ev->x_root, ev->y_root, &wp, &captured);
    /* Give HBD's onSetCursor handler a chance to apply WebCore's cursor. */
    enqueue_msg(w->handle, MSG_SETCURSOR, 0, 0);
    enqueue_msg(w->handle, MSG_MOUSEMOVE, wp, lp);
}

static void translate_xevent(XEvent *ev)
{
    struct MgWindow *w = NULL;
    switch (ev->type) {
    case Expose: {
        RECT r;
        if (ev->xexpose.count != 0)
            break;
        w = find_by_xwin(ev->xexpose.window);
        if (!w)
            break;
        r.left = ev->xexpose.x;
        r.top = ev->xexpose.y;
        r.right = r.left + ev->xexpose.width;
        r.bottom = r.top + ev->xexpose.height;
        mg_mark_invalid(w->handle, &r, FALSE);
        break;
    }
    case ConfigureNotify:
        w = find_by_xwin(ev->xconfigure.window);
        if (!w)
            break;
        if (ev->xconfigure.width != w->w || ev->xconfigure.height != w->h) {
            int nw = ev->xconfigure.width > 0 ? ev->xconfigure.width : w->w;
            int nh = ev->xconfigure.height > 0 ? ev->xconfigure.height : w->h;
            RECT rc;
            rc.left = 0; rc.top = 0; rc.right = nw; rc.bottom = nh;
            /* Give the window proc a chance to clamp, like HBD X11. */
            if (w->proc)
                w->proc(w->handle, MSG_SIZECHANGING, 0, (LPARAM)&rc);
            w->w = RECTW(rc) > 0 ? RECTW(rc) : nw;
            w->h = RECTH(rc) > 0 ? RECTH(rc) : nh;
            mg_ensure_backbuf(w);
            mg_update_paint_dc(w);
            mg_mark_invalid(w->handle, NULL, TRUE);
        }
        break;
    case ButtonPress:
    case ButtonRelease:
        w = find_by_xwin(ev->xbutton.window);
        if (w)
            handle_button(w, &ev->xbutton);
        break;
    case MotionNotify:
        w = find_by_xwin(ev->xmotion.window);
        if (w)
            handle_motion(w, &ev->xmotion);
        break;
    case KeyPress:
    case KeyRelease:
        w = find_by_xwin(ev->xkey.window);
        if (w)
            handle_key(w, &ev->xkey);
        break;
    case FocusIn:
        w = find_by_xwin(ev->xfocus.window);
        if (w) {
            HWND old = g_focus;
            if (old && old != w->handle)
                enqueue_msg(old, MSG_KILLFOCUS, 0, 0);
            g_focus = w->handle;
            enqueue_msg(g_focus, MSG_SETFOCUS, 0, 0);
        }
        break;
    case FocusOut:
        w = find_by_xwin(ev->xfocus.window);
        if (w && g_focus == w->handle) {
            g_focus = 0;
            enqueue_msg(w->handle, MSG_KILLFOCUS, 0, 0);
        }
        break;
    case MapNotify:
        w = find_by_xwin(ev->xmap.window);
        if (w) {
            w->mapped = 1;
            mg_mark_invalid(w->handle, NULL, TRUE);
        }
        break;
    case UnmapNotify:
        w = find_by_xwin(ev->xunmap.window);
        if (w)
            w->mapped = 0;
        break;
    case EnterNotify:
        w = find_by_xwin(ev->xcrossing.window);
        if (w && w->cursor && w->cursor->xcursor && g_dpy)
            XDefineCursor(g_dpy, w->xwin, w->cursor->xcursor);
        break;
    case ClientMessage:
        w = find_by_xwin(ev->xclient.window);
        if (w && g_wm_delete && ev->xclient.data.l[0] == (long)g_wm_delete)
            SendMessage(w->handle, MSG_CLOSE, 0, 0);
        break;
    default:
        break;
    }
}

int mg_event_pending(void)
{
    if (g_qcount > 0)
        return 1;
    if (mg_display() && XPending(g_dpy) > 0)
        return 1;
    return 0;
}

void mg_pump_events(int block)
{
    if (!mg_display()) {
        if (block)
            g_quit = 1;
        return;
    }
    for (;;) {
        fire_timers();
        while (XPending(g_dpy) > 0) {
            XEvent ev;
            XNextEvent(g_dpy, &ev);
            translate_xevent(&ev);
        }
        if (!block || g_qcount > 0 || g_quit)
            break;
        {
            int timeout = next_timer_timeout();
            struct pollfd pfd;
            int r;
            XFlush(g_dpy);
            pfd.fd = ConnectionNumber(g_dpy);
            pfd.events = POLLIN;
            pfd.revents = 0;
            r = poll(&pfd, 1, timeout);
            if (r > 0) {
                block = 0; /* drain the socket, then return */
                continue;
            }
            if (r == 0) {
                fire_timers();
                if (g_qcount > 0)
                    break;
                /* Loop and poll again with the next deadline. */
            } else if (r < 0) {
                break;
            }
        }
    }
}

/* ---------------------------------------------------------------------- */
/* message loop                                                           */
/* ---------------------------------------------------------------------- */
BOOL GetMessage(PMSG pMsg, HWND hWnd)
{
    if (!pMsg)
        return FALSE;
    for (;;) {
        mg_pump_events(FALSE);
        if (mg_queue_pop(pMsg, hWnd, TRUE))
            return TRUE;
        mg_pump_events(TRUE);
        if (mg_queue_pop(pMsg, hWnd, TRUE))
            return TRUE;
        if (g_quit) {
            memset(pMsg, 0, sizeof(*pMsg));
            pMsg->message = MSG_QUIT;
            pMsg->lParam = (LPARAM)g_quit_code;
            return FALSE;
        }
    }
}

BOOL PeekMessage(PMSG pMsg, HWND hWnd, BOOL bRemove)
{
    mg_pump_events(FALSE);
    return mg_queue_pop(pMsg, hWnd, bRemove);
}

BOOL WaitMessage(void)
{
    mg_pump_events(TRUE);
    return TRUE;
}

BOOL TranslateMessage(const MSG *pMsg)
{
    (void)pMsg;
    return FALSE; /* char messages are queued directly by the X11 backend */
}

LRESULT DispatchMessage(const MSG *pMsg)
{
    struct MgWindow *w;
    LRESULT r;
    if (!pMsg)
        return 0;
    w = mg_find_window(pMsg->hwnd);
    if (!w || !w->proc)
        return 0;
    if (pMsg->message == MSG_PAINT) {
        w->paint_queued = 0;
        if (!w->has_update) {
            w->update_rect.left = 0; w->update_rect.top = 0;
            w->update_rect.right = w->w; w->update_rect.bottom = w->h;
            w->has_update = 1;
        }
        w->in_paint = 1;
        w->paint_flushed = 0;
        mg_ensure_backbuf(w);
        mg_update_paint_dc(w);
        if (w->erase_pending)
            mg_clear_window_visible(w, &w->update_rect, w->bkcolor);
        r = w->proc(pMsg->hwnd, pMsg->message, pMsg->wParam, pMsg->lParam);
        w->in_paint = 0;
        w->erase_pending = 0;
        if (!w->paint_flushed)
            mg_flush_window(w);
        w->has_update = 0;
        return r;
    }
    return w->proc(pMsg->hwnd, pMsg->message, pMsg->wParam, pMsg->lParam);
}

LRESULT SendMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !w->proc)
        return 0;
    return w->proc(hWnd, message, wParam, lParam);
}

BOOL PostMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (!mg_find_window(hWnd))
        return FALSE;
    enqueue_msg(hWnd, message, wParam, lParam);
    return TRUE;
}

void PostQuitMessage(int quitCode)
{
    g_quit = 1;
    g_quit_code = quitCode;
}

LRESULT DefaultWindowProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    (void)wParam; (void)lParam;
    switch (message) {
    case MSG_CLOSE:
        DestroyWindow(hWnd);
        return 0;
    case MSG_ERASEBKGND: {
        struct MgWindow *w = mg_find_window(hWnd);
        if (w && w->backbuf) {
            RECT rc = { 0, 0, w->w, w->h };
            clear_rect(w, &rc, w->bkcolor);
        }
        return 0;
    }
    default:
        return 0;
    }
}

static void control_notify_enter(struct MgWindow *w)
{
    if (!w || !w->notify_cb)
        return;
    w->notify_cb(w->handle, (LINT)w->ctrl_id, EN_ENTER, 0);
}

LRESULT DefaultControlProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w)
        return 0;
    switch (message) {
    case MSG_LBUTTONDOWN:
        SetFocus(hWnd);
        return 0;
    case MSG_KEYDOWN:
        if (wParam == VK_RETURN) {
            control_notify_enter(w);
            return 0;
        }
        if (wParam == VK_BACK) {
            size_t n = strlen(w->text);
            if (n)
                w->text[n - 1] = '\0';
            InvalidateRect(hWnd, NULL, FALSE);
            return 0;
        }
        break;
    case MSG_CHAR: {
        unsigned ch = (unsigned)wParam;
        if (ch == '\r' || ch == '\n') {
            control_notify_enter(w);
        } else if (ch >= 0x20 && ch < 0x7f) {
            size_t n = strlen(w->text);
            if (n + 1 < sizeof(w->text)) {
                w->text[n] = (char)ch;
                w->text[n + 1] = '\0';
                InvalidateRect(hWnd, NULL, FALSE);
            }
        }
        return 0;
    }
    default:
        break;
    }
    return DefaultWindowProc(hWnd, message, wParam, lParam);
}

LRESULT DefaultMainWinProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    return DefaultWindowProc(hWnd, message, wParam, lParam);
}

/* ---------------------------------------------------------------------- */
/* window creation / destruction                                          */
/* ---------------------------------------------------------------------- */
static HWND realize_window(MgWindow *w)
{
    Window parent_xw;
    XSetWindowAttributes attrs;
    struct MgWindow *pw;
    Display *dpy = mg_display();
    if (!dpy)
        return HWND_INVALID;
    if (w->parent && w->parent != HWND_DESKTOP &&
        (pw = mg_find_window(w->parent)) != NULL)
        parent_xw = pw->xwin;
    else
        parent_xw = g_root;

    attrs.background_pixel = mg_pixel_to_x11_pixel(dpy, mg_to_argb(w->bkcolor));
    attrs.border_pixel = 0;
    attrs.colormap = DefaultColormap(dpy, g_screen);
    w->xwin = XCreateWindow(dpy, parent_xw, w->x, w->y,
                            w->w > 0 ? (unsigned)w->w : 1,
                            w->h > 0 ? (unsigned)w->h : 1,
                            0, DefaultDepth(dpy, g_screen), InputOutput,
                            DefaultVisual(dpy, g_screen),
                            CWBackPixel | CWBorderPixel | CWColormap, &attrs);
    if (!w->xwin)
        return HWND_INVALID;
    w->handle = (HWND)w->xwin;
    XSelectInput(dpy, w->xwin,
                 ExposureMask | StructureNotifyMask | ButtonPressMask |
                 ButtonReleaseMask | PointerMotionMask | KeyPressMask |
                 KeyReleaseMask | FocusChangeMask | EnterWindowMask |
                 LeaveWindowMask);
    if (w->proc) {
        Atom del = g_wm_delete;
        if (del)
            XSetWMProtocols(dpy, w->xwin, &del, 1);
    }
    if (w->cursor && w->cursor->xcursor)
        XDefineCursor(dpy, w->xwin, w->cursor->xcursor);
    if (w->style & WS_VISIBLE) {
        XMapWindow(dpy, w->xwin);
        w->mapped = 1;
    }
    XFlush(dpy);
    return w->handle;
}

HWND CreateWindowEx(const char *spClassName, const char *spCaption,
                    DWORD dwStyle, DWORD dwExStyle, LINT id,
                    int x, int y, int w, int h, HWND hParent, DWORD dwAddData)
{
    MgClass *c = find_class(spClassName);
    struct MgWindow *win;
    HWND ret;
    if (!c)
        return HWND_INVALID;
    win = (struct MgWindow *)calloc(1, sizeof(*win));
    if (!win)
        return HWND_INVALID;
    win->magic = MG_WINDOW_MAGIC;
    win->proc = c->proc;
    win->style = dwStyle ? dwStyle : c->style;
    win->exstyle = dwExStyle ? dwExStyle : c->exstyle;
    win->bkcolor = c->bkcolor ? c->bkcolor : PIXEL_lightwhite;
    win->cursor = c->cursor;
    if (!win->cursor)
        win->cursor = GetSystemCursor(IDC_ARROW);
    win->parent = hParent;
    win->x = x; win->y = y;
    win->w = w > 0 ? w : 1; win->h = h > 0 ? h : 1;
    win->adddata = dwAddData;
    win->ctrl_id = (int)id;
    if (spCaption)
        snprintf(win->text, sizeof(win->text), "%s", spCaption);
    win->update_rect.left = 0; win->update_rect.top = 0;
    win->update_rect.right = win->w; win->update_rect.bottom = win->h;

    win->next = g_windows;
    g_windows = win;
    /* Backbuffer is allocated lazily on first paint/GetDC, and only the
       visible (not child-covered) region is erased then. */
    ret = realize_window(win);
    if (ret == HWND_INVALID) {
        win->dead = 1;
        win->magic = 0;
        return HWND_INVALID;
    }
    if (spCaption && g_dpy) {
        XStoreName(g_dpy, win->xwin, spCaption);
        XFlush(g_dpy);
    }
    if (win->proc)
        win->proc(ret, MSG_CREATE, 0, 0);
    return ret;
}

void DestroyAllControls(HWND hWnd)
{
    for (;;) {
        MgWindow *found = NULL;
        MgWindow *c;
        for (c = g_windows; c; c = c->next) {
            if (c->parent == hWnd && !c->dead) {
                found = c;
                break;
            }
        }
        if (!found)
            break;
        DestroyWindow(found->handle);
    }
}

BOOL GetCursorPos(POINT *pt)
{
    Window root_ret, child_ret;
    int root_x = 0, root_y = 0, win_x = 0, win_y = 0;
    unsigned int mask = 0;
    if (!pt || !g_dpy)
        return FALSE;
    XQueryPointer(g_dpy, g_root, &root_ret, &child_ret,
                  &root_x, &root_y, &win_x, &win_y, &mask);
    pt->x = root_x;
    pt->y = root_y;
    return TRUE;
}

HWND GetMainWindowHandle(HWND hWnd)
{
    return g_main_window ? g_main_window : hWnd;
}

HWND CreateWindow(const char *spClassName, const char *spCaption,
                  DWORD dwStyle, LINT id,
                  int x, int y, int w, int h, HWND hParent, DWORD dwAddData)
{
    return CreateWindowEx(spClassName, spCaption, dwStyle, 0, id,
                          x, y, w, h, hParent, dwAddData);
}

HWND CreateMainWindow(PMAINWINCREATE pCreateInfo)
{
    struct MgWindow *win;
    HWND ret;
    if (!pCreateInfo)
        return HWND_INVALID;
    win = (struct MgWindow *)calloc(1, sizeof(*win));
    if (!win)
        return HWND_INVALID;
    win->magic = MG_WINDOW_MAGIC;
    win->proc = pCreateInfo->MainWindowProc;
    win->style = pCreateInfo->dwStyle;
    win->exstyle = pCreateInfo->dwExStyle;
    win->bkcolor = pCreateInfo->iBkColor ? pCreateInfo->iBkColor : PIXEL_lightwhite;
    win->cursor = pCreateInfo->hCursor ? pCreateInfo->hCursor : GetSystemCursor(IDC_ARROW);
    win->parent = pCreateInfo->hHosting;
    win->x = pCreateInfo->lx;
    win->y = pCreateInfo->ty;
    win->w = pCreateInfo->rx - pCreateInfo->lx;
    win->h = pCreateInfo->by - pCreateInfo->ty;
    if (win->w <= 0) win->w = 1;
    if (win->h <= 0) win->h = 1;
    win->adddata = pCreateInfo->dwAddData;
    if (pCreateInfo->spCaption)
        snprintf(win->text, sizeof(win->text), "%s", pCreateInfo->spCaption);
    win->update_rect.left = 0; win->update_rect.top = 0;
    win->update_rect.right = win->w; win->update_rect.bottom = win->h;

    win->next = g_windows;
    g_windows = win;
    /* Backbuffer is allocated lazily on first paint/GetDC, and only the
       visible (not child-covered) region is erased then. */
    ret = realize_window(win);
    if (ret == HWND_INVALID) {
        win->dead = 1;
        win->magic = 0;
        return HWND_INVALID;
    }
    if (pCreateInfo->spCaption && g_dpy) {
        XStoreName(g_dpy, win->xwin, pCreateInfo->spCaption);
        XFlush(g_dpy);
    }
    if (win->proc)
        win->proc(ret, MSG_CREATE, 0, 0);
    g_main_window = ret;
    return ret;
}

static void destroy_one(struct MgWindow *w)
{
    HWND h = w->handle;
    MgWindow *c, *next;
    if (!w || w->dead)
        return;
    /* destroy children first */
    for (c = g_windows; c; c = next) {
        next = c->next;
        if (c->parent == h && !c->dead)
            destroy_one(c);
    }
    if (w->proc)
        w->proc(h, MSG_DESTROY, 0, 0);
    if (g_dpy && w->xwin)
        XDestroyWindow(g_dpy, w->xwin);
    if (g_capture == h) {
        g_capture = 0;
        if (g_dpy) XUngrabPointer(g_dpy, CurrentTime);
    }
    if (g_focus == h)
        g_focus = 0;
    if (g_active == h)
        g_active = 0;
    free(w->blit_buf);
    w->blit_buf = NULL;
    w->blit_cap = 0;
    mg_shm_destroy_backbuf(w);
    if (w->backbuf) {
        free(w->backbuf);
        w->backbuf = NULL;
    }
    w->backbuf_cap = 0;
    w->dead = 1;
    w->magic = 0;
    /* unlink from global list */
    {
        MgWindow **pp = &g_windows;
        while (*pp) {
            if (*pp == w) {
                *pp = w->next;
                break;
            }
            pp = &(*pp)->next;
        }
    }
    /* keep the struct allocated: queued messages may still point at it. */
}

BOOL DestroyWindow(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w)
        return FALSE;
    destroy_one(w);
    return TRUE;
}

BOOL DestroyMainWindow(HWND hWnd)
{
    return DestroyWindow(hWnd);
}

BOOL GetWindowText(HWND hWnd, char *buf, int len)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !buf || len <= 0)
        return FALSE;
    snprintf(buf, (size_t)len, "%s", w->text);
    return TRUE;
}

BOOL SetWindowText(HWND hWnd, const char *text)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !text)
        return FALSE;
    snprintf(w->text, sizeof(w->text), "%s", text);
    if (g_dpy && w->xwin && (!w->parent || w->parent == HWND_DESKTOP)) {
        XStoreName(g_dpy, w->xwin, w->text);
        XFlush(g_dpy);
    }
    InvalidateRect(hWnd, NULL, FALSE);
    return TRUE;
}

HWND GetParent(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    return w ? w->parent : HWND_NULL;
}

void SetNotificationCallback(HWND hWnd, void (*callback)(HWND, LINT, int, DWORD))
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (w)
        w->notify_cb = callback;
}

int GetGDCapability(HDC hdc, int cap)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    if (!dc || dc->magic != MG_DC_MAGIC)
        return 0;
    if (cap == GDCAP_HPIXEL)
        return dc->width;
    if (cap == GDCAP_VPIXEL)
        return dc->height;
    if (cap == GDCAP_DPI_DEFAULT || cap == GDCAP_DPI_MINIMAL)
        return GDCAP_DPI_DEFAULT;
    return 0;
}

BOOL MessageBeep(UINT type)
{
    Display *dpy = mg_display();
    (void)type;
    if (dpy) {
        XBell(dpy, 0);
        XFlush(dpy);
    }
    return TRUE;
}

BOOL MessageBox(HWND hWnd, const char *text, const char *caption, UINT type)
{
    (void)hWnd; (void)type;
    fprintf(stderr, "HBD message [%s]: %s\n", caption ? caption : "", text ? text : "");
    fflush(stderr);
    return TRUE;
}

void MainWindowThreadCleanup(HWND hWnd)
{
    DestroyWindow(hWnd);
}

/* ---------------------------------------------------------------------- */
/* window state / geometry                                                */
/* ---------------------------------------------------------------------- */
BOOL ShowWindow(HWND hWnd, int iCmdShow)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !g_dpy)
        return FALSE;
    if (iCmdShow == SW_HIDE) {
        XUnmapWindow(g_dpy, w->xwin);
        w->mapped = 0;
        w->style &= ~WS_VISIBLE;
    } else {
        XMapWindow(g_dpy, w->xwin);
        w->mapped = 1;
        w->style |= WS_VISIBLE;
    }
    XFlush(g_dpy);
    if (w->proc)
        w->proc(hWnd, MSG_SHOWWINDOW, (WPARAM)iCmdShow, 0);
    if (w->mapped)
        mg_mark_invalid(hWnd, NULL, TRUE);
    return TRUE;
}

BOOL UpdateWindow(HWND hWnd, BOOL bUpdate)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w)
        return FALSE;
    (void)bUpdate;
    if (w->has_update)
        mg_send_paint(w);
    else if (w->mapped)
        mg_flush_window(w);
    return TRUE;
}

BOOL InvalidateRect(HWND hWnd, const RECT *rc, BOOL bEraseBkgnd)
{
    if (!mg_find_window(hWnd))
        return FALSE;
    mg_mark_invalid(hWnd, rc, bEraseBkgnd);
    return TRUE;
}

BOOL GetUpdateRect(HWND hWnd, RECT *rc)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !rc)
        return FALSE;
    if (w->has_update) {
        *rc = w->update_rect;
        return TRUE;
    }
    rc->left = rc->top = 0;
    rc->right = w->w;
    rc->bottom = w->h;
    return FALSE;
}

BOOL MoveWindow(HWND hWnd, int x, int y, int w, int h, BOOL bRepaint)
{
    struct MgWindow *win = mg_find_window(hWnd);
    RECT rc;
    if (!win)
        return FALSE;
    rc.left = x; rc.top = y; rc.right = x + w; rc.bottom = y + h;
    if (win->proc)
        win->proc(hWnd, MSG_SIZECHANGING, 0, (LPARAM)&rc);
    x = rc.left; y = rc.top;
    w = RECTW(rc); h = RECTH(rc);
    if (w <= 0) w = 1;
    if (h <= 0) h = 1;
    win->x = x; win->y = y;
    win->w = w; win->h = h;
    if (g_dpy && win->xwin) {
        XMoveResizeWindow(g_dpy, win->xwin, x, y, (unsigned)w, (unsigned)h);
        XFlush(g_dpy);
    }
    mg_ensure_backbuf(win);
    mg_update_paint_dc(win);
    if (win->backbuf) {
        RECT cr = { 0, 0, w, h };
        clear_rect(win, &cr, win->bkcolor);
    }
    if (bRepaint)
        mg_mark_invalid(hWnd, NULL, TRUE);
    return TRUE;
}

BOOL GetClientRect(HWND hWnd, RECT *rc)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !rc)
        return FALSE;
    rc->left = 0; rc->top = 0;
    rc->right = w->w; rc->bottom = w->h;
    return TRUE;
}

BOOL GetWindowRect(HWND hWnd, RECT *rc)
{
    struct MgWindow *w = mg_find_window(hWnd);
    int x = 0, y = 0;
    if (!w || !rc)
        return FALSE;
    if (g_dpy && w->xwin) {
        Window child;
        XTranslateCoordinates(g_dpy, w->xwin, g_root, 0, 0, &x, &y, &child);
    } else {
        x = w->x; y = w->y;
    }
    rc->left = x; rc->top = y;
    rc->right = x + w->w; rc->bottom = y + w->h;
    return TRUE;
}

RECT GetScreenRect(void)
{
    RECT rc = { 0, 0, 0, 0 };
    Display *dpy = mg_display();
    if (dpy) {
        rc.right = g_sw;
        rc.bottom = g_sh;
    }
    return rc;
}

void ClientToScreen(HWND hWnd, int *x, int *y)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !x || !y || !g_dpy)
        return;
    {
        Window child;
        int rx = 0, ry = 0;
        XTranslateCoordinates(g_dpy, w->xwin, g_root, *x, *y, &rx, &ry, &child);
        *x = rx; *y = ry;
    }
}

void ScreenToClient(HWND hWnd, int *x, int *y)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w || !x || !y || !g_dpy)
        return;
    {
        Window child;
        int cx = 0, cy = 0;
        XTranslateCoordinates(g_dpy, g_root, w->xwin, *x, *y, &cx, &cy, &child);
        *x = cx; *y = cy;
    }
}

BOOL IsWindowVisible(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    return w && w->mapped && (w->style & WS_VISIBLE) != 0;
}

BOOL IsRectEmpty(const RECT *rc)
{
    return !rc || rc->right <= rc->left || rc->bottom <= rc->top;
}

DWORD SetWindowAdditionalData(HWND hWnd, DWORD data)
{
    struct MgWindow *w = mg_find_window(hWnd);
    DWORD old;
    if (!w) return 0;
    old = w->adddata;
    w->adddata = data;
    return old;
}

DWORD GetWindowAdditionalData(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    return w ? w->adddata : 0;
}

DWORD SetWindowAdditionalData2(HWND hWnd, DWORD data)
{
    struct MgWindow *w = mg_find_window(hWnd);
    DWORD old;
    if (!w) return 0;
    old = w->adddata2;
    w->adddata2 = data;
    return old;
}

DWORD GetWindowAdditionalData2(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    return w ? w->adddata2 : 0;
}

DWORD GetWindowStyle(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    return w ? w->style : 0;
}

DWORD GetWindowExStyle(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    return w ? w->exstyle : 0;
}

void IncludeWindowStyle(HWND hWnd, DWORD style)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (w) w->style |= style;
}

void ExcludeWindowStyle(HWND hWnd, DWORD style)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (w) w->style &= ~style;
}

void IncludeWindowExStyle(HWND hWnd, DWORD style)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (w) w->exstyle |= style;
}

void ExcludeWindowExStyle(HWND hWnd, DWORD style)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (w) w->exstyle &= ~style;
}

/* ---------------------------------------------------------------------- */
/* focus / capture                                                        */
/* ---------------------------------------------------------------------- */
HWND GetActiveWindow(void)
{
    return g_active;
}

HWND SetActiveWindow(HWND hWnd)
{
    HWND old = g_active;
    g_active = hWnd;
    return old;
}

HWND GetFocus(void)
{
    return g_focus;
}

HWND SetFocus(HWND hWnd)
{
    HWND old = g_focus;
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w)
        return old;
    if (old == hWnd)
        return old;
    if (old && mg_find_window(old)) {
        enqueue_msg(old, MSG_KILLFOCUS, 0, 0);
    }
    g_focus = hWnd;
    if (g_dpy && w->xwin) {
        if (!(w->style & WS_CHILD) || w->parent == HWND_DESKTOP)
            XSetInputFocus(g_dpy, w->xwin, RevertToParent, CurrentTime);
        XFlush(g_dpy);
    }
    enqueue_msg(hWnd, MSG_SETFOCUS, 0, 0);
    return old;
}

HWND GetFocusChild(HWND hParent)
{
    struct MgWindow *w;
    HWND cur = g_focus;
    if (!cur)
        return 0;
    if (!hParent || hParent == HWND_DESKTOP)
        return g_focus;
    while (cur && cur != HWND_DESKTOP) {
        if (cur == hParent)
            return g_focus;
        w = mg_find_window(cur);
        if (!w)
            break;
        cur = w->parent;
    }
    return 0;
}

HWND GetCapture(void)
{
    return g_capture ? g_capture : HWND_NULL;
}

HWND SetCapture(HWND hWnd)
{
    HWND old = g_capture;
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w)
        return old;
    g_capture = hWnd;
    if (g_dpy && w->xwin) {
        XGrabPointer(g_dpy, w->xwin, True,
                     ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                     GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
        XFlush(g_dpy);
    }
    return old;
}

void ReleaseCapture(void)
{
    g_capture = 0;
    if (g_dpy) {
        XUngrabPointer(g_dpy, CurrentTime);
        XFlush(g_dpy);
    }
}