#include "hbd_x11_internal.h"
#include <dlfcn.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif
#if defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

/* ---------------------------------------------------------------------- */
/* Optional MIT-SHM transport (libXext loaded lazily)                     */
/* ---------------------------------------------------------------------- */
typedef Bool (*PFN_XShmQueryExtension)(Display *);
typedef XImage *(*PFN_XShmCreateImage)(Display *, Visual *, unsigned int, int, char *, XShmSegmentInfo *, unsigned int, unsigned int);
typedef Bool (*PFN_XShmAttach)(Display *, XShmSegmentInfo *);
typedef Bool (*PFN_XShmDetach)(Display *, XShmSegmentInfo *);
typedef Bool (*PFN_XShmPutImage)(Display *, Drawable, GC, XImage *, int, int, int, int, unsigned int, unsigned int, Bool);

static void *g_xext_handle;
static PFN_XShmQueryExtension g_shm_query;
static PFN_XShmCreateImage g_shm_create_image;
static PFN_XShmAttach g_shm_attach;
static PFN_XShmDetach g_shm_detach;
static PFN_XShmPutImage g_shm_put_image;
static int g_shm_probed;
static int g_shm_ok;

static void mg_shm_probe(Display *dpy)
{
    if (g_shm_probed)
        return;
    g_shm_probed = 1;
    g_xext_handle = dlopen("libXext.so.6", RTLD_LAZY | RTLD_LOCAL);
    if (!g_xext_handle)
        g_xext_handle = dlopen("libXext.so", RTLD_LAZY | RTLD_LOCAL);
    if (!g_xext_handle)
        return;
    g_shm_query = (PFN_XShmQueryExtension)(void *)dlsym(g_xext_handle, "XShmQueryExtension");
    g_shm_create_image = (PFN_XShmCreateImage)(void *)dlsym(g_xext_handle, "XShmCreateImage");
    g_shm_attach = (PFN_XShmAttach)(void *)dlsym(g_xext_handle, "XShmAttach");
    g_shm_detach = (PFN_XShmDetach)(void *)dlsym(g_xext_handle, "XShmDetach");
    g_shm_put_image = (PFN_XShmPutImage)(void *)dlsym(g_xext_handle, "XShmPutImage");
    if (!g_shm_query || !g_shm_create_image || !g_shm_attach || !g_shm_detach || !g_shm_put_image)
        return;
    if (dpy && g_shm_query(dpy))
        g_shm_ok = 1;
}

static int mg_shm_format_ok(Display *dpy)
{
    Visual *vis = DefaultVisual(dpy, DefaultScreen(dpy));
    int depth = DefaultDepth(dpy, DefaultScreen(dpy));
    return (depth == 24 || depth == 32) && ImageByteOrder(dpy) == LSBFirst &&
           vis->red_mask == 0xff0000 && vis->green_mask == 0xff00 && vis->blue_mask == 0xff;
}

void mg_shm_destroy_backbuf(struct MgWindow *w)
{
    if (!w || (!w->backbuf_is_shm && !w->shm_img))
        return;
    if (w->shm_img) {
        Display *dpy = mg_display();
        if (w->shm_attached && dpy && g_shm_detach)
            g_shm_detach(dpy, &w->shm_info);
        w->shm_attached = 0;
        w->shm_img->data = NULL;
        XDestroyImage(w->shm_img);
        w->shm_img = NULL;
    }
    if (w->shm_info.shmaddr && w->shm_info.shmaddr != (char *)-1)
        shmdt(w->shm_info.shmaddr);
    memset(&w->shm_info, 0, sizeof(w->shm_info));
    if (w->backbuf_is_shm) {
        w->backbuf = NULL;
        w->backbuf_cap = 0;
    }
    w->backbuf_is_shm = 0;
}

int mg_shm_ensure_backbuf(struct MgWindow *w)
{
    Display *dpy;
    Visual *vis;
    int depth;
    XImage *img;
    size_t bytes;
    int shmid;
    char *addr;
    if (!w || w->w <= 0 || w->h <= 0)
        return 0;
    dpy = mg_display();
    if (!dpy || !w->xwin) {
        if (w->backbuf_is_shm)
            mg_shm_destroy_backbuf(w);
        return 0;
    }
    mg_shm_probe(dpy);
    if (!g_shm_ok || !mg_shm_format_ok(dpy)) {
        if (w->backbuf_is_shm)
            mg_shm_destroy_backbuf(w);
        return 0;
    }
    if (w->backbuf_is_shm && w->shm_img && w->shm_attached && w->backbuf &&
        (int)w->shm_img->width == w->w && (int)w->shm_img->height == w->h &&
        w->shm_info.shmaddr == (char *)w->backbuf)
        return 1;
    if (w->backbuf_is_shm) {
        mg_shm_destroy_backbuf(w);
    } else if (w->backbuf) {
        free(w->backbuf);
        w->backbuf = NULL;
        w->backbuf_cap = 0;
    }
    memset(&w->shm_info, 0, sizeof(w->shm_info));
    vis = DefaultVisual(dpy, DefaultScreen(dpy));
    depth = DefaultDepth(dpy, DefaultScreen(dpy));
    /* XShmCreateImage keeps the XShmSegmentInfo pointer in image->obdata, so it
       must live in the window (not on this stack) for XShmPutImage to use it. */
    img = g_shm_create_image(dpy, vis, (unsigned)depth, ZPixmap, NULL, &w->shm_info, (unsigned)w->w, (unsigned)w->h);
    if (!img)
        return 0;
    bytes = (size_t)img->bytes_per_line * (size_t)img->height;
    shmid = shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
    if (shmid < 0) {
        XDestroyImage(img);
        return 0;
    }
    addr = (char *)shmat(shmid, NULL, 0);
    if (addr == (char *)-1) {
        shmctl(shmid, IPC_RMID, NULL);
        XDestroyImage(img);
        return 0;
    }
    w->shm_info.shmid = shmid;
    w->shm_info.shmaddr = addr;
    w->shm_info.readOnly = False;
    img->data = addr;
    if (!g_shm_attach(dpy, &w->shm_info)) {
        shmdt(addr);
        shmctl(shmid, IPC_RMID, NULL);
        img->data = NULL;
        XDestroyImage(img);
        memset(&w->shm_info, 0, sizeof(w->shm_info));
        return 0;
    }
    /* The segment stays alive while attached; the X server owns the last ref. */
    shmctl(shmid, IPC_RMID, NULL);
    w->shm_img = img;
    w->shm_attached = 1;
    w->backbuf_is_shm = 1;
    w->backbuf = (uint32_t *)addr;
    w->backbuf_cap = bytes / sizeof(uint32_t);
    return 1;
}

/* Convert an ARGB32 pixel to the X11 TrueColor pixel value. */
uint32_t mg_pixel_to_x11_pixel(Display *dpy, uint32_t argb)
{
    Visual *vis = DefaultVisual(dpy, DefaultScreen(dpy));
    unsigned long r = (argb >> 16) & 0xff;
    unsigned long g = (argb >> 8) & 0xff;
    unsigned long b = argb & 0xff;
    unsigned long rm = vis->red_mask;
    unsigned long gm = vis->green_mask;
    unsigned long bm = vis->blue_mask;
    unsigned long rshift = 0, gshift = 0, bshift = 0;
    unsigned long rmax, gmax, bmax;
    while (((rm >> rshift) & 1) == 0 && rshift < 32) rshift++;
    while (((gm >> gshift) & 1) == 0 && gshift < 32) gshift++;
    while (((bm >> bshift) & 1) == 0 && bshift < 32) bshift++;
    rmax = rm >> rshift;
    gmax = gm >> gshift;
    bmax = bm >> bshift;
    if (!rm || !gm || !bm)
        return (uint32_t)(r << 16 | g << 8 | b);
    return (uint32_t)(((r * rmax / 255) << rshift) |
                      ((g * gmax / 255) << gshift) |
                      ((b * bmax / 255) << bshift));
}

#if defined(__x86_64__) || defined(__i386__)
__attribute__((target("avx2")))
static int mg_rect_is_opaque_avx2(const uint32_t *base, int stride, int rx, int ry, int rw, int rh)
{
    const __m256i full = _mm256_set1_epi32((int)0xff000000u);
    __m256i a0 = full, a1 = full, a2 = full, a3 = full;
    for (int y = 0; y < rh; y++) {
        const uint32_t *row = base + (size_t)(ry + y) * (size_t)stride + rx;
        int x = 0;
        for (; x + 32 <= rw; x += 32) {
            a0 = _mm256_and_si256(a0, _mm256_loadu_si256((const __m256i *)(const void *)(row + x)));
            a1 = _mm256_and_si256(a1, _mm256_loadu_si256((const __m256i *)(const void *)(row + x + 8)));
            a2 = _mm256_and_si256(a2, _mm256_loadu_si256((const __m256i *)(const void *)(row + x + 16)));
            a3 = _mm256_and_si256(a3, _mm256_loadu_si256((const __m256i *)(const void *)(row + x + 24)));
        }
        for (; x + 8 <= rw; x += 8)
            a0 = _mm256_and_si256(a0, _mm256_loadu_si256((const __m256i *)(const void *)(row + x)));
        for (; x < rw; x++) {
            if ((row[x] >> 24) != 0xff)
                return 0;
        }
    }
    __m256i acc = _mm256_and_si256(_mm256_and_si256(a0, a1), _mm256_and_si256(a2, a3));
    uint32_t lanes[8];
    _mm256_storeu_si256((__m256i *)(void *)lanes, acc);
    uint32_t all = lanes[0] & lanes[1] & lanes[2] & lanes[3] & lanes[4] & lanes[5] & lanes[6] & lanes[7];
    return (all & 0xff000000u) == 0xff000000u;
}
#endif

/* Check whether every pixel in the rect has an opaque alpha byte. */
static int mg_rect_is_opaque(const uint32_t *base, int stride, int rx, int ry, int rw, int rh)
{
#if defined(__x86_64__) || defined(__i386__)
    static int haveAVX2 = -1;
    if (haveAVX2 < 0) {
        __builtin_cpu_init();
        haveAVX2 = __builtin_cpu_supports("avx2") ? 1 : 0;
    }
    if (haveAVX2)
        return mg_rect_is_opaque_avx2(base, stride, rx, ry, rw, rh);
#endif
#if defined(__SSE2__)
    const __m128i full = _mm_set1_epi32((int)0xff000000u);
    __m128i a0 = full, a1 = full, a2 = full, a3 = full;
    for (int y = 0; y < rh; y++) {
        const uint32_t *row = base + (size_t)(ry + y) * (size_t)stride + rx;
        int x = 0;
        for (; x + 16 <= rw; x += 16) {
            a0 = _mm_and_si128(a0, _mm_loadu_si128((const __m128i *)(const void *)(row + x)));
            a1 = _mm_and_si128(a1, _mm_loadu_si128((const __m128i *)(const void *)(row + x + 4)));
            a2 = _mm_and_si128(a2, _mm_loadu_si128((const __m128i *)(const void *)(row + x + 8)));
            a3 = _mm_and_si128(a3, _mm_loadu_si128((const __m128i *)(const void *)(row + x + 12)));
        }
        for (; x + 4 <= rw; x += 4)
            a0 = _mm_and_si128(a0, _mm_loadu_si128((const __m128i *)(const void *)(row + x)));
        for (; x < rw; x++) {
            if ((row[x] >> 24) != 0xff)
                return 0;
        }
    }
    __m128i acc = _mm_and_si128(_mm_and_si128(a0, a1), _mm_and_si128(a2, a3));
    uint32_t lanes[4];
    _mm_storeu_si128((__m128i *)(void *)lanes, acc);
    return ((lanes[0] & lanes[1] & lanes[2] & lanes[3]) & 0xff000000u) == 0xff000000u;
#else
    uint32_t acc = 0xff000000u;
    for (int y = 0; y < rh; y++) {
        const uint32_t *row = base + (size_t)(ry + y) * (size_t)stride + rx;
        for (int x = 0; x < rw; x++)
            acc &= row[x];
    }
    return (acc & 0xff000000u) == 0xff000000u;
#endif
}

static int mg_rect_contains(const RECT *outer, const RECT *inner)
{
    return inner->left >= outer->left && inner->top >= outer->top &&
           inner->right <= outer->right && inner->bottom <= outer->bottom;
}

static void mg_blit_rect(struct MgWindow *w, const RECT *rc, Display *dpy, Visual *vis, int depth, int fast_format)
{
    int rx = rc->left, ry = rc->top;
    int rw = rc->right - rc->left, rh = rc->bottom - rc->top;
    size_t n;
    if (rw <= 0 || rh <= 0)
        return;
    n = (size_t)rw * (size_t)rh;
    if (fast_format) {
        int opaque = w->opaque_hint_valid && mg_rect_contains(&w->opaque_hint_rect, rc);
        if (opaque || mg_rect_is_opaque(w->backbuf, w->w, rx, ry, rw, rh)) {
            if (w->backbuf_is_shm && w->shm_img && w->shm_attached) {
                g_shm_put_image(dpy, w->xwin, DefaultGC(dpy, DefaultScreen(dpy)), w->shm_img,
                                rx, ry, rx, ry, (unsigned)rw, (unsigned)rh, False);
                return;
            }
            XImage *img = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, (char *)w->backbuf,
                                       (unsigned)w->w, (unsigned)w->h, 32, w->w * 4);
            if (!img)
                return;
            XPutImage(dpy, w->xwin, DefaultGC(dpy, DefaultScreen(dpy)), img,
                      rx, ry, rx, ry, (unsigned)rw, (unsigned)rh);
            img->data = NULL;
            XDestroyImage(img);
            return;
        }
    }
    if (n > w->blit_cap) {
        uint32_t *nb = (uint32_t *)realloc(w->blit_buf, n * sizeof(uint32_t));
        if (!nb)
            return;
        w->blit_buf = nb;
        w->blit_cap = n;
    }
    if (!w->blit_buf)
        return;
    uint32_t bg = (uint32_t)w->bkcolor;
    int bg_r = (int)((bg >> 16) & 0xff), bg_g = (int)((bg >> 8) & 0xff), bg_b = (int)(bg & 0xff);
    for (int y = 0; y < rh; y++) {
        const uint32_t *src = w->backbuf + (size_t)(ry + y) * (size_t)w->w + rx;
        uint32_t *dst = w->blit_buf + (size_t)y * (size_t)rw;
        for (int x = 0; x < rw; x++) {
            uint32_t p = src[x];
            uint32_t a = (p >> 24) & 0xff;
            uint32_t r = (p >> 16) & 0xff;
            uint32_t g = (p >> 8) & 0xff;
            uint32_t b = p & 0xff;
            if (a < 255) {
                r = (r * a + (uint32_t)bg_r * (255 - a)) / 255;
                g = (g * a + (uint32_t)bg_g * (255 - a)) / 255;
                b = (b * a + (uint32_t)bg_b * (255 - a)) / 255;
            }
            dst[x] = mg_pixel_to_x11_pixel(dpy, 0xff000000u | (r << 16) | (g << 8) | b);
        }
    }
    XImage *img = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, (char *)w->blit_buf,
                               (unsigned)rw, (unsigned)rh, 32, rw * 4);
    if (!img)
        return;
    XPutImage(dpy, w->xwin, DefaultGC(dpy, DefaultScreen(dpy)), img,
              0, 0, rx, ry, (unsigned)rw, (unsigned)rh);
    img->data = NULL;
    XDestroyImage(img);
}

void mg_blit_window_rect(struct MgWindow *w, const RECT *area)
{
    Display *dpy = mg_display();
    Visual *vis;
    int depth;
    int fast_format;
    RECT rects[128];
    int nrect;
    if (!dpy || !w || w->dead || !w->xwin || !w->backbuf || w->w <= 0 || w->h <= 0 || !area)
        return;
    vis = DefaultVisual(dpy, DefaultScreen(dpy));
    depth = DefaultDepth(dpy, DefaultScreen(dpy));
    fast_format = (depth == 24 || depth == 32) && ImageByteOrder(dpy) == LSBFirst &&
                  vis->red_mask == 0xff0000 && vis->green_mask == 0xff00 && vis->blue_mask == 0xff;
    nrect = mg_window_visible_rects(w, area, rects, 128);
    for (int i = 0; i < nrect; i++)
        mg_blit_rect(w, &rects[i], dpy, vis, depth, fast_format);
    w->opaque_hint_valid = 0;
    if (w->backbuf_is_shm && w->shm_img && w->shm_attached)
        XSync(dpy, False);
}

void mg_blit_window(struct MgWindow *w)
{
    RECT area;
    if (!w)
        return;
    if (w->has_update) {
        area = w->update_rect;
    } else {
        area.left = 0; area.top = 0; area.right = w->w; area.bottom = w->h;
    }
    mg_blit_window_rect(w, &area);
}

/* ---------------------------------------------------------------------- */
/* DC                                                                     */
/* ---------------------------------------------------------------------- */
static struct MgDC *window_dc(struct MgWindow *w)
{
    if (!w)
        return NULL;
    mg_ensure_backbuf(w);
    if (!w->paint_dc) {
        w->paint_dc = (struct MgDC *)calloc(1, sizeof(struct MgDC));
        if (!w->paint_dc)
            return NULL;
        w->paint_dc->magic = MG_DC_MAGIC;
        w->paint_dc->kind = 1;
        w->paint_dc->hwnd = w->handle;
        w->paint_dc->brush = PIXEL_lightwhite;
        w->paint_dc->text_color = PIXEL_black;
        w->paint_dc->bk_color = PIXEL_lightwhite;
        w->paint_dc->bk_mode = 1;
    }
    mg_update_paint_dc(w);
    return w->paint_dc;
}

uint32_t *HBDX11GetWindowBackBuffer(HWND hWnd, int *width, int *height, int *stride)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w)
        return NULL;
    w->opaque_hint_valid = 0;
    mg_ensure_backbuf(w);
    if (!w->backbuf || w->w <= 0 || w->h <= 0)
        return NULL;
    if (width)
        *width = w->w;
    if (height)
        *height = w->h;
    if (stride)
        *stride = w->w;
    return w->backbuf;
}

void HBDX11SetWindowBackBufferOpaqueRect(HWND hWnd, int x, int y, int w, int h)
{
    struct MgWindow *win = mg_find_window(hWnd);
    if (!win)
        return;
    if (w <= 0 || h <= 0) {
        win->opaque_hint_valid = 0;
        return;
    }
    win->opaque_hint_rect.left = x;
    win->opaque_hint_rect.top = y;
    win->opaque_hint_rect.right = x + w;
    win->opaque_hint_rect.bottom = y + h;
    win->opaque_hint_valid = 1;
}

HDC BeginPaint(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    if (!w)
        return NULL;
    w->in_paint = 1;
    return window_dc(w);
}

void EndPaint(HWND hWnd, HDC hdc)
{
    struct MgWindow *w = mg_find_window(hWnd);
    (void)hdc;
    if (!w)
        return;
    w->in_paint = 0;
    mg_flush_window(w);
}

HDC GetDC(HWND hWnd)
{
    struct MgWindow *w = mg_find_window(hWnd);
    return window_dc(w);
}

void ReleaseDC(HWND hWnd, HDC hdc)
{
    (void)hWnd; (void)hdc;
}

HDC CreateMemDC(int width, int height)
{
    struct MgDC *dc;
    if (width <= 0) width = 1;
    if (height <= 0) height = 1;
    dc = (struct MgDC *)calloc(1, sizeof(*dc));
    if (!dc)
        return NULL;
    dc->magic = MG_DC_MAGIC;
    dc->kind = 3;
    dc->width = width;
    dc->height = height;
    dc->stride = width;
    dc->pixels = (uint32_t *)calloc((size_t)width * (size_t)height, sizeof(uint32_t));
    if (!dc->pixels) {
        free(dc);
        return NULL;
    }
    dc->owns_pixels = 1;
    dc->brush = PIXEL_black;
    dc->text_color = PIXEL_black;
    dc->bk_color = PIXEL_lightwhite;
    dc->bk_mode = 1;
    return dc;
}

HDC CreateMemDCFromMyBitmap(const MYBITMAP *bmp, const void *palette)
{
    struct MgDC *dc;
    int w, h, pitch;
    (void)palette;
    if (!bmp || bmp->w <= 0 || bmp->h <= 0)
        return NULL;
    w = bmp->w;
    h = bmp->h;
    pitch = bmp->pitch > 0 ? bmp->pitch : w * 4;
    dc = (struct MgDC *)calloc(1, sizeof(*dc));
    if (!dc)
        return NULL;
    dc->magic = MG_DC_MAGIC;
    dc->kind = 2;
    dc->width = w;
    dc->height = h;
    dc->stride = pitch / 4;
    if (dc->stride < w)
        dc->stride = w;
    if (bmp->bits && bmp->depth == 32) {
        dc->pixels = (uint32_t *)bmp->bits;
        dc->owns_pixels = 0;
    } else {
        dc->pixels = (uint32_t *)calloc((size_t)dc->stride * (size_t)h, sizeof(uint32_t));
        if (!dc->pixels) {
            free(dc);
            return NULL;
        }
        dc->owns_pixels = 1;
    }
    dc->brush = PIXEL_black;
    dc->text_color = PIXEL_black;
    dc->bk_color = PIXEL_lightwhite;
    dc->bk_mode = 1;
    return dc;
}

void DeleteMemDC(HDC hdc)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    if (!dc || dc->magic != MG_DC_MAGIC || dc->kind == 1)
        return;
    if (dc->owns_pixels && dc->pixels)
        free(dc->pixels);
    dc->magic = 0;
    free(dc);
}

gal_pixel RGBA2Pixel(HDC hdc, UINT r, UINT g, UINT b, UINT a)
{
    (void)hdc;
    return GAL_RGBA(r, g, b, a);
}

gal_pixel SetBrushColor(HDC hdc, gal_pixel color)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    gal_pixel old;
    if (!dc)
        return 0;
    old = dc->brush;
    dc->brush = color;
    return old;
}

gal_pixel GetBrushColor(HDC hdc)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    return dc ? dc->brush : 0;
}

static inline uint32_t blend_pixel_premul(uint32_t dst, uint32_t src)
{
    uint32_t a = (src >> 24) & 0xff;
    uint32_t sr = (src >> 16) & 0xff, sg = (src >> 8) & 0xff, sb = src & 0xff;
    uint32_t dr = (dst >> 16) & 0xff, dg = (dst >> 8) & 0xff, db = dst & 0xff;
    uint32_t da = (dst >> 24) & 0xff;
    uint32_t ia;
    if (a == 255)
        return src;
    if (a == 0)
        return dst;
    ia = 255 - a;
    dr = sr + (dr * ia) / 255;
    dg = sg + (dg * ia) / 255;
    db = sb + (db * ia) / 255;
    da = a + (da * ia) / 255;
    return (da << 24) | (dr << 16) | (dg << 8) | db;
}

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src)
{
    uint32_t a = (src >> 24) & 0xff;
    uint32_t sr = (src >> 16) & 0xff, sg = (src >> 8) & 0xff, sb = src & 0xff;
    uint32_t dr = (dst >> 16) & 0xff, dg = (dst >> 8) & 0xff, db = dst & 0xff;
    uint32_t da = (dst >> 24) & 0xff;
    if (a == 255)
        return src;
    if (a == 0)
        return dst;
    dr = (sr * a + dr * (255 - a)) / 255;
    dg = (sg * a + dg * (255 - a)) / 255;
    db = (sb * a + db * (255 - a)) / 255;
    da = a + (da * (255 - a)) / 255;
    return (da << 24) | (dr << 16) | (dg << 8) | db;
}

void FillBox(HDC hdc, int x, int y, int w, int h)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    int x0, y0, x1, y1, yy;
    if (!dc || !dc->pixels || !(dc->magic == MG_DC_MAGIC))
        return;
    x0 = x < 0 ? 0 : x;
    y0 = y < 0 ? 0 : y;
    x1 = x + w; if (x1 > dc->width) x1 = dc->width;
    y1 = y + h; if (y1 > dc->height) y1 = dc->height;
    for (yy = y0; yy < y1; yy++) {
        uint32_t *row = dc->pixels + (size_t)yy * (size_t)dc->stride;
        int xx;
        for (xx = x0; xx < x1; xx++)
            row[xx] = blend_pixel(row[xx], (uint32_t)dc->brush);
    }
}

void BitBlt(HDC src_dc, int src_x, int src_y, int w, int h,
            HDC dst_dc, int dst_x, int dst_y, int rop)
{
    struct MgDC *src = (struct MgDC *)src_dc;
    struct MgDC *dst = (struct MgDC *)dst_dc;
    int y;
    (void)rop;
    if (!src || !dst || !src->pixels || !dst->pixels)
        return;
    if (src->magic != MG_DC_MAGIC || dst->magic != MG_DC_MAGIC)
        return;
    if (w <= 0 || h <= 0)
        return;
    for (y = 0; y < h; y++) {
        int sy = src_y + y, dy = dst_y + y;
        int x;
        if (sy < 0 || sy >= src->height || dy < 0 || dy >= dst->height)
            continue;
        for (x = 0; x < w; x++) {
            int sx = src_x + x, dx = dst_x + x;
            uint32_t sp;
            uint32_t *dp;
            if (sx < 0 || sx >= src->width || dx < 0 || dx >= dst->width)
                continue;
            sp = src->pixels[(size_t)sy * (size_t)src->stride + (size_t)sx];
            dp = &dst->pixels[(size_t)dy * (size_t)dst->stride + (size_t)dx];
            /* Cairo ARGB32 backing stores are premultiplied; owned DCs and
             * FillBox use straight alpha. */
            *dp = (src->kind == 2) ? blend_pixel_premul(*dp, sp) : blend_pixel(*dp, sp);
        }
    }
}

void SetTextColor(HDC hdc, gal_pixel color)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    if (dc) dc->text_color = color;
}

void SetBkColor(HDC hdc, gal_pixel color)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    if (dc) dc->bk_color = color;
}

void SetBkMode(HDC hdc, int mode)
{
    struct MgDC *dc = (struct MgDC *)hdc;
    if (dc) dc->bk_mode = mode;
}