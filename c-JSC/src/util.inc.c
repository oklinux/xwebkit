static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) { fprintf(stderr, "xcjs: out of memory\n"); exit(70); }
    return p;
}
static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) { fprintf(stderr, "xcjs: out of memory\n"); exit(70); }
    return q;
}
static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}
static char *xstrndup(const char *s, size_t n) {
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

typedef struct { char *data; size_t len, cap; } Buf;
static void buf_init(Buf *b) { b->data = NULL; b->len = b->cap = 0; }
static void buf_reserve(Buf *b, size_t extra) {
    if (b->len + extra + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 64;
        while (nc < b->len + extra + 1) nc *= 2;
        b->data = xrealloc(b->data, nc);
        b->cap = nc;
    }
}
static void buf_append_n(Buf *b, const char *s, size_t n) {
    buf_reserve(b, n);
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = 0;
}
static void buf_append(Buf *b, const char *s) { buf_append_n(b, s, strlen(s)); }
static void buf_putc(Buf *b, char c) { buf_reserve(b, 1); b->data[b->len++] = c; b->data[b->len] = 0; }
static char *buf_take(Buf *b) {
    if (!b->data) return xstrdup("");
    return b->data;
}

/* Decode one UTF-8 sequence or WTF-8 encoded surrogate code point. Strict
 * scalar sequences and WTF-8 surrogates are accepted; overlong, truncated and
 * out-of-range sequences return 0. */
static int string_decode_wtf8(const unsigned char *p, size_t rem, unsigned *cp, size_t *used) {
    if (!rem) return 0;
    unsigned b0 = p[0];
    if (b0 < 0x80u) { *cp = b0; *used = 1; return 1; }
    if (b0 >= 0xC2u && b0 <= 0xDFu) {
        if (rem < 2 || (p[1] & 0xC0u) != 0x80u) return 0;
        *cp = ((b0 & 0x1Fu) << 6) | (p[1] & 0x3Fu); *used = 2; return 1;
    }
    if (b0 >= 0xE0u && b0 <= 0xEFu) {
        if (rem < 3 || (p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u) return 0;
        if (b0 == 0xE0u && p[1] < 0xA0u) return 0;
        *cp = ((b0 & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
        *used = 3; return 1;
    }
    if (b0 >= 0xF0u && b0 <= 0xF4u) {
        if (rem < 4 || (p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u || (p[3] & 0xC0u) != 0x80u) return 0;
        if (b0 == 0xF0u && p[1] < 0x90u) return 0;
        if (b0 == 0xF4u && p[1] >= 0x90u) return 0;
        *cp = ((b0 & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu);
        *used = 4; return 1;
    }
    return 0;
}

/* Append one code point in WTF-8 form (lone surrogates use their 3-byte
   encoding so they round-trip through string storage). */
static void string_append_wtf8_cp(Buf *b, unsigned cp) {
    if (cp <= 0x7Fu) buf_putc(b, (char)cp);
    else if (cp <= 0x7FFu) {
        buf_putc(b, (char)(0xC0 | (cp >> 6)));
        buf_putc(b, (char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFFu) {
        buf_putc(b, (char)(0xE0 | (cp >> 12)));
        buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        buf_putc(b, (char)(0x80 | (cp & 0x3F)));
    } else {
        buf_putc(b, (char)(0xF0 | (cp >> 18)));
        buf_putc(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
        buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        buf_putc(b, (char)(0x80 | (cp & 0x3F)));
    }
}

/* Canonicalize WTF-8 storage by folding an adjacent high+low surrogate
   pair into the equivalent scalar UTF-8 sequence. ECMAScript strings are
   sequences of UTF-16 code units, so the 6-byte split representation and
   the 4-byte scalar representation denote the same string and must share
   one internal byte form for property keys and other byte-keyed tables. */
static char *string_wtf8_canonicalize(char *s) {
    if (!s) return s;
    unsigned char *p = (unsigned char *)s;
    size_t n = strlen(s), i = 0, o = 0;
    while (i < n) {
        unsigned cp = 0; size_t used = 0;
        if (string_decode_wtf8(p + i, n - i, &cp, &used)) {
            if (cp >= 0xD800u && cp <= 0xDBFFu && i + used < n) {
                unsigned lo = 0; size_t used2 = 0;
                if (string_decode_wtf8(p + i + used, n - i - used, &lo, &used2) &&
                    lo >= 0xDC00u && lo <= 0xDFFFu) {
                    unsigned scalar = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                    p[o++] = (unsigned char)(0xF0u | (scalar >> 18));
                    p[o++] = (unsigned char)(0x80u | ((scalar >> 12) & 0x3Fu));
                    p[o++] = (unsigned char)(0x80u | ((scalar >> 6) & 0x3Fu));
                    p[o++] = (unsigned char)(0x80u | (scalar & 0x3Fu));
                    i += used + used2;
                    continue;
                }
            }
            for (size_t k = 0; k < used; k++) p[o++] = p[i + k];
            i += used;
            continue;
        }
        p[o++] = p[i++];
    }
    p[o] = 0;
    return s;
}

/* ECMAScript string indexing counts UTF-16 code units, not UTF-8 bytes.
   Astral scalar values count as two units; a WTF-8 lone surrogate counts as
   one; invalid raw bytes are treated as one unit to keep length totals safe. */
static size_t string_utf16_length(const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t n = strlen((const char *)p), i = 0, units = 0;
    while (i < n) {
        unsigned cp = 0; size_t used = 0;
        if (string_decode_wtf8(p + i, n - i, &cp, &used)) {
            units += (cp > 0xFFFFu) ? 2u : 1u;
            i += used;
        } else { units++; i++; }
    }
    return units;
}

static int string_utf16_unit_at(const char *s, size_t idx, unsigned *unit) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t n = strlen((const char *)p), i = 0, pos = 0;
    while (i < n) {
        unsigned cp = 0; size_t used = 0;
        if (!string_decode_wtf8(p + i, n - i, &cp, &used)) {
            if (pos == idx) { if (unit) *unit = p[i]; return 1; }
            pos++; i++; continue;
        }
        if (cp > 0xFFFFu) {
            if (pos == idx) {
                if (unit) *unit = 0xD800u + ((cp - 0x10000u) >> 10);
                return 1;
            }
            if (pos + 1 == idx) {
                if (unit) *unit = 0xDC00u + ((cp - 0x10000u) & 0x3FFu);
                return 1;
            }
            pos += 2;
        } else {
            if (pos == idx) { if (unit) *unit = cp; return 1; }
            pos++;
        }
        i += used;
    }
    return 0;
}

static int string_utf16_code_point_at(const char *s, size_t idx, unsigned *out) {
    unsigned u = 0;
    if (!string_utf16_unit_at(s, idx, &u)) return 0;
    if (u >= 0xD800u && u <= 0xDBFFu) {
        unsigned lo = 0;
        if (string_utf16_unit_at(s, idx + 1, &lo) && lo >= 0xDC00u && lo <= 0xDFFFu)
            u = 0x10000u + ((u - 0xD800u) << 10) + (lo - 0xDC00u);
    }
    if (out) *out = u;
    return 1;
}

/* Slice by UTF-16 code-unit indices. If a slice cuts between a surrogate
   pair, the resulting half is encoded as a lone WTF-8 surrogate. */
static char *string_utf16_slice(const char *s, size_t start, size_t end) {
    Buf b; buf_init(&b);
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t n = strlen((const char *)p), i = 0, pos = 0;
    if (end < start) { size_t t = start; start = end; end = t; }
    while (i < n && pos < end) {
        unsigned cp = 0; size_t used = 0;
        if (!string_decode_wtf8(p + i, n - i, &cp, &used)) {
            if (pos >= start && pos < end) buf_putc(&b, (char)p[i]);
            pos++; i++; continue;
        }
        if (cp > 0xFFFFu) {
            int take_hi = (pos >= start && pos < end);
            int take_lo = (pos + 1 >= start && pos + 1 < end);
            if (take_hi && take_lo) buf_append_n(&b, (const char *)(p + i), used);
            else if (take_hi) string_append_wtf8_cp(&b, 0xD800u + ((cp - 0x10000u) >> 10));
            else if (take_lo) string_append_wtf8_cp(&b, 0xDC00u + ((cp - 0x10000u) & 0x3FFu));
            pos += 2;
        } else {
            if (pos >= start && pos < end) buf_append_n(&b, (const char *)(p + i), used);
            pos++;
        }
        i += used;
    }
    return buf_take(&b);
}

static char *string_utf16_unit_string(const char *s, size_t idx) {
    return string_utf16_slice(s, idx, idx + 1);
}

/* Byte offset at or after a UTF-16 unit position; a position inside a
   surrogate pair advances past the whole astral scalar. */
static size_t string_utf16_byte_offset_ceil(const char *s, size_t unit_idx) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t n = strlen((const char *)p), i = 0, pos = 0;
    while (i < n) {
        unsigned cp = 0; size_t used = 0;
        int ok = string_decode_wtf8(p + i, n - i, &cp, &used);
        if (!ok) { used = 1; cp = p[i]; }
        size_t units = (ok && cp > 0xFFFFu) ? 2u : 1u;
        if (unit_idx <= pos) return i;
        if (unit_idx < pos + units) return i + used;
        pos += units;
        i += used;
    }
    return n;
}

/* UTF-16 unit index corresponding to a valid byte offset in the string. */
static size_t string_utf16_index_from_byte(const char *s, size_t byte_off) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t n = strlen((const char *)p), i = 0, pos = 0;
    while (i < n && i < byte_off) {
        unsigned cp = 0; size_t used = 0;
        if (!string_decode_wtf8(p + i, n - i, &cp, &used)) { i++; pos++; continue; }
        if (i + used > byte_off) break;
        pos += (cp > 0xFFFFu) ? 2u : 1u;
        i += used;
    }
    return pos;
}

/* Streaming iterator over UTF-16 code units of a WTF-8 string. Astral
   scalars yield a high then low surrogate; lone surrogates and invalid bytes
   each yield one unit. */
typedef struct { const unsigned char *p; size_t n, i; unsigned pending; int has_pending; } U16Iter;
static void u16_iter_init(U16Iter *it, const char *s) {
    it->p = (const unsigned char *)(s ? s : "");
    it->n = strlen((const char *)it->p);
    it->i = 0; it->pending = 0; it->has_pending = 0;
}
static int u16_iter_next(U16Iter *it, unsigned *unit) {
    if (it->has_pending) { it->has_pending = 0; *unit = it->pending; return 1; }
    if (it->i >= it->n) return 0;
    unsigned cp = 0; size_t used = 0;
    if (!string_decode_wtf8(it->p + it->i, it->n - it->i, &cp, &used)) {
        cp = it->p[it->i]; used = 1;
    }
    it->i += used;
    if (cp > 0xFFFFu) {
        it->pending = 0xDC00u + ((cp - 0x10000u) & 0x3FFu);
        it->has_pending = 1;
        *unit = 0xD800u + ((cp - 0x10000u) >> 10);
        return 1;
    }
    *unit = cp;
    return 1;
}
/* Lexicographic comparison of UTF-16 code unit sequences. */
static int string_utf16_compare(const char *a, const char *b) {
    U16Iter ia, ib; unsigned ua = 0, ub = 0;
    u16_iter_init(&ia, a); u16_iter_init(&ib, b);
    for (;;) {
        int ha = u16_iter_next(&ia, &ua), hb = u16_iter_next(&ib, &ub);
        if (!ha || !hb) return (ha ? 1 : 0) - (hb ? 1 : 0);
        if (ua != ub) return ua < ub ? -1 : 1;
    }
}
/* Whether needle's code units occur in hay starting at UTF-16 unit start. */
static int string_utf16_matches_at(const char *hay, size_t start, const char *needle) {
    U16Iter ih, in; unsigned uh = 0, un = 0;
    u16_iter_init(&ih, hay); u16_iter_init(&in, needle);
    for (size_t k = 0; k < start; k++) if (!u16_iter_next(&ih, &uh)) return 0;
    for (;;) {
        int hn = u16_iter_next(&in, &un);
        if (!hn) return 1;
        if (!u16_iter_next(&ih, &uh) || uh != un) return 0;
    }
}
/* Find first occurrence of needle at or after UTF-16 unit start. Returns 1
   and sets out on success; empty needle matches at start when in range. */
static int string_utf16_find(const char *hay, const char *needle, size_t start, size_t *out) {
    size_t hl = string_utf16_length(hay), nl = string_utf16_length(needle);
    if (start > hl) return 0;
    if (nl == 0) { *out = start; return 1; }
    if (nl > hl) return 0;
    for (size_t p = start; p + nl <= hl; p++) {
        if (string_utf16_matches_at(hay, p, needle)) { *out = p; return 1; }
    }
    return 0;
}
