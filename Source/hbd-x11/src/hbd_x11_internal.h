#ifndef MG_X11_INTERNAL_H
#define MG_X11_INTERNAL_H

#include <HBDX11.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/extensions/XShm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MG_WINDOW_MAGIC 0x4d47574eu
#define MG_DC_MAGIC     0x4d474443u
#define MG_CURSOR_MAGIC 0x4d474352u

typedef struct MgTimer {
    LINT id;
    unsigned int ms;
    uint64_t due_ms;
    int active;
} MgTimer;

typedef struct MgClass {
    char name[64];
    WNDPROC proc;
    DWORD style;
    DWORD exstyle;
    gal_pixel bkcolor;
    HCURSOR cursor;
} MgClass;

struct MgDC {
    uint32_t magic;
    int kind;              /* 1: window backbuffer, 2: memory DC (external), 3: owned memory */
    uint32_t *pixels;
    int width, height, stride; /* stride in uint32_t pixels */
    gal_pixel brush;
    gal_pixel text_color;
    gal_pixel bk_color;
    int bk_mode;
    int owns_pixels;
    HWND hwnd;
};

struct MgCursor {
    uint32_t magic;
    int id;
    Cursor xcursor;
};

typedef struct MgMenu {
    struct MgMenuItem *items;
    int count, cap;
    char title[128];
} MgMenu;

typedef struct MgMenuItem {
    char *text;
    UINT id;
    UINT state;
    int separator;
} MgMenuItem;

typedef struct MgWindow {
    uint32_t magic;
    struct MgWindow *next;
    Window xwin;
    HWND handle;
    HWND parent;
    WNDPROC proc;
    DWORD style;
    DWORD exstyle;
    DWORD adddata;
    DWORD adddata2;
    int ctrl_id;
    char text[1024];
    void (*notify_cb)(HWND, LINT, int, DWORD);
    gal_pixel bkcolor;
    HCURSOR cursor;
    int x, y, w, h;
    int mapped;
    int dead;
    int in_paint;
    int has_update;
    int paint_queued;
    int erase_pending;
    RECT update_rect;
    uint32_t *backbuf;
    size_t backbuf_cap;
    uint32_t *blit_buf;
    size_t blit_cap;
    int backbuf_is_shm;
    XImage *shm_img;
    XShmSegmentInfo shm_info;
    int shm_attached;
    int paint_flushed;
    int opaque_hint_valid;
    RECT opaque_hint_rect;
    struct MgDC *paint_dc;
    MgTimer *timers;
    int n_timers;
    int cap_timers;
} MgWindow;

/* mg_window.c */
Display *mg_display(void);
struct MgWindow *mg_find_window(HWND hWnd);
void mg_queue_push(const MSG *msg);
BOOL mg_queue_pop(MSG *out, HWND filter, BOOL remove);
uint64_t mg_now_ms(void);
void mg_queue_paint(HWND hWnd);
void mg_mark_invalid(HWND hWnd, const RECT *rc, BOOL erase);
void mg_send_paint(struct MgWindow *w);
void mg_flush_window(struct MgWindow *w);
void mg_flush_window_rect(struct MgWindow *w, int x, int y1, int w1, int h1);
void mg_ensure_backbuf(struct MgWindow *w);
int mg_window_visible_rects(struct MgWindow *w, const RECT *area, RECT *out, int maxOut);
void mg_clear_window_visible(struct MgWindow *w, const RECT *area, gal_pixel color);
void mg_update_paint_dc(struct MgWindow *w);
uint32_t mg_to_argb(gal_pixel p);
gal_pixel mg_from_argb(uint32_t p);
int mg_event_pending(void);
void mg_pump_events(int block);

/* mg_gdi.c */
uint32_t mg_pixel_to_x11_pixel(Display *dpy, uint32_t argb);
void mg_blit_window(struct MgWindow *w);
void mg_blit_window_rect(struct MgWindow *w, const RECT *area);
int mg_shm_ensure_backbuf(struct MgWindow *w);
void mg_shm_destroy_backbuf(struct MgWindow *w);

/* mg_misc.c */
const char *mg_get_etc(const char *section, const char *key, char *buf, size_t len);

#endif