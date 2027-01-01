/* ECMAScript regular expression compiler and backtracking VM (pure C99).
 * Replaces POSIX ERE translation for RegExp objects while keeping the
 * existing regmatch_t based call boundary. */
#define RX_MAX_CAPS 20
#define RX_MAX_LOOPS 16
#define RX_PATH_MAX 32
#define RX_STACK_MAX 1024
#define RX_STEP_LIMIT 300000

enum {
    RX_CHAR = 1, RX_ANY, RX_CLASS, RX_SEQ, RX_ALT, RX_REPEAT,
    RX_GROUP, RX_BACKREF, RX_BOL, RX_EOL, RX_WORDB, RX_NWORDB, RX_LOOK
};
enum { RX_LK_POS = 1, RX_LK_NEG = 2, RX_LK_BEHIND = 4 };
enum { RX_F_ICASE = 1, RX_F_MULTILINE = 2, RX_F_DOTALL = 4 };

typedef struct RxRange { unsigned int lo, hi; } RxRange;
typedef struct RxStr { unsigned int *cp; int n; } RxStr;
typedef struct RxClass { int neg, n, cap; RxRange *r; int ns, scap; RxStr *s; int may_strings; } RxClass;
typedef struct RxName { char *name; int cap; int depth; int path_id[RX_PATH_MAX]; unsigned char path_side[RX_PATH_MAX]; } RxName;

typedef struct RxNode {
    int type, flags;
    unsigned int cp;
    int cls, cap, kind, min, max, lazy;
    char *name;
    struct RxNode *a, *b, *alloc;
} RxNode;

enum {
    RI_CHAR = 1, RI_CLASS, RI_ANY, RI_SPLIT, RI_JMP, RI_SAVE, RI_MATCH,
    RI_BOL, RI_EOL, RI_WORDB, RI_NWORDB, RI_BACKREF, RI_MARK, RI_CHECK, RI_LOOK
};
typedef struct RxSub RxSub;
typedef struct RxInst {
    int op, x, y, aux, flags;
    unsigned int cp;
    RxSub *sub;
} RxInst;
struct RxSub { RxInst *code; int n, cap; int cap_lo, cap_hi; };
typedef struct RxProg {
    RxSub *main;
    RxClass *classes; int nclasses, ccap;
    RxName *names; int nnames;
    int **backref_sets; int *backref_set_lens; int nbackref_sets;
    int ncap, nloops;
    int icase, multiline, dotall, unicode, sticky;
} RxProg;

typedef struct RxCtx {
    const char *p;
    int len, pos;
    int ncap, nloops;
    int icase, multiline, dotall, unicode, is_v;
    int err;
    char msg[80];
    RxClass *classes; int nclasses, ccap;
    RxName *names; int nnames, ncap_names;
    int path_id[RX_PATH_MAX]; unsigned char path_side[RX_PATH_MAX]; int path_len;
    int next_alt_id;
    RxNode *all;
    RxProg *prog;
} RxCtx;

static void rx_err(RxCtx *c, const char *s) {
    if (!c->err) { c->err = 1; snprintf(c->msg, sizeof(c->msg), "%s", s); }
}
static RxNode *rx_node(RxCtx *c, int type) {
    RxNode *n = (RxNode *)calloc(1, sizeof(RxNode));
    if (!n) exit(70);
    n->type = type;
    n->flags = (c->icase ? RX_F_ICASE : 0) | (c->multiline ? RX_F_MULTILINE : 0) | (c->dotall ? RX_F_DOTALL : 0);
    n->alloc = c->all;
    c->all = n;
    return n;
}
static unsigned int rx_utf8_dec(const char *s, int len, int pos, int *step) {
    unsigned char a = (unsigned char)s[pos];
    if (a < 0x80) { *step = 1; return a; }
    if ((a & 0xE0) == 0xC0 && pos + 1 < len) { *step = 2; return ((unsigned int)(a & 0x1F) << 6) | ((unsigned char)s[pos+1] & 0x3F); }
    if ((a & 0xF0) == 0xE0 && pos + 2 < len) { *step = 3; return ((unsigned int)(a & 0x0F) << 12) | (((unsigned char)s[pos+1] & 0x3F) << 6) | ((unsigned char)s[pos+2] & 0x3F); }
    if ((a & 0xF8) == 0xF0 && pos + 3 < len) { *step = 4; return ((unsigned int)(a & 0x07) << 18) | (((unsigned char)s[pos+1] & 0x3F) << 12) | (((unsigned char)s[pos+2] & 0x3F) << 6) | ((unsigned char)s[pos+3] & 0x3F); }
    *step = 1; return a;
}
static int rx_is_word_cp(unsigned int cp) {
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9') || cp == '_';
}
static int rx_is_word_cp_flags(unsigned int cp, int icase, int unicode) {
    if (rx_is_word_cp(cp)) return 1;
    if (icase && unicode) return rx_is_word_cp(rx_simple_fold(cp));
    return 0;
}
static int rx_is_line_term(unsigned int cp) {
    return cp == '\n' || cp == '\r' || cp == 0x2028 || cp == 0x2029;
}
static unsigned int rx_canon_cp(unsigned int cp, int unicode) {
    if (unicode) return rx_simple_fold(cp);
    if (cp > 0xFFFF) return cp; /* non-Unicode mode canonicalizes UTF-16 code units */
    return rx_canon_upper(cp);
}
static void rx_class_add_raw(RxClass *cl, unsigned int lo, unsigned int hi) {
    if (cl->n == cl->cap) {
        cl->cap = cl->cap ? cl->cap * 2 : 8;
        cl->r = (RxRange *)xrealloc(cl->r, sizeof(RxRange) * (size_t)cl->cap);
    }
    cl->r[cl->n].lo = lo; cl->r[cl->n].hi = hi; cl->n++;
}
/* Add a raw range together with the canonical equivalents of any mapped source
 * characters inside it, so the resulting set can be matched against canonical
 * input code points. */
static void rx_class_add(RxCtx *c, RxClass *cl, unsigned int lo, unsigned int hi) {
    rx_class_add_raw(cl, lo, hi);
    if (!c || !c->icase) return;
    const RxCaseMap *m = c->unicode ? rx_case_fold_map : rx_case_upper_map;
    int n = c->unicode ? RX_CASE_FOLD_N : RX_CASE_UPPER_N;
    for (int k = 0; k < n; k++) {
        unsigned int src = m[k].from, dst = m[k].to;
        if (!c->unicode && src > 0xFFFF) continue;
        if (!c->unicode && src >= 0x80 && dst < 0x80) continue;
        if (src >= lo && src <= hi) rx_class_add_raw(cl, dst, dst);
    }
}
/* Add canonical equivalents for mapped sources already present in a raw set. */
static void rx_class_canonicalize(RxClass *cl, int unicode) {
    int orig = cl->n;
    const RxCaseMap *m = unicode ? rx_case_fold_map : rx_case_upper_map;
    int n = unicode ? RX_CASE_FOLD_N : RX_CASE_UPPER_N;
    for (int k = 0; k < n; k++) {
        unsigned int src = m[k].from, dst = m[k].to;
        if (!unicode && src > 0xFFFF) continue;
        if (!unicode && src >= 0x80 && dst < 0x80) continue;
        for (int i = 0; i < orig; i++) {
            if (src >= cl->r[i].lo && src <= cl->r[i].hi) {
                rx_class_add_raw(cl, dst, dst);
                break;
            }
        }
    }
}
static int rx_range_cmp(const void *a, const void *b) {
    const RxRange *x = (const RxRange *)a, *y = (const RxRange *)b;
    if (x->lo < y->lo) return -1;
    if (x->lo > y->lo) return 1;
    if (x->hi < y->hi) return -1;
    if (x->hi > y->hi) return 1;
    return 0;
}
static void rx_class_normalize(RxClass *cl) {
    if (cl->n <= 1) return;
    qsort(cl->r, (size_t)cl->n, sizeof(RxRange), rx_range_cmp);
    int w = 0;
    for (int i = 1; i < cl->n; i++) {
        if (cl->r[i].lo <= cl->r[w].hi + 1 && cl->r[w].hi < 0x10FFFF) {
            if (cl->r[i].hi > cl->r[w].hi) cl->r[w].hi = cl->r[i].hi;
        } else {
            cl->r[++w] = cl->r[i];
        }
    }
    cl->n = w + 1;
}
static int rx_class_new(RxCtx *c) {
    if (c->nclasses == c->ccap) {
        int nc = c->ccap ? c->ccap * 2 : 8;
        RxClass *p = (RxClass *)xrealloc(c->classes, sizeof(RxClass) * (size_t)nc);
        memset(p + c->ccap, 0, sizeof(RxClass) * (size_t)(nc - c->ccap));
        c->classes = p; c->ccap = nc;
    }
    return c->nclasses++;
}
static void rx_class_free(RxClass *cl) {
    free(cl->r); cl->r = NULL; cl->n = cl->cap = 0;
    for (int i = 0; i < cl->ns; i++) free(cl->s[i].cp);
    free(cl->s); cl->s = NULL; cl->ns = cl->scap = 0;
    cl->may_strings = 0;
}
static int rx_str_eq(const RxStr *a, const RxStr *b) {
    return a->n == b->n && (a->n == 0 || memcmp(a->cp, b->cp, sizeof(unsigned int) * (size_t)a->n) == 0);
}
/* Add a class-set string alternative. Single-codepoint strings live only in the
 * code-point range set, matching ECMAScript's ClassSet semantics. */
static void rx_class_add_str_raw(RxCtx *c, RxClass *cl, const unsigned int *cps, int ncp) {
    if (ncp == 1) { rx_class_add(c, cl, cps[0], cps[0]); return; }
    unsigned int *cp = (unsigned int *)malloc(sizeof(unsigned int) * (size_t)(ncp ? ncp : 1));
    if (!cp) exit(70);
    for (int i = 0; i < ncp; i++) cp[i] = c->icase ? rx_canon_cp(cps[i], c->unicode) : cps[i];
    for (int i = 0; i < cl->ns; i++) {
        RxStr *e = &cl->s[i];
        if (e->n == ncp && (ncp == 0 || memcmp(e->cp, cp, sizeof(unsigned int) * (size_t)ncp) == 0)) { free(cp); return; }
    }
    if (cl->ns == cl->scap) {
        cl->scap = cl->scap ? cl->scap * 2 : 4;
        cl->s = (RxStr *)xrealloc(cl->s, sizeof(RxStr) * (size_t)cl->scap);
    }
    cl->s[cl->ns].cp = cp; cl->s[cl->ns].n = ncp; cl->ns++;
}
static void rx_class_union_from(RxCtx *c, RxClass *dst, RxClass *src) {
    (void)c;
    for (int i = 0; i < src->n; i++) rx_class_add_raw(dst, src->r[i].lo, src->r[i].hi);
    for (int i = 0; i < src->ns; i++) {
        int dup = 0;
        for (int k = 0; k < dst->ns; k++) if (rx_str_eq(&dst->s[k], &src->s[i])) { dup = 1; break; }
        if (dup) continue;
        if (dst->ns == dst->scap) {
            dst->scap = dst->scap ? dst->scap * 2 : 4;
            dst->s = (RxStr *)xrealloc(dst->s, sizeof(RxStr) * (size_t)dst->scap);
        }
        RxStr *e = &dst->s[dst->ns++];
        e->n = src->s[i].n;
        e->cp = (unsigned int *)malloc(sizeof(unsigned int) * (size_t)(e->n ? e->n : 1));
        if (!e->cp) exit(70);
        if (e->n) memcpy(e->cp, src->s[i].cp, sizeof(unsigned int) * (size_t)e->n);
    }
}
static int rx_str_find(const RxClass *cl, const RxStr *q) {
    for (int i = 0; i < cl->ns; i++) if (rx_str_eq(&cl->s[i], q)) return i;
    return -1;
}
static void rx_class_intersect(RxCtx *c, RxClass *a, RxClass *b) {
    (void)c;
    rx_class_normalize(a); rx_class_normalize(b);
    RxClass out; memset(&out, 0, sizeof(out));
    int i = 0, j = 0;
    while (i < a->n && j < b->n) {
        unsigned lo = a->r[i].lo > b->r[j].lo ? a->r[i].lo : b->r[j].lo;
        unsigned hi = a->r[i].hi < b->r[j].hi ? a->r[i].hi : b->r[j].hi;
        if (lo <= hi) rx_class_add_raw(&out, lo, hi);
        if (a->r[i].hi < b->r[j].hi) i++; else j++;
    }
    for (int k = 0; k < a->ns; k++) {
        int keep = 0;
        for (int q = 0; q < b->ns; q++) if (rx_str_eq(&a->s[k], &b->s[q])) { keep = 1; break; }
        if (!keep) continue;
        if (out.ns == out.scap) {
            out.scap = out.scap ? out.scap * 2 : 4;
            out.s = (RxStr *)xrealloc(out.s, sizeof(RxStr) * (size_t)out.scap);
        }
        RxStr *e = &out.s[out.ns++];
        e->n = a->s[k].n;
        e->cp = (unsigned int *)malloc(sizeof(unsigned int) * (size_t)(e->n ? e->n : 1));
        if (!e->cp) exit(70);
        if (e->n) memcpy(e->cp, a->s[k].cp, sizeof(unsigned int) * (size_t)e->n);
    }
    rx_class_free(a);
    *a = out;
}
static void rx_class_subtract(RxCtx *c, RxClass *a, RxClass *b) {
    (void)c;
    rx_class_normalize(a); rx_class_normalize(b);
    RxClass out; memset(&out, 0, sizeof(out));
    for (int i = 0; i < a->n; i++) {
        unsigned lo = a->r[i].lo, hi = a->r[i].hi;
        for (int j = 0; j < b->n && lo <= hi; j++) {
            unsigned bl = b->r[j].lo, bh = b->r[j].hi;
            if (bh < lo || bl > hi) continue;
            if (bl > lo) rx_class_add_raw(&out, lo, bl - 1);
            if (bh >= hi) { lo = hi + 1; break; }
            lo = bh + 1;
        }
        if (lo <= hi) rx_class_add_raw(&out, lo, hi);
    }
    for (int k = 0; k < a->ns; k++) {
        if (rx_str_find(b, &a->s[k]) >= 0) continue;
        if (out.ns == out.scap) {
            out.scap = out.scap ? out.scap * 2 : 4;
            out.s = (RxStr *)xrealloc(out.s, sizeof(RxStr) * (size_t)out.scap);
        }
        RxStr *e = &out.s[out.ns++];
        e->n = a->s[k].n;
        e->cp = (unsigned int *)malloc(sizeof(unsigned int) * (size_t)(e->n ? e->n : 1));
        if (!e->cp) exit(70);
        if (e->n) memcpy(e->cp, a->s[k].cp, sizeof(unsigned int) * (size_t)e->n);
    }
    rx_class_free(a);
    *a = out;
}
static void rx_class_complement(RxClass *cl) {
    rx_class_normalize(cl);
    RxClass out; memset(&out, 0, sizeof(out));
    unsigned int prev = 0;
    for (int i = 0; i < cl->n; i++) {
        if (cl->r[i].lo > prev) rx_class_add_raw(&out, prev, cl->r[i].lo - 1);
        if (cl->r[i].hi >= prev) prev = cl->r[i].hi + 1;
        if (prev > 0x10FFFF) break;
    }
    if (prev <= 0x10FFFF) rx_class_add_raw(&out, prev, 0x10FFFF);
    free(cl->r); cl->r = out.r; cl->n = out.n; cl->cap = out.cap; cl->neg = 0;
}
static void rx_class_sort_strings(RxClass *cl) {
    /* Longest alternatives first (ECMAScript prefers the longest string),
     * stable insertion sort keeps source order for equal lengths. */
    for (int i = 1; i < cl->ns; i++) {
        RxStr key = cl->s[i];
        int j = i - 1;
        while (j >= 0 && cl->s[j].n < key.n) { cl->s[j + 1] = cl->s[j]; j--; }
        cl->s[j + 1] = key;
    }
    rx_class_normalize(cl);
}

static int rx_hexval(int ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}
static int rx_read_hex(RxCtx *c, int n, unsigned int *out) {
    if (c->pos + n > c->len) return 0;
    unsigned int v = 0;
    for (int i = 0; i < n; i++) {
        int h = rx_hexval((unsigned char)c->p[c->pos + i]);
        if (h < 0) return 0;
        v = (v << 4) | (unsigned int)h;
    }
    c->pos += n;
    *out = v;
    return 1;
}

/* Character class escape expansion for \d/\w/\s (positive sets). */
static int rx_class_escape_positive(RxCtx *c, char e, RxClass *cl) {
    if (e == 'd') { rx_class_add(c, cl, '0', '9'); return 1; }
    if (e == 'w') { rx_class_add(c, cl, 'a', 'z'); rx_class_add(c, cl, 'A', 'Z'); rx_class_add(c, cl, '0', '9'); rx_class_add(c, cl, '_', '_'); return 1; }
    if (e == 's') { rx_class_add(c, cl, 0x09, 0x0D); rx_class_add(c, cl, ' ', ' '); rx_class_add(c, cl, 0xA0, 0xA0); rx_class_add(c, cl, 0x1680, 0x1680); rx_class_add(c, cl, 0x2000, 0x200A); rx_class_add(c, cl, 0x2028, 0x2029); rx_class_add(c, cl, 0x202F, 0x202F); rx_class_add(c, cl, 0x205F, 0x205F); rx_class_add(c, cl, 0x3000, 0x3000); rx_class_add(c, cl, 0xFEFF, 0xFEFF); return 1; }
    return 0;
}
/* Add \d/\D/\w/\W/\s/\S to a class. Negated escapes are the complement of
 * the already-canonicalized positive escape set, not a canonicalized raw
 * complement. */
static int rx_class_escape_add(RxCtx *c, RxClass *cl, char e) {
    char lower = (e >= 'A' && e <= 'Z') ? (char)(e + 32) : e;
    if (e == 'D' || e == 'W' || e == 'S') {
        RxClass tmp; memset(&tmp, 0, sizeof(tmp));
        rx_class_escape_positive(c, lower, &tmp);
        if (c->icase) rx_class_canonicalize(&tmp, c->unicode);
        rx_class_normalize(&tmp);
        unsigned int prev = 0;
        for (int i = 0; i < tmp.n; i++) {
            if (tmp.r[i].lo > prev) rx_class_add_raw(cl, prev, tmp.r[i].lo - 1);
            if (tmp.r[i].hi >= prev) prev = tmp.r[i].hi + 1;
            if (prev > 0x10FFFF) break;
        }
        if (prev <= 0x10FFFF) rx_class_add_raw(cl, prev, 0x10FFFF);
        free(tmp.r);
        return 1;
    }
    return rx_class_escape_positive(c, e, cl);
}
/* Parse a Unicode property escape after \p or \P. c->pos points at '{'.
 * Adds the property (or its complement when negated) to cl. */
static int rx_read_unicode_prop(RxCtx *c, int neg, RxClass *cl) {
    if (c->pos >= c->len || c->p[c->pos] != '{') { rx_err(c, "invalid property escape"); return 0; }
    c->pos++;
    int st = c->pos;
    while (c->pos < c->len && c->p[c->pos] != '}') c->pos++;
    if (c->pos >= c->len) { rx_err(c, "invalid property name"); return 0; }
    int en = c->pos;
    c->pos++;
    int eq = -1;
    for (int i = st; i < en; i++) if (c->p[i] == '=') { eq = i; break; }
    char pbuf[80], vbuf[160];
    const char *pname = NULL, *vname = NULL;
    if (eq >= 0) {
        int plen = eq - st, vlen = en - (eq + 1);
        if (plen <= 0 || vlen <= 0 || plen >= (int)sizeof(pbuf) || vlen >= (int)sizeof(vbuf)) {
            rx_err(c, "invalid property name"); return 0;
        }
        memcpy(pbuf, c->p + st, (size_t)plen); pbuf[plen] = 0;
        memcpy(vbuf, c->p + eq + 1, (size_t)vlen); vbuf[vlen] = 0;
        pname = pbuf; vname = vbuf;
    } else {
        int vlen = en - st;
        if (vlen <= 0 || vlen >= (int)sizeof(vbuf)) { rx_err(c, "invalid property name"); return 0; }
        memcpy(vbuf, c->p + st, (size_t)vlen); vbuf[vlen] = 0;
        vname = vbuf;
    }
    if (c->is_v && !pname) {
        const RxUStringProp *sp = rx_unicode_string_prop_lookup(vname);
        if (sp) {
            if (neg) { rx_err(c, "invalid property name"); return 0; }
            RxClass stmp; memset(&stmp, 0, sizeof(stmp));
            for (int i = 0; i < sp->nr; i++) rx_class_add_raw(&stmp, sp->ranges[i].lo, sp->ranges[i].hi);
            if (c->icase) rx_class_canonicalize(&stmp, c->unicode);
            for (int i = 0; i < stmp.n; i++) rx_class_add_raw(cl, stmp.r[i].lo, stmp.r[i].hi);
            free(stmp.r);
            for (int i = 0; i < sp->ns; i++)
                rx_class_add_str_raw(c, cl, sp->pool + sp->offs[i], (int)sp->lens[i]);
            cl->may_strings = 1;
            rx_class_sort_strings(cl);
            return 1;
        }
    }
    const RxURange *rs = NULL; int rn = 0;
    if (!rx_unicode_lookup(pname, vname, &rs, &rn)) { rx_err(c, "invalid property name"); return 0; }
    RxClass tmp; memset(&tmp, 0, sizeof(tmp));
    if (!neg) {
        for (int i = 0; i < rn; i++) rx_class_add_raw(&tmp, rs[i].lo, rs[i].hi);
    } else {
        unsigned int prev = 0;
        for (int i = 0; i < rn; i++) {
            if (rs[i].lo > prev) rx_class_add_raw(&tmp, prev, rs[i].lo - 1);
            if (rs[i].hi >= prev) prev = rs[i].hi + 1;
            if (prev > 0x10FFFF) break;
        }
        if (prev <= 0x10FFFF) rx_class_add_raw(&tmp, prev, 0x10FFFF);
    }
    if (c->icase) rx_class_canonicalize(&tmp, c->unicode);
    for (int i = 0; i < tmp.n; i++) rx_class_add_raw(cl, tmp.r[i].lo, tmp.r[i].hi);
    free(tmp.r);
    return 1;
}

/* Parse escape after backslash. If class_mode, returns class/single char.
 * Outside class: returns node type or -1 for invalid; cp/backref/name filled. */
static int rx_parse_escape_cp(RxCtx *c, unsigned int *cp, int *is_class, int class_mode, int *out_assert) {
    if (c->pos >= c->len) { rx_err(c, "trailing backslash"); return 0; }
    int e = (unsigned char)c->p[c->pos++];
    *is_class = 0; *out_assert = 0;
    if (!class_mode) {
        if (e == 'b') { *out_assert = RX_WORDB; return 1; }
        if (e == 'B') { *out_assert = RX_NWORDB; return 1; }
    }
    if (e == 'd' || e == 'D' || e == 'w' || e == 'W' || e == 's' || e == 'S') { *is_class = 1; *cp = (unsigned int)e; return 1; }
    switch (e) {
        case 'n': *cp = '\n'; return 1;
        case 'r': *cp = '\r'; return 1;
        case 't': *cp = '\t'; return 1;
        case 'f': *cp = '\f'; return 1;
        case 'v': *cp = 11; return 1;
        case '0': *cp = 0; return 1;
        case 'b': if (class_mode) { *cp = 8; return 1; } break;
        case 'x': { unsigned int v; int save = c->pos; if (rx_read_hex(c, 2, &v)) { *cp = v; return 1; } c->pos = save; *cp = 'x'; return 1; }
        case 'u': {
            if (c->pos < c->len && c->p[c->pos] == '{') {
                int save = c->pos; c->pos++;
                unsigned int v = 0; int ok = 0;
                while (c->pos < c->len && c->p[c->pos] != '}') {
                    int h = rx_hexval((unsigned char)c->p[c->pos]);
                    if (h < 0) { ok = 0; break; }
                    v = (v << 4) | (unsigned int)h; c->pos++; ok = 1;
                    if (v > 0x10FFFF) { ok = 0; break; }
                }
                if (ok && c->pos < c->len && c->p[c->pos] == '}') { c->pos++; *cp = v; return 1; }
                c->pos = save; *cp = 'u'; return 1;
            }
            unsigned int v;
            int save = c->pos;
            if (rx_read_hex(c, 4, &v)) {
                if (v >= 0xD800 && v <= 0xDBFF && c->pos + 6 <= c->len && c->p[c->pos] == '\\' && c->p[c->pos+1] == 'u') {
                    int save2 = c->pos; c->pos += 2;
                    unsigned int v2;
                    if (rx_read_hex(c, 4, &v2) && v2 >= 0xDC00 && v2 <= 0xDFFF) {
                        v = 0x10000 + ((v - 0xD800) << 10) + (v2 - 0xDC00);
                    } else c->pos = save2;
                }
                *cp = v; return 1;
            }
            c->pos = save; *cp = 'u'; return 1;
        }
        case 'c': {
            if (c->pos < c->len && ((c->p[c->pos] >= 'a' && c->p[c->pos] <= 'z') || (c->p[c->pos] >= 'A' && c->p[c->pos] <= 'Z'))) {
                unsigned char ch = (unsigned char)c->p[c->pos++];
                *cp = (unsigned int)(ch % 32); return 1;
            }
            *cp = 'c'; return 1;
        }
        case 'k':
            if (!class_mode && c->pos < c->len && c->p[c->pos] == '<') {
                int save = c->pos; c->pos++;
                int st = c->pos;
                while (c->pos < c->len && c->p[c->pos] != '>') c->pos++;
                if (c->pos < c->len) {
                    int n = c->pos - st;
                    char *nm = xstrndup(c->p + st, (size_t)n);
                    c->pos++;
                    /* marker: out_assert = -2, name stored via static slot? handled by caller */
                    free(nm); c->pos = save; return 0;
                }
                c->pos = save;
            }
            *cp = 'k'; return 1;
        default:
            if (e >= '1' && e <= '9' && !class_mode) {
                int v = e - '0';
                while (c->pos < c->len && c->p[c->pos] >= '0' && c->p[c->pos] <= '9' && v * 10 + (c->p[c->pos] - '0') <= 99) {
                    v = v * 10 + (c->p[c->pos] - '0'); c->pos++;
                }
                *out_assert = -1; *cp = (unsigned int)v; return 1;
            }
            /* identity escape: decode UTF-8 character */
            if (c->unicode) {
                int okid = (e == '^' || e == '$' || e == '\\' || e == '.' || e == '*' || e == '+' || e == '?' ||
                            e == '(' || e == ')' || e == '[' || e == ']' || e == '{' || e == '}' || e == '|' ||
                            (!class_mode && e == '/') || (class_mode && e == '-'));
                if (c->is_v && class_mode && !okid) {
                    if (e == '/' || e == '&' || e == '!' || e == '#' || e == '%' || e == ',' || e == ':' ||
                        e == ';' || e == '<' || e == '=' || e == '>' || e == '@' || e == '`' || e == '~') okid = 1;
                }
                if (!okid) { rx_err(c, "invalid escape"); return 0; }
            }
            { int step = 1; c->pos--; *cp = rx_utf8_dec(c->p, c->len, c->pos, &step); c->pos += step; return 1; }
    }
    *cp = (unsigned int)e; return 1;
}

static RxNode *rx_parse_alt(RxCtx *c);
static RxNode *rx_parse_quant_tail(RxCtx *c, RxNode *atom);

static int rx_v_reserved_cp(unsigned int cp) {
    return cp == '(' || cp == ')' || cp == '[' || cp == ']' || cp == '{' || cp == '}' || cp == '/' || cp == '-' || cp == '|';
}
static int rx_v_double_punct_cp(unsigned int cp) {
    return cp == '&' || cp == '!' || cp == '#' || cp == '$' || cp == '%' || cp == '*' || cp == '+' ||
           cp == ',' || cp == '.' || cp == ':' || cp == ';' || cp == '<' || cp == '=' || cp == '>' ||
           cp == '?' || cp == '@' || cp == '^' || cp == '`' || cp == '~';
}
static int rx_v_check_literal(RxCtx *c, unsigned int cp, int in_q) {
    if (rx_v_reserved_cp(cp)) {
        if (in_q && cp == '|') return 1;
        rx_err(c, "invalid character in character class"); return 0;
    }
    if (c->pos < c->len && rx_v_double_punct_cp(cp) && (unsigned char)c->p[c->pos] == cp) {
        rx_err(c, "invalid set operation in character class"); return 0;
    }
    return 1;
}
static int rx_parse_v_q_class(RxCtx *c, RxClass *cl) {
    /* c->pos points at 'q' after '\' */
    int may_strings = 0;
    c->pos++;
    if (c->pos >= c->len || c->p[c->pos] != '{') { rx_err(c, "invalid escape"); return 0; }
    c->pos++;
    int cap = 16;
    unsigned int *buf = (unsigned int *)malloc(sizeof(unsigned int) * (size_t)cap);
    if (!buf) exit(70);
    for (;;) {
        int bn = 0;
        for (;;) {
            if (c->pos >= c->len) { free(buf); rx_err(c, "unterminated character class"); return 0; }
            int ch = (unsigned char)c->p[c->pos];
            if (ch == '|' || ch == '}') break;
            unsigned int cp = 0;
            if (ch == '\\') {
                c->pos++;
                if (c->pos >= c->len) { free(buf); rx_err(c, "trailing backslash"); return 0; }
                int e = (unsigned char)c->p[c->pos];
                if (e == 'q' || e == 'p' || e == 'P') { free(buf); rx_err(c, "invalid escape"); return 0; }
                int is_cls = 0, asrt = 0;
                if (!rx_parse_escape_cp(c, &cp, &is_cls, 1, &asrt)) { free(buf); return 0; }
                if (is_cls) { free(buf); rx_err(c, "invalid escape"); return 0; }
            } else {
                int step = 1;
                cp = rx_utf8_dec(c->p, c->len, c->pos, &step);
                c->pos += step;
                if (!rx_v_check_literal(c, cp, 1)) { free(buf); return 0; }
            }
            if (bn == cap) { cap *= 2; buf = (unsigned int *)xrealloc(buf, sizeof(unsigned int) * (size_t)cap); }
            buf[bn++] = cp;
        }
        if (bn != 1) may_strings = 1;
        rx_class_add_str_raw(c, cl, buf, bn);
        if (c->p[c->pos] == '}') { c->pos++; break; }
        c->pos++;
    }
    free(buf);
    cl->may_strings = may_strings;
    return 1;
}
static int rx_parse_v_operand(RxCtx *c, RxClass *out, int *is_single, unsigned int *single_cp);
static int rx_parse_v_class_body(RxCtx *c, RxClass *res);
static int rx_parse_v_operand(RxCtx *c, RxClass *out, int *is_single, unsigned int *single_cp) {
    memset(out, 0, sizeof(*out));
    *is_single = 0;
    if (c->pos >= c->len) { rx_err(c, "unterminated character class"); return 0; }
    int ch = (unsigned char)c->p[c->pos];
    if (ch == '[') {
        c->pos++;
        return rx_parse_v_class_body(c, out);
    }
    if (ch == '\\') {
        c->pos++;
        if (c->pos >= c->len) { rx_err(c, "trailing backslash"); return 0; }
        int e = (unsigned char)c->p[c->pos];
        if (e == 'p' || e == 'P') {
            int pneg = (e == 'P');
            c->pos++;
            if (!rx_read_unicode_prop(c, pneg, out)) { rx_class_free(out); return 0; }
            return 1;
        }
        if (e == 'q') {
            if (!rx_parse_v_q_class(c, out)) { rx_class_free(out); return 0; }
            return 1;
        }
        unsigned int cp = 0; int is_cls = 0, asrt = 0;
        if (!rx_parse_escape_cp(c, &cp, &is_cls, 1, &asrt)) { rx_class_free(out); return 0; }
        if (is_cls) { rx_class_escape_add(c, out, (char)cp); return 1; }
        *is_single = 1; *single_cp = cp;
        return 1;
    }
    if (rx_v_reserved_cp((unsigned int)ch) && ch != ']') { rx_err(c, "invalid character in character class"); return 0; }
    int step = 1;
    unsigned int cp = rx_utf8_dec(c->p, c->len, c->pos, &step);
    c->pos += step;
    if (!rx_v_check_literal(c, cp, 0)) return 0;
    *is_single = 1; *single_cp = cp;
    return 1;
}
/* Parse one class-set item: either a single operand or a range in union context. */
static int rx_parse_v_item(RxCtx *c, RxClass *item, int allow_range, int *was_range) {
    int is_single = 0; unsigned int lo = 0;
    *was_range = 0;
    if (!rx_parse_v_operand(c, item, &is_single, &lo)) return 0;
    if (is_single) {
        int is_range_op = (c->pos < c->len && c->p[c->pos] == '-' &&
                           !(c->pos + 1 < c->len && c->p[c->pos + 1] == '-'));
        if (is_range_op) {
            if (!allow_range) { rx_class_free(item); rx_err(c, "invalid set operation in character class"); return 0; }
            c->pos++;
            if (c->pos >= c->len || c->p[c->pos] == ']' || c->p[c->pos] == '[') {
                rx_class_free(item); rx_err(c, "invalid character class range"); return 0;
            }
            unsigned int hi = 0;
            if (c->p[c->pos] == '\\') {
                c->pos++;
                if (c->pos >= c->len) { rx_class_free(item); rx_err(c, "trailing backslash"); return 0; }
                int e = (unsigned char)c->p[c->pos];
                if (e == 'p' || e == 'P' || e == 'q') {
                    rx_class_free(item); rx_err(c, "invalid character class range"); return 0;
                }
                int is_cls = 0, asrt = 0;
                if (!rx_parse_escape_cp(c, &hi, &is_cls, 1, &asrt) || is_cls) {
                    rx_class_free(item); rx_err(c, "invalid character class range"); return 0;
                }
            } else {
                int step = 1;
                hi = rx_utf8_dec(c->p, c->len, c->pos, &step);
                c->pos += step;
                if (!rx_v_check_literal(c, hi, 0)) { rx_class_free(item); return 0; }
            }
            if (hi < lo) { rx_class_free(item); rx_err(c, "invalid character class range"); return 0; }
            rx_class_add(c, item, lo, hi);
            *was_range = 1;
        } else {
            rx_class_add(c, item, lo, lo);
        }
    }
    return 1;
}
static int rx_parse_v_class_body(RxCtx *c, RxClass *res) {
    memset(res, 0, sizeof(*res));
    int neg = 0;
    if (c->pos < c->len && c->p[c->pos] == '^') { neg = 1; c->pos++; }
    if (c->pos >= c->len) { rx_err(c, "unterminated character class"); return 0; }
    if (c->p[c->pos] == ']') {
        c->pos++;
        if (neg) rx_class_complement(res);
        res->neg = 0;
        return 1;
    }
    RxClass cur; memset(&cur, 0, sizeof(cur));
    int prev_range = 0;
    if (!rx_parse_v_item(c, &cur, 1, &prev_range)) return 0;
    int cur_may = cur.may_strings;
    /* mode: 1 union, 2 intersection, 3 subtraction */
    int mode = 0, closed = 0;
    while (c->pos < c->len) {
        if (c->p[c->pos] == ']') { c->pos++; closed = 1; break; }
        if (c->p[c->pos] == '-' && c->pos + 1 < c->len && c->p[c->pos + 1] == '-') {
            if (mode == 1 || mode == 2 || prev_range) { rx_class_free(&cur); rx_err(c, "invalid set operation in character class"); return 0; }
            mode = 3; c->pos += 2;
            if (c->pos >= c->len || c->p[c->pos] == ']') { rx_class_free(&cur); rx_err(c, "invalid set operation in character class"); return 0; }
            RxClass rhs; int rr = 0;
            if (!rx_parse_v_item(c, &rhs, 0, &rr)) { rx_class_free(&cur); return 0; }
            rx_class_subtract(c, &cur, &rhs);
            rx_class_free(&rhs);
            /* subtraction MayContainStrings depends only on the left operand */
            prev_range = rr;
            continue;
        }
        if (c->p[c->pos] == '&' && c->pos + 1 < c->len && c->p[c->pos + 1] == '&') {
            if (mode == 3 || mode == 1 || prev_range) { rx_class_free(&cur); rx_err(c, "invalid set operation in character class"); return 0; }
            mode = 2; c->pos += 2;
            if (c->pos >= c->len || c->p[c->pos] == ']') { rx_class_free(&cur); rx_err(c, "invalid set operation in character class"); return 0; }
            RxClass rhs; int rr = 0;
            if (!rx_parse_v_item(c, &rhs, 0, &rr)) { rx_class_free(&cur); return 0; }
            int rhs_may = rhs.may_strings;
            rx_class_intersect(c, &cur, &rhs);
            rx_class_free(&rhs);
            cur_may = cur_may && rhs_may;
            prev_range = rr;
            continue;
        }
        if (mode == 2 || mode == 3) { rx_class_free(&cur); rx_err(c, "invalid set operation in character class"); return 0; }
        mode = 1;
        RxClass rhs; int rr = 0;
        if (!rx_parse_v_item(c, &rhs, 1, &rr)) { rx_class_free(&cur); return 0; }
        int rhs_may = rhs.may_strings;
        rx_class_union_from(c, &cur, &rhs);
        rx_class_free(&rhs);
        cur_may = cur_may || rhs_may;
        prev_range = rr;
    }
    if (!closed) {
        rx_class_free(&cur); rx_err(c, "unterminated character class"); return 0;
    }
    if (neg) {
        if (cur_may || cur.ns > 0) { rx_class_free(&cur); rx_err(c, "negated character class may contain strings"); return 0; }
        rx_class_complement(&cur);
        cur_may = 0;
    }
    rx_class_sort_strings(&cur);
    cur.may_strings = cur_may;
    *res = cur;
    return 1;
}
static RxNode *rx_parse_class(RxCtx *c) {
    /* '[' already consumed */
    if (c->is_v) {
        RxClass cl;
        if (!rx_parse_v_class_body(c, &cl)) return NULL;
        int idx = rx_class_new(c);
        c->classes[idx] = cl;
        RxNode *n = rx_node(c, RX_CLASS);
        n->cls = idx;
        return n;
    }
    int idx = rx_class_new(c);
    RxClass *cl = &c->classes[idx];
    int closed = 0;
    if (c->pos < c->len && c->p[c->pos] == '^') { cl->neg = 1; c->pos++; }
    while (c->pos < c->len) {
        if (c->p[c->pos] == ']') { c->pos++; closed = 1; break; }
        int have_lo = 0; unsigned int lo = 0;
        if (c->p[c->pos] == '\\') {
            c->pos++;
            if (c->unicode && c->pos < c->len && (c->p[c->pos] == 'p' || c->p[c->pos] == 'P')) {
                int pneg = c->p[c->pos++] == 'P';
                if (!rx_read_unicode_prop(c, pneg, cl)) { free(cl->r); cl->r = NULL; return NULL; }
                continue;
            }
            unsigned int cp = 0; int is_cls = 0, asrt = 0;
            if (!rx_parse_escape_cp(c, &cp, &is_cls, 1, &asrt)) { free(cl->r); cl->r = NULL; return NULL; }
            if (is_cls) { rx_class_escape_add(c, cl, (char)cp); continue; }
            if (!c->unicode && cp > 0xFFFFu) {
                unsigned hi_s = 0xD800u + ((cp - 0x10000u) >> 10);
                unsigned lo_s = 0xDC00u + ((cp - 0x10000u) & 0x3FFu);
                rx_class_add(c, cl, hi_s, hi_s);
                rx_class_add(c, cl, lo_s, lo_s);
                continue;
            }
            lo = cp; have_lo = 1;
        } else {
            if (c->p[c->pos] == ']') { c->pos++; break; }
            int step = 1;
            lo = rx_utf8_dec(c->p, c->len, c->pos, &step);
            c->pos += step; have_lo = 1;
            if (!c->unicode && lo > 0xFFFFu) {
                unsigned hi_s = 0xD800u + ((lo - 0x10000u) >> 10);
                unsigned lo_s = 0xDC00u + ((lo - 0x10000u) & 0x3FFu);
                rx_class_add(c, cl, hi_s, hi_s);
                rx_class_add(c, cl, lo_s, lo_s);
                continue;
            }
        }
        if (have_lo && c->pos + 1 < c->len && c->p[c->pos] == '-' && c->p[c->pos+1] != ']') {
            c->pos++;
            unsigned int hi = 0;
            if (c->p[c->pos] == '\\') {
                c->pos++;
                unsigned int cp = 0; int is_cls2 = 0, asrt2 = 0;
                if (!rx_parse_escape_cp(c, &cp, &is_cls2, 1, &asrt2)) { free(cl->r); cl->r = NULL; return NULL; }
                if (is_cls2) { rx_class_add(c, cl, lo, lo); rx_class_escape_add(c, cl, (char)cp); continue; }
                hi = cp;
            } else {
                int step = 1;
                hi = rx_utf8_dec(c->p, c->len, c->pos, &step);
                c->pos += step;
            }
            if (hi < lo) { rx_err(c, "invalid character class range"); free(cl->r); cl->r = NULL; return NULL; }
            rx_class_add(c, cl, lo, hi);
        } else if (have_lo) {
            rx_class_add(c, cl, lo, lo);
        }
    }
    if (!closed) { rx_err(c, "unterminated character class"); free(cl->r); cl->r = NULL; return NULL; }
    {
        RxNode *n = rx_node(c, RX_CLASS);
        n->cls = idx;
        return n;
    }
}

static RxNode *rx_parse_term(RxCtx *c);

static RxNode *rx_parse_seq(RxCtx *c) {
    RxNode *head = NULL;
    while (c->pos < c->len && c->p[c->pos] != '|' && c->p[c->pos] != ')') {
        if (c->p[c->pos] == '*' || c->p[c->pos] == '+' || c->p[c->pos] == '?') { rx_err(c, "nothing to repeat"); return NULL; }
        RxNode *t = rx_parse_term(c);
        if (!t) return NULL;
        if (!head) head = t;
        else {
            RxNode *s = rx_node(c, RX_SEQ);
            s->a = head; s->b = t; head = s;
        }
    }
    if (!head) head = rx_node(c, RX_SEQ);
    return head;
}

static int rx_paths_disjoint(const RxName *a, const int *ids, const unsigned char *sides, int depth) {
    int n = a->depth < depth ? a->depth : depth;
    for (int i = 0; i < n; i++) {
        if (a->path_id[i] != ids[i]) return 0;
        if (a->path_side[i] != sides[i]) return 1;
    }
    return 0;
}
static RxNode *rx_parse_alt(RxCtx *c) {
    int base = c->path_len;
    int aid = ++c->next_alt_id;
    int side = 0;
    if (base < RX_PATH_MAX) { c->path_id[base] = aid; c->path_side[base] = (unsigned char)side; c->path_len = base + 1; }
    RxNode *left = rx_parse_seq(c);
    if (!left) { c->path_len = base; return NULL; }
    while (c->pos < c->len && c->p[c->pos] == '|') {
        c->pos++;
        side++;
        if (base < RX_PATH_MAX) { c->path_id[base] = aid; c->path_side[base] = (unsigned char)side; c->path_len = base + 1; }
        RxNode *right = rx_parse_seq(c);
        if (!right) { c->path_len = base; return NULL; }
        RxNode *n = rx_node(c, RX_ALT);
        n->a = left; n->b = right; left = n;
    }
    c->path_len = base;
    return left;
}

static int rx_parse_uint(RxCtx *c, int *ok) {
    int save = c->pos, v = 0;
    while (c->pos < c->len && c->p[c->pos] >= '0' && c->p[c->pos] <= '9') {
        if (v < 100000) v = v * 10 + (c->p[c->pos] - '0');
        c->pos++;
    }
    *ok = c->pos > save;
    return v;
}

/* In non-Unicode mode an astral literal is two UTF-16 code units. Build the
 * high surrogate prefix and let the quantifier bind to the low unit only. */
static RxNode *rx_nonunicode_astral_tail(RxCtx *c, unsigned int cp) {
    RxNode *hi = rx_node(c, RX_CHAR);
    hi->cp = 0xD800u + ((cp - 0x10000u) >> 10);
    RxNode *lo = rx_node(c, RX_CHAR);
    lo->cp = 0xDC00u + ((cp - 0x10000u) & 0x3FFu);
    RxNode *q = rx_parse_quant_tail(c, lo);
    RxNode *seq = rx_node(c, RX_SEQ);
    seq->a = hi; seq->b = q;
    return seq;
}
static RxNode *rx_parse_term(RxCtx *c) {
    if (c->pos >= c->len) return NULL;
    RxNode *atom = NULL;
    int ch = (unsigned char)c->p[c->pos];
    if (ch == '(') {
        c->pos++;
        if (c->pos < c->len && c->p[c->pos] == '?') {
            c->pos++;
            if (c->pos < c->len && c->p[c->pos] == ':') {
                c->pos++;
                atom = rx_parse_alt(c);
                if (!atom) return NULL;
                if (c->pos >= c->len || c->p[c->pos] != ')') { rx_err(c, "unterminated group"); return NULL; }
                c->pos++;
                return rx_parse_quant_tail(c, atom);
            }
            if (c->pos < c->len && (c->p[c->pos] == '=' || c->p[c->pos] == '!')) {
                int neg = c->p[c->pos] == '!'; c->pos++;
                int before = c->ncap;
                RxNode *body = rx_parse_alt(c);
                if (!body) return NULL;
                if (c->pos >= c->len || c->p[c->pos] != ')') { rx_err(c, "unterminated group"); return NULL; }
                c->pos++;
                RxNode *g = rx_node(c, RX_LOOK);
                g->kind = neg ? RX_LK_NEG : RX_LK_POS;
                g->min = before + 1; g->max = c->ncap;
                g->a = body;
                return g;
            }
            if (c->pos + 1 < c->len && c->p[c->pos] == '<' && (c->p[c->pos+1] == '=' || c->p[c->pos+1] == '!')) {
                int neg = c->p[c->pos+1] == '!'; c->pos += 2;
                int before = c->ncap;
                RxNode *body = rx_parse_alt(c);
                if (!body) return NULL;
                if (c->pos >= c->len || c->p[c->pos] != ')') { rx_err(c, "unterminated group"); return NULL; }
                c->pos++;
                RxNode *g = rx_node(c, RX_LOOK);
                g->kind = (neg ? RX_LK_NEG : 0) | RX_LK_BEHIND;
                g->min = before + 1; g->max = c->ncap;
                g->a = body;
                return g;
            }
            if (c->pos < c->len && c->p[c->pos] == '<') {
                c->pos++;
                int st = c->pos;
                while (c->pos < c->len && c->p[c->pos] != '>') c->pos++;
                if (c->pos >= c->len || c->pos == st) { rx_err(c, "invalid capture group name"); return NULL; }
                char *nm = xstrndup(c->p + st, (size_t)(c->pos - st));
                c->pos++;
                int nmok = nm[0] != 0 && (nm[0] == '$' || nm[0] == '_' || isalpha((unsigned char)nm[0]) || (unsigned char)nm[0] >= 0x80);
                for (int ni = 1; nmok && nm[ni]; ni++) {
                    unsigned char nc = (unsigned char)nm[ni];
                    if (!(nc == '$' || nc == '_' || isalnum(nc) || nc >= 0x80)) nmok = 0;
                }
                if (!nmok) { free(nm); rx_err(c, "invalid capture group name"); return NULL; }
                for (int ni = 0; ni < c->nnames; ni++) {
                    if (!strcmp(c->names[ni].name, nm) && !rx_paths_disjoint(&c->names[ni], c->path_id, c->path_side, c->path_len)) {
                        free(nm); rx_err(c, "duplicate capture group name"); return NULL;
                    }
                }
                if (c->ncap >= RX_MAX_CAPS) { free(nm); rx_err(c, "too many capture groups"); return NULL; }
                int cap = ++c->ncap;
                if (c->nnames == c->ncap_names) {
                    c->ncap_names = c->ncap_names ? c->ncap_names * 2 : 8;
                    c->names = (RxName *)xrealloc(c->names, sizeof(RxName) * (size_t)c->ncap_names);
                }
                RxName *rn = &c->names[c->nnames];
                memset(rn, 0, sizeof(*rn));
                rn->name = nm; rn->cap = cap;
                rn->depth = c->path_len;
                for (int pi = 0; pi < c->path_len; pi++) { rn->path_id[pi] = c->path_id[pi]; rn->path_side[pi] = c->path_side[pi]; }
                c->nnames++;
                RxNode *body = rx_parse_alt(c);
                if (!body) return NULL;
                if (c->pos >= c->len || c->p[c->pos] != ')') { rx_err(c, "unterminated group"); return NULL; }
                c->pos++;
                RxNode *g = rx_node(c, RX_GROUP);
                g->cap = cap; g->a = body;
                return rx_parse_quant_tail(c, g);
            }
            if (c->pos < c->len && (c->p[c->pos] == 'i' || c->p[c->pos] == 'm' ||
                                    c->p[c->pos] == 's' || c->p[c->pos] == '-')) {
                int add = 0, rem = 0, seen = 0, dash = 0, valid = 0;
                while (c->pos < c->len) {
                    char m = c->p[c->pos];
                    if (m == 'i' || m == 'm' || m == 's') {
                        int bit = m == 'i' ? RX_F_ICASE : (m == 'm' ? RX_F_MULTILINE : RX_F_DOTALL);
                        if (seen & bit) { rx_err(c, "repeated flag in flag group"); return NULL; }
                        seen |= bit;
                        if (dash) rem |= bit; else add |= bit;
                        c->pos++; valid = 1;
                    } else if (m == '-') {
                        if (dash) { rx_err(c, "multiple dashes in flag group"); return NULL; }
                        dash = 1; c->pos++;
                    } else break;
                }
                if (c->pos < c->len && c->p[c->pos] == ':' && valid) {
                    c->pos++;
                    int old_i = c->icase, old_m = c->multiline, old_s = c->dotall;
                    if (add & RX_F_ICASE) c->icase = 1;
                    if (add & RX_F_MULTILINE) c->multiline = 1;
                    if (add & RX_F_DOTALL) c->dotall = 1;
                    if (rem & RX_F_ICASE) c->icase = 0;
                    if (rem & RX_F_MULTILINE) c->multiline = 0;
                    if (rem & RX_F_DOTALL) c->dotall = 0;
                    RxNode *body = rx_parse_alt(c);
                    int closed = 0;
                    if (body && c->pos < c->len && c->p[c->pos] == ')') { c->pos++; closed = 1; }
                    c->icase = old_i; c->multiline = old_m; c->dotall = old_s;
                    if (!body) return NULL;
                    if (!closed) { rx_err(c, "unterminated group"); return NULL; }
                    return rx_parse_quant_tail(c, body);
                }
                rx_err(c, c->pos < c->len && c->p[c->pos] == ':' ? "invalid flag group" : "invalid group");
                return NULL;
            }
            rx_err(c, "invalid group"); return NULL;
        }
        if (c->ncap >= RX_MAX_CAPS) { rx_err(c, "too many capture groups"); return NULL; }
        int cap = ++c->ncap;
        RxNode *body = rx_parse_alt(c);
        if (!body) return NULL;
        if (c->pos >= c->len || c->p[c->pos] != ')') { rx_err(c, "unterminated group"); return NULL; }
        c->pos++;
        RxNode *g = rx_node(c, RX_GROUP);
        g->cap = cap; g->a = body;
        return rx_parse_quant_tail(c, g);
    }
    if (ch == '[') {
        c->pos++;
        atom = rx_parse_class(c);
        if (!atom) return NULL;
        return rx_parse_quant_tail(c, atom);
    }
    if (ch == '.') {
        c->pos++;
        atom = rx_node(c, RX_ANY);
        return rx_parse_quant_tail(c, atom);
    }
    if (ch == '^') { c->pos++; atom = rx_node(c, RX_BOL); return atom; }
    if (ch == '$') { c->pos++; atom = rx_node(c, RX_EOL); return atom; }
    if (ch == '\\') {
        c->pos++;
        if (c->unicode && c->pos < c->len && (c->p[c->pos] == 'p' || c->p[c->pos] == 'P')) {
            int pneg = c->p[c->pos++] == 'P';
            int pidx = rx_class_new(c);
            RxClass *pcl = &c->classes[pidx];
            pcl->neg = 0;
            if (!rx_read_unicode_prop(c, pneg, pcl)) return NULL;
            RxNode *pn = rx_node(c, RX_CLASS); pn->cls = pidx;
            return rx_parse_quant_tail(c, pn);
        }
        if (c->pos < c->len && c->p[c->pos] == 'k' && c->pos + 1 < c->len && c->p[c->pos+1] == '<') {
            int save = c->pos; c->pos += 2;
            int st = c->pos;
            while (c->pos < c->len && c->p[c->pos] != '>') c->pos++;
            if (c->pos < c->len && c->pos > st) {
                RxNode *n = rx_node(c, RX_BACKREF);
                n->name = xstrndup(c->p + st, (size_t)(c->pos - st));
                n->cap = 0;
                c->pos++;
                return rx_parse_quant_tail(c, n);
            }
            c->pos = save;
        }
        unsigned int cp = 0; int is_cls = 0, asrt = 0;
        if (!rx_parse_escape_cp(c, &cp, &is_cls, 0, &asrt)) { rx_err(c, "invalid escape"); return NULL; }
        if (asrt == RX_WORDB || asrt == RX_NWORDB) { atom = rx_node(c, asrt); return atom; }
        if (asrt == -1) {
            atom = rx_node(c, RX_BACKREF); atom->cap = (int)cp;
            return rx_parse_quant_tail(c, atom);
        }
        if (is_cls) {
            int idx = rx_class_new(c);
            RxClass *cl = &c->classes[idx];
            cl->neg = 0;
            rx_class_escape_add(c, cl, (char)cp);
            atom = rx_node(c, RX_CLASS); atom->cls = idx;
            return rx_parse_quant_tail(c, atom);
        }
        if (!c->unicode && cp > 0xFFFFu) return rx_nonunicode_astral_tail(c, cp);
        atom = rx_node(c, RX_CHAR); atom->cp = cp;
        return rx_parse_quant_tail(c, atom);
    }
    {
        int step = 1;
        unsigned int cp = rx_utf8_dec(c->p, c->len, c->pos, &step);
        c->pos += step;
        if (c->unicode && (cp == ']' || cp == '}')) { rx_err(c, cp == ']' ? "unmatched ]" : "unmatched }"); return NULL; }
        if (!c->unicode && cp > 0xFFFFu) return rx_nonunicode_astral_tail(c, cp);
        atom = rx_node(c, RX_CHAR); atom->cp = cp;
        return rx_parse_quant_tail(c, atom);
    }
}

static RxNode *rx_parse_quant_tail(RxCtx *c, RxNode *atom) {
    if (!atom || c->pos >= c->len) return atom;
    int min = -1, max = -1;
    char ch = c->p[c->pos];
    int saw_brace = (ch == '{');
    if (ch == '*') { min = 0; max = -1; c->pos++; }
    else if (ch == '+') { min = 1; max = -1; c->pos++; }
    else if (ch == '?') { min = 0; max = 1; c->pos++; }
    else if (ch == '{') {
        int save = c->pos; c->pos++;
        int ok1 = 0, ok2 = 0;
        int m1 = rx_parse_uint(c, &ok1);
        if (ok1 && c->pos < c->len && c->p[c->pos] == '}') {
            c->pos++; min = max = m1;
        } else if (ok1 && c->pos < c->len && c->p[c->pos] == ',') {
            c->pos++;
            if (c->pos < c->len && c->p[c->pos] == '}') { min = m1; max = -1; c->pos++; }
            else {
                int m2 = rx_parse_uint(c, &ok2);
                if (ok2 && c->pos < c->len && c->p[c->pos] == '}') {
                    c->pos++; min = m1; max = m2;
                    if (max < min) { rx_err(c, "numbers out of order in quantifier"); return NULL; }
                } else { c->pos = save; }
            }
        } else c->pos = save;
        if (min < 0) {
            if (saw_brace && c->unicode) { rx_err(c, "incomplete quantifier"); return NULL; }
            return atom;
        }
    }
    if (min < 0) return atom;
    int lazy = 0;
    if (c->pos < c->len && c->p[c->pos] == '?') { lazy = 1; c->pos++; }
    RxNode *r = rx_node(c, RX_REPEAT);
    r->a = atom; r->min = min; r->max = max; r->lazy = lazy;
    return r;
}

/* ---- bytecode compiler ---- */
static int rx_sub_emit(RxSub *s, int op) {
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->code = (RxInst *)xrealloc(s->code, sizeof(RxInst) * (size_t)s->cap);
    }
    RxInst *in = &s->code[s->n];
    memset(in, 0, sizeof(*in));
    in->op = op;
    return s->n++;
}
static void rx_compile_node(RxCtx *c, RxSub *s, RxNode *n);
static void rx_compile_opt_tail(RxCtx *c, RxSub *s, RxNode *body, int remaining, int lazy, int *splits, int *nsplits, int maxs) {
    if (remaining <= 0) return;
    int sp = rx_sub_emit(s, RI_SPLIT);
    if (*nsplits < maxs) splits[(*nsplits)++] = sp;
    int bodyStart = s->n;
    rx_compile_node(c, s, body);
    s->code[sp].aux = lazy;
    s->code[sp].x = bodyStart;
    rx_compile_opt_tail(c, s, body, remaining - 1, lazy, splits, nsplits, maxs);
}
static void rx_compile_node(RxCtx *c, RxSub *s, RxNode *n) {
    if (!n || c->err) return;
    int i;
    switch (n->type) {
        case RX_CHAR: i = rx_sub_emit(s, RI_CHAR); s->code[i].cp = n->cp; s->code[i].flags = n->flags; break;
        case RX_ANY: i = rx_sub_emit(s, RI_ANY); s->code[i].flags = n->flags; break;
        case RX_CLASS: {
            RxClass *cl = &c->classes[n->cls];
            if (cl->ns > 0) {
                int has_cp = (cl->n > 0) ? 1 : 0;
                int n_nonempty = 0;
                while (n_nonempty < cl->ns && cl->s[n_nonempty].n > 0) n_nonempty++;
                int total = cl->ns + has_cp;
                int *jmps = (int *)malloc(sizeof(int) * (size_t)total);
                if (!jmps) exit(70);
                int prev_split = -1;
                for (int ai = 0; ai < total; ai++) {
                    if (ai < total - 1) {
                        int sp = rx_sub_emit(s, RI_SPLIT);
                        if (prev_split >= 0) s->code[prev_split].y = s->n - 1;
                        s->code[sp].x = s->n;
                        prev_split = sp;
                    } else if (prev_split >= 0) {
                        s->code[prev_split].y = s->n;
                    }
                    if (ai < n_nonempty) {
                        RxStr *st = &cl->s[ai];
                        for (int k = 0; k < st->n; k++) { int ci = rx_sub_emit(s, RI_CHAR); s->code[ci].cp = st->cp[k]; s->code[ci].flags = n->flags; }
                    } else if (has_cp && ai == n_nonempty) {
                        int ci = rx_sub_emit(s, RI_CLASS); s->code[ci].aux = n->cls; s->code[ci].flags = n->flags;
                    } else {
                        /* empty string alternative comes last */
                    }
                    jmps[ai] = rx_sub_emit(s, RI_JMP);
                }
                int end = s->n;
                for (int ai = 0; ai < total; ai++) s->code[jmps[ai]].x = end;
                free(jmps);
            } else {
                i = rx_sub_emit(s, RI_CLASS); s->code[i].aux = n->cls; s->code[i].flags = n->flags;
            }
            break;
        }
        case RX_BOL: i = rx_sub_emit(s, RI_BOL); s->code[i].flags = n->flags; break;
        case RX_EOL: i = rx_sub_emit(s, RI_EOL); s->code[i].flags = n->flags; break;
        case RX_WORDB: i = rx_sub_emit(s, RI_WORDB); s->code[i].flags = n->flags; break;
        case RX_NWORDB: i = rx_sub_emit(s, RI_NWORDB); s->code[i].flags = n->flags; break;
        case RX_SEQ: rx_compile_node(c, s, n->a); rx_compile_node(c, s, n->b); break;
        case RX_ALT: {
            int sp = rx_sub_emit(s, RI_SPLIT);
            int a0 = s->n;
            rx_compile_node(c, s, n->a);
            int jp = rx_sub_emit(s, RI_JMP);
            int b0 = s->n;
            rx_compile_node(c, s, n->b);
            int end = s->n;
            s->code[sp].x = a0; s->code[sp].y = b0;
            s->code[jp].x = end;
            break;
        }
        case RX_GROUP:
            if (n->cap > 0) { i = rx_sub_emit(s, RI_SAVE); s->code[i].x = n->cap * 2; }
            rx_compile_node(c, s, n->a);
            if (n->cap > 0) { i = rx_sub_emit(s, RI_SAVE); s->code[i].x = n->cap * 2 + 1; }
            break;
        case RX_BACKREF: {
            int cap = n->cap;
            int brset = -1;
            if (!cap && n->name) {
                int matched = 0, firstcap = 0;
                for (int k = 0; k < c->nnames; k++) if (!strcmp(c->names[k].name, n->name)) {
                    if (!firstcap) firstcap = c->names[k].cap;
                    matched++;
                }
                if (!matched) { rx_err(c, "invalid named backreference"); return; }
                cap = firstcap;
                if (matched > 1) {
                    RxProg *bp = c->prog;
                    bp->backref_sets = (int **)xrealloc(bp->backref_sets, sizeof(int *) * (size_t)(bp->nbackref_sets + 1));
                    bp->backref_set_lens = (int *)xrealloc(bp->backref_set_lens, sizeof(int) * (size_t)(bp->nbackref_sets + 1));
                    int *cs = (int *)xmalloc(sizeof(int) * (size_t)matched);
                    int ci = 0;
                    for (int k = 0; k < c->nnames; k++) if (!strcmp(c->names[k].name, n->name)) cs[ci++] = c->names[k].cap;
                    bp->backref_sets[bp->nbackref_sets] = cs;
                    bp->backref_set_lens[bp->nbackref_sets] = matched;
                    brset = bp->nbackref_sets++;
                }
            }
            if (cap <= 0 || cap > c->ncap) {
                char digs[16]; snprintf(digs, sizeof(digs), "%d", cap > 0 ? cap : 1);
                for (const char *dp = digs; *dp; dp++) { i = rx_sub_emit(s, RI_CHAR); s->code[i].cp = (unsigned int)*dp; s->code[i].flags = n->flags; }
                break;
            }
            i = rx_sub_emit(s, RI_BACKREF); s->code[i].x = cap; s->code[i].aux = brset; s->code[i].flags = n->flags;
            break;
        }
        case RX_LOOK: {
            RxSub *sub = (RxSub *)calloc(1, sizeof(RxSub));
            if (!sub) exit(70);
            rx_compile_node(c, sub, n->a);
            sub->cap_lo = n->min > 0 ? n->min : 1;
            sub->cap_hi = n->max;
            if (sub->n == 0) { int m = rx_sub_emit(sub, RI_MATCH); (void)m; }
            else { int m = rx_sub_emit(sub, RI_MATCH); (void)m; }
            i = rx_sub_emit(s, RI_LOOK);
            s->code[i].aux = n->kind;
            s->code[i].sub = sub;
            break;
        }
        case RX_REPEAT: {
            int mn = n->min, mx = n->max;
            if (mn > 10000 || (mx >= 0 && mx > 10000)) { rx_err(c, "quantifier too large"); return; }
            for (int k = 0; k < mn && !c->err; k++) rx_compile_node(c, s, n->a);
            if (mx < 0) {
                if (c->nloops >= RX_MAX_LOOPS) { rx_err(c, "too many loops"); return; }
                int lid = c->nloops++;
                int sp = rx_sub_emit(s, RI_SPLIT);
                int b0 = s->n;
                i = rx_sub_emit(s, RI_MARK); s->code[i].x = lid;
                rx_compile_node(c, s, n->a);
                i = rx_sub_emit(s, RI_CHECK); s->code[i].x = lid;
                i = rx_sub_emit(s, RI_JMP); s->code[i]. x = sp;
                int end = s->n;
                s->code[sp].x = n->lazy ? end : b0;
                s->code[sp].y = n->lazy ? b0 : end;
            } else if (mx > mn) {
                int extra = mx - mn;
                if (extra > 10000) { rx_err(c, "quantifier too large"); return; }
                int splits[128]; int ns = 0;
                /* Build optional tail iteratively; cap inline splits array. */
                if (extra > 127) extra = 127;
                rx_compile_opt_tail(c, s, n->a, extra, n->lazy, splits, &ns, 128);
                int end = s->n;
                for (int k = 0; k < ns; k++) {
                    s->code[splits[k]].y = end;
                    if (n->lazy) { int tmp = s->code[splits[k]].x; s->code[splits[k]].x = end; s->code[splits[k]].y = tmp; }
                }
            }
            break;
        }
        default: break;
    }
}

/* ---- VM: UTF-16 code-unit input model ---- */
typedef struct RxFrame {
    int pc, pos;
    int caps[RX_MAX_CAPS * 2 + 2];
    int marks[RX_MAX_LOOPS];
} RxFrame;
typedef struct RxInput { unsigned *u; int n; } RxInput;
static void rx_input_init(RxInput *in, const char *s) {
    U16Iter it; unsigned unit = 0;
    in->n = (int)string_utf16_length(s);
    in->u = (unsigned *)xmalloc(sizeof(unsigned) * (size_t)(in->n ? in->n : 1));
    u16_iter_init(&it, s);
    int k = 0;
    while (k < in->n && u16_iter_next(&it, &unit)) in->u[k++] = unit;
    in->n = k;
}
static void rx_input_free(RxInput *in) { free(in->u); in->u = NULL; in->n = 0; }
/* Read one character at a UTF-16 unit index. In Unicode mode a surrogate
 * pair is combined into one code point (step=2); otherwise one unit (step=1). */
static int rx_input_step(RxInput *in, int pos, unsigned *cp, int unicode) {
    if (pos < 0 || pos >= in->n) return 0;
    unsigned u = in->u[pos];
    if (unicode && u >= 0xD800u && u <= 0xDBFFu && pos + 1 < in->n) {
        unsigned lo = in->u[pos + 1];
        if (lo >= 0xDC00u && lo <= 0xDFFFu) {
            *cp = 0x10000u + ((u - 0xD800u) << 10) + (lo - 0xDC00u);
            return 2;
        }
    }
    *cp = u;
    return 1;
}
static int rx_prev_cp(RxInput *in, int pos, unsigned *cp, int unicode, int *start) {
    if (pos <= 0) return 0;
    int st = pos - 1;
    unsigned u = in->u[st];
    if (unicode && u >= 0xDC00u && u <= 0xDFFFu && st > 0) {
        unsigned hi = in->u[st - 1];
        if (hi >= 0xD800u && hi <= 0xDBFFu) {
            *cp = 0x10000u + ((hi - 0xD800u) << 10) + (u - 0xDC00u);
            if (start) *start = st - 1;
            return 2;
        }
    }
    *cp = u;
    if (start) *start = st;
    return 1;
}
static int rx_line_at(RxInput *in, int pos, int unicode) {
    unsigned cp = 0;
    if (!rx_input_step(in, pos, &cp, unicode)) return 0;
    return rx_is_line_term(cp);
}
static int rx_line_before(RxInput *in, int pos, int unicode) {
    unsigned cp = 0;
    if (!rx_prev_cp(in, pos, &cp, unicode, NULL)) return 0;
    return rx_is_line_term(cp);
}
static int rx_class_match(RxClass *cl, unsigned cp, int icase, int unicode) {
    int found = 0;
    if (icase) cp = rx_canon_cp(cp, unicode);
    for (int i = 0; i < cl->n; i++)
        if (cp >= cl->r[i].lo && cp <= cl->r[i].hi) { found = 1; break; }
    return cl->neg ? !found : found;
}
static int rx_exec_sub(RxProg *p, RxInput *in, RxSub *sub, int start,
                       int *caps_in, int *out_end, int *caps_out, int need_end, int want_end);
static int rx_exec_sub(RxProg *p, RxInput *in, RxSub *sub, int start,
                       int *caps_in, int *out_end, int *caps_out, int need_end, int want_end) {
    RxFrame *stk = (RxFrame *)malloc(sizeof(RxFrame) * RX_STACK_MAX);
    if (!stk) exit(70);
    int sp = 0;
    int caps[RX_MAX_CAPS * 2 + 2];
    int marks[RX_MAX_LOOPS];
    memcpy(caps, caps_in, sizeof(caps));
    for (int i = 0; i < RX_MAX_LOOPS; i++) marks[i] = -1;
    int pc = 0, pos = start, steps = 0, ok = 0, result_end = start;
    for (;;) {
        if (++steps > RX_STEP_LIMIT) goto fail_pop;
        if (pc < 0 || pc >= sub->n) goto fail_pop;
        RxInst *inst = &sub->code[pc++];
        int fail = 0;
        switch (inst->op) {
            case RI_MATCH:
                if (need_end && pos != want_end) { fail = 1; break; }
                result_end = pos; ok = 1; goto done;
            case RI_CHAR: {
                if (!p->unicode && inst->cp > 0xFFFFu) {
                    unsigned hi = 0xD800u + ((inst->cp - 0x10000u) >> 10);
                    unsigned lo = 0xDC00u + ((inst->cp - 0x10000u) & 0x3FFu);
                    if (pos + 1 >= in->n || in->u[pos] != hi || in->u[pos + 1] != lo) { fail = 1; break; }
                    pos += 2; break;
                }
                unsigned cp = 0; int step = rx_input_step(in, pos, &cp, p->unicode);
                if (!step) { fail = 1; break; }
                unsigned a = cp, b = inst->cp;
                if (inst->flags & RX_F_ICASE) { a = rx_canon_cp(a, p->unicode); b = rx_canon_cp(b, p->unicode); }
                if (a != b) { fail = 1; break; }
                pos += step; break;
            }
            case RI_CLASS: {
                unsigned cp = 0; int step = rx_input_step(in, pos, &cp, p->unicode);
                if (!step || !rx_class_match(&p->classes[inst->aux], cp, (inst->flags & RX_F_ICASE) != 0, p->unicode)) { fail = 1; break; }
                pos += step; break;
            }
            case RI_ANY: {
                unsigned cp = 0; int step = rx_input_step(in, pos, &cp, p->unicode);
                if (!step) { fail = 1; break; }
                if (!(inst->flags & RX_F_DOTALL) && rx_is_line_term(cp)) { fail = 1; break; }
                pos += step; break;
            }
            case RI_SPLIT:
                if (sp < RX_STACK_MAX) {
                    RxFrame *f = &stk[sp++];
                    f->pc = inst->y; f->pos = pos;
                    memcpy(f->caps, caps, sizeof(caps));
                    memcpy(f->marks, marks, sizeof(marks));
                }
                pc = inst->x; break;
            case RI_JMP: pc = inst->x; break;
            case RI_SAVE: caps[inst->x] = pos; break;
            case RI_BOL:
                if (!(pos == 0 || ((inst->flags & RX_F_MULTILINE) && rx_line_before(in, pos, p->unicode)))) fail = 1;
                break;
            case RI_EOL:
                if (!(pos == in->n || ((inst->flags & RX_F_MULTILINE) && rx_line_at(in, pos, p->unicode)))) fail = 1;
                break;
            case RI_WORDB:
            case RI_NWORDB: {
                int left = 0, right = 0;
                unsigned c = 0;
                if (rx_prev_cp(in, pos, &c, p->unicode, NULL)) left = rx_is_word_cp_flags(c, (inst->flags & RX_F_ICASE) != 0, p->unicode);
                if (rx_input_step(in, pos, &c, p->unicode)) right = rx_is_word_cp_flags(c, (inst->flags & RX_F_ICASE) != 0, p->unicode);
                int isb = left != right;
                if ((inst->op == RI_WORDB && !isb) || (inst->op == RI_NWORDB && isb)) fail = 1;
                break;
            }
            case RI_BACKREF: {
                int b = inst->x;
                if (inst->aux >= 0 && p && inst->aux < p->nbackref_sets) {
                    int *cslist = p->backref_sets[inst->aux];
                    int clen = p->backref_set_lens[inst->aux];
                    b = 0;
                    for (int ci = 0; ci < clen; ci++) {
                        int cc = cslist[ci];
                        if (cc > 0 && cc <= RX_MAX_CAPS && caps[cc * 2] >= 0) { b = cc; break; }
                    }
                }
                int cs = (b * 2 <= RX_MAX_CAPS * 2 + 1) ? caps[b * 2] : -1;
                int ce = (b * 2 + 1 <= RX_MAX_CAPS * 2 + 1) ? caps[b * 2 + 1] : -1;
                if (cs >= 0 && ce >= cs) {
                    if (!(inst->flags & RX_F_ICASE)) {
                        int blen = ce - cs;
                        if (pos + blen > in->n) { fail = 1; break; }
                        for (int k = 0; k < blen; k++) if (in->u[pos + k] != in->u[cs + k]) { fail = 1; break; }
                        if (!fail) pos += blen;
                    } else {
                        int cpos = cs;
                        while (!fail && cpos < ce) {
                            unsigned a = 0, bch = 0;
                            int sa = rx_input_step(in, cpos, &a, p->unicode);
                            if (!sa) { fail = 1; break; }
                            int sb = rx_input_step(in, pos, &bch, p->unicode);
                            if (!sb) { fail = 1; break; }
                            if (rx_canon_cp(a, p->unicode) != rx_canon_cp(bch, p->unicode)) { fail = 1; break; }
                            cpos += sa; pos += sb;
                        }
                    }
                }
                break;
            }
            case RI_MARK: marks[inst->x] = pos; break;
            case RI_CHECK: if (inst->x >= 0 && inst->x < RX_MAX_LOOPS && pos == marks[inst->x]) fail = 1; break;
            case RI_LOOK: {
                RxSub *sub2 = inst->sub;
                int kind = inst->aux;
                int behind = (kind & RX_LK_BEHIND) != 0;
                int neg = (kind & RX_LK_NEG) != 0;
                int sub_caps[RX_MAX_CAPS * 2 + 2];
                memcpy(sub_caps, caps, sizeof(sub_caps));
                if (sub2) for (int g = sub2->cap_lo; g <= sub2->cap_hi && g <= RX_MAX_CAPS; g++) { sub_caps[g*2] = -1; sub_caps[g*2+1] = -1; }
                int matched = 0, mend = pos;
                int use_caps[RX_MAX_CAPS * 2 + 2];
                if (!behind) {
                    if (sub2 && rx_exec_sub(p, in, sub2, pos, sub_caps, &mend, use_caps, 0, 0)) matched = 1;
                } else {
                    int cand = pos;
                    while (cand >= 0) {
                        int trunc_caps[RX_MAX_CAPS * 2 + 2];
                        memcpy(trunc_caps, sub_caps, sizeof(trunc_caps));
                        int lo = sub2 ? sub2->cap_lo : 1, hi = sub2 ? sub2->cap_hi : 0;
                        for (int g = lo; g <= hi && g <= RX_MAX_CAPS; g++) { trunc_caps[g*2] = -1; trunc_caps[g*2+1] = -1; }
                        if (sub2 && rx_exec_sub(p, in, sub2, cand, trunc_caps, &mend, use_caps, 1, pos) && mend == pos) { matched = 1; break; }
                        if (cand == 0) break;
                        cand--;
                    }
                }
                if (neg) { if (matched) fail = 1; }
                else {
                    if (!matched) fail = 1;
                    else memcpy(caps, use_caps, sizeof(caps));
                }
                break;
            }
            default: fail = 1; break;
        }
        if (fail) {
        fail_pop:
            if (sp <= 0) break;
            RxFrame *f = &stk[--sp];
            pc = f->pc; pos = f->pos;
            memcpy(caps, f->caps, sizeof(caps));
            memcpy(marks, f->marks, sizeof(marks));
            continue;
        }
    }
done:
    free(stk);
    if (ok) {
        if (out_end) *out_end = result_end;
        if (caps_out) memcpy(caps_out, caps, sizeof(caps));
    }
    return ok;
}
static int rx_search_in(RxProg *p, RxInput *in, int start, regmatch_t *pm, int nmatch) {
    if (!p || !p->main) return 0;
    int slen = in->n;
    if (start < 0 || start > slen) return 0;
    int init_caps[RX_MAX_CAPS * 2 + 2];
    for (int i = 0; i < RX_MAX_CAPS * 2 + 2; i++) init_caps[i] = -1;
    int cand = start;
    while (cand <= slen) {
        int end = cand;
        int ocaps[RX_MAX_CAPS * 2 + 2];
        if (rx_exec_sub(p, in, p->main, cand, init_caps, &end, ocaps, 0, 0)) {
            int n = nmatch;
            if (n > RX_MAX_CAPS) n = RX_MAX_CAPS;
            for (int i = 0; i < n; i++) {
                int cs = ocaps[i * 2], ce = ocaps[i * 2 + 1];
                if (cs < 0 || ce < cs) { pm[i].rm_so = -1; pm[i].rm_eo = -1; }
                else { pm[i].rm_so = (regoff_t)(cs - start); pm[i].rm_eo = (regoff_t)(ce - start); }
            }
            return 1;
        }
        if (p->sticky) return 0;
        if (cand == slen) break;
        if (p->unicode && in->u[cand] >= 0xD800u && in->u[cand] <= 0xDBFFu &&
            cand + 1 < slen && in->u[cand + 1] >= 0xDC00u && in->u[cand + 1] <= 0xDFFFu) cand += 2;
        else cand++;
    }
    return 0;
}
static int rx_search(RxProg *p, const char *s, int start, regmatch_t *pm, int nmatch) {
    if (!p || !p->main) return 0;
    RxInput in; rx_input_init(&in, s);
    int ok = rx_search_in(p, &in, start, pm, nmatch);
    rx_input_free(&in);
    return ok;
}

static int rx_ncap(RxProg *p) { return p ? p->ncap : 0; }
static int rx_name_count(RxProg *p) { return p ? p->nnames : 0; }
static const char *rx_name_at(RxProg *p, int i, int *cap) {
    if (!p || i < 0 || i >= p->nnames) { *cap = 0; return NULL; }
    *cap = p->names[i].cap; return p->names[i].name;
}
static void rx_free_sub(RxSub *s) {
    if (!s) return;
    if (s->code) {
        for (int i = 0; i < s->n; i++) if (s->code[i].op == RI_LOOK && s->code[i].sub) rx_free_sub(s->code[i].sub);
        free(s->code);
    }
    free(s);
}
static void rx_free(RxProg *p) {
    if (!p) return;
    rx_free_sub(p->main);
    if (p->classes) { for (int i = 0; i < p->nclasses; i++) rx_class_free(&p->classes[i]); free(p->classes); }
    if (p->names) { for (int i = 0; i < p->nnames; i++) free(p->names[i].name); free(p->names); }
    if (p->backref_sets) { for (int i = 0; i < p->nbackref_sets; i++) free(p->backref_sets[i]); free(p->backref_sets); }
    free(p->backref_set_lens);
    free(p);
}
static int rx_compile(const char *pattern, const char *flags, RxProg **out, char *errbuf, size_t errcap) {
    RxCtx c; memset(&c, 0, sizeof(c));
    c.p = pattern ? pattern : ""; c.len = (int)strlen(c.p);
    if (flags) {
        c.icase = strchr(flags, 'i') != NULL;
        c.multiline = strchr(flags, 'm') != NULL;
        c.dotall = strchr(flags, 's') != NULL;
        c.unicode = strchr(flags, 'u') != NULL || strchr(flags, 'v') != NULL;
        c.is_v = strchr(flags, 'v') != NULL;
    }
    RxProg *p = (RxProg *)calloc(1, sizeof(RxProg));
    if (!p) exit(70);
    p->icase = c.icase; p->multiline = c.multiline; p->dotall = c.dotall; p->unicode = c.unicode;
    p->sticky = flags && strchr(flags, 'y') != NULL;
    c.prog = p;
    RxNode *root = NULL;
    if (c.len == 0) root = rx_node(&c, RX_SEQ);
    else {
        root = rx_parse_alt(&c);
        if (!c.err && c.pos < c.len) rx_err(&c, "unmatched parenthesis");
    }
    if (c.err) {
        if (errbuf && errcap) snprintf(errbuf, errcap, "%s", c.msg[0] ? c.msg : "invalid regular expression");
        goto fail;
    }
    RxSub *sub = (RxSub *)calloc(1, sizeof(RxSub));
    if (!sub) exit(70);
    int s0 = rx_sub_emit(sub, RI_SAVE); sub->code[s0].x = 0;
    if (root && root->type != RX_SEQ) rx_compile_node(&c, sub, root);
    else if (root && (root->a || root->b)) rx_compile_node(&c, sub, root);
    int s1 = rx_sub_emit(sub, RI_SAVE); sub->code[s1].x = 1;
    rx_sub_emit(sub, RI_MATCH);
    if (c.err) {
        if (errbuf && errcap) snprintf(errbuf, errcap, "%s", c.msg);
        rx_free_sub(sub);
        goto fail;
    }
    p->main = sub;
    p->classes = c.classes; p->nclasses = c.nclasses; p->ccap = c.ccap;
    p->names = c.names; p->nnames = c.nnames;
    p->ncap = c.ncap; p->nloops = c.nloops;
    while (c.all) { RxNode *nx = c.all->alloc; free(c.all); c.all = nx; }
    *out = p;
    return 1;
fail:
    while (c.all) { RxNode *nx = c.all->alloc; free(c.all); c.all = nx; }
    if (p) { p->main = NULL; p->classes = c.classes; p->nclasses = c.nclasses; p->names = c.names; p->nnames = c.nnames; rx_free(p); }
    *out = NULL;
    return 0;
}