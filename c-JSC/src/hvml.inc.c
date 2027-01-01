/* HVML element rendering and Canvas 2D software pixel pipeline.
 * Pure C RGBA raster surface shared by HVML snapshots (__hvmlRender) and
 * CanvasRenderingContext2D getImageData. No external libraries required.
 */
typedef struct {
    int w, h;
    unsigned char *px; /* RGBA, 4 bytes per pixel */
    int ops;
    int clip_x0, clip_y0, clip_x1, clip_y1;
    unsigned char *clip_mask; /* 1 byte per pixel: 0 outside clip path, 255 inside */
    int opaque_bg;
    unsigned int bg_rgb;
    int comp; /* Porter-Duff compositing operator, see hv_comp_code */
} HvCanvas;

static void hv_clip_reset(HvCanvas *c) {
    if (!c) return;
    c->clip_x0 = 0; c->clip_y0 = 0; c->clip_x1 = c->w; c->clip_y1 = c->h;
}

static void hv_canvas_init(HvCanvas *c, int w, int h, unsigned int bg, int opaque) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    c->w = w; c->h = h; c->ops = 0; c->opaque_bg = opaque; c->bg_rgb = bg; c->comp = 0;
    hv_clip_reset(c);
    c->px = (unsigned char *)xmalloc((size_t)w * (size_t)h * 4);
    memset(c->px, 0, (size_t)w * (size_t)h * 4);
    c->clip_mask = (unsigned char *)xmalloc((size_t)w * (size_t)h);
    memset(c->clip_mask, 255, (size_t)w * (size_t)h);
    if (opaque) {
        unsigned char r = (unsigned char)((bg >> 16) & 0xff);
        unsigned char g = (unsigned char)((bg >> 8) & 0xff);
        unsigned char b = (unsigned char)(bg & 0xff);
        for (int i = 0; i < w * h; i++) { c->px[i * 4] = r; c->px[i * 4 + 1] = g; c->px[i * 4 + 2] = b; c->px[i * 4 + 3] = 255; }
    }
}

static void hv_canvas_free(HvCanvas *c) {
    if (c && c->px) { free(c->px); c->px = NULL; }
    if (c && c->clip_mask) { free(c->clip_mask); c->clip_mask = NULL; }
}

static int hv_comp_code(const char *s) {
    if (!s) return 0;
    if (!strcmp(s, "source-over")) return 0;
    if (!strcmp(s, "source-in")) return 1;
    if (!strcmp(s, "source-out")) return 2;
    if (!strcmp(s, "source-atop")) return 3;
    if (!strcmp(s, "destination-over")) return 4;
    if (!strcmp(s, "destination-in")) return 5;
    if (!strcmp(s, "destination-out")) return 6;
    if (!strcmp(s, "destination-atop")) return 7;
    if (!strcmp(s, "lighter")) return 8;
    if (!strcmp(s, "copy")) return 9;
    if (!strcmp(s, "xor")) return 10;
    if (!strcmp(s, "multiply")) return 11;
    if (!strcmp(s, "screen")) return 12;
    if (!strcmp(s, "overlay")) return 13;
    if (!strcmp(s, "darken")) return 14;
    if (!strcmp(s, "lighten")) return 15;
    if (!strcmp(s, "color-dodge")) return 16;
    if (!strcmp(s, "color-burn")) return 17;
    if (!strcmp(s, "hard-light")) return 18;
    if (!strcmp(s, "soft-light")) return 19;
    if (!strcmp(s, "difference")) return 20;
    if (!strcmp(s, "exclusion")) return 21;
    if (!strcmp(s, "hue")) return 22;
    if (!strcmp(s, "saturation")) return 23;
    if (!strcmp(s, "color")) return 24;
    if (!strcmp(s, "luminosity")) return 25;
    return 0;
}

static double hv_blend_sep(int op, double cb, double cs) {
    switch (op) {
        case 11: return cb * cs;                                  /* multiply */
        case 12: return cb + cs - cb * cs;                        /* screen */
        case 13: return cb <= 0.5 ? 2.0 * cb * cs : 1.0 - 2.0 * (1.0 - cb) * (1.0 - cs); /* overlay */
        case 14: return cb < cs ? cb : cs;                        /* darken */
        case 15: return cb > cs ? cb : cs;                        /* lighten */
        case 16: if (cb <= 0.0) return 0.0; if (cs >= 1.0) return 1.0; { double r = cb / (1.0 - cs); return r > 1.0 ? 1.0 : r; } /* color-dodge */
        case 17: if (cb >= 1.0) return 1.0; if (cs <= 0.0) return 0.0; { double r = 1.0 - (1.0 - cb) / cs; return r < 0.0 ? 0.0 : r; } /* color-burn */
        case 18: return cs <= 0.5 ? 2.0 * cs * cb : 1.0 - 2.0 * (1.0 - cs) * (1.0 - cb); /* hard-light */
        case 19: { /* soft-light */
            if (cs <= 0.5) return cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb);
            double d = cb <= 0.25 ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : sqrt(cb);
            return cb + (2.0 * cs - 1.0) * (d - cb);
        }
        case 20: return fabs(cb - cs);                            /* difference */
        case 21: return cb + cs - 2.0 * cb * cs;                  /* exclusion */
        default: return cs;
    }
}

static double hv_lum(const double c[3]) { return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]; }
static void hv_clip_color(double c[3]) {
    double l = hv_lum(c);
    double n = c[0], x = c[0];
    for (int i = 1; i < 3; i++) { if (c[i] < n) n = c[i]; if (c[i] > x) x = c[i]; }
    if (n < 0.0 && l - n > 1e-12) for (int i = 0; i < 3; i++) c[i] = l + (c[i] - l) * l / (l - n);
    if (x > 1.0 && x - l > 1e-12) for (int i = 0; i < 3; i++) c[i] = l + (c[i] - l) * (1.0 - l) / (x - l);
}
static void hv_set_lum(const double in[3], double l, double out[3]) {
    double d = l - hv_lum(in);
    for (int i = 0; i < 3; i++) out[i] = in[i] + d;
    hv_clip_color(out);
}
static double hv_sat(const double c[3]) {
    double n = c[0], x = c[0];
    for (int i = 1; i < 3; i++) { if (c[i] < n) n = c[i]; if (c[i] > x) x = c[i]; }
    return x - n;
}
static void hv_set_sat(const double in[3], double sat, double out[3]) {
    double mn = in[0], mx = in[0];
    for (int i = 1; i < 3; i++) { if (in[i] < mn) mn = in[i]; if (in[i] > mx) mx = in[i]; }
    if (mx - mn < 1e-12) { out[0] = out[1] = out[2] = 0.0; return; }
    for (int i = 0; i < 3; i++) out[i] = (in[i] - mn) * sat / (mx - mn);
}
static void hv_blend_nonsep(int op, const double cb[3], const double cs[3], double bo[3]) {
    double t[3];
    if (op == 22) { hv_set_sat(cs, hv_sat(cb), t); hv_set_lum(t, hv_lum(cb), bo); }      /* hue */
    else if (op == 23) { hv_set_sat(cb, hv_sat(cs), t); hv_set_lum(t, hv_lum(cb), bo); } /* saturation */
    else if (op == 24) { hv_set_lum(cs, hv_lum(cb), bo); }                               /* color */
    else { hv_set_lum(cb, hv_lum(cs), bo); }                                             /* luminosity */
}

static void hv_pixel_rgba(HvCanvas *c, int x, int y, unsigned int rgb, double alpha) {
    if (!c || !c->px || x < c->clip_x0 || y < c->clip_y0 || x >= c->clip_x1 || y >= c->clip_y1 ||
        x < 0 || y < 0 || x >= c->w || y >= c->h) return;
    if (c->clip_mask && !c->clip_mask[(size_t)y * (size_t)c->w + (size_t)x]) return;
    if (!(alpha >= 0)) alpha = 0;
    if (alpha > 1) alpha = 1;
    unsigned char *p = c->px + ((size_t)y * (size_t)c->w + (size_t)x) * 4;
    double sa = alpha, da = p[3] / 255.0;
    double sr = (double)((rgb >> 16) & 0xff), sg = (double)((rgb >> 8) & 0xff), sb = (double)(rgb & 0xff);
    double dr = p[0], dg = p[1], db = p[2];
    int op = c->comp;
    if (op == 0 && sa >= 0.999) {
        p[0] = (unsigned char)sr; p[1] = (unsigned char)sg; p[2] = (unsigned char)sb; p[3] = 255; return;
    }
    if (op >= 11 && op <= 25) {
        double cb[3] = {dr / 255.0, dg / 255.0, db / 255.0};
        double cs[3] = {sr / 255.0, sg / 255.0, sb / 255.0};
        double bo[3];
        if (op <= 21) { for (int i = 0; i < 3; i++) bo[i] = hv_blend_sep(op, cb[i], cs[i]); }
        else hv_blend_nonsep(op, cb, cs, bo);
        double oa = sa + da * (1.0 - sa);
        if (oa > 1.0) oa = 1.0;
        if (oa <= 0.0001) { p[0] = p[1] = p[2] = p[3] = 0; return; }
        double lim = oa * 255.0;
        double outc[3];
        for (int i = 0; i < 3; i++) {
            double v = 255.0 * (sa * (1.0 - da) * cs[i] + sa * da * bo[i] + (1.0 - sa) * da * cb[i]);
            if (v < 0.0) v = 0.0;
            if (v > lim) v = lim;
            outc[i] = v;
        }
        p[0] = (unsigned char)(outc[0] / oa + 0.5);
        p[1] = (unsigned char)(outc[1] / oa + 0.5);
        p[2] = (unsigned char)(outc[2] / oa + 0.5);
        p[3] = (unsigned char)(oa * 255.0 + 0.5);
        return;
    }
    double fa = 1.0, fb = 1.0 - sa;
    switch (op) {
        case 1: fa = da; fb = 0; break;                 /* source-in */
        case 2: fa = 1.0 - da; fb = 0; break;           /* source-out */
        case 3: fa = da; fb = 1.0 - sa; break;          /* source-atop */
        case 4: fa = 1.0 - da; fb = 1.0; break;         /* destination-over */
        case 5: fa = 0; fb = sa; break;                 /* destination-in */
        case 6: fa = 0; fb = 1.0 - sa; break;           /* destination-out */
        case 7: fa = 1.0 - da; fb = sa; break;          /* destination-atop */
        case 8: fa = 1.0; fb = 1.0; break;              /* lighter */
        case 9: fa = 1.0; fb = 0; break;                /* copy */
        case 10: fa = 1.0 - da; fb = 1.0 - sa; break;   /* xor */
        default: break;
    }
    double oa = sa * fa + da * fb;
    if (oa > 1.0) oa = 1.0;
    if (oa < 0.0) oa = 0.0;
    if (oa <= 0.0001) { p[0] = p[1] = p[2] = p[3] = 0; return; }
    double lim = oa * 255.0;
    double r = sr * sa * fa + dr * da * fb;
    double g = sg * sa * fa + dg * da * fb;
    double b = sb * sa * fa + db * da * fb;
    if (r > lim) r = lim;
    if (r < 0) r = 0;
    if (g > lim) g = lim;
    if (g < 0) g = 0;
    if (b > lim) b = lim;
    if (b < 0) b = 0;
    p[0] = (unsigned char)(r / oa + 0.5);
    p[1] = (unsigned char)(g / oa + 0.5);
    p[2] = (unsigned char)(b / oa + 0.5);
    p[3] = (unsigned char)(oa * 255.0 + 0.5);
}

static void hv_fill_rect_a(HvCanvas *c, int x, int y, int w, int h, unsigned int rgb, double alpha) {
    if (!c || !c->px || w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > c->w) w = c->w - x;
    if (y + h > c->h) h = c->h - y;
    if (w <= 0 || h <= 0) return;
    int x0 = x < c->clip_x0 ? c->clip_x0 : x;
    int y0 = y < c->clip_y0 ? c->clip_y0 : y;
    int x1 = x + w > c->clip_x1 ? c->clip_x1 : x + w;
    int y1 = y + h > c->clip_y1 ? c->clip_y1 : y + h;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) hv_pixel_rgba(c, xx, yy, rgb, alpha);
    c->ops++;
}

static void hv_fill_rect(HvCanvas *c, int x, int y, int w, int h, unsigned int rgb) {
    hv_fill_rect_a(c, x, y, w, h, rgb, 1.0);
}

static void hv_clear_rect(HvCanvas *c, int x, int y, int w, int h) {
    if (!c || !c->px || w <= 0 || h <= 0) return;
    unsigned int rgb = c->opaque_bg ? c->bg_rgb : 0;
    double alpha = c->opaque_bg ? 1.0 : 0.0;
    if (alpha <= 0) {
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > c->w) w = c->w - x;
        if (y + h > c->h) h = c->h - y;
        int x0 = x < c->clip_x0 ? c->clip_x0 : x, y0 = y < c->clip_y0 ? c->clip_y0 : y;
        int x1 = x + w > c->clip_x1 ? c->clip_x1 : x + w, y1 = y + h > c->clip_y1 ? c->clip_y1 : y + h;
        for (int yy = y0; yy < y1; yy++) for (int xx = x0; xx < x1; xx++) {
            if (xx < 0 || yy < 0 || xx >= c->w || yy >= c->h) continue;
            if (c->clip_mask && !c->clip_mask[(size_t)yy * (size_t)c->w + (size_t)xx]) continue;
            memset(c->px + ((size_t)yy * (size_t)c->w + (size_t)xx) * 4, 0, 4);
        }
    } else hv_fill_rect_a(c, x, y, w, h, rgb, 1.0);
    c->ops++;
}

static void hv_stroke_rect(HvCanvas *c, int x, int y, int w, int h, int t, unsigned int rgb) {
    if (w <= 0 || h <= 0) return;
    if (t < 1) t = 1;
    hv_fill_rect(c, x, y, w, t, rgb);
    hv_fill_rect(c, x, y + h - t, w, t, rgb);
    hv_fill_rect(c, x, y, t, h, rgb);
    hv_fill_rect(c, x + w - t, y, t, h, rgb);
}

static void hv_fill_circle_a(HvCanvas *c, int cx, int cy, int r, unsigned int rgb, double alpha) {
    if (!c || !c->px || r <= 0) return;
    for (int yy = -r; yy <= r; yy++) {
        int span = (int)sqrt((double)(r * r - yy * yy));
        hv_fill_rect_a(c, cx - span, cy + yy, span * 2 + 1, 1, rgb, alpha);
    }
}

static void hv_fill_circle(HvCanvas *c, int cx, int cy, int r, unsigned int rgb) {
    hv_fill_circle_a(c, cx, cy, r, rgb, 1.0);
}

static int hv_hexval(int ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static int hv_parse_color(const char *s, unsigned int *rgb, double *alpha) {
    if (!s) return 0;
    while (*s && isspace((unsigned char)*s)) s++;
    if (!strncasecmp(s, "transparent", 11)) { *rgb = 0; *alpha = 0; return 1; }
    static const struct { const char *n; unsigned int v; } named[] = {
        {"black",0x000000},{"white",0xffffff},{"red",0xff0000},{"green",0x008000},
        {"blue",0x0000ff},{"yellow",0xffff00},{"cyan",0x00ffff},{"aqua",0x00ffff},
        {"magenta",0xff00ff},{"fuchsia",0xff00ff},{"gray",0x808080},{"grey",0x808080},
        {"silver",0xc0c0c0},{"maroon",0x800000},{"olive",0x808000},{"lime",0x00ff00},
        {"teal",0x008080},{"navy",0x000080},{"purple",0x800080},{"orange",0xffa500},
        {"pink",0xffc0cb},{"brown",0xa52a2a},{"gold",0xffd700},{"darkblue",0x00008b},
        {"lightgray",0xd3d3d3},{"darkgray",0xa9a9a9},{"crimson",0xdc143c},
        {"deepskyblue",0x00bfff},{"steelblue",0x4682b4},{NULL,0}
    };
    for (int i = 0; named[i].n; i++) if (!strncasecmp(s, named[i].n, strlen(named[i].n)) &&
        (s[strlen(named[i].n)] == 0 || isspace((unsigned char)s[strlen(named[i].n)]))) {
        *rgb = named[i].v; *alpha = 1; return 1;
    }
    if (*s == '#') {
        size_t n = strlen(s + 1);
        while (n > 0 && isspace((unsigned char)s[n])) n--;
        if (n == 3 || n == 4) {
            int r = hv_hexval(s[1]), g = hv_hexval(s[2]), b = hv_hexval(s[3]);
            if (r < 0 || g < 0 || b < 0) return 0;
            *rgb = (unsigned int)((r * 17) << 16 | (g * 17) << 8 | (b * 17));
            *alpha = n == 4 ? hv_hexval(s[4]) / 15.0 : 1.0;
            return 1;
        }
        if (n == 6 || n == 8) {
            int v[8]; for (size_t i = 0; i < n; i++) { v[i] = hv_hexval(s[1 + i]); if (v[i] < 0) return 0; }
            *rgb = (unsigned int)((v[0] << 20) | (v[1] << 16) | (v[2] << 12) | (v[3] << 8) | (v[4] << 4) | v[5]);
            *alpha = n == 8 ? (v[6] * 16 + v[7]) / 255.0 : 1.0;
            return 1;
        }
        return 0;
    }
    if (!strncasecmp(s, "rgb", 3)) {
        const char *p = strchr(s, '('); if (!p) return 0;
        p++;
        double c[4] = {0,0,0,1}; char *end = NULL;
        for (int i = 0; i < 3; i++) { c[i] = strtod(p, &end); if (end == p) return 0; p = end; while (*p && (isspace((unsigned char)*p) || *p == ',' || *p == '/')) p++; }
        if (*p && *p != ')') { c[3] = strtod(p, &end); if (end == p) c[3] = 1; }
        int r = (int)c[0], g = (int)c[1], b = (int)c[2];
        if (r < 0) r = 0;
        if (r > 255) r = 255;
        if (g < 0) g = 0;
        if (g > 255) g = 255;
        if (b < 0) b = 0;
        if (b > 255) b = 255;
        *rgb = (unsigned int)((r << 16) | (g << 8) | b);
        *alpha = c[3] < 0 ? 0 : (c[3] > 1 ? 1 : c[3]);
        return 1;
    }
    return 0;
}

typedef struct {
    int gradient;
    unsigned int rgb;
    double alpha;
    double x0, y0, x1, y1;
    double m[6];
    int ox, oy;
    int nstops;
    struct { double off; unsigned int rgb; double alpha; } stops[16];
} HvPaint;

static void hv_paint_map(HvPaint *p, double x, double y, double *ox, double *oy) {
    *ox = p->ox + p->m[0] * x + p->m[2] * y + p->m[4];
    *oy = p->oy + p->m[1] * x + p->m[3] * y + p->m[5];
}

static void hv_paint_solid(HvPaint *p, unsigned int rgb, double alpha) {
    memset(p, 0, sizeof(*p));
    p->rgb = rgb;
    p->alpha = alpha;
}

static void hv_paint_from_prop(VM *vm, Value obj, const char *key, unsigned int fallback,
                               const double m[6], int ox, int oy, HvPaint *p) {
    hv_paint_solid(p, fallback, 1.0);
    for (int i = 0; i < 6; i++) p->m[i] = m ? m[i] : (i == 0 || i == 3 ? 1.0 : 0.0);
    p->ox = ox; p->oy = oy;
    Value v = get_property(vm, obj, key);
    if (v.t == V_STR && v.u.s) {
        unsigned int rgb = fallback; double a = 1.0;
        if (hv_parse_color(v.u.s, &rgb, &a)) { p->rgb = rgb; p->alpha = a; }
        return;
    }
    if (v.t != V_OBJ) return;
    Value stops = get_property(vm, v, "__stops");
    if (stops.t != V_OBJ || stops.u.o->type != OBJ_ARRAY) return;
    Value tv = get_property(vm, v, "__type");
    if (tv.t == V_STR && tv.u.s && strcmp(tv.u.s, "linear") != 0) return;
    p->gradient = 1;
    p->x0 = value_to_number(get_property(vm, v, "x0"));
    p->y0 = value_to_number(get_property(vm, v, "y0"));
    p->x1 = value_to_number(get_property(vm, v, "x1"));
    p->y1 = value_to_number(get_property(vm, v, "y1"));
    p->nstops = 0;
    for (int i = 0; i < stops.u.o->len && p->nstops < 16; i++) {
        Value sv = stops.u.o->items[i];
        if (sv.t != V_OBJ) continue;
        double off = value_to_number(get_property(vm, sv, "offset"));
        if (off < 0) off = 0;
        if (off > 1) off = 1;
        Value cv = get_property(vm, sv, "color");
        unsigned int rgb = 0; double a = 1.0;
        if (cv.t == V_STR && cv.u.s) hv_parse_color(cv.u.s, &rgb, &a);
        else if (cv.t == V_OBJ) {
            Value s = get_property(vm, cv, "color");
            if (s.t == V_STR && s.u.s) hv_parse_color(s.u.s, &rgb, &a);
        }
        int k = p->nstops++;
        while (k > 0 && p->stops[k - 1].off > off) { p->stops[k] = p->stops[k - 1]; k--; }
        p->stops[k].off = off; p->stops[k].rgb = rgb; p->stops[k].alpha = a;
    }
}

static void hv_paint_sample(HvPaint *p, double px, double py, unsigned int *rgb, double *alpha) {
    if (!p->gradient) { *rgb = p->rgb; *alpha = p->alpha; return; }
    if (p->nstops <= 0) { *rgb = 0; *alpha = 0; return; }
    double gx0, gy0, gx1, gy1;
    hv_paint_map(p, p->x0, p->y0, &gx0, &gy0);
    hv_paint_map(p, p->x1, p->y1, &gx1, &gy1);
    double dx = gx1 - gx0, dy = gy1 - gy0;
    double den = dx * dx + dy * dy;
    double t = den > 1e-9 ? ((px - gx0) * dx + (py - gy0) * dy) / den : 0.0;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    if (t <= p->stops[0].off) { *rgb = p->stops[0].rgb; *alpha = p->stops[0].alpha * p->alpha; return; }
    for (int i = 0; i + 1 < p->nstops; i++) {
        double a = p->stops[i].off, b = p->stops[i + 1].off;
        if (t <= b) {
            double u = b > a ? (t - a) / (b - a) : 0.0;
            unsigned int r0 = p->stops[i].rgb, r1 = p->stops[i + 1].rgb;
            int rr = (int)(((r0 >> 16) & 255) * (1 - u) + ((r1 >> 16) & 255) * u + 0.5);
            int gg = (int)(((r0 >> 8) & 255) * (1 - u) + ((r1 >> 8) & 255) * u + 0.5);
            int bb = (int)((r0 & 255) * (1 - u) + (r1 & 255) * u + 0.5);
            *rgb = (unsigned int)((rr << 16) | (gg << 8) | bb);
            *alpha = (p->stops[i].alpha * (1 - u) + p->stops[i + 1].alpha * u) * p->alpha;
            return;
        }
    }
    *rgb = p->stops[p->nstops - 1].rgb;
    *alpha = p->stops[p->nstops - 1].alpha * p->alpha;
}

static void hv_fill_rect_paint(HvCanvas *c, int x, int y, int w, int h, HvPaint *p, double extra_alpha) {
    if (!c || !c->px || w <= 0 || h <= 0) return;
    if (!p->gradient) {
        hv_fill_rect_a(c, x, y, w, h, p->rgb, p->alpha * extra_alpha);
        return;
    }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > c->w) w = c->w - x;
    if (y + h > c->h) h = c->h - y;
    if (w <= 0 || h <= 0) return;
    int x0 = x < c->clip_x0 ? c->clip_x0 : x;
    int y0 = y < c->clip_y0 ? c->clip_y0 : y;
    int x1 = x + w > c->clip_x1 ? c->clip_x1 : x + w;
    int y1 = y + h > c->clip_y1 ? c->clip_y1 : y + h;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            unsigned int rgb; double a;
            hv_paint_sample(p, xx + 0.5, yy + 0.5, &rgb, &a);
            hv_pixel_rgba(c, xx, yy, rgb, a * extra_alpha);
        }
    c->ops++;
}


static void hv_map_point(const double m[6], double x, double y, double *ox, double *oy);

typedef struct {
    int thick;
    int cap;    /* 0 butt, 1 round, 2 square */
    int join;   /* 0 miter, 1 round, 2 bevel */
    double miter;
    double dash[64];
    int ndash;
    double dash_offset;
} HvStroke;

static void hv_tri_paint(HvCanvas *c, double ax, double ay, double bx, double by,
                         double cx, double cy, HvPaint *paint, double extra_alpha) {
    if (!c || !c->px) return;
    double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (fabs(area) < 1e-9) return;
    double sgn = area > 0 ? 1.0 : -1.0;
    int x0 = (int)floor(fmin(ax, fmin(bx, cx)) - 1.0);
    int x1 = (int)ceil(fmax(ax, fmax(bx, cx)) + 1.0);
    int y0 = (int)floor(fmin(ay, fmin(by, cy)) - 1.0);
    int y1 = (int)ceil(fmax(ay, fmax(by, cy)) + 1.0);
    if (x0 < c->clip_x0) x0 = c->clip_x0;
    if (y0 < c->clip_y0) y0 = c->clip_y0;
    if (x1 > c->clip_x1) x1 = c->clip_x1;
    if (y1 > c->clip_y1) y1 = c->clip_y1;
    if (x1 > c->w) x1 = c->w;
    if (y1 > c->h) y1 = c->h;
    for (int yy = y0; yy < y1; yy++) for (int xx = x0; xx < x1; xx++) {
        double px = xx + 0.5, py = yy + 0.5;
        double e0 = ((bx - ax) * (py - ay) - (by - ay) * (px - ax)) * sgn;
        double e1 = ((cx - bx) * (py - by) - (cy - by) * (px - bx)) * sgn;
        double e2 = ((ax - cx) * (py - cy) - (ay - cy) * (px - cx)) * sgn;
        if (e0 >= -1e-9 && e1 >= -1e-9 && e2 >= -1e-9) {
            unsigned int rgb; double a;
            hv_paint_sample(paint, px, py, &rgb, &a);
            hv_pixel_rgba(c, xx, yy, rgb, a * extra_alpha);
        }
    }
}

static void hv_quad_paint(HvCanvas *c, const double q[4][2], HvPaint *paint, double extra_alpha) {
    hv_tri_paint(c, q[0][0], q[0][1], q[1][0], q[1][1], q[2][0], q[2][1], paint, extra_alpha);
    hv_tri_paint(c, q[0][0], q[0][1], q[2][0], q[2][1], q[3][0], q[3][1], paint, extra_alpha);
}

static void hv_disc_paint(HvCanvas *c, double cx, double cy, double r, HvPaint *paint, double extra_alpha) {
    if (!c || !c->px || r <= 0) return;
    int x0 = (int)floor(cx - r - 1.0), x1 = (int)ceil(cx + r + 1.0);
    int y0 = (int)floor(cy - r - 1.0), y1 = (int)ceil(cy + r + 1.0);
    if (x0 < c->clip_x0) x0 = c->clip_x0;
    if (y0 < c->clip_y0) y0 = c->clip_y0;
    if (x1 > c->clip_x1) x1 = c->clip_x1;
    if (y1 > c->clip_y1) y1 = c->clip_y1;
    double rr = r * r;
    for (int yy = y0; yy < y1; yy++) for (int xx = x0; xx < x1; xx++) {
        double dx = xx + 0.5 - cx, dy = yy + 0.5 - cy;
        if (dx * dx + dy * dy <= rr + 1e-9) {
            unsigned int rgb; double a;
            hv_paint_sample(paint, xx + 0.5, yy + 0.5, &rgb, &a);
            hv_pixel_rgba(c, xx, yy, rgb, a * extra_alpha);
        }
    }
}

static void hv_stroke_segment_cap(HvCanvas *c, double x0, double y0, double x1, double y1,
                                  HvStroke *st, int cap, HvPaint *paint, double extra_alpha) {
    double half = st->thick / 2.0;
    if (half < 0.5) half = 0.5;
    double p0x = x0 + 0.5, p0y = y0 + 0.5, p1x = x1 + 0.5, p1y = y1 + 0.5;
    double dx = p1x - p0x, dy = p1y - p0y;
    double len = sqrt(dx * dx + dy * dy);
    if (len < 1e-9) {
        if (cap == 1) hv_disc_paint(c, p0x, p0y, half, paint, extra_alpha);
        else if (cap == 2) {
            double q[4][2] = {{p0x - half, p0y - half}, {p0x + half, p0y - half},
                              {p0x + half, p0y + half}, {p0x - half, p0y + half}};
            hv_quad_paint(c, q, paint, extra_alpha);
        }
        return;
    }
    double ux = dx / len, uy = dy / len, nx = -uy, ny = ux;
    double s0 = cap ? -half : 0.0, s1 = cap ? len + half : len;
    double bx0 = p0x + ux * s0 - fabs(nx) * half - 1.0;
    double bx1 = p0x + ux * s1 + fabs(nx) * half + 1.0;
    double by0 = p0y + uy * s0 - fabs(ny) * half - 1.0;
    double by1 = p0y + uy * s1 + fabs(ny) * half + 1.0;
    int ix0 = (int)floor(fmin(bx0, bx1)), ix1 = (int)ceil(fmax(bx0, bx1));
    int iy0 = (int)floor(fmin(by0, by1)), iy1 = (int)ceil(fmax(by0, by1));
    if (ix0 < c->clip_x0) ix0 = c->clip_x0;
    if (iy0 < c->clip_y0) iy0 = c->clip_y0;
    if (ix1 > c->clip_x1) ix1 = c->clip_x1;
    if (iy1 > c->clip_y1) iy1 = c->clip_y1;
    if (ix1 > c->w) ix1 = c->w;
    if (iy1 > c->h) iy1 = c->h;
    for (int yy = iy0; yy < iy1; yy++) for (int xx = ix0; xx < ix1; xx++) {
        double px = xx + 0.5 - p0x, py = yy + 0.5 - p0y;
        double s = px * ux + py * uy;
        double t = fabs(px * nx + py * ny);
        int inside = 0;
        if (cap == 0) inside = (s >= -1e-9 && s <= len + 1e-9 && t <= half + 1e-9);
        else if (cap == 2) inside = (s >= -half - 1e-9 && s <= len + half + 1e-9 && t <= half + 1e-9);
        else if (cap == 1) {
            if (s >= 0 && s <= len) inside = (t <= half + 1e-9);
            else if (s < 0) inside = (s * s + t * t <= half * half + 1e-9);
            else { double ds = s - len; inside = (ds * ds + t * t <= half * half + 1e-9); }
        }
        if (inside) {
            unsigned int rgb; double a;
            hv_paint_sample(paint, xx + 0.5, yy + 0.5, &rgb, &a);
            hv_pixel_rgba(c, xx, yy, rgb, a * extra_alpha);
        }
    }
    c->ops++;
}

static void hv_stroke_cap_at(HvCanvas *c, double x, double y, double dirx, double diry,
                             HvStroke *st, HvPaint *paint, double extra_alpha) {
    if (st->cap == 0) return;
    double half = st->thick / 2.0;
    if (half < 0.5) half = 0.5;
    double cx = x + 0.5, cy = y + 0.5;
    if (st->cap == 1) { hv_disc_paint(c, cx, cy, half, paint, extra_alpha); return; }
    double len = sqrt(dirx * dirx + diry * diry);
    if (len < 1e-9) { dirx = 1; diry = 0; } else { dirx /= len; diry /= len; }
    double nx = -diry, ny = dirx;
    double ax = cx + dirx * half, ay = cy + diry * half;
    double bx2 = cx - dirx * half, by2 = cy - diry * half;
    double q[4][2] = {{ax + nx * half, ay + ny * half}, {ax - nx * half, ay - ny * half},
                      {bx2 - nx * half, by2 - ny * half}, {bx2 + nx * half, by2 + ny * half}};
    hv_quad_paint(c, q, paint, extra_alpha);
}

static void hv_stroke_join_at(HvCanvas *c, double vx, double vy, double u1x, double u1y,
                              double u2x, double u2y, HvStroke *st, HvPaint *paint, double extra_alpha) {
    double l1 = sqrt(u1x * u1x + u1y * u1y), l2 = sqrt(u2x * u2x + u2y * u2y);
    if (l1 < 1e-9 || l2 < 1e-9) return;
    u1x /= l1; u1y /= l1; u2x /= l2; u2y /= l2;
    double cross = u1x * u2y - u1y * u2x;
    if (fabs(cross) < 1e-6) return;
    double half = st->thick / 2.0;
    if (half < 0.5) half = 0.5;
    double cx = vx + 0.5, cy = vy + 0.5;
    if (st->join == 1) { hv_disc_paint(c, cx, cy, half, paint, extra_alpha); return; }
    double sgn = cross > 0 ? -1.0 : 1.0;
    double n1x = -u1y * sgn, n1y = u1x * sgn;
    double n2x = -u2y * sgn, n2y = u2x * sgn;
    double p1x = cx + n1x * half, p1y = cy + n1y * half;
    double p2x = cx + n2x * half, p2y = cy + n2y * half;
    if (st->join == 0) {
        double den = u1x * u2y - u1y * u2x;
        double t = ((p2x - p1x) * u2y - (p2y - p1y) * u2x) / den;
        double mx = p1x + u1x * t, my = p1y + u1y * t;
        double dx = mx - cx, dy = my - cy;
        double limit = st->miter > 1 ? st->miter : 1.0;
        if (dx * dx + dy * dy <= limit * limit * half * half + 1e-6) {
            hv_tri_paint(c, cx, cy, p1x, p1y, mx, my, paint, extra_alpha);
            hv_tri_paint(c, cx, cy, mx, my, p2x, p2y, paint, extra_alpha);
            return;
        }
    }
    hv_tri_paint(c, cx, cy, p1x, p1y, p2x, p2y, paint, extra_alpha);
}

static void hv_stroke_dash_edge(HvCanvas *c, double x0, double y0, double x1, double y1,
                                HvStroke *st, HvPaint *paint, double extra_alpha) {
    double dx = x1 - x0, dy = y1 - y0;
    double len = sqrt(dx * dx + dy * dy);
    if (len < 1e-9) {
        hv_stroke_segment_cap(c, x0, y0, x1, y1, st, st->cap, paint, extra_alpha);
        return;
    }
    double period = 0;
    for (int i = 0; i < st->ndash; i++) period += st->dash[i];
    if (period <= 1e-9) {
        hv_stroke_segment_cap(c, x0, y0, x1, y1, st, st->cap, paint, extra_alpha);
        return;
    }
    double ux = dx / len, uy = dy / len;
    double pos = 0;
    int guard = 0;
    while (pos < len - 1e-9 && guard++ < 100000) {
        double pat = fmod(st->dash_offset + pos, period);
        if (pat < 0) pat += period;
        int idx = 0, on = 1;
        double left = pat;
        for (int k = 0; k < st->ndash; k++) {
            if (left < st->dash[k] - 1e-9) { idx = k; break; }
            left -= st->dash[k]; idx = k + 1;
        }
        if (idx >= st->ndash) { idx = st->ndash - 1; left = 0; }
        on = (idx % 2) == 0;
        double rem = st->dash[idx] - left;
        if (rem <= 1e-9) rem = 1e-9;
        double end = pos + rem;
        if (end > len) end = len;
        if (on) {
            double sx = x0 + ux * pos, sy = y0 + uy * pos;
            double ex = x0 + ux * end, ey = y0 + uy * end;
            hv_stroke_segment_cap(c, sx, sy, ex, ey, st, st->cap, paint, extra_alpha);
        }
        pos = end;
    }
}

static void hv_stroke_polyline(HvCanvas *c, const double *xs, const double *ys, int n,
                               int closed, HvStroke *st, HvPaint *paint, double extra_alpha) {
    if (n <= 0) return;
    if (n == 1) {
        if (st->cap != 0) hv_stroke_segment_cap(c, xs[0], ys[0], xs[0], ys[0], st, st->cap, paint, extra_alpha);
        return;
    }
    int edges = closed ? n : n - 1;
    if (st->ndash > 0) {
        for (int i = 0; i < edges; i++) {
            int j = (i + 1) % n;
            hv_stroke_dash_edge(c, xs[i], ys[i], xs[j], ys[j], st, paint, extra_alpha);
        }
        return;
    }
    for (int i = 0; i < edges; i++) {
        int j = (i + 1) % n;
        hv_stroke_segment_cap(c, xs[i], ys[i], xs[j], ys[j], st, 0, paint, extra_alpha);
    }
    int jstart = closed ? 0 : 1;
    int jend = closed ? n : n - 1;
    for (int i = jstart; i < jend; i++) {
        int p = (i + n - 1) % n, q = (i + 1) % n;
        hv_stroke_join_at(c, xs[i], ys[i], xs[i] - xs[p], ys[i] - ys[p],
                          xs[q] - xs[i], ys[q] - ys[i], st, paint, extra_alpha);
    }
    if (!closed) {
        hv_stroke_cap_at(c, xs[0], ys[0], xs[1] - xs[0], ys[1] - ys[0], st, paint, extra_alpha);
        hv_stroke_cap_at(c, xs[n - 1], ys[n - 1], xs[n - 1] - xs[n - 2], ys[n - 1] - ys[n - 2], st, paint, extra_alpha);
    }
}

static void hv_stroke_from_op(VM *vm, Value opv, HvStroke *st) {
    memset(st, 0, sizeof(*st));
    st->thick = (int)value_to_number(get_property(vm, opv, "lineWidth"));
    if (st->thick < 1) st->thick = 1;
    st->cap = 0; st->join = 0; st->miter = 10.0;
    Value cv = get_property(vm, opv, "lineCap");
    if (cv.t == V_STR && cv.u.s) { if (!strcmp(cv.u.s, "round")) st->cap = 1; else if (!strcmp(cv.u.s, "square")) st->cap = 2; }
    Value jv = get_property(vm, opv, "lineJoin");
    if (jv.t == V_STR && jv.u.s) { if (!strcmp(jv.u.s, "round")) st->join = 1; else if (!strcmp(jv.u.s, "bevel")) st->join = 2; }
    Value mv = get_property(vm, opv, "miterLimit");
    if (mv.t == V_NUM && mv.u.n > 1) st->miter = mv.u.n;
    Value ov = get_property(vm, opv, "lineDashOffset");
    if (ov.t == V_NUM && isfinite(ov.u.n)) st->dash_offset = ov.u.n;
    Value dv = get_property(vm, opv, "__dash");
    if (dv.t == V_OBJ && dv.u.o->type == OBJ_ARRAY) {
        Obj *da = dv.u.o;
        for (int i = 0; i < da->len && st->ndash < 64; i++) {
            double v = value_to_number(da->items[i]);
            if (isfinite(v) && v > 0) st->dash[st->ndash++] = v;
        }
    }
}

static void hv_ctx_stroke_rect_paint(HvCanvas *c, int ox, int oy, const double m[6],
                                     double x, double y, double w, double h, HvStroke *st,
                                     HvPaint *paint, double extra_alpha) {
    int thick = st->thick;
    if (thick < 1) thick = 1;
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    if (w <= 0 || h <= 0) return;
    if (fabs(m[0] - 1) < 1e-9 && fabs(m[1]) < 1e-9 && fabs(m[2]) < 1e-9 && fabs(m[3] - 1) < 1e-9 &&
        st->ndash == 0 && st->cap == 0) {
        int rx = ox + (int)floor(x + m[4] + 0.5), ry = oy + (int)floor(y + m[5] + 0.5);
        int rw = (int)floor(w + 0.5), rh = (int)floor(h + 0.5);
        if (rw <= 0 || rh <= 0) return;
        hv_fill_rect_paint(c, rx, ry, rw, thick, paint, extra_alpha);
        hv_fill_rect_paint(c, rx, ry + rh - thick, rw, thick, paint, extra_alpha);
        hv_fill_rect_paint(c, rx, ry, thick, rh, paint, extra_alpha);
        hv_fill_rect_paint(c, rx + rw - thick, ry, thick, rh, paint, extra_alpha);
        return;
    }
    double p[4][2];
    hv_map_point(m, x, y, &p[0][0], &p[0][1]);
    hv_map_point(m, x + w, y, &p[1][0], &p[1][1]);
    hv_map_point(m, x + w, y + h, &p[2][0], &p[2][1]);
    hv_map_point(m, x, y + h, &p[3][0], &p[3][1]);
    double xs[4], ys[4];
    for (int i = 0; i < 4; i++) {
        xs[i] = ox + (int)floor(p[i][0] + 0.5);
        ys[i] = oy + (int)floor(p[i][1] + 0.5);
    }
    hv_stroke_polyline(c, xs, ys, 4, 1, st, paint, extra_alpha);
}

/* Compact 5x7 pixel font for ASCII 32..90 (lowercase folds to uppercase). */
static const unsigned char hv_font5x7[59][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43}
};

static void hv_draw_text(HvCanvas *c, int x, int y, const char *s, double scale, unsigned int rgb, double alpha) {
    if (!s || scale <= 0) return;
    if (scale > 8) scale = 8;
    int ix = x;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        int ch = *p;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 90) {
            if (ch >= 128) { hv_fill_rect_a(c, ix, y, (int)(5 * scale), (int)(7 * scale), rgb, alpha * 0.65); ix += (int)(7 * scale); continue; }
            ch = '?';
        }
        const unsigned char *g = hv_font5x7[ch - 32];
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++)
                if (g[col] & (1 << row))
                    hv_fill_rect_a(c, ix + (int)(col * scale), y + (int)(row * scale), (int)scale + 1, (int)scale + 1, rgb, alpha);
        ix += (int)(6 * scale);
    }
}

static void hv_draw_text_paint(HvCanvas *c, int x, int y, const char *s, double scale, HvPaint *paint, double extra_alpha) {
    if (!s || scale <= 0) return;
    if (scale > 8) scale = 8;
    if (!paint->gradient) { hv_draw_text(c, x, y, s, scale, paint->rgb, paint->alpha * extra_alpha); return; }
    int ix = x;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        int ch = *p;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 90) {
            if (ch >= 128) { hv_fill_rect_paint(c, ix, y, (int)(5 * scale), (int)(7 * scale), paint, extra_alpha * 0.65); ix += (int)(7 * scale); continue; }
            ch = '?';
        }
        const unsigned char *g = hv_font5x7[ch - 32];
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++)
                if (g[col] & (1 << row))
                    hv_fill_rect_paint(c, ix + (int)(col * scale), y + (int)(row * scale), (int)scale + 1, (int)scale + 1, paint, extra_alpha);
        ix += (int)(6 * scale);
    }
}

static double hv_num_arg(VM *vm, Value args, int i, double fallback) {
    if (args.t != V_OBJ || args.u.o->type != OBJ_ARRAY || i < 0 || i >= args.u.o->len) return fallback;
    Value v = args.u.o->items[i];
    return (v.t == V_NUM || v.t == V_BOOL || v.t == V_STR) ? value_to_number(v) : fallback;
}

static void hv_get_matrix(VM *vm, Value op, double m[6]) {
    m[0] = 1; m[1] = 0; m[2] = 0; m[3] = 1; m[4] = 0; m[5] = 0;
    Value mv = get_property(vm, op, "matrix");
    if (mv.t == V_OBJ && mv.u.o->type == OBJ_ARRAY && mv.u.o->len >= 6)
        for (int i = 0; i < 6; i++) m[i] = value_to_number(mv.u.o->items[i]);
}

static void hv_map_point(const double m[6], double x, double y, double *ox, double *oy) {
    *ox = m[0] * x + m[2] * y + m[4];
    *oy = m[1] * x + m[3] * y + m[5];
}

static void hv_fill_quad(HvCanvas *c, double x0, double y0, double x1, double y1,
                         double x2, double y2, double x3, double y3,
                         HvPaint *paint, double extra_alpha) {
    double minx = x0, maxx = x0, miny = y0, maxy = y0;
    double xs[4] = {x0,x1,x2,x3}, ys[4] = {y0,y1,y2,y3};
    for (int i = 1; i < 4; i++) { if (xs[i] < minx) minx = xs[i]; if (xs[i] > maxx) maxx = xs[i]; if (ys[i] < miny) miny = ys[i]; if (ys[i] > maxy) maxy = ys[i]; }
    int bx0 = (int)floor(minx), by0 = (int)floor(miny), bx1 = (int)ceil(maxx), by1 = (int)ceil(maxy);
    double d = (x1 - x0) * (y3 - y2) - (y1 - y0) * (x3 - x2);
    if (fabs(d) < 1e-9) d = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (fabs(d) > 1e-9) {
        /* General convex parallelogram scan using edge half-planes. */
        double px[4] = {x0,x1,x2,x3}, py[4] = {y0,y1,y2,y3};
        double area = 0;
        for (int i = 0; i < 4; i++) { int j = (i + 1) % 4; area += px[i] * py[j] - px[j] * py[i]; }
        int sign = area >= 0 ? 1 : -1;
        for (int yy = by0; yy <= by1; yy++) {
            for (int xx = bx0; xx <= bx1; xx++) {
                double cx = xx + 0.5, cy = yy + 0.5;
                int inside = 1;
                for (int i = 0; i < 4; i++) {
                    int j = (i + 1) % 4;
                    double e = (px[j] - px[i]) * (cy - py[i]) - (py[j] - py[i]) * (cx - px[i]);
                    if (e * sign < -1e-7) { inside = 0; break; }
                }
                if (inside) {
                    unsigned int rgb; double a;
                    hv_paint_sample(paint, xx + 0.5, yy + 0.5, &rgb, &a);
                    hv_pixel_rgba(c, xx, yy, rgb, a * extra_alpha);
                }
            }
        }
        c->ops++;
        return;
    }
    hv_fill_rect_paint(c, bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1, paint, extra_alpha);
}

static void hv_ctx_fill_rect(HvCanvas *c, int ox, int oy, const double m[6], double x, double y, double w, double h,
                             HvPaint *paint, double extra_alpha) {
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    if (w <= 0 || h <= 0) return;
    if (fabs(m[0] - 1) < 1e-9 && fabs(m[1]) < 1e-9 && fabs(m[2]) < 1e-9 && fabs(m[3] - 1) < 1e-9) {
        hv_fill_rect_paint(c, ox + (int)floor(x + m[4] + 0.5), oy + (int)floor(y + m[5] + 0.5), (int)floor(w + 0.5), (int)floor(h + 0.5), paint, extra_alpha);
        return;
    }
    double ax, ay, bx, by, cx, cy, dx, dy;
    hv_map_point(m, x, y, &ax, &ay); hv_map_point(m, x + w, y, &bx, &by);
    hv_map_point(m, x + w, y + h, &cx, &cy); hv_map_point(m, x, y + h, &dx, &dy);
    hv_fill_quad(c, ox + ax, oy + ay, ox + bx, oy + by, ox + cx, oy + cy, ox + dx, oy + dy, paint, extra_alpha);
}

#define HV_MAX_EDGES 4096
typedef struct { double x0, y0, x1, y1; } HvEdge;

static void hv_edge_add(HvEdge *ed, int *ne, double x0, double y0, double x1, double y1) {
    if (*ne >= HV_MAX_EDGES) return;
    ed[*ne].x0 = x0; ed[*ne].y0 = y0; ed[*ne].x1 = x1; ed[*ne].y1 = y1;
    (*ne)++;
}

static void hv_path_quad(HvEdge *ed, int *ne, double x0, double y0, double cx, double cy, double x1, double y1) {
    double px = x0, py = y0;
    int n = 16;
    for (int k = 1; k <= n; k++) {
        double t = (double)k / n, u = 1.0 - t;
        double nx = u * u * x0 + 2 * u * t * cx + t * t * x1;
        double ny = u * u * y0 + 2 * u * t * cy + t * t * y1;
        hv_edge_add(ed, ne, px, py, nx, ny);
        px = nx; py = ny;
    }
}

static void hv_path_cubic(HvEdge *ed, int *ne, double x0, double y0, double cx1, double cy1,
                          double cx2, double cy2, double x1, double y1) {
    double px = x0, py = y0;
    int n = 24;
    for (int k = 1; k <= n; k++) {
        double t = (double)k / n, u = 1.0 - t;
        double nx = u*u*u*x0 + 3*u*u*t*cx1 + 3*u*t*t*cx2 + t*t*t*x1;
        double ny = u*u*u*y0 + 3*u*u*t*cy1 + 3*u*t*t*cy2 + t*t*t*y1;
        hv_edge_add(ed, ne, px, py, nx, ny);
        px = nx; py = ny;
    }
}

static double hv_arc_sweep(double start, double end, int acw) {
    const double TWO_PI = 6.28318530717958647692;
    double sweep = end - start;
    if (!acw) {
        if (end - start >= TWO_PI - 1e-9) return TWO_PI;
        while (sweep <= 0) sweep += TWO_PI;
    } else {
        if (start - end >= TWO_PI - 1e-9) return -TWO_PI;
        while (sweep >= 0) sweep -= TWO_PI;
    }
    return sweep;
}

static int hv_path_edges(VM *vm, Value pathv, int for_stroke, HvEdge **out_ed) {
    *out_ed = NULL;
    if (pathv.t != V_OBJ || pathv.u.o->type != OBJ_ARRAY) return 0;
    HvEdge *ed = (HvEdge *)xmalloc(sizeof(HvEdge) * HV_MAX_EDGES);
    int ne = 0;
    double curx = 0, cury = 0, subx = 0, suby = 0;
    int have = 0, subopen = 0;
    Obj *arr = pathv.u.o;
    for (int i = 0; i < arr->len; i++) {
        Value cmd = arr->items[i];
        if (cmd.t != V_OBJ) continue;
        Value ov = get_property(vm, cmd, "op");
        char op[8] = {0};
        if (ov.t == V_STR && ov.u.s) snprintf(op, sizeof(op), "%s", ov.u.s);
        Value args = get_property(vm, cmd, "args");
        if (op[0] == 'M') {
            if (subopen && have && !for_stroke) hv_edge_add(ed, &ne, curx, cury, subx, suby);
            curx = hv_num_arg(vm, args, 0, 0); cury = hv_num_arg(vm, args, 1, 0);
            subx = curx; suby = cury; have = 1; subopen = 1;
        } else if (op[0] == 'L' && have) {
            double nx = hv_num_arg(vm, args, 0, curx), ny = hv_num_arg(vm, args, 1, cury);
            hv_edge_add(ed, &ne, curx, cury, nx, ny); curx = nx; cury = ny;
        } else if (op[0] == 'U' && have) {
            double cx1 = hv_num_arg(vm, args, 0, curx), cy1 = hv_num_arg(vm, args, 1, cury);
            double nx = hv_num_arg(vm, args, 2, curx), ny = hv_num_arg(vm, args, 3, cury);
            hv_path_quad(ed, &ne, curx, cury, cx1, cy1, nx, ny); curx = nx; cury = ny;
        } else if (op[0] == 'C' && have) {
            double c1x = hv_num_arg(vm, args, 0, curx), c1y = hv_num_arg(vm, args, 1, cury);
            double c2x = hv_num_arg(vm, args, 2, curx), c2y = hv_num_arg(vm, args, 3, cury);
            double nx = hv_num_arg(vm, args, 4, curx), ny = hv_num_arg(vm, args, 5, cury);
            hv_path_cubic(ed, &ne, curx, cury, c1x, c1y, c2x, c2y, nx, ny); curx = nx; cury = ny;
        } else if (op[0] == 'R') {
            if (subopen && have && !for_stroke) hv_edge_add(ed, &ne, curx, cury, subx, suby);
            double rx = hv_num_arg(vm, args, 0, 0), ry = hv_num_arg(vm, args, 1, 0);
            double rw = hv_num_arg(vm, args, 2, 0), rh = hv_num_arg(vm, args, 3, 0);
            hv_edge_add(ed, &ne, rx, ry, rx + rw, ry);
            hv_edge_add(ed, &ne, rx + rw, ry, rx + rw, ry + rh);
            hv_edge_add(ed, &ne, rx + rw, ry + rh, rx, ry + rh);
            hv_edge_add(ed, &ne, rx, ry + rh, rx, ry);
            curx = subx = rx; cury = suby = ry; have = 1; subopen = 0;
        } else if (op[0] == 'Q') {
            if (subopen && have && !for_stroke) hv_edge_add(ed, &ne, curx, cury, subx, suby);
            double x = hv_num_arg(vm, args, 0, 0), y = hv_num_arg(vm, args, 1, 0);
            double w = hv_num_arg(vm, args, 2, 0), h = hv_num_arg(vm, args, 3, 0);
            double r = 8;
            if (args.t == V_OBJ && args.u.o->type == OBJ_ARRAY && args.u.o->len > 4) {
                Value rv = args.u.o->items[4];
                if (rv.t == V_OBJ && rv.u.o->type == OBJ_ARRAY && rv.u.o->len > 0) r = value_to_number(rv.u.o->items[0]);
                else if (rv.t == V_NUM || rv.t == V_STR || rv.t == V_BOOL) r = value_to_number(rv);
            }
            if (w < 0) { x += w; w = -w; }
            if (h < 0) { y += h; h = -h; }
            if (r < 0) r = 0;
            if (r > w / 2) r = w / 2;
            if (r > h / 2) r = h / 2;
            double pts[80][2]; int np = 0;
            double cs[4][2] = {{x + w - r, y + r}, {x + w - r, y + h - r}, {x + r, y + h - r}, {x + r, y + r}};
            double as[4] = {-1.5707963267948966, 0.0, 1.5707963267948966, 3.1415926535897932};
            for (int ci = 0; ci < 4 && np < 70; ci++) for (int k = 0; k <= 4 && np < 80; k++) {
                double a = as[ci] + (1.5707963267948966 * k / 4.0);
                pts[np][0] = cs[ci][0] + cos(a) * r; pts[np][1] = cs[ci][1] + sin(a) * r; np++;
            }
            for (int k = 0; k < np; k++) {
                int j = (k + 1) % np;
                hv_edge_add(ed, &ne, pts[k][0], pts[k][1], pts[j][0], pts[j][1]);
            }
            curx = subx = pts[0][0]; cury = suby = pts[0][1]; have = 1; subopen = 0;
        } else if (op[0] == 'A') {
            double acx = hv_num_arg(vm, args, 0, 0), acy = hv_num_arg(vm, args, 1, 0), ar = hv_num_arg(vm, args, 2, 0);
            if (ar < 0) ar = -ar;
            double st = hv_num_arg(vm, args, 3, 0), en = hv_num_arg(vm, args, 4, 0);
            int acw = hv_num_arg(vm, args, 5, 0) != 0;
            double sweep = hv_arc_sweep(st, en, acw);
            double sx = acx + ar * cos(st), sy = acy + ar * sin(st);
            if (have) hv_edge_add(ed, &ne, curx, cury, sx, sy);
            else { subx = sx; suby = sy; subopen = 1; }
            double px = sx, py = sy;
            int n = (int)ceil(fabs(sweep) / 6.28318530717958647692 * 64.0);
            if (n < 2) n = 2;
            for (int k = 1; k <= n; k++) {
                double a = st + sweep * k / n;
                double nx = acx + ar * cos(a), ny = acy + ar * sin(a);
                hv_edge_add(ed, &ne, px, py, nx, ny); px = nx; py = ny;
            }
            curx = px; cury = py; have = 1;
        } else if (op[0] == 'E') {
            double ecx = hv_num_arg(vm, args, 0, 0), ecy = hv_num_arg(vm, args, 1, 0);
            double rx = hv_num_arg(vm, args, 2, 0), ry = hv_num_arg(vm, args, 3, 0);
            double rot = hv_num_arg(vm, args, 4, 0);
            double st = hv_num_arg(vm, args, 5, 0), en = hv_num_arg(vm, args, 6, 0);
            int acw = hv_num_arg(vm, args, 7, 0) != 0;
            if (rx < 0) rx = -rx;
            if (ry < 0) ry = -ry;
            double sweep = hv_arc_sweep(st, en, acw);
            double cr = cos(rot), sr = sin(rot);
            double lx = rx * cos(st), ly = ry * sin(st);
            double sx = ecx + lx * cr - ly * sr, sy = ecy + lx * sr + ly * cr;
            if (have) hv_edge_add(ed, &ne, curx, cury, sx, sy);
            else { subx = sx; suby = sy; subopen = 1; }
            double px = sx, py = sy;
            int n = (int)ceil(fabs(sweep) / 6.28318530717958647692 * 64.0);
            if (n < 2) n = 2;
            for (int k = 1; k <= n; k++) {
                double a = st + sweep * k / n;
                lx = rx * cos(a); ly = ry * sin(a);
                double nx = ecx + lx * cr - ly * sr, ny = ecy + lx * sr + ly * cr;
                hv_edge_add(ed, &ne, px, py, nx, ny); px = nx; py = ny;
            }
            curx = px; cury = py; have = 1;
        } else if (op[0] == 'T' && have) {
            double x1 = hv_num_arg(vm, args, 0, curx), y1 = hv_num_arg(vm, args, 1, cury);
            double x2 = hv_num_arg(vm, args, 2, x1), y2 = hv_num_arg(vm, args, 3, y1), r = hv_num_arg(vm, args, 4, 0);
            double v1x = curx - x1, v1y = cury - y1, v2x = x2 - x1, v2y = y2 - y1;
            double l1 = sqrt(v1x * v1x + v1y * v1y), l2 = sqrt(v2x * v2x + v2y * v2y);
            if (r <= 0 || l1 < 1e-9 || l2 < 1e-9) { hv_edge_add(ed, &ne, curx, cury, x1, y1); curx = x1; cury = y1; }
            else {
                v1x /= l1; v1y /= l1; v2x /= l2; v2y /= l2;
                double dot = v1x * v2x + v1y * v2y;
                if (dot > 0.999999 || dot < -0.999999) { hv_edge_add(ed, &ne, curx, cury, x1, y1); curx = x1; cury = y1; }
                else {
                    double ang = acos(dot > 1 ? 1 : (dot < -1 ? -1 : dot));
                    double d = r / tan(ang / 2.0);
                    double t1x = x1 + v1x * d, t1y = y1 + v1y * d, t2x = x1 + v2x * d, t2y = y1 + v2y * d;
                    double bx = v1x + v2x, by = v1y + v2y, bl = sqrt(bx * bx + by * by);
                    if (bl < 1e-9) { hv_edge_add(ed, &ne, curx, cury, x1, y1); curx = x1; cury = y1; }
                    else {
                        double cd = r / sin(ang / 2.0);
                        double ccx = x1 + bx / bl * cd, ccy = y1 + by / bl * cd;
                        hv_edge_add(ed, &ne, curx, cury, t1x, t1y);
                        double a1 = atan2(t1y - ccy, t1x - ccx), a2 = atan2(t2y - ccy, t2x - ccx);
                        double crs = cos(a1) * sin(a2) - sin(a1) * cos(a2), dt = cos(a1) * cos(a2) + sin(a1) * sin(a2);
                        double swp = atan2(crs, dt);
                        double px = t1x, py = t1y;
                        int n = 16;
                        for (int k = 1; k <= n; k++) {
                            double a = a1 + swp * k / n;
                            double nx = ccx + r * cos(a), ny = ccy + r * sin(a);
                            hv_edge_add(ed, &ne, px, py, nx, ny); px = nx; py = ny;
                        }
                        curx = px; cury = py;
                    }
                }
            }
        } else if (op[0] == 'Z' && have) {
            hv_edge_add(ed, &ne, curx, cury, subx, suby); curx = subx; cury = suby; subopen = 0;
        }
    }
    if (subopen && have && !for_stroke) hv_edge_add(ed, &ne, curx, cury, subx, suby);
    *out_ed = ed;
    return ne;
}

static void hv_path_polygon(VM *vm, HvCanvas *c, int ox, int oy, const double m[6], Value pathv,
                            HvPaint *paint, double extra_alpha, HvStroke *stroke) {
    HvEdge *ed = NULL;
    int ne = hv_path_edges(vm, pathv, stroke != NULL, &ed);
    if (ne <= 0) { free(ed); return; }
    if (stroke) {
        double *pxs = (double *)xmalloc(sizeof(double) * (size_t)(HV_MAX_EDGES + 1));
        double *pys = (double *)xmalloc(sizeof(double) * (size_t)(HV_MAX_EDGES + 1));
        int n = 0;
        for (int k = 0; k < ne; k++) {
            double ax, ay, bx, by;
            hv_map_point(m, ed[k].x0, ed[k].y0, &ax, &ay);
            hv_map_point(m, ed[k].x1, ed[k].y1, &bx, &by);
            double sx = ox + (int)floor(ax + 0.5), sy = oy + (int)floor(ay + 0.5);
            double ex = ox + (int)floor(bx + 0.5), ey = oy + (int)floor(by + 0.5);
            int connected = 1;
            if (n > 0 && (fabs(pxs[n - 1] - sx) > 0.01 || fabs(pys[n - 1] - sy) > 0.01)) connected = 0;
            int next_connected = 0;
            if (k + 1 < ne) {
                double nx, ny;
                hv_map_point(m, ed[k + 1].x0, ed[k + 1].y0, &nx, &ny);
                double nsx = ox + (int)floor(nx + 0.5), nsy = oy + (int)floor(ny + 0.5);
                if (fabs(nsx - ex) < 0.01 && fabs(nsy - ey) < 0.01) next_connected = 1;
            }
            if (n == 0 || !connected) {
                if (n > 0) hv_stroke_polyline(c, pxs, pys, n, 0, stroke, paint, extra_alpha);
                n = 0; pxs[n] = sx; pys[n] = sy; n++;
            }
            pxs[n] = ex; pys[n] = ey; n++;
            if (!next_connected) {
                int closed = (n > 2 && fabs(pxs[0] - pxs[n - 1]) < 0.01 && fabs(pys[0] - pys[n - 1]) < 0.01);
                if (closed) n--;
                hv_stroke_polyline(c, pxs, pys, n, closed, stroke, paint, extra_alpha);
                n = 0;
            }
        }
        if (n > 0) hv_stroke_polyline(c, pxs, pys, n, 0, stroke, paint, extra_alpha);
        free(pxs); free(pys);
    } else {
        double miny = 1e9, maxy = -1e9;
        HvEdge *me = (HvEdge *)xmalloc(sizeof(HvEdge) * (size_t)ne);
        for (int k = 0; k < ne; k++) {
            double ax, ay, bx, by;
            hv_map_point(m, ed[k].x0, ed[k].y0, &ax, &ay);
            hv_map_point(m, ed[k].x1, ed[k].y1, &bx, &by);
            me[k].x0 = ax; me[k].y0 = ay; me[k].x1 = bx; me[k].y1 = by;
            if (ay < miny) miny = ay;
            if (by < miny) miny = by;
            if (ay > maxy) maxy = ay;
            if (by > maxy) maxy = by;
        }
        int y0 = (int)floor(miny), y1 = (int)ceil(maxy);
        double xs[512]; int dirs[512];
        for (int yy = y0; yy <= y1; yy++) {
            double sy = yy + 0.5; int nx = 0;
            for (int k = 0; k < ne; k++) {
                double ay = me[k].y0, by = me[k].y1;
                if ((ay <= sy && by > sy) || (by <= sy && ay > sy)) {
                    if (nx < 512) {
                        xs[nx] = me[k].x0 + (sy - ay) / (by - ay) * (me[k].x1 - me[k].x0);
                        dirs[nx] = by > ay ? 1 : -1;
                        nx++;
                    }
                }
            }
            for (int a = 0; a < nx; a++) for (int b = a + 1; b < nx; b++) if (xs[b] < xs[a]) {
                double tx = xs[a]; xs[a] = xs[b]; xs[b] = tx;
                int td = dirs[a]; dirs[a] = dirs[b]; dirs[b] = td;
            }
            int wind = 0, painted = 0;
            double spanx = 0;
            for (int k = 0; k < nx; k++) {
                int before = wind; wind += dirs[k];
                if (before == 0 && wind != 0) spanx = xs[k];
                else if (before != 0 && wind == 0) {
                    int sx0 = ox + (int)floor(spanx + 0.5);
                    int sx1 = ox + (int)floor(xs[k] + 0.5);
                    for (int xx = sx0; xx < sx1; xx++) {
                        unsigned int rgb; double a;
                        hv_paint_sample(paint, (double)(xx - ox) + 0.5, sy, &rgb, &a);
                        hv_pixel_rgba(c, xx, oy + yy, rgb, a * extra_alpha);
                    }
                    painted = 1;
                }
            }
            if (painted) c->ops++;
        }
        free(me);
    }
    free(ed);
}

static void hv_clip_apply(VM *vm, HvCanvas *c, Value pv, const double m[6], int ox, int oy) {
    if (!c || !c->px || !c->clip_mask) return;
    HvEdge *ed = NULL;
    int ne = hv_path_edges(vm, pv, 0, &ed);
    if (ne <= 0) {
        free(ed);
        memset(c->clip_mask, 0, (size_t)c->w * (size_t)c->h);
        if (c->clip_x1 > c->clip_x0) c->clip_x0 = c->clip_x1;
        return;
    }
    HvEdge *me = (HvEdge *)xmalloc(sizeof(HvEdge) * (size_t)ne);
    double miny = 1e18, maxy = -1e18, minx = 1e18, maxx = -1e18;
    for (int k = 0; k < ne; k++) {
        double ax, ay, bx, by;
        hv_map_point(m, ed[k].x0, ed[k].y0, &ax, &ay);
        hv_map_point(m, ed[k].x1, ed[k].y1, &bx, &by);
        ax += ox; ay += oy; bx += ox; by += oy;
        me[k].x0 = ax; me[k].y0 = ay; me[k].x1 = bx; me[k].y1 = by;
        if (ay < miny) miny = ay;
        if (by < miny) miny = by;
        if (ay > maxy) maxy = ay;
        if (by > maxy) maxy = by;
        if (ax < minx) minx = ax;
        if (bx < minx) minx = bx;
        if (ax > maxx) maxx = ax;
        if (bx > maxx) maxx = bx;
    }
    unsigned char *tmp = (unsigned char *)xmalloc((size_t)c->w * (size_t)c->h);
    memset(tmp, 0, (size_t)c->w * (size_t)c->h);
    int y0 = (int)floor(miny), y1 = (int)ceil(maxy);
    if (y0 < 0) y0 = 0;
    if (y1 >= c->h) y1 = c->h - 1;
    double xs[512]; int dirs[512];
    for (int yy = y0; yy <= y1; yy++) {
        double sy = yy + 0.5; int nx = 0;
        for (int k = 0; k < ne; k++) {
            double ay = me[k].y0, by = me[k].y1;
            if ((ay <= sy && by > sy) || (by <= sy && ay > sy)) {
                if (nx < 512) {
                    xs[nx] = me[k].x0 + (sy - ay) / (by - ay) * (me[k].x1 - me[k].x0);
                    dirs[nx] = by > ay ? 1 : -1;
                    nx++;
                }
            }
        }
        for (int a = 0; a < nx; a++) for (int b = a + 1; b < nx; b++) if (xs[b] < xs[a]) {
            double tx = xs[a]; xs[a] = xs[b]; xs[b] = tx;
            int td = dirs[a]; dirs[a] = dirs[b]; dirs[b] = td;
        }
        int wind = 0; double spanx = 0;
        for (int k = 0; k < nx; k++) {
            int before = wind; wind += dirs[k];
            if (before == 0 && wind != 0) spanx = xs[k];
            else if (before != 0 && wind == 0) {
                int sx0 = (int)floor(spanx + 0.5);
                int sx1 = (int)floor(xs[k] + 0.5);
                if (sx0 < 0) sx0 = 0;
                if (sx1 > c->w) sx1 = c->w;
                unsigned char *row = tmp + (size_t)yy * (size_t)c->w;
                for (int xx = sx0; xx < sx1; xx++) row[xx] = 255;
            }
        }
    }
    size_t total = (size_t)c->w * (size_t)c->h;
    for (size_t i = 0; i < total; i++) c->clip_mask[i] = (c->clip_mask[i] && tmp[i]) ? 255 : 0;
    int bx0 = (int)floor(minx), by0 = (int)floor(miny);
    int bx1 = (int)ceil(maxx) + 1, by1 = (int)ceil(maxy) + 1;
    if (bx0 > c->clip_x0) c->clip_x0 = bx0;
    if (by0 > c->clip_y0) c->clip_y0 = by0;
    if (bx1 < c->clip_x1) c->clip_x1 = bx1;
    if (by1 < c->clip_y1) c->clip_y1 = by1;
    free(tmp);
    free(me);
    free(ed);
}

static void hv_replay_ops_depth(VM *vm, Value ctx, HvCanvas *cv, int ox, int oy, int cw, int ch, int depth);

static void hv_draw_image_replay(VM *vm, Value opv, Value args, const double m[6],
                                 HvCanvas *cv, int ox, int oy, double ga, int depth) {
    if (depth >= 4 || args.t != V_OBJ || args.u.o->type != OBJ_ARRAY || args.u.o->len < 3) return;
    Value img = args.u.o->items[0];
    if (img.t != V_OBJ) return;
    Value ictx = get_property(vm, img, "__ctx2d");
    if (ictx.t != V_OBJ) return;
    int iw = (int)value_to_number(get_property(vm, img, "width"));
    int ih = (int)value_to_number(get_property(vm, img, "height"));
    if (iw < 1 || ih < 1 || iw > 4096 || ih > 4096) return;
    HvCanvas src;
    hv_canvas_init(&src, iw, ih, 0, 0);
    hv_replay_ops_depth(vm, ictx, &src, 0, 0, iw, ih, depth + 1);
    double sx = 0, sy = 0, sw = iw, sh = ih, dx, dy, dw, dh;
    if (args.u.o->len >= 9) {
        sx = hv_num_arg(vm, args, 1, 0); sy = hv_num_arg(vm, args, 2, 0);
        sw = hv_num_arg(vm, args, 3, iw); sh = hv_num_arg(vm, args, 4, ih);
        dx = hv_num_arg(vm, args, 5, 0); dy = hv_num_arg(vm, args, 6, 0);
        dw = hv_num_arg(vm, args, 7, sw); dh = hv_num_arg(vm, args, 8, sh);
    } else {
        dx = hv_num_arg(vm, args, 1, 0); dy = hv_num_arg(vm, args, 2, 0);
        if (args.u.o->len >= 5) { dw = hv_num_arg(vm, args, 3, sw); dh = hv_num_arg(vm, args, 4, sh); }
        else { dw = sw; dh = sh; }
    }
    if (fabs(dw) < 1e-9 || fabs(dh) < 1e-9 || fabs(sw) < 1e-9 || fabs(sh) < 1e-9) { hv_canvas_free(&src); return; }
    double det = m[0] * m[3] - m[1] * m[2];
    if (fabs(det) < 1e-12) { hv_canvas_free(&src); return; }
    double x0 = dx < dx + dw ? dx : dx + dw, x1 = dx < dx + dw ? dx + dw : dx;
    double y0 = dy < dy + dh ? dy : dy + dh, y1 = dy < dy + dh ? dy + dh : dy;
    double corners[4][2] = {{x0,y0},{x1,y0},{x1,y1},{x0,y1}};
    double minx = 1e18, miny = 1e18, maxx = -1e18, maxy = -1e18;
    for (int i = 0; i < 4; i++) {
        double px, py; hv_map_point(m, corners[i][0], corners[i][1], &px, &py);
        px += ox; py += oy;
        if (px < minx) minx = px;
        if (px > maxx) maxx = px;
        if (py < miny) miny = py;
        if (py > maxy) maxy = py;
    }
    int bx0 = (int)floor(minx), by0 = (int)floor(miny), bx1 = (int)ceil(maxx), by1 = (int)ceil(maxy);
    if (bx0 < 0) bx0 = 0;
    if (by0 < 0) by0 = 0;
    if (bx1 > cv->w - 1) bx1 = cv->w - 1;
    if (by1 > cv->h - 1) by1 = cv->h - 1;
    if (bx0 < cv->clip_x0) bx0 = cv->clip_x0;
    if (bx1 >= cv->clip_x1) bx1 = cv->clip_x1 - 1;
    if (by0 < cv->clip_y0) by0 = cv->clip_y0;
    if (by1 >= cv->clip_y1) by1 = cv->clip_y1 - 1;
    double inv = 1.0 / det;
    for (int py = by0; py <= by1; py++) for (int px = bx0; px <= bx1; px++) {
        double qx = px + 0.5 - ox - m[4], qy = py + 0.5 - oy - m[5];
        double ux = (m[3] * qx - m[2] * qy) * inv;
        double uy = (-m[1] * qx + m[0] * qy) * inv;
        if (ux < x0 || ux > x1 || uy < y0 || uy > y1) continue;
        double fu = (ux - dx) / dw, fv = (uy - dy) / dh;
        int tx = (int)floor((sx + fu * sw) * src.w / (double)iw);
        int ty = (int)floor((sy + fv * sh) * src.h / (double)ih);
        if (tx < 0 || ty < 0 || tx >= src.w || ty >= src.h) continue;
        unsigned char *sp = src.px + ((size_t)ty * (size_t)src.w + (size_t)tx) * 4;
        if (sp[3] == 0) continue;
        unsigned int rgb = ((unsigned int)sp[0] << 16) | ((unsigned int)sp[1] << 8) | sp[2];
        hv_pixel_rgba(cv, px, py, rgb, (sp[3] / 255.0) * ga);
    }
    hv_canvas_free(&src);
}

static void hv_replay_ops_depth(VM *vm, Value ctx, HvCanvas *cv, int ox, int oy, int cw, int ch, int depth) {
    if (ctx.t != V_OBJ || depth > 4) return;
    Value opsv = get_property(vm, ctx, "__ops");
    if (opsv.t != V_OBJ || opsv.u.o->type != OBJ_ARRAY) return;
    int old0 = cv->clip_x0, old1 = cv->clip_y0, old2 = cv->clip_x1, old3 = cv->clip_y1;
    int oldcomp = cv->comp;
    cv->comp = 0;
    size_t mask_bytes = (size_t)cv->w * (size_t)cv->h;
    unsigned char *saved_mask = NULL;
    if (cv->clip_mask) {
        saved_mask = (unsigned char *)xmalloc(mask_bytes);
        memcpy(saved_mask, cv->clip_mask, mask_bytes);
    }
    if (cw > 0 && ch > 0) {
        cv->clip_x0 = ox < 0 ? 0 : ox; cv->clip_y0 = oy < 0 ? 0 : oy;
        cv->clip_x1 = ox + cw > cv->w ? cv->w : ox + cw; cv->clip_y1 = oy + ch > cv->h ? cv->h : oy + ch;
        if (cv->clip_mask && (ox != 0 || oy != 0 || cw != cv->w || ch != cv->h)) {
            for (int yy = 0; yy < cv->h; yy++) for (int xx = 0; xx < cv->w; xx++)
                if (xx < cv->clip_x0 || yy < cv->clip_y0 || xx >= cv->clip_x1 || yy >= cv->clip_y1)
                    cv->clip_mask[(size_t)yy * (size_t)cv->w + (size_t)xx] = 0;
        }
    }
    int clip_stack[64][4]; int sp = 0;
    unsigned char *mask_stack[64]; memset(mask_stack, 0, sizeof(mask_stack));
    Obj *arr = opsv.u.o;
    for (int i = 0; i < arr->len; i++) {
        Value opv = arr->items[i];
        if (opv.t != V_OBJ) continue;
        int op = (int)value_to_number(get_property(vm, opv, "op"));
        if (op == B_CTX_SAVE) {
            if (sp < 64) {
                clip_stack[sp][0] = cv->clip_x0; clip_stack[sp][1] = cv->clip_y0; clip_stack[sp][2] = cv->clip_x1; clip_stack[sp][3] = cv->clip_y1;
                if (cv->clip_mask) {
                    mask_stack[sp] = (unsigned char *)xmalloc(mask_bytes);
                    memcpy(mask_stack[sp], cv->clip_mask, mask_bytes);
                }
                sp++;
            }
            continue;
        }
        if (op == B_CTX_RESTORE) {
            if (sp > 0) {
                sp--;
                cv->clip_x0 = clip_stack[sp][0]; cv->clip_y0 = clip_stack[sp][1]; cv->clip_x1 = clip_stack[sp][2]; cv->clip_y1 = clip_stack[sp][3];
                if (mask_stack[sp] && cv->clip_mask) { memcpy(cv->clip_mask, mask_stack[sp], mask_bytes); free(mask_stack[sp]); mask_stack[sp] = NULL; }
            }
            continue;
        }
        if (op == B_CTX_CLIP) {
            Value pv = get_property(vm, opv, "path");
            double m[6]; hv_get_matrix(vm, opv, m);
            hv_clip_apply(vm, cv, pv, m, ox, oy);
            continue;
        }
        Value args = get_property(vm, opv, "args");
        double m[6]; hv_get_matrix(vm, opv, m);
        double ga = value_to_number(get_property(vm, opv, "globalAlpha"));
        if (!(ga >= 0)) ga = 0;
        if (ga > 1) ga = 1;
        Value gcvv = get_property(vm, opv, "globalCompositeOperation");
        cv->comp = hv_comp_code((gcvv.t == V_STR && gcvv.u.s) ? gcvv.u.s : "source-over");
        if (op == B_CTX_FILLRECT || op == B_CTX_STROKERECT || op == B_CTX_CLEARRECT) {
            double x = hv_num_arg(vm, args, 0, 0), y = hv_num_arg(vm, args, 1, 0), w = hv_num_arg(vm, args, 2, 0), h = hv_num_arg(vm, args, 3, 0);
            if (op == B_CTX_CLEARRECT) {
                int rx = ox + (int)floor(x + m[4] + 0.5), ry = oy + (int)floor(y + m[5] + 0.5);
                hv_clear_rect(cv, rx, ry, (int)floor(w + 0.5), (int)floor(h + 0.5));
            } else if (op == B_CTX_FILLRECT) {
                HvPaint paint; hv_paint_from_prop(vm, opv, "fillStyle", 0x000000, m, ox, oy, &paint);
                hv_ctx_fill_rect(cv, ox, oy, m, x, y, w, h, &paint, ga);
            } else {
                HvPaint spaint; hv_paint_from_prop(vm, opv, "strokeStyle", 0x000000, m, ox, oy, &spaint);
                HvStroke sst; hv_stroke_from_op(vm, opv, &sst);
                hv_ctx_stroke_rect_paint(cv, ox, oy, m, x, y, w, h, &sst, &spaint, ga);
            }
        } else if (op == B_CTX_FILLTEXT || op == B_CTX_STROKETEXT) {
            Value tv = (args.t == V_OBJ && args.u.o->len > 0) ? args.u.o->items[0] : v_undef();
            char *text = value_to_cstring(vm, tv);
            double x = hv_num_arg(vm, args, 1, 0), y = hv_num_arg(vm, args, 2, 0);
            HvPaint paint; hv_paint_from_prop(vm, opv, op == B_CTX_FILLTEXT ? "fillStyle" : "strokeStyle", 0x000000, m, ox, oy, &paint);
            double fs = 10.0;
            Value fv = get_property(vm, opv, "font");
            if (fv.t == V_STR && fv.u.s) { const char *px = strstr(fv.u.s, "px"); if (px) { double v = atof(fv.u.s); if (v > 0) fs = v; } }
            double scale = fs / 7.0; if (scale > 6) scale = 6;
            double px, py; hv_map_point(m, x, y, &px, &py);
            Value al = get_property(vm, opv, "textAlign");
            double tw = text ? strlen(text) * 6.0 * scale : 0;
            if (al.t == V_STR && al.u.s) {
                if (!strcmp(al.u.s, "center")) px -= tw / 2;
                else if (!strcmp(al.u.s, "right") || !strcmp(al.u.s, "end")) px -= tw;
            }
            hv_draw_text_paint(cv, ox + (int)px, oy + (int)(py - 7 * scale), text ? text : "", scale, &paint, ga);
            free(text);
        } else if (op == B_CTX_FILL || op == B_CTX_STROKE) {
            Value pv = get_property(vm, opv, "path");
            HvPaint paint;
            if (op == B_CTX_FILL) {
                hv_paint_from_prop(vm, opv, "fillStyle", 0x000000, m, ox, oy, &paint);
                hv_path_polygon(vm, cv, ox, oy, m, pv, &paint, ga, NULL);
            } else {
                hv_paint_from_prop(vm, opv, "strokeStyle", 0x000000, m, ox, oy, &paint);
                HvStroke sst; hv_stroke_from_op(vm, opv, &sst);
                hv_path_polygon(vm, cv, ox, oy, m, pv, &paint, ga, &sst);
            }
        } else if (op == B_CTX_DRAWIMAGE) {
            hv_draw_image_replay(vm, opv, args, m, cv, ox, oy, ga, depth);
        } else if (op == B_CTX_PUTIMAGEDATA) {
            Value img = (args.t == V_OBJ && args.u.o->len > 0) ? args.u.o->items[0] : v_undef();
            int dx = (int)hv_num_arg(vm, args, 1, 0), dy = (int)hv_num_arg(vm, args, 2, 0);
            if (img.t == V_OBJ) {
                int iw = (int)value_to_number(get_property(vm, img, "width"));
                int ih = (int)value_to_number(get_property(vm, img, "height"));
                Value dv = get_property(vm, img, "data");
                if (dv.t == V_OBJ && dv.u.o->type == OBJ_ARRAY && iw > 0 && ih > 0) {
                    Obj *d = dv.u.o;
                    for (int yy = 0; yy < ih; yy++) for (int xx = 0; xx < iw; xx++) {
                        int si = (yy * iw + xx) * 4; if (si + 3 >= d->len) continue;
                        unsigned char r = (unsigned char)value_to_number(d->items[si]), g = (unsigned char)value_to_number(d->items[si+1]), b = (unsigned char)value_to_number(d->items[si+2]);
                        double a = value_to_number(d->items[si+3]) / 255.0;
                        unsigned int rgb = (unsigned int)((r << 16) | (g << 8) | b);
                        int px = ox + dx + xx, py = oy + dy + yy;
                        hv_pixel_rgba(cv, px, py, rgb, a);
                    }
                }
            }
        }
    }
    for (int i = 0; i < sp; i++) free(mask_stack[i]);
    if (saved_mask && cv->clip_mask) { memcpy(cv->clip_mask, saved_mask, mask_bytes); }
    free(saved_mask);
    cv->clip_x0 = old0; cv->clip_y0 = old1; cv->clip_x1 = old2; cv->clip_y1 = old3;
    cv->comp = oldcomp;
}

static void hv_replay_ops(VM *vm, Value ctx, HvCanvas *cv, int ox, int oy, int cw, int ch) {
    hv_replay_ops_depth(vm, ctx, cv, ox, oy, cw, ch, 0);
}
static int hv_num_prop(VM *vm, Value node, const char *key, int fallback);
static int hv_bool_prop(VM *vm, Value node, const char *key);
static Value hv_child_nodes(VM *vm, Value node);
static int hv_render_children(VM *vm, Value node, HvCanvas *cv, int x, int y, int w);

static int hv_num_prop(VM *vm, Value node, const char *key, int fallback) {
    Value v = get_property(vm, node, key);
    if (v.t == V_NUM) return (int)v.u.n;
    if (v.t == V_STR && v.u.s && v.u.s[0]) {
        char *end = NULL;
        double d = strtod(v.u.s, &end);
        if (end != v.u.s) return (int)d;
    }
    return fallback;
}

static int hv_bool_prop(VM *vm, Value node, const char *key) {
    Value v = get_property(vm, node, key);
    return value_to_bool(v) ? 1 : 0;
}

static Value hv_child_nodes(VM *vm, Value node) {
    return get_property(vm, node, "childNodes");
}

static char *hv_text_content(VM *vm, Value node) {
    Value t = get_property(vm, node, "textContent");
    if (t.t == V_UNDEF || t.t == V_NULL) return xstrdup("");
    return value_to_cstring(vm, t);
}

static int hv_style_str(VM *vm, Value node, const char *prop, char *out, int cap) {
    if (out && cap > 0) out[0] = 0;
    Value st = get_property(vm, node, "style");
    if (st.t != V_OBJ) return 0;
    Value fn = get_property(vm, st, "getPropertyValue");
    if (fn.t != V_OBJ || (fn.u.o->type != OBJ_NATIVE && fn.u.o->type != OBJ_FUNC)) return 0;
    Value a[1] = { v_str(prop) };
    Value r = call_value(vm, fn, st, 1, a);
    if (r.t == V_STR && r.u.s && r.u.s[0]) {
        if (out && cap > 0) snprintf(out, (size_t)cap, "%s", r.u.s);
        return 1;
    }
    return 0;
}

static int hv_parse_dim(const char *s, int basis, int *ok) {
    *ok = 0;
    if (!s || !*s) return 0;
    while (*s && isspace((unsigned char)*s)) s++;
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s) return 0;
    while (*end && isspace((unsigned char)*end)) end++;
    if (*end == '%') { *ok = 1; return (int)floor(v * (double)basis / 100.0 + 0.5); }
    if (*end == 'e' || *end == 'E') end++;
    *ok = 1;
    return (int)floor(v + 0.5);
}

static int hv_style_dim(VM *vm, Value node, const char *prop, int basis, int fallback) {
    char buf[128];
    if (!hv_style_str(vm, node, prop, buf, sizeof(buf))) return fallback;
    int ok = 0;
    int v = hv_parse_dim(buf, basis, &ok);
    return ok ? v : fallback;
}

static void hv_style_edges(VM *vm, Value node, const char *prop, int e[4]) {
    e[0] = e[1] = e[2] = e[3] = 0;
    char buf[160];
    if (!hv_style_str(vm, node, prop, buf, sizeof(buf))) return;
    char *tok[4]; int nt = 0;
    char *p = buf;
    while (*p && nt < 4) {
        while (*p && (isspace((unsigned char)*p) || *p == ',')) p++;
        if (!*p) break;
        tok[nt++] = p;
        while (*p && !isspace((unsigned char)*p) && *p != ',') p++;
        if (*p) *p++ = 0;
    }
    if (nt == 0) return;
    int v[4] = {0,0,0,0};
    for (int i = 0; i < nt; i++) { int ok = 0; v[i] = hv_parse_dim(tok[i], 0, &ok); }
    if (nt == 1) { e[0]=e[1]=e[2]=e[3]=v[0]; }
    else if (nt == 2) { e[0]=e[2]=v[0]; e[1]=e[3]=v[1]; }
    else if (nt == 3) { e[0]=v[0]; e[1]=e[3]=v[1]; e[2]=v[2]; }
    else { e[0]=v[0]; e[1]=v[1]; e[2]=v[2]; e[3]=v[3]; }
}



/* Wrap and draw a paragraph. cv==NULL measures only. Returns total height. */
static int hv_render_text_block(HvCanvas *cv, const char *tx, int x, int y, int width,
                                double scale, unsigned int rgb, double alpha, int align, int lineh) {
    if (!tx || !*tx) return 0;
    if (width < 1) width = 1;
    if (lineh < 1) lineh = (int)(8 * scale) + 6;
    int total = 0;
    const char *p = tx;
    while (*p) {
        if (*p == '\n') { total += lineh; p++; continue; }
        const char *start = p;
        const char *last_break = NULL;
        int linew = 0;
        while (*p && *p != '\n') {
            unsigned char c = (unsigned char)*p;
            int adv = 0;
            if (c < 128) adv = (int)(6 * scale);
            else {
                int n = 1;
                if ((c & 0xE0) == 0xC0) n = 2; else if ((c & 0xF0) == 0xE0) n = 3; else if ((c & 0xF8) == 0xF0) n = 4;
                int ok = 1; for (int k = 1; k < n; k++) if (((unsigned char)p[k] & 0xC0) != 0x80) { ok = 0; break; }
                adv = (int)(7 * scale); if (!ok) adv = (int)(6 * scale);
            }
            if (linew + adv > width && p > start) break;
            if (c == ' ' || c == '-' || c == '/') last_break = p + 1;
            linew += adv;
            if (c >= 128) {
                int n = 1;
                if ((c & 0xE0) == 0xC0) n = 2; else if ((c & 0xF0) == 0xE0) n = 3; else if ((c & 0xF8) == 0xF0) n = 4;
                int ok = 1; for (int k = 1; k < n; k++) if (((unsigned char)p[k] & 0xC0) != 0x80) { ok = 0; break; }
                p += ok ? n : 1;
            } else p++;
        }
        if (*p != '\n' && *p != 0 && last_break && last_break > start && last_break < p) p = last_break;
        const char *end = p;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        if (cv && end > start) {
            int len = (int)(end - start);
            char *line = (char *)xmalloc((size_t)len + 1);
            memcpy(line, start, (size_t)len); line[len] = 0;
            int lw = 0;
            for (const unsigned char *q = (const unsigned char *)line; *q; ) {
                int adv = (int)((*q >= 128) ? 7 * scale : 6 * scale);
                if (*q >= 128) {
                    int n = 1; if ((*q & 0xE0) == 0xC0) n = 2; else if ((*q & 0xF0) == 0xE0) n = 3; else if ((*q & 0xF8) == 0xF0) n = 4;
                    q += n;
                } else q++;
                lw += adv;
            }
            int dx = x;
            if (align == 1) dx = x + (width - lw) / 2;
            else if (align == 2) dx = x + width - lw;
            if (dx < x) dx = x;
            hv_draw_text(cv, dx, y + total, line, scale, rgb, alpha);
            free(line);
        }
        total += lineh;
        if (*p == '\n') p++;
        else if (*p && p == start) {
            unsigned char c = (unsigned char)*p;
            int n = 1; if ((c & 0xE0) == 0xC0) n = 2; else if ((c & 0xF0) == 0xE0) n = 3; else if ((c & 0xF8) == 0xF0) n = 4;
            p += n;
        }
    }
    return total;
}

static int hv_style_align(VM *vm, Value node) {
    char buf[48];
    if (!hv_style_str(vm, node, "text-align", buf, sizeof(buf))) return 0;
    if (!strcasecmp(buf, "center")) return 1;
    if (!strcasecmp(buf, "right") || !strcasecmp(buf, "end")) return 2;
    return 0;
}

static int hv_style_len(VM *vm, Value node, const char *prop, int fallback) {
    Value st = get_property(vm, node, "style");
    if (st.t != V_OBJ) return fallback;
    Value fn = get_property(vm, st, "getPropertyValue");
    if (fn.t != V_OBJ || (fn.u.o->type != OBJ_NATIVE && fn.u.o->type != OBJ_FUNC)) return fallback;
    Value a[1] = { v_str(prop) };
    Value r = call_value(vm, fn, st, 1, a);
    if (r.t == V_STR && r.u.s && r.u.s[0]) { double d = strtod(r.u.s, NULL); if (d > 0) return (int)d; }
    return fallback;
}

static int hv_style_color(VM *vm, Value node, const char *prop, unsigned int fallback, int *found) {
    Value st = get_property(vm, node, "style");
    *found = 0;
    if (st.t != V_OBJ) return (int)fallback;
    Value fn = get_property(vm, st, "getPropertyValue");
    if (fn.t != V_OBJ || (fn.u.o->type != OBJ_NATIVE && fn.u.o->type != OBJ_FUNC)) return (int)fallback;
    Value a[1] = { v_str(prop) };
    Value r = call_value(vm, fn, st, 1, a);
    if (r.t == V_STR && r.u.s && r.u.s[0]) {
        unsigned int rgb; double al;
        if (hv_parse_color(r.u.s, &rgb, &al)) { *found = 1; return (int)rgb; }
    }
    return (int)fallback;
}

static int hv_render_children_flex(VM *vm, Value node, HvCanvas *cv, int x, int y, int w);

static int hv_render_element(VM *vm, Value node, HvCanvas *cv, int x, int y, int availw) {
    char *tag = value_to_cstring(vm, get_property(vm, node, "tagName"));
    if (!tag) return 0;
    int used = 0;
    if (!strcasecmp(tag, "script") || !strcasecmp(tag, "style") || !strcasecmp(tag, "head") ||
        !strcasecmp(tag, "meta") || !strcasecmp(tag, "link") || !strcasecmp(tag, "title")) {
        free(tag);
        return 0;
    }
    if (!strcasecmp(tag, "hiview")) {
        int w = hv_num_prop(vm, node, "width", 300);
        int h = hv_num_prop(vm, node, "height", 150);
        int sw = hv_style_len(vm, node, "width", 0), sh = hv_style_len(vm, node, "height", 0);
        if (sw > 0) w = sw;
        if (sh > 0) h = sh;
        if (w > availw) w = availw;
        if (w < 16) w = 16;
        if (h < 16) h = 16;
        char *design = value_to_cstring(vm, get_property(vm, node, "design"));
        int dark = design && !strcasecmp(design, "dark");
        free(design);
        unsigned int bg = dark ? 0x141c26 : 0xf4f7fb;
        unsigned int fg = dark ? 0x79b8ff : 0x5b7fa6;
        unsigned int mid = dark ? 0x2e5c94 : 0xcbd9e8;
        int bgf = 0, cfg = 0;
        unsigned int styled_bg = (unsigned int)hv_style_color(vm, node, "background-color", bg, &bgf);
        unsigned int styled_fg = (unsigned int)hv_style_color(vm, node, "color", fg, &cfg);
        if (bgf) { bg = styled_bg; fg = styled_fg; mid = styled_bg; }
        if (cfg) fg = styled_fg;
        hv_fill_rect(cv, x, y, w, h, bg);
        hv_stroke_rect(cv, x, y, w, h, 2, fg);
        Value ctx = get_property(vm, node, "__ctx2d");
        int has_pixels = 0;
        if (ctx.t == V_OBJ) {
            Value opsv = get_property(vm, ctx, "__ops");
            has_pixels = opsv.t == V_OBJ && opsv.u.o && opsv.u.o->len > 0;
            if (has_pixels) hv_replay_ops(vm, ctx, cv, x, y, w, h);
        }
        if (!has_pixels) {
            hv_fill_rect(cv, x + 6, y + 6, w - 12, 18, mid);
            hv_draw_text(cv, x + 10, y + 10, "Hiview", 1.2, dark ? 0xdbeafe : 0xffffff, 1.0);
            hv_fill_rect(cv, x + 10, y + 34, w - 20, 6, fg);
            hv_fill_rect(cv, x + 10, y + 48, w > 60 ? w - 44 : 8, 6, fg);
            hv_stroke_rect(cv, x + 8, y + 64, w - 16, h > 90 ? h - 72 : 8, 1, fg);
        }
        int child_h = 0;
        Value ch = hv_child_nodes(vm, node);
        if (ch.t == V_OBJ && ch.u.o && ch.u.o->len > 0) {
            child_h = hv_render_children(vm, node, cv, x, y + h + 6, w);
        }
        used = h + (child_h > 0 ? 6 + child_h : 0) + 8;
    } else if (!strcasecmp(tag, "himeter")) {
        int w = hv_num_prop(vm, node, "width", 300);
        int h = hv_num_prop(vm, node, "height", 24);
        if (w > availw) w = availw;
        if (w < 24) w = 24;
        if (h < 8) h = 8;
        if (h > 100) h = 100;
        int val = hv_num_prop(vm, node, "value", 60);
        int max = hv_num_prop(vm, node, "max", 100);
        if (max <= 0) max = 100;
        if (val < 0) val = 0;
        if (val > max) val = max;
        hv_fill_rect(cv, x, y, w, h, 0xe8edf2);
        hv_stroke_rect(cv, x, y, w, h, 2, 0x34495e);
        int fillw = (int)(((long long)(w - 4) * val) / max);
        if (fillw > 0) hv_fill_rect(cv, x + 2, y + 2, fillw, h - 4, 0x2e8b57);
        char label[48]; snprintf(label, sizeof(label), "%d/%d", val, max);
        if (w >= 80 && h >= 14) hv_draw_text(cv, x + 8, y + (h - 10) / 2, label, 1.0, 0x1f2d3a, 1.0);
        used = h + 8;
    } else if (!strcasecmp(tag, "hipicker")) {
        int w = hv_num_prop(vm, node, "width", 300);
        int h = hv_num_prop(vm, node, "height", 150);
        if (w > availw) w = availw;
        if (w < 24) w = 24;
        if (h < 16) h = 16;
        hv_fill_rect(cv, x, y, w, h, 0xf4f6f8);
        hv_stroke_rect(cv, x, y, w, h, 2, 0x5d6d7e);
        int colw = (w - 12) / 3;
        for (int i = 0; i < 3; i++) {
            int cx = x + 6 + i * (colw + 3);
            hv_fill_rect(cv, cx, y + 10, colw, 16, 0x9fb6cd);
            hv_fill_rect(cv, cx, y + 34, colw, h - 44, (i == 1) ? 0xd6e4f0 : 0xffffff);
            hv_stroke_rect(cv, cx, y + 34, colw, h - 44, 1, 0x9fb6cd);
        }
        int sel = hv_num_prop(vm, node, "selectedIndex", 0);
        if (sel < 0) sel = 0;
        if (sel > 2) sel = 2;
        int sx = x + 6 + sel * (colw + 3);
        hv_stroke_rect(cv, sx + 1, y + 35, colw - 2, h - 46, 2, 0x2e8b57);
        used = h + 8;
    } else if (!strcasecmp(tag, "hihand")) {
        int w = hv_num_prop(vm, node, "width", 120);
        int h = hv_num_prop(vm, node, "height", 120);
        if (w > availw) w = availw;
        if (w < 32) w = 32;
        if (h < 32) h = 32;
        int cx = x + w / 2;
        int cy = y + h / 2;
        int r = (w < h ? w : h) / 2 - 2;
        if (r < 8) r = 8;
        int val = hv_num_prop(vm, node, "value", 0);
        int min = hv_num_prop(vm, node, "min", 0);
        int max = hv_num_prop(vm, node, "max", 100);
        if (max <= min) max = min + 1;
        if (val < min) val = min;
        if (val > max) val = max;
        hv_fill_circle(cv, cx, cy, r, 0x2c3e50);
        hv_fill_circle(cv, cx, cy, r - 4, 0xecf0f1);
        double ratio = (double)(val - min) / (double)(max - min);
        double ang = -1.5707963267948966 + ratio * 6.283185307179586;
        for (int k = 0; k < r - 8; k++) {
            int px = cx + (int)(cos(ang) * k);
            int py = cy + (int)(sin(ang) * k);
            hv_fill_circle(cv, px, py, 2, 0xe74c3c);
        }
        hv_fill_circle(cv, cx, cy, 4, 0x34495e);
        used = h + 8;
    } else if (!strcasecmp(tag, "hiparamlist")) {
        int start_y = y;
        hv_fill_rect(cv, x, y, availw, 2, 0x7f8c8d);
        y += 6;
        y += hv_render_children(vm, node, cv, x + 8, y, availw - 16);
        hv_fill_rect(cv, x, y + 2, availw, 2, 0x7f8c8d);
        used = (y + 4) - start_y;
    } else if (!strcasecmp(tag, "hiparam")) {
        int w = availw < 260 ? availw : 260;
        hv_fill_rect(cv, x, y, w, 22, 0xdbe7f1);
        hv_stroke_rect(cv, x, y, w, 22, 1, 0x7f9db9);
        char *nm = value_to_cstring(vm, get_property(vm, node, "name"));
        char *vl = value_to_cstring(vm, get_property(vm, node, "value"));
        if (nm && *nm) hv_draw_text(cv, x + 6, y + 7, nm, 1.0, 0x243746, 1.0);
        else hv_fill_rect(cv, x + 6, y + 7, 60, 8, 0x4a6f8f);
        hv_fill_rect(cv, x + 76, y + 3, w - 88, 16, 0xffffff);
        if (vl && *vl) hv_draw_text(cv, x + 80, y + 7, vl, 1.0, 0x243746, 1.0);
        else hv_fill_rect(cv, x + 80, y + 7, w - 96, 8, 0x9fb6cd);
        free(nm); free(vl);
        used = 28;
    } else if (!strcasecmp(tag, "hiitem")) {
        int sel = hv_bool_prop(vm, node, "selected") || hv_bool_prop(vm, node, "defaultSelected");
        hv_fill_rect(cv, x, y, availw, 24, sel ? 0x3a7bd5 : 0xeef3f8);
        hv_stroke_rect(cv, x, y, availw, 24, 1, 0x9aaec2);
        hv_fill_rect(cv, x + 6, y + 7, 10, 10, sel ? 0xffffff : 0x3a7bd5);
        char *tx = hv_text_content(vm, node);
        if (tx && *tx) hv_draw_text(cv, x + 24, y + 8, tx, 1.1, sel ? 0xffffff : 0x5d6d7e, 1.0);
        else hv_fill_rect(cv, x + 24, y + 8, availw - 36, 8, sel ? 0xffffff : 0x5d6d7e);
        free(tx);
        used = 28;
        } else {
        /* Generic block box: style width/height, margin, padding, border,
         * background, wrapped/aligned text and vertical or flex children. */
        Value ch = hv_child_nodes(vm, node);
        int is_container = ch.t == V_OBJ && ch.u.o && ch.u.o->len > 0 && ch.u.o->type == OBJ_ARRAY;
        int elem_children = 0;
        if (is_container) {
            for (int i = 0; i < ch.u.o->len; i++) {
                Value c = ch.u.o->items[i];
                if (c.t != V_OBJ) continue;
                Value nt = get_property(vm, c, "nodeType");
                if (nt.t == V_NUM && (int)nt.u.n == 1) elem_children++;
            }
        }
        int mg[4], pd[4], bd[4];
        hv_style_edges(vm, node, "margin", mg);
        hv_style_edges(vm, node, "padding", pd);
        hv_style_edges(vm, node, "border-width", bd);
        {
            const char *mn[4] = { "margin-top", "margin-right", "margin-bottom", "margin-left" };
            const char *pn[4] = { "padding-top", "padding-right", "padding-bottom", "padding-left" };
            const char *bn[4] = { "border-top-width", "border-right-width", "border-bottom-width", "border-left-width" };
            for (int k = 0; k < 4; k++) {
                int v = hv_style_dim(vm, node, mn[k], 0, -1); if (v >= 0) mg[k] = v;
                v = hv_style_dim(vm, node, pn[k], 0, -1); if (v >= 0) pd[k] = v;
                v = hv_style_dim(vm, node, bn[k], 0, -1); if (v >= 0) bd[k] = v;
            }
        }
        {
            char bbuf[64];
            if (hv_style_str(vm, node, "border", bbuf, sizeof(bbuf))) {
                int ok = 0; int bv = hv_parse_dim(bbuf, 0, &ok);
                if (ok && bv > 0) { for (int k = 0; k < 4; k++) if (bd[k] <= 0) bd[k] = bv; }
            }
        }
        int sw = hv_style_dim(vm, node, "width", availw, 0);
        int sh = hv_style_dim(vm, node, "height", 0, 0);
        if (sw <= 0) sw = availw;
        if (sw > availw) sw = availw;
        if (sw < 8) sw = 8;
        int left = x + mg[3];
        if (left + sw > x + availw) { sw = x + availw - left; if (sw < 8) { sw = 8; left = x; } }
        int top = y + mg[0];
        int bw = bd[0] > 0 ? bd[0] : 0;
        if (bd[1] > bw) bw = bd[1];
        if (bd[2] > bw) bw = bd[2];
        if (bd[3] > bw) bw = bd[3];
        int pl = pd[3], pr = pd[1], pt = pd[0], pb = pd[2];
        int contentw = sw - pl - pr - 2 * bw;
        if (contentw < 4) contentw = 4;
        int bgf = 0, cf = 0, bcf = 0;
        int bgc = hv_style_color(vm, node, "background-color", 0xdbe7f1, &bgf);
        int fgc = hv_style_color(vm, node, "color", 0x1f2d3a, &cf);
        int bdc = hv_style_color(vm, node, "border-color", 0x9aaec2, &bcf);
        char *tx = hv_text_content(vm, node);
        int has_text = tx && *tx;
        int scale = 2;
        {
            char fsbuf[48];
            if (hv_style_str(vm, node, "font-size", fsbuf, sizeof(fsbuf))) {
                int ok = 0; int fs = hv_parse_dim(fsbuf, 0, &ok);
                if (ok && fs > 0) scale = fs >= 26 ? 3 : (fs >= 16 ? 2 : 1);
            } else if (!strcasecmp(tag, "span") || !strcasecmp(tag, "label")) scale = 1;
            else if (!strcasecmp(tag, "h1")) scale = 3;
        }
        int lineh = (int)(8 * scale) + 6;
        {
            char lhb[48];
            if (hv_style_str(vm, node, "line-height", lhb, sizeof(lhb))) {
                int ok = 0; int lh = hv_parse_dim(lhb, 0, &ok);
                if (ok && lh >= (int)(7 * scale)) lineh = lh;
            }
        }
        int align = hv_style_align(vm, node);
        int text_only = has_text && elem_children == 0;
        int text_h = text_only ? hv_render_text_block(NULL, tx, 0, 0, contentw, (double)scale, 0, 1.0, align, lineh) : 0;
        int content_h = text_h;
        int has_bg = bgf || bw > 0 || bcf;
        int draw_tag_chip = 0;
        if (!has_text && elem_children == 0 && !bgf && bw == 0 && !bcf && (sh > 0 || sw < availw)) {
            draw_tag_chip = 1;
            if (sh <= 0) sh = 20;
        }
        int boxh = sh > 0 ? sh : (pt + pb + 2 * bw + (text_only ? text_h : (is_container ? 24 * elem_children : 0)));
        if (has_bg && boxh > 0) {
            if (bgf || sh > 0) hv_fill_rect(cv, left, top, sw, boxh, (unsigned int)bgc);
            if (bw > 0 || bcf) hv_stroke_rect(cv, left, top, sw, boxh, bw > 0 ? bw : 1, (unsigned int)bdc);
        }
        int cx = left + bw + pl;
        int cy = top + bw + pt;
        if (text_only) {
            hv_render_text_block(cv, tx, cx, cy, contentw, (double)scale,
                                 cf ? (unsigned int)fgc : 0x1f2d3a, 1.0, align, lineh);
            content_h = text_h;
        } else if (is_container) {
            char disp[48];
            int flex_row = 0;
            if (hv_style_str(vm, node, "display", disp, sizeof(disp))) {
                if (!strcasecmp(disp, "flex") || !strcasecmp(disp, "inline-flex")) {
                    flex_row = 1;
                    if (hv_style_str(vm, node, "flex-direction", disp, sizeof(disp)) && !strcasecmp(disp, "column")) flex_row = 0;
                }
            }
            if (flex_row) content_h = hv_render_children_flex(vm, node, cv, cx, cy, contentw);
            else content_h = hv_render_children(vm, node, cv, cx, cy, contentw);
        } else if (draw_tag_chip) {
            hv_fill_rect(cv, left, top, sw, boxh, (unsigned int)(bgf ? bgc : 0xdbe7f1));
            if (bw > 0 || bcf) hv_stroke_rect(cv, left, top, sw, boxh, bw > 0 ? bw : 1, (unsigned int)(bcf ? bdc : 0x9aaec2));
            if (cf || bgf) hv_draw_text(cv, cx, cy + (boxh - pt - pb - 2*bw - 10) / 2, tag, 1.0, (unsigned int)fgc, 1.0);
            content_h = boxh - pt - pb - 2 * bw; if (content_h < 0) content_h = 0;
        }
        if (sh <= 0) boxh = pt + pb + 2 * bw + content_h;
        else if (content_h + pt + pb + 2 * bw > boxh) boxh = content_h + pt + pb + 2 * bw;
        int used_local = mg[0] + boxh + mg[2];
        if (used_local < 6) used_local = 6;
        used = used_local + 2;
        free(tx);
        used = mg[0] + boxh + mg[2] + 2;
        }
    free(tag);
    return used;
}

static int hv_render_children(VM *vm, Value node, HvCanvas *cv, int x, int y, int w) {
    Value ch = hv_child_nodes(vm, node);
    if (ch.t != V_OBJ || !ch.u.o || ch.u.o->type != OBJ_ARRAY) return 0;
    int start = y;
    for (int i = 0; i < ch.u.o->len; i++) {
        Value c = ch.u.o->items[i];
        if (c.t != V_OBJ) continue;
        Value nt = get_property(vm, c, "nodeType");
        int typ = nt.t == V_NUM ? (int)nt.u.n : 0;
        if (typ == 1) {
            int consumed = hv_render_element(vm, c, cv, x, y, w);
            if (consumed > 0) y += consumed;
        } else if (typ == 3) {
            char *tx = hv_text_content(vm, c);
            if (tx && *tx) {
                while (*tx && isspace((unsigned char)*tx)) tx++;
                char *trim = tx;
                if (*trim) { hv_draw_text(cv, x, y, trim, 1.5, 0x1f2d3a, 1.0); y += 18; }
                free(tx);
            }
        }
    }
    return y - start;
}

static int hv_render_children_flex(VM *vm, Value node, HvCanvas *cv, int x, int y, int w) {
    Value ch = hv_child_nodes(vm, node);
    if (ch.t != V_OBJ || !ch.u.o || ch.u.o->type != OBJ_ARRAY) return 0;
    int n = 0, cap = ch.u.o->len;
    if (cap <= 0) return 0;
    int *idx = (int *)xmalloc(sizeof(int) * (size_t)cap);
    for (int i = 0; i < cap; i++) {
        Value c = ch.u.o->items[i];
        if (c.t != V_OBJ) continue;
        Value nt = get_property(vm, c, "nodeType");
        if (nt.t == V_NUM && (int)nt.u.n == 1) idx[n++] = i;
    }
    if (n == 0) { free(idx); return 0; }
    int gap = 4;
    char gb[32];
    if (hv_style_str(vm, node, "gap", gb, sizeof(gb))) {
        int ok = 0; int gv = hv_parse_dim(gb, 0, &ok);
        if (ok && gv >= 0) gap = gv;
    }
    int cellw = (w - gap * (n - 1)) / n;
    if (cellw < 8) { cellw = 8; gap = 0; }
    int maxh = 0;
    int xx = x;
    for (int k = 0; k < n; k++) {
        if (xx + cellw > x + w) break;
        Value c = ch.u.o->items[idx[k]];
        int consumed = hv_render_element(vm, c, cv, xx, y, cellw);
        if (consumed > maxh) maxh = consumed;
        xx += cellw + gap;
    }
    free(idx);
    return maxh;
}

static Value hvml_render_native(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    const char *path = NULL;
    char *owned_path = NULL;
    if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) {
        owned_path = value_to_cstring(vm, argv[0]);
        path = owned_path;
    }
    if (!path || !*path) {
        free(owned_path);
        vm_throw_named(vm, "TypeError", "__hvmlRender requires an output path");
        return v_undef();
    }
    int w = argc > 1 ? (int)value_to_number(argv[1]) : 800;
    int h = argc > 2 ? (int)value_to_number(argv[2]) : 600;
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    if (w > 4096) w = 4096;
    if (h > 4096) h = 4096;
    HvCanvas cv;
    hv_canvas_init(&cv, w, h, 0xf7f7f7, 1);
    Value doc = env_get(vm->global, "document");
    Value body = doc.t == V_OBJ ? get_property(vm, doc, "body") : v_null();
    if (body.t == V_OBJ) {
        Value ch = hv_child_nodes(vm, body);
        if (ch.t == V_OBJ && ch.u.o && ch.u.o->type == OBJ_ARRAY && ch.u.o->len > 0) {
            hv_render_children(vm, body, &cv, 10, 10, w - 20);
        } else {
            hv_fill_rect(&cv, 10, 10, w - 20, h - 20, 0xe2e8ef);
            hv_stroke_rect(&cv, 10, 10, w - 20, h - 20, 2, 0x8fa4b8);
        }
    } else {
        hv_fill_rect(&cv, 10, 10, w - 20, h - 20, 0xe2e8ef);
    }
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        hv_canvas_free(&cv); free(owned_path);
        vm_throw_named(vm, "Error", "cannot open HVML render output path");
        return v_undef();
    }
    fprintf(fp, "P6\n%d %d\n255\n", w, h);
    unsigned char *row = (unsigned char *)xmalloc((size_t)w * 3);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned char *p = cv.px + ((size_t)y * (size_t)w + (size_t)x) * 4;
            row[x * 3] = p[0]; row[x * 3 + 1] = p[1]; row[x * 3 + 2] = p[2];
        }
        fwrite(row, 1, (size_t)w * 3, fp);
    }
    free(row);
    fclose(fp);
    int ops = cv.ops;
    hv_canvas_free(&cv); free(owned_path);
    return v_num(ops);
}
