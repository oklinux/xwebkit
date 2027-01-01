/* c-JSC Node compatibility: legacy url module (Url, parse, format, resolve,
 * resolveObject, parseHost), urlToHttpOptions, domainToASCII/Unicode,
 * fileURLToPathBuffer. Pure C99. */

static void murl_augment_url(VM *vm, Obj *exp);
static Value murl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);

/* ---------------- UTF-8 / punycode helpers ---------------- */
static int murl_utf8_next(const unsigned char *s, size_t n, size_t *i, unsigned *cp) {
    if (*i >= n) return 0;
    unsigned c = s[*i];
    if (c < 0x80) { *cp = c; (*i)++; return 1; }
    int need; unsigned v, min;
    if ((c & 0xE0) == 0xC0) { need = 1; v = c & 0x1F; min = 0x80; }
    else if ((c & 0xF0) == 0xE0) { need = 2; v = c & 0x0F; min = 0x800; }
    else if ((c & 0xF8) == 0xF0) { need = 3; v = c & 0x07; min = 0x10000; }
    else return 0;
    if (*i + (size_t)need >= n + 0 && *i + (size_t)need >= n) return 0;
    if (*i + (size_t)need >= n + 1) return 0;
    for (int j = 1; j <= need; j++) {
        if (*i + (size_t)j >= n) return 0;
        unsigned b = s[*i + (size_t)j];
        if ((b & 0xC0) != 0x80) return 0;
        v = (v << 6) | (b & 0x3F);
    }
    if (v < min || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return 0;
    *cp = v; *i += (size_t)need + 1; return 1;
}

static unsigned murl_adapt(unsigned delta, unsigned numpoints, int firstt) {
    delta = firstt ? delta / 700u : delta / 2u;
    delta += delta / numpoints;
    unsigned k = 0;
    while (delta > ((36u - 1u) * 26u) / 2u) { delta /= (36u - 1u); k += 36u; }
    return k + (((36u - 1u + 1u) * delta) / (delta + 38u));
}
static char murl_puny_digit(unsigned d) { return d < 26 ? (char)('a' + d) : (char)('0' + (d - 26)); }
static int murl_puny_val(unsigned char c) {
    if (c >= 'a' && c <= 'z') return (int)(c - 'a');
    if (c >= 'A' && c <= 'Z') return (int)(c - 'A');
    if (c >= '0' && c <= '9') return (int)(c - '0' + 26);
    return -1;
}

static char *murl_puny_encode(const unsigned *cp, int len) {
    Buf out; buf_init(&out);
    int b = 0;
    for (int i = 0; i < len; i++) if (cp[i] < 0x80) { buf_putc(&out, (char)cp[i]); b++; }
    int h = b;
    if (b > 0) buf_putc(&out, '-');
    unsigned n = 128, delta = 0, bias = 72;
    while (h < len) {
        unsigned m = 0xFFFFFFFFu;
        for (int i = 0; i < len; i++) if (cp[i] >= n && cp[i] < m) m = cp[i];
        if (m - n > (0xFFFFFFFFu - delta) / (unsigned)(h + 1)) { free(buf_take(&out)); return NULL; }
        delta += (m - n) * (unsigned)(h + 1);
        n = m;
        for (int i = 0; i < len; i++) {
            if (cp[i] < n) { if (++delta == 0) { free(buf_take(&out)); return NULL; } }
            else if (cp[i] == n) {
                unsigned q = delta;
                for (unsigned k = 36;; k += 36) {
                    unsigned t = k <= bias ? 1u : (k >= bias + 26 ? 26u : k - bias);
                    if (q < t) break;
                    buf_putc(&out, murl_puny_digit(t + (q - t) % (36 - t)));
                    q = (q - t) / (36 - t);
                }
                buf_putc(&out, murl_puny_digit(q));
                bias = murl_adapt(delta, (unsigned)h + 1u, h == b);
                delta = 0; h++;
            }
        }
        delta++; n++;
    }
    return buf_take(&out);
}

static char *murl_puny_decode(const char *label) {
    const char *dash = NULL;
    for (const char *p = label; *p; p++) if (*p == '-') dash = p;
    unsigned *out = (unsigned *)xmalloc(sizeof(unsigned) * (strlen(label) + 2));
    int outn = 0;
    size_t pos = 0;
    if (dash) {
        pos = (size_t)(dash - label) + 1;
        for (size_t i = 0; i < pos - 1; i++) {
            if ((unsigned char)label[i] >= 0x80) { free(out); return NULL; }
            out[outn++] = (unsigned char)label[i];
        }
    }
    unsigned n = 128, i = 0, bias = 72;
    while (label[pos]) {
        unsigned oldi = i, w = 1;
        for (unsigned k = 36;; k += 36) {
            if (!label[pos]) { free(out); return NULL; }
            int digit = murl_puny_val((unsigned char)label[pos++]);
            if (digit < 0) { free(out); return NULL; }
            if ((unsigned)digit > (0xFFFFFFFFu - i) / w) { free(out); return NULL; }
            i += (unsigned)digit * w;
            unsigned t = k <= bias ? 1u : (k >= bias + 26 ? 26u : k - bias);
            if ((unsigned)digit < t) break;
            if (w > 0xFFFFFFFFu / (36u - t)) { free(out); return NULL; }
            w *= 36u - t;
        }
        unsigned numpoints = (unsigned)outn + 1u;
        bias = murl_adapt(i - oldi, numpoints, oldi == 0);
        if (i / numpoints > 0x10FFFFu - n) { free(out); return NULL; }
        n += i / numpoints;
        i %= numpoints;
        if (n > 0x10FFFFu || (n >= 0xD800u && n <= 0xDFFFu)) { free(out); return NULL; }
        for (int j = outn; j > (int)i; j--) out[j] = out[j - 1];
        out[i] = n; outn++; i++;
    }
    Buf b; buf_init(&b);
    for (int j = 0; j < outn; j++) string_append_wtf8_cp(&b, out[j]);
    free(out);
    return buf_take(&b);
}

static int murl_domain_bad_char(unsigned char c) {
    return c <= 0x20 || c == 0x7f || c == ' ' || c == '/' || c == ':' || c == '?' || c == '#' || c == '@' || c == '[' || c == ']' || c == '\\' || c == '<' || c == '>' || c == '"' || c == '`' || c == '|' || c == '{' || c == '}' || c == '^';
}

static char *murl_domain_ascii_str(const char *in) {
    if (!in) return xstrdup("");
    size_t n = strlen(in);
    if (n == 0) return xstrdup("");
    Buf mapped; buf_init(&mapped);
    size_t i = 0;
    while (i < n) {
        size_t j = i; unsigned cp = 0;
        if (!murl_utf8_next((const unsigned char *)in, n, &j, &cp)) { free(buf_take(&mapped)); return NULL; }
        if (cp == 0x3002 || cp == 0xFF0E || cp == 0xFF61) buf_putc(&mapped, '.');
        else if (cp < 0x80) {
            if (murl_domain_bad_char((unsigned char)cp)) { free(buf_take(&mapped)); return NULL; }
            if (cp >= 'A' && cp <= 'Z') cp = cp - 'A' + 'a';
            buf_putc(&mapped, (char)cp);
        } else string_append_wtf8_cp(&mapped, cp);
        i = j;
    }
    char *m = buf_take(&mapped);
    size_t mn = strlen(m);
    if (mn > 253 && !(mn == 254 && m[mn - 1] == '.')) { free(m); return NULL; }
    Buf out; buf_init(&out);
    size_t start = 0;
    for (;;) {
        size_t end = start;
        while (end < mn && m[end] != '.') end++;
        size_t ll = end - start;
        if (ll == 0) {
            /* preserve empty labels (Node keeps a..b / trailing dot) */
        } else {
            int ascii = 1;
            for (size_t k = start; k < end; k++) if ((unsigned char)m[k] >= 0x80 || (unsigned char)m[k] <= 0x20) ascii = 0;
            if (ascii) {
                for (size_t k = start; k < end; k++) if (murl_domain_bad_char((unsigned char)m[k])) { free(m); free(buf_take(&out)); return NULL; }
                buf_append_n(&out, m + start, ll);
            } else {
                unsigned *cp = (unsigned *)xmalloc(sizeof(unsigned) * (ll + 1));
                int cn = 0;
                size_t k = start;
                while (k < end) {
                    size_t nj = k; unsigned c = 0;
                    if (!murl_utf8_next((const unsigned char *)m, end, &nj, &c)) { free(cp); free(m); free(buf_take(&out)); return NULL; }
                    if (c < 0x80 && c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
                    if (c <= 0x20 || (c >= 0x7F && c <= 0x9F)) { free(cp); free(m); free(buf_take(&out)); return NULL; }
                    cp[cn++] = c; k = nj;
                }
                char *enc = murl_puny_encode(cp, cn);
                free(cp);
                if (!enc || strlen(enc) + 4 > 63) { free(enc); free(m); free(buf_take(&out)); return NULL; }
                buf_append(&out, "xn--"); buf_append(&out, enc); free(enc);
            }
        }
        if (end < mn) { buf_putc(&out, '.'); start = end + 1; if (start == mn) break; }
        else break;
    }
    free(m);
    char *res = buf_take(&out);
    /* numeric IPv4 shorthand (e.g. "123" -> "0.0.0.123") like WHATWG host parser */
    int alldig = res[0] != 0;
    for (char *p = res; *p; p++) if (*p < '0' || *p > '9') { alldig = 0; break; }
    if (alldig) {
        struct in_addr ia;
        if (inet_aton(res, &ia)) {
            char buf[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &ia, buf, sizeof(buf))) { free(res); res = xstrdup(buf); }
        }
    }
    return res;
}

static char *murl_domain_unicode_str(const char *in) {
    if (!in) return xstrdup("");
    size_t n = strlen(in);
    if (n == 0) return xstrdup("");
    Buf out; buf_init(&out);
    size_t start = 0;
    for (;;) {
        size_t end = start;
        while (end < n && in[end] != '.') end++;
        size_t ll = end - start;
        if (ll == 0) { /* empty label */ }
        else if (ll >= 4 && !strncasecmp(in + start, "xn--", 4)) {
            char *lab = xstrndup(in + start + 4, ll - 4);
            char *dec = murl_puny_decode(lab);
            free(lab);
            if (!dec) { free(buf_take(&out)); return NULL; }
            buf_append(&out, dec); free(dec);
        } else {
            size_t k = start;
            while (k < end) {
                size_t nj = k; unsigned cp = 0;
                if (!murl_utf8_next((const unsigned char *)in, end, &nj, &cp)) { free(buf_take(&out)); return NULL; }
                if (cp <= 0x20 || cp == 0x7f || (cp < 0x80 && murl_domain_bad_char((unsigned char)cp))) { free(buf_take(&out)); return NULL; }
                if (cp >= 'A' && cp <= 'Z') cp = cp - 'A' + 'a';
                string_append_wtf8_cp(&out, cp);
                k = nj;
            }
        }
        if (end < n) { buf_putc(&out, '.'); start = end + 1; if (start == n) { buf_putc(&out, '.'); break; } }
        else break;
    }
    return buf_take(&out);
}

/* ---------------- legacy Url object ---------------- */
static char *murl_escape(const char *s, int auth) {
    if (!s) return xstrdup("");
    static const char hx[] = "0123456789ABCDEF";
    Buf b; buf_init(&b);
    for (size_t i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        int esc = c <= 0x20 || c == 0x7f || c == '"' || c == '<' || c == '>' || c == '`';
        if (auth && (c == '@' || c == '/' || c == '?' || c == '#')) esc = 1;
        if (esc) { buf_putc(&b, '%'); buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 15]); }
        else buf_putc(&b, (char)c);
    }
    return buf_take(&b);
}

static Obj *murl_url_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_murl_url_proto");
    return (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
}

static Obj *murl_new_url_obj(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = murl_url_proto(vm);
    if (!o->proto) o->proto = vm->object_proto;
    obj_set(o, "protocol", v_null());
    obj_set(o, "slashes", v_null());
    obj_set(o, "auth", v_null());
    obj_set(o, "host", v_null());
    obj_set(o, "port", v_null());
    obj_set(o, "hostname", v_null());
    obj_set(o, "hash", v_null());
    obj_set(o, "search", v_null());
    obj_set(o, "query", v_null());
    obj_set(o, "pathname", v_null());
    obj_set(o, "path", v_null());
    obj_set(o, "href", v_null());
    return o;
}

static int murl_is_slashed_proto(const char *p) {
    if (!p) return 0;
    return !strcmp(p, "http:") || !strcmp(p, "https:") || !strcmp(p, "ftp:") || !strcmp(p, "gopher:") || !strcmp(p, "file:") || !strcmp(p, "ws:") || !strcmp(p, "wss:");
}
static int murl_is_hostless_proto(const char *p) {
    return p && !strcmp(p, "javascript:");
}

static Value murl_query_parse(VM *vm, const char *qs) {
    Value ex = mod_node_builtin_exports(vm, "querystring");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    else if (ex.t == V_OBJ && ex.u.o) {
        Value pf = get_property(vm, ex, "parse");
        if (!vm_stopped(vm) && value_is_callable_value(pf)) {
            Value a = v_str(qs ? qs : "");
            Value r = call_value(vm, pf, ex, 1, &a);
            if (!vm_stopped(vm)) return r;
            vm->throwing = 0; vm->thrown = v_undef();
        } else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    return v_obj(o);
}

static char *murl_format_fields(VM *vm, Obj *o);

static void murl_parse_into(VM *vm, Obj *target, const char *input, int parse_qs, int slashes_denote_host) {
    char *work = xstrdup(input ? input : "");
    char *hash = NULL, *search = NULL, *query = NULL;
    char *hpos = strchr(work, '#');
    if (hpos) { hash = murl_escape(hpos, 0); *hpos = 0; }
    char *qpos = strchr(work, '?');
    if (qpos) { search = murl_escape(qpos, 0); *qpos = 0; }
    const char *s = work;
    size_t n = strlen(s);
    char *proto = NULL;
    size_t p = 0;
    if (n > 0 && ((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z'))) {
        p = 1;
        while (p < n) {
            char c = s[p];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.') p++;
            else break;
        }
        if (p < n && s[p] == ':') {
            proto = xstrndup(s, p + 1);
            for (char *x = proto; *x; x++) if (*x >= 'A' && *x <= 'Z') *x = (char)(*x - 'A' + 'a');
            p++;
        } else p = 0;
    }
    const char *rest = s + p;
    size_t rn = strlen(rest);
    int slashes = 0;
    if (rn >= 2 && rest[0] == '/' && rest[1] == '/' && (proto != NULL || slashes_denote_host)) {
        slashes = 1; rest += 2; rn -= 2;
    }
    int parse_host = proto ? (!murl_is_hostless_proto(proto) && (slashes || !murl_is_slashed_proto(proto))) : slashes;
    char *auth = NULL, *host = NULL, *hostname = NULL, *port = NULL;
    char *pathname = NULL, *extra = NULL;
    size_t consumed = 0;
    if (parse_host) {
        size_t hs = 0;
        while (hs < rn) {
            unsigned char c = (unsigned char)rest[hs];
            if (c == '/' || c == '?' || c == '#' || c <= 0x20) break;
            hs++;
        }
        if (hs == 0 && (rn == 0 || rest[0] == '/')) {
            host = xstrdup(""); hostname = xstrdup(""); consumed = 0;
        } else {
            char *seg = xstrndup(rest, hs);
            char *at = strrchr(seg, '@');
            char *hp = seg;
            if (at) { *at = 0; auth = xstrdup(seg); hp = at + 1; }
            if (hp[0] == '[') {
                char *rb = strchr(hp, ']');
                if (rb) {
                    hostname = xstrndup(hp + 1, (size_t)(rb - hp - 1));
                    if (rb[1] == ':') { int dig = rb[2] != 0; for (char *x = rb + 2; *x; x++) if (*x < '0' || *x > '9') dig = 0; if (dig) port = xstrdup(rb + 2); }
                    Buf hb; buf_init(&hb); buf_putc(&hb, '['); buf_append(&hb, hostname); buf_putc(&hb, ']');
                    if (port) { buf_putc(&hb, ':'); buf_append(&hb, port); }
                    host = buf_take(&hb);
                } else hostname = xstrdup(hp);
            } else {
                char *colon = strchr(hp, ':');
                if (colon) {
                    int dig = colon[1] != 0;
                    for (char *x = colon + 1; *x; x++) if (*x < '0' || *x > '9') dig = 0;
                    if (dig) {
                        hostname = xstrndup(hp, (size_t)(colon - hp));
                        port = xstrdup(colon + 1);
                        Buf hb; buf_init(&hb); buf_append(&hb, hostname); buf_putc(&hb, ':'); buf_append(&hb, port);
                        host = buf_take(&hb);
                    } else {
                        hostname = xstrndup(hp, (size_t)(colon - hp));
                        host = xstrdup(hostname);
                        extra = xstrdup(colon);
                    }
                } else {
                    hostname = xstrdup(hp);
                    host = xstrdup(hp);
                }
            }
            free(seg);
            consumed = hs;
        }
        if (hostname) {
            for (char *x = hostname; *x; x++) if (*x >= 'A' && *x <= 'Z') *x = (char)(*x - 'A' + 'a');
            int nonascii = 0; for (unsigned char *x = (unsigned char *)hostname; *x; x++) if (*x >= 0x80) nonascii = 1;
            if (nonascii) {
                char *asc = murl_domain_ascii_str(hostname);
                if (asc && *asc) {
                    free(hostname); hostname = asc;
                    if (host) { free(host); host = xstrdup(hostname); if (port) { char *nb = xmalloc(strlen(hostname) + strlen(port) + 2); sprintf(nb, "%s:%s", hostname, port); free(host); host = nb; } }
                } else free(asc);
            }
            /* reconstruct host if lowercased/punycoded */
            if (!host || (port && strchr(host, ':') == NULL)) {
                free(host);
                Buf hb; buf_init(&hb);
                if (strchr(hostname, ':')) { buf_putc(&hb, '['); buf_append(&hb, hostname); buf_putc(&hb, ']'); }
                else buf_append(&hb, hostname);
                if (port) { buf_putc(&hb, ':'); buf_append(&hb, port); }
                host = buf_take(&hb);
            }
        }
        rest += consumed; rn -= consumed;
    }
    /* path */
    if (parse_host) {
        if (rn == 0) {
            if (slashes) pathname = xstrdup("/");
            else pathname = NULL;
        } else if (extra) {
            Buf pb; buf_init(&pb); buf_putc(&pb, '/'); buf_append(&pb, extra); buf_append_n(&pb, rest, rn);
            char *raw = buf_take(&pb); pathname = murl_escape(raw, 0); free(raw);
        } else if (rest[0] == '/' || (unsigned char)rest[0] <= 0x20) {
            pathname = murl_escape(rest, 0);
        } else {
            Buf pb; buf_init(&pb); buf_putc(&pb, '/'); buf_append_n(&pb, rest, rn);
            char *raw = buf_take(&pb); pathname = murl_escape(raw, 0); free(raw);
        }
    } else {
        if (rn > 0) pathname = murl_escape(rest, 0);
        else pathname = NULL;
    }
    char *path = NULL;
    if (pathname) {
        size_t pl = strlen(pathname), sl = search ? strlen(search) : 0;
        path = xmalloc(pl + sl + 1);
        memcpy(path, pathname, pl); if (search) memcpy(path + pl, search, sl); path[pl + sl] = 0;
    } else if (search) {
        path = xstrdup(search);
    }
    if (search) query = xstrdup(search + 1);
    /* assign target fields */
    obj_set(target, "protocol", proto ? v_str(proto) : v_null());
    obj_set(target, "slashes", slashes ? v_bool(1) : v_null());
    obj_set(target, "auth", auth ? v_str(auth) : v_null());
    obj_set(target, "host", host ? v_str(host) : v_null());
    obj_set(target, "port", port ? v_str(port) : v_null());
    obj_set(target, "hostname", hostname ? v_str(hostname) : v_null());
    obj_set(target, "hash", hash ? v_str(hash) : v_null());
    obj_set(target, "search", search ? v_str(search) : v_null());
    if (parse_qs) {
        Value qv = query ? murl_query_parse(vm, query) : v_null();
        obj_set(target, "query", qv);
    } else {
        obj_set(target, "query", query ? v_str(query) : v_null());
    }
    obj_set(target, "pathname", pathname ? v_str(pathname) : v_null());
    obj_set(target, "path", path ? v_str(path) : v_null());
    {
        char *href = murl_format_fields(vm, target);
        obj_set(target, "href", v_str(href ? href : ""));
        free(href);
    }
    free(work); free(proto); free(hash); free(search); free(query);
    free(auth); free(host); free(hostname); free(port); free(pathname); free(path); free(extra);
}

static Value murl_get_field(VM *vm, Obj *o, const char *k) {
    Prop *p = obj_find_prop(o, k);
    if (p && !p->accessor) return p->val;
    Value r = get_property(vm, v_obj(o), k);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_null(); }
    return r;
}

static char *murl_field_str(VM *vm, Obj *o, const char *k, int *is_null) {
    Value v = murl_get_field(vm, o, k);
    if (v.t == V_NULL || v.t == V_UNDEF) { if (is_null) *is_null = 1; return NULL; }
    if (is_null) *is_null = 0;
    return value_to_cstring(vm, v);
}

static char *murl_format_fields(VM *vm, Obj *o) {
    int pnull = 0, snull = 0, hnull = 0, hostnull = 0, authnull = 0, portnull = 0, hnnull = 0, qnull = 0;
    char *protocol = murl_field_str(vm, o, "protocol", &pnull);
    Value sv = murl_get_field(vm, o, "slashes");
    int slashes = (sv.t == V_BOOL) ? sv.u.b : (sv.t == V_NUM ? sv.u.n != 0 : 0);
    char *auth = murl_field_str(vm, o, "auth", &authnull);
    char *host = murl_field_str(vm, o, "host", &hostnull);
    char *port = murl_field_str(vm, o, "port", &portnull);
    char *hostname = murl_field_str(vm, o, "hostname", &hnnull);
    char *hash = murl_field_str(vm, o, "hash", &hnull);
    char *search = murl_field_str(vm, o, "search", &snull);
    char *pathname = murl_field_str(vm, o, "pathname", NULL);
    Value qv = murl_get_field(vm, o, "query");
    (void)qnull;
    Buf b; buf_init(&b);
    if (protocol && !pnull) { buf_append(&b, protocol); }
    int has_host = (host && *host) || (hostname && *hostname) || (host && hostnull == 0);
    int add_slashes = slashes || (protocol && murl_is_slashed_proto(protocol) && has_host);
    if (add_slashes) buf_append(&b, "//");
    if (auth && !authnull && *auth) {
        char *ae = murl_escape(auth, 1);
        buf_append(&b, ae); buf_putc(&b, '@'); free(ae);
    }
    if (host && !hostnull && *host) buf_append(&b, host);
    else if (host != NULL && hostnull == 0 && !*host && hostname != NULL) { /* empty host */ }
    else if (hostname && !hnnull && *hostname) {
        if (strchr(hostname, ':')) { buf_putc(&b, '['); buf_append(&b, hostname); buf_putc(&b, ']'); }
        else buf_append(&b, hostname);
        if (port && !portnull && *port) { buf_putc(&b, ':'); buf_append(&b, port); }
    }
    char *query_str = NULL;
    if (!snull && search) {
        query_str = xstrdup(search);
    } else if (search == NULL || snull) {
        if (qv.t == V_STR) { query_str = xmalloc(strlen(qv.u.s ? qv.u.s : "") + 2); sprintf(query_str, "?%s", qv.u.s ? qv.u.s : ""); }
        else if (qv.t == V_OBJ && qv.u.o) {
            Value qsmod = mod_node_builtin_exports(vm, "querystring");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (qsmod.t == V_OBJ && qsmod.u.o) {
                Value sf = get_property(vm, qsmod, "stringify");
                if (!vm_stopped(vm) && value_is_callable_value(sf)) {
                    Value r = call_value(vm, sf, qsmod, 1, &qv);
                    if (!vm_stopped(vm) && r.t == V_STR) { query_str = xmalloc(strlen(r.u.s ? r.u.s : "") + 2); sprintf(query_str, "?%s", r.u.s ? r.u.s : ""); }
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                } else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
        }
    }
    if (pathname) {
        if (has_host && *pathname && pathname[0] != '/') buf_putc(&b, '/');
        buf_append(&b, pathname);
    }
    if (query_str) buf_append(&b, query_str);
    if (hash && !hnull) buf_append(&b, hash);
    free(protocol); free(auth); free(host); free(port); free(hostname); free(hash); free(search); free(pathname); free(query_str);
    return buf_take(&b);
}

static char *murl_normalize_path(const char *path, int *trailing_slash) {
    Buf b; buf_init(&b);
    const char *p = path ? path : "";
    if (*p != '/') buf_putc(&b, '/');
    int last_slash = 0;
    while (*p) {
        while (*p == '/') { p++; if (!*p) last_slash = 1; }
        if (!*p) break;
        const char *seg = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - seg);
        if (len == 1 && seg[0] == '.') { last_slash = (*p == '/'); continue; }
        if (len == 2 && seg[0] == '.' && seg[1] == '.') {
            /* pop last segment */
            while (b.len > 0 && b.data[b.len - 1] != '/') b.len--;
            if (b.len > 0) b.len--;
            last_slash = (*p == '/'); continue;
        }
        if (b.len == 0 || b.data[b.len - 1] != '/') buf_putc(&b, '/');
        buf_append_n(&b, seg, len);
        last_slash = (*p == '/');
    }
    if (b.len == 0) buf_putc(&b, '/');
    if (last_slash && b.data[b.len - 1] != '/') buf_putc(&b, '/');
    if (trailing_slash) *trailing_slash = last_slash;
    return buf_take(&b);
}

static Value murl_resolve_objects(VM *vm, Value basev, Value relv) {
    Obj *base = NULL;
    if (basev.t == V_OBJ && basev.u.o) base = basev.u.o;
    else if (basev.t == V_STR || basev.t == V_UNDEF) {
        char *bs = basev.t == V_STR ? value_to_cstring(vm, basev) : xstrdup("");
        Obj *nu = murl_new_url_obj(vm);
        murl_parse_into(vm, nu, bs ? bs : "", 0, 1);
        free(bs); base = nu;
    } else {
        vm_throw_type(vm, "Parameter 'from' must be a string or Url");
        return v_undef();
    }
    if (vm_stopped(vm)) return v_undef();
    Obj *rel = NULL;
    if (relv.t == V_OBJ && relv.u.o) rel = relv.u.o;
    else if (relv.t == V_STR || relv.t == V_UNDEF) {
        char *rs = relv.t == V_STR ? value_to_cstring(vm, relv) : xstrdup("");
        Obj *nu = murl_new_url_obj(vm);
        murl_parse_into(vm, nu, rs ? rs : "", 0, 1);
        free(rs); rel = nu;
    } else {
        vm_throw_type(vm, "Parameter 'to' must be a string or Url");
        return v_undef();
    }
    if (vm_stopped(vm)) return v_undef();
    int bnull, rnull;
    char *bproto = murl_field_str(vm, base, "protocol", &bnull);
    char *rproto = murl_field_str(vm, rel, "protocol", &rnull);
    char *rhost = murl_field_str(vm, rel, "host", &rnull);
    char *rpath = murl_field_str(vm, rel, "pathname", &rnull);
    char *bpath = murl_field_str(vm, base, "pathname", &bnull);
    char *rsearch = murl_field_str(vm, rel, "search", &rnull);
    char *bsearch = murl_field_str(vm, base, "search", &bnull);
    char *rhash = murl_field_str(vm, rel, "hash", &rnull);
    char *bhash = murl_field_str(vm, base, "hash", &bnull);
    int bsl = 0;
    Value bslv = murl_get_field(vm, base, "slashes");
    if (bslv.t == V_BOOL) bsl = bslv.u.b; else if (bslv.t == V_NUM) bsl = bslv.u.n != 0;
    Obj *out = murl_new_url_obj(vm);
    char *out_proto = NULL, *out_auth = NULL, *out_host = NULL, *out_hostname = NULL, *out_port = NULL;
    char *out_pathname = NULL, *out_search = NULL, *out_hash = NULL;
    int out_slashes = 0;
    int rel_has_proto = (rproto && *rproto);
    if (rel_has_proto && (!bproto || strcmp(rproto, bproto))) {
        /* different protocol: use relative as-is */
        Value href = murl_get_field(vm, rel, "href");
        if (href.t == V_STR) {
            Obj *parsed = murl_new_url_obj(vm); murl_parse_into(vm, parsed, href.u.s, 0, 0);
            Value r = v_obj(parsed);
            free(bproto); free(rproto); free(rhost); free(rpath); free(bpath); free(rsearch); free(bsearch); free(rhash); free(bhash);
            return r;
        }
    }
    out_proto = xstrdup(bproto ? bproto : "");
    int rel_host_present = (rhost && *rhost);
    if (rel_host_present) {
        out_slashes = 1;
        char *a = murl_field_str(vm, rel, "auth", NULL); out_auth = a;
        char *hn = murl_field_str(vm, rel, "hostname", NULL); out_hostname = hn;
        char *pt = murl_field_str(vm, rel, "port", NULL); out_port = pt;
        out_host = xstrdup(rhost);
        out_pathname = (rpath && *rpath) ? xstrdup(rpath) : xstrdup("");
        out_search = (rsearch && *rsearch) ? xstrdup(rsearch) : NULL;
        out_hash = (rhash && *rhash) ? xstrdup(rhash) : NULL;
    } else {
        char *ba = murl_field_str(vm, base, "auth", NULL);
        char *bh = murl_field_str(vm, base, "hostname", NULL);
        char *bp = murl_field_str(vm, base, "port", NULL);
        char *bhost = murl_field_str(vm, base, "host", NULL);
        out_auth = ba; out_hostname = bh; out_port = bp; out_host = bhost;
        out_slashes = bsl;
        if (rpath && *rpath) {
            if (rpath[0] == '/') out_pathname = murl_normalize_path(rpath, NULL);
            else {
                const char *last = bpath ? strrchr(bpath, '/') : NULL;
                size_t dl = last && bpath ? (size_t)(last - bpath + 1) : 1;
                char *joined = xmalloc(dl + strlen(rpath) + 2);
                if (bpath && last) memcpy(joined, bpath, dl); else joined[0] = '/', dl = 1;
                strcpy(joined + dl, rpath);
                out_pathname = murl_normalize_path(joined, NULL);
                free(joined);
            }
            out_search = (rsearch && *rsearch) ? xstrdup(rsearch) : NULL;
            out_hash = (rhash && *rhash) ? xstrdup(rhash) : NULL;
        } else if (rsearch && *rsearch) {
            out_pathname = bpath ? xstrdup(bpath) : NULL;
            out_search = xstrdup(rsearch);
            out_hash = (rhash && *rhash) ? xstrdup(rhash) : NULL;
        } else if (rhash && *rhash) {
            out_pathname = bpath ? xstrdup(bpath) : NULL;
            out_search = (bsearch && *bsearch) ? xstrdup(bsearch) : NULL;
            out_hash = xstrdup(rhash);
        } else {
            out_pathname = bpath ? xstrdup(bpath) : NULL;
            out_search = (bsearch && *bsearch) ? xstrdup(bsearch) : NULL;
            out_hash = NULL;
            (void)bhash;
        }
        if (!out_host || !*out_host) {
            /* rebuild host from hostname/port if possible */
            if (out_hostname && *out_hostname) {
                Buf hb; buf_init(&hb);
                if (strchr(out_hostname, ':')) { buf_putc(&hb, '['); buf_append(&hb, out_hostname); buf_putc(&hb, ']'); }
                else buf_append(&hb, out_hostname);
                if (out_port && *out_port) { buf_putc(&hb, ':'); buf_append(&hb, out_port); }
                free(out_host); out_host = buf_take(&hb);
            } else { free(out_host); out_host = NULL; }
        }
    }
    obj_set(out, "protocol", out_proto && *out_proto ? v_str(out_proto) : v_null());
    obj_set(out, "slashes", out_slashes ? v_bool(1) : v_null());
    obj_set(out, "auth", out_auth && *out_auth ? v_str(out_auth) : v_null());
    obj_set(out, "host", out_host && *out_host ? v_str(out_host) : v_null());
    obj_set(out, "port", out_port && *out_port ? v_str(out_port) : v_null());
    obj_set(out, "hostname", out_hostname && *out_hostname ? v_str(out_hostname) : v_null());
    obj_set(out, "hash", out_hash && *out_hash ? v_str(out_hash) : v_null());
    obj_set(out, "search", out_search && *out_search ? v_str(out_search) : v_null());
    obj_set(out, "query", out_search && *out_search ? v_str(out_search + 1) : v_null());
    obj_set(out, "pathname", out_pathname && *out_pathname ? v_str(out_pathname) : v_null());
    if (out_pathname && *out_pathname) {
        size_t pl = strlen(out_pathname), sl = out_search ? strlen(out_search) : 0;
        char *path = xmalloc(pl + sl + 1); strcpy(path, out_pathname); if (out_search) strcpy(path + pl, out_search);
        obj_set(out, "path", v_str_take(path));
    } else obj_set(out, "path", v_null());
    char *href = murl_format_fields(vm, out);
    obj_set(out, "href", v_str(href ? href : ""));
    free(href);
    free(bproto); free(rproto); free(rhost); free(rpath); free(bpath); free(rsearch); free(bsearch); free(rhash); free(bhash);
    free(out_proto); free(out_auth); free(out_host); free(out_hostname); free(out_port); free(out_pathname); free(out_search); free(out_hash);
    return v_obj(out);
}

static void murl_throw_code_msg(VM *vm, const char *code, const char *msg) {
    modn_throw_code(vm, "TypeError", code, msg);
}

static char *murl_file_url_to_path_str(VM *vm, Value uv) {
    Value hv = uv;
    if (uv.t == V_OBJ && uv.u.o) {
        hv = murl_get_field(vm, uv.u.o, "href");
        if (vm_stopped(vm)) return NULL;
        if (hv.t != V_STR) { murl_throw_code_msg(vm, "ERR_INVALID_ARG_TYPE", "The \"path\" argument must be of type string or an instance of URL."); return NULL; }
    }
    if (hv.t != V_STR) { murl_throw_code_msg(vm, "ERR_INVALID_ARG_TYPE", "The \"path\" argument must be of type string or an instance of URL."); return NULL; }
    const char *u = hv.u.s ? hv.u.s : "";
    if (strncasecmp(u, "file:", 5) != 0) { murl_throw_code_msg(vm, "ERR_INVALID_URL_SCHEME", "The URL must be of scheme file"); return NULL; }
    const char *p = u + 5;
    if (p[0] != '/' || p[1] != '/') { murl_throw_code_msg(vm, "ERR_INVALID_URL_SCHEME", "The URL must be of scheme file"); return NULL; }
    p += 2;
    const char *slash = strchr(p, '/');
    size_t hl = slash ? (size_t)(slash - p) : strlen(p);
    char host[256];
    if (hl >= sizeof(host)) hl = sizeof(host) - 1;
    memcpy(host, p, hl); host[hl] = 0;
    /* strip query/hash from host if no slash */
    char *hq = strpbrk(host, "?#"); if (hq) *hq = 0;
    if (*host && strcmp(host, "localhost")) {
        murl_throw_code_msg(vm, "ERR_INVALID_FILE_URL_HOST", "File URL host must be \"localhost\" or empty on linux");
        return NULL;
    }
    const char *path = slash ? slash : "/";
    /* strip query / hash from path for filesystem conversion */
    size_t plen = strcspn(path, "?#");
    char *raw = xstrndup(path, plen);
    for (char *q = raw; *q; q++) {
        if (*q == '%' && q[1] == '2' && (q[2] == 'f' || q[2] == 'F')) {
            free(raw);
            murl_throw_code_msg(vm, "ERR_INVALID_FILE_URL_PATH", "File URL path must not include encoded / characters");
            return NULL;
        }
    }
    char *dec = modn_pct_decode(raw);
    free(raw);
    if (!dec) dec = xstrdup("/");
    char *norm = murl_normalize_path(dec, NULL);
    free(dec);
    return norm;
}

static char *murl_encode_file_path(const char *s) {
    static const char hx[] = "0123456789ABCDEF";
    Buf b; buf_init(&b);
    for (size_t i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        int keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   strchr("-._~/!$&'()*+,;=:@", (int)c) != NULL;
        if (c == 0 || !keep) { buf_putc(&b, '%'); buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 15]); }
        else buf_putc(&b, (char)c);
    }
    return buf_take(&b);
}

/* ---------------- native dispatch ---------------- */
static Value murl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)fn;
    if (mode >= 14100 && mode < 14101) { /* Url ctor */
        if (!vm->native_constructing) return v_undef();
        return v_obj(murl_new_url_obj(vm));
    }
    if (mode >= 14101 && mode < 14102) { /* Url.prototype.parse */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "this is not a Url object"); return v_undef(); }
        Value sv = argc > 0 ? argv[0] : v_undef();
        if (!mutil_validate_string_arg(vm, sv, "url")) return v_undef();
        int pqs = argc > 1 && value_to_bool(argv[1]);
        int sdh = argc > 2 && value_to_bool(argv[2]);
        murl_parse_into(vm, thisv.u.o, sv.u.s ? sv.u.s : "", pqs, sdh);
        return thisv;
    }
    if (mode >= 14102 && mode < 14103) { /* Url.prototype.format */
        if (thisv.t == V_OBJ && thisv.u.o) { char *s = murl_format_fields(vm, thisv.u.o); Value r = v_str(s); free(s); return r; }
        return v_str("");
    }
    if (mode >= 14103 && mode < 14104) { /* url.format */
        Value v = argc > 0 ? argv[0] : v_undef();
        if (v.t == V_OBJ && v.u.o) {
            Obj *o = v.u.o;
            Prop *pr = obj_find_prop(o, "href");
            int legacy_like = obj_find_prop(o, "protocol") || obj_find_prop(o, "hostname") || obj_find_prop(o, "pathname") || obj_find_prop(o, "host") || obj_find_prop(o, "search");
            if (legacy_like) { char *s = murl_format_fields(vm, o); Value r = v_str(s); free(s); return r; }
            if (pr) {
                Value hv = murl_get_field(vm, o, "href");
                if (hv.t == V_STR) return hv;
                if (hv.t != V_NULL && hv.t != V_UNDEF) return value_to_string(vm, hv);
            }
        }
        if (v.t == V_UNDEF || v.t == V_NULL) return v_str("");
        return value_to_string(vm, v);
    }
    if (mode >= 14104 && mode < 14105) { /* Url.prototype.resolve */
        Value rv = argc > 0 ? argv[0] : v_str("");
        Value res = murl_resolve_objects(vm, thisv, rv);
        if (vm_stopped(vm)) return v_undef();
        Value hv = res.t == V_OBJ && res.u.o ? murl_get_field(vm, res.u.o, "href") : v_null();
        return hv.t == V_STR ? hv : v_str("");
    }
    if (mode >= 14105 && mode < 14106) { /* Url.prototype.resolveObject */
        return murl_resolve_objects(vm, thisv, argc > 0 ? argv[0] : v_str(""));
    }
    if (mode >= 14106 && mode < 14107) { /* Url.prototype.parseHost (legacy no-op in Node 22) */
        return v_undef();
    }
    if (mode >= 14107 && mode < 14108) { /* url.parse */
        Value uv = argc > 0 ? argv[0] : v_undef();
        if (!mutil_validate_string_arg(vm, uv, "url")) return v_undef();
        int pqs = argc > 1 && value_to_bool(argv[1]);
        int sdh = argc > 2 && value_to_bool(argv[2]);
        Obj *o = murl_new_url_obj(vm);
        murl_parse_into(vm, o, uv.u.s ? uv.u.s : "", pqs, sdh);
        return v_obj(o);
    }
    if (mode >= 14108 && mode < 14109) { /* url.resolveObject */
        Value a = argc > 0 ? argv[0] : v_undef();
        Value b = argc > 1 ? argv[1] : v_str("");
        return murl_resolve_objects(vm, a, b);
    }
    if (mode >= 14109 && mode < 14110) { /* url.resolve */
        Value a = argc > 0 ? argv[0] : v_undef();
        Value b = argc > 1 ? argv[1] : v_str("");
        Value res = murl_resolve_objects(vm, a, b);
        if (vm_stopped(vm)) return v_undef();
        Value hv = res.t == V_OBJ && res.u.o ? murl_get_field(vm, res.u.o, "href") : v_null();
        return hv.t == V_STR ? hv : v_str("");
    }
    if (mode >= 14110 && mode < 14111) { /* urlToHttpOptions */
        Value uv = argc > 0 ? argv[0] : v_undef();
        if (!(uv.t == V_OBJ && uv.u.o)) { vm_throw_type(vm, "The \"url\" argument must be an object"); return v_undef(); }
        Obj *u = uv.u.o;
        Obj *out = obj_new(OBJ_OBJECT); out->proto = vm->object_proto;
        const char *keys[] = {"protocol","hostname","hash","search","pathname",NULL};
        for (int i = 0; keys[i]; i++) {
            Value v = murl_get_field(vm, u, keys[i]);
            if (v.t == V_UNDEF || v.t == V_NULL) v = v_str("");
            if (keys[i][0] == 'h' && !strcmp(keys[i], "hostname")) {
                if (v.t == V_STR && v.u.s && v.u.s[0] == '[') {
                    size_t l = strlen(v.u.s); if (l >= 2 && v.u.s[l - 1] == ']') { char *s = xstrndup(v.u.s + 1, l - 2); v = v_str_take(s); }
                }
            }
            obj_set(out, keys[i], v);
        }
        Value pn = murl_get_field(vm, u, "pathname"), se = murl_get_field(vm, u, "search");
        char *pns = (pn.t == V_STR && pn.u.s) ? pn.u.s : "";
        char *ses = (se.t == V_STR && se.u.s) ? se.u.s : "";
        char *path = xmalloc(strlen(pns) + strlen(ses) + 1); strcpy(path, pns); strcat(path, ses);
        obj_set(out, "path", v_str_take(path));
        Value hv = murl_get_field(vm, u, "href");
        obj_set(out, "href", hv.t == V_STR ? hv : v_str(""));
        Value pv = murl_get_field(vm, u, "port");
        if (pv.t == V_NUM) { if (pv.u.n > 0) obj_set(out, "port", pv); }
        else if (pv.t == V_STR && pv.u.s && *pv.u.s) obj_set(out, "port", v_num(strtod(pv.u.s, NULL)));
        Value un = murl_get_field(vm, u, "username");
        if (un.t == V_STR && un.u.s && *un.u.s) {
            Value pw = murl_get_field(vm, u, "password");
            const char *pws = (pw.t == V_STR && pw.u.s) ? pw.u.s : "";
            char *auth = xmalloc(strlen(un.u.s) + strlen(pws) + 2); sprintf(auth, "%s:%s", un.u.s, pws);
            obj_set(out, "auth", v_str_take(auth));
        } else {
            Value av = murl_get_field(vm, u, "auth");
            if (av.t == V_STR && av.u.s && *av.u.s) obj_set(out, "auth", av);
        }
        if (obj_find_prop(u, "slashes")) {
            Value sl = murl_get_field(vm, u, "slashes");
            obj_set(out, "slashes", sl.t == V_UNDEF ? v_null() : sl);
            Value ho = murl_get_field(vm, u, "host");
            obj_set(out, "host", ho.t == V_UNDEF ? v_null() : ho);
            Value qv2 = murl_get_field(vm, u, "query");
            obj_set(out, "query", qv2.t == V_UNDEF ? v_null() : qv2);
        }
        return v_obj(out);
    }
    if (mode >= 14111 && mode < 14112) { /* domainToASCII */
        Value dv = argc > 0 ? argv[0] : v_undef();
        Value sv = value_to_string(vm, dv);
        if (vm_stopped(vm)) return v_undef();
        char *s = value_to_cstring(vm, sv);
        char *r = murl_domain_ascii_str(s ? s : "");
        free(s);
        if (!r) return v_str("");
        Value out = v_str_take(r); return out;
    }
    if (mode >= 14112 && mode < 14113) { /* domainToUnicode */
        Value dv = argc > 0 ? argv[0] : v_undef();
        Value sv = value_to_string(vm, dv);
        if (vm_stopped(vm)) return v_undef();
        char *s = value_to_cstring(vm, sv);
        char *r = murl_domain_unicode_str(s ? s : "");
        free(s);
        if (!r) return v_str("");
        Value out = v_str_take(r); return out;
    }
    if (mode >= 14113 && mode < 14114) { /* fileURLToPathBuffer */
        Value fv = argc > 0 ? argv[0] : v_undef();
        Value ffn = env_get(vm->global, "\001_murl_fileURLToPath_fn");
        if (!value_is_callable_value(ffn)) return v_undef();
        Value pv = call_value(vm, ffn, v_undef(), 1, &fv);
        if (vm_stopped(vm)) return v_undef();
        Value bmod = mod_node_builtin_exports(vm, "buffer");
        if (bmod.t == V_OBJ && bmod.u.o) {
            Value bf = get_property(vm, bmod, "Buffer");
            if (!vm_stopped(vm) && bf.t == V_OBJ && bf.u.o) {
                Value from = get_property(vm, bf, "from");
                if (!vm_stopped(vm) && value_is_callable_value(from)) {
                    Value args[1] = { pv };
                    Value r = call_value(vm, from, bf, 1, args);
                    if (!vm_stopped(vm)) return r;
                }
            }
            if (vm_stopped(vm)) return v_undef();
        }
        return pv;
    }
    if (mode >= 14114 && mode < 14115) { /* fileURLToPath */
        Value fv = argc > 0 ? argv[0] : v_undef();
        char *r = murl_file_url_to_path_str(vm, fv);
        if (!r) return v_undef();
        return v_str_take(r);
    }
    if (mode >= 14115 && mode < 14116) { /* pathToFileURL */
        if (argc < 1 || argv[0].t != V_STR) {
            murl_throw_code_msg(vm, "ERR_INVALID_ARG_TYPE", "The \"path\" argument must be of type string.");
            return v_undef();
        }
        char *p = value_to_cstring(vm, argv[0]);
        if (!p) p = xstrdup("");
        char abs[PATH_MAX];
        if (p[0] != '/') {
            char cwd[PATH_MAX];
            if (!getcwd(cwd, sizeof(cwd))) { cwd[0] = '/'; cwd[1] = 0; }
            size_t cl = strlen(cwd), pl2 = strlen(p);
            if (cl + pl2 + 2 >= sizeof(abs)) { cl = sizeof(abs) - pl2 - 3; }
            memcpy(abs, cwd, cl);
            abs[cl] = '/';
            memcpy(abs + cl + 1, p, pl2 + 1);
        } else {
            size_t pl2 = strlen(p);
            if (pl2 >= sizeof(abs)) pl2 = sizeof(abs) - 1;
            memcpy(abs, p, pl2);
            abs[pl2] = 0;
        }
        char norm[PATH_MAX]; modn_path_norm(abs, 0, norm, sizeof(norm));
        char *enc = murl_encode_file_path(norm);
        size_t el = strlen(enc);
        int need = enc[0] == '/' ? 0 : 1;
        char *href = xmalloc(7 + (size_t)need + el + 1);
        memcpy(href, "file://", 7);
        if (need) href[7] = '/';
        memcpy(href + 7 + need, enc, el);
        href[7 + need + el] = 0;
        Obj *o = modn_make_url_obj(vm, href);
        free(p); free(enc); free(href);
        return v_obj(o);
    }
    (void)name;
    return v_undef();
}

static void murl_augment_url(VM *vm, Obj *exp) {
    Obj *proto = obj_new(OBJ_OBJECT); proto->proto = vm->object_proto;
    Value ctor = modn_new_fn("Url", 14100);
    obj_define_data(ctor.u.o, "prototype", v_obj(proto), 0, 0, 0);
    obj_define_data(proto, "constructor", ctor, 1, 0, 1);
    obj_define_data(proto, "parse", modn_new_fn("parse", 14101), 1, 0, 1);
    obj_define_data(proto, "format", modn_new_fn("format", 14102), 1, 0, 1);
    obj_define_data(proto, "resolve", modn_new_fn("resolve", 14104), 1, 0, 1);
    obj_define_data(proto, "resolveObject", modn_new_fn("resolveObject", 14105), 1, 0, 1);
    obj_define_data(proto, "parseHost", modn_new_fn("parseHost", 14106), 1, 0, 1);
    env_define(vm->global, "\001_murl_url_proto", v_obj(proto));
    {
        Value newf = modn_new_fn("fileURLToPath", 14114);
        obj_set(exp, "fileURLToPath", newf);
        env_define(vm->global, "\001_murl_fileURLToPath_fn", newf);
        obj_set(exp, "pathToFileURL", modn_new_fn("pathToFileURL", 14115));
    }
    obj_set(exp, "Url", ctor);
    obj_set(exp, "parse", modn_new_fn("parse", 14107));
    obj_set(exp, "format", modn_new_fn("format", 14103));
    obj_set(exp, "resolve", modn_new_fn("resolve", 14109));
    obj_set(exp, "resolveObject", modn_new_fn("resolveObject", 14108));
    obj_set(exp, "urlToHttpOptions", modn_new_fn("urlToHttpOptions", 14110));
    obj_set(exp, "domainToASCII", modn_new_fn("domainToASCII", 14111));
    obj_set(exp, "domainToUnicode", modn_new_fn("domainToUnicode", 14112));
    obj_set(exp, "fileURLToPathBuffer", modn_new_fn("fileURLToPathBuffer", 14113));
}
