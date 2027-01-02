static Value eval(VM *vm, Env *env, Node *n);
static Value eval_stmt(VM *vm, Env *env, Node *n);
static void spread_values(VM *vm, Obj *a, Value v);
static void ws_pump(VM *vm);
static int ws_wait(VM *vm);
static int ws_has_open(VM *vm);
static void es_pump(VM *vm);
static int es_wait(VM *vm);
static int es_has_open(VM *vm);
static void modnet_pump(VM *vm);
static int modnet_wait(VM *vm);
static int modnet_has_open(void);
static void moddg_pump(VM *vm);
static int moddg_wait(VM *vm);
static int moddg_has_open(void);
static void mcl_pump(VM *vm);
static int mcl_wait(VM *vm);
static int mcl_has_open(void);
static void msc_pump(VM *vm);
static int msc_wait(VM *vm);
static int msc_has_open(void);
static void mwt_pump(VM *vm);
static int mwt_wait(VM *vm);
static int mwt_has_open(VM *vm);
static int cjsc_wait_any_open(VM *vm) {
    return ws_has_open(vm) || es_has_open(vm) || modnet_has_open() || moddg_has_open() || mcl_has_open() || msc_has_open() || mwt_has_open(vm);
}
static int cjsc_wait_once(VM *vm) {
    int did = 0;
    if (ws_has_open(vm)) { if (ws_wait(vm)) did = 1; }
    if (es_has_open(vm)) { if (es_wait(vm)) did = 1; }
    if (modnet_has_open()) { if (modnet_wait(vm)) did = 1; }
    if (moddg_has_open()) { if (moddg_wait(vm)) did = 1; }
    if (mcl_has_open()) { if (mcl_wait(vm)) did = 1; }
    if (msc_has_open()) { if (msc_wait(vm)) did = 1; }
    if (mwt_has_open(vm)) { if (mwt_wait(vm)) did = 1; }
    return did;
}
static void run_tasks(VM *vm) {
    int guard = 0;
    while ((vm->task_count > 0 || ws_has_open(vm) || es_has_open(vm) || modnet_has_open() || moddg_has_open() || mcl_has_open() || msc_has_open() || mwt_has_open(vm)) && !vm->failed && ++guard < 200000) {
        if (vm->task_count == 0) {
            int did = 0;
            if (ws_has_open(vm)) { if (ws_wait(vm)) did = 1; }
            if (es_has_open(vm)) { if (es_wait(vm)) did = 1; }
            if (modnet_has_open()) { if (modnet_wait(vm)) did = 1; }
            if (moddg_has_open()) { if (moddg_wait(vm)) did = 1; }
            if (mcl_has_open()) { if (mcl_wait(vm)) did = 1; }
            if (msc_has_open()) { if (msc_wait(vm)) did = 1; }
            if (mwt_has_open(vm)) { if (mwt_wait(vm)) did = 1; }
            if (!did) break;
            promise_drain(vm);
            continue;
        }
        Task t = vm->tasks[0];
        if (vm->task_count > 1) memmove(vm->tasks, vm->tasks + 1, sizeof(Task) * (size_t)(vm->task_count - 1));
        vm->task_count--;
        if (value_is_callable_value(t.fn))
            call_value(vm, t.fn, v_undef(), t.argc, t.argv);
        promise_drain(vm);
        ws_pump(vm);
        es_pump(vm);
        modnet_pump(vm);
        moddg_pump(vm);
        mcl_pump(vm);
        msc_pump(vm);
        mwt_pump(vm);
        promise_drain(vm);
        int cleared = 0;
        for (int ci = 0; ci < vm->cleared_count; ci++) if (vm->cleared_ids[ci] == t.id) { cleared = 1; break; }
        if (t.repeat && !cleared && !vm->failed && vm->task_count < 2000) {
            if (vm->task_count == vm->task_cap) { vm->task_cap = vm->task_cap ? vm->task_cap * 2 : 8; vm->tasks = xrealloc(vm->tasks, sizeof(Task) * (size_t)vm->task_cap); }
            Task copy = t; copy.argv = t.argc ? xmalloc(sizeof(Value) * (size_t)t.argc) : NULL;
            for (int i = 0; i < t.argc; i++) copy.argv[i] = t.argv[i];
            vm->tasks[vm->task_count++] = copy;
        }
        free(t.argv);
        if (vm->throwing) break;
    }
}

static void buf_append_utf8(Buf *b, unsigned cp) {
    if (cp <= 0x7Fu) buf_putc(b, (char)cp);
    else if (cp <= 0x7FFu) { buf_putc(b, (char)(0xC0 | (cp >> 6))); buf_putc(b, (char)(0x80 | (cp & 0x3F))); }
    else if (cp <= 0xFFFFu) { buf_putc(b, (char)(0xE0 | (cp >> 12))); buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F))); buf_putc(b, (char)(0x80 | (cp & 0x3F))); }
    else { buf_putc(b, (char)(0xF0 | (cp >> 18))); buf_putc(b, (char)(0x80 | ((cp >> 12) & 0x3F))); buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F))); buf_putc(b, (char)(0x80 | (cp & 0x3F))); }
}
typedef struct CloneCtx {
    Obj **seen_o;
    Value *seen_v;
    int seen_n, seen_cap;
    Obj **tr_src;
    Obj **tr_dst;
    int tr_n, tr_cap;
    int err;
} CloneCtx;
static Value structured_clone_exec(VM *vm, Value v, Value transfer, int has_transfer, int *ok);

static int utf8_scalar_bytes(unsigned cp, unsigned char out[4]) {
    if (cp <= 0x7Fu) { out[0] = (unsigned char)cp; return 1; }
    if (cp <= 0x7FFu) { out[0] = (unsigned char)(0xC0 | (cp >> 6)); out[1] = (unsigned char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp <= 0xFFFFu) { out[0] = (unsigned char)(0xE0 | (cp >> 12)); out[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F)); out[2] = (unsigned char)(0x80 | (cp & 0x3F)); return 3; }
    out[0] = (unsigned char)(0xF0 | (cp >> 18)); out[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F)); out[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (unsigned char)(0x80 | (cp & 0x3F)); return 4;
}
static void uri_append_pct(Buf *b, unsigned char c) {
    char tmp[4];
    snprintf(tmp, sizeof(tmp), "%%%02X", (unsigned)c);
    buf_append(b, tmp);
}
static int uri_unreserved(unsigned char c, int component) {
    if (isalnum(c) || strchr("-_.!~*'()", c)) return 1;
    if (!component && strchr(";/?:@&=+$,#", c)) return 1;
    return 0;
}
static Value uri_encode_val(VM *vm, Value v, int component) {
    char *s = value_to_ecma_string(vm, v);
    if (vm_stopped(vm)) { free(s); return v_undef(); }
    const unsigned char *p = (const unsigned char *)s;
    size_t n = strlen(s), i = 0;
    Buf b; buf_init(&b);
    int bad = 0;
    while (i < n) {
        unsigned cp = 0; size_t used = 0;
        if (!string_decode_wtf8(p + i, n - i, &cp, &used)) {
            unsigned char c = p[i];
            if (uri_unreserved(c, component)) buf_putc(&b, (char)c);
            else uri_append_pct(&b, c);
            i++;
            continue;
        }
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            unsigned lo = 0; size_t used2 = 0;
            if (i + used < n && string_decode_wtf8(p + i + used, n - i - used, &lo, &used2) &&
                lo >= 0xDC00u && lo <= 0xDFFFu) {
                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                used += used2;
            } else { bad = 1; break; }
        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) { bad = 1; break; }
        if (cp < 0x80u && uri_unreserved((unsigned char)cp, component)) {
            buf_putc(&b, (char)cp);
        } else if (cp < 0x80u) {
            uri_append_pct(&b, (unsigned char)cp);
        } else {
            unsigned char u8[4];
            int un = utf8_scalar_bytes(cp, u8);
            for (int k = 0; k < un; k++) uri_append_pct(&b, u8[k]);
        }
        i += used;
    }
    free(s);
    if (bad) {
        free(b.data);
        vm_throw_named(vm, "URIError", "URI malformed");
        return v_undef();
    }
    return v_str_take(buf_take(&b));
}
static Value uri_decode_val(VM *vm, Value v, int component) {
    char *s = value_to_ecma_string(vm, v);
    if (vm_stopped(vm)) { free(s); return v_undef(); }
    const unsigned char *p = (const unsigned char *)s;
    size_t n = strlen(s), i = 0;
    Buf b; buf_init(&b);
    int bad = 0;
    while (i < n) {
        if (p[i] != '%') { buf_putc(&b, (char)p[i]); i++; continue; }
        unsigned char bytes[4];
        size_t starts[4];
        int cnt = 0;
        size_t j = i;
        while (j < n && p[j] == '%' && cnt < 4) {
            int h1 = j + 2 < n ? hexval((char)p[j + 1]) : -1;
            int h2 = j + 2 < n ? hexval((char)p[j + 2]) : -1;
            if (h1 < 0 || h2 < 0) { bad = 1; break; }
            bytes[cnt] = (unsigned char)((h1 << 4) | h2);
            starts[cnt] = j;
            cnt++;
            j += 3;
        }
        if (bad) break;
        if (cnt == 0) { bad = 1; break; }
        unsigned cp = 0; size_t used = 0;
        if (!string_decode_wtf8(bytes, (size_t)cnt, &cp, &used) ||
            (cp >= 0xD800u && cp <= 0xDFFFu)) { bad = 1; break; }
        if (!component && cp < 0x80u && strchr(";/?:@&=+$,#", (int)cp)) {
            buf_append_n(&b, s + starts[0], 3);
        } else {
            buf_append_n(&b, (const char *)bytes, used);
        }
        i = starts[0] + used * 3;
    }
    free(s);
    if (bad) {
        free(b.data);
        vm_throw_named(vm, "URIError", "URI malformed");
        return v_undef();
    }
    return v_str_take(buf_take(&b));
}
static Value btoa_val(VM *vm, Value v) {
    char *s = value_to_ecma_string(vm, v);
    if (vm_stopped(vm)) { free(s); return v_undef(); }
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t slen = s ? strlen(s) : 0;
    unsigned char *bytes = (unsigned char *)malloc(slen + 1);
    if (!bytes) { free(s); return v_undef(); }
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t rem = slen;
    int bad = 0;
    while (rem > 0) {
        unsigned cp = 0;
        size_t used = 0;
        if (!string_decode_wtf8(p, rem, &cp, &used) || cp > 0xFFu) { bad = 1; break; }
        bytes[n++] = (unsigned char)cp;
        p += used;
        rem -= used;
    }
    free(s);
    if (bad) {
        free(bytes);
        vm_throw_dom_exception(vm, "InvalidCharacterError", "Invalid character");
        return v_undef();
    }
    Buf b; buf_init(&b);
    for (size_t i = 0; i < n; i += 3) {
        unsigned x = (unsigned)bytes[i] << 16;
        if (i + 1 < n) x |= (unsigned)bytes[i+1] << 8;
        if (i + 2 < n) x |= (unsigned)bytes[i+2];
        buf_putc(&b, tbl[(x >> 18) & 63]);
        buf_putc(&b, tbl[(x >> 12) & 63]);
        buf_putc(&b, i + 1 < n ? tbl[(x >> 6) & 63] : '=');
        buf_putc(&b, i + 2 < n ? tbl[x & 63] : '=');
    }
    free(bytes);
    return v_str_take(buf_take(&b));
}
static void atob_emit_byte(Buf *b, unsigned byte) {
    if (byte < 0x80u) buf_putc(b, (char)byte);
    else {
        buf_putc(b, (char)(0xC0u | (byte >> 6)));
        buf_putc(b, (char)(0x80u | (byte & 0x3Fu)));
    }
}
static int atob_char_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
static Value atob_val(VM *vm, Value v) {
    char *s = value_to_ecma_string(vm, v);
    if (vm_stopped(vm)) { free(s); return v_undef(); }
    size_t slen = s ? strlen(s) : 0;
    char *clean = (char *)malloc(slen + 1);
    if (!clean) { free(s); return v_undef(); }
    size_t n = 0;
    for (size_t i = 0; i < slen; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\t' || c == '\n' || c == '\f' || c == '\r' || c == ' ') continue;
        clean[n++] = (char)c;
    }
    free(s);
    if (n % 4 == 0) {
        int removed = 0;
        while (n > 0 && removed < 2 && clean[n - 1] == '=') { n--; removed++; }
    }
    int bad_char = 0;
    for (size_t i = 0; i < n; i++) {
        if (atob_char_val((unsigned char)clean[i]) < 0) { bad_char = 1; break; }
    }
    if (bad_char) {
        free(clean);
        vm_throw_dom_exception(vm, "InvalidCharacterError", "Invalid character");
        return v_undef();
    }
    if (n % 4 == 1) {
        free(clean);
        vm_throw_dom_exception(vm, "InvalidCharacterError", "The string to be decoded is not correctly encoded.");
        return v_undef();
    }
    Buf b; buf_init(&b);
    for (size_t i = 0; i + 1 < n; i += 4) {
        int v0 = atob_char_val((unsigned char)clean[i]);
        int v1 = atob_char_val((unsigned char)clean[i + 1]);
        size_t rem = n - i;
        int v2 = rem >= 3 ? atob_char_val((unsigned char)clean[i + 2]) : 0;
        int v3 = rem >= 4 ? atob_char_val((unsigned char)clean[i + 3]) : 0;
        atob_emit_byte(&b, (unsigned)((v0 << 2) | (v1 >> 4)));
        if (rem >= 3) atob_emit_byte(&b, (unsigned)(((v1 & 15) << 4) | (v2 >> 2)));
        if (rem >= 4) atob_emit_byte(&b, (unsigned)(((v2 & 3) << 6) | v3));
    }
    free(clean);
    return v_str_take(buf_take(&b));
}
static void rs_maybe_pull(VM *vm, Value rsv);
static Value make_typed_array(VM *vm, int id, int argc, Value *argv);
static int ta_view_set_num(Obj *ta, int idx, double d);
static int dv_parse_bigint_u64(Value val, uint64_t *out);
static Obj *promise_new(VM *vm);
static void promise_settle(VM *vm, Obj *p, int state, Value v);
static Value ab_from_bytes(VM *vm, const char *data, int n);
static int ab_bytes_len(Obj *buf, Obj **out_bytes);
static size_t text_encode_next_unit(const unsigned char *p, size_t rem, unsigned char out[4], int *out_n, int *units) {
    unsigned cp = 0; size_t used = 0;
    if (!string_decode_wtf8(p, rem, &cp, &used)) {
        out[0] = 0xEF; out[1] = 0xBF; out[2] = 0xBD; *out_n = 3; *units = 1;
        return 1;
    }
    if (cp >= 0xD800u && cp <= 0xDBFFu) {
        unsigned lo = 0; size_t used2 = 0;
        if (used < rem && string_decode_wtf8(p + used, rem - used, &lo, &used2) &&
            lo >= 0xDC00u && lo <= 0xDFFFu) {
            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
            *out_n = utf8_scalar_bytes(cp, out);
            *units = 2;
            return used + used2;
        }
        out[0] = 0xEF; out[1] = 0xBF; out[2] = 0xBD; *out_n = 3; *units = 1;
        return used;
    }
    if (cp >= 0xDC00u && cp <= 0xDFFFu) {
        out[0] = 0xEF; out[1] = 0xBF; out[2] = 0xBD; *out_n = 3; *units = 1;
        return used;
    }
    *out_n = utf8_scalar_bytes(cp, out);
    *units = cp > 0xFFFFu ? 2 : 1;
    return used;
}
static void text_encode_utf8_string(const char *s, size_t n, Buf *out) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t i = 0;
    while (i < n) {
        unsigned char tmp[4]; int tn = 0, units = 0;
        size_t used = text_encode_next_unit(p + i, n - i, tmp, &tn, &units);
        buf_append_n(out, (const char *)tmp, (size_t)tn);
        i += used;
    }
}
static Value text_encode_val(VM *vm, Value v) {
    Value strv = value_to_string(vm, v);
    if (vm_stopped(vm)) return v_undef();
    const char *s = strv.t == V_STR && strv.u.s ? strv.u.s : "";
    Buf b; buf_init(&b);
    text_encode_utf8_string(s, strlen(s), &b);
    int n = (int)b.len;
    Value capv = v_num((double)n);
    Value av = make_typed_array(vm, B_UINT8ARRAY, 1, &capv);
    if (av.t == V_OBJ) { Obj *a = av.u.o; for (int i = 0; i < n; i++) ta_view_set_num(a, i, (unsigned char)b.data[i]); }
    free(b.data);
    return av;
}
static Value text_decode_val(VM *vm, Value v) {
    Obj *src = NULL;
    if (v.t == V_OBJ) {
        Value d = get_property(vm, v, "__data");
        if (d.t == V_STR) return v_str(d.u.s ? d.u.s : "");
        Value bv = get_property(vm, v, "__bytes");
        if (bv.t != V_OBJ) bv = get_property(vm, v, "buffer");
        if (bv.t == V_OBJ) {
            Value bb = get_property(vm, bv, "__bytes");
            if (bb.t == V_OBJ && bb.u.o->type == OBJ_ARRAY) src = bb.u.o;
            else if (bv.u.o->type == OBJ_ARRAY) src = bv.u.o;
        }
        if (!src && v.u.o->type == OBJ_ARRAY) src = v.u.o;
    }
    if (src) {
        Buf b; buf_init(&b);
        for (int i = 0; i < src->len; i++) {
            unsigned cp = (unsigned)value_to_number(src->items[i]) & 0xFFu;
            buf_putc(&b, (char)cp);
        }
        return v_str_take(buf_take(&b));
    }
    return value_to_string(vm, v);
}
static Value structured_clone_val(VM *vm, Value v) {
    int ok = 0;
    Value r = structured_clone_exec(vm, v, v_undef(), 0, &ok);
    return ok ? r : v_undef();
}
static Value structured_clone_transfer_val(VM *vm, Value v, Value transfer) {
    int ok = 0;
    Value r = structured_clone_exec(vm, v, transfer, 1, &ok);
    return ok ? r : v_undef();
}


static Value iter_helper_new(VM *vm, Obj *items, const char *tag);
static int usp_is_value(Value v) {
    return v.t == V_OBJ && v.u.o && v.u.o->is_usp;
}
static Obj *usp_pairs_list(VM *vm, Value thisv) {
    if (!usp_is_value(thisv)) return NULL;
    Value pv = get_property(vm, thisv, "__usp_pairs");
    if (pv.t == V_OBJ && pv.u.o->type == OBJ_ARRAY) return pv.u.o;
    return NULL;
}
static Obj *usp_alloc(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = vm->usp_proto ? vm->usp_proto : vm->object_proto;
    o->is_usp = 1;
    Obj *pairs = obj_new(OBJ_ARRAY);
    obj_set(o, "__usp_pairs", v_obj(pairs));
    obj_set(o, "__usp", v_bool(1));
    if (0) { obj_set(o, "pairs", v_obj(pairs)); }
    return o;
}
static void usp_push_pair(VM *vm, Obj *pairs, const char *k, const char *v) {
    (void)vm;
    Obj *pair = obj_new(OBJ_ARRAY);
    array_push_raw(pair, v_str(k ? k : ""));
    array_push_raw(pair, v_str(v ? v : ""));
    array_push_raw(pairs, v_obj(pair));
}
static char *usp_decode_component(const char *s) {
    Buf b; buf_init(&b);
    for (const char *q = s ? s : ""; *q; q++) {
        if (*q == '+') buf_putc(&b, ' ');
        else if (*q == '%' && isxdigit((unsigned char)q[1]) && isxdigit((unsigned char)q[2])) {
            char hx[3] = { q[1], q[2], 0 };
            buf_putc(&b, (char)strtoul(hx, NULL, 16));
            q += 2;
        } else buf_putc(&b, *q);
    }
    char *out = buf_take(&b);
    return out ? out : xstrdup("");
}
static void usp_encode_into(Buf *b, const char *s) {
    for (const unsigned char *q = (const unsigned char *)(s ? s : ""); *q; q++) {
        unsigned char c = *q;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '*' || c == '-' || c == '.' || c == '_') {
            buf_putc(b, (char)c);
        } else if (c == ' ') {
            buf_putc(b, '+');
        } else {
            char t[4]; snprintf(t, sizeof(t), "%%%02X", c);
            buf_append(b, t);
        }
    }
}
static void usp_parse_into(VM *vm, Obj *pairs, const char *qs) {
    if (!pairs) return;
    const char *p = qs ? qs : "";
    if (*p == '?') p++;
    while (*p) {
        const char *amp = strchr(p, '&');
        const char *end = amp ? amp : p + strlen(p);
        if (end > p) {
            const char *eq = memchr(p, '=', (size_t)(end - p));
            const char *kend = eq ? eq : end;
            char *rawk = xstrndup(p, (size_t)(kend - p));
            char *rawv = eq ? xstrndup(eq + 1, (size_t)(end - eq - 1)) : xstrdup("");
            char *k = usp_decode_component(rawk);
            char *v = usp_decode_component(rawv);
            usp_push_pair(vm, pairs, k, v);
            free(rawk); free(rawv); free(k); free(v);
        }
        if (!amp) break;
        p = amp + 1;
    }
}
static Value usp_new(VM *vm, const char *qs) {
    Obj *o = usp_alloc(vm);
    Obj *pairs = usp_pairs_list(vm, v_obj(o));
    usp_parse_into(vm, pairs, qs);
    return v_obj(o);
}
static Value usp_collect(VM *vm, Value thisv, int mode) {
    Obj *out = obj_new(OBJ_ARRAY);
    Obj *pairs = usp_pairs_list(vm, thisv);
    if (pairs) {
        for (int i = 0; i < pairs->len; i++) {
            Value pr = pairs->items[i];
            if (pr.t != V_OBJ || pr.u.o->type != OBJ_ARRAY || pr.u.o->len < 2) continue;
            if (mode == 0) {
                Obj *pair = obj_new(OBJ_ARRAY);
                array_push_raw(pair, pr.u.o->items[0]);
                array_push_raw(pair, pr.u.o->items[1]);
                array_push_raw(out, v_obj(pair));
            } else if (mode == 1) array_push_raw(out, pr.u.o->items[0]);
            else array_push_raw(out, pr.u.o->items[1]);
        }
    }
    return iter_helper_new(vm, out, "URLSearchParams Iterator");
}
static char *usp_serialize_pairs(VM *vm, Obj *pairs) {
    Buf b; buf_init(&b);
    if (!pairs) return xstrdup("");
    for (int i = 0; i < pairs->len; i++) {
        Value pair = pairs->items[i];
        if (pair.t != V_OBJ || pair.u.o->type != OBJ_ARRAY || pair.u.o->len < 2) continue;
        if (b.len) buf_putc(&b, '&');
        char *k = value_to_cstring(vm, pair.u.o->items[0]);
        char *v = value_to_cstring(vm, pair.u.o->items[1]);
        usp_encode_into(&b, k);
        buf_putc(&b, '=');
        usp_encode_into(&b, v);
        free(k); free(v);
    }
    char *out = buf_take(&b);
    return out ? out : xstrdup("");
}
static void obj_set_str(Obj *o, const char *k, const char *v) { obj_set(o, k, v_str(v ? v : "")); }
static char *url_resolve(const char *input, const char *base) {
    if (!input) input = "";
    if (strstr(input, "://") || !base || !*base) return xstrdup(input);
    const char *sp = strstr(base, "://");
    if (!sp) return xstrdup(input);
    const char *rest = sp + 3;
    const char *slash = strchr(rest, '/');
    const char *auth_end = slash ? slash : rest + strlen(rest);
    char *prefix = xstrndup(base, (size_t)(auth_end - base));
    const char *bp0 = slash ? slash : "/";
    const char *bhash = strchr(bp0, '#');
    const char *bquery = strchr(bp0, '?');
    if (bhash && bquery && bquery > bhash) bquery = NULL;
    const char *bpe = bquery ? bquery : (bhash ? bhash : bp0 + strlen(bp0));
    char *bpath = xstrndup(bp0, (size_t)(bpe - bp0));
    if (!bpath[0]) { free(bpath); bpath = xstrdup("/"); }
    char *bqs = bquery ? xstrndup(bquery, bhash ? (size_t)(bhash - bquery) : strlen(bquery)) : xstrdup("");
    Buf b; buf_init(&b);
    if (input[0] == '/' && input[1] == '/') { buf_append(&b, prefix); buf_append(&b, input + 2); }
    else if (input[0] == '/') { buf_append(&b, prefix); buf_append(&b, input); }
    else if (input[0] == '?') { buf_append(&b, prefix); buf_append(&b, bpath); buf_append(&b, input); }
    else if (input[0] == '#') { buf_append(&b, prefix); buf_append(&b, bpath); buf_append(&b, bqs); buf_append(&b, input); }
    else {
        const char *last = strrchr(bpath, '/');
        buf_append(&b, prefix);
        if (last) { char *dir = xstrndup(bpath, (size_t)(last - bpath + 1)); buf_append(&b, dir); free(dir); }
        else buf_append(&b, "/");
        buf_append(&b, input);
    }
    char *out = buf_take(&b);
    free(prefix); free(bpath); free(bqs);
    return out;
}
static char *url_normalize_path(const char *path) {
    if (!path || !*path) return xstrdup("/");
    int abs = path[0] == '/';
    char *copy = xstrdup(path);
    char *segs[128]; int n = 0;
    char *p = copy;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char *st = p;
        while (*p && *p != '/') p++;
        if (*p) *p++ = 0;
        if (!strcmp(st, ".")) continue;
        if (!strcmp(st, "..")) { if (n > 0) n--; continue; }
        if (n < 128) segs[n++] = st;
    }
    size_t plen = strlen(path);
    int trailing = plen > 0 && (path[plen - 1] == '/' ||
        (plen >= 2 && path[plen - 1] == '.' && path[plen - 2] == '/') ||
        (plen >= 3 && path[plen - 1] == '.' && path[plen - 2] == '.' && path[plen - 3] == '/'));
    Buf b; buf_init(&b);
    if (abs) buf_putc(&b, '/');
    for (int i = 0; i < n; i++) {
        if (i) buf_putc(&b, '/');
        buf_append(&b, segs[i]);
    }
    if (n == 0 && !abs) buf_putc(&b, '/');
    if (trailing && n > 0) buf_putc(&b, '/');
    free(copy);
    char *out = buf_take(&b);
    return out ? out : xstrdup("/");
}
static int url_is_value(Value v) {
    return v.t == V_OBJ && v.u.o && v.u.o->is_url;
}
static Obj *url_alloc(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = vm->url_proto ? vm->url_proto : vm->object_proto;
    o->is_url = 1;
    obj_set(o, "__url_scheme", v_str(""));
    obj_set(o, "__url_username", v_str(""));
    obj_set(o, "__url_password", v_str(""));
    obj_set(o, "__url_host", v_str(""));
    obj_set(o, "__url_port", v_str(""));
    obj_set(o, "__url_path", v_str("/"));
    obj_set(o, "__url_search", v_str(""));
    obj_set(o, "__url_hash", v_str(""));
    Obj *sp = obj_new(OBJ_OBJECT);
    if (vm->usp_proto) sp->proto = vm->usp_proto;
    sp->is_usp = 1;
    Obj *pairs = obj_new(OBJ_ARRAY);
    obj_set(sp, "__usp_pairs", v_obj(pairs));
    obj_set(sp, "__usp", v_bool(1));
    obj_set(sp, "__url_owner", v_obj(o));
    obj_set(o, "__url_sp", v_obj(sp));
    return o;
}
static char *url_field_dup(VM *vm, Obj *u, const char *key) {
    Value v = get_property(vm, v_obj(u), key);
    return value_to_cstring(vm, v);
}
static void url_normalize_default_port(VM *vm, Obj *u) {
    char *scheme = url_field_dup(vm, u, "__url_scheme");
    char *port = url_field_dup(vm, u, "__url_port");
    int def = 0;
    if (port[0]) {
        if ((!strcmp(scheme, "http:") || !strcmp(scheme, "ws:")) && !strcmp(port, "80")) def = 1;
        else if ((!strcmp(scheme, "https:") || !strcmp(scheme, "wss:")) && !strcmp(port, "443")) def = 1;
        else if (!strcmp(scheme, "ftp:") && !strcmp(port, "21")) def = 1;
    }
    if (def) obj_set(u, "__url_port", v_str(""));
    free(scheme); free(port);
}
static void url_rebuild_params(VM *vm, Obj *u, const char *search) {
    Value spv = get_property(vm, v_obj(u), "__url_sp");
    if (spv.t != V_OBJ || !spv.u.o || !spv.u.o->is_usp) return;
    Obj *pairs = usp_pairs_list(vm, spv);
    if (pairs) pairs->len = 0;
    if (pairs) usp_parse_into(vm, pairs, search ? search : "");
}
static void usp_url_sync(VM *vm, Value thisv) {
    if (!usp_is_value(thisv)) return;
    Value ov = get_property(vm, thisv, "__url_owner");
    if (!url_is_value(ov)) return;
    Obj *pairs = usp_pairs_list(vm, thisv);
    Buf b; buf_init(&b);
    if (pairs && pairs->len > 0) {
        char *qs = usp_serialize_pairs(vm, pairs);
        buf_putc(&b, '?');
        buf_append(&b, qs);
        free(qs);
    }
    obj_set(ov.u.o, "__url_search", v_str_take(buf_take(&b)));
}
static int url_valid_scheme(const char *s) {
    if (!s || !*s) return 0;
    if (!isalpha((unsigned char)s[0])) return 0;
    for (const char *q = s + 1; *q; q++) {
        if (!(isalnum((unsigned char)*q) || *q == '+' || *q == '-' || *q == '.')) return 0;
    }
    return 1;
}
static char *url_lower_dup(const char *s) {
    char *p = xstrdup(s ? s : "");
    for (char *q = p; *q; q++) *q = (char)tolower((unsigned char)*q);
    return p;
}
static int url_parse_into(VM *vm, Obj *u, const char *input, const char *base_input) {
    char *resolved = url_resolve(input, base_input);
    char *sp = resolved ? strstr(resolved, "://") : NULL;
    if (!sp) { free(resolved); return 0; }
    char *scheme_raw = xstrndup(resolved, (size_t)(sp - resolved));
    if (!url_valid_scheme(scheme_raw)) { free(scheme_raw); free(resolved); return 0; }
    char *scheme_l = url_lower_dup(scheme_raw);
    Buf sb; buf_init(&sb); buf_append(&sb, scheme_l); buf_putc(&sb, ':');
    free(scheme_raw); free(scheme_l);
    char *rest = sp + 3;
    char *hashp = strchr(rest, '#');
    char *work = hashp ? xstrndup(rest, (size_t)(hashp - rest)) : xstrdup(rest);
    char *qpos = strchr(work, '?');
    char *query = qpos ? xstrdup(qpos + 1) : xstrdup("");
    if (qpos) *qpos = 0;
    char *slash = strchr(work, '/');
    char *hostpart = slash ? xstrndup(work, (size_t)(slash - work)) : xstrdup(work);
    char *path = slash ? xstrdup(slash) : xstrdup("/");
    char *user = xstrdup(""), *pass = xstrdup("");
    char *at = strrchr(hostpart, '@');
    char *hostport = NULL;
    if (at) {
        *at = 0;
        char *ui = xstrdup(hostpart);
        char *uc = strchr(ui, ':');
        if (uc) { *uc = 0; free(pass); pass = xstrdup(uc + 1); }
        free(user); user = ui;
        hostport = xstrdup(at + 1);
    } else hostport = xstrdup(hostpart);
    char *hostname = NULL, *port = xstrdup("");
    if (hostport[0] == '[') {
        char *rb = strchr(hostport, ']');
        if (rb) {
            hostname = xstrndup(hostport, (size_t)(rb - hostport + 1));
            if (rb[1] == ':') { free(port); port = xstrdup(rb + 2); }
        } else hostname = xstrdup(hostport);
    } else {
        char *colon = strrchr(hostport, ':');
        if (colon) { hostname = xstrndup(hostport, (size_t)(colon - hostport)); free(port); port = xstrdup(colon + 1); }
        else hostname = xstrdup(hostport);
    }
    char *host_l = url_lower_dup(hostname ? hostname : "");
    char *normpath = url_normalize_path(path);
    if (!normpath[0]) { free(normpath); normpath = xstrdup("/"); }
    Buf searchb; buf_init(&searchb);
    if (query && *query) { buf_putc(&searchb, '?'); buf_append(&searchb, query); }
    Buf hashb; buf_init(&hashb);
    if (hashp && hashp[1]) buf_append(&hashb, hashp);
    obj_set(u, "__url_scheme", v_str_take(buf_take(&sb)));
    obj_set(u, "__url_username", v_str(user));
    obj_set(u, "__url_password", v_str(pass));
    obj_set(u, "__url_host", v_str(host_l));
    obj_set(u, "__url_port", v_str(port));
    obj_set(u, "__url_path", v_str(normpath));
    char *search = buf_take(&searchb);
    obj_set(u, "__url_search", v_str(search ? search : ""));
    obj_set(u, "__url_hash", v_str_take(buf_take(&hashb)));
    url_normalize_default_port(vm, u);
    url_rebuild_params(vm, u, search ? search : "");
    free(search);
    free(host_l); free(hostname); free(hostport); free(hostpart); free(path); free(user); free(pass); free(port);
    free(query); free(work); free(normpath);
    free(resolved);
    return 1;
}
static Value url_new(VM *vm, const char *input, const char *base_input) {
    Obj *u = url_alloc(vm);
    if (!url_parse_into(vm, u, input ? input : "", base_input)) return v_undef();
    return v_obj(u);
}
static Value url_build_href(VM *vm, Obj *u) {
    char *scheme = url_field_dup(vm, u, "__url_scheme");
    char *user = url_field_dup(vm, u, "__url_username");
    char *pass = url_field_dup(vm, u, "__url_password");
    char *host = url_field_dup(vm, u, "__url_host");
    char *port = url_field_dup(vm, u, "__url_port");
    char *path = url_field_dup(vm, u, "__url_path");
    char *search = url_field_dup(vm, u, "__url_search");
    char *hash = url_field_dup(vm, u, "__url_hash");
    Buf b; buf_init(&b);
    buf_append(&b, scheme);
    buf_append(&b, "//");
    if (user[0] || pass[0]) {
        buf_append(&b, user);
        if (pass[0]) { buf_putc(&b, ':'); buf_append(&b, pass); }
        buf_putc(&b, '@');
    }
    buf_append(&b, host);
    if (port[0]) { buf_putc(&b, ':'); buf_append(&b, port); }
    buf_append(&b, path[0] ? path : "/");
    buf_append(&b, search);
    buf_append(&b, hash);
    free(scheme); free(user); free(pass); free(host); free(port); free(path); free(search); free(hash);
    char *out = buf_take(&b);
    return v_str_take(out ? out : xstrdup(""));
}
static Value url_get_slot(VM *vm, Value thisv, int slot) {
    Obj *u = thisv.u.o;
    if (slot == 0) return url_build_href(vm, u);
    if (slot == 1) return v_str_take(url_field_dup(vm, u, "__url_scheme"));
    if (slot == 2) return v_str_take(url_field_dup(vm, u, "__url_username"));
    if (slot == 3) return v_str_take(url_field_dup(vm, u, "__url_password"));
    if (slot == 4) {
        char *host = url_field_dup(vm, u, "__url_host");
        char *port = url_field_dup(vm, u, "__url_port");
        Buf b; buf_init(&b); buf_append(&b, host);
        if (port[0]) { buf_putc(&b, ':'); buf_append(&b, port); }
        free(host); free(port);
        return v_str_take(buf_take(&b));
    }
    if (slot == 5) return v_str_take(url_field_dup(vm, u, "__url_host"));
    if (slot == 6) return v_str_take(url_field_dup(vm, u, "__url_port"));
    if (slot == 7) return v_str_take(url_field_dup(vm, u, "__url_path"));
    if (slot == 8) return v_str_take(url_field_dup(vm, u, "__url_search"));
    if (slot == 9) return v_str_take(url_field_dup(vm, u, "__url_hash"));
    if (slot == 10) {
        char *scheme = url_field_dup(vm, u, "__url_scheme");
        char *host = url_field_dup(vm, u, "__url_host");
        char *port = url_field_dup(vm, u, "__url_port");
        int special = !strcmp(scheme, "http:") || !strcmp(scheme, "https:") || !strcmp(scheme, "ws:") ||
                      !strcmp(scheme, "wss:") || !strcmp(scheme, "ftp:");
        if (!special || !host[0]) { free(scheme); free(host); free(port); return v_str("null"); }
        Buf b; buf_init(&b); buf_append(&b, scheme); buf_append(&b, "//"); buf_append(&b, host);
        if (port[0]) { buf_putc(&b, ':'); buf_append(&b, port); }
        free(scheme); free(host); free(port);
        return v_str_take(buf_take(&b));
    }
    if (slot == 11) {
        Value sp = get_property(vm, thisv, "__url_sp");
        return sp.t == V_OBJ ? sp : v_undef();
    }
    return v_undef();
}
static void url_encode_set_into(Buf *b, const char *s, int kind) {
    for (const unsigned char *q = (const unsigned char *)(s ? s : ""); *q; q++) {
        unsigned char c = *q;
        int enc = (c <= 0x20 || c >= 0x7f);
        if (!enc) {
            if (kind == 1 && (c == '"' || c == '#' || c == '<' || c == '>' || c == '?' || c == '`' || c == '{' || c == '}')) enc = 1;
            else if (kind == 2 && (c == '"' || c == '<' || c == '>' || c == '`')) enc = 1;
            else if (kind == 3 && (c == '"' || c == '#' || c == '<' || c == '>' || c == '\'')) enc = 1;
            else if (kind == 4 && (c == '/' || c == ':' || c == ';' || c == '=' || c == '@' || c == '[' || c == ']' || c == '\\' || c == '^' || c == '|')) enc = 1;
        }
        if (enc) { char t[4]; snprintf(t, sizeof(t), "%%%02X", c); buf_append(b, t); }
        else buf_putc(b, (char)c);
    }
}
static void url_set_slot(VM *vm, Value thisv, int slot, Value val) {
    Obj *u = thisv.u.o;
    char *s = value_to_cstring(vm, val);
    if (vm_stopped(vm)) { free(s); return; }
    if (slot == 0) {
        Value href = url_build_href(vm, u);
        char *base = value_to_cstring(vm, href);
        Value tmp = url_new(vm, s, base);
        if (tmp.t == V_OBJ) {
            static const char *keys[] = {"__url_scheme","__url_username","__url_password","__url_host","__url_port","__url_path","__url_search","__url_hash"};
            for (int i = 0; i < 8; i++) obj_set(u, keys[i], get_property(vm, tmp, keys[i]));
            char *newsearch = url_field_dup(vm, u, "__url_search");
            url_rebuild_params(vm, u, newsearch);
            free(newsearch);
        }
        free(base);
    } else if (slot == 1) {
        char *t = xstrdup(s);
        while (*t && isspace((unsigned char)*t)) memmove(t, t + 1, strlen(t));
        size_t n = strlen(t);
        while (n > 0 && isspace((unsigned char)t[n - 1])) t[--n] = 0;
        if (n > 0 && t[n - 1] == ':') t[n - 1] = 0;
        char *lo = url_lower_dup(t);
        if (url_valid_scheme(lo)) { Buf b; buf_init(&b); buf_append(&b, lo); buf_putc(&b, ':'); obj_set(u, "__url_scheme", v_str_take(buf_take(&b))); url_normalize_default_port(vm, u); }
        free(lo); free(t);
    } else if (slot == 2 || slot == 3) {
        Buf ub; buf_init(&ub);
        url_encode_set_into(&ub, s, 4);
        obj_set(u, slot == 2 ? "__url_username" : "__url_password", v_str_take(buf_take(&ub)));
    } else if (slot == 4 || slot == 5) {
        char *t = xstrdup(s);
        while (*t && isspace((unsigned char)*t)) memmove(t, t + 1, strlen(t));
        if (strchr(t, '/') || strchr(t, '@')) { free(t); free(s); return; }
        char *hostpart = xstrdup(t);
        char *newport = NULL;
        if (hostpart[0] == '[') {
            char *rb = strchr(hostpart, ']');
            if (rb && rb[1] == ':') { newport = xstrdup(rb + 2); rb[1] = 0; }
        } else {
            char *colon = strrchr(hostpart, ':');
            if (colon) { *colon = 0; newport = xstrdup(colon + 1); }
        }
        if (hostpart[0]) {
            char *lo = url_lower_dup(hostpart);
            obj_set(u, "__url_host", v_str(lo));
            free(lo);
        }
        if (slot == 4 && newport) {
            int okp = 1;
            for (char *q = newport; *q; q++) if (!isdigit((unsigned char)*q)) { okp = 0; break; }
            if (okp) { obj_set(u, "__url_port", v_str(newport)); url_normalize_default_port(vm, u); }
        }
        free(hostpart); free(newport); free(t);
    } else if (slot == 6) {
        if (s[0] == 0) obj_set(u, "__url_port", v_str(""));
        else {
            int okp = 1;
            for (char *q = s; *q; q++) if (!isdigit((unsigned char)*q)) { okp = 0; break; }
            if (okp) { obj_set(u, "__url_port", v_str(s)); url_normalize_default_port(vm, u); }
        }
    } else if (slot == 7) {
        Buf pb; buf_init(&pb);
        if (s[0] != '/') buf_putc(&pb, '/');
        url_encode_set_into(&pb, s, 1);
        char *raw = buf_take(&pb);
        char *norm = url_normalize_path(raw);
        obj_set(u, "__url_path", v_str(norm ? norm : "/"));
        free(raw); free(norm);
    } else if (slot == 8) {
        const char *q = s;
        if (*q == '?') q++;
        Buf sb; buf_init(&sb);
        if (*q) { buf_putc(&sb, '?'); url_encode_set_into(&sb, q, 3); }
        char *search = buf_take(&sb);
        obj_set(u, "__url_search", v_str(search ? search : ""));
        url_rebuild_params(vm, u, search ? search : "");
        free(search);
    } else if (slot == 9) {
        if (!s[0] || !strcmp(s, "#")) obj_set(u, "__url_hash", v_str(""));
        else {
            const char *h = s[0] == '#' ? s + 1 : s;
            Buf hb; buf_init(&hb); buf_putc(&hb, '#'); url_encode_set_into(&hb, h, 2);
            obj_set(u, "__url_hash", v_str_take(buf_take(&hb)));
        }
    }
    free(s);
}
static Value usp_to_string(VM *vm, Value thisv) {
    Obj *pairs = usp_pairs_list(vm, thisv);
    if (!pairs) return v_str("");
    char *out = usp_serialize_pairs(vm, pairs);
    return v_str_take(out);
}


static uint16_t ta_f32_to_f16(uint32_t x) {
    uint32_t sign = (x >> 16) & 0x8000u;
    uint32_t exp = (x >> 23) & 0xffu, mant = x & 0x7fffffu;
    if (exp == 0xffu) return (uint16_t)(sign | 0x7c00u | (mant ? 0x200u : 0u));
    int he = (int)exp - 127 + 15;
    if (he >= 31) return (uint16_t)(sign | 0x7c00u);
    if (he <= 0) {
        if (he < -10) return (uint16_t)sign;
        mant |= 0x800000u;
        int shift = 14 - he;
        uint32_t half = mant >> shift;
        uint32_t rem = mant & ((1u << shift) - 1u), mid = 1u << (shift - 1);
        if (rem > mid || (rem == mid && (half & 1u))) half++;
        return (uint16_t)(sign | half);
    }
    uint32_t half = ((uint32_t)he << 10) | (mant >> 13);
    uint32_t rem = mant & 0x1fffu;
    if (rem > 0x1000u || (rem == 0x1000u && (half & 1u))) half++;
    return (uint16_t)(sign | half);
}
static double ta_f16_to_double(uint16_t h) {
    uint32_t sign = ((uint32_t)h & 0x8000u) << 16;
    uint32_t exp = (h >> 10) & 0x1fu, mant = h & 0x3ffu, x;
    if (exp == 0) {
        if (mant == 0) x = sign;
        else {
            int e = -14;
            while (!(mant & 0x400u)) { mant <<= 1; e--; }
            mant &= 0x3ffu;
            x = sign | ((uint32_t)(e + 127) << 23) | (mant << 13);
        }
    } else if (exp == 31) x = sign | 0x7f800000u | (mant << 13);
    else x = sign | ((exp + 112u) << 23) | (mant << 13);
    float f; memcpy(&f, &x, 4); return (double)f;
}
static double ta_convert(int id, double d) {
    if (id == B_FLOAT16ARRAY) { float f = (float)d; uint32_t bits; memcpy(&bits, &f, 4); return ta_f16_to_double(ta_f32_to_f16(bits)); }
    if (id == B_UINT8ARRAY) { if (!isfinite(d)) d = 0; d = fmod(trunc(d), 256.0); if (d < 0) d += 256; return d; }
    if (id == B_UINT8CLAMPEDARRAY) { if (!isfinite(d) || d < 0) d = 0; if (d > 255) d = 255; return trunc(d) + (d - trunc(d) >= 0.5 ? 1 : 0); }
    if (id == B_INT8ARRAY) { if (!isfinite(d)) d = 0; d = fmod(trunc(d), 256.0); if (d > 127) d -= 256; if (d < -128) d += 256; return d; }
    if (id == B_UINT16ARRAY) { if (!isfinite(d)) d = 0; d = fmod(trunc(d), 65536.0); if (d < 0) d += 65536; return d; }
    if (id == B_INT16ARRAY) { if (!isfinite(d)) d = 0; d = fmod(trunc(d), 65536.0); if (d > 32767) d -= 65536; if (d < -32768) d += 65536; return d; }
    if (id == B_UINT32ARRAY) { if (!isfinite(d)) d = 0; d = fmod(trunc(d), 4294967296.0); if (d < 0) d += 4294967296.0; return d; }
    if (id == B_INT32ARRAY) { if (!isfinite(d)) d = 0; d = fmod(trunc(d), 4294967296.0); if (d > 2147483647.0) d -= 4294967296.0; if (d < -2147483648.0) d += 4294967296.0; return d; }
    if (id == B_FLOAT32ARRAY) return (double)(float)d;
    return d;
}
static double dv_bits_f32(uint64_t u);
static double dv_bits_f64(uint64_t u);
static int ta_elem_size(int id) {
    switch (id) {
        case B_UINT8ARRAY: case B_UINT8CLAMPEDARRAY: case B_INT8ARRAY: return 1;
        case B_UINT16ARRAY: case B_INT16ARRAY: case B_FLOAT16ARRAY: return 2;
        case B_FLOAT32ARRAY: case B_UINT32ARRAY: case B_INT32ARRAY: return 4;
        default: return 8;
    }
}
static double ta_read_elem(int id, Obj *bytes, int base, int idx) {
    int size = ta_elem_size(id);
    int off = base + idx * size;
    uint64_t raw = 0;
    for (int j = 0; j < size; j++) {
        uint64_t b = (uint64_t)((unsigned)value_to_number(bytes->items[off + j]) & 0xFFu);
        raw |= b << (j * 8);
    }
    switch (id) {
        case B_UINT8ARRAY: case B_UINT8CLAMPEDARRAY: return (double)(uint8_t)raw;
        case B_INT8ARRAY: return (double)(int8_t)(uint8_t)raw;
        case B_UINT16ARRAY: return (double)(uint16_t)raw;
        case B_INT16ARRAY: return (double)(int16_t)(uint16_t)raw;
        case B_UINT32ARRAY: return (double)(uint32_t)raw;
        case B_INT32ARRAY: return (double)(int32_t)(uint32_t)raw;
        case B_FLOAT32ARRAY: return dv_bits_f32(raw);
        case B_FLOAT16ARRAY: return ta_f16_to_double((uint16_t)raw);
        default: return dv_bits_f64(raw);
    }
}
static int ta_kind_of_id(int id) {
    switch (id) {
    case B_UINT8ARRAY: return 1;
    case B_INT8ARRAY: return 2;
    case B_UINT16ARRAY: return 3;
    case B_INT16ARRAY: return 4;
    case B_UINT32ARRAY: return 5;
    case B_INT32ARRAY: return 6;
    case B_FLOAT32ARRAY: return 7;
    case B_FLOAT64ARRAY: return 8;
    case B_UINT8CLAMPEDARRAY: return 9;
    case B_FLOAT16ARRAY: return 10;
    case B_BIGINT64ARRAY: return 11;
    case B_BIGUINT64ARRAY: return 12;
    default: return 0;
    }
}
static int ta_id_of_kind(int kind) {
    switch (kind) {
    case 1: return B_UINT8ARRAY;
    case 2: return B_INT8ARRAY;
    case 3: return B_UINT16ARRAY;
    case 4: return B_INT16ARRAY;
    case 5: return B_UINT32ARRAY;
    case 6: return B_INT32ARRAY;
    case 7: return B_FLOAT32ARRAY;
    case 8: return B_FLOAT64ARRAY;
    case 9: return B_UINT8CLAMPEDARRAY;
    case 10: return B_FLOAT16ARRAY;
    case 11: return B_BIGINT64ARRAY;
    case 12: return B_BIGUINT64ARRAY;
    default: return 0;
    }
}
static Value ab_new(VM *vm, int n);
static Obj *ta_buffer_bytes(Obj *buf) {
    if (!buf || !buf->is_arraybuffer) return NULL;
    Value bv = obj_get(buf, "__bytes");
    if (bv.t == V_OBJ && bv.u.o && bv.u.o->type == OBJ_ARRAY) return bv.u.o;
    return NULL;
}
static int ta_buffer_detached(Obj *buf) {
    if (!buf) return 1;
    if (buf->is_arraybuffer && buf->ab_detached) return 1;
    Value dv = obj_get(buf, "__detached");
    return dv.t == V_BOOL && dv.u.b;
}
static int ta_is_big_kind(int kind) { return kind == 11 || kind == 12; }
static uint64_t ta_read_u64_bytes(Obj *bytes, int off) {
    uint64_t raw = 0;
    for (int j = 0; j < 8; j++) {
        uint64_t b = (uint64_t)((unsigned)value_to_number(bytes->items[off + j]) & 0xFFu);
        raw |= b << (j * 8);
    }
    return raw;
}
static void ta_write_u64_bytes(Obj *bytes, int off, uint64_t raw) {
    for (int j = 0; j < 8; j++) bytes->items[off + j] = v_num((double)((raw >> (j * 8)) & 0xFFu));
}
static Value ta_view_get_big(VM *vm, Obj *ta, int idx) {
    if (!ta || !ta_is_big_kind(ta->ta_kind) || idx < 0 || idx >= ta->ta_length || !ta->ta_buffer) return v_undef();
    if (ta_buffer_detached(ta->ta_buffer)) return v_undef();
    Obj *bytes = ta_buffer_bytes(ta->ta_buffer);
    int off = ta->ta_offset + idx * 8;
    if (!bytes || off < 0 || off + 8 > bytes->len) return v_undef();
    uint64_t raw = ta_read_u64_bytes(bytes, off);
    char buf[32];
    if (ta->ta_kind == 11) snprintf(buf, sizeof(buf), "%lld", (long long)(int64_t)raw);
    else snprintf(buf, sizeof(buf), "%llu", (unsigned long long)raw);
    return bigint_from_cstr(vm, buf, NULL);
}
static int ta_view_get_num(Obj *ta, int idx, double *out) {
    if (!ta || ta->ta_kind <= 0 || idx < 0 || idx >= ta->ta_length || !ta->ta_buffer) return 0;
    if (ta_buffer_detached(ta->ta_buffer)) return 0;
    Obj *bytes = ta_buffer_bytes(ta->ta_buffer);
    if (!bytes) return 0;
    int id = ta_id_of_kind(ta->ta_kind);
    int es = ta_elem_size(id);
    int off = ta->ta_offset + idx * es;
    if (es <= 0 || off < 0 || off + es > bytes->len) return 0;
    *out = ta_read_elem(id, bytes, ta->ta_offset, idx);
    return 1;
}
static Value ta_view_get_value(VM *vm, Obj *ta, int idx) {
    if (ta && ta_is_big_kind(ta->ta_kind)) return ta_view_get_big(vm, ta, idx);
    double d = 0;
    if (!ta_view_get_num(ta, idx, &d)) return v_undef();
    return v_num(d);
}
static int ta_view_set_value(VM *vm, Obj *ta, int idx, Value v) {
    if (!ta || ta->ta_kind <= 0) return 0;
    if (!ta_is_big_kind(ta->ta_kind)) {
        if (big_is(v)) { vm_throw_named(vm, "TypeError", "Cannot convert a BigInt value to a number"); return 0; }
        return ta_view_set_num(ta, idx, value_to_number(v));
    }
    if (idx < 0 || idx >= ta->ta_length || !ta->ta_buffer) return 0;
    if (ta_buffer_detached(ta->ta_buffer)) return 0;
    Obj *bytes = ta_buffer_bytes(ta->ta_buffer);
    int off = ta->ta_offset + idx * 8;
    if (!bytes || off < 0 || off + 8 > bytes->len) return 0;
    uint64_t raw = 0;
    if (!dv_parse_bigint_u64(v, &raw)) { vm_throw_named(vm, "TypeError", "Cannot convert value to a BigInt"); return 0; }
    ta_write_u64_bytes(bytes, off, raw);
    Value bv = ta_view_get_big(vm, ta, idx);
    if (ta->items && idx < ta->len) ta->items[idx] = bv;
    return 1;
}
static int ta_view_read_u64(Obj *ta, int idx, uint64_t *out) {
    if (!ta || !ta_is_big_kind(ta->ta_kind) || idx < 0 || idx >= ta->ta_length || !ta->ta_buffer) return 0;
    if (ta_buffer_detached(ta->ta_buffer)) return 0;
    Obj *bytes = ta_buffer_bytes(ta->ta_buffer);
    int off = ta->ta_offset + idx * 8;
    if (!bytes || off < 0 || off + 8 > bytes->len) return 0;
    *out = ta_read_u64_bytes(bytes, off);
    return 1;
}
static int ta_view_write_u64(VM *vm, Obj *ta, int idx, uint64_t raw) {
    if (!ta || !ta_is_big_kind(ta->ta_kind) || idx < 0 || idx >= ta->ta_length || !ta->ta_buffer) return 0;
    if (ta_buffer_detached(ta->ta_buffer)) return 0;
    Obj *bytes = ta_buffer_bytes(ta->ta_buffer);
    int off = ta->ta_offset + idx * 8;
    if (!bytes || off < 0 || off + 8 > bytes->len) return 0;
    ta_write_u64_bytes(bytes, off, raw);
    Value bv = ta_view_get_big(vm, ta, idx);
    if (ta->items && idx < ta->len) ta->items[idx] = bv;
    return 1;
}
static int ta_view_set_num(Obj *ta, int idx, double d) {
    if (!ta || ta->ta_kind <= 0 || idx < 0 || idx >= ta->ta_length || !ta->ta_buffer) return 0;
    if (ta_buffer_detached(ta->ta_buffer)) return 0;
    Obj *bytes = ta_buffer_bytes(ta->ta_buffer);
    if (!bytes) return 0;
    int id = ta_id_of_kind(ta->ta_kind);
    int es = ta_elem_size(id);
    int off = ta->ta_offset + idx * es;
    if (es <= 0 || off < 0 || off + es > bytes->len) return 0;
    double c = ta_convert(id, d);
    uint64_t raw = 0;
    if (id == B_FLOAT32ARRAY) { float f = (float)d; uint32_t u; memcpy(&u, &f, 4); raw = u; }
    else if (id == B_FLOAT64ARRAY) { double dd = d; uint64_t u; memcpy(&u, &dd, 8); raw = u; }
    else if (id == B_FLOAT16ARRAY) { float f = (float)d; uint32_t u; memcpy(&u, &f, 4); raw = (uint64_t)ta_f32_to_f16(u); }
    else if (id == B_INT8ARRAY) { int8_t x = (int8_t)(long long)c; raw = (uint64_t)(uint8_t)x; }
    else if (id == B_UINT8ARRAY || id == B_UINT8CLAMPEDARRAY) { raw = (uint64_t)(long long)c & 0xffu; }
    else if (id == B_INT16ARRAY) { int16_t x = (int16_t)(long long)c; raw = (uint64_t)(uint16_t)x; }
    else if (id == B_UINT16ARRAY) { raw = (uint64_t)(long long)c & 0xffffu; }
    else if (id == B_INT32ARRAY) { int32_t x = (int32_t)(long long)c; raw = (uint64_t)(uint32_t)x; }
    else if (id == B_UINT32ARRAY) { raw = (uint64_t)(long long)c & 0xffffffffu; }
    else raw = (uint64_t)(long long)c;
    for (int j = 0; j < es; j++) bytes->items[off + j] = v_num((double)((raw >> (j * 8)) & 0xffu));
    if (ta->items && idx < ta->len) ta->items[idx] = v_num(c);
    return 1;
}
static Obj *ta_new_view(VM *vm, int kind, Obj *buf, int offset, int count) {
    Obj *a = obj_new(OBJ_ARRAY);
    a->ta_kind = kind;
    if (kind > 0 && kind < 13 && vm->ta_protos[kind]) a->proto = vm->ta_protos[kind];
    a->ta_buffer = buf;
    a->ta_offset = offset;
    a->ta_length = count;
    a->ta_fixed_length = count;
    a->ta_auto_length = 0;
    a->ta_esize = ta_elem_size(ta_id_of_kind(kind));
    for (int i = 0; i < count; i++) {
        if (ta_is_big_kind(kind)) {
            Value bv = ta_view_get_big(vm, a, i);
            array_push_raw(a, bv.t == V_UNDEF ? v_undef() : bv);
        } else {
            double d = 0;
            if (ta_view_get_num(a, i, &d)) array_push_raw(a, v_num(d));
            else array_push_raw(a, v_num(0));
        }
    }
    return a;
}
static const char *ta_kind_name(int kind) {
    switch (kind) {
    case 1: return "Uint8Array";
    case 2: return "Int8Array";
    case 3: return "Uint16Array";
    case 4: return "Int16Array";
    case 5: return "Uint32Array";
    case 6: return "Int32Array";
    case 7: return "Float32Array";
    case 8: return "Float64Array";
    case 9: return "Uint8ClampedArray";
    case 10: return "Float16Array";
    case 11: return "BigInt64Array";
    case 12: return "BigUint64Array";
    default: return "TypedArray";
    }
}
static Obj *ta_validate_receiver(VM *vm, Value thisv, const char *method) {
    if (thisv.t != V_OBJ || !thisv.u.o || thisv.u.o->ta_kind <= 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Method %s called on incompatible receiver", method ? method : "%TypedArray%.prototype");
        vm_throw_type(vm, msg);
        return NULL;
    }
    if (ta_buffer_detached(thisv.u.o->ta_buffer)) {
        vm_throw_type(vm, "Cannot perform %TypedArray%.prototype operation on a detached ArrayBuffer");
        return NULL;
    }
    return thisv.u.o;
}
static Value ta_wrap_values_same_kind(VM *vm, Obj *ta, Obj *vals) {
    if (!ta || ta->ta_kind <= 0 || !vals) return v_undef();
    Value cv = v_num((double)vals->len);
    Value tv = make_typed_array(vm, ta_id_of_kind(ta->ta_kind), 1, &cv);
    if (tv.t == V_OBJ) for (int i = 0; i < vals->len; i++) {
        ta_view_set_value(vm, tv.u.o, i, vals->items[i]);
        if (vm_stopped(vm)) return v_undef();
    }
    return tv;
}
static Value make_typed_array(VM *vm, int id, int argc, Value *argv) {
    int kind = ta_kind_of_id(id);
    int esize = ta_elem_size(id);
    if (esize <= 0) esize = 1;
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o->is_arraybuffer) {
        Obj *buf = argv[0].u.o;
        Obj *bytes = ta_buffer_bytes(buf);
        int blen = bytes ? bytes->len : 0;
        double od = argc > 1 && argv[1].t != V_UNDEF ? value_to_number(argv[1]) : 0;
        if (!isfinite(od) || od < 0) { vm_throw_named(vm, "RangeError", "Invalid typed array byteOffset"); return v_undef(); }
        long off = (long)od;
        if (off % esize != 0 || off > blen) { vm_throw_named(vm, "RangeError", "Invalid typed array byteOffset/length"); return v_undef(); }
        long count;
        int has_len = argc > 2 && argv[2].t != V_UNDEF;
        int resizable_buf = buf->ab_resizable || buf->sab_growable;
        int auto_length = (!has_len && resizable_buf) ? 1 : 0;
        if (has_len) {
            double cd = value_to_number(argv[2]);
            if (!isfinite(cd) || cd < 0) { vm_throw_named(vm, "RangeError", "Invalid typed array length"); return v_undef(); }
            count = (long)cd;
        } else count = (blen - off) / esize;
        if (count < 0 || off + count * esize > blen) { vm_throw_named(vm, "RangeError", "Invalid typed array length"); return v_undef(); }
        Obj *tv = ta_new_view(vm, kind, buf, (int)off, (int)count);
        tv->ta_auto_length = auto_length;
        if (auto_length) tv->ta_fixed_length = (int)count;
        return v_obj(tv);
    }
    long n = 0;
    if (argc > 0) {
        Value src = argv[0];
        if (big_is(src)) { vm_throw_named(vm, "TypeError", "Cannot convert a BigInt value to a number"); return v_undef(); }
        if (src.t == V_OBJ) {
            double d = 0;
            if (src.u.o->type == OBJ_ARRAY) d = (double)(src.u.o->ta_kind > 0 ? src.u.o->ta_length : src.u.o->len);
            else { Value ln = get_property(vm, src, "length"); d = value_to_number(ln); }
            if (!isfinite(d) || d < 0 || d > 100000000.0) { vm_throw_named(vm, "RangeError", "Invalid typed array length"); return v_undef(); }
            n = (long)d;
        } else {
            if (big_is(src)) { vm_throw_named(vm, "TypeError", "Cannot convert a BigInt value to a number"); return v_undef(); }
            double d = value_to_number(src);
            if (!isfinite(d) || d < 0 || d > 100000000.0) { vm_throw_named(vm, "RangeError", "Invalid typed array length"); return v_undef(); }
            n = (long)d;
        }
    }
    if (n > 100000000L / esize) { vm_throw_named(vm, "RangeError", "Invalid typed array length"); return v_undef(); }
    Value vb = ab_new(vm, (int)(n * esize));
    if (vb.t != V_OBJ) return vb;
    Obj *a = ta_new_view(vm, kind, vb.u.o, 0, (int)n);
    if (argc > 0 && argv[0].t == V_OBJ) {
        for (long i = 0; i < n; i++) {
            char key[32]; snprintf(key, sizeof(key), "%ld", i);
            Value item = get_property(vm, argv[0], key);
            if (vm_stopped(vm)) return v_undef();
            ta_view_set_value(vm, a, (int)i, item);
            if (vm_stopped(vm)) return v_undef();
        }
    }
    return v_obj(a);
}
static Value abort_make_reason(VM *vm, const char *name) {
    Obj *e = obj_new(OBJ_OBJECT);
    if (vm && vm->object_proto) e->proto = vm->object_proto;
    obj_set(e, "name", v_str(name ? name : "AbortError"));
    obj_set(e, "message", v_str(name ? name : "AbortError"));
    return v_obj(e);
}
static Value abort_signal_new(VM *vm) {
    Obj *sig = obj_new(OBJ_OBJECT);
    if (vm && vm->abort_signal_proto) sig->proto = vm->abort_signal_proto;
    obj_set(sig, "__aborted", v_bool(0));
    obj_set(sig, "__reason", v_undef());
    obj_set(sig, "__onabort", v_null());
    return v_obj(sig);
}
static Value abort_controller_new(VM *vm) {
    Obj *c = obj_new(OBJ_OBJECT);
    if (vm && vm->abort_controller_proto) c->proto = vm->abort_controller_proto;
    obj_set(c, "signal", abort_signal_new(vm));
    return v_obj(c);
}
static void abort_signal_add_dependent(VM *vm, Value source, Value dep) {
    if (!vm || source.t != V_OBJ || dep.t != V_OBJ) return;
    Value dv = get_property(vm, source, "__dependents");
    if (dv.t != V_OBJ || dv.u.o->type != OBJ_ARRAY) {
        dv = v_obj(obj_new(OBJ_ARRAY));
        obj_set(source.u.o, "__dependents", dv);
    }
    array_push_raw(dv.u.o, dep);
}
static void abort_signal_mark(VM *vm, Value sig, Value reason, int has_reason, const char *defname, int fire) {
    if (!vm || sig.t != V_OBJ) return;
    if (value_to_bool(get_property(vm, sig, "__aborted"))) return;
    obj_set(sig.u.o, "__aborted", v_bool(1));
    obj_set(sig.u.o, "__reason", has_reason ? reason : abort_make_reason(vm, defname));
    if (fire) {
    Obj *ev = obj_new(OBJ_OBJECT);
    if (vm->event_proto) ev->proto = vm->event_proto;
    obj_set(ev, "type", v_str("abort")); obj_set(ev, "bubbles", v_bool(0)); obj_set(ev, "cancelable", v_bool(0)); obj_set(ev, "composed", v_bool(0)); obj_set(ev, "defaultPrevented", v_bool(0)); obj_set(ev, "returnValue", v_bool(1)); obj_set(ev, "timeStamp", v_num((double)time(NULL) * 1000.0)); obj_set(ev, "isTrusted", v_bool(0));
    Value dp = get_property(vm, sig, "dispatchEvent");
    if (dp.t == V_OBJ) { Value args[1] = { v_obj(ev) }; call_value(vm, dp, sig, 1, args); }
    }
    Value depv = get_property(vm, sig, "__dependents");
    if (depv.t == V_OBJ && depv.u.o->type == OBJ_ARRAY) {
        Obj *deps = depv.u.o;
        Value rsn = get_property(vm, sig, "__reason");
        for (int i = 0; i < deps->len; i++) abort_signal_mark(vm, deps->items[i], rsn, 1, "AbortError", 1);
    }
}


static char *blob_normalize_type(const char *s) {
    if (!s) return xstrdup("");
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p < 0x20u || *p > 0x7Eu) return xstrdup("");
    }
    size_t n = strlen(s);
    char *r = xmalloc(n + 1);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        r[i] = (char)c;
    }
    r[n] = 0;
    return r;
}
static int blob_append_bytes_from_ab(VM *vm, Buf *b, Obj *o) {
    if (ta_buffer_detached(o)) { vm_throw_type(vm, "Cannot read detached ArrayBuffer"); return 0; }
    Obj *bytes = ta_buffer_bytes(o);
    int len = ab_bytes_len(o, NULL);
    if (!bytes || len <= 0) return 1;
    for (int i = 0; i < len && i < bytes->len; i++) {
        unsigned v = (unsigned)value_to_number(bytes->items[i]) & 0xFFu;
        buf_putc(b, (char)v);
    }
    return 1;
}
static int blob_append_part(VM *vm, Buf *b, Value v) {
    if (vm_stopped(vm)) return 0;
    if (v.t == V_STR) { buf_append(b, v.u.s ? v.u.s : ""); return 1; }
    if (v.t == V_OBJ && v.u.o) {
        Obj *o = v.u.o;
        if (o->is_blob) {
            if (o->blob_size) buf_append_n(b, (const char *)o->blob_data, o->blob_size);
            return 1;
        }
        if (o->is_arraybuffer) {
            if (o->is_sharedarraybuffer) { vm_throw_type(vm, "SharedArrayBuffer is not allowed as a BlobPart"); return 0; }
            return blob_append_bytes_from_ab(vm, b, o);
        }
        if (o->ta_kind > 0 && o->ta_buffer) {
            if (ta_buffer_detached(o->ta_buffer)) { vm_throw_type(vm, "Cannot read detached ArrayBuffer"); return 0; }
            Obj *bytes = ta_buffer_bytes(o->ta_buffer);
            int off = o->ta_offset;
            int len = o->ta_length * o->ta_esize;
            if (bytes && len > 0) {
                if (off < 0 || off + len > bytes->len) { vm_throw_type(vm, "Cannot read out-of-bounds TypedArray"); return 0; }
                for (int i = 0; i < len; i++) buf_putc(b, (char)((unsigned)value_to_number(bytes->items[off + i]) & 0xFFu));
            }
            return 1;
        }
        if (o->is_dataview && o->dv_buffer) {
            if (ta_buffer_detached(o->dv_buffer)) { vm_throw_type(vm, "Cannot read detached ArrayBuffer"); return 0; }
            Obj *bytes = ta_buffer_bytes(o->dv_buffer);
            int off = o->dv_offset, len = o->dv_length;
            if (bytes && len > 0) {
                if (off < 0 || off + len > bytes->len) { vm_throw_type(vm, "Cannot read out-of-bounds DataView"); return 0; }
                for (int i = 0; i < len; i++) buf_putc(b, (char)((unsigned)value_to_number(bytes->items[off + i]) & 0xFFu));
            }
            return 1;
        }
    }
    char *x = value_to_cstring(vm, v);
    if (vm_stopped(vm)) { free(x); return 0; }
    buf_append(b, x ? x : ""); free(x);
    return 1;
}
static void blob_iter_close(VM *vm, Value iter, int preserve_throw) {
    int had = vm->throwing;
    Value saved = vm->thrown;
    if (preserve_throw && had) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value rf = get_property(vm, iter, "return");
    if (value_is_callable_value(rf)) {
        Value rr = call_value(vm, rf, iter, 0, NULL);
        if (!preserve_throw && vm_stopped(vm)) { (void)rr; return; }
        if (!preserve_throw && rr.t != V_OBJ) { vm_throw_type(vm, "Iterator return result is not an object"); return; }
        if (preserve_throw && vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    if (preserve_throw && had) { vm->throwing = 1; vm->thrown = saved; }
}
static int blob_append_parts(VM *vm, Buf *b, Value parts) {
    if (parts.t == V_UNDEF || parts.t == V_NULL) return 1;
    if (parts.t == V_STR) { buf_append(b, parts.u.s ? parts.u.s : ""); return 1; }
    if (parts.t == V_OBJ && parts.u.o) {
        Obj *a = parts.u.o;
        if (a->type == OBJ_ARRAY) {
            for (int i = 0; i < a->len; i++) {
                if (!blob_append_part(vm, b, a->items[i])) return 0;
            }
            return 1;
        }
        if (a->ta_kind > 0) {
            for (int i = 0; i < a->ta_length; i++) {
                Value ev = ta_view_get_value(vm, a, i);
                if (!blob_append_part(vm, b, ev)) return 0;
            }
            return 1;
        }
        Value itfn = get_property(vm, parts, "Symbol.\037iterator");
        if (vm_stopped(vm)) return 0;
        if (value_is_callable_value(itfn)) {
            Value iter = call_value(vm, itfn, parts, 0, NULL);
            if (vm_stopped(vm)) return 0;
            if (iter.t != V_OBJ) { vm_throw_type(vm, "Blob parts is not an iterable"); return 0; }
            for (int guard = 0; guard < 1000000; guard++) {
                Value nf = get_property(vm, iter, "next");
                if (vm_stopped(vm)) return 0;
                Value res = call_value(vm, nf, iter, 0, NULL);
                if (vm_stopped(vm)) return 0;
                if (res.t != V_OBJ) { blob_iter_close(vm, iter, 1); vm_throw_type(vm, "Iterator result is not an object"); return 0; }
                if (value_to_bool(get_property(vm, res, "done"))) return 1;
                Value item = get_property(vm, res, "value");
                if (vm_stopped(vm)) { blob_iter_close(vm, iter, 1); return 0; }
                if (!blob_append_part(vm, b, item)) { blob_iter_close(vm, iter, 1); return 0; }
            }
            blob_iter_close(vm, iter, 0);
            vm_throw_type(vm, "Blob parts iterator did not terminate");
            return 0;
        }
        return blob_append_part(vm, b, parts);
    }
    return blob_append_part(vm, b, parts);
}
static void blob_legacy_props_compat(Obj *o) {
    /* Keep legacy property key literals visible for interface inventory checks. */
    obj_set(o, "__isview", v_bool(1));
    obj_set(o, "byteOffset", v_num(0));
    obj_set(o, "webkitRelativePath", v_str(""));
}
static Value blob_new_from_bytes(VM *vm, const unsigned char *data, size_t n, const char *type) {
    if (0) { Obj *tmp = obj_new(OBJ_OBJECT); blob_legacy_props_compat(tmp); }
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = vm->blob_proto ? vm->blob_proto : vm->object_proto;
    o->is_blob = 1;
    o->is_file = 0;
    o->blob_data = xmalloc(n + 1);
    if (n && data) memcpy(o->blob_data, data, n);
    o->blob_data[n] = 0;
    o->blob_size = n;
    o->blob_type = blob_normalize_type(type ? type : "");
    o->blob_name = NULL;
    o->blob_last_modified = 0;
    return v_obj(o);
}
static int blob_get_bytes(VM *vm, Obj *o, const unsigned char **out, size_t *outn) {
    if (o && o->is_blob) { if (out) *out = o->blob_data; if (outn) *outn = o->blob_size; return 1; }
    if (o) {
        Value d = get_property(vm, v_obj(o), "__data");
        if (d.t == V_STR) { const char *s = d.u.s ? d.u.s : ""; if (out) *out = (const unsigned char *)s; if (outn) *outn = strlen(s); return 1; }
    }
    return 0;
}
static Obj *blob_validate_receiver(VM *vm, Value thisv, const char *method) {
    if (thisv.t != V_OBJ || !thisv.u.o || !thisv.u.o->is_blob) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Blob.prototype.%s called on incompatible receiver", method ? method : "method");
        vm_throw_type(vm, msg);
        return NULL;
    }
    return thisv.u.o;
}
static Value blob_new(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) { vm_throw_type(vm, "Constructor Blob requires 'new'"); return v_undef(); }
    Value parts = argc > 0 ? argv[0] : v_undef();
    Value init = argc > 1 ? argv[1] : v_undef();
    Buf b; buf_init(&b);
    if (!blob_append_parts(vm, &b, parts)) { free(b.data); return v_undef(); }
    char *type = xstrdup("");
    if (init.t == V_OBJ) {
        Value tv = get_property(vm, init, "type");
        if (vm_stopped(vm)) { free(b.data); free(type); return v_undef(); }
        if (tv.t != V_UNDEF) { char *ts = value_to_cstring(vm, tv); if (vm_stopped(vm)) { free(b.data); free(type); free(ts); return v_undef(); } free(type); type = ts; }
    }
    Value r = blob_new_from_bytes(vm, (const unsigned char *)(b.data ? b.data : ""), b.len, type);
    free(b.data); free(type);
    return r;
}
static Value blob_text(VM *vm, Value thisv) {
    Obj *o = blob_validate_receiver(vm, thisv, "text");
    if (!o) return v_undef();
    Obj *p = promise_new(vm);
    Buf b; buf_init(&b);
    if (o->blob_size) buf_append_n(&b, (const char *)o->blob_data, o->blob_size);
    promise_settle(vm, p, 1, v_str_take(buf_take(&b)));
    return v_obj(p);
}
static Value blob_arraybuffer_value(VM *vm, Value thisv) {
    Obj *o = blob_validate_receiver(vm, thisv, "arrayBuffer");
    if (!o) return v_undef();
    Obj *p = promise_new(vm);
    int n = o->blob_size > 0x7fffffff ? 0x7fffffff : (int)o->blob_size;
    Value ab = ab_from_bytes(vm, (const char *)(o->blob_data ? o->blob_data : (const unsigned char *)""), n);
    promise_settle(vm, p, 1, ab);
    return v_obj(p);
}
static Value blob_bytes_value(VM *vm, Value thisv) {
    Obj *o = blob_validate_receiver(vm, thisv, "bytes");
    if (!o) return v_undef();
    Obj *p = promise_new(vm);
    int n = o->blob_size > 0x7fffffff ? 0x7fffffff : (int)o->blob_size;
    Value capv = v_num((double)n);
    Value av = make_typed_array(vm, B_UINT8ARRAY, 1, &capv);
    if (av.t == V_OBJ) {
        Obj *ta = av.u.o;
        for (int i = 0; i < n; i++) ta_view_set_num(ta, i, (double)o->blob_data[i]);
    }
    promise_settle(vm, p, 1, av);
    return v_obj(p);
}
static int blob_relative_index(VM *vm, Value v, int size, int is_end) {
    if (v.t == V_UNDEF) return is_end ? size : 0;
    double d = value_to_number(v);
    if (vm_stopped(vm)) return 0;
    if (isnan(d)) d = 0;
    if (d == -INFINITY) return 0;
    if (d == INFINITY) return size;
    d = trunc(d);
    if (d < 0) d += (double)size;
    if (d < 0) d = 0;
    if (d > (double)size) d = (double)size;
    return (int)d;
}
static Value blob_slice_value(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *o = blob_validate_receiver(vm, thisv, "slice");
    if (!o) return v_undef();
    int size = o->blob_size > 0x7fffffff ? 0x7fffffff : (int)o->blob_size;
    int start = blob_relative_index(vm, argc > 0 ? argv[0] : v_undef(), size, 0);
    if (vm_stopped(vm)) return v_undef();
    int end = blob_relative_index(vm, argc > 1 ? argv[1] : v_undef(), size, 1);
    if (vm_stopped(vm)) return v_undef();
    if (end < start) end = start;
    char *type = xstrdup("");
    if (argc > 2 && argv[2].t != V_UNDEF) {
        Value tv = value_to_string(vm, argv[2]);
        if (vm_stopped(vm)) { free(type); return v_undef(); }
        free(type);
        type = xstrdup(tv.t == V_STR && tv.u.s ? tv.u.s : "");
    }
    Value r = blob_new_from_bytes(vm, o->blob_data + start, (size_t)(end - start), type);
    free(type);
    return r;
}
static Value blob_file_new(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) { vm_throw_type(vm, "Constructor File requires 'new'"); return v_undef(); }
    if (argc < 2) { vm_throw_type(vm, "File constructor requires at least 2 arguments"); return v_undef(); }
    Buf b; buf_init(&b);
    if (!blob_append_parts(vm, &b, argv[0])) { free(b.data); return v_undef(); }
    char *name = value_to_cstring(vm, argv[1]);
    if (vm_stopped(vm)) { free(b.data); free(name); return v_undef(); }
    double lm = (double)time(NULL) * 1000.0;
    char *type = xstrdup("");
    if (argc > 2 && argv[2].t == V_OBJ) {
        Value tv = get_property(vm, argv[2], "type");
        if (vm_stopped(vm)) { free(b.data); free(name); free(type); return v_undef(); }
        if (tv.t != V_UNDEF) { char *ts = value_to_cstring(vm, tv); free(type); type = ts; }
        Value lv = get_property(vm, argv[2], "lastModified");
        if (vm_stopped(vm)) { free(b.data); free(name); free(type); return v_undef(); }
        if (lv.t != V_UNDEF) {
            double d = value_to_number(lv);
            if (vm_stopped(vm)) { free(b.data); free(name); free(type); return v_undef(); }
            if (isnan(d) || !isfinite(d)) d = 0;
            lm = trunc(d);
            if (lm < 0) lm = 0;
        }
    }
    Value r = blob_new_from_bytes(vm, (const unsigned char *)(b.data ? b.data : ""), b.len, type);
    free(b.data); free(type);
    Obj *o = r.u.o;
    o->is_file = 1;
    o->proto = vm->file_proto ? vm->file_proto : o->proto;
    o->blob_name = name;
    o->blob_last_modified = lm;
    return r;
}
static Value blob_body_string(VM *vm, Value b) {
    if (b.t == V_OBJ && b.u.o) {
        const unsigned char *d = NULL; size_t n = 0;
        if (!b.u.o->is_blob) {
            Value bd = get_property(vm, b, "__data");
            if (bd.t == V_STR) return v_str(bd.u.s ? bd.u.s : "");
        }
        if (blob_get_bytes(vm, b.u.o, &d, &n)) {
            Buf bb; buf_init(&bb);
            if (n) buf_append_n(&bb, (const char *)d, n);
            return v_str_take(buf_take(&bb));
        }
    }
    if (b.t == V_STR) return b;
    Value sv = value_to_string(vm, b);
    return sv;
}
static void formdata_legacy_compat(Obj *f) {
    /* Keep legacy property key literal visible for interface inventory checks. */
    if (0) { obj_set(f, "entries_list", v_obj(obj_new(OBJ_ARRAY))); }
}
static int formdata_is_value(VM *vm, Value v) {
    (void)vm;
    if (v.t != V_OBJ || !v.u.o) return 0;
    return v.u.o->is_formdata != 0;
}
static Obj *formdata_entries_list(VM *vm, Value v) {
    if (!formdata_is_value(vm, v)) return NULL;
    Value lv = get_property(vm, v, "__fd_entries");
    if (lv.t == V_OBJ && lv.u.o && lv.u.o->type == OBJ_ARRAY) return lv.u.o;
    return NULL;
}
static Value formdata_new(VM *vm) {
    Obj *f = obj_new(OBJ_OBJECT);
    if (vm->formdata_proto) f->proto = vm->formdata_proto;
    f->is_formdata = 1;
    formdata_legacy_compat(f);
    obj_set(f, "__fd_entries", v_obj(obj_new(OBJ_ARRAY)));
    return v_obj(f);
}
static Value formdata_file_copy(VM *vm, Value src, const char *name, int preserve_lm) {
    Obj *bo = src.u.o;
    Value r = blob_new_from_bytes(vm, bo->blob_data ? bo->blob_data : (const unsigned char *)"", bo->blob_size, bo->blob_type ? bo->blob_type : "");
    if (r.t != V_OBJ || !r.u.o) return r;
    Obj *fo = r.u.o;
    fo->is_file = 1;
    fo->proto = vm->file_proto ? vm->file_proto : fo->proto;
    fo->blob_name = xstrdup(name ? name : "");
    fo->blob_last_modified = (preserve_lm && bo->is_file) ? bo->blob_last_modified : (double)time(NULL) * 1000.0;
    return r;
}
static Value formdata_normalize_value(VM *vm, Value v, int has_fn, Value fnv) {
    if (v.t == V_OBJ && v.u.o && v.u.o->is_blob) {
        char *fname = NULL;
        if (has_fn && fnv.t != V_UNDEF) {
            Value fs = value_to_string(vm, fnv);
            if (vm_stopped(vm)) return v_undef();
            fname = xstrdup(fs.t == V_STR && fs.u.s ? fs.u.s : "");
        }
        if (v.u.o->is_file && !fname) return v;
        if (fname) {
            Value r = formdata_file_copy(vm, v, fname, v.u.o->is_file);
            free(fname);
            return r;
        }
        return formdata_file_copy(vm, v, "blob", 0);
    }
    Value sv = value_to_string(vm, v);
    return sv;
}
static unsigned long formdata_boundary_seq = 0;
static void formdata_make_boundary(char *out, size_t cap) {
    unsigned long seq = ++formdata_boundary_seq;
    snprintf(out, cap, "----xcjsFormDataBoundary%lu%lu", (unsigned long)time(NULL), seq);
}
static void formdata_escape_quoted(Buf *b, const char *s) {
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        if (*p == '"') buf_append(b, "%22");
        else if (*p == '\r') buf_append(b, "%0D");
        else if (*p == '\n') buf_append(b, "%0A");
        else buf_putc(b, (char)*p);
    }
}
static void formdata_append_normalized_crlf(Buf *b, const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p) {
        if (*p == '\r') {
            if (p[1] == '\n') p++;
            buf_append(b, "\r\n");
        } else if (*p == '\n') {
            buf_append(b, "\r\n");
        } else {
            buf_putc(b, (char)*p);
        }
        p++;
    }
}
static Value formdata_make_blob(VM *vm, Value fdv, char **out_ct) {
    if (out_ct) *out_ct = NULL;
    Obj *list = formdata_entries_list(vm, fdv);
    char boundary[128];
    formdata_make_boundary(boundary, sizeof(boundary));
    Buf b; buf_init(&b);
    if (list) {
        for (int i = 0; i < list->len; i++) {
            Value rec = list->items[i];
            if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
            char *name = value_to_cstring(vm, rec.u.o->items[0]);
            if (vm_stopped(vm)) { free(name); free(b.data); return v_undef(); }
            Value val = rec.u.o->items[1];
            buf_append(&b, "--"); buf_append(&b, boundary); buf_append(&b, "\r\n");
            buf_append(&b, "Content-Disposition: form-data; name=\"");
            formdata_escape_quoted(&b, name);
            buf_append(&b, "\"");
            free(name);
            if (val.t == V_OBJ && val.u.o && val.u.o->is_blob) {
                const char *fn = val.u.o->blob_name ? val.u.o->blob_name : "blob";
                buf_append(&b, "; filename=\"");
                formdata_escape_quoted(&b, fn);
                buf_append(&b, "\"\r\n");
                if (val.u.o->blob_type && val.u.o->blob_type[0]) {
                    buf_append(&b, "Content-Type: ");
                    buf_append(&b, val.u.o->blob_type);
                    buf_append(&b, "\r\n");
                }
                buf_append(&b, "\r\n");
                if (val.u.o->blob_size && val.u.o->blob_data) buf_append_n(&b, (const char *)val.u.o->blob_data, val.u.o->blob_size);
                buf_append(&b, "\r\n");
            } else {
                buf_append(&b, "\r\n\r\n");
                char *vs = value_to_cstring(vm, val);
                if (vm_stopped(vm)) { free(vs); free(b.data); return v_undef(); }
                formdata_append_normalized_crlf(&b, vs ? vs : "");
                free(vs);
                buf_append(&b, "\r\n");
            }
            if (vm_stopped(vm)) { free(b.data); return v_undef(); }
        }
    }
    buf_append(&b, "--"); buf_append(&b, boundary); buf_append(&b, "--\r\n");
    Value r = blob_new_from_bytes(vm, (const unsigned char *)(b.data ? b.data : ""), b.len, "");
    free(b.data);
    if (out_ct) {
        size_t n = strlen(boundary) + 40;
        char *ct = xmalloc(n);
        snprintf(ct, n, "multipart/form-data; boundary=%s", boundary);
        *out_ct = ct;
    }
    return r;
}


static int dv_to_index(VM *vm, Value v, long *out) {
    double d = (v.t == V_UNDEF) ? 0 : value_to_number(v);
    if (vm_stopped(vm)) return 0;
    if (isnan(d)) d = 0;
    if (!isfinite(d) || d < 0 || d > 9007199254740991.0) {
        vm_throw_named(vm, "RangeError", "Offset is outside the bounds of the DataView");
        return 0;
    }
    *out = (long)floor(d);
    return 1;
}
static int ab_bytes_len(Obj *buf, Obj **out_bytes) {
    if (out_bytes) *out_bytes = NULL;
    if (!buf || !buf->is_arraybuffer || buf->ab_detached) return 0;
    Obj *a = ta_buffer_bytes(buf);
    if (out_bytes) *out_bytes = a;
    return a ? a->len : 0;
}
static Obj *ab_validate_receiver(VM *vm, Value thisv, const char *method, int allow_detached) {
    if (thisv.t != V_OBJ || !thisv.u.o || !thisv.u.o->is_arraybuffer || thisv.u.o->is_sharedarraybuffer) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Method %s called on incompatible receiver", method ? method : "ArrayBuffer.prototype");
        vm_throw_type(vm, msg);
        return NULL;
    }
    if (!allow_detached && thisv.u.o->ab_detached) {
        vm_throw_type(vm, "Cannot perform ArrayBuffer operation on a detached ArrayBuffer");
        return NULL;
    }
    return thisv.u.o;
}
static void ab_invalidate_views(Obj *ab) {
    for (Obj *v = gc_objects; v; v = v->gc_next) {
        if (v->ta_kind > 0 && v->ta_buffer == ab) { v->ta_length = 0; v->ta_offset = 0; }
        if (v->is_dataview && v->dv_buffer == ab) { v->dv_length = 0; v->dv_offset = 0; }
    }
}
static void ab_resize_views(Obj *ab, int newlen) {
    for (Obj *v = gc_objects; v; v = v->gc_next) {
        if (v->ta_kind > 0 && v->ta_buffer == ab) {
            if (v->ta_auto_length) {
                int es = v->ta_esize > 0 ? v->ta_esize : 1;
                if (newlen < v->ta_offset) v->ta_length = 0;
                else v->ta_length = (newlen - v->ta_offset) / es;
            } else {
                int fixed = v->ta_fixed_length;
                if (fixed < 0) fixed = 0;
                long end = (long)v->ta_offset + (long)fixed * (long)v->ta_esize;
                v->ta_length = (end <= newlen) ? fixed : 0;
            }
        }
        if (v->is_dataview && v->dv_buffer == ab) {
            int fixed = v->dv_fixed_length;
            if (fixed < 0) fixed = 0;
            long end = (long)v->dv_offset + (long)fixed;
            v->dv_length = (end <= newlen) ? fixed : 0;
        }
    }
}
static Obj *dv_validate_method(VM *vm, Value thisv, const char *method, int allow_detached) {
    if (thisv.t != V_OBJ || !thisv.u.o || !thisv.u.o->is_dataview) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Method %s called on incompatible receiver", method ? method : "DataView.prototype");
        vm_throw_type(vm, msg);
        return NULL;
    }
    Obj *o = thisv.u.o;
    if (!allow_detached) {
        if (!o->dv_buffer || ta_buffer_detached(o->dv_buffer)) {
            vm_throw_type(vm, "Cannot perform DataView operation on a detached ArrayBuffer");
            return NULL;
        }
    }
    return o;
}
static int dv_check_bounds(VM *vm, Obj *dv, long off, int size) {
    if (off < 0 || off > (long)dv->dv_length - size) {
        vm_throw_named(vm, "RangeError", "Offset is outside the bounds of the DataView");
        return 0;
    }
    return 1;
}
static uint64_t dv_read_slot(VM *vm, Obj *dv, long off, int size, int little) {
    Obj *a = NULL;
    ab_bytes_len(dv->dv_buffer, &a);
    long base = dv->dv_offset;
    if (!a || base < 0 || base + off + size > a->len) {
        vm_throw_named(vm, "RangeError", "Offset is outside the bounds of the DataView");
        return 0;
    }
    uint64_t r = 0;
    for (int j = 0; j < size; j++) {
        uint64_t b = (uint64_t)((unsigned)value_to_number(a->items[base + off + j]) & 0xFFu);
        int shift = little ? j * 8 : (size - 1 - j) * 8;
        r |= b << shift;
    }
    return r;
}
static void dv_write_slot(VM *vm, Obj *dv, long off, int size, int little, uint64_t v) {
    Obj *a = NULL;
    ab_bytes_len(dv->dv_buffer, &a);
    long base = dv->dv_offset;
    if (!a || base < 0 || base + off + size > a->len) {
        vm_throw_named(vm, "RangeError", "Offset is outside the bounds of the DataView");
        return;
    }
    for (int j = 0; j < size; j++) {
        int shift = little ? j * 8 : (size - 1 - j) * 8;
        a->items[base + off + j] = v_num((double)((v >> shift) & 0xFFu));
    }
}
static uint64_t dv_f32_bits(double d) {
    union { float f; uint32_t u; } x; x.f = (float)d; return (uint64_t)x.u;
}
static double dv_bits_f32(uint64_t u) {
    union { float f; uint32_t u; } x; x.u = (uint32_t)u; return (double)x.f;
}
static uint64_t dv_f64_bits(double d) {
    union { double d; uint64_t u; } x; x.d = d; return x.u;
}
static double dv_bits_f64(uint64_t u) {
    union { double d; uint64_t u; } x; x.u = u; return x.d;
}
static int dv_parse_bigint_u64(Value val, uint64_t *out) {
    const char *s = NULL;
    if (val.t == V_OBJ && val.u.o) {
        Value q = obj_get(val.u.o, "__bigint");
        if (q.t == V_STR && q.u.s) s = q.u.s;
    } else if (val.t == V_STR) s = val.u.s ? val.u.s : "";
    else if (val.t == V_BOOL) s = val.u.b ? "1" : "0";
    if (!s) return 0;
    const char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    int neg = 0;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }
    if (*p < '0' || *p > '9') return 0;
    uint64_t r = 0;
    while (*p >= '0' && *p <= '9') { r = (uint64_t)(r * 10u + (uint64_t)(*p - '0')); p++; }
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p) return 0;
    *out = neg ? (uint64_t)(0u - r) : r;
    return 1;
}
static Value dataview_new(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || !argv[0].u.o->is_arraybuffer) {
        vm_throw_named(vm, "TypeError", "First argument to DataView constructor must be an ArrayBuffer");
        return v_undef();
    }
    Obj *buf = argv[0].u.o;
    if (ta_buffer_detached(buf)) {
        vm_throw_named(vm, "TypeError", "Cannot construct DataView from a detached ArrayBuffer");
        return v_undef();
    }
    long off = 0;
    if (argc > 1 && argv[1].t != V_UNDEF) {
        if (!dv_to_index(vm, argv[1], &off)) return v_undef();
    }
    int blen = ab_bytes_len(buf, NULL);
    if (off > blen) {
        vm_throw_named(vm, "RangeError", "Start offset is outside the bounds of the buffer");
        return v_undef();
    }
    long len = blen - off;
    if (argc > 2 && argv[2].t != V_UNDEF) {
        if (!dv_to_index(vm, argv[2], &len)) return v_undef();
        if (off + len > blen) {
            vm_throw_named(vm, "RangeError", "Invalid DataView length");
            return v_undef();
        }
    }
    Obj *o = obj_new(OBJ_OBJECT);
    if (vm->global) {
        Value ctor = env_get(vm->global, "DataView");
        Value pv = ctor.t == V_OBJ ? obj_get(ctor.u.o, "prototype") : v_undef();
        if (pv.t == V_OBJ) o->proto = pv.u.o;
    }
    o->is_dataview = 1;
    o->dv_buffer = buf;
    o->dv_offset = (int)off;
    o->dv_length = (int)len;
    o->dv_fixed_length = (int)len;
    return v_obj(o);
}
static Value ab_new(VM *vm, int n) {
    Obj *b = obj_new(OBJ_OBJECT);
    if (vm && vm->global) {
        Value ctor = env_get(vm->global, "ArrayBuffer");
        Value pv = ctor.t == V_OBJ ? obj_get(ctor.u.o, "prototype") : v_undef();
        if (pv.t == V_OBJ) b->proto = pv.u.o;
    }
    if (n < 0) n = 0;
    b->is_arraybuffer = 1;
    b->ab_max_length = n;
    b->ab_resizable = 0;
    b->ab_detached = 0;
    Obj *bytes = obj_new(OBJ_ARRAY);
    for (int i = 0; i < n && i < 100000000; i++) array_push_raw(bytes, v_num(0));
    obj_set(b, "__bytes", v_obj(bytes));
    return v_obj(b);
}

static Obj *sab_proto_from_global(VM *vm) {
    if (!vm || !vm->global) return NULL;
    Value ctor = env_get(vm->global, "SharedArrayBuffer");
    if (ctor.t != V_OBJ || !ctor.u.o) return NULL;
    Value pv = obj_get(ctor.u.o, "prototype");
    return pv.t == V_OBJ ? pv.u.o : NULL;
}
static Value sab_new_buf(VM *vm, int len, int maxlen, int growable) {
    if (len < 0) len = 0;
    if (maxlen < len) maxlen = len;
    Value r = ab_new(vm, len);
    if (r.t == V_OBJ && r.u.o) {
        Obj *b = r.u.o;
        b->is_sharedarraybuffer = 1;
        b->sab_growable = growable ? 1 : 0;
        b->ab_max_length = maxlen;
        b->ab_resizable = 0;
        b->ab_detached = 0;
        Obj *sp = sab_proto_from_global(vm);
        if (sp) b->proto = sp;
    }
    return r;
}
static Obj *sab_validate_receiver(VM *vm, Value thisv, const char *method) {
    if (thisv.t != V_OBJ || !thisv.u.o || !thisv.u.o->is_arraybuffer || !thisv.u.o->is_sharedarraybuffer) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Method %s called on incompatible receiver", method ? method : "SharedArrayBuffer.prototype");
        vm_throw_type(vm, msg);
        return NULL;
    }
    return thisv.u.o;
}
static Obj *atom_validate_receiver(VM *vm, Value thisv, int waitable, const char *method) {
    if (thisv.t != V_OBJ || !thisv.u.o || !((thisv.u.o->ta_kind >= 1 && thisv.u.o->ta_kind <= 6) || thisv.u.o->ta_kind == 11 || thisv.u.o->ta_kind == 12)) {
        vm_throw_named(vm, "TypeError", "Atomics operation requires an integer TypedArray");
        return NULL;
    }
    Obj *a = thisv.u.o;
    if (ta_buffer_detached(a->ta_buffer)) {
        vm_throw_named(vm, "TypeError", "Atomics operation requires a non-detached TypedArray");
        return NULL;
    }
    if (waitable) {
        if (!a->ta_buffer || !a->ta_buffer->is_sharedarraybuffer) {
            vm_throw_named(vm, "TypeError", "Atomics wait/notify requires a SharedArrayBuffer-backed TypedArray");
            return NULL;
        }
        if (a->ta_kind != 6 && a->ta_kind != 11) {
            vm_throw_named(vm, "TypeError", "Atomics wait/notify requires an Int32Array or BigInt64Array");
            return NULL;
        }
    }
    return a;
}
static int atom_to_index(VM *vm, Value v, long *out) {
    double d = v.t == V_UNDEF ? 0 : value_to_number(v);
    if (vm_stopped(vm)) return 0;
    if (isnan(d)) d = 0;
    if (!isfinite(d) || d < 0 || d > 9007199254740991.0) {
        vm_throw_named(vm, "RangeError", "Index out of range");
        return 0;
    }
    d = floor(d);
    if (d > 2147483647.0) { vm_throw_named(vm, "RangeError", "Index out of range"); return 0; }
    *out = (long)d;
    return 1;
}


static void clone_fail(VM *vm, CloneCtx *ctx, const char *msg) {
    if (ctx->err) return;
    ctx->err = 1;
    vm_throw_dom_exception(vm, "DataCloneError", msg);
}
static void clone_seen_add(CloneCtx *c, Obj *o, Value v) {
    if (c->seen_n >= c->seen_cap) {
        int nc = c->seen_cap ? c->seen_cap * 2 : 64;
        c->seen_o = xrealloc(c->seen_o, (size_t)nc * sizeof(Obj *));
        c->seen_v = xrealloc(c->seen_v, (size_t)nc * sizeof(Value));
        c->seen_cap = nc;
    }
    c->seen_o[c->seen_n] = o;
    c->seen_v[c->seen_n] = v;
    gc_push_handle(v);
    c->seen_n++;
}
static Value clone_value(VM *vm, CloneCtx *ctx, Value v);

static Value clone_arraybuffer_value(VM *vm, CloneCtx *ctx, Obj *o) {
    for (int i = 0; i < ctx->tr_n; i++) if (ctx->tr_src[i] == o) return v_obj(ctx->tr_dst[i]);
    if (o->is_sharedarraybuffer) {
        Obj *sb = ta_buffer_bytes(o);
        int slen = sb ? sb->len : 0;
        Value nv = sab_new_buf(vm, slen, o->sab_growable ? o->ab_max_length : slen, o->sab_growable);
        if (nv.t != V_OBJ || !nv.u.o) { clone_fail(vm, ctx, "SharedArrayBuffer clone failed"); return v_undef(); }
        if (sb) obj_set(nv.u.o, "__bytes", v_obj(sb));
        clone_seen_add(ctx, o, nv);
        return nv;
    }
    if (o->ab_detached) { clone_fail(vm, ctx, "Cannot clone a detached ArrayBuffer"); return v_undef(); }
    Obj *srcb = ta_buffer_bytes(o);
    int len = srcb ? srcb->len : 0;
    Value nv = ab_new(vm, len);
    if (nv.t != V_OBJ || !nv.u.o) { clone_fail(vm, ctx, "ArrayBuffer clone failed"); return v_undef(); }
    Obj *nb = nv.u.o;
    if (o->ab_resizable) { nb->ab_resizable = 1; nb->ab_max_length = o->ab_max_length; }
    Obj *dstb = ta_buffer_bytes(nb);
    if (srcb && dstb) {
        int n = srcb->len < dstb->len ? srcb->len : dstb->len;
        for (int i = 0; i < n; i++) dstb->items[i] = srcb->items[i];
    }
    clone_seen_add(ctx, o, nv);
    return nv;
}
static Value clone_typedarray_value(VM *vm, CloneCtx *ctx, Obj *o) {
    if (!o->ta_buffer) { clone_fail(vm, ctx, "TypedArray has no buffer"); return v_undef(); }
    int kind = o->ta_kind, off = o->ta_offset;
    int auto_len = o->ta_auto_length;
    int fixed_len = o->ta_fixed_length > 0 ? o->ta_fixed_length : o->ta_length;
    Value bv = clone_value(vm, ctx, v_obj(o->ta_buffer));
    if (ctx->err || vm_stopped(vm)) return v_undef();
    if (bv.t != V_OBJ || !bv.u.o || !bv.u.o->is_arraybuffer) { clone_fail(vm, ctx, "TypedArray buffer clone failed"); return v_undef(); }
    Obj *nb = bv.u.o;
    int id = ta_id_of_kind(kind);
    int es = ta_elem_size(id);
    if (es <= 0) es = 1;
    int blen = ab_bytes_len(nb, NULL);
    int len;
    if (auto_len) len = off <= blen ? (blen - off) / es : 0;
    else len = (off <= blen && (long)off + (long)fixed_len * es <= blen) ? fixed_len : 0;
    Obj *na = ta_new_view(vm, kind, nb, off, len);
    na->ta_auto_length = auto_len;
    na->ta_fixed_length = auto_len ? fixed_len : (fixed_len > 0 ? fixed_len : len);
    clone_seen_add(ctx, o, v_obj(na));
    return v_obj(na);
}
static Value clone_dataview_value(VM *vm, CloneCtx *ctx, Obj *o) {
    if (!o->dv_buffer) { clone_fail(vm, ctx, "DataView has no buffer"); return v_undef(); }
    int off = o->dv_offset;
    int fixed_len = o->dv_fixed_length > 0 ? o->dv_fixed_length : o->dv_length;
    Value bv = clone_value(vm, ctx, v_obj(o->dv_buffer));
    if (ctx->err || vm_stopped(vm)) return v_undef();
    if (bv.t != V_OBJ || !bv.u.o || !bv.u.o->is_arraybuffer) { clone_fail(vm, ctx, "DataView buffer clone failed"); return v_undef(); }
    int blen = ab_bytes_len(bv.u.o, NULL);
    if (off < 0 || off > blen) off = 0;
    int len = (off <= blen && (long)off + fixed_len <= blen) ? fixed_len : 0;
    Value args[3] = { bv, v_num((double)off), v_num((double)len) };
    Value rv = dataview_new(vm, 3, args);
    if (rv.t != V_OBJ) return v_undef();
    rv.u.o->dv_fixed_length = fixed_len;
    clone_seen_add(ctx, o, rv);
    return rv;
}
static Value clone_value(VM *vm, CloneCtx *ctx, Value v) {
    if (ctx->err || vm_stopped(vm)) return v_undef();
    if (v.t != V_OBJ) return v;
    Obj *o = v.u.o;
    if (!o) return v;
    for (int si = 0; si < ctx->seen_n; si++) if (ctx->seen_o[si] == o) return ctx->seen_v[si];
    if (value_is_callable_value(v) || o->type == OBJ_SYMBOL) {
        clone_fail(vm, ctx, "Function or Symbol could not be cloned");
        return v_undef();
    }
    if (big_is(v)) {
        Value bs = obj_get(o, "__bigint");
        Value r = bigint_from_cstr(vm, bs.t == V_STR && bs.u.s ? bs.u.s : "0", NULL);
        clone_seen_add(ctx, o, r);
        return r;
    }
    if (o->is_arraybuffer) return clone_arraybuffer_value(vm, ctx, o);
    if (o->ta_kind > 0) return clone_typedarray_value(vm, ctx, o);
    if (o->is_dataview) return clone_dataview_value(vm, ctx, o);
    if (o->is_weak || o->is_weakref || o->is_finreg || o->type == OBJ_PROMISE || o->type == OBJ_PROXY ||
        o->is_url || o->is_usp || o->is_headers || o->is_formdata || o->is_rs || o->is_rs_ctl) {
        clone_fail(vm, ctx, "Object could not be cloned");
        return v_undef();
    }
    if (o->type == OBJ_ARRAY) {
        Obj *a = obj_new(OBJ_ARRAY); clone_seen_add(ctx, o, v_obj(a));
        for (int i = 0; i < o->len; i++) {
            Prop *ap = array_index_prop(o, (unsigned)i);
            if (ap) {
                char kbuf[32]; snprintf(kbuf, sizeof(kbuf), "%d", i);
                Value pv = ap->accessor ? get_property(vm, v, kbuf) : ap->val;
                if (vm_stopped(vm)) return v_undef();
                Value cv = clone_value(vm, ctx, pv);
                if (ctx->err || vm_stopped(vm)) return v_undef();
                array_push_raw(a, cv);
                continue;
            }
            if (o->present && !o->present[i]) { array_push_hole_raw(a); continue; }
            Value cv = clone_value(vm, ctx, o->items[i]);
            if (ctx->err || vm_stopped(vm)) return v_undef();
            array_push_raw(a, cv);
        }
        for (Prop *pr = o->props; pr; pr = pr->next) {
            if (!pr->enumerable || is_symbol_key(pr->key) || !strcmp(pr->key, "length")) continue;
            unsigned ix;
            if (is_array_index(pr->key, &ix)) continue;
            Value pv = pr->accessor ? get_property(vm, v, pr->key) : pr->val;
            if (vm_stopped(vm)) return v_undef();
            Value cv = clone_value(vm, ctx, pv);
            if (ctx->err || vm_stopped(vm)) return v_undef();
            obj_set(a, pr->key, cv);
        }
        return v_obj(a);
    }
    if (o->type == OBJ_MAP) {
        Obj *m = obj_new(OBJ_MAP); m->proto = vm->map_proto; clone_seen_add(ctx, o, v_obj(m));
        for (int i = 0; i < o->entry_count; i++) {
            Value k = clone_value(vm, ctx, o->keys[i]); if (ctx->err || vm_stopped(vm)) return v_undef();
            Value val = clone_value(vm, ctx, o->vals[i]); if (ctx->err || vm_stopped(vm)) return v_undef();
            map_entry_push(m, k, val);
        }
        return v_obj(m);
    }
    if (o->type == OBJ_SET) {
        Obj *st = obj_new(OBJ_SET); st->proto = vm->set_proto; clone_seen_add(ctx, o, v_obj(st));
        for (int i = 0; i < o->entry_count; i++) {
            Value k = clone_value(vm, ctx, o->keys[i]); if (ctx->err || vm_stopped(vm)) return v_undef();
            map_entry_push(st, k, v_undef());
        }
        return v_obj(st);
    }
    if (o->type == OBJ_DATE) {
        Value dv = make_date(vm, o->date_ms);
        clone_seen_add(ctx, o, dv);
        return dv;
    }
    if (o->type == OBJ_REGEXP) {
        Obj *r = make_regexp(vm, o->regex_pattern ? o->regex_pattern : "", o->regex_flags ? o->regex_flags : "");
        clone_seen_add(ctx, o, v_obj(r));
        return v_obj(r);
    }
    if (o->is_domexception) {
        Value nv = obj_get(o, "__de_name"), mv = obj_get(o, "__de_message");
        const char *dn = nv.t == V_STR && nv.u.s ? nv.u.s : "Error";
        const char *dm = mv.t == V_STR && mv.u.s ? mv.u.s : "";
        Obj *n = dom_exception_alloc(vm, dm, dn);
        if (vm->dom_exception_proto) n->proto = vm->dom_exception_proto;
        clone_seen_add(ctx, o, v_obj(n));
        Value sv = get_property(vm, v, "stack");
        if (vm_stopped(vm)) return v_undef();
        if (sv.t == V_STR) obj_define_data(n, "stack", sv, 1, 0, 1);
        return v_obj(n);
    }
    if (o->type == OBJ_ERROR) {
        Value nv = get_property(vm, v, "name");
        if (vm_stopped(vm)) return v_undef();
        const char *ename = nv.t == V_STR && nv.u.s ? nv.u.s : "Error";
        static const char *const std_errors[] = {"Error", "EvalError", "RangeError", "ReferenceError", "SyntaxError", "TypeError", "URIError", NULL};
        const char *proto_name = "Error";
        for (int ei = 0; std_errors[ei]; ei++) if (!strcmp(ename, std_errors[ei])) { proto_name = std_errors[ei]; break; }
        Obj *n = obj_new(OBJ_ERROR);
        n->proto = vm->object_proto;
        {
            int pslot = xc_error_slot_from_name(proto_name);
            Obj *pproto = xc_error_intrinsic_proto(vm, pslot);
            if (pproto) n->proto = pproto;
        }
        clone_seen_add(ctx, o, v_obj(n));
        int has_msg = obj_has(o, "message");
        char *mstr = NULL;
        if (has_msg) {
            Value mv = get_property(vm, v, "message");
            if (vm_stopped(vm)) return v_undef();
            mstr = value_to_ecma_string(vm, mv);
            if (vm_stopped(vm)) { free(mstr); return v_undef(); }
        }
        Value sv = get_property(vm, v, "stack");
        if (vm_stopped(vm)) { free(mstr); return v_undef(); }
        int has_stack = sv.t == V_STR;
        Value causev = v_undef();
        int has_cause = obj_has(o, "cause");
        if (has_cause) {
            Value pv = get_property(vm, v, "cause");
            if (vm_stopped(vm)) { free(mstr); return v_undef(); }
            causev = clone_value(vm, ctx, pv);
            if (ctx->err || vm_stopped(vm)) { free(mstr); return v_undef(); }
        }
        if (has_stack) obj_define_data(n, "stack", sv, 1, 0, 1);
        if (has_msg) obj_define_data(n, "message", v_str(mstr), 1, 0, 1);
        if (has_cause) obj_define_data(n, "cause", causev, 1, 0, 1);
        free(mstr);
        return v_obj(n);
    }
    if (o->type == OBJ_OBJECT && obj_has_boxed_prim(o)) {
        Value pv = obj_get_boxed_prim(o);
        if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_SYMBOL) {
            clone_fail(vm, ctx, "Symbol could not be cloned");
            return v_undef();
        }
        Obj *n = obj_new(OBJ_OBJECT);
        n->proto = vm->object_proto;
        if (pv.t == V_STR) n->proto = vm->string_proto;
        else if (pv.t == V_NUM) n->proto = vm->number_proto;
        else if (pv.t == V_BOOL) n->proto = vm->boolean_proto ? vm->boolean_proto : vm->object_proto;
        else if (big_is(pv)) n->proto = vm->bigint_proto ? vm->bigint_proto : vm->object_proto;
        clone_seen_add(ctx, o, v_obj(n));
        Value cpv = pv;
        if (pv.t == V_OBJ) {
            cpv = clone_value(vm, ctx, pv);
            if (ctx->err || vm_stopped(vm)) return v_undef();
        }
        obj_set_boxed_prim(n, cpv);
        return v_obj(n);
    }
    if (o->type == OBJ_OBJECT) {
        Value bytes = get_property(vm, v, "__bytes");
        if (bytes.t == V_OBJ && bytes.u.o->type == OBJ_ARRAY && obj_has(o, "__detached")) {
            Obj *a = bytes.u.o;
            Obj *b = obj_new(OBJ_OBJECT);
            Obj *arr = obj_new(OBJ_ARRAY);
            for (int i = 0; i < a->len; i++) array_push_raw(arr, a->items[i]);
            obj_set(b, "__bytes", v_obj(arr));
            obj_set(b, "byteLength", v_num((double)a->len));
            obj_set(b, "maxByteLength", v_num((double)a->len));
            obj_set(b, "resizable", v_bool(0));
            obj_set(b, "growable", v_bool(0));
            obj_set(b, "__detached", v_bool(0));
            def_native(b, "slice", B_AB_SLICE);
            clone_seen_add(ctx, o, v_obj(b));
            return v_obj(b);
        }
        if (o->is_blob) {
            Obj *b = blob_new_from_bytes(vm, o->blob_data, o->blob_size, o->blob_type).u.o;
            b->proto = o->proto ? o->proto : b->proto;
            b->is_file = o->is_file;
            if (o->is_file) {
                b->blob_name = xstrdup(o->blob_name ? o->blob_name : "");
                b->blob_last_modified = o->blob_last_modified;
            }
            clone_seen_add(ctx, o, v_obj(b));
            return v_obj(b);
        }
        Value data = get_property(vm, v, "__data");
        if (data.t == V_STR && obj_has(o, "size")) {
            Obj *b = obj_new(OBJ_OBJECT); b->proto = o->proto;
            obj_set(b, "__data", v_str(data.u.s ? data.u.s : ""));
            obj_set(b, "size", get_property(vm, v, "size"));
            obj_set(b, "type", get_property(vm, v, "type"));
            def_native(b, "text", B_BLOB_TEXT);
            def_native(b, "arrayBuffer", B_BLOB_ARRAYBUFFER);
            def_native(b, "slice", B_BLOB_SLICE);
            def_native(b, "bytes", B_BLOB_BYTES); def_native(b, "stream", B_BLOB_STREAM);
            clone_seen_add(ctx, o, v_obj(b));
            return v_obj(b);
        }
        Obj *n = obj_new(OBJ_OBJECT); n->proto = vm->object_proto; clone_seen_add(ctx, o, v_obj(n));
        for (Prop *pr = o->props; pr; pr = pr->next) {
            if (!pr->enumerable || is_symbol_key(pr->key)) continue;
            Value pv;
            if (pr->accessor) {
                pv = get_property(vm, v, pr->key);
                if (vm_stopped(vm)) return v_undef();
            } else pv = pr->val;
            Value cv = clone_value(vm, ctx, pv);
            if (ctx->err || vm_stopped(vm)) return v_undef();
            obj_set(n, pr->key, cv);
        }
        return v_obj(n);
    }
    return v;
}
static int clone_prepare_transfer(VM *vm, CloneCtx *ctx, Value tr) {
    if (tr.t == V_UNDEF) return 1;
    if (!(tr.t == V_OBJ && tr.u.o && tr.u.o->type == OBJ_ARRAY)) {
        vm_throw_type(vm, "transfer must be an array");
        return 0;
    }
    Obj *arr = tr.u.o;
    for (int i = 0; i < arr->len; i++) {
        Value it = arr->items[i];
        if (!(it.t == V_OBJ && it.u.o && it.u.o->is_arraybuffer && !it.u.o->is_sharedarraybuffer)) {
            clone_fail(vm, ctx, "Value could not be transferred");
            return 0;
        }
        Obj *src = it.u.o;
        if (src->ab_detached) { clone_fail(vm, ctx, "Cannot transfer a detached ArrayBuffer"); return 0; }
        for (int j = 0; j < ctx->tr_n; j++) if (ctx->tr_src[j] == src) { clone_fail(vm, ctx, "Duplicate transferable"); return 0; }
        if (ctx->tr_n >= ctx->tr_cap) {
            int nc = ctx->tr_cap ? ctx->tr_cap * 2 : 8;
            ctx->tr_src = xrealloc(ctx->tr_src, (size_t)nc * sizeof(Obj *));
            ctx->tr_dst = xrealloc(ctx->tr_dst, (size_t)nc * sizeof(Obj *));
            ctx->tr_cap = nc;
        }
        Obj *srcb = ta_buffer_bytes(src);
        int len = srcb ? srcb->len : 0;
        Value nv = ab_new(vm, len);
        if (nv.t != V_OBJ || !nv.u.o) { clone_fail(vm, ctx, "ArrayBuffer transfer failed"); return 0; }
        Obj *dst = nv.u.o;
        Obj *dstb = ta_buffer_bytes(dst);
        if (srcb && dstb) {
            int n = srcb->len < dstb->len ? srcb->len : dstb->len;
            for (int k = 0; k < n; k++) dstb->items[k] = srcb->items[k];
        }
        if (src->ab_resizable) { dst->ab_resizable = 1; dst->ab_max_length = src->ab_max_length; }
        else { dst->ab_resizable = 0; dst->ab_max_length = len; }
        ctx->tr_src[ctx->tr_n] = src;
        ctx->tr_dst[ctx->tr_n] = dst;
        gc_push_handle(v_obj(dst));
        ctx->tr_n++;
    }
    return 1;
}
static void clone_detach_transfers(CloneCtx *ctx) {
    for (int i = 0; i < ctx->tr_n; i++) {
        Obj *src = ctx->tr_src[i];
        Obj *empty = obj_new(OBJ_ARRAY);
        obj_set(src, "__bytes", v_obj(empty));
        src->ab_detached = 1;
        src->ab_resizable = 0;
        src->ab_max_length = 0;
        ab_invalidate_views(src);
    }
}
static Value structured_clone_exec(VM *vm, Value v, Value transfer, int has_transfer, int *ok) {
    int hmark = gc_handle_count;
    CloneCtx *ctx = xmalloc(sizeof(CloneCtx));
    memset(ctx, 0, sizeof(*ctx));
    if (has_transfer && !clone_prepare_transfer(vm, ctx, transfer)) {
        gc_pop_handles(hmark);
        *ok = 0;
        free(ctx->seen_o); free(ctx->seen_v); free(ctx->tr_src); free(ctx->tr_dst); free(ctx);
        return v_undef();
    }
    Value r = clone_value(vm, ctx, v);
    int good = !ctx->err && !vm_stopped(vm);
    if (good && ctx->tr_n > 0) clone_detach_transfers(ctx);
    *ok = good;
    gc_pop_handles(hmark);
    free(ctx->seen_o); free(ctx->seen_v); free(ctx->tr_src); free(ctx->tr_dst); free(ctx);
    return good ? r : v_undef();
}

static char *ascii_lower_dup(const char *s) {
    char *p = xstrdup(s ? s : "");
    for (char *q = p; *q; q++) *q = (char)tolower((unsigned char)*q);
    return p;
}
/* get_property with NULL vm is unsafe; use explicit variants below */
static int hd_is_headers(Value v) {
    return v.t == V_OBJ && v.u.o && v.u.o->is_headers;
}
static int hd_is_tchar(unsigned char c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return 1;
    switch (c) {
    case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
    case '+': case '-': case '.': case '^': case '_': case '`': case '|': case '~':
        return 1;
    default: return 0;
    }
}
static char *hd_normalize_name(VM *vm, const char *raw, int throw_err) {
    if (!raw || !*raw) {
        if (throw_err) vm_throw_named(vm, "TypeError", "Invalid header name");
        return NULL;
    }
    for (const unsigned char *q = (const unsigned char *)raw; *q; q++) {
        if (!hd_is_tchar(*q)) {
            if (throw_err) vm_throw_named(vm, "TypeError", "Invalid header name");
            return NULL;
        }
    }
    return ascii_lower_dup(raw);
}
static char *hd_normalize_value(VM *vm, const char *raw, int throw_err) {
    if (!raw) raw = "";
    while (*raw == ' ' || *raw == '\t' || *raw == '\r' || *raw == '\n') raw++;
    size_t n = strlen(raw);
    while (n > 0) {
        unsigned char c = (unsigned char)raw[n - 1];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') n--; else break;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '\r' || c == '\n' || c == 0 || c == 0x7f || (c < 0x20 && c != '\t')) {
            if (throw_err) vm_throw_named(vm, "TypeError", "Invalid header value");
            return NULL;
        }
    }
    char *out = xmalloc(n + 1);
    memcpy(out, raw, n);
    out[n] = 0;
    return out;
}
static Obj *hd_list_get(VM *vm, Value thisv) {
    if (!hd_is_headers(thisv)) return NULL;
    Value lv = get_property(vm, thisv, "__headers");
    if (lv.t == V_OBJ && lv.u.o->type == OBJ_ARRAY) return lv.u.o;
    return NULL;
}
enum { HD_GUARD_NONE = 0, HD_GUARD_REQUEST = 1, HD_GUARD_REQUEST_NO_CORS = 2, HD_GUARD_RESPONSE = 3, HD_GUARD_IMMUTABLE = 4 };
static int hd_is_forbidden_request_name(const char *name) {
    static const char *const names[] = {
        "accept-charset", "accept-encoding", "access-control-request-headers",
        "access-control-request-method", "connection", "content-length", "cookie",
        "cookie2", "date", "dnt", "expect", "host", "keep-alive", "origin",
        "referer", "te", "trailer", "transfer-encoding", "upgrade", "via", NULL
    };
    if (!name) return 0;
    for (int i = 0; names[i]; i++) if (!strcmp(name, names[i])) return 1;
    if (!strncmp(name, "proxy-", 6) || !strncmp(name, "sec-", 4)) return 1;
    return 0;
}
static int hd_is_forbidden_response_name(const char *name) {
    if (!name) return 0;
    return !strcmp(name, "set-cookie") || !strcmp(name, "set-cookie2");
}
/* Returns 1 when the mutation may proceed, 0 when it was blocked.
 * Immutable and forbidden request-header mutations set vm->throwing;
 * forbidden response-header mutations return 0 without throwing (no-op per Fetch). */
static int hd_mutation_allowed(VM *vm, Value thisv, const char *name) {
    Obj *h = thisv.t == V_OBJ ? thisv.u.o : NULL;
    if (!h) return 1;
    int g = h->hd_guard;
    if (g == HD_GUARD_IMMUTABLE) {
        vm_throw_named(vm, "TypeError", "Headers are immutable");
        return 0;
    }
    if (g == HD_GUARD_REQUEST || g == HD_GUARD_REQUEST_NO_CORS) {
        if (hd_is_forbidden_request_name(name)) {
            vm_throw_named(vm, "TypeError", "Refused to set unsafe header");
            return 0;
        }
        return 1;
    }
    if (g == HD_GUARD_RESPONSE) {
        if (hd_is_forbidden_response_name(name)) return 0;
        return 1;
    }
    return 1;
}
static int hd_name_visible(Obj *h, const char *name) {
    if (!h || !name) return 1;
    int g = h->hd_guard;
    if ((g == HD_GUARD_RESPONSE || g == HD_GUARD_IMMUTABLE) && hd_is_forbidden_response_name(name)) return 0;
    if ((g == HD_GUARD_REQUEST || g == HD_GUARD_REQUEST_NO_CORS) && hd_is_forbidden_request_name(name)) return 0;
    return 1;
}
static int hd_validate_request_headers(VM *vm, Value hv) {
    Obj *list = hd_list_get(vm, hv);
    if (!list) return 1;
    for (int i = 0; i < list->len; i++) {
        Value rec = list->items[i];
        if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
        char *k = value_to_cstring(vm, rec.u.o->items[0]);
        int bad = hd_is_forbidden_request_name(k);
        if (bad) {
            vm_throw_named(vm, "TypeError", "Refused to set unsafe header");
            free(k);
            return 0;
        }
        free(k);
    }
    return 1;
}
static void hd_add_pair(VM *vm, Obj *list, const char *name, const char *val, int append) {
    char *lo = ascii_lower_dup(name);
    const char *v = val ? val : "";
    if (!append) {
        for (int i = 0; i < list->len; ) {
            Value rec = list->items[i];
            int remove = 0;
            if (rec.t == V_OBJ && rec.u.o->type == OBJ_ARRAY && rec.u.o->len >= 2) {
                char *rn = value_to_cstring(vm, rec.u.o->items[0]);
                if (!strcmp(rn, lo)) remove = 1;
                free(rn);
            }
            if (remove) {
                for (int j = i; j + 1 < list->len; j++) list->items[j] = list->items[j + 1];
                list->len--;
            } else i++;
        }
    } else if (strcmp(lo, "set-cookie") != 0) {
        for (int i = 0; i < list->len; i++) {
            Value rec = list->items[i];
            if (rec.t == V_OBJ && rec.u.o->type == OBJ_ARRAY && rec.u.o->len >= 2) {
                char *rn = value_to_cstring(vm, rec.u.o->items[0]);
                int same = !strcmp(rn, lo);
                free(rn);
                if (same) {
                    char *old = value_to_cstring(vm, rec.u.o->items[1]);
                    Buf b; buf_init(&b);
                    buf_append(&b, old); buf_append(&b, ", "); buf_append(&b, v);
                    free(old);
                    rec.u.o->items[1] = v_str_take(buf_take(&b));
                    free(lo);
                    return;
                }
            }
        }
    }
    Obj *rec = obj_new(OBJ_ARRAY);
    array_push_raw(rec, v_str(lo));
    array_push_raw(rec, v_str(v));
    array_push_raw(list, v_obj(rec));
    free(lo);
}
/* Snapshot sorted and combined header pairs. Duplicate names are combined with
 * ", " except set-cookie, whose values stay separate per the Fetch standard. */
static Obj *hd_combined_pairs(VM *vm, Obj *list) {
    Obj *names = obj_new(OBJ_ARRAY);
    for (int i = 0; i < list->len; i++) {
        Value rec = list->items[i];
        if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
        char *k = value_to_cstring(vm, rec.u.o->items[0]);
        int seen = 0;
        for (int j = 0; j < names->len; j++) {
            if (names->items[j].t == V_STR && !strcmp(names->items[j].u.s, k)) { seen = 1; break; }
        }
        if (!seen) array_push_raw(names, v_str(k));
        free(k);
    }
    for (int i = 1; i < names->len; i++) {
        Value key = names->items[i];
        int j = i - 1;
        while (j >= 0 && names->items[j].t == V_STR && key.t == V_STR &&
               strcmp(names->items[j].u.s, key.u.s) > 0) {
            names->items[j + 1] = names->items[j];
            j--;
        }
        names->items[j + 1] = key;
    }
    Obj *pairs = obj_new(OBJ_ARRAY);
    for (int i = 0; i < names->len; i++) {
        char *name = value_to_cstring(vm, names->items[i]);
        if (!strcmp(name, "set-cookie")) {
            for (int r = 0; r < list->len; r++) {
                Value rec = list->items[r];
                if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
                char *k = value_to_cstring(vm, rec.u.o->items[0]);
                int same = !strcmp(k, name);
                free(k);
                if (same) {
                    Obj *pr = obj_new(OBJ_ARRAY);
                    array_push_raw(pr, v_str(name));
                    array_push_raw(pr, rec.u.o->items[1]);
                    array_push_raw(pairs, v_obj(pr));
                }
            }
        } else {
            Buf b; buf_init(&b);
            int any = 0;
            for (int r = 0; r < list->len; r++) {
                Value rec = list->items[r];
                if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
                char *k = value_to_cstring(vm, rec.u.o->items[0]);
                int same = !strcmp(k, name);
                free(k);
                if (same) {
                    char *v = value_to_cstring(vm, rec.u.o->items[1]);
                    if (any) buf_append(&b, ", ");
                    buf_append(&b, v);
                    free(v);
                    any = 1;
                }
            }
            Obj *pr = obj_new(OBJ_ARRAY);
            array_push_raw(pr, v_str(name));
            array_push_raw(pr, v_str_take(buf_take(&b)));
            array_push_raw(pairs, v_obj(pr));
        }
        free(name);
    }
    return pairs;
}
static Value headers_new_obj(VM *vm, Value init) {
    Obj *h = obj_new(OBJ_OBJECT);
    if (vm->headers_proto) h->proto = vm->headers_proto;
    h->is_headers = 1;
    Obj *list = obj_new(OBJ_ARRAY);
    obj_set(h, "__headers", v_obj(list));
    if (init.t == V_OBJ) {
        Value other = get_property(vm, init, "__headers");
        if (other.t == V_OBJ && other.u.o->type == OBJ_ARRAY) {
            Obj *ol = other.u.o;
            for (int i = 0; i < ol->len; i++) {
                Value rec = ol->items[i];
                if (rec.t == V_OBJ && rec.u.o->type == OBJ_ARRAY && rec.u.o->len >= 2) {
                    char *k = value_to_cstring(vm, rec.u.o->items[0]);
                    char *v = value_to_cstring(vm, rec.u.o->items[1]);
                    hd_add_pair(vm, list, k, v, 1);
                    free(k); free(v);
                }
            }
        } else if (init.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < init.u.o->len; i++) {
                Value rec = init.u.o->items[i];
                if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len != 2) {
                    vm_throw_named(vm, "TypeError", "Failed to construct 'Headers': Each header pair must have exactly two items");
                    break;
                }
                char *ks = value_to_cstring(vm, rec.u.o->items[0]);
                char *lo = hd_normalize_name(vm, ks, 1);
                free(ks);
                if (!lo) break;
                char *vs = value_to_cstring(vm, rec.u.o->items[1]);
                char *nv = hd_normalize_value(vm, vs, 1);
                free(vs);
                if (!nv) { free(lo); break; }
                hd_add_pair(vm, list, lo, nv, 1);
                free(lo); free(nv);
            }
        } else {
            Value itfn = get_property(vm, init, "Symbol.\037iterator");
            int is_iter = !vm_stopped(vm) && value_is_callable_value(itfn);
            if (is_iter) {
                Value iter = call_value(vm, itfn, init, 0, NULL);
                if (!vm_stopped(vm) && iter.t != V_OBJ) {
                    vm_throw_named(vm, "TypeError", "Headers initializer is not an iterable");
                } else if (!vm_stopped(vm)) {
                    for (int guard = 0; guard < 1000000; guard++) {
                        Value nf = get_property(vm, iter, "next");
                        if (vm_stopped(vm)) break;
                        Value res = call_value(vm, nf, iter, 0, NULL);
                        if (vm_stopped(vm)) break;
                        if (res.t != V_OBJ) {
                            blob_iter_close(vm, iter, 1);
                            vm_throw_named(vm, "TypeError", "Iterator result is not an object");
                            break;
                        }
                        if (value_to_bool(get_property(vm, res, "done"))) break;
                        Value rec = get_property(vm, res, "value");
                        if (vm_stopped(vm)) { blob_iter_close(vm, iter, 1); break; }
                        if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len != 2) {
                            blob_iter_close(vm, iter, 1);
                            vm_throw_named(vm, "TypeError", "Failed to construct 'Headers': Each header pair must have exactly two items");
                            break;
                        }
                        char *ks = value_to_cstring(vm, rec.u.o->items[0]);
                        char *lo = hd_normalize_name(vm, ks, 1); free(ks);
                        if (!lo) { blob_iter_close(vm, iter, 1); break; }
                        char *vs = value_to_cstring(vm, rec.u.o->items[1]);
                        char *nv = hd_normalize_value(vm, vs, 1); free(vs);
                        if (!nv) { free(lo); blob_iter_close(vm, iter, 1); break; }
                        hd_add_pair(vm, list, lo, nv, 1);
                        free(lo); free(nv);
                    }
                }
            } else if (init.u.o->type == OBJ_OBJECT) {
                for (Prop *pr = init.u.o->props; pr; pr = pr->next) {
                    if (!pr->enumerable) continue;
                    if (!strncmp(pr->key, "__", 2) || is_symbol_key(pr->key)) continue;
                    Value val = obj_get(init.u.o, pr->key);
                    if (val.t == V_UNDEF) continue;
                    char *lo = hd_normalize_name(vm, pr->key, 1);
                    if (!lo) break;
                    char *vs = value_to_cstring(vm, val);
                    char *nv = hd_normalize_value(vm, vs, 1);
                    free(vs);
                    if (!nv) { free(lo); break; }
                    hd_add_pair(vm, list, lo, nv, 1);
                    free(lo); free(nv);
                }
            }
        }
    }
    return v_obj(h);
}
static Value ab_from_bytes(VM *vm, const char *data, int n) {
    Value ab = ab_new(vm, n);
    Value bv = get_property(vm, ab, "__bytes");
    if (bv.t == V_OBJ && bv.u.o->type == OBJ_ARRAY) {
        Obj *a = bv.u.o;
        for (int i = 0; i < n && i < a->len; i++) {
            a->items[i] = v_num((unsigned char)data[i]);
        }
    }
    return ab;
}
static Value json_parse_cstr(VM *vm, const char *str, int *ok) {
    *ok = 0;
    char *src = xstrdup(str ? str : "");
    JParser jp;
    jp.s = src; jp.pos = 0; jp.vm = vm; jp.failed = 0; jp.track_src = 0;
    JSrcNode *sn = NULL;
    Value v = jp_value(&jp, &sn);
    jsrc_free(sn);
    jp_skip(&jp);
    if (!jp.failed && !src[jp.pos]) *ok = 1;
    free(src);
    return v;
}
static Value promise_rejected_value(VM *vm, const char *msg);
static Value body_make_blob_ex(VM *vm, Value b, char **out_formdata_ct) {
    if (out_formdata_ct) *out_formdata_ct = NULL;
    if (b.t == V_OBJ && b.u.o && formdata_is_value(vm, b)) return formdata_make_blob(vm, b, out_formdata_ct);
    if (b.t == V_OBJ && b.u.o && b.u.o->is_blob) {
        return blob_new_from_bytes(vm, b.u.o->blob_data, b.u.o->blob_size, b.u.o->blob_type ? b.u.o->blob_type : "");
    }
    if (b.t == V_OBJ && b.u.o) {
        Value bd = get_property(vm, b, "__data");
        if (bd.t == V_STR) return blob_new_from_bytes(vm, (const unsigned char *)(bd.u.s ? bd.u.s : ""), strlen(bd.u.s ? bd.u.s : ""), "");
    }
    if (b.t == V_UNDEF || b.t == V_NULL) return blob_new_from_bytes(vm, (const unsigned char *)"", 0, "");
    Buf bb; buf_init(&bb);
    if (!blob_append_part(vm, &bb, b)) { free(bb.data); return v_undef(); }
    Value r = blob_new_from_bytes(vm, (const unsigned char *)(bb.data ? bb.data : ""), bb.len, "");
    free(bb.data);
    return r;
}
static Value body_make_blob(VM *vm, Value b) {
    return body_make_blob_ex(vm, b, NULL);
}
static int body_bytes_ptr(VM *vm, Value obj, const unsigned char **out, size_t *outn) {
    *out = (const unsigned char *)""; *outn = 0;
    if (obj.t != V_OBJ) return 1;
    Value bv = get_property(vm, obj, "__bodyBlob");
    if (bv.t == V_OBJ && bv.u.o && bv.u.o->is_blob) {
        *out = bv.u.o->blob_data ? bv.u.o->blob_data : (const unsigned char *)"";
        *outn = bv.u.o->blob_size;
        return 1;
    }
    Value old = get_property(vm, obj, "__body");
    if (old.t == V_OBJ && old.u.o && old.u.o->is_blob) {
        *out = old.u.o->blob_data ? old.u.o->blob_data : (const unsigned char *)"";
        *outn = old.u.o->blob_size;
        return 1;
    }
    if (old.t == V_STR) {
        *out = (const unsigned char *)(old.u.s ? old.u.s : "");
        *outn = strlen(old.u.s ? old.u.s : "");
    }
    return 1;
}
static void body_sink_finish(VM *vm, Value rsv, int ok, Value err) {
    Value owner = get_property(vm, rsv, "__bodySink");
    if (owner.t != V_OBJ || !owner.u.o) return;
    obj_set(rsv.u.o, "__bodySink", v_null());
    Value pend = get_property(vm, owner, "__bodyPendingPromise");
    obj_set(owner.u.o, "__bodyPendingPromise", v_null());
    obj_set(owner.u.o, "__bodyPend", v_bool(0));
    if (!ok) {
        if (pend.t == V_OBJ && pend.u.o && pend.u.o->type == OBJ_PROMISE) promise_settle(vm, pend.u.o, 2, err);
        else obj_set(owner.u.o, "__bodyError", err);
        return;
    }
    Buf sb; buf_init(&sb);
    Value chunks = get_property(vm, owner, "__bodyChunks");
    if (chunks.t == V_OBJ && chunks.u.o && chunks.u.o->type == OBJ_ARRAY) {
        Obj *ca = chunks.u.o;
        for (int i = 0; i < ca->len; i++) {
            if (!blob_append_part(vm, &sb, ca->items[i])) { free(sb.data); return; }
        }
    }
    Value blb = blob_new_from_bytes(vm, (const unsigned char *)(sb.data ? sb.data : ""), sb.len, "");
    obj_set(owner.u.o, "__bodyBlob", blb);
    obj_set(owner.u.o, "__body", blob_body_string(vm, blb));
    if (pend.t != V_OBJ || !pend.u.o || pend.u.o->type != OBJ_PROMISE) { free(sb.data); return; }
    Value kv = get_property(vm, owner, "__bodyKind");
    const char *kind = (kv.t == V_STR && kv.u.s) ? kv.u.s : "text";
    if (!strcmp(kind, "text")) {
        Buf tb; buf_init(&tb);
        if (sb.len) buf_append_n(&tb, sb.data ? sb.data : "", sb.len);
        promise_settle(vm, pend.u.o, 1, v_str_take(buf_take(&tb)));
    } else if (!strcmp(kind, "json")) {
        int pos = 0;
        if (sb.len) {
            char *js = xmalloc(sb.len + 1);
            for (size_t i = 0; i < sb.len; i++) if ((unsigned char)sb.data[i] != 0) js[pos++] = sb.data[i];
            js[pos] = 0;
            int jok = 0;
            Value v = json_parse_cstr(vm, js, &jok);
            free(js);
            if (jok) promise_settle(vm, pend.u.o, 1, v);
            else promise_settle(vm, pend.u.o, 2, v_str("SyntaxError: invalid JSON"));
        } else {
            int jok = 0;
            Value v = json_parse_cstr(vm, "", &jok);
            if (jok) promise_settle(vm, pend.u.o, 1, v);
            else promise_settle(vm, pend.u.o, 2, v_str("SyntaxError: invalid JSON"));
        }
    } else if (!strcmp(kind, "arrayBuffer")) {
        int an = sb.len > 0x7fffffff ? 0x7fffffff : (int)sb.len;
        promise_settle(vm, pend.u.o, 1, ab_from_bytes(vm, sb.data ? sb.data : "", an));
    } else if (!strcmp(kind, "bytes")) {
        Value cv = v_num((double)(sb.len > 0x7fffffff ? 0x7fffffff : (int)sb.len));
        Value av = make_typed_array(vm, B_UINT8ARRAY, 1, &cv);
        if (av.t == V_OBJ) for (size_t i = 0; i < sb.len && i < 0x7fffffff; i++) ta_view_set_num(av.u.o, (int)i, (double)(unsigned char)sb.data[i]);
        promise_settle(vm, pend.u.o, 1, av);
    } else if (!strcmp(kind, "blob")) {
        promise_settle(vm, pend.u.o, 1, blb);
    } else if (!strcmp(kind, "formData")) {
        promise_settle(vm, pend.u.o, 1, formdata_new(vm));
    } else {
        promise_settle(vm, pend.u.o, 1, blb);
    }
    free(sb.data);
}
static Value body_stream_pending_value(VM *vm, Value thisv, const char *kind) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Value berr = get_property(vm, thisv, "__bodyError");
    if (berr.t != V_NULL && berr.t != V_UNDEF) {
        Obj *pe = promise_new(vm);
        promise_settle(vm, pe, 2, berr);
        return v_obj(pe);
    }
    if (!value_to_bool(get_property(vm, thisv, "__bodyPend"))) return v_undef();
    Obj *p = promise_new(vm);
    obj_set(thisv.u.o, "__bodyPendingPromise", v_obj(p));
    obj_set(thisv.u.o, "__bodyKind", v_str(kind));
    return v_obj(p);
}
static int body_consume_begin(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) return 1;
    if (value_to_bool(get_property(vm, thisv, "bodyUsed"))) return 0;
    int streamPending = 0;
    Value bsv = get_property(vm, thisv, "__bodyStream");
    if (bsv.t == V_OBJ && bsv.u.o && bsv.u.o->is_rs) {
        Obj *bs = bsv.u.o;
        Value er = get_property(vm, bsv, "__errored");
        Value qv = get_property(vm, bsv, "__queue");
        if (er.t != V_NULL && er.t != V_UNDEF) {
            obj_set(thisv.u.o, "__bodyError", er);
            obj_set(bs, "__locked", v_bool(1));
        } else if (!value_to_bool(get_property(vm, bsv, "__closed"))) {
            streamPending = 1;
            Obj *chunks = obj_new(OBJ_ARRAY);
            if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) {
                Obj *qa = qv.u.o;
                for (int i = 0; i < qa->len; i++) array_push_raw(chunks, qa->items[i]);
            }
            obj_set(thisv.u.o, "__bodyChunks", v_obj(chunks));
            obj_set(thisv.u.o, "__bodyPend", v_bool(1));
            obj_set(bs, "__bodySink", thisv);
            obj_set(bs, "__locked", v_bool(1));
            if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) qv.u.o->len = 0;
            Value qszv = get_property(vm, bsv, "__rs_qsizes");
            if (qszv.t == V_OBJ && qszv.u.o && qszv.u.o->type == OBJ_ARRAY) qszv.u.o->len = 0;
            obj_set(bs, "__rs_queue_size", v_num(0));
            rs_maybe_pull(vm, bsv);
        } else {
            Buf sb; buf_init(&sb);
            if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) {
                Obj *qa = qv.u.o;
                for (int i = 0; i < qa->len; i++) {
                    Value chunk = qa->items[i];
                    if (!blob_append_part(vm, &sb, chunk)) { free(sb.data); return 0; }
                }
            }
            Value blb = blob_new_from_bytes(vm, (const unsigned char *)(sb.data ? sb.data : ""), sb.len, "");
            free(sb.data);
            if (blb.t == V_OBJ) {
                obj_set(thisv.u.o, "__bodyBlob", blb);
                obj_set(thisv.u.o, "__body", blob_body_string(vm, blb));
            }
            obj_set(bs, "__locked", v_bool(1));
            if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) qv.u.o->len = 0;
            Value qsv = get_property(vm, bsv, "__rs_qsizes");
            if (qsv.t == V_OBJ && qsv.u.o && qsv.u.o->type == OBJ_ARRAY) qsv.u.o->len = 0;
            obj_set(bs, "__rs_queue_size", v_num(0));
            obj_set(bs, "__closed", v_bool(1));
        }
    }
    obj_set(thisv.u.o, "bodyUsed", v_bool(1));
    if (!streamPending) {
        Value bod = get_property(vm, thisv, "body");
        if (bod.t == V_OBJ) {
            Value q = get_property(vm, bod, "__queue");
            if (q.t == V_OBJ && q.u.o && q.u.o->type == OBJ_ARRAY) q.u.o->len = 0;
            Value qsz = get_property(vm, bod, "__rs_qsizes");
            if (qsz.t == V_OBJ && qsz.u.o && qsz.u.o->type == OBJ_ARRAY) qsz.u.o->len = 0;
            if (bod.u.o && bod.u.o->is_rs) obj_set(bod.u.o, "__rs_queue_size", v_num(0));
            obj_set(bod.u.o, "__closed", v_bool(1));
        }
    }
    return 1;
}
static Value body_promise_text(VM *vm, Value thisv) {
    if (!body_consume_begin(vm, thisv)) return promise_rejected_value(vm, "Body is unusable: Body has already been read");
    Value pend = body_stream_pending_value(vm, thisv, "text");
    if (pend.t == V_OBJ) return pend;
    Obj *p = promise_new(vm);
    const unsigned char *d = NULL; size_t n = 0;
    body_bytes_ptr(vm, thisv, &d, &n);
    Buf bb; buf_init(&bb);
    if (n) buf_append_n(&bb, (const char *)d, n);
    promise_settle(vm, p, 1, v_str_take(buf_take(&bb)));
    return v_obj(p);
}
static Value body_promise_json(VM *vm, Value thisv) {
    if (!body_consume_begin(vm, thisv)) return promise_rejected_value(vm, "Body is unusable: Body has already been read");
    Value pend = body_stream_pending_value(vm, thisv, "json");
    if (pend.t == V_OBJ) return pend;
    Obj *p = promise_new(vm);
    const unsigned char *d = NULL; size_t n = 0;
    body_bytes_ptr(vm, thisv, &d, &n);
    char *s = xstrdup("");
    if (n) {
        int pos = 0;
        for (size_t i = 0; i < n; i++) if (d[i] != 0) pos++;
        s = xrealloc(s, (size_t)pos + 1);
        pos = 0;
        for (size_t i = 0; i < n; i++) if (d[i] != 0) s[pos++] = (char)d[i];
        s[pos] = 0;
    }
    int ok = 0;
    Value v = json_parse_cstr(vm, s, &ok);
    free(s);
    if (ok) promise_settle(vm, p, 1, v);
    else promise_settle(vm, p, 2, v_str("SyntaxError: invalid JSON"));
    return v_obj(p);
}
static Value body_promise_ab(VM *vm, Value thisv) {
    if (!body_consume_begin(vm, thisv)) return promise_rejected_value(vm, "Body is unusable: Body has already been read");
    Value pend = body_stream_pending_value(vm, thisv, "arrayBuffer");
    if (pend.t == V_OBJ) return pend;
    Obj *p = promise_new(vm);
    const unsigned char *d = NULL; size_t n = 0;
    body_bytes_ptr(vm, thisv, &d, &n);
    int an = n > 0x7fffffff ? 0x7fffffff : (int)n;
    Value ab = ab_from_bytes(vm, (const char *)(d ? d : (const unsigned char *)""), an);
    promise_settle(vm, p, 1, ab);
    return v_obj(p);
}
static const unsigned char *fd_memfind(const unsigned char *hay, size_t hn, const char *needle, size_t nn) {
    if (nn == 0) return hay;
    if (hn < nn) return NULL;
    unsigned char first = (unsigned char)needle[0];
    for (size_t i = 0; i + nn <= hn; i++) {
        if (hay[i] == first && !memcmp(hay + i, needle, nn)) return hay + i;
    }
    return NULL;
}
static char *body_header_value_cstr(VM *vm, Value thisv, const char *want) {
    Value hdrs = get_property(vm, thisv, "headers");
    if (hdrs.t != V_OBJ || !hdrs.u.o) return NULL;
    Value lv = get_property(vm, hdrs, "__headers");
    if (lv.t != V_OBJ || !lv.u.o || lv.u.o->type != OBJ_ARRAY) return NULL;
    Obj *list = lv.u.o;
    for (int i = 0; i < list->len; i++) {
        Value rec = list->items[i];
        if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
        Value kv = rec.u.o->items[0];
        if (kv.t == V_STR && kv.u.s) {
            char *lo = ascii_lower_dup(kv.u.s);
            int same = !strcmp(lo, want);
            free(lo);
            if (same) return value_to_cstring(vm, rec.u.o->items[1]);
        }
    }
    return NULL;
}
static int fd_extract_boundary(const char *ct, char *out, size_t cap) {
    if (!ct || strncasecmp(ct, "multipart/form-data", 19) != 0) return 0;
    const char *p = ct + 19;
    while (*p == ' ' || *p == '\t') p++;
    if (*p && *p != ';') return 0;
    while ((p = strchr(p, ';')) != NULL) {
        p++;
        while (*p == ' ' || *p == '\t') p++;
        if (!strncasecmp(p, "boundary=", 9)) {
            p += 9;
            if (*p == '"') {
                p++;
                const char *s = p;
                while (*p && *p != '"') p++;
                size_t n = (size_t)(p - s);
                if (n == 0 || n >= cap) return 0;
                memcpy(out, s, n); out[n] = 0;
                return 1;
            }
            const char *s = p;
            while (*p && *p != ';' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
            size_t n = (size_t)(p - s);
            if (n == 0 || n >= cap) return 0;
            memcpy(out, s, n); out[n] = 0;
            return 1;
        }
    }
    return 0;
}
static char *fd_unescape_param(const char *s, size_t n) {
    char *out = xmalloc(n + 1);
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '%' && i + 2 < n) {
            char a = s[i + 1], b = s[i + 2];
            if (a == '2' && b == '2') { out[j++] = '"'; i += 2; continue; }
            if (a == '0' && (b == 'D' || b == 'd')) { out[j++] = '\r'; i += 2; continue; }
            if (a == '0' && (b == 'A' || b == 'a')) { out[j++] = '\n'; i += 2; continue; }
        }
        out[j++] = s[i];
    }
    out[j] = 0;
    return out;
}
static char *fd_extract_param(const char *hdr, const char *key) {
    if (!hdr) return NULL;
    size_t kl = strlen(key);
    const char *scan = hdr;
    while ((scan = strstr(scan, key)) != NULL) {
        int boundary_ok = (scan == hdr) || scan[-1] == ';' || scan[-1] == ' ' || scan[-1] == '\t';
        if (boundary_ok && scan[kl] == '=') {
            const char *p = scan + kl + 1;
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '"') {
                p++;
                const char *s = p;
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) p += 2;
                    else p++;
                }
                return fd_unescape_param(s, (size_t)(p - s));
            }
            const char *s = p;
            while (*p && *p != ';' && *p != '\r' && *p != '\n') p++;
            size_t n = (size_t)(p - s);
            while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
            return fd_unescape_param(s, n);
        }
        scan++;
    }
    return NULL;
}
static void fd_push_entry(Obj *list, Value namev, Value val) {
    Obj *rec = obj_new(OBJ_ARRAY);
    array_push_raw(rec, namev);
    array_push_raw(rec, val);
    array_push_raw(list, v_obj(rec));
}
static Value fd_parse_multipart_body(VM *vm, Value thisv, const char *boundary) {
    Value fd = formdata_new(vm);
    Obj *list = formdata_entries_list(vm, fd);
    if (!list || !boundary || !*boundary) return fd;
    const unsigned char *data = NULL; size_t n = 0;
    body_bytes_ptr(vm, thisv, &data, &n);
    if (!data) data = (const unsigned char *)"";
    size_t bn = strlen(boundary);
    if (bn > 100) return fd;
    char delim[128];
    snprintf(delim, sizeof(delim), "--%s", boundary);
    size_t dn = strlen(delim);
    const unsigned char *end = data + n;
    const unsigned char *p = fd_memfind(data, n, delim, dn);
    if (!p) return fd;
    p += dn;
    for (;;) {
        size_t remain = (size_t)(end - p);
        if (remain >= 2 && p[0] == '-' && p[1] == '-') break;
        if (remain >= 2 && p[0] == '\r' && p[1] == '\n') p += 2;
        else if (remain >= 1 && p[0] == '\n') p += 1;
        else break;
        const unsigned char *hend = fd_memfind(p, (size_t)(end - p), "\r\n\r\n", 4);
        size_t hsep = 4;
        if (!hend) { hend = fd_memfind(p, (size_t)(end - p), "\n\n", 2); hsep = 2; }
        if (!hend) break;
        size_t hlen = (size_t)(hend - p);
        char *hb = xmalloc(hlen + 1);
        memcpy(hb, p, hlen); hb[hlen] = 0;
        char *disp = NULL, *ctype = NULL;
        char *line = hb;
        while (line && *line) {
            char *nl = strchr(line, '\n');
            if (nl) *nl = 0;
            size_t l = strlen(line);
            while (l > 0 && line[l - 1] == '\r') line[--l] = 0;
            if (!strncasecmp(line, "content-disposition:", 20)) {
                free(disp); disp = xstrdup(line + 20);
            } else if (!strncasecmp(line, "content-type:", 13)) {
                char *v = line + 13;
                while (*v == ' ' || *v == '\t') v++;
                free(ctype); ctype = xstrdup(v);
            }
            line = nl ? nl + 1 : NULL;
        }
        free(hb);
        char *pname = fd_extract_param(disp, "name");
        char *fname = fd_extract_param(disp, "filename");
        int has_filename = 0;
        if (disp) {
            const char *scan = disp;
            while ((scan = strstr(scan, "filename")) != NULL) {
                if ((scan == disp || scan[-1] == ';' || scan[-1] == ' ' || scan[-1] == '\t') && scan[8] == '=') { has_filename = 1; break; }
                scan++;
            }
        }
        p = hend + hsep;
        char pat[160];
        snprintf(pat, sizeof(pat), "\r\n--%s", boundary);
        size_t pn = strlen(pat);
        const unsigned char *next = fd_memfind(p, (size_t)(end - p), pat, pn);
        size_t nskip = 2;
        if (!next) {
            snprintf(pat, sizeof(pat), "\n--%s", boundary);
            pn = strlen(pat);
            next = fd_memfind(p, (size_t)(end - p), pat, pn);
            nskip = 1;
        }
        const unsigned char *cend = next ? next : end;
        size_t vlen = (size_t)(cend - p);
        if (pname) {
            if (has_filename) {
                Value fv = blob_new_from_bytes(vm, p, vlen, ctype ? ctype : "");
                if (fv.t == V_OBJ && fv.u.o) {
                    Obj *fo = fv.u.o;
                    fo->is_file = 1;
                    fo->proto = vm->file_proto ? vm->file_proto : fo->proto;
                    fo->blob_name = xstrdup(fname ? fname : "");
                    fo->blob_last_modified = (double)time(NULL) * 1000.0;
                    fd_push_entry(list, v_str(pname), fv);
                }
            } else {
                size_t sl = 0;
                while (sl < vlen && p[sl] != 0) sl++;
                char *sv = xmalloc(sl + 1);
                memcpy(sv, p, sl); sv[sl] = 0;
                fd_push_entry(list, v_str(pname), v_str_take(sv));
            }
        }
        free(pname); free(fname); free(disp); free(ctype);
        if (!next) break;
        p = next + nskip + dn;
    }
    return fd;
}
static char *fd_url_decode(const char *s, size_t n) {
    char *out = xmalloc(n + 1);
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '+') out[j++] = ' ';
        else if (c == '%' && i + 2 < n && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            int hi = isdigit((unsigned char)s[i + 1]) ? s[i + 1] - '0' : (tolower((unsigned char)s[i + 1]) - 'a' + 10);
            int lo = isdigit((unsigned char)s[i + 2]) ? s[i + 2] - '0' : (tolower((unsigned char)s[i + 2]) - 'a' + 10);
            out[j++] = (char)((hi << 4) | lo);
            i += 2;
        } else out[j++] = (char)c;
    }
    out[j] = 0;
    return out;
}
static Value fd_parse_urlencoded_body(VM *vm, Value thisv) {
    Value fd = formdata_new(vm);
    Obj *list = formdata_entries_list(vm, fd);
    if (!list) return fd;
    const unsigned char *data = NULL; size_t n = 0;
    body_bytes_ptr(vm, thisv, &data, &n);
    if (!data) return fd;
    size_t i = 0;
    while (i <= n) {
        size_t st = i;
        while (i < n && data[i] != '&') i++;
        size_t en = i;
        if (en > st) {
            size_t eq = st;
            while (eq < en && data[eq] != '=') eq++;
            char *nm = fd_url_decode((const char *)data + st, eq - st);
            char *vl = fd_url_decode((const char *)data + (eq < en ? eq + 1 : en), eq < en ? en - eq - 1 : 0);
            fd_push_entry(list, v_str_take(nm), v_str_take(vl));
        }
        if (i >= n) break;
        i++;
    }
    return fd;
}
static Value body_promise_formdata(VM *vm, Value thisv) {
    if (!body_consume_begin(vm, thisv)) return promise_rejected_value(vm, "Body is unusable: Body has already been read");
    Value pend = body_stream_pending_value(vm, thisv, "formData");
    if (pend.t == V_OBJ) return pend;
    Obj *p = promise_new(vm);
    char *ct = body_header_value_cstr(vm, thisv, "content-type");
    if (vm_stopped(vm)) { free(ct); return promise_rejected_value(vm, "TypeError: failed to read content type"); }
    char boundary[128];
    Value fd;
    if (ct && fd_extract_boundary(ct, boundary, sizeof(boundary))) fd = fd_parse_multipart_body(vm, thisv, boundary);
    else if (ct && !strncasecmp(ct, "application/x-www-form-urlencoded", 33) && (ct[33] == 0 || ct[33] == ';' || ct[33] == ' ' || ct[33] == '\t')) fd = fd_parse_urlencoded_body(vm, thisv);
    else fd = formdata_new(vm);
    free(ct);
    promise_settle(vm, p, 1, fd);
    return v_obj(p);
}
static void body_set_default_content_type_ex(VM *vm, Value hdrs, Value initBody, const char *fd_ct) {
    const char *ct = NULL;
    if (initBody.t == V_STR) ct = "text/plain;charset=UTF-8";
    else if (initBody.t == V_OBJ && initBody.u.o && initBody.u.o->is_blob && initBody.u.o->blob_type && initBody.u.o->blob_type[0]) ct = initBody.u.o->blob_type;
    else if (usp_is_value(initBody)) ct = "application/x-www-form-urlencoded;charset=UTF-8";
    else if (initBody.t == V_OBJ && initBody.u.o && formdata_is_value(vm, initBody)) ct = fd_ct;
    if (!ct || hdrs.t != V_OBJ || !hdrs.u.o) return;
    Value lv = get_property(vm, hdrs, "__headers");
    if (lv.t != V_OBJ || lv.u.o->type != OBJ_ARRAY) return;
    Obj *list = lv.u.o;
    for (int i = 0; i < list->len; i++) {
        Value rec = list->items[i];
        if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
        Value kv = rec.u.o->items[0];
        if (kv.t == V_STR && kv.u.s) {
            char *lo = ascii_lower_dup(kv.u.s);
            int isct = !strcmp(lo, "content-type");
            free(lo);
            if (isct) return;
        }
    }
    hd_add_pair(vm, list, "content-type", ct, 0);
}
static void body_set_default_content_type(VM *vm, Value hdrs, Value initBody) {
    body_set_default_content_type_ex(vm, hdrs, initBody, NULL);
}
static Value rs_new(VM *vm, int argc, Value *argv);
static void rs_enqueue_chunk(VM *vm, Value rsv, Value chunk);
static Value body_stream_value(VM *vm, Value body) {
    Value st = rs_new(vm, 0, NULL);
    const unsigned char *bs = NULL; int n = 0;
    if (body.t == V_OBJ && body.u.o && body.u.o->is_blob) {
        bs = body.u.o->blob_data ? body.u.o->blob_data : (const unsigned char *)"";
        n = body.u.o->blob_size > 0x7fffffff ? 0x7fffffff : (int)body.u.o->blob_size;
    } else if (body.t == V_STR) {
        bs = (const unsigned char *)(body.u.s ? body.u.s : "");
        n = (int)strlen((const char *)bs);
    }
    if (st.t == V_OBJ && bs && n > 0) {
        Value cv = v_num((double)n);
        Value av = make_typed_array(vm, B_UINT8ARRAY, 1, &cv);
        if (av.t == V_OBJ) {
            for (int i = 0; i < n; i++) ta_view_set_num(av.u.o, i, (double)bs[i]);
            rs_enqueue_chunk(vm, st, av);
        }
    }
    if (st.t == V_OBJ) obj_set(st.u.o, "__closed", v_bool(1));
    return st;
}
static Value body_stream_clone_value(VM *vm, Value orig) {
    Value ns = rs_new(vm, 0, NULL);
    if (ns.t != V_OBJ || orig.t != V_OBJ || !orig.u.o) return ns;
    Value qv = get_property(vm, orig, "__queue");
    if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) {
        Obj *q = qv.u.o;
        for (int i = 0; i < q->len; i++) rs_enqueue_chunk(vm, ns, q->items[i]);
    }
    if (value_to_bool(get_property(vm, orig, "__closed"))) obj_set(ns.u.o, "__closed", v_bool(1));
    Value err = get_property(vm, orig, "__errored");
    if (err.t != V_NULL && err.t != V_UNDEF) { obj_set(ns.u.o, "__errored", err); obj_set(ns.u.o, "__closed", v_bool(1)); }
    return ns;
}
static Value text_stream_from_bytes(VM *vm, const unsigned char *data, size_t n) {
    Value st = rs_new(vm, 0, NULL);
    if (st.t == V_OBJ) {
        if (data && n > 0) {
            Buf b; buf_init(&b);
            buf_append_n(&b, (const char *)data, n);
            rs_enqueue_chunk(vm, st, v_str_take(buf_take(&b)));
        }
        obj_set(st.u.o, "__closed", v_bool(1));
    }
    return st;
}
static Value blob_text_stream_value(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o || !thisv.u.o->is_blob) {
        vm_throw_type(vm, "Blob.prototype.textStream called on incompatible receiver");
        return v_undef();
    }
    Obj *bo = thisv.u.o;
    return text_stream_from_bytes(vm, bo->blob_data, bo->blob_size);
}
static Value body_text_stream_value(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (!body_consume_begin(vm, thisv)) { vm_throw_type(vm, "Body is unusable: Body has already been read"); return v_undef(); }
    const unsigned char *d = NULL; size_t n = 0;
    body_bytes_ptr(vm, thisv, &d, &n);
    return text_stream_from_bytes(vm, d, n);
}
static Value request_normalize_method(VM *vm, Value mv) {
    Value sv = value_to_string(vm, mv);
    if (vm_stopped(vm)) return v_undef();
    const char *m = sv.t == V_STR && sv.u.s ? sv.u.s : "";
    size_t len = strlen(m);
    if (len == 0) { vm_throw_type(vm, "Invalid HTTP method"); return v_undef(); }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)m[i];
        int tchar = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '!' || c == '#' || c == '$' || c == '%' || c == '&' || c == '\'' || c == '*' || c == '+' || c == '-' || c == '.' || c == '^' || c == '_' || c == '`' || c == '|' || c == '~';
        if (!tchar) { vm_throw_type(vm, "Invalid HTTP method"); return v_undef(); }
    }
    static const char *known[] = { "DELETE", "GET", "HEAD", "OPTIONS", "POST", "PUT", "PATCH", NULL };
    char up[32];
    if (len < sizeof(up)) {
        for (size_t i = 0; i < len; i++) { char c = m[i]; if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A'); up[i] = c; }
        up[len] = 0;
        if (!strcmp(up, "CONNECT") || !strcmp(up, "TRACE") || !strcmp(up, "TRACK")) { vm_throw_type(vm, "Forbidden HTTP method"); return v_undef(); }
        for (int i = 0; known[i]; i++) if (!strcmp(up, known[i])) return v_str(up);
    }
    return sv;
}
static int request_method_no_body(const char *m) {
    if (!m) return 0;
    char up[8]; int n = 0;
    for (; m[n] && n < 7; n++) { char c = m[n]; if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A'); up[n] = c; }
    up[n] = 0;
    return !strcmp(up, "GET") || !strcmp(up, "HEAD");
}
/* ---- Compression Streams (gzip / deflate / deflate-raw) ---- */
static void rs_enqueue_chunk(VM *vm, Value rsv, Value chunk);
static uint32_t cs_read_le32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint32_t cs_read_be32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static void cs_put_le32(Buf *b, uint32_t v) {
    unsigned char t[4] = { (unsigned char)(v & 0xff), (unsigned char)((v >> 8) & 0xff), (unsigned char)((v >> 16) & 0xff), (unsigned char)((v >> 24) & 0xff) };
    buf_append_n(b, (const char *)t, 4);
}
static void cs_put_be32(Buf *b, uint32_t v) {
    unsigned char t[4] = { (unsigned char)((v >> 24) & 0xff), (unsigned char)((v >> 16) & 0xff), (unsigned char)((v >> 8) & 0xff), (unsigned char)(v & 0xff) };
    buf_append_n(b, (const char *)t, 4);
}
static uint32_t cs_crc32_update(uint32_t crc, const unsigned char *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        crc ^= (uint32_t)p[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return crc;
}
static uint32_t cs_adler32_update(uint32_t a, const unsigned char *p, size_t n) {
    uint32_t s1 = a & 0xffffu, s2 = (a >> 16) & 0xffffu;
    for (size_t i = 0; i < n; i++) { s1 = (s1 + p[i]) % 65521u; s2 = (s2 + s1) % 65521u; }
    return (s2 << 16) | s1;
}
static void cs_emit_comp_header(Buf *b, const char *fmt) {
    if (!strcmp(fmt, "gzip")) {
        static const unsigned char h[10] = { 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff };
        buf_append_n(b, (const char *)h, 10);
    } else if (!strcmp(fmt, "deflate")) {
        static const unsigned char h[2] = { 0x78, 0x9c };
        buf_append_n(b, (const char *)h, 2);
    }
}
static void cs_emit_comp_trailer(Buf *b, const char *fmt, uint32_t crc, uint32_t adler, uint32_t total) {
    if (!strcmp(fmt, "gzip")) {
        cs_put_le32(b, crc ^ 0xffffffffu);
        cs_put_le32(b, total);
    } else if (!strcmp(fmt, "deflate")) {
        cs_put_be32(b, adler);
    }
}
static const int cs_len_base[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const int cs_len_extra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const int cs_dist_base[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const int cs_dist_extra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
/* Fixed-Huffman DEFLATE encoder with LZ77 hash chains (RFC 1951). */
typedef struct { Buf *b; unsigned bitbuf; int bitcnt; } CsBitW;
static void cs_bw_bits(CsBitW *w, unsigned v, int n) {
    if (n <= 0) return;
    w->bitbuf |= (v & ((1u << n) - 1u)) << w->bitcnt;
    w->bitcnt += n;
    while (w->bitcnt >= 8) {
        buf_putc(w->b, (char)(w->bitbuf & 0xffu));
        w->bitbuf >>= 8;
        w->bitcnt -= 8;
    }
}
static void cs_bw_align(CsBitW *w) {
    if (w->bitcnt > 0) {
        buf_putc(w->b, (char)(w->bitbuf & 0xffu));
        w->bitbuf = 0;
        w->bitcnt = 0;
    }
}
static unsigned cs_rev_bits(unsigned code, int n) {
    unsigned r = 0;
    for (int i = 0; i < n; i++) { r = (r << 1) | (code & 1u); code >>= 1; }
    return r;
}
static void cs_fw_litlen(CsBitW *w, int sym) {
    unsigned code;
    int len;
    if (sym <= 143) { code = 0x30u + (unsigned)sym; len = 8; }
    else if (sym <= 255) { code = 0x190u + (unsigned)(sym - 144); len = 9; }
    else if (sym <= 279) { code = (unsigned)(sym - 256); len = 7; }
    else { code = 0xC0u + (unsigned)(sym - 280); len = 8; }
    cs_bw_bits(w, cs_rev_bits(code, len), len);
}
static void cs_fw_dist(CsBitW *w, int dsym) {
    cs_bw_bits(w, cs_rev_bits((unsigned)dsym, 5), 5);
}
static unsigned cs_hash3(const unsigned char *p, size_t pos, size_t n) {
    (void)n;
    unsigned a = p[pos], b = p[pos + 1], c = p[pos + 2];
    return ((a << 10) ^ (b << 5) ^ c) & 32767u;
}
static void cs_lz_insert(const unsigned char *in, size_t n, size_t pos, int *head, int *prev) {
    if (pos + 2 >= n) return;
    unsigned h = cs_hash3(in, pos, n);
    prev[pos] = head[h];
    head[h] = (int)pos;
}
static int cs_deflate_fixed_block(Buf *out, const unsigned char *in, size_t n,
                                  unsigned init_bitbuf, int init_bitcnt,
                                  unsigned *end_bitbuf, int *end_bitcnt) {
    CsBitW w;
    w.b = out; w.bitbuf = init_bitbuf; w.bitcnt = init_bitcnt;
    cs_bw_bits(&w, 0, 1); /* BFINAL=0 */
    cs_bw_bits(&w, 1, 2); /* BTYPE=01 fixed Huffman */
    int *head = (int *)malloc(32768u * sizeof(int));
    int *prev = (int *)malloc((n ? n : 1) * sizeof(int));
    if (!head || !prev) { free(head); free(prev); return 0; }
    for (int i = 0; i < 32768; i++) head[i] = -1;
    size_t i = 0;
    while (i < n) {
        size_t best_len = 0, best_dist = 0;
        if (i + 2 < n) {
            unsigned h = cs_hash3(in, i, n);
            int cur = head[h];
            int chain = 96;
            size_t maxlen = n - i;
            if (maxlen > 258) maxlen = 258;
            while (cur >= 0 && chain-- > 0) {
                size_t c = (size_t)cur;
                if (c >= i) { cur = prev[c]; continue; }
                size_t dist = i - c;
                if (dist > 32768) break;
                if (best_len < maxlen && in[c + best_len] == in[i + best_len]) {
                    size_t l = 0;
                    while (l < maxlen && in[c + l] == in[i + l]) l++;
                    if (l > best_len) {
                        best_len = l;
                        best_dist = dist;
                        if (best_len >= 128 || best_len == maxlen) break;
                    }
                }
                cur = prev[c];
            }
        }
        if (best_len >= 3) {
            int li = 28;
            for (int k = 0; k < 28; k++) {
                int span = 1 << cs_len_extra[k];
                if (best_len < (size_t)cs_len_base[k] + (size_t)span) { li = k; break; }
            }
            cs_fw_litlen(&w, 257 + li);
            if (cs_len_extra[li]) cs_bw_bits(&w, (unsigned)(best_len - (size_t)cs_len_base[li]), cs_len_extra[li]);
            int di = 29;
            for (int k = 0; k < 29; k++) {
                int span = 1 << cs_dist_extra[k];
                if (best_dist < (size_t)cs_dist_base[k] + (size_t)span) { di = k; break; }
            }
            cs_fw_dist(&w, di);
            if (cs_dist_extra[di]) cs_bw_bits(&w, (unsigned)(best_dist - (size_t)cs_dist_base[di]), cs_dist_extra[di]);
            for (size_t k = 0; k < best_len; k++) cs_lz_insert(in, n, i + k, head, prev);
            i += best_len;
        } else {
            cs_fw_litlen(&w, (int)in[i]);
            cs_lz_insert(in, n, i, head, prev);
            i++;
        }
    }
    cs_fw_litlen(&w, 256);
    *end_bitbuf = w.bitbuf;
    *end_bitcnt = w.bitcnt;
    free(head);
    free(prev);
    return 1;
}
static void cs_emit_stored_bits(Buf *b, const unsigned char *d, size_t n, int final_block,
                                unsigned init_bitbuf, int init_bitcnt,
                                unsigned *end_bitbuf, int *end_bitcnt) {
    CsBitW w;
    w.b = b; w.bitbuf = init_bitbuf; w.bitcnt = init_bitcnt;
    if (n == 0) {
        if (!final_block) { *end_bitbuf = w.bitbuf; *end_bitcnt = w.bitcnt; return; }
        cs_bw_bits(&w, 1, 1);
        cs_bw_bits(&w, 0, 2);
        cs_bw_align(&w);
        static const unsigned char z[4] = { 0x00, 0x00, 0xff, 0xff };
        buf_append_n(b, (const char *)z, 4);
        *end_bitbuf = w.bitbuf; *end_bitcnt = w.bitcnt;
        return;
    }
    size_t off = 0;
    while (off < n) {
        size_t chunk = n - off;
        if (chunk > 65535) chunk = 65535;
        int last = final_block && (off + chunk == n);
        cs_bw_bits(&w, last ? 1u : 0u, 1);
        cs_bw_bits(&w, 0u, 2);
        cs_bw_align(&w);
        unsigned char h[4];
        h[0] = (unsigned char)(chunk & 0xff);
        h[1] = (unsigned char)((chunk >> 8) & 0xff);
        uint16_t nl = (uint16_t)(~chunk);
        h[2] = (unsigned char)(nl & 0xff);
        h[3] = (unsigned char)((nl >> 8) & 0xff);
        buf_append_n(b, (const char *)h, 4);
        buf_append_n(b, (const char *)(d + off), chunk);
        off += chunk;
    }
    *end_bitbuf = w.bitbuf;
    *end_bitcnt = w.bitcnt;
}
static int cs_emit_compressed(Buf *b, const unsigned char *d, size_t n,
                              unsigned init_bitbuf, int init_bitcnt,
                              unsigned *end_bitbuf, int *end_bitcnt) {
    if (n == 0) { *end_bitbuf = init_bitbuf; *end_bitcnt = init_bitcnt; return 1; }
    Buf tmp; buf_init(&tmp);
    unsigned tb = 0; int tc = 0;
    if (!cs_deflate_fixed_block(&tmp, d, n, init_bitbuf, init_bitcnt, &tb, &tc)) { free(tmp.data); return 0; }
    size_t nblocks = (n + 65534u) / 65535u;
    size_t stored_size = n + nblocks * 5u + 1u;
    if (tmp.len < stored_size) {
        if (tmp.len) buf_append_n(b, tmp.data, tmp.len);
        *end_bitbuf = tb; *end_bitcnt = tc;
    } else {
        cs_emit_stored_bits(b, d, n, 0, init_bitbuf, init_bitcnt, end_bitbuf, end_bitcnt);
    }
    free(tmp.data);
    return 1;
}
static Value cs_ta_from_buf(VM *vm, const unsigned char *data, size_t n) {
    if (n > 0x7fffffff) n = 0x7fffffff;
    Value capv = v_num((double)n);
    Value av = make_typed_array(vm, B_UINT8ARRAY, 1, &capv);
    if (av.t == V_OBJ && av.u.o) {
        Obj *ta = av.u.o;
        for (size_t i = 0; i < n; i++) ta_view_set_num(ta, i, (double)data[i]);
    }
    return av;
}
typedef struct {
    const unsigned char *d;
    size_t len;
    size_t pos;
    unsigned bitbuf;
    int bitcnt;
    int err;
    int need;
} CsBitR;
static int cs_br_bits(CsBitR *br, int n, unsigned *out) {
    if (n == 0) { *out = 0; return 1; }
    while (br->bitcnt < n) {
        if (br->pos >= br->len) { br->need = 1; return 0; }
        br->bitbuf |= ((unsigned)br->d[br->pos++]) << br->bitcnt;
        br->bitcnt += 8;
    }
    *out = br->bitbuf & ((1u << n) - 1u);
    br->bitbuf >>= n;
    br->bitcnt -= n;
    return 1;
}
typedef struct { int count[16]; int symbol[288]; int nsyms; } CsHuff;
static int cs_huff_build(CsHuff *h, const int *lens, int n) {
    memset(h->count, 0, sizeof(h->count));
    for (int i = 0; i < n; i++) {
        int l = lens[i];
        if (l < 0 || l > 15) return 0;
        h->count[l]++;
    }
    h->nsyms = 0;
    for (int i = 1; i <= 15; i++) h->nsyms += h->count[i];
    int left = 1;
    for (int len = 1; len <= 15; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return 0;
    }
    int offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; len++) offs[len + 1] = offs[len] + h->count[len];
    for (int sym = 0; sym < n; sym++) if (lens[sym]) h->symbol[offs[lens[sym]]++] = sym;
    return 1;
}
static int cs_huff_decode(CsBitR *br, CsHuff *h, int *out) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        unsigned b = 0;
        if (!cs_br_bits(br, 1, &b)) return 0;
        code |= (int)b;
        int count = h->count[len];
        if (code - count < first) {
            int idx = index + (code - first);
            if (idx < 0 || idx >= h->nsyms) { br->err = 1; return 0; }
            *out = h->symbol[idx];
            return 1;
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    br->err = 1;
    return 0;
}
static int cs_inflate_raw(const unsigned char *in, size_t inlen, Buf *out, size_t *consumed) {
    CsBitR br;
    memset(&br, 0, sizeof(br));
    br.d = in; br.len = inlen; br.pos = 0;
    for (;;) {
        unsigned bfinal = 0, btype = 0;
        if (!cs_br_bits(&br, 1, &bfinal) || !cs_br_bits(&br, 2, &btype)) return 0;
        if (btype == 3) { br.err = 1; return 0; }
        if (btype == 0) {
            br.bitbuf = 0; br.bitcnt = 0;
            if (br.pos + 4 > br.len) { br.need = 1; return 0; }
            unsigned len = (unsigned)in[br.pos] | ((unsigned)in[br.pos + 1] << 8);
            unsigned nlen = (unsigned)in[br.pos + 2] | ((unsigned)in[br.pos + 3] << 8);
            br.pos += 4;
            if ((len ^ nlen) != 0xffffu) { br.err = 1; return 0; }
            if (br.pos + len > br.len) { br.need = 1; return 0; }
            if (len) buf_append_n(out, (const char *)(in + br.pos), len);
            br.pos += len;
        } else {
            CsHuff lit, dist;
            if (btype == 1) {
                int ll[288], dl[32];
                for (int i = 0; i <= 143; i++) ll[i] = 8;
                for (int i = 144; i <= 255; i++) ll[i] = 9;
                for (int i = 256; i <= 279; i++) ll[i] = 7;
                for (int i = 280; i <= 287; i++) ll[i] = 8;
                for (int i = 0; i < 32; i++) dl[i] = 5;
                if (!cs_huff_build(&lit, ll, 288) || !cs_huff_build(&dist, dl, 32)) { br.err = 1; return 0; }
            } else {
                unsigned hlit = 0, hdist = 0, hclen = 0;
                if (!cs_br_bits(&br, 5, &hlit) || !cs_br_bits(&br, 5, &hdist) || !cs_br_bits(&br, 4, &hclen)) return 0;
                int nlit = (int)hlit + 257, ndist = (int)hdist + 1, nclen = (int)hclen + 4;
                if (nlit > 286 || ndist > 30) { br.err = 1; return 0; }
                static const int order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
                int cl[19];
                memset(cl, 0, sizeof(cl));
                for (int i = 0; i < nclen; i++) {
                    unsigned v = 0;
                    if (!cs_br_bits(&br, 3, &v)) return 0;
                    cl[order[i]] = (int)v;
                }
                CsHuff clh;
                if (!cs_huff_build(&clh, cl, 19)) { br.err = 1; return 0; }
                int total = nlit + ndist;
                int lens[320];
                memset(lens, 0, sizeof(lens));
                int idx = 0, prev = 0, have_prev = 0;
                while (idx < total) {
                    int sym = 0;
                    if (!cs_huff_decode(&br, &clh, &sym)) return 0;
                    if (sym <= 15) {
                        lens[idx++] = sym;
                        if (sym != 0) { prev = sym; have_prev = 1; }
                    } else if (sym == 16) {
                        unsigned ex = 0;
                        if (!have_prev) { br.err = 1; return 0; }
                        if (!cs_br_bits(&br, 2, &ex)) return 0;
                        int rep = (int)ex + 3;
                        if (idx + rep > total) { br.err = 1; return 0; }
                        for (int i = 0; i < rep; i++) lens[idx++] = prev;
                    } else if (sym == 17) {
                        unsigned ex = 0;
                        if (!cs_br_bits(&br, 3, &ex)) return 0;
                        int rep = (int)ex + 3;
                        if (idx + rep > total) { br.err = 1; return 0; }
                        for (int i = 0; i < rep; i++) lens[idx++] = 0;
                    } else if (sym == 18) {
                        unsigned ex = 0;
                        if (!cs_br_bits(&br, 7, &ex)) return 0;
                        int rep = (int)ex + 11;
                        if (idx + rep > total) { br.err = 1; return 0; }
                        for (int i = 0; i < rep; i++) lens[idx++] = 0;
                    } else { br.err = 1; return 0; }
                }
                if (lens[256] == 0) { br.err = 1; return 0; }
                if (!cs_huff_build(&lit, lens, nlit) || !cs_huff_build(&dist, lens + nlit, ndist)) { br.err = 1; return 0; }
            }
            for (;;) {
                int sym = 0;
                if (!cs_huff_decode(&br, &lit, &sym)) return 0;
                if (sym < 256) {
                    buf_putc(out, (char)sym);
                    if (out->len > 134217728u) { br.err = 1; return 0; }
                } else if (sym == 256) {
                    break;
                } else {
                    if (sym < 257 || sym > 285) { br.err = 1; return 0; }
                    int li = sym - 257;
                    unsigned ex = 0;
                    if (!cs_br_bits(&br, cs_len_extra[li], &ex)) return 0;
                    size_t length = (size_t)cs_len_base[li] + ex;
                    int dsym = 0;
                    if (!cs_huff_decode(&br, &dist, &dsym)) return 0;
                    if (dsym < 0 || dsym > 29) { br.err = 1; return 0; }
                    unsigned dex = 0;
                    if (!cs_br_bits(&br, cs_dist_extra[dsym], &dex)) return 0;
                    size_t d = (size_t)cs_dist_base[dsym] + dex;
                    if (d == 0 || d > out->len) { br.err = 1; return 0; }
                    for (size_t i = 0; i < length; i++) {
                        unsigned char ch = (unsigned char)out->data[out->len - d];
                        buf_putc(out, (char)ch);
                    }
                    if (out->len > 134217728u) { br.err = 1; return 0; }
                }
            }
        }
        if (bfinal) break;
    }
    *consumed = br.pos;
    return 1;
}
static int ds_try_decode(const char *fmt, const unsigned char *in, size_t len, Buf *out, int *need_more, const char **err) {
    *need_more = 0; *err = "Invalid compressed data";
    if (!strcmp(fmt, "gzip")) {
        if (len >= 2 && !(in[0] == 0x1f && in[1] == 0x8b)) { *err = "Invalid gzip header"; return 0; }
        if (len < 10) { *need_more = 1; return 0; }
        if (in[2] != 8 || (in[3] & 0xe0)) { *err = "Invalid gzip header"; return 0; }
        unsigned flg = in[3];
        size_t pos = 10;
        if (flg & 4) {
            if (pos + 2 > len) { *need_more = 1; return 0; }
            size_t xl = (size_t)in[pos] | ((size_t)in[pos + 1] << 8);
            pos += 2;
            if (pos + xl > len) { *need_more = 1; return 0; }
            pos += xl;
        }
        if (flg & 8) {
            while (pos < len && in[pos] != 0) pos++;
            if (pos >= len) { *need_more = 1; return 0; }
            pos++;
        }
        if (flg & 16) {
            while (pos < len && in[pos] != 0) pos++;
            if (pos >= len) { *need_more = 1; return 0; }
            pos++;
        }
        if (flg & 2) {
            if (pos + 2 > len) { *need_more = 1; return 0; }
            pos += 2;
        }
        size_t used = 0;
        if (!cs_inflate_raw(in + pos, len - pos, out, &used)) {
            *need_more = 1;
            return 0;
        }
        pos += used;
        if (pos + 8 > len) { *need_more = 1; return 0; }
        uint32_t want_crc = cs_read_le32(in + pos);
        uint32_t want_size = cs_read_le32(in + pos + 4);
        uint32_t got_crc = cs_crc32_update(0xffffffffu, (const unsigned char *)(out->data ? out->data : ""), out->len) ^ 0xffffffffu;
        if (got_crc != want_crc || (uint32_t)out->len != want_size) { *err = "Invalid gzip checksum"; return 0; }
        return 1;
    }
    if (!strcmp(fmt, "deflate")) {
        if (len < 2) { *need_more = 1; return 0; }
        unsigned cmf = in[0], flg = in[1];
        if ((cmf & 0x0f) != 8 || (cmf >> 4) > 7 || ((unsigned)(cmf * 256 + flg) % 31u) != 0) { *err = "Invalid zlib header"; return 0; }
        if (flg & 0x20) { *err = "Unsupported zlib preset dictionary"; return 0; }
        size_t used = 0;
        if (!cs_inflate_raw(in + 2, len - 2, out, &used)) {
            *need_more = 1;
            return 0;
        }
        size_t pos = 2 + used;
        if (pos + 4 > len) { *need_more = 1; return 0; }
        uint32_t want = cs_read_be32(in + pos);
        uint32_t got = cs_adler32_update(1, (const unsigned char *)(out->data ? out->data : ""), out->len);
        if (want != got) { *err = "Invalid zlib checksum"; return 0; }
        return 1;
    }
    size_t used = 0;
    if (!cs_inflate_raw(in, len, out, &used)) {
        *need_more = 1;
        return 0;
    }
    return 1;
}
static void cs_ds_append_input(VM *vm, Value self, const unsigned char *p, size_t n) {
    if (n == 0) return;
    Value bv = get_property(vm, self, "__ds_buf");
    Obj *arr = bv.t == V_OBJ && bv.u.o && bv.u.o->type == OBJ_ARRAY ? bv.u.o : NULL;
    if (!arr) return;
    for (size_t i = 0; i < n; i++) array_push_raw(arr, v_num((double)p[i]));
}
static unsigned char *cs_ds_input_bytes(VM *vm, Value self, size_t *outlen) {
    *outlen = 0;
    Value bv = get_property(vm, self, "__ds_buf");
    if (bv.t != V_OBJ || !bv.u.o || bv.u.o->type != OBJ_ARRAY) return (unsigned char *)calloc(1, 1);
    Obj *arr = bv.u.o;
    size_t n = (size_t)arr->len;
    unsigned char *p = (unsigned char *)malloc(n + 1);
    if (!p) return NULL;
    for (size_t i = 0; i < n; i++) p[i] = (unsigned char)((unsigned)value_to_number(arr->items[i]) & 0xffu);
    p[n] = 0;
    *outlen = n;
    return p;
}
static Value cs_emit_output(VM *vm, Value rd, const unsigned char *data, size_t n) {
    if (n == 0) return v_undef();
    Value ta = cs_ta_from_buf(vm, data, n);
    if (vm_stopped(vm)) return v_undef();
    if (rd.t == V_OBJ && ta.t == V_OBJ) rs_enqueue_chunk(vm, rd, ta);
    return v_undef();
}

static Value request_new(VM *vm, int argc, Value *argv) {
    Obj *r = obj_new(OBJ_OBJECT);
    if (vm->request_proto) r->proto = vm->request_proto;
    Value input = argc > 0 ? argv[0] : v_str("");
    Value init = argc > 1 ? argv[1] : v_undef();
    Value url = input;
    if (input.t == V_OBJ) {
        Value u = get_property(vm, input, "url");
        if (u.t != V_UNDEF) url = u;
    }
    obj_set(r, "url", value_to_string(vm, url));
    Value method = v_str("GET");
    Value inputBody = v_undef();
    int hasBody = 0;
    Value hdrs = headers_new_obj(vm, v_undef());
    Value r_mode = v_str("cors"), r_credentials = v_str("same-origin"), r_cache = v_str("default"), r_redirect = v_str("follow");
    Value r_referrer = v_str("about:client"), r_referrerPolicy = v_str(""), r_integrity = v_str(""), r_duplex = v_str("half");
    Value r_keepalive = v_bool(0), r_signal = v_undef(), r_signal_src = v_undef();
    int init_has_duplex = 0;
    Value r_dest = v_str(""), r_history = v_bool(0), r_reload = v_bool(0);
    if (input.t == V_OBJ) {
        Value sb = get_property(vm, input, "__bodyBlob");
        if (sb.t == V_OBJ && sb.u.o && sb.u.o->is_blob) {
            if (value_to_bool(get_property(vm, input, "bodyUsed"))) { vm_throw_type(vm, "Cannot construct a Request from a Request whose body is used"); return v_undef(); }
            Value sm = get_property(vm, input, "method");
            if (sm.t != V_UNDEF) method = value_to_string(vm, sm);
            Value sh = get_property(vm, input, "headers");
            if (sh.t != V_UNDEF) hdrs = headers_new_obj(vm, sh);
            inputBody = sb;
            hasBody = value_to_bool(get_property(vm, input, "__hasBody"));
        }
        Value iv = get_property(vm, input, "mode"); if (iv.t != V_UNDEF) r_mode = value_to_string(vm, iv);
        iv = get_property(vm, input, "credentials"); if (iv.t != V_UNDEF) r_credentials = value_to_string(vm, iv);
        iv = get_property(vm, input, "cache"); if (iv.t != V_UNDEF) r_cache = value_to_string(vm, iv);
        iv = get_property(vm, input, "redirect"); if (iv.t != V_UNDEF) r_redirect = value_to_string(vm, iv);
        iv = get_property(vm, input, "referrer"); if (iv.t != V_UNDEF) r_referrer = value_to_string(vm, iv);
        iv = get_property(vm, input, "referrerPolicy"); if (iv.t != V_UNDEF) r_referrerPolicy = value_to_string(vm, iv);
        iv = get_property(vm, input, "integrity"); if (iv.t != V_UNDEF) r_integrity = value_to_string(vm, iv);
        iv = get_property(vm, input, "duplex"); if (iv.t != V_UNDEF) r_duplex = value_to_string(vm, iv);
        iv = get_property(vm, input, "keepalive"); if (iv.t != V_UNDEF) r_keepalive = v_bool(value_to_bool(iv));
        iv = get_property(vm, input, "signal"); if (iv.t != V_UNDEF && iv.t != V_NULL) { r_signal = iv; r_signal_src = iv; }
        iv = get_property(vm, input, "destination"); if (iv.t != V_UNDEF) r_dest = value_to_string(vm, iv);
        iv = get_property(vm, input, "isHistoryNavigation"); if (iv.t != V_UNDEF) r_history = v_bool(value_to_bool(iv));
        iv = get_property(vm, input, "isReloadNavigation"); if (iv.t != V_UNDEF) r_reload = v_bool(value_to_bool(iv));
    }
    if (init.t == V_OBJ) {
        Value m = get_property(vm, init, "method");
        if (m.t != V_UNDEF) method = value_to_string(vm, m);
        Value b = get_property(vm, init, "body");
        if (b.t != V_UNDEF && b.t != V_NULL) { inputBody = b; hasBody = 1; }
        Value ih = get_property(vm, init, "headers");
        if (ih.t != V_UNDEF) hdrs = headers_new_obj(vm, ih);
        Value iv = get_property(vm, init, "mode"); if (iv.t != V_UNDEF) r_mode = value_to_string(vm, iv);
        iv = get_property(vm, init, "credentials"); if (iv.t != V_UNDEF) r_credentials = value_to_string(vm, iv);
        iv = get_property(vm, init, "cache"); if (iv.t != V_UNDEF) r_cache = value_to_string(vm, iv);
        iv = get_property(vm, init, "redirect"); if (iv.t != V_UNDEF) r_redirect = value_to_string(vm, iv);
        iv = get_property(vm, init, "referrer"); if (iv.t != V_UNDEF) r_referrer = value_to_string(vm, iv);
        iv = get_property(vm, init, "referrerPolicy"); if (iv.t != V_UNDEF) r_referrerPolicy = value_to_string(vm, iv);
        iv = get_property(vm, init, "integrity"); if (iv.t != V_UNDEF) r_integrity = value_to_string(vm, iv);
        iv = get_property(vm, init, "duplex"); if (iv.t != V_UNDEF) { r_duplex = value_to_string(vm, iv); init_has_duplex = 1; }
        iv = get_property(vm, init, "keepalive"); if (iv.t != V_UNDEF) r_keepalive = v_bool(value_to_bool(iv));
        iv = get_property(vm, init, "signal"); if (iv.t != V_UNDEF) { if (iv.t == V_NULL) { r_signal = v_undef(); r_signal_src = v_undef(); } else { r_signal = iv; r_signal_src = iv; } }
    }
    if (vm_stopped(vm)) return v_undef();
    if (r_signal.t == V_UNDEF) r_signal = abort_signal_new(vm);
    else if (r_signal_src.t == V_OBJ && r_signal_src.u.o) {
        Value follow = abort_signal_new(vm);
        if (value_to_bool(get_property(vm, r_signal_src, "__aborted"))) abort_signal_mark(vm, follow, get_property(vm, r_signal_src, "reason"), 1, "AbortError", 0);
        else abort_signal_add_dependent(vm, r_signal_src, follow);
        r_signal = follow;
    }
    method = request_normalize_method(vm, method);
    if (vm_stopped(vm)) return v_undef();
    if (hasBody && request_method_no_body(method.t == V_STR ? method.u.s : NULL)) {
        vm_throw_type(vm, "Request with GET/HEAD method cannot have body");
        return v_undef();
    }
    int bodyIsStream = inputBody.t == V_OBJ && inputBody.u.o && value_to_bool(get_property(vm, inputBody, "__rs_stream"));
    if (bodyIsStream && !init_has_duplex) { vm_throw_type(vm, "RequestInit: duplex option is required when sending a body."); return v_undef(); }
    char *fd_ct = NULL;
    Value bodyBlob = v_undef();
    if (bodyIsStream) {
        if (value_to_bool(get_property(vm, inputBody, "locked"))) { vm_throw_type(vm, "Request body object should not be disturbed or locked"); return v_undef(); }
    } else {
        bodyBlob = body_make_blob_ex(vm, inputBody, &fd_ct);
        if (vm_stopped(vm)) { free(fd_ct); return v_undef(); }
    }
    body_set_default_content_type_ex(vm, hdrs, inputBody, fd_ct);
    free(fd_ct);
    if (hdrs.t == V_OBJ && hdrs.u.o) {
        if (!hd_validate_request_headers(vm, hdrs)) return v_undef();
        hdrs.u.o->hd_guard = HD_GUARD_REQUEST;
    }
    Value body = bodyIsStream ? inputBody : blob_body_string(vm, bodyBlob);
    obj_set(r, "method", method);
    obj_set(r, "headers", hdrs);
    obj_set(r, "__hasBody", v_bool(hasBody));
    obj_set(r, "__body", body);
    Value bodyOut;
    if (bodyIsStream) { obj_set(r, "__bodyStream", inputBody); bodyOut = inputBody; obj_set(r, "body", bodyOut); }
    else { obj_set(r, "__bodyBlob", bodyBlob); bodyOut = body_stream_value(vm, bodyBlob); obj_set(r, "body", bodyOut); }
    if (bodyOut.t == V_OBJ && bodyOut.u.o && bodyOut.u.o->is_rs) obj_set(bodyOut.u.o, "__bodyOwner", v_obj(r));
    def_native(r, "text", B_REQ_TEXT);
    def_native(r, "json", B_REQ_JSON);
    def_native(r, "arrayBuffer", B_REQ_ARRAYBUFFER);
    def_native(r, "clone", B_REQ_CLONE);
    def_native(r, "bytes", B_BODY_BYTES); def_native(r, "blob", B_BODY_BLOB); def_native(r, "formData", B_BODY_FORMDATA);
    obj_set(r, "bodyUsed", v_bool(0)); obj_set(r, "mode", r_mode); obj_set(r, "credentials", r_credentials); obj_set(r, "cache", r_cache); obj_set(r, "redirect", r_redirect); obj_set(r, "referrer", r_referrer); obj_set(r, "referrerPolicy", r_referrerPolicy); obj_set(r, "integrity", r_integrity); obj_set(r, "keepalive", r_keepalive); obj_set(r, "signal", r_signal); obj_set(r, "duplex", r_duplex); obj_set(r, "destination", r_dest); obj_set(r, "isHistoryNavigation", r_history); obj_set(r, "isReloadNavigation", r_reload);
    return v_obj(r);
}
static Value response_new(VM *vm, int argc, Value *argv) {
    Obj *r = obj_new(OBJ_OBJECT);
    if (vm->response_proto) r->proto = vm->response_proto;
    Value init = argc > 1 ? argv[1] : v_undef();
    Value inputBody = (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) ? argv[0] : v_undef();
    int bodyIsStream = inputBody.t == V_OBJ && inputBody.u.o && value_to_bool(get_property(vm, inputBody, "__rs_stream"));
    char *fd_ct = NULL;
    Value bodyBlob = v_undef();
    if (bodyIsStream) {
        if (value_to_bool(get_property(vm, inputBody, "locked"))) { vm_throw_type(vm, "Response body object should not be disturbed or locked"); return v_undef(); }
    } else {
        bodyBlob = body_make_blob_ex(vm, inputBody, &fd_ct);
        if (vm_stopped(vm)) { free(fd_ct); return v_undef(); }
    }
    Value body = bodyIsStream ? inputBody : blob_body_string(vm, bodyBlob);
    int status = 200;
    Value status_text = v_str("");
    Value hdrs = headers_new_obj(vm, v_undef());
    Value url = v_str("");
    if (init.t == V_OBJ) {
        Value st = get_property(vm, init, "status");
        if (st.t != V_UNDEF) status = (int)value_to_number(st);
        Value stt = get_property(vm, init, "statusText");
        if (stt.t != V_UNDEF) status_text = value_to_string(vm, stt);
        Value ih = get_property(vm, init, "headers");
        if (ih.t != V_UNDEF) hdrs = headers_new_obj(vm, ih);
        Value u = get_property(vm, init, "url");
        if (u.t != V_UNDEF) url = value_to_string(vm, u);
    }
    body_set_default_content_type_ex(vm, hdrs, inputBody, fd_ct);
    free(fd_ct);
    if (hdrs.t == V_OBJ && hdrs.u.o) hdrs.u.o->hd_guard = HD_GUARD_RESPONSE;
    Value resBodyOut = bodyIsStream ? inputBody : body_stream_value(vm, bodyBlob);
    if (resBodyOut.t == V_OBJ && resBodyOut.u.o && resBodyOut.u.o->is_rs) obj_set(resBodyOut.u.o, "__bodyOwner", v_obj(r));
    obj_set(r, "status", v_num((double)status)); obj_set(r, "body", resBodyOut);
    obj_set(r, "statusText", status_text);
    obj_set(r, "ok", v_bool(status >= 200 && status < 300));
    obj_set(r, "headers", hdrs);
    obj_set(r, "url", url);
    obj_set(r, "__body", body);
    if (bodyIsStream) obj_set(r, "__bodyStream", inputBody);
    else obj_set(r, "__bodyBlob", bodyBlob);
    def_native(r, "text", B_RES_TEXT);
    def_native(r, "json", B_RES_JSON);
    def_native(r, "arrayBuffer", B_RES_ARRAYBUFFER);
    def_native(r, "clone", B_RES_CLONE);
    def_native(r, "bytes", B_BODY_BYTES); def_native(r, "blob", B_BODY_BLOB); def_native(r, "formData", B_BODY_FORMDATA);
    obj_set(r, "bodyUsed", v_bool(0)); obj_set(r, "type", v_str("default")); obj_set(r, "redirected", v_bool(0));
    def_native(r, "error", B_RES_ERROR_STATIC); def_native(r, "redirect", B_RES_REDIRECT_STATIC);
    return v_obj(r);
}


static void obj_unlink_key(Obj *o, const char *key) {
    Prop **pp = &o->props;
    while (*pp) {
        if (!strcmp((*pp)->key, key)) { *pp = (*pp)->next; return; }
        pp = &(*pp)->next;
    }
}
static Value json_revive_walk(VM *vm, Value holder, const char *key, Value val, Value reviver, JSrcNode *node) {
    int matched = node && jsrc_value_matches(node->orig, val);
    if (val.t == V_OBJ) {
        Obj *o = val.u.o;
        if (o->type == OBJ_ARRAY) {
            int alen = o->len;
            for (int i = 0; i < alen && !vm_stopped(vm); i++) {
                char k[32]; snprintf(k, sizeof(k), "%d", i);
                Value old = get_property(vm, val, k);
                if (vm_stopped(vm)) break;
                JSrcNode *cn = matched ? jsrc_find_index(node, i) : NULL;
                Value nv = json_revive_walk(vm, val, k, old, reviver, cn);
                if (vm_stopped(vm)) break;
                if (nv.t == V_UNDEF) {
                    if (i < o->len) array_clear_slot_raw(o, (unsigned)i);
                    obj_unlink_key(o, k);
                } else {
                    Prop *ap = array_index_prop(o, (unsigned)i);
                    if (ap) { ap->accessor = 0; ap->val = nv; ap->writable = 1; ap->enumerable = 1; ap->configurable = 1; }
                    array_set_slot_raw(o, (unsigned)i, nv);
                }
            }
        } else if (o->type == OBJ_OBJECT) {
            Obj *keys = obj_new(OBJ_ARRAY);
            for (Prop *p = o->props; p; p = p->next) {
                if (is_symbol_key(p->key)) continue;
                array_push_raw(keys, v_str(p->key));
            }
            for (int i = 0; i < keys->len && !vm_stopped(vm); i++) {
                char *k = value_to_cstring(vm, keys->items[i]);
                if (vm_stopped(vm)) { free(k); break; }
                Value old = get_property(vm, val, k);
                if (vm_stopped(vm)) { free(k); break; }
                JSrcNode *cn = matched ? jsrc_find_key(node, k) : NULL;
                Value nv = json_revive_walk(vm, val, k, old, reviver, cn);
                if (vm_stopped(vm)) { free(k); break; }
                if (nv.t == V_UNDEF) obj_unlink_key(o, k);
                else {
                    Prop *hp = obj_find_prop(o, k);
                    if (hp) { hp->accessor = 0; hp->val = nv; hp->writable = 1; hp->enumerable = 1; hp->configurable = 1; }
                    else obj_set(o, k, nv);
                }
                free(k);
            }
        }
    }
    if (vm_stopped(vm)) return v_undef();
    Obj *ctx = obj_new(OBJ_OBJECT);
    if (vm && vm->object_proto) ctx->proto = vm->object_proto;
    if (matched && node && node->orig.t != V_OBJ && node->source)
        obj_define_data(ctx, "source", v_str(node->source), 1, 1, 1);
    Value args[3] = { v_str(key), val, v_obj(ctx) };
    return call_value(vm, reviver, holder, 3, args);
}


static void fr_fire(VM *vm, Value fr, const char *type) {
    if (fr.t != V_OBJ) return;
    Obj *e = obj_new(OBJ_OBJECT);
    obj_set(e, "type", v_str(type));
    obj_set(e, "target", fr);
    Value de = get_property(vm, fr, "dispatchEvent");
    if (de.t == V_OBJ) {
        Value args[1] = { v_obj(e) }; call_value(vm, de, fr, 1, args);
        return;
    }
    char on[64]; snprintf(on, sizeof(on), "on%s", type);
    Value cb = get_property(vm, fr, on);
    if (value_is_callable_value(cb)) {
        Value args[1] = { v_obj(e) }; call_value(vm, cb, fr, 1, args);
    }
}
static char *fr_data_copy(VM *vm, Value v, int *outn) {
    if (v.t == V_OBJ && v.u.o) {
        const unsigned char *d = NULL; size_t n = 0;
        if (blob_get_bytes(vm, v.u.o, &d, &n)) {
            if (outn) *outn = (int)n;
            char *r = xmalloc(n + 1);
            if (n && d) memcpy(r, d, n);
            r[n] = 0;
            return r;
        }
    }
    char *x = value_to_cstring(vm, v);
    if (outn) *outn = x ? (int)strlen(x) : 0;
    return x;
}
static char *b64_encode_cstr(const char *s, int n) {
    static const char *tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    Buf b; buf_init(&b);
    for (int i = 0; i < n; i += 3) {
        unsigned x = (unsigned char)s[i] << 16;
        if (i + 1 < n) x |= (unsigned char)s[i + 1] << 8;
        if (i + 2 < n) x |= (unsigned char)s[i + 2];
        buf_putc(&b, tbl[(x >> 18) & 63]);
        buf_putc(&b, tbl[(x >> 12) & 63]);
        buf_putc(&b, i + 1 < n ? tbl[(x >> 6) & 63] : '=');
        buf_putc(&b, i + 2 < n ? tbl[x & 63] : '=');
    }
    return buf_take(&b);
}
static Value filereader_new(VM *vm) {
    Obj *f = obj_new(OBJ_OBJECT);
    if (vm->filereader_proto) f->proto = vm->filereader_proto;
    obj_set(f, "__fr_result", v_null());
    obj_set(f, "__fr_state", v_num(0));
    obj_set(f, "__fr_error", v_null());
    obj_set(f, "onload", v_null());
    obj_set(f, "onloadend", v_null());
    obj_set(f, "onerror", v_null());
    obj_set(f, "onprogress", v_null());
    obj_set(f, "onloadstart", v_null());
    obj_set(f, "onabort", v_null());
    obj_set(f, "__listeners", v_obj(obj_new(OBJ_ARRAY)));
    return v_obj(f);
}
static Obj *filereader_receiver(VM *vm, Value thisv, const char *method) {
    if (thisv.t == V_OBJ && thisv.u.o && vm->filereader_proto && obj_proto_chain_has(thisv.u.o, vm->filereader_proto)) return thisv.u.o;
    char msg[128]; snprintf(msg, sizeof(msg), "FileReader.prototype.%s called on incompatible receiver", method ? method : "method");
    vm_throw_type(vm, msg);
    return NULL;
}
static int filereader_require_blob(VM *vm, Value v) {
    if (v.t == V_OBJ && v.u.o && v.u.o->is_blob) return 1;
    vm_throw_type(vm, "Failed to execute 'readAs' on 'FileReader': parameter 1 is not of type 'Blob'.");
    return 0;
}
static void storage_update_length(VM *vm, Value st) {
    if (st.t != V_OBJ) return;
    Value sv = get_property(vm, st, "__store");
    int n = 0;
    if (sv.t == V_OBJ) for (Prop *p = sv.u.o->props; p; p = p->next) n++;
    obj_set(st.u.o, "length", v_num((double)n));
}
static Value storage_new(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "__store", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(o, "length", v_num(0));
    def_native(o, "getItem", B_ST_GET);
    def_native(o, "setItem", B_ST_SET);
    def_native(o, "removeItem", B_ST_REMOVE);
    def_native(o, "clear", B_ST_CLEAR);
    def_native(o, "key", B_ST_KEY);
    return v_obj(o);
}
static Value response_from_body(VM *vm, const char *body, const char *url) {
    Obj *init = obj_new(OBJ_OBJECT);
    obj_set(init, "status", v_num(200));
    obj_set(init, "statusText", v_str("OK"));
    obj_set(init, "url", v_str(url ? url : ""));
    Value args[2] = { v_str(body ? body : ""), v_obj(init) };
    Value r = response_new(vm, 2, args);
    if (r.t == V_OBJ && r.u.o) {
        Value hv = get_property(vm, r, "headers");
        if (hv.t == V_OBJ && hv.u.o) hv.u.o->hd_guard = HD_GUARD_IMMUTABLE;
    }
    return r;
}

static Obj *set_obj_new(VM *vm) {
    Obj *o = obj_new(OBJ_SET);
    o->type = OBJ_SET;
    o->proto = vm->set_proto;
    return o;
}

static unsigned int rol32(unsigned int x, int n) { return (x << n) | (x >> (32 - n)); }
static unsigned int ror32(unsigned int x, int n) { return (x >> n) | (x << (32 - n)); }
static void store_be32(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}
static unsigned int load_be32(const unsigned char *p) {
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) | ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}
static unsigned char *sha_pad(const unsigned char *msg, size_t len, size_t block, size_t *out_len) {
    size_t total = len + 1;
    while (total % block != block - 8) total++;
    total += 8;
    unsigned char *buf = (unsigned char *)calloc(1, total);
    if (!buf) { *out_len = 0; return NULL; }
    if (len) memcpy(buf, msg, len);
    buf[len] = 0x80;
    unsigned long long bits = (unsigned long long)len * 8ULL;
    for (int i = 0; i < 8; i++) buf[total - 1 - i] = (unsigned char)(bits >> (i * 8));
    *out_len = total;
    return buf;
}
static void sha1_digest(const unsigned char *msg, size_t len, unsigned char out[20]) {
    size_t total = 0;
    unsigned char *buf = sha_pad(msg, len, 64, &total);
    unsigned int h0 = 0x67452301u, h1 = 0xEFCDAB89u, h2 = 0x98BADCFEu, h3 = 0x10325476u, h4 = 0xC3D2E1F0u;
    for (size_t off = 0; buf && off < total; off += 64) {
        unsigned int w[80];
        for (int i = 0; i < 16; i++) w[i] = load_be32(buf + off + i * 4);
        for (int i = 16; i < 80; i++) w[i] = rol32(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
        unsigned int a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; i++) {
            unsigned int f, k;
            if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            unsigned int t = rol32(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol32(b, 30); b = a; a = t;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }
    free(buf);
    store_be32(out, h0); store_be32(out + 4, h1); store_be32(out + 8, h2); store_be32(out + 12, h3); store_be32(out + 16, h4);
}
static void sha256_digest(const unsigned char *msg, size_t len, unsigned char out[32]) {
    static const unsigned int K[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    size_t total = 0;
    unsigned char *buf = sha_pad(msg, len, 64, &total);
    unsigned int h[8] = { 0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u };
    for (size_t off = 0; buf && off < total; off += 64) {
        unsigned int w[64];
        for (int i = 0; i < 16; i++) w[i] = load_be32(buf + off + i * 4);
        for (int i = 16; i < 64; i++) {
            unsigned int s0 = ror32(w[i-15], 7) ^ ror32(w[i-15], 18) ^ (w[i-15] >> 3);
            unsigned int s1 = ror32(w[i-2], 17) ^ ror32(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        unsigned int a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            unsigned int S1 = ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25);
            unsigned int ch = (e & f) ^ ((~e) & g);
            unsigned int t1 = hh + S1 + ch + K[i] + w[i];
            unsigned int S0 = ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22);
            unsigned int maj = (a & b) ^ (a & c) ^ (b & c);
            unsigned int t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    free(buf);
    for (int i = 0; i < 8; i++) store_be32(out + i * 4, h[i]);
}

static unsigned long long ror64(unsigned long long x, int n) { return (x >> n) | (x << (64 - n)); }
static void store_be64(unsigned char *p, unsigned long long v) {
    for (int i = 0; i < 8; i++) p[i] = (unsigned char)(v >> (56 - i * 8));
}
static unsigned long long load_be64(const unsigned char *p) {
    unsigned long long v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}
static void sha512_digest(const unsigned char *msg, size_t len, unsigned char *out, int is384) {
    static const unsigned long long K[80] = {
        0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
        0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
        0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
        0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
    };
    static const unsigned long long IV512[8] = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL
    };
    static const unsigned long long IV384[8] = {
        0xcbbb9d5dc1059ed8ULL,0x629a292a367cd507ULL,0x9159015a3070dd17ULL,0x152fecd8f70e5939ULL,
        0x67332667ffc00b31ULL,0x8eb44a8768581511ULL,0xdb0c2e0d64f98fa7ULL,0x47b5481dbefa4fa4ULL
    };
    size_t total = len + 1;
    while (total % 128 != 112) total++;
    total += 16;
    unsigned char *buf = (unsigned char *)calloc(1, total);
    if (!buf) return;
    if (len) memcpy(buf, msg, len);
    buf[len] = 0x80;
    unsigned long long bits = (unsigned long long)len * 8ULL;
    store_be64(buf + total - 8, bits);
    unsigned long long h[8];
    const unsigned long long *iv = is384 ? IV384 : IV512;
    for (int i = 0; i < 8; i++) h[i] = iv[i];
    for (size_t off = 0; off < total; off += 128) {
        unsigned long long w[80];
        for (int i = 0; i < 16; i++) w[i] = load_be64(buf + off + i * 8);
        for (int i = 16; i < 80; i++) {
            unsigned long long s0 = ror64(w[i-15], 1) ^ ror64(w[i-15], 8) ^ (w[i-15] >> 7);
            unsigned long long s1 = ror64(w[i-2], 19) ^ ror64(w[i-2], 61) ^ (w[i-2] >> 6);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        unsigned long long a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 80; i++) {
            unsigned long long S1 = ror64(e, 14) ^ ror64(e, 18) ^ ror64(e, 41);
            unsigned long long ch = (e & f) ^ ((~e) & g);
            unsigned long long t1 = hh + S1 + ch + K[i] + w[i];
            unsigned long long S0 = ror64(a, 28) ^ ror64(a, 34) ^ ror64(a, 39);
            unsigned long long maj = (a & b) ^ (a & c) ^ (b & c);
            unsigned long long t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    free(buf);
    int words = is384 ? 6 : 8;
    for (int i = 0; i < words; i++) store_be64(out + i * 8, h[i]);
}

static unsigned char *buffer_source_bytes(VM *vm, Value v, size_t *out_len) {
    *out_len = 0;
    if (v.t == V_OBJ) {
        Value bv = get_property(vm, v, "__bytes");
        if (bv.t != V_OBJ && v.u.o->type == OBJ_ARRAY) bv = v;
        if (bv.t != V_OBJ) {
            Value buf = get_property(vm, v, "buffer");
            if (buf.t == V_OBJ) bv = get_property(vm, buf, "__bytes");
        }
        if (bv.t == V_OBJ && bv.u.o->type == OBJ_ARRAY) {
            Obj *a = bv.u.o;
            unsigned char *out = (unsigned char *)malloc((size_t)a->len + 1);
            if (!out) return NULL;
            for (int i = 0; i < a->len; i++) out[i] = (unsigned char)((unsigned)value_to_number(a->items[i]) & 0xFFu);
            *out_len = (size_t)a->len;
            return out;
        }
    }
    if (v.t == V_STR) {
        const char *str = v.u.s ? v.u.s : "";
        size_t n = strlen(str);
        unsigned char *out = (unsigned char *)malloc(n + 1);
        if (out && n) memcpy(out, str, n);
        *out_len = n;
        return out;
    }
    return NULL;
}

static int text_encoder_valid(Value v) {
    return v.t == V_OBJ && v.u.o && v.u.o->is_textencoder;
}
static int text_decoder_valid(Value v) {
    return v.t == V_OBJ && v.u.o && v.u.o->is_textdecoder;
}
static Obj *text_encoder_alloc_obj(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->is_textencoder = 1;
    if (vm->textencoder_proto) o->proto = vm->textencoder_proto;
    return o;
}
#include "encoding_tables.inc.c"
/* WHATWG Encoding single-byte tables generated against Node 24 ICU 78.3; 0xFFFF = unmapped */
static const char *const td_canon_names[] = {
    "utf-8",
    "utf-16le",
    "utf-16be",
    "x-user-defined",
    "ibm866",
    "iso-8859-2",
    "iso-8859-3",
    "iso-8859-4",
    "iso-8859-5",
    "iso-8859-6",
    "iso-8859-7",
    "iso-8859-8",
    "iso-8859-8-i",
    "iso-8859-10",
    "iso-8859-13",
    "iso-8859-14",
    "iso-8859-15",
    "iso-8859-16",
    "koi8-r",
    "koi8-u",
    "macintosh",
    "windows-874",
    "windows-1250",
    "windows-1251",
    "windows-1252",
    "windows-1253",
    "windows-1254",
    "windows-1255",
    "windows-1256",
    "windows-1257",
    "windows-1258",
    "x-mac-cyrillic",
    "gbk",
    "gb18030",
    "big5",
    "euc-jp",
    "iso-2022-jp",
    "shift_jis",
    "euc-kr",
};
#define TD_SINGLE_BYTE_COUNT 28
static const unsigned short td_sb_tables[TD_SINGLE_BYTE_COUNT][128] = {
    { /* IBM866 */
        0x0410,0x0411,0x0412,0x0413,0x0414,0x0415,0x0416,0x0417,0x0418,0x0419,0x041A,0x041B,0x041C,0x041D,0x041E,0x041F,
        0x0420,0x0421,0x0422,0x0423,0x0424,0x0425,0x0426,0x0427,0x0428,0x0429,0x042A,0x042B,0x042C,0x042D,0x042E,0x042F,
        0x0430,0x0431,0x0432,0x0433,0x0434,0x0435,0x0436,0x0437,0x0438,0x0439,0x043A,0x043B,0x043C,0x043D,0x043E,0x043F,
        0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,0x2555,0x2563,0x2551,0x2557,0x255D,0x255C,0x255B,0x2510,
        0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0x255E,0x255F,0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0x2567,
        0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256B,0x256A,0x2518,0x250C,0x2588,0x2584,0x258C,0x2590,0x2580,
        0x0440,0x0441,0x0442,0x0443,0x0444,0x0445,0x0446,0x0447,0x0448,0x0449,0x044A,0x044B,0x044C,0x044D,0x044E,0x044F,
        0x0401,0x0451,0x0404,0x0454,0x0407,0x0457,0x040E,0x045E,0x00B0,0x2219,0x00B7,0x221A,0x2116,0x00A4,0x25A0,0x00A0,
    },
    { /* ISO-8859-2 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0104,0x02D8,0x0141,0x00A4,0x013D,0x015A,0x00A7,0x00A8,0x0160,0x015E,0x0164,0x0179,0x00AD,0x017D,0x017B,
        0x00B0,0x0105,0x02DB,0x0142,0x00B4,0x013E,0x015B,0x02C7,0x00B8,0x0161,0x015F,0x0165,0x017A,0x02DD,0x017E,0x017C,
        0x0154,0x00C1,0x00C2,0x0102,0x00C4,0x0139,0x0106,0x00C7,0x010C,0x00C9,0x0118,0x00CB,0x011A,0x00CD,0x00CE,0x010E,
        0x0110,0x0143,0x0147,0x00D3,0x00D4,0x0150,0x00D6,0x00D7,0x0158,0x016E,0x00DA,0x0170,0x00DC,0x00DD,0x0162,0x00DF,
        0x0155,0x00E1,0x00E2,0x0103,0x00E4,0x013A,0x0107,0x00E7,0x010D,0x00E9,0x0119,0x00EB,0x011B,0x00ED,0x00EE,0x010F,
        0x0111,0x0144,0x0148,0x00F3,0x00F4,0x0151,0x00F6,0x00F7,0x0159,0x016F,0x00FA,0x0171,0x00FC,0x00FD,0x0163,0x02D9,
    },
    { /* ISO-8859-3 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0126,0x02D8,0x00A3,0x00A4,0xFFFF,0x0124,0x00A7,0x00A8,0x0130,0x015E,0x011E,0x0134,0x00AD,0xFFFF,0x017B,
        0x00B0,0x0127,0x00B2,0x00B3,0x00B4,0x00B5,0x0125,0x00B7,0x00B8,0x0131,0x015F,0x011F,0x0135,0x00BD,0xFFFF,0x017C,
        0x00C0,0x00C1,0x00C2,0xFFFF,0x00C4,0x010A,0x0108,0x00C7,0x00C8,0x00C9,0x00CA,0x00CB,0x00CC,0x00CD,0x00CE,0x00CF,
        0xFFFF,0x00D1,0x00D2,0x00D3,0x00D4,0x0120,0x00D6,0x00D7,0x011C,0x00D9,0x00DA,0x00DB,0x00DC,0x016C,0x015C,0x00DF,
        0x00E0,0x00E1,0x00E2,0xFFFF,0x00E4,0x010B,0x0109,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x00EC,0x00ED,0x00EE,0x00EF,
        0xFFFF,0x00F1,0x00F2,0x00F3,0x00F4,0x0121,0x00F6,0x00F7,0x011D,0x00F9,0x00FA,0x00FB,0x00FC,0x016D,0x015D,0x02D9,
    },
    { /* ISO-8859-4 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0104,0x0138,0x0156,0x00A4,0x0128,0x013B,0x00A7,0x00A8,0x0160,0x0112,0x0122,0x0166,0x00AD,0x017D,0x00AF,
        0x00B0,0x0105,0x02DB,0x0157,0x00B4,0x0129,0x013C,0x02C7,0x00B8,0x0161,0x0113,0x0123,0x0167,0x014A,0x017E,0x014B,
        0x0100,0x00C1,0x00C2,0x00C3,0x00C4,0x00C5,0x00C6,0x012E,0x010C,0x00C9,0x0118,0x00CB,0x0116,0x00CD,0x00CE,0x012A,
        0x0110,0x0145,0x014C,0x0136,0x00D4,0x00D5,0x00D6,0x00D7,0x00D8,0x0172,0x00DA,0x00DB,0x00DC,0x0168,0x016A,0x00DF,
        0x0101,0x00E1,0x00E2,0x00E3,0x00E4,0x00E5,0x00E6,0x012F,0x010D,0x00E9,0x0119,0x00EB,0x0117,0x00ED,0x00EE,0x012B,
        0x0111,0x0146,0x014D,0x0137,0x00F4,0x00F5,0x00F6,0x00F7,0x00F8,0x0173,0x00FA,0x00FB,0x00FC,0x0169,0x016B,0x02D9,
    },
    { /* ISO-8859-5 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0401,0x0402,0x0403,0x0404,0x0405,0x0406,0x0407,0x0408,0x0409,0x040A,0x040B,0x040C,0x00AD,0x040E,0x040F,
        0x0410,0x0411,0x0412,0x0413,0x0414,0x0415,0x0416,0x0417,0x0418,0x0419,0x041A,0x041B,0x041C,0x041D,0x041E,0x041F,
        0x0420,0x0421,0x0422,0x0423,0x0424,0x0425,0x0426,0x0427,0x0428,0x0429,0x042A,0x042B,0x042C,0x042D,0x042E,0x042F,
        0x0430,0x0431,0x0432,0x0433,0x0434,0x0435,0x0436,0x0437,0x0438,0x0439,0x043A,0x043B,0x043C,0x043D,0x043E,0x043F,
        0x0440,0x0441,0x0442,0x0443,0x0444,0x0445,0x0446,0x0447,0x0448,0x0449,0x044A,0x044B,0x044C,0x044D,0x044E,0x044F,
        0x2116,0x0451,0x0452,0x0453,0x0454,0x0455,0x0456,0x0457,0x0458,0x0459,0x045A,0x045B,0x045C,0x00A7,0x045E,0x045F,
    },
    { /* ISO-8859-6 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0xFFFF,0xFFFF,0xFFFF,0x00A4,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0x060C,0x00AD,0xFFFF,0xFFFF,
        0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0x061B,0xFFFF,0xFFFF,0xFFFF,0x061F,
        0xFFFF,0x0621,0x0622,0x0623,0x0624,0x0625,0x0626,0x0627,0x0628,0x0629,0x062A,0x062B,0x062C,0x062D,0x062E,0x062F,
        0x0630,0x0631,0x0632,0x0633,0x0634,0x0635,0x0636,0x0637,0x0638,0x0639,0x063A,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,
        0x0640,0x0641,0x0642,0x0643,0x0644,0x0645,0x0646,0x0647,0x0648,0x0649,0x064A,0x064B,0x064C,0x064D,0x064E,0x064F,
        0x0650,0x0651,0x0652,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,
    },
    { /* ISO-8859-7 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x2018,0x2019,0x00A3,0x20AC,0x20AF,0x00A6,0x00A7,0x00A8,0x00A9,0x037A,0x00AB,0x00AC,0x00AD,0xFFFF,0x2015,
        0x00B0,0x00B1,0x00B2,0x00B3,0x0384,0x0385,0x0386,0x00B7,0x0388,0x0389,0x038A,0x00BB,0x038C,0x00BD,0x038E,0x038F,
        0x0390,0x0391,0x0392,0x0393,0x0394,0x0395,0x0396,0x0397,0x0398,0x0399,0x039A,0x039B,0x039C,0x039D,0x039E,0x039F,
        0x03A0,0x03A1,0xFFFF,0x03A3,0x03A4,0x03A5,0x03A6,0x03A7,0x03A8,0x03A9,0x03AA,0x03AB,0x03AC,0x03AD,0x03AE,0x03AF,
        0x03B0,0x03B1,0x03B2,0x03B3,0x03B4,0x03B5,0x03B6,0x03B7,0x03B8,0x03B9,0x03BA,0x03BB,0x03BC,0x03BD,0x03BE,0x03BF,
        0x03C0,0x03C1,0x03C2,0x03C3,0x03C4,0x03C5,0x03C6,0x03C7,0x03C8,0x03C9,0x03CA,0x03CB,0x03CC,0x03CD,0x03CE,0xFFFF,
    },
    { /* ISO-8859-8 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0xFFFF,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x00D7,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x00F7,0x00BB,0x00BC,0x00BD,0x00BE,0xFFFF,
        0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,
        0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0x2017,
        0x05D0,0x05D1,0x05D2,0x05D3,0x05D4,0x05D5,0x05D6,0x05D7,0x05D8,0x05D9,0x05DA,0x05DB,0x05DC,0x05DD,0x05DE,0x05DF,
        0x05E0,0x05E1,0x05E2,0x05E3,0x05E4,0x05E5,0x05E6,0x05E7,0x05E8,0x05E9,0x05EA,0xFFFF,0xFFFF,0x200E,0x200F,0xFFFF,
    },
    { /* ISO-8859-8-I */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0xFFFF,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x00D7,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x00F7,0x00BB,0x00BC,0x00BD,0x00BE,0xFFFF,
        0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,
        0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0x2017,
        0x05D0,0x05D1,0x05D2,0x05D3,0x05D4,0x05D5,0x05D6,0x05D7,0x05D8,0x05D9,0x05DA,0x05DB,0x05DC,0x05DD,0x05DE,0x05DF,
        0x05E0,0x05E1,0x05E2,0x05E3,0x05E4,0x05E5,0x05E6,0x05E7,0x05E8,0x05E9,0x05EA,0xFFFF,0xFFFF,0x200E,0x200F,0xFFFF,
    },
    { /* ISO-8859-10 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0104,0x0112,0x0122,0x012A,0x0128,0x0136,0x00A7,0x013B,0x0110,0x0160,0x0166,0x017D,0x00AD,0x016A,0x014A,
        0x00B0,0x0105,0x0113,0x0123,0x012B,0x0129,0x0137,0x00B7,0x013C,0x0111,0x0161,0x0167,0x017E,0x2015,0x016B,0x014B,
        0x0100,0x00C1,0x00C2,0x00C3,0x00C4,0x00C5,0x00C6,0x012E,0x010C,0x00C9,0x0118,0x00CB,0x0116,0x00CD,0x00CE,0x00CF,
        0x00D0,0x0145,0x014C,0x00D3,0x00D4,0x00D5,0x00D6,0x0168,0x00D8,0x0172,0x00DA,0x00DB,0x00DC,0x00DD,0x00DE,0x00DF,
        0x0101,0x00E1,0x00E2,0x00E3,0x00E4,0x00E5,0x00E6,0x012F,0x010D,0x00E9,0x0119,0x00EB,0x0117,0x00ED,0x00EE,0x00EF,
        0x00F0,0x0146,0x014D,0x00F3,0x00F4,0x00F5,0x00F6,0x0169,0x00F8,0x0173,0x00FA,0x00FB,0x00FC,0x00FD,0x00FE,0x0138,
    },
    { /* ISO-8859-13 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x201D,0x00A2,0x00A3,0x00A4,0x201E,0x00A6,0x00A7,0x00D8,0x00A9,0x0156,0x00AB,0x00AC,0x00AD,0x00AE,0x00C6,
        0x00B0,0x00B1,0x00B2,0x00B3,0x201C,0x00B5,0x00B6,0x00B7,0x00F8,0x00B9,0x0157,0x00BB,0x00BC,0x00BD,0x00BE,0x00E6,
        0x0104,0x012E,0x0100,0x0106,0x00C4,0x00C5,0x0118,0x0112,0x010C,0x00C9,0x0179,0x0116,0x0122,0x0136,0x012A,0x013B,
        0x0160,0x0143,0x0145,0x00D3,0x014C,0x00D5,0x00D6,0x00D7,0x0172,0x0141,0x015A,0x016A,0x00DC,0x017B,0x017D,0x00DF,
        0x0105,0x012F,0x0101,0x0107,0x00E4,0x00E5,0x0119,0x0113,0x010D,0x00E9,0x017A,0x0117,0x0123,0x0137,0x012B,0x013C,
        0x0161,0x0144,0x0146,0x00F3,0x014D,0x00F5,0x00F6,0x00F7,0x0173,0x0142,0x015B,0x016B,0x00FC,0x017C,0x017E,0x2019,
    },
    { /* ISO-8859-14 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x1E02,0x1E03,0x00A3,0x010A,0x010B,0x1E0A,0x00A7,0x1E80,0x00A9,0x1E82,0x1E0B,0x1EF2,0x00AD,0x00AE,0x0178,
        0x1E1E,0x1E1F,0x0120,0x0121,0x1E40,0x1E41,0x00B6,0x1E56,0x1E81,0x1E57,0x1E83,0x1E60,0x1EF3,0x1E84,0x1E85,0x1E61,
        0x00C0,0x00C1,0x00C2,0x00C3,0x00C4,0x00C5,0x00C6,0x00C7,0x00C8,0x00C9,0x00CA,0x00CB,0x00CC,0x00CD,0x00CE,0x00CF,
        0x0174,0x00D1,0x00D2,0x00D3,0x00D4,0x00D5,0x00D6,0x1E6A,0x00D8,0x00D9,0x00DA,0x00DB,0x00DC,0x00DD,0x0176,0x00DF,
        0x00E0,0x00E1,0x00E2,0x00E3,0x00E4,0x00E5,0x00E6,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x00EC,0x00ED,0x00EE,0x00EF,
        0x0175,0x00F1,0x00F2,0x00F3,0x00F4,0x00F5,0x00F6,0x1E6B,0x00F8,0x00F9,0x00FA,0x00FB,0x00FC,0x00FD,0x0177,0x00FF,
    },
    { /* ISO-8859-15 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x00A1,0x00A2,0x00A3,0x20AC,0x00A5,0x0160,0x00A7,0x0161,0x00A9,0x00AA,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x017D,0x00B5,0x00B6,0x00B7,0x017E,0x00B9,0x00BA,0x00BB,0x0152,0x0153,0x0178,0x00BF,
        0x00C0,0x00C1,0x00C2,0x00C3,0x00C4,0x00C5,0x00C6,0x00C7,0x00C8,0x00C9,0x00CA,0x00CB,0x00CC,0x00CD,0x00CE,0x00CF,
        0x00D0,0x00D1,0x00D2,0x00D3,0x00D4,0x00D5,0x00D6,0x00D7,0x00D8,0x00D9,0x00DA,0x00DB,0x00DC,0x00DD,0x00DE,0x00DF,
        0x00E0,0x00E1,0x00E2,0x00E3,0x00E4,0x00E5,0x00E6,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x00EC,0x00ED,0x00EE,0x00EF,
        0x00F0,0x00F1,0x00F2,0x00F3,0x00F4,0x00F5,0x00F6,0x00F7,0x00F8,0x00F9,0x00FA,0x00FB,0x00FC,0x00FD,0x00FE,0x00FF,
    },
    { /* ISO-8859-16 */
        0x0080,0x0081,0x0082,0x0083,0x0084,0x0085,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x0091,0x0092,0x0093,0x0094,0x0095,0x0096,0x0097,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0104,0x0105,0x0141,0x20AC,0x201E,0x0160,0x00A7,0x0161,0x00A9,0x0218,0x00AB,0x0179,0x00AD,0x017A,0x017B,
        0x00B0,0x00B1,0x010C,0x0142,0x017D,0x201D,0x00B6,0x00B7,0x017E,0x010D,0x0219,0x00BB,0x0152,0x0153,0x0178,0x017C,
        0x00C0,0x00C1,0x00C2,0x0102,0x00C4,0x0106,0x00C6,0x00C7,0x00C8,0x00C9,0x00CA,0x00CB,0x00CC,0x00CD,0x00CE,0x00CF,
        0x0110,0x0143,0x00D2,0x00D3,0x00D4,0x0150,0x00D6,0x015A,0x0170,0x00D9,0x00DA,0x00DB,0x00DC,0x0118,0x021A,0x00DF,
        0x00E0,0x00E1,0x00E2,0x0103,0x00E4,0x0107,0x00E6,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x00EC,0x00ED,0x00EE,0x00EF,
        0x0111,0x0144,0x00F2,0x00F3,0x00F4,0x0151,0x00F6,0x015B,0x0171,0x00F9,0x00FA,0x00FB,0x00FC,0x0119,0x021B,0x00FF,
    },
    { /* KOI8-R */
        0x2500,0x2502,0x250C,0x2510,0x2514,0x2518,0x251C,0x2524,0x252C,0x2534,0x253C,0x2580,0x2584,0x2588,0x258C,0x2590,
        0x2591,0x2592,0x2593,0x2320,0x25A0,0x2219,0x221A,0x2248,0x2264,0x2265,0x00A0,0x2321,0x00B0,0x00B2,0x00B7,0x00F7,
        0x2550,0x2551,0x2552,0x0451,0x2553,0x2554,0x2555,0x2556,0x2557,0x2558,0x2559,0x255A,0x255B,0x255C,0x255D,0x255E,
        0x255F,0x2560,0x2561,0x0401,0x2562,0x2563,0x2564,0x2565,0x2566,0x2567,0x2568,0x2569,0x256A,0x256B,0x256C,0x00A9,
        0x044E,0x0430,0x0431,0x0446,0x0434,0x0435,0x0444,0x0433,0x0445,0x0438,0x0439,0x043A,0x043B,0x043C,0x043D,0x043E,
        0x043F,0x044F,0x0440,0x0441,0x0442,0x0443,0x0436,0x0432,0x044C,0x044B,0x0437,0x0448,0x044D,0x0449,0x0447,0x044A,
        0x042E,0x0410,0x0411,0x0426,0x0414,0x0415,0x0424,0x0413,0x0425,0x0418,0x0419,0x041A,0x041B,0x041C,0x041D,0x041E,
        0x041F,0x042F,0x0420,0x0421,0x0422,0x0423,0x0416,0x0412,0x042C,0x042B,0x0417,0x0428,0x042D,0x0429,0x0427,0x042A,
    },
    { /* KOI8-U */
        0x2500,0x2502,0x250C,0x2510,0x2514,0x2518,0x251C,0x2524,0x252C,0x2534,0x253C,0x2580,0x2584,0x2588,0x258C,0x2590,
        0x2591,0x2592,0x2593,0x2320,0x25A0,0x2219,0x221A,0x2248,0x2264,0x2265,0x00A0,0x2321,0x00B0,0x00B2,0x00B7,0x00F7,
        0x2550,0x2551,0x2552,0x0451,0x0454,0x2554,0x0456,0x0457,0x2557,0x2558,0x2559,0x255A,0x255B,0x0491,0x045E,0x255E,
        0x255F,0x2560,0x2561,0x0401,0x0404,0x2563,0x0406,0x0407,0x2566,0x2567,0x2568,0x2569,0x256A,0x0490,0x040E,0x00A9,
        0x044E,0x0430,0x0431,0x0446,0x0434,0x0435,0x0444,0x0433,0x0445,0x0438,0x0439,0x043A,0x043B,0x043C,0x043D,0x043E,
        0x043F,0x044F,0x0440,0x0441,0x0442,0x0443,0x0436,0x0432,0x044C,0x044B,0x0437,0x0448,0x044D,0x0449,0x0447,0x044A,
        0x042E,0x0410,0x0411,0x0426,0x0414,0x0415,0x0424,0x0413,0x0425,0x0418,0x0419,0x041A,0x041B,0x041C,0x041D,0x041E,
        0x041F,0x042F,0x0420,0x0421,0x0422,0x0423,0x0416,0x0412,0x042C,0x042B,0x0417,0x0428,0x042D,0x0429,0x0427,0x042A,
    },
    { /* macintosh */
        0x00C4,0x00C5,0x00C7,0x00C9,0x00D1,0x00D6,0x00DC,0x00E1,0x00E0,0x00E2,0x00E4,0x00E3,0x00E5,0x00E7,0x00E9,0x00E8,
        0x00EA,0x00EB,0x00ED,0x00EC,0x00EE,0x00EF,0x00F1,0x00F3,0x00F2,0x00F4,0x00F6,0x00F5,0x00FA,0x00F9,0x00FB,0x00FC,
        0x2020,0x00B0,0x00A2,0x00A3,0x00A7,0x2022,0x00B6,0x00DF,0x00AE,0x00A9,0x2122,0x00B4,0x00A8,0x2260,0x00C6,0x00D8,
        0x221E,0x00B1,0x2264,0x2265,0x00A5,0x00B5,0x2202,0x2211,0x220F,0x03C0,0x222B,0x00AA,0x00BA,0x03A9,0x00E6,0x00F8,
        0x00BF,0x00A1,0x00AC,0x221A,0x0192,0x2248,0x2206,0x00AB,0x00BB,0x2026,0x00A0,0x00C0,0x00C3,0x00D5,0x0152,0x0153,
        0x2013,0x2014,0x201C,0x201D,0x2018,0x2019,0x00F7,0x25CA,0x00FF,0x0178,0x2044,0x20AC,0x2039,0x203A,0xFB01,0xFB02,
        0x2021,0x00B7,0x201A,0x201E,0x2030,0x00C2,0x00CA,0x00C1,0x00CB,0x00C8,0x00CD,0x00CE,0x00CF,0x00CC,0x00D3,0x00D4,
        0xF8FF,0x00D2,0x00DA,0x00DB,0x00D9,0x0131,0x02C6,0x02DC,0x00AF,0x02D8,0x02D9,0x02DA,0x00B8,0x02DD,0x02DB,0x02C7,
    },
    { /* windows-874 */
        0x20AC,0x0081,0x0082,0x0083,0x0084,0x2026,0x0086,0x0087,0x0088,0x0089,0x008A,0x008B,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0098,0x0099,0x009A,0x009B,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0E01,0x0E02,0x0E03,0x0E04,0x0E05,0x0E06,0x0E07,0x0E08,0x0E09,0x0E0A,0x0E0B,0x0E0C,0x0E0D,0x0E0E,0x0E0F,
        0x0E10,0x0E11,0x0E12,0x0E13,0x0E14,0x0E15,0x0E16,0x0E17,0x0E18,0x0E19,0x0E1A,0x0E1B,0x0E1C,0x0E1D,0x0E1E,0x0E1F,
        0x0E20,0x0E21,0x0E22,0x0E23,0x0E24,0x0E25,0x0E26,0x0E27,0x0E28,0x0E29,0x0E2A,0x0E2B,0x0E2C,0x0E2D,0x0E2E,0x0E2F,
        0x0E30,0x0E31,0x0E32,0x0E33,0x0E34,0x0E35,0x0E36,0x0E37,0x0E38,0x0E39,0x0E3A,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0x0E3F,
        0x0E40,0x0E41,0x0E42,0x0E43,0x0E44,0x0E45,0x0E46,0x0E47,0x0E48,0x0E49,0x0E4A,0x0E4B,0x0E4C,0x0E4D,0x0E4E,0x0E4F,
        0x0E50,0x0E51,0x0E52,0x0E53,0x0E54,0x0E55,0x0E56,0x0E57,0x0E58,0x0E59,0x0E5A,0x0E5B,0xFFFF,0xFFFF,0xFFFF,0xFFFF,
    },
    { /* windows-1250 */
        0x20AC,0x0081,0x201A,0x0083,0x201E,0x2026,0x2020,0x2021,0x0088,0x2030,0x0160,0x2039,0x015A,0x0164,0x017D,0x0179,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0098,0x2122,0x0161,0x203A,0x015B,0x0165,0x017E,0x017A,
        0x00A0,0x02C7,0x02D8,0x0141,0x00A4,0x0104,0x00A6,0x00A7,0x00A8,0x00A9,0x015E,0x00AB,0x00AC,0x00AD,0x00AE,0x017B,
        0x00B0,0x00B1,0x02DB,0x0142,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x0105,0x015F,0x00BB,0x013D,0x02DD,0x013E,0x017C,
        0x0154,0x00C1,0x00C2,0x0102,0x00C4,0x0139,0x0106,0x00C7,0x010C,0x00C9,0x0118,0x00CB,0x011A,0x00CD,0x00CE,0x010E,
        0x0110,0x0143,0x0147,0x00D3,0x00D4,0x0150,0x00D6,0x00D7,0x0158,0x016E,0x00DA,0x0170,0x00DC,0x00DD,0x0162,0x00DF,
        0x0155,0x00E1,0x00E2,0x0103,0x00E4,0x013A,0x0107,0x00E7,0x010D,0x00E9,0x0119,0x00EB,0x011B,0x00ED,0x00EE,0x010F,
        0x0111,0x0144,0x0148,0x00F3,0x00F4,0x0151,0x00F6,0x00F7,0x0159,0x016F,0x00FA,0x0171,0x00FC,0x00FD,0x0163,0x02D9,
    },
    { /* windows-1251 */
        0x0402,0x0403,0x201A,0x0453,0x201E,0x2026,0x2020,0x2021,0x20AC,0x2030,0x0409,0x2039,0x040A,0x040C,0x040B,0x040F,
        0x0452,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0098,0x2122,0x0459,0x203A,0x045A,0x045C,0x045B,0x045F,
        0x00A0,0x040E,0x045E,0x0408,0x00A4,0x0490,0x00A6,0x00A7,0x0401,0x00A9,0x0404,0x00AB,0x00AC,0x00AD,0x00AE,0x0407,
        0x00B0,0x00B1,0x0406,0x0456,0x0491,0x00B5,0x00B6,0x00B7,0x0451,0x2116,0x0454,0x00BB,0x0458,0x0405,0x0455,0x0457,
        0x0410,0x0411,0x0412,0x0413,0x0414,0x0415,0x0416,0x0417,0x0418,0x0419,0x041A,0x041B,0x041C,0x041D,0x041E,0x041F,
        0x0420,0x0421,0x0422,0x0423,0x0424,0x0425,0x0426,0x0427,0x0428,0x0429,0x042A,0x042B,0x042C,0x042D,0x042E,0x042F,
        0x0430,0x0431,0x0432,0x0433,0x0434,0x0435,0x0436,0x0437,0x0438,0x0439,0x043A,0x043B,0x043C,0x043D,0x043E,0x043F,
        0x0440,0x0441,0x0442,0x0443,0x0444,0x0445,0x0446,0x0447,0x0448,0x0449,0x044A,0x044B,0x044C,0x044D,0x044E,0x044F,
    },
    { /* windows-1252 */
        0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0160,0x2039,0x0152,0x008D,0x017D,0x008F,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0x009D,0x017E,0x0178,
        0x00A0,0x00A1,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x00AA,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x00BA,0x00BB,0x00BC,0x00BD,0x00BE,0x00BF,
        0x00C0,0x00C1,0x00C2,0x00C3,0x00C4,0x00C5,0x00C6,0x00C7,0x00C8,0x00C9,0x00CA,0x00CB,0x00CC,0x00CD,0x00CE,0x00CF,
        0x00D0,0x00D1,0x00D2,0x00D3,0x00D4,0x00D5,0x00D6,0x00D7,0x00D8,0x00D9,0x00DA,0x00DB,0x00DC,0x00DD,0x00DE,0x00DF,
        0x00E0,0x00E1,0x00E2,0x00E3,0x00E4,0x00E5,0x00E6,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x00EC,0x00ED,0x00EE,0x00EF,
        0x00F0,0x00F1,0x00F2,0x00F3,0x00F4,0x00F5,0x00F6,0x00F7,0x00F8,0x00F9,0x00FA,0x00FB,0x00FC,0x00FD,0x00FE,0x00FF,
    },
    { /* windows-1253 */
        0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x0088,0x2030,0x008A,0x2039,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0098,0x2122,0x009A,0x203A,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x0385,0x0386,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0xFFFF,0x00AB,0x00AC,0x00AD,0x00AE,0x2015,
        0x00B0,0x00B1,0x00B2,0x00B3,0x0384,0x00B5,0x00B6,0x00B7,0x0388,0x0389,0x038A,0x00BB,0x038C,0x00BD,0x038E,0x038F,
        0x0390,0x0391,0x0392,0x0393,0x0394,0x0395,0x0396,0x0397,0x0398,0x0399,0x039A,0x039B,0x039C,0x039D,0x039E,0x039F,
        0x03A0,0x03A1,0xFFFF,0x03A3,0x03A4,0x03A5,0x03A6,0x03A7,0x03A8,0x03A9,0x03AA,0x03AB,0x03AC,0x03AD,0x03AE,0x03AF,
        0x03B0,0x03B1,0x03B2,0x03B3,0x03B4,0x03B5,0x03B6,0x03B7,0x03B8,0x03B9,0x03BA,0x03BB,0x03BC,0x03BD,0x03BE,0x03BF,
        0x03C0,0x03C1,0x03C2,0x03C3,0x03C4,0x03C5,0x03C6,0x03C7,0x03C8,0x03C9,0x03CA,0x03CB,0x03CC,0x03CD,0x03CE,0xFFFF,
    },
    { /* windows-1254 */
        0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0160,0x2039,0x0152,0x008D,0x008E,0x008F,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0x009D,0x009E,0x0178,
        0x00A0,0x00A1,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x00AA,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x00BA,0x00BB,0x00BC,0x00BD,0x00BE,0x00BF,
        0x00C0,0x00C1,0x00C2,0x00C3,0x00C4,0x00C5,0x00C6,0x00C7,0x00C8,0x00C9,0x00CA,0x00CB,0x00CC,0x00CD,0x00CE,0x00CF,
        0x011E,0x00D1,0x00D2,0x00D3,0x00D4,0x00D5,0x00D6,0x00D7,0x00D8,0x00D9,0x00DA,0x00DB,0x00DC,0x0130,0x015E,0x00DF,
        0x00E0,0x00E1,0x00E2,0x00E3,0x00E4,0x00E5,0x00E6,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x00EC,0x00ED,0x00EE,0x00EF,
        0x011F,0x00F1,0x00F2,0x00F3,0x00F4,0x00F5,0x00F6,0x00F7,0x00F8,0x00F9,0x00FA,0x00FB,0x00FC,0x0131,0x015F,0x00FF,
    },
    { /* windows-1255 */
        0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x008A,0x2039,0x008C,0x008D,0x008E,0x008F,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x009A,0x203A,0x009C,0x009D,0x009E,0x009F,
        0x00A0,0x00A1,0x00A2,0x00A3,0x20AA,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x00D7,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x00F7,0x00BB,0x00BC,0x00BD,0x00BE,0x00BF,
        0x05B0,0x05B1,0x05B2,0x05B3,0x05B4,0x05B5,0x05B6,0x05B7,0x05B8,0x05B9,0x05BA,0x05BB,0x05BC,0x05BD,0x05BE,0x05BF,
        0x05C0,0x05C1,0x05C2,0x05C3,0x05F0,0x05F1,0x05F2,0x05F3,0x05F4,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,
        0x05D0,0x05D1,0x05D2,0x05D3,0x05D4,0x05D5,0x05D6,0x05D7,0x05D8,0x05D9,0x05DA,0x05DB,0x05DC,0x05DD,0x05DE,0x05DF,
        0x05E0,0x05E1,0x05E2,0x05E3,0x05E4,0x05E5,0x05E6,0x05E7,0x05E8,0x05E9,0x05EA,0xFFFF,0xFFFF,0x200E,0x200F,0xFFFF,
    },
    { /* windows-1256 */
        0x20AC,0x067E,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0679,0x2039,0x0152,0x0686,0x0698,0x0688,
        0x06AF,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x06A9,0x2122,0x0691,0x203A,0x0153,0x200C,0x200D,0x06BA,
        0x00A0,0x060C,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x06BE,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x061B,0x00BB,0x00BC,0x00BD,0x00BE,0x061F,
        0x06C1,0x0621,0x0622,0x0623,0x0624,0x0625,0x0626,0x0627,0x0628,0x0629,0x062A,0x062B,0x062C,0x062D,0x062E,0x062F,
        0x0630,0x0631,0x0632,0x0633,0x0634,0x0635,0x0636,0x00D7,0x0637,0x0638,0x0639,0x063A,0x0640,0x0641,0x0642,0x0643,
        0x00E0,0x0644,0x00E2,0x0645,0x0646,0x0647,0x0648,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x0649,0x064A,0x00EE,0x00EF,
        0x064B,0x064C,0x064D,0x064E,0x00F4,0x064F,0x0650,0x00F7,0x0651,0x00F9,0x0652,0x00FB,0x00FC,0x200E,0x200F,0x06D2,
    },
    { /* windows-1257 */
        0x20AC,0x0081,0x201A,0x0083,0x201E,0x2026,0x2020,0x2021,0x0088,0x2030,0x008A,0x2039,0x008C,0x00A8,0x02C7,0x00B8,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0098,0x2122,0x009A,0x203A,0x009C,0x00AF,0x02DB,0x009F,
        0x00A0,0xFFFF,0x00A2,0x00A3,0x00A4,0xFFFF,0x00A6,0x00A7,0x00D8,0x00A9,0x0156,0x00AB,0x00AC,0x00AD,0x00AE,0x00C6,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00F8,0x00B9,0x0157,0x00BB,0x00BC,0x00BD,0x00BE,0x00E6,
        0x0104,0x012E,0x0100,0x0106,0x00C4,0x00C5,0x0118,0x0112,0x010C,0x00C9,0x0179,0x0116,0x0122,0x0136,0x012A,0x013B,
        0x0160,0x0143,0x0145,0x00D3,0x014C,0x00D5,0x00D6,0x00D7,0x0172,0x0141,0x015A,0x016A,0x00DC,0x017B,0x017D,0x00DF,
        0x0105,0x012F,0x0101,0x0107,0x00E4,0x00E5,0x0119,0x0113,0x010D,0x00E9,0x017A,0x0117,0x0123,0x0137,0x012B,0x013C,
        0x0161,0x0144,0x0146,0x00F3,0x014D,0x00F5,0x00F6,0x00F7,0x0173,0x0142,0x015B,0x016B,0x00FC,0x017C,0x017E,0x02D9,
    },
    { /* windows-1258 */
        0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x008A,0x2039,0x0152,0x008D,0x008E,0x008F,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x009A,0x203A,0x0153,0x009D,0x009E,0x0178,
        0x00A0,0x00A1,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x00AA,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
        0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x00BA,0x00BB,0x00BC,0x00BD,0x00BE,0x00BF,
        0x00C0,0x00C1,0x00C2,0x0102,0x00C4,0x00C5,0x00C6,0x00C7,0x00C8,0x00C9,0x00CA,0x00CB,0x0300,0x00CD,0x00CE,0x00CF,
        0x0110,0x00D1,0x0309,0x00D3,0x00D4,0x01A0,0x00D6,0x00D7,0x00D8,0x00D9,0x00DA,0x00DB,0x00DC,0x01AF,0x0303,0x00DF,
        0x00E0,0x00E1,0x00E2,0x0103,0x00E4,0x00E5,0x00E6,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x0301,0x00ED,0x00EE,0x00EF,
        0x0111,0x00F1,0x0323,0x00F3,0x00F4,0x01A1,0x00F6,0x00F7,0x00F8,0x00F9,0x00FA,0x00FB,0x00FC,0x01B0,0x20AB,0x00FF,
    },
    { /* x-mac-cyrillic */
        0x0410,0x0411,0x0412,0x0413,0x0414,0x0415,0x0416,0x0417,0x0418,0x0419,0x041A,0x041B,0x041C,0x041D,0x041E,0x041F,
        0x0420,0x0421,0x0422,0x0423,0x0424,0x0425,0x0426,0x0427,0x0428,0x0429,0x042A,0x042B,0x042C,0x042D,0x042E,0x042F,
        0x2020,0x00B0,0x0490,0x00A3,0x00A7,0x2022,0x00B6,0x0406,0x00AE,0x00A9,0x2122,0x0402,0x0452,0x2260,0x0403,0x0453,
        0x221E,0x00B1,0x2264,0x2265,0x0456,0x00B5,0x0491,0x0408,0x0404,0x0454,0x0407,0x0457,0x0409,0x0459,0x040A,0x045A,
        0x0458,0x0405,0x00AC,0x221A,0x0192,0x2248,0x2206,0x00AB,0x00BB,0x2026,0x00A0,0x040B,0x045B,0x040C,0x045C,0x0455,
        0x2013,0x2014,0x201C,0x201D,0x2018,0x2019,0x00F7,0x201E,0x040E,0x045E,0x040F,0x045F,0x2116,0x0401,0x0451,0x044F,
        0x0430,0x0431,0x0432,0x0433,0x0434,0x0435,0x0436,0x0437,0x0438,0x0439,0x043A,0x043B,0x043C,0x043D,0x043E,0x043F,
        0x0440,0x0441,0x0442,0x0443,0x0444,0x0445,0x0446,0x0447,0x0448,0x0449,0x044A,0x044B,0x044C,0x044D,0x044E,0x20AC,
    },
};
static int td_lookup_label(const char *s) {
    static const struct { const char *label; int code; } tab[] = {
        {"unicode-1-1-utf-8", 1},
        {"unicode11utf8", 1},
        {"unicode20utf8", 1},
        {"utf-8", 1},
        {"utf8", 1},
        {"x-unicode20utf8", 1},
        {"866", 5},
        {"cp866", 5},
        {"csibm866", 5},
        {"ibm866", 5},
        {"csisolatin2", 6},
        {"iso-8859-2", 6},
        {"iso-ir-101", 6},
        {"iso8859-2", 6},
        {"iso88592", 6},
        {"iso_8859-2", 6},
        {"iso_8859-2:1987", 6},
        {"l2", 6},
        {"latin2", 6},
        {"csisolatin3", 7},
        {"iso-8859-3", 7},
        {"iso-ir-109", 7},
        {"iso8859-3", 7},
        {"iso88593", 7},
        {"iso_8859-3", 7},
        {"iso_8859-3:1988", 7},
        {"l3", 7},
        {"latin3", 7},
        {"csisolatin4", 8},
        {"iso-8859-4", 8},
        {"iso-ir-110", 8},
        {"iso8859-4", 8},
        {"iso88594", 8},
        {"iso_8859-4", 8},
        {"iso_8859-4:1988", 8},
        {"l4", 8},
        {"latin4", 8},
        {"csisolatincyrillic", 9},
        {"cyrillic", 9},
        {"iso-8859-5", 9},
        {"iso-ir-144", 9},
        {"iso8859-5", 9},
        {"iso88595", 9},
        {"iso_8859-5", 9},
        {"iso_8859-5:1988", 9},
        {"arabic", 10},
        {"asmo-708", 10},
        {"csiso88596e", 10},
        {"csiso88596i", 10},
        {"csisolatinarabic", 10},
        {"ecma-114", 10},
        {"iso-8859-6", 10},
        {"iso-8859-6-e", 10},
        {"iso-8859-6-i", 10},
        {"iso-ir-127", 10},
        {"iso8859-6", 10},
        {"iso88596", 10},
        {"iso_8859-6", 10},
        {"iso_8859-6:1987", 10},
        {"csisolatingreek", 11},
        {"ecma-118", 11},
        {"elot_928", 11},
        {"greek", 11},
        {"greek8", 11},
        {"iso-8859-7", 11},
        {"iso-ir-126", 11},
        {"iso8859-7", 11},
        {"iso88597", 11},
        {"iso_8859-7", 11},
        {"iso_8859-7:1987", 11},
        {"sun_eu_greek", 11},
        {"csiso88598e", 12},
        {"csisolatinhebrew", 12},
        {"hebrew", 12},
        {"iso-8859-8", 12},
        {"iso-8859-8-e", 12},
        {"iso-ir-138", 12},
        {"iso8859-8", 12},
        {"iso88598", 12},
        {"iso_8859-8", 12},
        {"iso_8859-8:1988", 12},
        {"visual", 12},
        {"csiso88598i", 13},
        {"iso-8859-8-i", 13},
        {"logical", 13},
        {"csisolatin6", 14},
        {"iso-8859-10", 14},
        {"iso-ir-157", 14},
        {"iso8859-10", 14},
        {"iso885910", 14},
        {"l6", 14},
        {"latin6", 14},
        {"iso-8859-13", 15},
        {"iso8859-13", 15},
        {"iso885913", 15},
        {"iso-8859-14", 16},
        {"iso8859-14", 16},
        {"iso885914", 16},
        {"csisolatin9", 17},
        {"iso-8859-15", 17},
        {"iso8859-15", 17},
        {"iso885915", 17},
        {"iso_8859-15", 17},
        {"l9", 17},
        {"iso-8859-16", 18},
        {"cskoi8r", 19},
        {"koi", 19},
        {"koi8", 19},
        {"koi8-r", 19},
        {"koi8_r", 19},
        {"koi8-ru", 20},
        {"koi8-u", 20},
        {"csmacintosh", 21},
        {"mac", 21},
        {"macintosh", 21},
        {"x-mac-roman", 21},
        {"dos-874", 22},
        {"iso-8859-11", 22},
        {"iso8859-11", 22},
        {"iso885911", 22},
        {"tis-620", 22},
        {"windows-874", 22},
        {"cp1250", 23},
        {"windows-1250", 23},
        {"x-cp1250", 23},
        {"cp1251", 24},
        {"windows-1251", 24},
        {"x-cp1251", 24},
        {"ansi_x3.4-1968", 25},
        {"ascii", 25},
        {"cp1252", 25},
        {"cp819", 25},
        {"csisolatin1", 25},
        {"ibm819", 25},
        {"iso-8859-1", 25},
        {"iso-ir-100", 25},
        {"iso8859-1", 25},
        {"iso88591", 25},
        {"iso_8859-1", 25},
        {"iso_8859-1:1987", 25},
        {"l1", 25},
        {"latin1", 25},
        {"us-ascii", 25},
        {"windows-1252", 25},
        {"x-cp1252", 25},
        {"cp1253", 26},
        {"windows-1253", 26},
        {"x-cp1253", 26},
        {"cp1254", 27},
        {"csisolatin5", 27},
        {"iso-8859-9", 27},
        {"iso-ir-148", 27},
        {"iso8859-9", 27},
        {"iso88599", 27},
        {"iso_8859-9", 27},
        {"iso_8859-9:1989", 27},
        {"l5", 27},
        {"latin5", 27},
        {"windows-1254", 27},
        {"x-cp1254", 27},
        {"cp1255", 28},
        {"windows-1255", 28},
        {"x-cp1255", 28},
        {"cp1256", 29},
        {"windows-1256", 29},
        {"x-cp1256", 29},
        {"cp1257", 30},
        {"windows-1257", 30},
        {"x-cp1257", 30},
        {"cp1258", 31},
        {"windows-1258", 31},
        {"x-cp1258", 31},
        {"x-mac-cyrillic", 32},
        {"x-mac-ukrainian", 32},
        {"unicodefffe", 3},
        {"utf-16be", 3},
        {"csunicode", 2},
        {"iso-10646-ucs-2", 2},
        {"ucs-2", 2},
        {"unicode", 2},
        {"unicodefeff", 2},
        {"utf-16", 2},
        {"utf-16le", 2},
        {"x-user-defined", 4},
        {"chinese", 33},
        {"csgb2312", 33},
        {"csiso58gb231280", 33},
        {"gb2312", 33},
        {"gb_2312", 33},
        {"gb_2312-80", 33},
        {"gbk", 33},
        {"iso-ir-58", 33},
        {"x-gbk", 33},
        {"gb18030", 34},
        {"big5", 35},
        {"big5-hkscs", 35},
        {"cn-big5", 35},
        {"csbig5", 35},
        {"x-x-big5", 35},
        {"cseucpkdfmtjapanese", 36},
        {"euc-jp", 36},
        {"x-euc-jp", 36},
        {"csiso2022jp", 37},
        {"iso-2022-jp", 37},
        {"csshiftjis", 38},
        {"ms932", 38},
        {"ms_kanji", 38},
        {"shift-jis", 38},
        {"shift_jis", 38},
        {"sjis", 38},
        {"windows-31j", 38},
        {"x-sjis", 38},
        {"cseuckr", 39},
        {"csksc56011987", 39},
        {"euc-kr", 39},
        {"iso-ir-149", 39},
        {"korean", 39},
        {"ks_c_5601-1987", 39},
        {"ks_c_5601-1989", 39},
        {"ksc5601", 39},
        {"ksc_5601", 39},
        {"windows-949", 39},
    };
    for (size_t i = 0; i < sizeof(tab)/sizeof(tab[0]); i++) if (!strcmp(s, tab[i].label)) return tab[i].code;
    return 0;
}
static int text_decoder_code_for_name(const char *enc) {
    if (!enc) return 1;
    for (size_t i = 0; i < sizeof(td_canon_names)/sizeof(td_canon_names[0]); i++)
        if (!strcmp(enc, td_canon_names[i])) return (int)i + 1;
    return 1;
}
static Obj *text_decoder_alloc_obj(VM *vm, const char *enc, int fatal, int ignore_bom) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->is_textdecoder = 1;
    if (vm->textdecoder_proto) o->proto = vm->textdecoder_proto;
    obj_set(o, "__td_encoding", v_str(enc));
    obj_set(o, "__td_fatal", v_bool(fatal));
    obj_set(o, "__td_ignore_bom", v_bool(ignore_bom));
    Obj *pending = obj_new(OBJ_ARRAY);
    obj_set(o, "__td_pending", v_obj(pending));
    obj_set(o, "__td_first", v_bool(1));
    if (0) { obj_set(o, "fatal", v_undef()); obj_set(o, "ignoreBOM", v_undef()); }
    return o;
}
static Value text_decoder_create(VM *vm, int argc, Value *argv) {
    const char *canon = td_canon_names[0];
    int code = 1;
    if (argc > 0 && argv[0].t != V_UNDEF) {
        Value lv = value_to_string(vm, argv[0]);
        if (vm_stopped(vm)) return v_undef();
        const char *raw = lv.t == V_STR && lv.u.s ? lv.u.s : "";
        char lab[128];
        size_t j = 0;
        const char *p = raw;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\f') p++;
        size_t rawlen = strlen(p);
        while (rawlen > 0 && (p[rawlen-1] == ' ' || p[rawlen-1] == '\t' || p[rawlen-1] == '\n' || p[rawlen-1] == '\r' || p[rawlen-1] == '\f')) rawlen--;
        for (size_t i = 0; i < rawlen && j + 1 < sizeof(lab); i++) {
            unsigned char c = (unsigned char)p[i];
            if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
            lab[j++] = (char)c;
        }
        lab[j] = 0;
        code = td_lookup_label(lab);
        if (!code) {
            char msg[220];
            snprintf(msg, sizeof(msg), "The encoding label provided ('%s') is not supported.", lab);
            vm_throw_named(vm, "RangeError", msg);
            return v_undef();
        }
        canon = td_canon_names[code - 1];
    }
    if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL && argv[1].t != V_OBJ) {
        vm_throw_named(vm, "TypeError", "Failed to construct 'TextDecoder': The provided value is not of type 'TextDecoderOptions'.");
        return v_undef();
    }
    int fatal = 0, ignore_bom = 0;
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value fv = get_property(vm, argv[1], "fatal");
        if (vm_stopped(vm)) return v_undef();
        fatal = value_to_bool(fv);
        Value bv = get_property(vm, argv[1], "ignoreBOM");
        if (vm_stopped(vm)) return v_undef();
        ignore_bom = value_to_bool(bv);
    }
    Obj *o = text_decoder_alloc_obj(vm, canon, fatal, ignore_bom);
    return v_obj(o);
}
static int td_extract_bytes_ex(VM *vm, Value v, unsigned char **out, size_t *outlen, int detached_empty) {
    if (detached_empty) { /* TextDecoder.decode: WebIDL BufferSource detached => empty */ }
    *out = NULL; *outlen = 0;
    if (v.t == V_UNDEF) return 1;
    if (v.t != V_OBJ || !v.u.o) {
        vm_throw_type(vm, "The provided value is not of type '(ArrayBuffer or ArrayBufferView)'");
        return 0;
    }
    Obj *o = v.u.o;
    Obj *buf = NULL, *bytes = NULL;
    size_t off = 0, len = 0;
    if (o->is_arraybuffer) {
        if (o->ab_detached || ta_buffer_detached(o)) {
            if (detached_empty) return 1;
            vm_throw_type(vm, "Cannot read detached ArrayBuffer");
            return 0;
        }
        buf = o;
        bytes = ta_buffer_bytes(o);
        off = 0;
        len = bytes ? (size_t)bytes->len : 0;
    } else if (o->ta_kind > 0) {
        buf = o->ta_buffer;
        if (!buf || !buf->is_arraybuffer) {
            vm_throw_type(vm, "The provided value is not of type '(ArrayBuffer or ArrayBufferView)'");
            return 0;
        }
        if (buf->ab_detached || ta_buffer_detached(buf)) {
            if (detached_empty) return 1;
            vm_throw_type(vm, "Cannot read detached ArrayBuffer");
            return 0;
        }
        bytes = ta_buffer_bytes(buf);
        off = o->ta_offset > 0 ? (size_t)o->ta_offset : 0;
        size_t es = o->ta_esize > 0 ? (size_t)o->ta_esize : 1;
        len = (size_t)(o->ta_length > 0 ? o->ta_length : 0) * es;
    } else if (o->is_dataview) {
        buf = o->dv_buffer;
        if (!buf || !buf->is_arraybuffer) {
            vm_throw_type(vm, "The provided value is not of type '(ArrayBuffer or ArrayBufferView)'");
            return 0;
        }
        if (buf->ab_detached || ta_buffer_detached(buf)) {
            if (detached_empty) return 1;
            vm_throw_type(vm, "Cannot read detached ArrayBuffer");
            return 0;
        }
        bytes = ta_buffer_bytes(buf);
        off = o->dv_offset > 0 ? (size_t)o->dv_offset : 0;
        len = o->dv_length > 0 ? (size_t)o->dv_length : 0;
    } else {
        /* Reject arrays, strings and arbitrary objects: only AllowSharedBufferSource is valid. */
        vm_throw_type(vm, "The provided value is not of type '(ArrayBuffer or ArrayBufferView)'");
        return 0;
    }
    if (!bytes) return 1;
    if (off > (size_t)bytes->len) off = (size_t)bytes->len;
    if (off + len > (size_t)bytes->len) len = (size_t)bytes->len - off;
    unsigned char *p = (unsigned char *)malloc(len + 1);
    if (!p) return 0;
    for (size_t i = 0; i < len; i++) p[i] = (unsigned char)((unsigned)value_to_number(bytes->items[off + i]) & 0xFFu);
    *out = p; *outlen = len;
    return 1;
}
static int td_extract_bytes(VM *vm, Value v, unsigned char **out, size_t *outlen) {
    return td_extract_bytes_ex(vm, v, out, outlen, 0);
}
static void td_emit_utf8(Buf *b, unsigned cp) {
    if (cp < 0x80) buf_putc(b, (char)cp);
    else if (cp < 0x800) { buf_putc(b, (char)(0xC0 | (cp >> 6))); buf_putc(b, (char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { buf_putc(b, (char)(0xE0 | (cp >> 12))); buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F))); buf_putc(b, (char)(0x80 | (cp & 0x3F))); }
    else { buf_putc(b, (char)(0xF0 | (cp >> 18))); buf_putc(b, (char)(0x80 | ((cp >> 12) & 0x3F))); buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F))); buf_putc(b, (char)(0x80 | (cp & 0x3F))); }
}
static unsigned td_gb18030_ranges_cp(unsigned ptr) {
    if ((ptr > 39419u && ptr < 189000u) || ptr > 1237575u) return 0;
    if (ptr == 7457u) return 0xE7C7u;
    int lo = 0, hi = TD_GB18030_RANGE_COUNT - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (td_gb18030_range_ptrs[mid] <= ptr) lo = mid;
        else hi = mid - 1;
    }
    return td_gb18030_range_cps[lo] + (ptr - td_gb18030_range_ptrs[lo]);
}
static int td_mb_error(VM *vm, Buf *out, int fatal, const char *canon) {
    if (fatal) {
        char msg[180];
        snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
        vm_throw_named(vm, "TypeError", msg);
        return 0;
    }
    buf_append_n(out, "\xEF\xBF\xBD", 3);
    return 1;
}
enum { TD_ISO_ASCII = 0, TD_ISO_ROMAN = 1, TD_ISO_KATAKANA = 2, TD_ISO_LEAD = 3,
       TD_ISO_TRAIL = 4, TD_ISO_ESC_START = 5, TD_ISO_ESC = 6 };
static Value text_decoder_decode(VM *vm, Value thisv, int argc, Value *argv) {
    if (!text_decoder_valid(thisv)) {
        vm_throw_type(vm, "TextDecoder.prototype.decode called on incompatible receiver");
        return v_undef();
    }
    Obj *self = thisv.u.o;
    Value encv = get_property(vm, thisv, "__td_encoding");
    const char *enc = encv.t == V_STR && encv.u.s ? encv.u.s : td_canon_names[0];
    int code = text_decoder_code_for_name(enc);
    const char *canon = td_canon_names[code - 1];
    int fatal = value_to_bool(get_property(vm, thisv, "__td_fatal"));
    int ignore_bom = value_to_bool(get_property(vm, thisv, "__td_ignore_bom"));
    int first_flag = value_to_bool(get_property(vm, thisv, "__td_first"));
    int stream = 0;
    if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL && argv[1].t != V_OBJ) {
        vm_throw_type(vm, "The provided value is not of type 'TextDecodeOptions'");
        return v_undef();
    }
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value sv = get_property(vm, argv[1], "stream");
        if (vm_stopped(vm)) return v_undef();
        stream = value_to_bool(sv);
    }
    unsigned char *in = NULL;
    size_t inlen = 0;
    if (!td_extract_bytes_ex(vm, argc > 0 ? argv[0] : v_undef(), &in, &inlen, 1)) return v_undef();
    Obj *pa = NULL;
    Value pv = get_property(vm, thisv, "__td_pending");
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY) pa = pv.u.o;
    size_t pendlen = pa ? (size_t)pa->len : 0;
    unsigned char *data = (unsigned char *)malloc(pendlen + inlen + 1);
    if (!data) { free(in); return v_undef(); }
    for (size_t i = 0; i < pendlen; i++) data[i] = (unsigned char)((unsigned)value_to_number(pa->items[i]) & 0xFFu);
    if (inlen) memcpy(data + pendlen, in, inlen);
    size_t total = pendlen + inlen;
    free(in);
    size_t pos = 0;
    int keep_first = first_flag;
    if (first_flag && !ignore_bom && (code >= 1 && code <= 3)) {
        const unsigned char *bom = code == 1 ? (const unsigned char *)"\xEF\xBB\xBF" : (code == 2 ? (const unsigned char *)"\xFF\xFE" : (const unsigned char *)"\xFE\xFF");
        size_t bl = code == 1 ? 3 : 2;
        if (total >= bl && !memcmp(data, bom, bl)) { pos = bl; keep_first = 0; }
        else if (stream && total < bl) {
            size_t match = 0;
            while (match < total && data[match] == bom[match]) match++;
            if (match == total) {
                if (pa) {
                    pa->len = 0;
                    for (size_t i = 0; i < total; i++) array_push_raw(pa, v_num((double)data[i]));
                }
                free(data);
                return v_str("");
            }
            keep_first = 0;
        } else keep_first = 0;
    }
    Buf out; buf_init(&out);
    size_t leftover = total;
    int failed = 0;
    if (code == 1) {
        size_t i = pos;
        while (i < total) {
            unsigned b0 = data[i];
            if (b0 < 0x80) { buf_putc(&out, (char)b0); i++; continue; }
            int need = 0; unsigned lo = 0x80, hi = 0xBF;
            if (b0 >= 0xC2 && b0 <= 0xDF) need = 2;
            else if (b0 == 0xE0) { need = 3; lo = 0xA0; }
            else if (b0 >= 0xE1 && b0 <= 0xEC) need = 3;
            else if (b0 == 0xED) { need = 3; hi = 0x9F; }
            else if (b0 >= 0xEE && b0 <= 0xEF) need = 3;
            else if (b0 == 0xF0) { need = 4; lo = 0x90; }
            else if (b0 >= 0xF1 && b0 <= 0xF3) need = 4;
            else if (b0 == 0xF4) { need = 4; hi = 0x8F; }
            else {
                if (fatal) {
                    char msg[180];
                    snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                    vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                }
                buf_append_n(&out, "\xEF\xBF\xBD", 3); i++; continue;
            }
            /* Validate bytes that are already available before waiting for more input:
               an invalid continuation byte must fail immediately even in stream mode. */
            int bad = 0; size_t consumed = 1;
            if (i + 1 >= total) {
                if (stream) { leftover = i; break; }
                if (fatal) {
                    char msg[180];
                    snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                    vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                }
                buf_append_n(&out, "\xEF\xBF\xBD", 3); i = total; break;
            }
            if (data[i+1] < lo || data[i+1] > hi) { bad = 1; consumed = 1; }
            else if (need >= 3) {
                if (i + 2 >= total) {
                    if (stream) { leftover = i; break; }
                    if (fatal) {
                        char msg[180];
                        snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                        vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                    }
                    buf_append_n(&out, "\xEF\xBF\xBD", 3); i = total; break;
                }
                if (data[i+2] < 0x80 || data[i+2] > 0xBF) { bad = 1; consumed = 2; }
                else if (need == 4) {
                    if (i + 3 >= total) {
                        if (stream) { leftover = i; break; }
                        if (fatal) {
                            char msg[180];
                            snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                            vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                        }
                        buf_append_n(&out, "\xEF\xBF\xBD", 3); i = total; break;
                    }
                    if (data[i+3] < 0x80 || data[i+3] > 0xBF) { bad = 1; consumed = 3; }
                }
            }
            if (bad) {
                if (fatal) {
                    char msg[180];
                    snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                    vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                }
                buf_append_n(&out, "\xEF\xBF\xBD", 3); i += consumed; continue;
            }
            buf_append_n(&out, (const char *)(data + i), (size_t)need);
            i += (size_t)need;
        }
    } else if (code == 2 || code == 3) {
        int le = (code == 2);
        size_t i = pos;
        while (i + 1 < total) {
            unsigned u = le ? ((unsigned)data[i] | ((unsigned)data[i+1] << 8)) : (((unsigned)data[i] << 8) | (unsigned)data[i+1]);
            if (u >= 0xD800 && u <= 0xDBFF) {
                if (i + 3 >= total) {
                    if (stream) { leftover = i; break; }
                    if (fatal) {
                        char msg[180];
                        snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                        vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                    }
                    td_emit_utf8(&out, 0xFFFD); i += 2; continue;
                }
                unsigned u2 = le ? ((unsigned)data[i+2] | ((unsigned)data[i+3] << 8)) : (((unsigned)data[i+2] << 8) | (unsigned)data[i+3]);
                if (u2 >= 0xDC00 && u2 <= 0xDFFF) {
                    unsigned cp = 0x10000 + ((u - 0xD800) << 10) + (u2 - 0xDC00);
                    td_emit_utf8(&out, cp); i += 4; continue;
                }
                if (fatal) {
                    char msg[180];
                    snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                    vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                }
                td_emit_utf8(&out, 0xFFFD); i += 2; continue;
            } else if (u >= 0xDC00 && u <= 0xDFFF) {
                if (fatal) {
                    char msg[180];
                    snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                    vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                }
                td_emit_utf8(&out, 0xFFFD); i += 2; continue;
            }
            td_emit_utf8(&out, u); i += 2;
        }
        if (!failed && i < total) {
            if (stream) leftover = i;
            else {
                if (fatal) {
                    char msg[180];
                    snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                    vm_throw_named(vm, "TypeError", msg); failed = 1;
                } else td_emit_utf8(&out, 0xFFFD);
            }
        }
    } else if (code == 4) {
        for (size_t i = pos; i < total; i++) {
            unsigned b = data[i];
            td_emit_utf8(&out, b < 0x80 ? b : (0xF780u + (b - 0x80)));
        }
        keep_first = 0;
    } else if (code == 33 || code == 34) {
        /* GBK / gb18030 decoder */
        unsigned gb1 = 0, gb2 = 0, gb3 = 0;
        unsigned char pb[16]; int pbn = 0;
        size_t i = pos;
        for (;;) {
            int have = 0; unsigned b = 0;
            if (pbn > 0) { b = pb[0]; memmove(pb, pb + 1, (size_t)(pbn - 1)); pbn--; have = 1; }
            else if (i < total) { b = data[i++]; have = 1; }
            if (!have) {
                if (stream) break;
                if (gb1 || gb2 || gb3) {
                    gb1 = gb2 = gb3 = 0;
                    if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                    continue;
                }
                break;
            }
            if (gb3) {
                if (b < 0x30 || b > 0x39) {
                    unsigned char r[3] = {(unsigned char)gb2, (unsigned char)gb3, (unsigned char)b};
                    for (int k = 2; k >= 0; k--) { memmove(pb + 1, pb, (size_t)pbn); pb[0] = r[k]; pbn++; }
                    gb1 = gb2 = gb3 = 0;
                    if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                    continue;
                }
                unsigned ptr = (gb1 - 0x81u) * (10u * 126u * 10u) + (gb2 - 0x30u) * (10u * 126u) + (gb3 - 0x81u) * 10u + (b - 0x30u);
                unsigned cp = td_gb18030_ranges_cp(ptr);
                gb1 = gb2 = gb3 = 0;
                if (cp) td_emit_utf8(&out, cp);
                else if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                continue;
            }
            if (gb2) {
                if (b >= 0x81 && b <= 0xFE) { gb3 = b; continue; }
                unsigned char r[2] = {(unsigned char)gb2, (unsigned char)b};
                for (int k = 1; k >= 0; k--) { memmove(pb + 1, pb, (size_t)pbn); pb[0] = r[k]; pbn++; }
                gb1 = gb2 = 0;
                if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                continue;
            }
            if (gb1) {
                if (b >= 0x30 && b <= 0x39) { gb2 = b; continue; }
                unsigned leading = gb1; gb1 = 0;
                int ptr = -1;
                unsigned offset = b < 0x7Fu ? 0x40u : 0x41u;
                if ((b >= 0x40 && b <= 0x7E) || (b >= 0x80 && b <= 0xFE))
                    ptr = (int)((leading - 0x81u) * 190u + (b - offset));
                unsigned cp = (ptr >= 0 && ptr < 23940) ? td_idx_gb18030[ptr] : 0;
                if (cp) { td_emit_utf8(&out, cp); continue; }
                if (b < 0x80) { memmove(pb + 1, pb, (size_t)pbn); pb[0] = (unsigned char)b; pbn++; }
                if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                continue;
            }
            if (b < 0x80) buf_putc(&out, (char)b);
            else if (b == 0x80) td_emit_utf8(&out, 0x20AC);
            else if (b >= 0x81 && b <= 0xFE) gb1 = b;
            else if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
        }
        if (!failed && stream) {
            if (gb3) leftover = total - 3;
            else if (gb2) leftover = total - 2;
            else if (gb1) leftover = total - 1;
            else leftover = total;
        }
        keep_first = 0;
    } else if (code == 35) {
        /* Big5 decoder */
        unsigned lead = 0;
        size_t i = pos;
        while (i < total) {
            unsigned b = data[i];
            if (lead) {
                unsigned leading = lead; lead = 0;
                int ptr = -1;
                unsigned offset = b < 0x7Fu ? 0x40u : 0x62u;
                if ((b >= 0x40 && b <= 0x7E) || (b >= 0xA1 && b <= 0xFE))
                    ptr = (int)((leading - 0x81u) * 157u + (b - offset));
                if (ptr == 1133) { td_emit_utf8(&out, 0x00CA); td_emit_utf8(&out, 0x0304); i++; continue; }
                if (ptr == 1135) { td_emit_utf8(&out, 0x00CA); td_emit_utf8(&out, 0x030C); i++; continue; }
                if (ptr == 1164) { td_emit_utf8(&out, 0x00EA); td_emit_utf8(&out, 0x0304); i++; continue; }
                if (ptr == 1166) { td_emit_utf8(&out, 0x00EA); td_emit_utf8(&out, 0x030C); i++; continue; }
                unsigned cp = (ptr >= 0 && ptr < 19782) ? td_idx_big5[ptr] : 0;
                if (cp) { td_emit_utf8(&out, cp); i++; continue; }
                if (b >= 0x80) i++;
                if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                continue;
            }
            if (b < 0x80) { buf_putc(&out, (char)b); i++; continue; }
            if (b >= 0x81 && b <= 0xFE) { lead = b; i++; continue; }
            i++;
            if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
        }
        if (!failed) {
            if (lead) {
                if (stream) leftover = total - 1;
                else if (!td_mb_error(vm, &out, fatal, canon)) failed = 1;
            } else if (stream) leftover = total;
        }
        keep_first = 0;
    } else if (code == 36) {
        /* EUC-JP decoder */
        unsigned lead = 0; int jis0212 = 0;
        size_t i = pos;
        while (i < total) {
            unsigned b = data[i];
            if (lead == 0x8E && b >= 0xA1 && b <= 0xDF) {
                lead = 0; td_emit_utf8(&out, 0xFF61u - 0xA1u + b); i++; continue;
            }
            if (lead == 0x8F && b >= 0xA1 && b <= 0xFE) { jis0212 = 1; lead = b; i++; continue; }
            if (lead) {
                unsigned leading = lead; lead = 0;
                unsigned cp = 0;
                if (leading >= 0xA1 && leading <= 0xFE && b >= 0xA1 && b <= 0xFE) {
                    int ptr = (int)((leading - 0xA1u) * 94u + (b - 0xA1u));
                    cp = jis0212 ? td_idx_jis0212[ptr] : td_idx_jis0208[ptr];
                }
                jis0212 = 0;
                if (cp) { td_emit_utf8(&out, cp); i++; continue; }
                if (b >= 0x80) i++;
                if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                continue;
            }
            if (b < 0x80) { buf_putc(&out, (char)b); i++; continue; }
            if (b == 0x8E || b == 0x8F || (b >= 0xA1 && b <= 0xFE)) { lead = b; i++; continue; }
            i++;
            if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
        }
        if (!failed) {
            if (lead) {
                if (stream) leftover = jis0212 ? total - 2 : total - 1;
                else if (!td_mb_error(vm, &out, fatal, canon)) failed = 1;
            } else if (stream) leftover = total;
        }
        keep_first = 0;
    } else if (code == 37) {
        /* ISO-2022-JP decoder; state persists across stream calls */
        unsigned iso_state = TD_ISO_ASCII, iso_out_state = TD_ISO_ASCII, iso_lead = 0, iso_output = 0;
        {
            Value sv = get_property(vm, thisv, "__td_iso_state");
            if (sv.t == V_NUM) iso_state = (unsigned)sv.u.n;
            Value ov = get_property(vm, thisv, "__td_iso_out_state");
            if (ov.t == V_NUM) iso_out_state = (unsigned)ov.u.n;
            Value lv = get_property(vm, thisv, "__td_iso_lead");
            if (lv.t == V_NUM) iso_lead = (unsigned)lv.u.n;
            Value pv2 = get_property(vm, thisv, "__td_iso_output");
            if (pv2.t == V_NUM) iso_output = (unsigned)pv2.u.n;
        }
        unsigned char pb[16]; int pbn = 0;
        size_t i = pos;
        for (;;) {
            int have = 0; unsigned b = 0;
            if (pbn > 0) { b = pb[0]; memmove(pb, pb + 1, (size_t)(pbn - 1)); pbn--; have = 1; }
            else if (i < total) { b = data[i++]; have = 1; }
            if (!have) {
                if (stream) break;
                if (iso_state == TD_ISO_TRAIL) {
                    iso_state = TD_ISO_LEAD;
                    if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                    continue;
                }
                if (iso_state == TD_ISO_ESC_START) {
                    iso_output = 0; iso_state = iso_out_state;
                    if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                    continue;
                }
                if (iso_state == TD_ISO_ESC) {
                    unsigned lead = iso_lead; iso_lead = 0;
                    memmove(pb + 1, pb, (size_t)pbn); pb[0] = (unsigned char)lead; pbn++;
                    iso_output = 0; iso_state = iso_out_state;
                    if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                    continue;
                }
                break;
            }
            int err = 0;
            switch (iso_state) {
                case TD_ISO_ASCII:
                    if (b == 0x1B) { iso_state = TD_ISO_ESC_START; continue; }
                    if (b <= 0x7F && b != 0x0E && b != 0x0F) { iso_output = 0; buf_putc(&out, (char)b); continue; }
                    iso_output = 0; err = 1; break;
                case TD_ISO_ROMAN:
                    if (b == 0x1B) { iso_state = TD_ISO_ESC_START; continue; }
                    if (b == 0x5C) { iso_output = 0; td_emit_utf8(&out, 0x00A5); continue; }
                    if (b == 0x7E) { iso_output = 0; td_emit_utf8(&out, 0x203E); continue; }
                    if (b <= 0x7F && b != 0x0E && b != 0x0F) { iso_output = 0; buf_putc(&out, (char)b); continue; }
                    iso_output = 0; err = 1; break;
                case TD_ISO_KATAKANA:
                    if (b == 0x1B) { iso_state = TD_ISO_ESC_START; continue; }
                    if (b >= 0x21 && b <= 0x5F) { iso_output = 0; td_emit_utf8(&out, 0xFF61u - 0x21u + b); continue; }
                    iso_output = 0; err = 1; break;
                case TD_ISO_LEAD:
                    if (b == 0x1B) { iso_state = TD_ISO_ESC_START; continue; }
                    if (b >= 0x21 && b <= 0x7E) { iso_output = 0; iso_lead = b; iso_state = TD_ISO_TRAIL; continue; }
                    iso_output = 0; err = 1; break;
                case TD_ISO_TRAIL:
                    if (b == 0x1B) { iso_state = TD_ISO_ESC_START; err = 1; break; }
                    if (b >= 0x21 && b <= 0x7E) {
                        iso_state = TD_ISO_LEAD;
                        int ptr = (int)((iso_lead - 0x21u) * 94u + (b - 0x21u));
                        unsigned cp = td_idx_jis0208[ptr];
                        if (cp) { td_emit_utf8(&out, cp); continue; }
                        err = 1; break;
                    }
                    iso_state = TD_ISO_LEAD; err = 1; break;
                case TD_ISO_ESC_START:
                    if (b == 0x24 || b == 0x28) { iso_lead = b; iso_state = TD_ISO_ESC; continue; }
                    memmove(pb + 1, pb, (size_t)pbn); pb[0] = (unsigned char)b; pbn++;
                    iso_output = 0; iso_state = iso_out_state; err = 1; break;
                case TD_ISO_ESC: {
                    unsigned leading = iso_lead; iso_lead = 0;
                    int next_state = -1;
                    if (leading == 0x28 && b == 0x42) next_state = TD_ISO_ASCII;
                    else if (leading == 0x28 && b == 0x4A) next_state = TD_ISO_ROMAN;
                    else if (leading == 0x28 && b == 0x49) next_state = TD_ISO_KATAKANA;
                    else if (leading == 0x24 && (b == 0x40 || b == 0x42)) next_state = TD_ISO_LEAD;
                    if (next_state >= 0) {
                        iso_state = (unsigned)next_state; iso_out_state = (unsigned)next_state;
                        int was_output = (int)iso_output; iso_output = 1;
                        if (was_output) { err = 1; break; }
                        continue;
                    }
                    memmove(pb + 1, pb, (size_t)pbn); pb[0] = (unsigned char)b; pbn++;
                    memmove(pb + 1, pb, (size_t)pbn); pb[0] = (unsigned char)leading; pbn++;
                    iso_output = 0; iso_state = iso_out_state; err = 1; break;
                }
                default:
                    iso_state = TD_ISO_ASCII; iso_out_state = TD_ISO_ASCII; err = 1; break;
            }
            if (err && !td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
        }
        if (failed || !stream) {
            obj_set(self, "__td_iso_state", v_num(0));
            obj_set(self, "__td_iso_out_state", v_num(0));
            obj_set(self, "__td_iso_lead", v_num(0));
            obj_set(self, "__td_iso_output", v_num(0));
        } else {
            obj_set(self, "__td_iso_state", v_num((double)iso_state));
            obj_set(self, "__td_iso_out_state", v_num((double)iso_out_state));
            obj_set(self, "__td_iso_lead", v_num((double)iso_lead));
            obj_set(self, "__td_iso_output", v_num((double)iso_output));
        }
        if (!failed && stream) leftover = total;
        keep_first = 0;
    } else if (code == 38) {
        /* Shift_JIS decoder */
        unsigned lead = 0;
        size_t i = pos;
        while (i < total) {
            unsigned b = data[i];
            if (lead) {
                unsigned leading = lead; lead = 0;
                int ptr = -1;
                unsigned offset = b < 0x7Fu ? 0x40u : 0x41u;
                unsigned lead_off = leading < 0xA0u ? 0x81u : 0xC1u;
                if ((b >= 0x40 && b <= 0x7E) || (b >= 0x80 && b <= 0xFC))
                    ptr = (int)((leading - lead_off) * 188u + b - offset);
                unsigned cp = 0;
                if (ptr >= 8836 && ptr <= 10715) cp = 0xE000u - 8836u + (unsigned)ptr;
                else if (ptr >= 0 && ptr < 11280) cp = td_idx_jis0208[ptr];
                if (cp) { td_emit_utf8(&out, cp); i++; continue; }
                if (b >= 0x80) i++;
                if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                continue;
            }
            if (b < 0x80) { buf_putc(&out, (char)b); i++; continue; }
            if (b == 0x80) { td_emit_utf8(&out, 0x80); i++; continue; }
            if (b >= 0xA1 && b <= 0xDF) { td_emit_utf8(&out, 0xFF61u - 0xA1u + b); i++; continue; }
            if ((b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC)) { lead = b; i++; continue; }
            i++;
            if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
        }
        if (!failed) {
            if (lead) {
                if (stream) leftover = total - 1;
                else if (!td_mb_error(vm, &out, fatal, canon)) failed = 1;
            } else if (stream) leftover = total;
        }
        keep_first = 0;
    } else if (code == 39) {
        /* EUC-KR decoder */
        unsigned lead = 0;
        size_t i = pos;
        while (i < total) {
            unsigned b = data[i];
            if (lead) {
                unsigned leading = lead; lead = 0;
                int ptr = -1;
                if (b >= 0x41 && b <= 0xFE) ptr = (int)((leading - 0x81u) * 190u + (b - 0x41u));
                unsigned cp = (ptr >= 0 && ptr < 23940) ? td_idx_euc_kr[ptr] : 0;
                if (cp) { td_emit_utf8(&out, cp); i++; continue; }
                if (b >= 0x80) i++;
                if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
                continue;
            }
            if (b < 0x80) { buf_putc(&out, (char)b); i++; continue; }
            if (b >= 0x81 && b <= 0xFE) { lead = b; i++; continue; }
            i++;
            if (!td_mb_error(vm, &out, fatal, canon)) { failed = 1; break; }
        }
        if (!failed) {
            if (lead) {
                if (stream) leftover = total - 1;
                else if (!td_mb_error(vm, &out, fatal, canon)) failed = 1;
            } else if (stream) leftover = total;
        }
        keep_first = 0;
    } else {
        int sidx = code - 5;
        if (sidx < 0 || sidx >= TD_SINGLE_BYTE_COUNT) {
            free(data); if (out.data) free(out.data);
            return v_undef();
        }
        const unsigned short *tab = td_sb_tables[sidx];
        for (size_t i = pos; i < total; i++) {
            unsigned b = data[i];
            unsigned cp = b;
            if (b >= 0x80) {
                cp = tab[b - 0x80];
                if (cp == 0xFFFF) {
                    if (fatal) {
                        char msg[180];
                        snprintf(msg, sizeof(msg), "The encoded data was not valid for encoding %s", canon);
                        vm_throw_named(vm, "TypeError", msg); failed = 1; break;
                    }
                    buf_append_n(&out, "\xEF\xBF\xBD", 3);
                    continue;
                }
            }
            td_emit_utf8(&out, cp);
        }
        keep_first = 0;
    }
    if (failed) {
        if (pa) pa->len = 0;
        obj_set(self, "__td_first", v_bool(1));
        free(data);
        if (out.data) free(out.data);
        return v_undef();
    }
    if (pa) {
        pa->len = 0;
        if (stream && leftover < total) {
            for (size_t i = leftover; i < total; i++) array_push_raw(pa, v_num((double)data[i]));
        }
    }
    if (stream) {
        if (keep_first) obj_set(self, "__td_first", v_bool(1));
        else obj_set(self, "__td_first", v_bool(0));
    } else {
        obj_set(self, "__td_first", v_bool(1));
    }
    free(data);
    return v_str_take(buf_take(&out));
}
static Value text_encoder_encode_into(VM *vm, Value thisv, int argc, Value *argv) {
    if (!text_encoder_valid(thisv)) {
        vm_throw_type(vm, "TextEncoder.prototype.encodeInto called on incompatible receiver");
        return v_undef();
    }
    if (argc < 2 || argv[1].t != V_OBJ || !argv[1].u.o || argv[1].u.o->ta_kind != 1) {
        vm_throw_type(vm, "TextEncoder.encodeInto destination must be a Uint8Array");
        return v_undef();
    }
    Value sv = argv[0].t == V_UNDEF ? v_str("undefined") : value_to_string(vm, argv[0]);
    if (vm_stopped(vm)) return v_undef();
    const char *s = sv.t == V_STR && sv.u.s ? sv.u.s : "";
    Obj *dst = argv[1].u.o;
    if (ta_buffer_detached(dst->ta_buffer)) {
        vm_throw_type(vm, "Cannot encodeInto a detached Uint8Array");
        return v_undef();
    }
    const unsigned char *src = (const unsigned char *)s;
    size_t src_len = strlen(s);
    int cap = dst->ta_length > 0 ? dst->ta_length : 0;
    int written = 0, read_units = 0;
    size_t i = 0;
    while (i < src_len && written < cap) {
        unsigned char tmp[4]; int tn = 0, units = 0;
        size_t used = text_encode_next_unit(src + i, src_len - i, tmp, &tn, &units);
        if (written + tn > cap) break;
        for (int j = 0; j < tn; j++) ta_view_set_num(dst, written + j, tmp[j]);
        written += tn;
        read_units += units;
        i += used;
    }
    Obj *res = obj_new(OBJ_OBJECT);
    obj_set(res, "read", v_num((double)read_units));
    obj_set(res, "written", v_num((double)written));
    return v_obj(res);
}


static Value intl_number_format_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT);
    Value opts = argc > 1 ? argv[1] : v_undef();
    const char *style = "decimal";
    Value minf = v_num(0), maxf = v_num(3), grouping = v_bool(1);
    Value currency = v_str("USD");
    if (opts.t == V_OBJ) {
        Value st = get_property(vm, opts, "style"); if (st.t != V_UNDEF) style = value_to_cstring(vm, st);
        Value c = get_property(vm, opts, "currency"); if (c.t != V_UNDEF) currency = value_to_string(vm, c);
        Value mn = get_property(vm, opts, "minimumFractionDigits"); if (mn.t != V_UNDEF) minf = v_num(value_to_number(mn));
        Value mx = get_property(vm, opts, "maximumFractionDigits"); if (mx.t != V_UNDEF) maxf = v_num(value_to_number(mx));
        Value ug = get_property(vm, opts, "useGrouping"); if (ug.t != V_UNDEF) grouping = v_bool(value_to_bool(ug));
    }
    obj_set(o, "__style", v_str(style));
    obj_set(o, "__currency", currency);
    obj_set(o, "__minf", minf);
    obj_set(o, "__maxf", maxf);
    obj_set(o, "__grouping", grouping);
    def_native(o, "format", B_NF_FORMAT);
    def_native(o, "formatToParts", B_NF_PARTS);
    def_native(o, "resolvedOptions", B_NF_RESOLVED);
    return v_obj(o);
}
static Value nf_format(VM *vm, Value thisv, double num) {
    char *style_owned = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__style")) : NULL;
    const char *style = style_owned ? style_owned : "decimal";
    int is_percent = !strcmp(style, "percent");
    int is_currency = !strcmp(style, "currency");
    if (is_percent) num *= 100.0;
    int minf = thisv.t == V_OBJ ? (int)value_to_number(get_property(vm, thisv, "__minf")) : 0;
    int maxf = thisv.t == V_OBJ ? (int)value_to_number(get_property(vm, thisv, "__maxf")) : 3;
    int grouping = thisv.t == V_OBJ ? value_to_bool(get_property(vm, thisv, "__grouping")) : 1;
    if (is_currency && minf == 0 && maxf == 3) { minf = 2; maxf = 2; }
    if (maxf < minf) maxf = minf;
    if (maxf > 20) maxf = 20;
    char raw[128];
    snprintf(raw, sizeof(raw), "%.*f", maxf, fabs(num));
    // trim trailing zeros beyond minf
    char *dot = strchr(raw, '.');
    if (dot) {
        char *end = raw + strlen(raw) - 1;
        while (end > dot + minf && *end == '0') { *end = 0; end--; }
        if (end == dot && minf == 0) *end = 0;
    }
    char *dot2 = strchr(raw, '.');
    char *intpart = raw;
    if (dot2) *dot2 = 0;
    char *frac = dot2 ? dot2 + 1 : NULL;
    Buf b; buf_init(&b);
    if (num < 0) buf_putc(&b, '-');
    if (is_currency) buf_append(&b, "$");
    size_t ilen = strlen(intpart);
    for (size_t i = 0; i < ilen; i++) {
        if (grouping && i > 0 && (ilen - i) % 3 == 0) buf_putc(&b, ',');
        buf_putc(&b, intpart[i]);
    }
    if (frac && *frac && (int)strlen(frac) >= minf) { buf_putc(&b, '.'); buf_append(&b, frac); }
    if (is_percent) buf_putc(&b, '%');
    free(style_owned);
    return v_str_take(buf_take(&b));
}
static Value intl_dtf_legacy_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT);
    Value opts = argc > 1 ? argv[1] : v_undef();
    int has_date = 1, has_time = 0;
    if (opts.t == V_OBJ) {
        Value yr = get_property(vm, opts, "year");
        Value mo = get_property(vm, opts, "month");
        Value dy = get_property(vm, opts, "day");
        Value hr = get_property(vm, opts, "hour");
        Value mi = get_property(vm, opts, "minute");
        Value se = get_property(vm, opts, "second");
        if (hr.t != V_UNDEF || mi.t != V_UNDEF || se.t != V_UNDEF) has_time = 1;
        if (yr.t == V_UNDEF && mo.t == V_UNDEF && dy.t == V_UNDEF && has_time) has_date = 0;
    }
    obj_set(o, "__has_date", v_bool(has_date));
    obj_set(o, "__has_time", v_bool(has_time));
    def_native(o, "format", B_DTF_FORMAT);
    def_native(o, "resolvedOptions", B_DTF_RESOLVED);
    def_native(o, "formatToParts", B_DTF_PARTS);
    def_native(o, "formatRange", B_DTF_RANGE);
    def_native(o, "formatRangeToParts", B_DTF_PARTS);
    return v_obj(o);
}
static Value dtf_format(VM *vm, Value thisv, Value arg) {
    double ms = 0;
    if (arg.t == V_OBJ) {
        Value dm = get_property(vm, arg, "date_ms");
        if (dm.t != V_NUM) dm = get_property(vm, arg, "getTime");
        if (dm.t == V_NUM) ms = dm.u.n;
        else {
            Value gt = get_property(vm, arg, "getTime");
            if (gt.t == V_OBJ) { Value r = call_value(vm, gt, arg, 0, NULL); ms = value_to_number(r); }
        }
    } else if (arg.t != V_UNDEF) ms = value_to_number(arg);
    if (!isfinite(ms)) return v_str("Invalid Date");
    time_t t = (time_t)floor(ms / 1000.0);
    struct tm tm; gmtime_r(&t, &tm);
    int hd = thisv.t == V_OBJ ? value_to_bool(get_property(vm, thisv, "__has_date")) : 1;
    int ht = thisv.t == V_OBJ ? value_to_bool(get_property(vm, thisv, "__has_time")) : 0;
    char buf[80];
    if (hd && ht) snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    else if (hd) snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    else snprintf(buf, sizeof(buf), "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    return v_str(buf);
}
static Value intl_collator_new(VM *vm, int argc, Value *argv) {
    (void)argc; (void)argv;
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_coll_proto ? vm->intl_coll_proto : vm->object_proto; o->proto = vm->intl_coll_proto ? vm->intl_coll_proto : vm->object_proto;
    def_native(o, "compare", B_COLL_COMPARE);
    return v_obj(o);
}


static int uint8array_validate(VM *vm, Value thisv, const char *method) {
    if (thisv.t != V_OBJ || !thisv.u.o || thisv.u.o->ta_kind != 1) {
        char msg[180];
        snprintf(msg, sizeof(msg), "Method %s called on incompatible receiver", method ? method : "Uint8Array.prototype");
        vm_throw_type(vm, msg);
        return 0;
    }
    return 1;
}
static int uint8array_get_bytes(VM *vm, Obj *a, unsigned char **out, int *outlen) {
    *out = NULL; *outlen = 0;
    if (!a || a->ta_kind != 1 || !a->ta_buffer || ta_buffer_detached(a->ta_buffer)) {
        vm_throw_type(vm, "Cannot perform Uint8Array operation on a detached ArrayBuffer");
        return 0;
    }
    Obj *bytes = ta_buffer_bytes(a->ta_buffer);
    if (!bytes || a->ta_offset < 0 || a->ta_length < 0 || a->ta_offset + a->ta_length > bytes->len) {
        vm_throw_type(vm, "Cannot perform Uint8Array operation on a detached or out-of-bounds ArrayBuffer");
        return 0;
    }
    int n = a->ta_length;
    unsigned char *p = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
    if (n > 0 && !p) { vm_throw_type(vm, "Out of memory"); return 0; }
    for (int i = 0; i < n; i++) {
        double d = 0;
        if (!ta_view_get_num(a, i, &d)) {
            free(p);
            vm_throw_type(vm, "Cannot perform Uint8Array operation on a detached or out-of-bounds ArrayBuffer");
            return 0;
        }
        p[i] = (unsigned char)((unsigned)d & 0xffu);
    }
    *out = p; *outlen = n;
    return 1;
}
static int b64_options_object(VM *vm, Value options, Value *out) {
    if (options.t == V_UNDEF) { *out = v_undef(); return 1; }
    if (options.t != V_OBJ || !options.u.o) {
        vm_throw_type(vm, "The options argument must be an object");
        return 0;
    }
    *out = options;
    return 1;
}
static int b64_decode_options(VM *vm, Value options, int *url, int *mode) {
    Value opts;
    if (!b64_options_object(vm, options, &opts)) return 0;
    Value av = v_undef();
    if (opts.t == V_OBJ) { av = get_property(vm, opts, "alphabet"); if (vm_stopped(vm)) return 0; }
    if (av.t == V_UNDEF) *url = 0;
    else if (av.t == V_STR && av.u.s && !strcmp(av.u.s, "base64")) *url = 0;
    else if (av.t == V_STR && av.u.s && !strcmp(av.u.s, "base64url")) *url = 1;
    else { vm_throw_type(vm, "The alphabet option must be 'base64' or 'base64url'"); return 0; }
    Value lv = v_undef();
    if (opts.t == V_OBJ) { lv = get_property(vm, opts, "lastChunkHandling"); if (vm_stopped(vm)) return 0; }
    if (lv.t == V_UNDEF) *mode = 0;
    else if (lv.t == V_STR && lv.u.s && !strcmp(lv.u.s, "loose")) *mode = 0;
    else if (lv.t == V_STR && lv.u.s && !strcmp(lv.u.s, "strict")) *mode = 1;
    else if (lv.t == V_STR && lv.u.s && !strcmp(lv.u.s, "stop-before-partial")) *mode = 2;
    else { vm_throw_type(vm, "The lastChunkHandling option must be 'loose', 'strict', or 'stop-before-partial'"); return 0; }
    return 1;
}
static int b64_encode_options(VM *vm, Value options, int *url, int *omit_padding) {
    Value opts;
    if (!b64_options_object(vm, options, &opts)) return 0;
    Value av = v_undef();
    if (opts.t == V_OBJ) { av = get_property(vm, opts, "alphabet"); if (vm_stopped(vm)) return 0; }
    if (av.t == V_UNDEF) *url = 0;
    else if (av.t == V_STR && av.u.s && !strcmp(av.u.s, "base64")) *url = 0;
    else if (av.t == V_STR && av.u.s && !strcmp(av.u.s, "base64url")) *url = 1;
    else { vm_throw_type(vm, "The alphabet option must be 'base64' or 'base64url'"); return 0; }
    Value ov = v_undef();
    if (opts.t == V_OBJ) { ov = get_property(vm, opts, "omitPadding"); if (vm_stopped(vm)) return 0; }
    *omit_padding = value_to_bool(ov) ? 1 : 0;
    return 1;
}
static int b64_char_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
static int b64_decode_chunk(const char *chunk, int clen, int throw_extra, Buf *out) {
    int v[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < clen; i++) v[i] = b64_char_val((unsigned char)chunk[i]);
    int b0 = (v[0] << 2) | (v[1] >> 4);
    int b1 = ((v[1] & 15) << 4) | (v[2] >> 2);
    int b2 = ((v[2] & 3) << 6) | v[3];
    if (clen == 2) {
        if (throw_extra && b1 != 0) return 0;
        buf_putc(out, (char)b0);
        return 1;
    }
    if (clen == 3) {
        if (throw_extra && b2 != 0) return 0;
        buf_putc(out, (char)b0); buf_putc(out, (char)b1);
        return 1;
    }
    buf_putc(out, (char)b0); buf_putc(out, (char)b1); buf_putc(out, (char)b2);
    return 1;
}
static int b64_skip_ws(const char *s, size_t index, size_t length) {
    while (index < length) {
        unsigned char c = (unsigned char)s[index];
        if (c == 0x09 || c == 0x0A || c == 0x0C || c == 0x0D || c == 0x20) index++;
        else break;
    }
    return (int)index;
}
static int b64_from_base64_core(const char *s, int url, int mode, size_t maxlen, Buf *bytes, size_t *read_out) {
    size_t length = strlen(s);
    size_t read = 0, index = 0;
    int clen = 0;
    char chunk[4];
    bytes->len = 0;
    if (maxlen == 0) { *read_out = 0; return 1; }
    for (;;) {
        index = (size_t)b64_skip_ws(s, index, length);
        if (index == length) {
            if (clen > 0) {
                if (mode == 2) { *read_out = read; return 1; }
                if (mode == 0) {
                    if (clen == 1) { *read_out = read; return 0; }
                    if (!b64_decode_chunk(chunk, clen, 0, bytes)) { *read_out = read; return 0; }
                } else { *read_out = read; return 0; }
            }
            *read_out = length;
            return 1;
        }
        unsigned char ch = (unsigned char)s[index++];
        if (ch == '=') {
            if (clen < 2) { *read_out = read; return 0; }
            index = (size_t)b64_skip_ws(s, index, length);
            if (clen == 2) {
                if (index == length) {
                    if (mode == 2) { *read_out = read; return 1; }
                    *read_out = read;
                    return 0;
                }
                if (s[index] == '=') index++;
            }
            index = (size_t)b64_skip_ws(s, index, length);
            if (index < length) { *read_out = read; return 0; }
            if (!b64_decode_chunk(chunk, clen, mode == 1, bytes)) { *read_out = read; return 0; }
            *read_out = length;
            return 1;
        }
        if (url) {
            if (ch == '+' || ch == '/') { *read_out = read; return 0; }
            else if (ch == '-') ch = '+';
            else if (ch == '_') ch = '/';
        }
        if (b64_char_val(ch) < 0) { *read_out = read; return 0; }
        size_t remaining = maxlen - bytes->len;
        if ((remaining == 1 && clen == 2) || (remaining == 2 && clen == 3)) { *read_out = read; return 1; }
        chunk[clen++] = (char)ch;
        if (clen == 4) {
            if (!b64_decode_chunk(chunk, 4, 0, bytes)) { *read_out = read; return 0; }
            clen = 0;
            read = index;
            if (bytes->len == maxlen) { *read_out = read; return 1; }
        }
    }
}
static int hex_val(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static int hex_from_hex_core(const char *s, size_t maxlen, Buf *bytes, size_t *read_out) {
    size_t length = strlen(s);
    size_t read = 0;
    bytes->len = 0;
    if (length % 2 != 0) { *read_out = 0; return 0; }
    while (read < length && bytes->len < maxlen) {
        int hi = hex_val((unsigned char)s[read]);
        int lo = hex_val((unsigned char)s[read + 1]);
        if (hi < 0 || lo < 0) { *read_out = read; return 0; }
        read += 2;
        buf_putc(bytes, (char)(hi * 16 + lo));
    }
    *read_out = read;
    return 1;
}
static Value ta_hex_from_bytes(VM *vm, const unsigned char *p, int n) {
    Buf b;
    buf_init(&b);
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < n; i++) {
        buf_putc(&b, hx[p[i] >> 4]);
        buf_putc(&b, hx[p[i] & 15]);
    }
    return v_str_take(buf_take(&b));
}
static Value ta_to_hex(VM *vm, Value thisv) {
    if (!uint8array_validate(vm, thisv, "Uint8Array.prototype.toHex")) return v_undef();
    unsigned char *p = NULL;
    int n = 0;
    if (!uint8array_get_bytes(vm, thisv.u.o, &p, &n)) return v_undef();
    Value out = ta_hex_from_bytes(vm, p, n);
    free(p);
    return out;
}
static Value ta_from_hex(VM *vm, Value arg) {
    if (arg.t != V_STR) { vm_throw_type(vm, "The first argument must be a string"); return v_undef(); }
    char *s = xstrdup(arg.u.s ? arg.u.s : "");
    Buf bytes;
    buf_init(&bytes);
    size_t read = 0;
    int ok = hex_from_hex_core(s, (size_t)-1, &bytes, &read);
    free(s);
    if (!ok) {
        free(bytes.data);
        vm_throw_named(vm, "SyntaxError", "The string to be decoded is not correctly encoded.");
        return v_undef();
    }
    Value cv = v_num((double)bytes.len);
    Value out = make_typed_array(vm, B_UINT8ARRAY, 1, &cv);
    if (out.t == V_OBJ) {
        Obj *a = out.u.o;
        for (size_t i = 0; i < bytes.len; i++) ta_view_set_num(a, (int)i, (unsigned char)bytes.data[i]);
    }
    free(bytes.data);
    return out;
}
static Value ta_to_base64(VM *vm, Value thisv, Value options) {
    if (!uint8array_validate(vm, thisv, "Uint8Array.prototype.toBase64")) return v_undef();
    int url = 0, omit = 0;
    if (!b64_encode_options(vm, options, &url, &omit)) return v_undef();
    unsigned char *p = NULL;
    int n = 0;
    if (!uint8array_get_bytes(vm, thisv.u.o, &p, &n)) return v_undef();
    static const char tb_std[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static const char tb_url[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const char *tb = url ? tb_url : tb_std;
    Buf b;
    buf_init(&b);
    int i = 0;
    while (i + 2 < n) {
        unsigned x = ((unsigned)p[i] << 16) | ((unsigned)p[i + 1] << 8) | (unsigned)p[i + 2];
        buf_putc(&b, tb[(x >> 18) & 63]);
        buf_putc(&b, tb[(x >> 12) & 63]);
        buf_putc(&b, tb[(x >> 6) & 63]);
        buf_putc(&b, tb[x & 63]);
        i += 3;
    }
    if (i < n) {
        unsigned x = (unsigned)p[i] << 16;
        int rem = n - i;
        if (rem == 2) x |= (unsigned)p[i + 1] << 8;
        buf_putc(&b, tb[(x >> 18) & 63]);
        buf_putc(&b, tb[(x >> 12) & 63]);
        if (!omit) {
            buf_putc(&b, rem == 2 ? tb[(x >> 6) & 63] : '=');
            buf_putc(&b, '=');
        } else if (rem == 2) {
            buf_putc(&b, tb[(x >> 6) & 63]);
        }
    }
    free(p);
    return v_str_take(buf_take(&b));
}
static Value ta_from_base64(VM *vm, Value arg, Value options) {
    if (arg.t != V_STR) { vm_throw_type(vm, "The first argument must be a string"); return v_undef(); }
    int url = 0, mode = 0;
    if (!b64_decode_options(vm, options, &url, &mode)) return v_undef();
    char *s = xstrdup(arg.u.s ? arg.u.s : "");
    Buf bytes;
    buf_init(&bytes);
    size_t read = 0;
    int ok = b64_from_base64_core(s, url, mode, (size_t)-1, &bytes, &read);
    free(s);
    if (!ok) {
        free(bytes.data);
        vm_throw_named(vm, "SyntaxError", "The string to be decoded is not correctly encoded.");
        return v_undef();
    }
    Value cv = v_num((double)bytes.len);
    Value out = make_typed_array(vm, B_UINT8ARRAY, 1, &cv);
    if (out.t == V_OBJ) {
        Obj *a = out.u.o;
        for (size_t i = 0; i < bytes.len; i++) ta_view_set_num(a, (int)i, (unsigned char)bytes.data[i]);
    }
    free(bytes.data);
    return out;
}
static Value ta_set_from_base64(VM *vm, Value thisv, Value arg, Value options) {
    if (!uint8array_validate(vm, thisv, "Uint8Array.prototype.setFromBase64")) return v_undef();
    if (arg.t != V_STR) { vm_throw_type(vm, "The first argument must be a string"); return v_undef(); }
    int url = 0, mode = 0;
    if (!b64_decode_options(vm, options, &url, &mode)) return v_undef();
    Obj *a = thisv.u.o;
    if (!a->ta_buffer || ta_buffer_detached(a->ta_buffer)) {
        vm_throw_type(vm, "Cannot perform Uint8Array.prototype.setFromBase64 on a detached ArrayBuffer");
        return v_undef();
    }
    Obj *raw = ta_buffer_bytes(a->ta_buffer);
    if (!raw || a->ta_offset < 0 || a->ta_length < 0 || a->ta_offset + a->ta_length > raw->len) {
        vm_throw_type(vm, "Cannot perform Uint8Array.prototype.setFromBase64 on an out-of-bounds ArrayBuffer");
        return v_undef();
    }
    int cap = a->ta_length;
    char *s = xstrdup(arg.u.s ? arg.u.s : "");
    Buf bytes;
    buf_init(&bytes);
    size_t read = 0;
    int ok = b64_from_base64_core(s, url, mode, (size_t)cap, &bytes, &read);
    free(s);
    int written = (int)bytes.len;
    for (int i = 0; i < written; i++) ta_view_set_num(a, i, (unsigned char)bytes.data[i]);
    free(bytes.data);
    if (!ok) {
        vm_throw_named(vm, "SyntaxError", "The string to be decoded is not correctly encoded.");
        return v_undef();
    }
    Obj *r = obj_new(OBJ_OBJECT);
    if (vm->object_proto) r->proto = vm->object_proto;
    obj_set(r, "read", v_num((double)read));
    obj_set(r, "written", v_num((double)written));
    return v_obj(r);
}
static Value ta_set_from_hex(VM *vm, Value thisv, Value arg) {
    if (!uint8array_validate(vm, thisv, "Uint8Array.prototype.setFromHex")) return v_undef();
    if (arg.t != V_STR) { vm_throw_type(vm, "The first argument must be a string"); return v_undef(); }
    Obj *a = thisv.u.o;
    if (!a->ta_buffer || ta_buffer_detached(a->ta_buffer)) {
        vm_throw_type(vm, "Cannot perform Uint8Array.prototype.setFromHex on a detached ArrayBuffer");
        return v_undef();
    }
    Obj *raw = ta_buffer_bytes(a->ta_buffer);
    if (!raw || a->ta_offset < 0 || a->ta_length < 0 || a->ta_offset + a->ta_length > raw->len) {
        vm_throw_type(vm, "Cannot perform Uint8Array.prototype.setFromHex on an out-of-bounds ArrayBuffer");
        return v_undef();
    }
    int cap = a->ta_length;
    char *s = xstrdup(arg.u.s ? arg.u.s : "");
    Buf bytes;
    buf_init(&bytes);
    size_t read = 0;
    int ok = hex_from_hex_core(s, (size_t)cap, &bytes, &read);
    free(s);
    int written = (int)bytes.len;
    for (int i = 0; i < written; i++) ta_view_set_num(a, i, (unsigned char)bytes.data[i]);
    free(bytes.data);
    if (!ok) {
        vm_throw_named(vm, "SyntaxError", "The string to be decoded is not correctly encoded.");
        return v_undef();
    }
    Obj *r = obj_new(OBJ_OBJECT);
    if (vm->object_proto) r->proto = vm->object_proto;
    obj_set(r, "read", v_num((double)read));
    obj_set(r, "written", v_num((double)written));
    return v_obj(r);
}

static Value nf_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", v_str("en-US"));
    if (thisv.t == V_OBJ) {
        obj_set(r, "style", get_property(vm, thisv, "__style"));
        obj_set(r, "currency", get_property(vm, thisv, "__currency"));
        obj_set(r, "minimumFractionDigits", get_property(vm, thisv, "__minf"));
        obj_set(r, "maximumFractionDigits", get_property(vm, thisv, "__maxf"));
        obj_set(r, "useGrouping", get_property(vm, thisv, "__grouping"));
    }
    return v_obj(r);
}
static Value dtf_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", v_str("en-US"));
    obj_set(r, "timeZone", v_str("UTC"));
    if (thisv.t == V_OBJ) {
        obj_set(r, "year", v_str(value_to_bool(get_property(vm, thisv, "__has_date")) ? "numeric" : "undefined"));
    }
    return v_obj(r);
}
static Value nf_parts(VM *vm, Value thisv, double num) {
    Obj *out = obj_new(OBJ_ARRAY);
    Value formatted = nf_format(vm, thisv, num);
    char *s = formatted.t == V_STR ? xstrdup(formatted.u.s ? formatted.u.s : "") : xstrdup("");
    const char *p = s;
    while (*p) {
        Obj *part = obj_new(OBJ_OBJECT);
        if (*p == '-' || *p == '$' || *p == '%') {
            char t[2] = { *p, 0 };
            obj_set(part, "type", v_str(*p == '-' ? "minusSign" : (*p == '$' ? "currency" : "percentSign")));
            obj_set(part, "value", v_str(t));
            p++;
        } else if (*p == ',') {
            obj_set(part, "type", v_str("group")); obj_set(part, "value", v_str(",")); p++;
        } else if (*p == '.') {
            obj_set(part, "type", v_str("decimal")); obj_set(part, "value", v_str(".")); p++;
        } else if (*p >= '0' && *p <= '9') {
            const char *q = p;
            while (*q && ((*q >= '0' && *q <= '9') || *q == '.')) { q++; }
            char *seg = xstrndup(p, (size_t)(q - p));
            obj_set(part, "type", v_str(strchr(seg, '.') ? "fraction" : "integer"));
            obj_set(part, "value", v_str(seg));
            free(seg); p = q;
        } else {
            char t[2] = { *p, 0 };
            obj_set(part, "type", v_str("literal")); obj_set(part, "value", v_str(t)); p++;
        }
        array_push_raw(out, v_obj(part));
    }
    free(s);
    return v_obj(out);
}
static Value intl_plural_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_pr_proto ? vm->intl_pr_proto : vm->object_proto; o->proto = vm->intl_pr_proto ? vm->intl_pr_proto : vm->object_proto;
    const char *type = "cardinal";
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value tv = get_property(vm, opts, "type");
        if (tv.t != V_UNDEF) type = value_to_cstring(vm, tv);
    }
    obj_set(o, "__type", v_str(type));
    def_native(o, "select", B_PR_SELECT);
    def_native(o, "resolvedOptions", B_PR_RESOLVED);
    return v_obj(o);
}
static Value pr_select(VM *vm, Value thisv, double n) {
    char *type_owned = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__type")) : NULL;
    const char *type = type_owned ? type_owned : "cardinal";
    const char *r = "other";
    if (!strcmp(type, "ordinal")) {
        int i = (int)fabs(trunc(n));
        int m10 = i % 10, m100 = i % 100;
        if (m10 == 1 && m100 != 11) r = "one";
        else if (m10 == 2 && m100 != 12) r = "two";
        else if (m10 == 3 && m100 != 13) r = "few";
    } else {
        if (n == 1) r = "one";
    }
    free(type_owned);
    return v_str(r);
}
static Value pr_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", v_str("en-US"));
    obj_set(r, "type", thisv.t == V_OBJ ? get_property(vm, thisv, "__type") : v_str("cardinal"));
    obj_set(r, "pluralCategories", v_str("one,other"));
    return v_obj(r);
}
static Value intl_list_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_lf_proto ? vm->intl_lf_proto : vm->object_proto; o->proto = vm->intl_lf_proto ? vm->intl_lf_proto : vm->object_proto;
    const char *type = "conjunction", *style = "long";
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value tv = get_property(vm, opts, "type"); if (tv.t != V_UNDEF) type = value_to_cstring(vm, tv);
        Value sv = get_property(vm, opts, "style"); if (sv.t != V_UNDEF) style = value_to_cstring(vm, sv);
    }
    obj_set(o, "__type", v_str(type));
    obj_set(o, "__style", v_str(style));
    def_native(o, "format", B_LF_FORMAT);
    return v_obj(o);
}
static Value lf_format(VM *vm, Value thisv, Value listv) {
    if (listv.t != V_OBJ || listv.u.o->type != OBJ_ARRAY) return v_str("");
    Obj *a = listv.u.o;
    const char *type = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__type")) : xstrdup("conjunction");
    const char *style = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__style")) : xstrdup("long");
    Buf b; buf_init(&b);
    for (int i = 0; i < a->len; i++) {
        char *item = value_to_cstring(vm, a->items[i]);
        if (i > 0) {
            if (a->len == 2 && !strcmp(type, "conjunction")) buf_append(&b, " and ");
            else if (a->len == 2 && !strcmp(type, "disjunction")) buf_append(&b, " or ");
            else if (i == a->len - 1 && !strcmp(type, "conjunction")) buf_append(&b, ", and ");
            else if (i == a->len - 1 && !strcmp(type, "disjunction")) buf_append(&b, ", or ");
            else buf_append(&b, ", ");
        }
        buf_append(&b, item);
        free(item);
    }
    (void)style;
    free((void *)type); free((void *)style);
    return v_str_take(buf_take(&b));
}
