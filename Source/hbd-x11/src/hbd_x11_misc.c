#include "hbd_x11_internal.h"
#include <ctype.h>
#include <errno.h>

char ETCFILEPATH[MAX_PATH + 1];

/* ---------------------------------------------------------------------- */
/* cursors                                                                */
/* ---------------------------------------------------------------------- */
static struct MgCursor g_system_cursors[32];
static HCURSOR g_current_cursor;

static unsigned int cursor_shape_for(int id)
{
    switch (id) {
    case IDC_IBEAM:      return XC_xterm;
    case IDC_WAIT:       return XC_watch;
    case IDC_CROSS:      return XC_crosshair;
    case IDC_HAND_POINT: return XC_hand2;
    case IDC_HAND_SELECT:return XC_hand1;
    case IDC_HELP:       return XC_question_arrow;
    case IDC_MOVE:       return XC_fleur;
    case IDC_NODROP:     return XC_pirate;
    case IDC_PENCIL:     return XC_pencil;
    case IDC_ROW:        return XC_sb_v_double_arrow;
    case IDC_COLOMN:     return XC_sb_h_double_arrow;
    case IDC_SIZENESW:   return XC_bottom_left_corner;
    case IDC_SIZENS:     return XC_sb_v_double_arrow;
    case IDC_SIZENWSE:   return XC_top_left_corner;
    case IDC_SIZEWE:     return XC_sb_h_double_arrow;
    case IDC_BUSY:       return XC_watch;
    case IDC_ARROW:
    default:             return XC_left_ptr;
    }
}

HCURSOR GetSystemCursor(int csrid)
{
    struct MgCursor *c;
    Display *dpy;
    if (csrid < 0 || csrid >= 32)
        csrid = IDC_ARROW;
    c = &g_system_cursors[csrid];
    if (c->magic == MG_CURSOR_MAGIC)
        return c;
    memset(c, 0, sizeof(*c));
    c->magic = MG_CURSOR_MAGIC;
    c->id = csrid;
    dpy = mg_display();
    if (dpy)
        c->xcursor = XCreateFontCursor(dpy, cursor_shape_for(csrid));
    return c;
}

HCURSOR LoadCursorFromPNGMem(void *png, size_t size, int hot_x, int hot_y)
{
    /* The X11 port does not decode PNG in the UI hot path; keep a valid arrow
     * cursor so HBD's cursor lifecycle stays intact. */
    (void)png; (void)size; (void)hot_x; (void)hot_y;
    return GetSystemCursor(IDC_ARROW);
}

HCURSOR SetCursor(HCURSOR hCursor)
{
    HCURSOR old = g_current_cursor;
    Display *dpy;
    if (!hCursor)
        return old;
    g_current_cursor = hCursor;
    dpy = mg_display();
    if (!dpy)
        return old;
    {
        HWND active = GetActiveWindow();
        struct MgWindow *w = mg_find_window(active);
        if (w && w->xwin && hCursor->xcursor) {
            XDefineCursor(dpy, w->xwin, hCursor->xcursor);
            XFlush(dpy);
        }
    }
    return old;
}

BOOL DestroyCursor(HCURSOR hCursor)
{
    Display *dpy;
    if (!hCursor || hCursor->magic != MG_CURSOR_MAGIC)
        return FALSE;
    /* System cursors live in a static cache. */
    if (hCursor->id >= 0 && hCursor->id < 32 && &g_system_cursors[hCursor->id] == hCursor)
        return TRUE;
    dpy = mg_display();
    if (dpy && hCursor->xcursor)
        XFreeCursor(dpy, hCursor->xcursor);
    hCursor->magic = 0;
    return TRUE;
}

/* ---------------------------------------------------------------------- */
/* popup menus                                                            */
/* ---------------------------------------------------------------------- */
HMENU CreatePopupMenu(const MENUITEMINFO *mii)
{
    MgMenu *m = (MgMenu *)calloc(1, sizeof(*m));
    if (!m)
        return NULL;
    if (mii && mii->typedata)
        snprintf(m->title, sizeof(m->title), "%s", (const char *)(uintptr_t)mii->typedata);
    return m;
}

BOOL InsertMenuItem(HMENU hMenu, int pos, BOOL add, const MENUITEMINFO *mii)
{
    MgMenu *m = (MgMenu *)hMenu;
    MgMenuItem item;
    (void)add;
    if (!m || !mii)
        return FALSE;
    memset(&item, 0, sizeof(item));
    item.id = mii->id;
    item.state = mii->state;
    item.separator = (mii->type == MFT_SEPARATOR);
    if (!item.separator && mii->typedata)
        item.text = strdup((const char *)(uintptr_t)mii->typedata);
    if (!item.text)
        item.text = strdup("");
    if (m->count == m->cap) {
        int cap = m->cap ? m->cap * 2 : 8;
        MgMenuItem *ni = (MgMenuItem *)realloc(m->items, (size_t)cap * sizeof(*ni));
        if (!ni) {
            free(item.text);
            return FALSE;
        }
        m->items = ni;
        m->cap = cap;
    }
    if (pos < 0 || pos > m->count)
        pos = m->count;
    if (pos < m->count)
        memmove(&m->items[pos + 1], &m->items[pos],
                (size_t)(m->count - pos) * sizeof(*m->items));
    m->items[pos] = item;
    m->count++;
    return TRUE;
}

static void menu_draw(MgMenu *m, Display *dpy, Window xw, GC gc)
{
    int i;
    unsigned int h = (unsigned)(m->count > 0 ? m->count : 1) * 24u;
    int width = 220;
    XSetForeground(dpy, gc, 0xffffff);
    XFillRectangle(dpy, xw, gc, 0, 0, (unsigned)width, h);
    XSetForeground(dpy, gc, 0x000000);
    XDrawRectangle(dpy, xw, gc, 0, 0, (unsigned)(width - 1), h - 1);
    for (i = 0; i < m->count; i++) {
        if (m->items[i].separator) {
            XDrawLine(dpy, xw, gc, 4, i * 24 + 12, width - 4, i * 24 + 12);
        } else {
            XDrawString(dpy, xw, gc, 8, i * 24 + 16, m->items[i].text ? m->items[i].text : "", 
                        (int)strlen(m->items[i].text ? m->items[i].text : ""));
        }
    }
}

UINT TrackPopupMenu(HMENU hMenu, UINT flags, int x, int y, HWND hWnd)
{
    MgMenu *m = (MgMenu *)hMenu;
    Display *dpy = mg_display();
    struct MgWindow *owner;
    Window child;
    int rx = x, ry = y;
    int width = 220;
    int height;
    Window pop;
    GC gc;
    XSetWindowAttributes attrs;
    UINT result = 0;
    int chosen = -1;
    (void)flags;
    if (!m || !dpy || m->count <= 0)
        return 0;
    owner = mg_find_window(hWnd);
    height = m->count * 24;
    if (owner && owner->xwin)
        XTranslateCoordinates(dpy, owner->xwin, RootWindow(dpy, DefaultScreen(dpy)),
                              x, y, &rx, &ry, &child);
    attrs.override_redirect = True;
    attrs.background_pixel = 0xffffff;
    attrs.border_pixel = 0;
    attrs.colormap = DefaultColormap(dpy, DefaultScreen(dpy));
    pop = XCreateWindow(dpy, RootWindow(dpy, DefaultScreen(dpy)), rx, ry,
                        (unsigned)width, (unsigned)height, 1, CopyFromParent,
                        InputOutput, CopyFromParent,
                        CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWColormap,
                        &attrs);
    XSelectInput(dpy, pop, ExposureMask | ButtonPressMask | ButtonReleaseMask |
                 EnterWindowMask | LeaveWindowMask);
    XMapRaised(dpy, pop);
    gc = DefaultGC(dpy, DefaultScreen(dpy));
    XGrabPointer(dpy, pop, True, ButtonPressMask | ButtonReleaseMask,
                 GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
    XFlush(dpy);
    while (1) {
        XEvent ev;
        XNextEvent(dpy, &ev);
        if (ev.type == Expose) {
            menu_draw(m, dpy, pop, gc);
        } else if (ev.type == ButtonPress) {
            chosen = ev.xbutton.y / 24;
            if (chosen < 0 || chosen >= m->count)
                chosen = -1;
        } else if (ev.type == ButtonRelease) {
            int up = ev.xbutton.y / 24;
            if (chosen >= 0 && up == chosen && chosen < m->count &&
                !m->items[chosen].separator &&
                m->items[chosen].state != MFS_GRAYED) {
                result = m->items[chosen].id;
            }
            break;
        }
    }
    XUngrabPointer(dpy, CurrentTime);
    XDestroyWindow(dpy, pop);
    XFlush(dpy);
    if (result && owner && owner->proc)
        owner->proc(hWnd, MSG_COMMAND, (WPARAM)result, 0);
    return result;
}

BOOL DestroyMenu(HMENU hMenu)
{
    MgMenu *m = (MgMenu *)hMenu;
    int i;
    if (!m)
        return FALSE;
    for (i = 0; i < m->count; i++)
        free(m->items[i].text);
    free(m->items);
    free(m);
    return TRUE;
}

BOOL DestroyPopupMenu(HMENU hMenu)
{
    return DestroyMenu(hMenu);
}

/* ---------------------------------------------------------------------- */
/* HBD X11.cfg                                                           */
/* ---------------------------------------------------------------------- */
static char *trim(char *s)
{
    char *e;
    while (*s && isspace((unsigned char)*s))
        s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = '\0';
    return s;
}

int GetValueFromEtcFile(const char *etcfile, const char *section,
                        const char *key, char *value, int len)
{
    FILE *fp;
    char line[1024];
    char cur[128] = "";
    int found = ETC_ERR;
    if (!etcfile || !section || !key || !value || len <= 0)
        return ETC_ERR;
    fp = fopen(etcfile, "r");
    if (!fp)
        return ETC_ERR;
    while (fgets(line, sizeof(line), fp)) {
        char *s = trim(line);
        char *eq;
        if (!*s || *s == '#' || *s == ';' || *s == '/')
            continue;
        if (*s == '[') {
            char *end = strchr(s, ']');
            if (end) {
                *end = '\0';
                snprintf(cur, sizeof(cur), "%s", trim(s + 1));
            }
            continue;
        }
        if (strcmp(cur, section) != 0)
            continue;
        eq = strchr(s, '=');
        if (!eq)
            continue;
        *eq = '\0';
        if (strcmp(trim(s), key) == 0) {
            snprintf(value, (size_t)len, "%s", trim(eq + 1));
            found = ETC_OK;
            break;
        }
    }
    fclose(fp);
    return found;
}

const char *mg_get_etc(const char *section, const char *key, char *buf, size_t len)
{
    static const char *paths[] = {
        NULL, /* ETCFILEPATH */
        "./HBD X11.cfg",
        "/usr/local/etc/HBD X11.cfg",
        "/etc/HBD X11.cfg",
        NULL
    };
    char homepath[MAX_PATH + 64];
    const char *home = getenv("HOME");
    int i;
    if (GetValueFromEtcFile(ETCFILEPATH, section, key, buf, (int)len) == ETC_OK)
        return buf;
    if (home) {
        snprintf(homepath, sizeof(homepath), "%s/.HBD X11.cfg", home);
        if (GetValueFromEtcFile(homepath, section, key, buf, (int)len) == ETC_OK)
            return buf;
    }
    for (i = 1; i < 4; i++) {
        if (GetValueFromEtcFile(paths[i], section, key, buf, (int)len) == ETC_OK)
            return buf;
    }
    return NULL;
}

int GetMgEtcValue(const char *section, const char *key, char *value, int len)
{
    if (!section || !key || !value || len <= 0)
        return -1;
    return mg_get_etc(section, key, value, (size_t)len) ? 0 : -1;
}

int GetMgEtcIntValue(const char *section, const char *key, int *value)
{
    char buf[64];
    char *end;
    long v;
    if (!value)
        return -1;
    if (!mg_get_etc(section, key, buf, sizeof(buf)))
        return -1;
    errno = 0;
    v = strtol(buf, &end, 0);
    if (end == buf)
        return -1;
    *value = (int)v;
    return 0;
}