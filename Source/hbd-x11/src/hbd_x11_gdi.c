#include "hbd_x11_internal.h"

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

void mg_blit_window(struct MgWindow *w)
{
    Display *dpy = mg_display();
    uint32_t *buf;
    XImage *img;
    Visual *vis;
    int depth;
    int fast_format;
    size_t n;
    int opaque;
    uint32_t bg = (uint32_t)w->bkcolor;
    int bg_r = (int)((bg >> 16) & 0xff), bg_g = (int)((bg >> 8) & 0xff), bg_b = (int)(bg & 0xff);
    if (!dpy || !w || w->dead || !w->xwin || !w->backbuf || w->w <= 0 || w->h <= 0)
        return;

    vis = DefaultVisual(dpy, DefaultScreen(dpy));
    depth = DefaultDepth(dpy, DefaultScreen(dpy));
    fast_format = (depth == 24 || depth == 32) && ImageByteOrder(dpy) == LSBFirst &&
                  vis->red_mask == 0xff0000 && vis->green_mask == 0xff00 && vis->blue_mask == 0xff;
    n = (size_t)w->w * (size_t)w->h;

    if (fast_format) {
        opaque = 1;
        for (size_t i = 0; i < n; i++) {
            if ((w->backbuf[i] >> 24) != 0xff) {
                opaque = 0;
                break;
            }
        }
        if (opaque) {
            /* backbuf is already B,G,R,X in memory for little-endian ARGB32; send it directly */
            img = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, (char *)w->backbuf,
                               (unsigned)w->w, (unsigned)w->h, 32, w->w * 4);
            if (!img)
                return;
            XPutImage(dpy, w->xwin, DefaultGC(dpy, DefaultScreen(dpy)), img,
                      0, 0, 0, 0, (unsigned)w->w, (unsigned)w->h);
            img->data = NULL;
            XDestroyImage(img);
            return;
        }
    }

    /* Reuse a per-window conversion buffer instead of malloc/free on every frame. */
    if (n > w->blit_cap) {
        uint32_t *nb = (uint32_t *)realloc(w->blit_buf, n * sizeof(uint32_t));
        if (!nb)
            return;
        w->blit_buf = nb;
        w->blit_cap = n;
    }
    buf = w->blit_buf;
    if (!buf)
        return;
    for (int y = 0; y < w->h; y++) {
        const uint32_t *src = w->backbuf + (size_t)y * (size_t)w->w;
        uint32_t *dst = buf + (size_t)y * (size_t)w->w;
        for (int x = 0; x < w->w; x++) {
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
    img = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, (char *)buf,
                       (unsigned)w->w, (unsigned)w->h, 32, w->w * 4);
    if (!img)
        return;
    XPutImage(dpy, w->xwin, DefaultGC(dpy, DefaultScreen(dpy)), img,
              0, 0, 0, 0, (unsigned)w->w, (unsigned)w->h);
    img->data = NULL;
    XDestroyImage(img);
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