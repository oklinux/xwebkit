/* c-JSC Node compatibility: util extras (MIMEType/MIMEParams, diff, system
 * error maps, call sites, USV strings, transferable abort helpers) and
 * events module helpers. Pure C99. */

static void mutil_augment_util(VM *vm, Obj *u);
static void mutil_augment_events(VM *vm, Obj *ev);
static Value mutil_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);

/* ---------------- shared validation / received descriptions ---------------- */
static void mutil_received_desc(char *buf, size_t cap, Value v) {
    if (v.t == V_UNDEF) { snprintf(buf, cap, "undefined"); return; }
    if (v.t == V_NULL) { snprintf(buf, cap, "null"); return; }
    if (v.t == V_BOOL) { snprintf(buf, cap, "type boolean (%s)", v.u.b ? "true" : "false"); return; }
    if (v.t == V_NUM) { snprintf(buf, cap, "type number (%.15g)", v.u.n); return; }
    if (v.t == V_STR) { snprintf(buf, cap, "type string ('%s')", v.u.s ? v.u.s : ""); return; }
    const char *cls = "Object";
    if (v.t == V_OBJ && v.u.o) {
        Obj *o = v.u.o;
        if (o->ta_kind > 0) {
            static const char *tanames[13] = {"Array","Uint8Array","Int8Array","Uint16Array","Int16Array","Uint32Array","Int32Array","Float32Array","Float64Array","Uint8ClampedArray","Float16Array","BigInt64Array","BigUint64Array"};
            int tk = o->ta_kind;
            cls = (tk >= 0 && tk < 13) ? tanames[tk] : "TypedArray";
        }
        else if (o->type == OBJ_ARRAY) cls = "Array";
        else if (o->type == OBJ_FUNC || o->type == OBJ_NATIVE) cls = "Function";
        else if (o->type == OBJ_MAP) cls = "Map";
        else if (o->type == OBJ_SET) cls = "Set";
        else if (o->type == OBJ_DATE) cls = "Date";
        else if (o->type == OBJ_REGEXP) cls = "RegExp";
        else if (o->type == OBJ_ERROR) cls = "Error";
        else if (o->is_arraybuffer) cls = "ArrayBuffer";
        else if (o->ta_kind > 0) cls = "Uint8Array";
    }
    snprintf(buf, cap, "an instance of %s", cls);
}

static int mutil_validate_string_arg(VM *vm, Value v, const char *argname) {
    if (v.t == V_STR) return 1;
    char rb[128], msg[320];
    mutil_received_desc(rb, sizeof(rb), v);
    snprintf(msg, sizeof(msg), "The \"%s\" argument must be of type string. Received %s", argname, rb);
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
    return 0;
}

static int mutil_validate_number_arg(VM *vm, Value v, const char *argname) {
    if (v.t == V_NUM) return 1;
    char rb[128], msg[320];
    mutil_received_desc(rb, sizeof(rb), v);
    snprintf(msg, sizeof(msg), "The \"%s\" argument must be of type number. Received %s", argname, rb);
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
    return 0;
}

static int mutil_is_http_ws(unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static int mutil_is_tok(unsigned char c) {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return 1;
    return c != 0 && strchr("!#$%&'*+-.^_`|~", (int)c) != NULL;
}

/* ---------------- MIME message syntax / MIMEType / MIMEParams ---------------- */
static void mutil_lower_copy(char *s) {
    if (!s) return;
    for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s = (char)(*s - 'A' + 'a');
}

static char *mutil_lower_n(const char *p, size_t n) {
    char *s = (char *)malloc(n + 1);
    if (!s) return NULL;
    memcpy(s, p, n); s[n] = 0;
    mutil_lower_copy(s);
    return s;
}

static void mutil_mime_syntax_error(VM *vm, const char *component, const char *raw, size_t pos, int with_at) {
    Buf msg; buf_init(&msg);
    char pfx[128];
    snprintf(pfx, sizeof(pfx), "The MIME syntax for a %s in \"", component ? component : "parameter");
    buf_append_n(&msg, pfx, strlen(pfx));
    buf_append_n(&msg, raw ? raw : "", raw ? strlen(raw) : 0);
    char sfx[64];
    if (with_at) snprintf(sfx, sizeof(sfx), "\" is invalid at %zu", pos);
    else snprintf(sfx, sizeof(sfx), "\" is invalid");
    buf_append_n(&msg, sfx, strlen(sfx));
    char *s = buf_take(&msg);
    modn_throw_code(vm, "TypeError", "ERR_INVALID_MIME_SYNTAX", s);
    free(s);
}

static int mutil_token_invalid_at(const char *p, size_t n, size_t *bad) {
    for (size_t i = 0; i < n; i++) {
        if (!mutil_is_tok((unsigned char)p[i])) { if (bad) *bad = i; return 1; }
    }
    return 0;
}

static int mutil_value_invalid_at(const char *p, size_t *bad) {
    size_t n = strlen(p);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        if ((c < 0x20 && c != '\t') || c == 0x7f) { if (bad) *bad = i; return 1; }
    }
    return 0;
}

static Obj *mutil_params_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_mutil_params_proto");
    return (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
}
static Obj *mutil_mime_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_mutil_mime_proto");
    return (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
}

static Obj *mutil_params_alloc(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = mutil_params_proto(vm);
    if (!o->proto) o->proto = vm->object_proto;
    Obj *st = obj_new(OBJ_OBJECT);
    if (vm->object_proto) st->proto = vm->object_proto;
    obj_set(st, "\001_kind", v_num(2));
    obj_set(st, "\001_pairs", v_obj(obj_new(OBJ_ARRAY)));
    o->helper_items = v_obj(st);
    return o;
}

static Obj *mutil_params_st(VM *vm, Value thisv) {
    if (thisv.t == V_OBJ && thisv.u.o && thisv.u.o->helper_items.t == V_OBJ && thisv.u.o->helper_items.u.o) {
        Obj *st = thisv.u.o->helper_items.u.o;
        Value kv = obj_get(st, "\001_kind");
        if (kv.t == V_NUM && kv.u.n == 2.0) return st;
    }
    vm_throw_type(vm, "Receiver must be an instance of class MIMEParams");
    return NULL;
}

static Obj *mutil_mime_st(VM *vm, Value thisv, const char *member) {
    if (thisv.t == V_OBJ && thisv.u.o && thisv.u.o->helper_items.t == V_OBJ && thisv.u.o->helper_items.u.o) {
        Obj *st = thisv.u.o->helper_items.u.o;
        Value kv = obj_get(st, "\001_kind");
        if (kv.t == V_NUM && kv.u.n == 1.0) return st;
    }
    char msg[160];
    snprintf(msg, sizeof(msg), "Cannot read private member #%s from an object whose class did not declare it", member ? member : "type");
    vm_throw_type(vm, msg);
    return NULL;
}

static void mutil_params_push(Obj *st, const char *name, const char *val) {
    Value pv = obj_get(st, "\001_pairs");
    if (pv.t != V_OBJ || !pv.u.o || pv.u.o->type != OBJ_ARRAY) return;
    Obj *pair = obj_new(OBJ_ARRAY);
    array_push_raw(pair, v_str(name ? name : ""));
    array_push_raw(pair, v_str(val ? val : ""));
    array_push_raw(pv.u.o, v_obj(pair));
}

static int mutil_params_find(Obj *st, const char *name) {
    Value pv = obj_get(st, "\001_pairs");
    if (pv.t != V_OBJ || !pv.u.o || pv.u.o->type != OBJ_ARRAY) return -1;
    for (int i = 0; i < pv.u.o->len; i++) {
        Value it = pv.u.o->items[i];
        if (it.t == V_OBJ && it.u.o && it.u.o->type == OBJ_ARRAY && it.u.o->len >= 2 && it.u.o->items[0].t == V_STR && it.u.o->items[0].u.s && !strcmp(it.u.o->items[0].u.s, name)) return i;
    }
    return -1;
}

static int mutil_mime_parse(VM *vm, const char *raw_in, Obj *st) {
    const char *raw = raw_in ? raw_in : "";
    size_t n = strlen(raw), s = 0, e = n;
    while (s < e && mutil_is_http_ws((unsigned char)raw[s])) s++;
    while (e > s && mutil_is_http_ws((unsigned char)raw[e - 1])) e--;
    if (s >= e) { mutil_mime_syntax_error(vm, "type", raw, 0, 0); return 0; }
    size_t slash = s;
    while (slash < e && raw[slash] != '/') slash++;
    if (slash >= e) { mutil_mime_syntax_error(vm, "type", raw, 0, 0); return 0; }
    size_t t1 = s;
    while (t1 < slash && mutil_is_tok((unsigned char)raw[t1])) t1++;
    /* trailing HTTP whitespace before '/' is trimmed */
    size_t t2 = slash;
    while (t2 > s && mutil_is_http_ws((unsigned char)raw[t2 - 1])) t2--;
    size_t bad = 0;
    if (t2 == s) { mutil_mime_syntax_error(vm, "type", raw, 0, 0); return 0; }
    if (t1 < t2) { mutil_mime_syntax_error(vm, "type", raw, t1 - s, (t1 - s) > 0); return 0; }
    (void)bad;
    size_t sub_start = slash + 1, semi = sub_start;
    while (semi < e && raw[semi] != ';') semi++;
    size_t sub_end = semi;
    while (sub_end > sub_start && mutil_is_http_ws((unsigned char)raw[sub_end - 1])) sub_end--;
    if (sub_end == sub_start) { mutil_mime_syntax_error(vm, "subtype", raw, 0, 0); return 0; }
    size_t sb = 0;
    if (mutil_token_invalid_at(raw + sub_start, sub_end - sub_start, &sb)) {
        mutil_mime_syntax_error(vm, "subtype", raw, sb, sb > 0); return 0;
    }
    char *type = mutil_lower_n(raw + s, t2 - s);
    char *sub = mutil_lower_n(raw + sub_start, sub_end - sub_start);
    if (!type || !sub) { free(type); free(sub); return 0; }
    obj_set(st, "\001_t", v_str_take(type));
    obj_set(st, "\001_s", v_str_take(sub));
    Obj *pobj = obj_new(OBJ_OBJECT);
    pobj->proto = mutil_params_proto(vm);
    if (!pobj->proto) pobj->proto = vm->object_proto;
    Obj *pst = obj_new(OBJ_OBJECT);
    if (vm->object_proto) pst->proto = vm->object_proto;
    obj_set(pst, "\001_kind", v_num(2));
    obj_set(pst, "\001_pairs", v_obj(obj_new(OBJ_ARRAY)));
    pobj->helper_items = v_obj(pst);
    obj_set(st, "\001_p", v_obj(pobj));
    size_t p = semi;
    while (p < e) {
        while (p < e && (raw[p] == ';' || mutil_is_http_ws((unsigned char)raw[p]))) p++;
        if (p >= e) break;
        size_t ns = p;
        while (p < e && raw[p] != '=' && raw[p] != ';') p++;
        size_t ne = p;
        if (p >= e || raw[p] == ';') continue;
        p++; /* skip '=' */
        char *val = NULL;
        size_t vb = 0;
        if (p < e && raw[p] == '"') {
            p++;
            Buf vb_buf; buf_init(&vb_buf);
            while (p < e) {
                char c = raw[p++];
                if (c == '\\' && p < e) { buf_putc(&vb_buf, raw[p++]); continue; }
                if (c == '"') break;
                buf_putc(&vb_buf, c);
            }
            while (p < e && raw[p] != ';') p++;
            val = buf_take(&vb_buf);
        } else {
            size_t vs = p;
            while (p < e && raw[p] != ';') p++;
            size_t ve = p;
            while (ve > vs && mutil_is_http_ws((unsigned char)raw[ve - 1])) ve--;
            val = xstrndup(raw + vs, ve - vs);
        }
        size_t nb = 0;
        int name_ok = (ne > ns) && !mutil_token_invalid_at(raw + ns, ne - ns, &nb);
        char *name = mutil_lower_n(raw + ns, ne - ns);
        if (name_ok && name && mutil_params_find(pst, name) < 0) mutil_params_push(pst, name, val ? val : "");
        free(name); free(val); (void)vb;
    }
    return 1;
}

static void mutil_encode_param_value(Buf *b, const char *v) {
    if (!v) v = "";
    size_t n = strlen(v);
    int quote = n == 0;
    for (size_t i = 0; i < n; i++) if (!mutil_is_tok((unsigned char)v[i])) { quote = 1; break; }
    if (!quote) { buf_append_n(b, v, n); return; }
    buf_putc(b, '"');
    for (size_t i = 0; i < n; i++) {
        if (v[i] == '"' || v[i] == '\\') buf_putc(b, '\\');
        buf_putc(b, v[i]);
    }
    buf_putc(b, '"');
}

static char *mutil_params_to_string_buf(Obj *st) {
    Buf b; buf_init(&b);
    Value pv = obj_get(st, "\001_pairs");
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < pv.u.o->len; i++) {
            Value it = pv.u.o->items[i];
            if (it.t != V_OBJ || !it.u.o || it.u.o->type != OBJ_ARRAY || it.u.o->len < 2) continue;
            const char *name = it.u.o->items[0].t == V_STR ? it.u.o->items[0].u.s : "";
            const char *val = it.u.o->items[1].t == V_STR ? it.u.o->items[1].u.s : "";
            if (b.len) buf_putc(&b, ';');
            buf_append_n(&b, name, strlen(name));
            buf_putc(&b, '=');
            mutil_encode_param_value(&b, val);
        }
    }
    return buf_take(&b);
}

static char *mutil_mime_to_string_buf(Obj *st) {
    Value tv = obj_get(st, "\001_t"), sv = obj_get(st, "\001_s");
    const char *t = tv.t == V_STR && tv.u.s ? tv.u.s : "";
    const char *s = sv.t == V_STR && sv.u.s ? sv.u.s : "";
    Buf b; buf_init(&b);
    buf_append(&b, t); buf_putc(&b, '/'); buf_append(&b, s);
    Value pv = obj_get(st, "\001_p");
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->helper_items.t == V_OBJ && pv.u.o->helper_items.u.o) {
        char *ps = mutil_params_to_string_buf(pv.u.o->helper_items.u.o);
        if (ps && *ps) { buf_putc(&b, ';'); buf_append(&b, ps); }
        free(ps);
    }
    return buf_take(&b);
}

static Obj *mutil_make_mime(VM *vm, Value inputv) {
    Value sv = value_to_string(vm, inputv);
    if (vm_stopped(vm)) return NULL;
    char *in = value_to_cstring(vm, sv);
    if (!in) in = xstrdup("");
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = mutil_mime_proto(vm);
    if (!o->proto) o->proto = vm->object_proto;
    Obj *st = obj_new(OBJ_OBJECT);
    if (vm->object_proto) st->proto = vm->object_proto;
    obj_set(st, "\001_kind", v_num(1));
    obj_set(st, "\001_t", v_str("")); obj_set(st, "\001_s", v_str(""));
    o->helper_items = v_obj(st);
    int ok = mutil_mime_parse(vm, in, st);
    free(in);
    if (!ok) return NULL;
    return o;
}

static Value mutil_mime_ctor(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor MIMEType cannot be invoked without 'new'"); return v_undef(); }
    Obj *o = mutil_make_mime(vm, argc > 0 ? argv[0] : v_undef());
    return o ? v_obj(o) : v_undef();
}

static Value mutil_params_ctor(VM *vm) {
    if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor MIMEParams cannot be invoked without 'new'"); return v_undef(); }
    return v_obj(mutil_params_alloc(vm));
}

static Value mutil_mime_set_component(VM *vm, Value thisv, int argc, Value *argv, int sub) {
    Obj *st = mutil_mime_st(vm, thisv, sub ? "subtype" : "type");
    if (!st) return v_undef();
    Value sv = value_to_string(vm, argc > 0 ? argv[0] : v_undef());
    if (vm_stopped(vm)) return v_undef();
    char *s = value_to_cstring(vm, sv);
    if (!s) s = xstrdup("");
    size_t n = strlen(s), bad = 0;
    if (n == 0) {
        mutil_mime_syntax_error(vm, sub ? "subtype" : "type", s, 0, 0);
        free(s); return v_undef();
    }
    if (mutil_token_invalid_at(s, n, &bad)) {
        mutil_mime_syntax_error(vm, sub ? "subtype" : "type", s, bad, bad > 0);
        free(s); return v_undef();
    }
    mutil_lower_copy(s);
    obj_set(st, sub ? "\001_s" : "\001_t", v_str_take(s));
    return v_undef();
}

/* ---------------- util.diff (Myers shortest edit script on UTF-16 units) ---------------- */
typedef struct { int x, y; } MutDNode;
typedef struct { int op; unsigned unit; } MutDEdit;

static void mutil_emit_edit(VM *vm, Obj *arr, int op, unsigned unit) {
    Buf b; buf_init(&b);
    string_append_wtf8_cp(&b, unit);
    Obj *pair = obj_new(OBJ_ARRAY);
    array_push_raw(pair, v_num(op));
    array_push_raw(pair, v_str_take(buf_take(&b)));
    array_push_raw(arr, v_obj(pair));
    (void)vm;
}

static Value mutil_diff(VM *vm, int argc, Value *argv) {
    Value av = argc > 0 ? argv[0] : v_undef();
    Value bv = argc > 1 ? argv[1] : v_undef();
    if (!mutil_validate_string_arg(vm, av, "actual")) return v_undef();
    if (!mutil_validate_string_arg(vm, bv, "expected")) return v_undef();
    if (!strcmp(av.u.s ? av.u.s : "", bv.u.s ? bv.u.s : "")) {
        Obj *out = obj_new(OBJ_ARRAY); out->proto = vm->array_proto; return v_obj(out);
    }
    size_t an = string_utf16_length(av.u.s), bn = string_utf16_length(bv.u.s);
    unsigned *A = (unsigned *)xmalloc(sizeof(unsigned) * (an ? an : 1));
    unsigned *B = (unsigned *)xmalloc(sizeof(unsigned) * (bn ? bn : 1));
    for (size_t i = 0; i < an; i++) string_utf16_unit_at(av.u.s, i, &A[i]);
    for (size_t i = 0; i < bn; i++) string_utf16_unit_at(bv.u.s, i, &B[i]);
    int N = (int)an, M = (int)bn, MAX = N + M;
    int Vn = 2 * MAX + 3, off = MAX + 1;
    int *v = (int *)xmalloc(sizeof(int) * (size_t)Vn);
    for (int i = 0; i < Vn; i++) v[i] = 0;
    int trace_cap = (MAX + 2) * Vn;
    int *trace = (int *)xmalloc(sizeof(int) * (size_t)trace_cap);
    int trace_n = 0;
    int found_d = MAX;
    for (int d = 0; d <= MAX; d++) {
        if (trace_n + Vn <= trace_cap) { memcpy(trace + trace_n, v, sizeof(int) * (size_t)Vn); trace_n += Vn; }
        for (int k = -d; k <= d; k += 2) {
            int x;
            if (k == -d || (k != d && v[off + k - 1] < v[off + k + 1])) x = v[off + k + 1];
            else x = v[off + k - 1] + 1;
            int y = x - k;
            while (x < N && y < M && A[x] == B[y]) { x++; y++; }
            v[off + k] = x;
            if (x >= N && y >= M) { found_d = d; break; }
        }
        if (found_d == d) break;
    }
    /* backtrack: recover edits, then reverse */
    MutDEdit *ed = (MutDEdit *)xmalloc(sizeof(MutDEdit) * (size_t)(MAX + 1));
    int en = 0, x = N, y = M;
    for (int d = found_d; d > 0; d--) {
        int *pv = trace + (size_t)d * Vn;
        int k = x - y;
        int pk, px, py;
        if (k == -d || (k != d && pv[off + k - 1] < pv[off + k + 1])) pk = k + 1;
        else pk = k - 1;
        px = pv[off + pk];
        py = px - pk;
        while (x > px && y > py) {
            ed[en].op = 0; ed[en].unit = A[x - 1]; en++;
            x--; y--;
        }
        if (x == px) { ed[en].op = -1; ed[en].unit = B[y - 1]; en++; y--; }
        else { ed[en].op = 1; ed[en].unit = A[x - 1]; en++; x--; }
    }
    while (x > 0 && y > 0) {
        if (A[x - 1] == B[y - 1]) { ed[en].op = 0; ed[en].unit = A[x - 1]; x--; y--; en++; }
        else break;
    }
    while (x > 0) { ed[en].op = 1; ed[en].unit = A[--x]; en++; }
    while (y > 0) { ed[en].op = -1; ed[en].unit = B[--y]; en++; }
    Obj *out = obj_new(OBJ_ARRAY); out->proto = vm->array_proto;
    for (int i = en - 1; i >= 0; i--) mutil_emit_edit(vm, out, ed[i].op, ed[i].unit);
    free(A); free(B); free(v); free(trace); free(ed);
    return v_obj(out);
}

/* ---------------- system error table ---------------- */
static const struct { int err; const char *name; const char *msg; } mutil_errs[] = {
    { -4095, "EOF", "end of file" },
    { -4094, "UNKNOWN", "unknown error" },
    { -4080, "ECHARSET", "invalid Unicode character" },
    { -4028, "EFTYPE", "inappropriate file type or format" },
    { -3014, "EAI_PROTOCOL", "resolved protocol is unknown" },
    { -3013, "EAI_BADHINTS", "invalid value for hints" },
    { -3011, "EAI_SOCKTYPE", "socket type not supported" },
    { -3010, "EAI_SERVICE", "service not available for socket type" },
    { -3009, "EAI_OVERFLOW", "argument buffer overflow" },
    { -3008, "EAI_NONAME", "unknown node or service" },
    { -3007, "EAI_NODATA", "no address" },
    { -3006, "EAI_MEMORY", "out of memory" },
    { -3005, "EAI_FAMILY", "ai_family not supported" },
    { -3004, "EAI_FAIL", "permanent failure" },
    { -3003, "EAI_CANCELED", "request canceled" },
    { -3002, "EAI_BADFLAGS", "bad ai_flags value" },
    { -3001, "EAI_AGAIN", "temporary failure" },
    { -3000, "EAI_ADDRFAMILY", "address family not supported" },
    { -125, "ECANCELED", "operation canceled" },
    { -121, "EREMOTEIO", "remote I/O error" },
    { -114, "EALREADY", "connection already in progress" },
    { -113, "EHOSTUNREACH", "host is unreachable" },
    { -112, "EHOSTDOWN", "host is down" },
    { -111, "ECONNREFUSED", "connection refused" },
    { -110, "ETIMEDOUT", "connection timed out" },
    { -108, "ESHUTDOWN", "cannot send after transport endpoint shutdown" },
    { -107, "ENOTCONN", "socket is not connected" },
    { -106, "EISCONN", "socket is already connected" },
    { -105, "ENOBUFS", "no buffer space available" },
    { -104, "ECONNRESET", "connection reset by peer" },
    { -103, "ECONNABORTED", "software caused connection abort" },
    { -101, "ENETUNREACH", "network is unreachable" },
    { -100, "ENETDOWN", "network is down" },
    { -99, "EADDRNOTAVAIL", "address not available" },
    { -98, "EADDRINUSE", "address already in use" },
    { -97, "EAFNOSUPPORT", "address family not supported" },
    { -95, "ENOTSUP", "operation not supported on socket" },
    { -94, "ESOCKTNOSUPPORT", "socket type not supported" },
    { -93, "EPROTONOSUPPORT", "protocol not supported" },
    { -92, "ENOPROTOOPT", "protocol not available" },
    { -91, "EPROTOTYPE", "protocol wrong type for socket" },
    { -90, "EMSGSIZE", "message too long" },
    { -89, "EDESTADDRREQ", "destination address required" },
    { -88, "ENOTSOCK", "socket operation on non-socket" },
    { -84, "EILSEQ", "illegal byte sequence" },
    { -75, "EOVERFLOW", "value too large for defined data type" },
    { -71, "EPROTO", "protocol error" },
    { -64, "ENONET", "machine is not on the network" },
    { -61, "ENODATA", "no data available" },
    { -49, "EUNATCH", "protocol driver not attached" },
    { -40, "ELOOP", "too many symbolic links encountered" },
    { -39, "ENOTEMPTY", "directory not empty" },
    { -38, "ENOSYS", "function not implemented" },
    { -36, "ENAMETOOLONG", "name too long" },
    { -34, "ERANGE", "result too large" },
    { -32, "EPIPE", "broken pipe" },
    { -31, "EMLINK", "too many links" },
    { -30, "EROFS", "read-only file system" },
    { -29, "ESPIPE", "invalid seek" },
    { -28, "ENOSPC", "no space left on device" },
    { -27, "EFBIG", "file too large" },
    { -26, "ETXTBSY", "text file is busy" },
    { -25, "ENOTTY", "inappropriate ioctl for device" },
    { -24, "EMFILE", "too many open files" },
    { -23, "ENFILE", "file table overflow" },
    { -22, "EINVAL", "invalid argument" },
    { -21, "EISDIR", "illegal operation on a directory" },
    { -20, "ENOTDIR", "not a directory" },
    { -19, "ENODEV", "no such device" },
    { -18, "EXDEV", "cross-device link not permitted" },
    { -17, "EEXIST", "file already exists" },
    { -16, "EBUSY", "resource busy or locked" },
    { -14, "EFAULT", "bad address in system call argument" },
    { -13, "EACCES", "permission denied" },
    { -12, "ENOMEM", "not enough memory" },
    { -11, "EAGAIN", "resource temporarily unavailable" },
    { -9, "EBADF", "bad file descriptor" },
    { -8, "ENOEXEC", "exec format error" },
    { -7, "E2BIG", "argument list too long" },
    { -6, "ENXIO", "no such device or address" },
    { -5, "EIO", "i/o error" },
    { -4, "EINTR", "interrupted system call" },
    { -3, "ESRCH", "no such process" },
    { -2, "ENOENT", "no such file or directory" },
    { -1, "EPERM", "operation not permitted" },
    { 0, NULL, NULL }
};

static const char *mutil_err_name_for(int err) {
    for (int i = 0; mutil_errs[i].name; i++) if (mutil_errs[i].err == err) return mutil_errs[i].name;
    return NULL;
}
static const char *mutil_err_msg_for(int err) {
    for (int i = 0; mutil_errs[i].name; i++) if (mutil_errs[i].err == err) return mutil_errs[i].msg;
    return NULL;
}

static int mutil_validate_errno(VM *vm, Value v) {
    if (!mutil_validate_number_arg(vm, v, "err")) return 0;
    double d = v.u.n;
    if (!isfinite(d) || floor(d) != d || d >= 0) {
        char msg[192];
        char num[64];
        if (isfinite(d) && floor(d) == d) snprintf(num, sizeof(num), "%.0f", d);
        else snprintf(num, sizeof(num), "%.15g", d);
        snprintf(msg, sizeof(msg), "The value of \"err\" is out of range. It must be a negative integer. Received %s", num);
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
        return 0;
    }
    return 1;
}

static Value mutil_system_error_name(VM *vm, int argc, Value *argv) {
    Value v = argc > 0 ? argv[0] : v_undef();
    if (!mutil_validate_errno(vm, v)) return v_undef();
    const char *n = mutil_err_name_for((int)v.u.n);
    if (!n) {
        char b[64]; snprintf(b, sizeof(b), "Unknown system error %d", (int)v.u.n);
        return v_str(b);
    }
    return v_str(n);
}

static Value mutil_system_error_message(VM *vm, int argc, Value *argv) {
    Value v = argc > 0 ? argv[0] : v_undef();
    if (!mutil_validate_errno(vm, v)) return v_undef();
    const char *m = mutil_err_msg_for((int)v.u.n);
    if (!m) {
        char b[64]; snprintf(b, sizeof(b), "Unknown system error %d", (int)v.u.n);
        return v_str(b);
    }
    return v_str(m);
}

static Value mutil_system_error_map(VM *vm) {
    Obj *m = obj_new(OBJ_MAP);
    m->proto = vm->map_proto;
    for (int i = 0; mutil_errs[i].name; i++) {
        Obj *pair = obj_new(OBJ_ARRAY);
        array_push_raw(pair, v_str(mutil_errs[i].name));
        array_push_raw(pair, v_str(mutil_errs[i].msg));
        map_entry_push(m, v_num((double)mutil_errs[i].err), v_obj(pair));
    }
    return v_obj(m);
}

static Value mutil_make_errno_error(VM *vm, double err, const char *syscall, const char *address, int has_port, double port, const char *path) {
    const char *code = mutil_err_name_for((int)err);
    const char *em = mutil_err_msg_for((int)err);
    char msg[1024];
    if (has_port) {
        char ab[40]; snprintf(ab, sizeof(ab), "%.15g", port);
        snprintf(msg, sizeof(msg), "%s %s %s:%s", syscall ? syscall : "", code ? code : (em ? em : "UNKNOWN"), address ? address : "", ab);
    } else if (path) {
        snprintf(msg, sizeof(msg), "%s %s '%s'", syscall ? syscall : "", code ? code : (em ? em : "UNKNOWN"), path);
    } else {
        snprintf(msg, sizeof(msg), "%s %s", syscall ? syscall : "", code ? code : (em ? em : "UNKNOWN"));
    }
    vm_throw_named(vm, "Error", msg);
    Value ev = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
    if (ev.t == V_OBJ && ev.u.o) {
        obj_set(ev.u.o, "errno", v_num(err));
        obj_set(ev.u.o, "syscall", v_str(syscall ? syscall : ""));
        if (code) obj_set(ev.u.o, "code", v_str(code));
        if (has_port) {
            obj_set(ev.u.o, "address", v_str(address ? address : ""));
            obj_set(ev.u.o, "port", v_num(port));
        }
        if (path) obj_set(ev.u.o, "path", v_str(path));
    }
    return ev;
}

static Value mutil_errno_exception(VM *vm, int argc, Value *argv, int hostport) {
    Value ev = argc > 0 ? argv[0] : v_undef();
    if (!mutil_validate_number_arg(vm, ev, hostport ? "err" : "err")) return v_undef();
    char *sc = argc > 1 ? modn_arg(vm, argc, argv, 1) : xstrdup("");
    if (vm_stopped(vm)) { free(sc); return v_undef(); }
    Value res;
    if (hostport) {
        char *addr = argc > 2 ? modn_arg(vm, argc, argv, 2) : xstrdup("");
        double port = argc > 3 ? value_to_number(argv[3]) : 0;
        char *more = NULL;
        if (argc > 4 && argv[4].t != V_UNDEF && argv[4].t != V_NULL) more = modn_arg(vm, argc, argv, 4);
        res = mutil_make_errno_error(vm, ev.u.n, sc, addr, 1, port, more);
        free(addr); free(more);
    } else {
        char *path = NULL;
        if (argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_NULL) path = modn_arg(vm, argc, argv, 2);
        res = mutil_make_errno_error(vm, ev.u.n, sc, NULL, 0, 0, path);
        free(path);
    }
    free(sc);
    return res;
}

/* ---------------- util misc APIs ---------------- */
static Value mutil_extend(VM *vm, int argc, Value *argv) {
    Value t = argc > 0 ? argv[0] : v_undef();
    Value s = argc > 1 ? argv[1] : v_undef();
    if (t.t == V_OBJ && t.u.o && s.t == V_OBJ && s.u.o) {
        for (Prop *pr = s.u.o->props; pr; pr = pr->next) {
            if (!pr->key || pr->accessor || !pr->enumerable || pr->key[0] == '\001' || !strncmp(pr->key, "Symbol.", 7)) continue;
            obj_set(t.u.o, pr->key, pr->val);
        }
    }
    return t;
}

static Value mutil_to_usv_string(VM *vm, int argc, Value *argv) {
    Value sv = value_to_string(vm, argc > 0 ? argv[0] : v_undef());
    if (vm_stopped(vm)) return v_undef();
    char *s = value_to_cstring(vm, sv);
    if (!s) s = xstrdup("");
    const unsigned char *p = (const unsigned char *)s;
    size_t n = strlen(s), i = 0;
    Buf b; buf_init(&b);
    while (i < n) {
        unsigned cp = 0; size_t used = 0;
        if (!string_decode_wtf8(p + i, n - i, &cp, &used)) { buf_putc(&b, (char)p[i++]); continue; }
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            unsigned lo = 0; size_t used2 = 0;
            if (i + used < n && string_decode_wtf8(p + i + used, n - i - used, &lo, &used2) && lo >= 0xDC00u && lo <= 0xDFFFu) {
                string_append_wtf8_cp(&b, 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u));
                i += used + used2; continue;
            }
            string_append_wtf8_cp(&b, 0xFFFDu); i += used; continue;
        }
        if (cp >= 0xDC00u && cp <= 0xDFFFu) { string_append_wtf8_cp(&b, 0xFFFDu); i += used; continue; }
        string_append_wtf8_cp(&b, cp); i += used;
    }
    free(s);
    return v_str_take(buf_take(&b));
}

static Value mutil_call_sites(VM *vm, int argc, Value *argv) {
    double limit = 10;
    if (argc > 0 && argv[0].t != V_UNDEF) {
        if (!mutil_validate_number_arg(vm, argv[0], "limit")) return v_undef();
        double d = argv[0].u.n;
        if (!isfinite(d) || floor(d) != d || d < 1 || d > 200) {
            char msg[160]; snprintf(msg, sizeof(msg), "The value of \"limit\" is out of range. It must be >= 1 && <= 200. Received %.15g", d);
            modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg); return v_undef();
        }
        limit = d;
    } else if (argc > 0 && argv[0].t == V_UNDEF) {
        limit = 10;
    }
    vm_throw_named(vm, "Error", "");
    Value ev = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
    Value stk = ev.t == V_OBJ && ev.u.o ? get_property(vm, ev, "stack") : v_str("");
    char *ss = value_to_cstring(vm, stk);
    if (!ss) ss = xstrdup("");
    Obj *out = obj_new(OBJ_ARRAY); out->proto = vm->array_proto;
    int have = 0;
    char *p = ss;
    while (*p && have < (int)limit) {
        char *nl = strchr(p, '\n'); if (nl) *nl = 0;
        char *q = p; while (*q == ' ' || *q == '\t') q++;
        if (!strncmp(q, "at ", 3)) {
            q += 3;
            char *name = q;
            char *paren = strchr(q, '(');
            if (paren) *paren = 0;
            size_t ln = strlen(name);
            while (ln && (name[ln - 1] == ' ' || name[ln - 1] == '\r')) name[--ln] = 0;
            int skip = !strcmp(name, "getCallSites") || !strcmp(name, "getCallSite") || !strcmp(name, "mutil_call_sites");
            if (!skip) {
                Obj *fr = obj_new(OBJ_OBJECT); fr->proto = NULL;
                obj_set(fr, "functionName", v_str(name));
                obj_set(fr, "scriptId", v_str(""));
                obj_set(fr, "scriptName", v_str(""));
                obj_set(fr, "lineNumber", v_num(0));
                obj_set(fr, "columnNumber", v_num(0));
                obj_set(fr, "column", v_num(0));
                array_push_raw(out, v_obj(fr));
                have++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    free(ss);
    return v_obj(out);
}

static Value mutil_transferable_abort_signal(VM *vm, int argc, Value *argv) {
    Value s = argc > 0 ? argv[0] : v_undef();
    int ok = s.t == V_OBJ && s.u.o && vm->abort_signal_proto && obj_proto_chain_has(s.u.o, vm->abort_signal_proto);
    if (!ok) {
        char rb[128], msg[320];
        mutil_received_desc(rb, sizeof(rb), s);
        snprintf(msg, sizeof(msg), "The \"signal\" argument must be an instance of AbortSignal. Received %s", rb);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    return s;
}

static Value mutil_abort_error(VM *vm) {
    vm_throw_named(vm, "AbortError", "The operation was aborted");
    Value ev = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
    if (ev.t == V_OBJ && ev.u.o) obj_set(ev.u.o, "code", v_str("ABORT_ERR"));
    return ev;
}

static Value mutil_aborted(VM *vm, int argc, Value *argv) {
    Value sig = argc > 0 ? argv[0] : v_undef();
    if (!(sig.t == V_OBJ && sig.u.o && vm->abort_signal_proto && obj_proto_chain_has(sig.u.o, vm->abort_signal_proto))) {
        char rb[128], msg[320];
        mutil_received_desc(rb, sizeof(rb), sig);
        snprintf(msg, sizeof(msg), "The \"signal\" argument must be an instance of AbortSignal. Received %s", rb);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Value res = argc > 1 ? argv[1] : v_undef();
    if (!(res.t == V_OBJ && res.u.o)) {
        char rb[128], msg[320];
        mutil_received_desc(rb, sizeof(rb), res);
        snprintf(msg, sizeof(msg), "The \"resource\" argument must be of type object. Received %s", rb);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Obj *p = promise_new(vm);
    Value abortedv = get_property(vm, sig, "aborted");
    if (!vm_stopped(vm) && value_to_bool(abortedv)) {
        promise_resolve_value(vm, p, v_undef());
        return v_obj(p);
    }
    Value add = get_property(vm, sig, "addEventListener");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); promise_resolve_value(vm, p, v_undef()); return v_obj(p); }
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "\001mode", v_num(14090));
    obj_set(h, "\001_p", v_obj(p));
    Value hf = modn_new_fn("abortedListener", 14090);
    if (hf.t == V_OBJ && hf.u.o) hf.u.o->helper_items = v_obj(h);
    Value args[2]; args[0] = v_str("abort"); args[1] = hf;
    if (value_is_callable_value(add)) call_value(vm, add, sig, 2, args);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return v_obj(p);
}

static Value mutil_log(VM *vm, int argc, Value *argv) {
    time_t now = time(NULL);
    struct tm tmv; localtime_r(&now, &tmv);
    static const char *mon[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    if (argc > 0) {
        Value fmt = modn_new_fn("format", 5000);
        Value args[8];
        int n = argc > 8 ? 8 : argc;
        for (int i = 0; i < n; i++) args[i] = argv[i];
        Value sv = n ? call_value(vm, fmt, v_undef(), n, args) : v_str("");
        char *s = value_to_cstring(vm, sv);
        printf("%d %s %02d:%02d:%02d - %s\n", tmv.tm_mday, mon[tmv.tm_mon % 12], tmv.tm_hour, tmv.tm_min, tmv.tm_sec, s ? s : "");
        fflush(stdout);
        free(s);
    } else {
        printf("%d %s %02d:%02d:%02d\n", tmv.tm_mday, mon[tmv.tm_mon % 12], tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        fflush(stdout);
    }
    return v_undef();
}

/* ---------------- events module helpers ---------------- */
static Value mutil_events_once(VM *vm, int argc, Value *argv);
static Value mutil_events_on(VM *vm, int argc, Value *argv);
static Value mutil_events_add_abort_listener(VM *vm, int argc, Value *argv);

static Value mutil_events_call_method(VM *vm, Value emitter, const char *mname, int argc, Value *argv) {
    Value mv = get_property(vm, emitter, mname);
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable_value(mv)) return v_undef();
    return call_value(vm, mv, emitter, argc, argv);
}

static Value mutil_events_get_listeners(VM *vm, int argc, Value *argv) {
    Value emitter = argc > 0 ? argv[0] : v_undef();
    Value evarg = argc > 1 ? argv[1] : v_undef();
    Value lv = mutil_events_call_method(vm, emitter, "listeners", 1, &evarg);
    if (vm_stopped(vm)) return v_undef();
    Obj *out = obj_new(OBJ_ARRAY); out->proto = vm->array_proto;
    if (lv.t == V_OBJ && lv.u.o && lv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < lv.u.o->len; i++) array_push_raw(out, lv.u.o->items[i]);
    }
    return v_obj(out);
}

static Value mutil_events_listener_count(VM *vm, int argc, Value *argv) {
    Value emitter = argc > 0 ? argv[0] : v_undef();
    Value evarg = argc > 1 ? argv[1] : v_undef();
    return mutil_events_call_method(vm, emitter, "listenerCount", 1, &evarg);
}

static Value mutil_events_get_max(VM *vm, int argc, Value *argv) {
    Value emitter = argc > 0 ? argv[0] : v_undef();
    return mutil_events_call_method(vm, emitter, "getMaxListeners", 0, NULL);
}

static Value mutil_events_set_max(VM *vm, int argc, Value *argv) {
    Value nv = argc > 0 ? argv[0] : v_undef();
    if (!mutil_validate_number_arg(vm, nv, "n")) return v_undef();
    double d = nv.u.n;
    if (!isfinite(d) || floor(d) != d || d < 0) {
        char msg[192], num[64];
        if (isfinite(d) && floor(d) == d) snprintf(num, sizeof(num), "%.0f", d); else snprintf(num, sizeof(num), "%.15g", d);
        snprintf(msg, sizeof(msg), "The value of \"setMaxListeners\" is out of range. It must be >= 0. Received %s", num);
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
        return v_undef();
    }
    Value arg = argv[0];
    if (argc <= 1) env_define(vm->global, "\001_mutil_ee_default_max", v_num(d));
    for (int i = 1; i < argc; i++) {
        Value emitter = argv[i];
        if (emitter.t == V_OBJ && emitter.u.o) mutil_events_call_method(vm, emitter, "setMaxListeners", 1, &arg);
    }
    return v_undef();
}

static Obj *mutil_ctx_data(Obj *fn) {
    if (!fn || fn->helper_items.t != V_OBJ || !fn->helper_items.u.o) return NULL;
    Obj *c = fn->helper_items.u.o;
    Value sh = obj_get(c, "\001_shared");
    if (sh.t == V_OBJ && sh.u.o) return sh.u.o;
    return c;
}

/* events.once promise state: \001_p promise, \001_emitter emitter, \001_event event, \001_error Error|null, \001_done */
static void mutil_once_cleanup(VM *vm, Obj *h) {
    Value emitter = obj_get(h, "\001_emitter");
    Value evname = obj_get(h, "\001_event");
    Value onf = obj_get(h, "\001_on");
    Value errf = obj_get(h, "\001_err");
    if (emitter.t == V_OBJ && emitter.u.o) {
        if (onf.t == V_OBJ) {
            Value args[2]; args[0] = evname; args[1] = onf;
            mutil_events_call_method(vm, emitter, "removeListener", 2, args);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        if (errf.t == V_OBJ) {
            Value args[2]; args[0] = v_str("error"); args[1] = errf;
            mutil_events_call_method(vm, emitter, "removeListener", 2, args);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
}

static Value mutil_events_once(VM *vm, int argc, Value *argv) {
    Value emitter = argc > 0 ? argv[0] : v_undef();
    Value evname = argc > 1 ? argv[1] : v_undef();
    Obj *p = promise_new(vm);
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "\001mode", v_num(14072));
    obj_set(h, "\001_p", v_obj(p));
    obj_set(h, "\001_emitter", emitter);
    obj_set(h, "\001_event", evname);
    Value onf = modn_new_fn("onceHandler", 14072);
    if (onf.t == V_OBJ && onf.u.o) {
        Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "\001mode", v_num(14072)); obj_set(c, "\001_shared", v_obj(h));
        onf.u.o->helper_items = v_obj(c);
    }
    obj_set(h, "\001_on", onf);
    Value onargs[2]; onargs[0] = evname; onargs[1] = onf;
    mutil_events_call_method(vm, emitter, "on", 2, onargs);
    if (vm_stopped(vm)) return v_undef();
    if (!(evname.t == V_STR && evname.u.s && !strcmp(evname.u.s, "error"))) {
        Value errf = modn_new_fn("onceError", 14073);
        if (errf.t == V_OBJ && errf.u.o) {
            Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "\001mode", v_num(14073)); obj_set(c, "\001_shared", v_obj(h));
            errf.u.o->helper_items = v_obj(c);
        }
        obj_set(h, "\001_err", errf);
        Value eargs[2]; eargs[0] = v_str("error"); eargs[1] = errf;
        mutil_events_call_method(vm, emitter, "on", 2, eargs);
        if (vm_stopped(vm)) return v_undef();
    }
    /* optional { signal } */
    if (argc > 2 && argv[2].t == V_OBJ && argv[2].u.o) {
        Value sv = get_property(vm, argv[2], "signal");
        if (sv.t == V_OBJ && sv.u.o) {
            Value abv = get_property(vm, sv, "aborted");
            if (!vm_stopped(vm) && value_to_bool(abv)) {
                mutil_once_cleanup(vm, h);
                promise_settle(vm, p, 2, mutil_abort_error(vm));
                return v_obj(p);
            }
            Value add = get_property(vm, sv, "addEventListener");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (value_is_callable_value(add)) {
                Obj *ah = obj_new(OBJ_OBJECT);
                obj_set(ah, "\001mode", v_num(14074));
                obj_set(ah, "\001_p", v_obj(p));
                obj_set(ah, "\001_onceh", v_obj(h));
                obj_set(ah, "\001_shared", v_obj(h));
                Value ahf = modn_new_fn("onceAbort", 14074);
                if (ahf.t == V_OBJ && ahf.u.o) {
                    Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "\001mode", v_num(14074)); obj_set(c, "\001_shared", v_obj(ah));
                    ahf.u.o->helper_items = v_obj(c);
                }
                Value aargs[2]; aargs[0] = v_str("abort"); aargs[1] = ahf;
                call_value(vm, add, sv, 2, aargs);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
        }
    }
    return v_obj(p);
}

/* events.on async iterator state in helper object:
 * \001_queue array of args arrays, \001_waiters array of promises,
 * \001_error error or undefined, \001_done bool, \001_emitter, \001_event,
 * \001_on, \001_err, \001_aborted */
static Obj *mutil_iter_result(VM *vm, int done, Value value) {
    Obj *r = obj_new(OBJ_OBJECT);
    r->proto = vm->object_proto;
    obj_set(r, "value", done ? v_undef() : value);
    obj_set(r, "done", v_bool(done));
    return r;
}

static Value mutil_iter_settle_waiters(VM *vm, Obj *st) {
    Value qv = obj_get(st, "\001_queue");
    Value wv = obj_get(st, "\001_waiters");
    Value errv = obj_get(st, "\001_error");
    int done = value_to_bool(obj_get(st, "\001_done"));
    if (wv.t != V_OBJ || !wv.u.o || wv.u.o->type != OBJ_ARRAY) return v_undef();
    Obj *waiters = wv.u.o;
    Obj *queue = (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) ? qv.u.o : NULL;
    int wi = 0;
    while (wi < waiters->len) {
        Value pv = waiters->items[wi];
        if (pv.t != V_OBJ || !pv.u.o) { wi++; continue; }
        if (queue && queue->len > 0) {
            Value item = queue->items[0];
            for (int j = 0; j + 1 < queue->len; j++) queue->items[j] = queue->items[j + 1];
            queue->len--;
            Obj *r = mutil_iter_result(vm, 0, item);
            promise_resolve_value(vm, pv.u.o, v_obj(r));
            for (int j = wi; j + 1 < waiters->len; j++) waiters->items[j] = waiters->items[j + 1];
            waiters->len--;
        } else if (errv.t != V_UNDEF) {
            promise_settle(vm, pv.u.o, 2, errv);
            for (int j = wi; j + 1 < waiters->len; j++) waiters->items[j] = waiters->items[j + 1];
            waiters->len--;
        } else if (done) {
            Obj *r = mutil_iter_result(vm, 1, v_undef());
            promise_resolve_value(vm, pv.u.o, v_obj(r));
            for (int j = wi; j + 1 < waiters->len; j++) waiters->items[j] = waiters->items[j + 1];
            waiters->len--;
        } else wi++;
    }
    return v_undef();
}

static void mutil_on_cleanup(VM *vm, Obj *st) {
    Value emitter = obj_get(st, "\001_emitter");
    Value evname = obj_get(st, "\001_event");
    Value onf = obj_get(st, "\001_on");
    Value errf = obj_get(st, "\001_err");
    if (emitter.t == V_OBJ && emitter.u.o) {
        if (onf.t == V_OBJ) {
            Value a[2]; a[0] = evname; a[1] = onf;
            mutil_events_call_method(vm, emitter, "removeListener", 2, a);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        if (errf.t == V_OBJ) {
            Value a[2]; a[0] = v_str("error"); a[1] = errf;
            mutil_events_call_method(vm, emitter, "removeListener", 2, a);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
}

static Value mutil_iter_next(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Obj *it = thisv.u.o;
    Obj *st = (it->helper_items.t == V_OBJ && it->helper_items.u.o) ? it->helper_items.u.o : NULL;
    (void)it;
    if (!st) { Obj *r = mutil_iter_result(vm, 1, v_undef()); return v_obj(r); }
    Value qv = obj_get(st, "\001_queue");
    Obj *queue = (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) ? qv.u.o : NULL;
    Value errv = obj_get(st, "\001_error");
    int done = value_to_bool(obj_get(st, "\001_done"));
    Obj *p = promise_new(vm);
    if (queue && queue->len > 0) {
        Value item = queue->items[0];
        for (int j = 0; j + 1 < queue->len; j++) queue->items[j] = queue->items[j + 1];
        queue->len--;
        Obj *r = mutil_iter_result(vm, 0, item);
        promise_resolve_value(vm, p, v_obj(r));
        return v_obj(p);
    }
    if (errv.t != V_UNDEF) { promise_settle(vm, p, 2, errv); return v_obj(p); }
    if (done) { Obj *r = mutil_iter_result(vm, 1, v_undef()); promise_resolve_value(vm, p, v_obj(r)); return v_obj(p); }
    Value wv = obj_get(st, "\001_waiters");
    if (wv.t != V_OBJ || !wv.u.o || wv.u.o->type != OBJ_ARRAY) {
        Obj *wa = obj_new(OBJ_ARRAY); obj_set(st, "\001_waiters", v_obj(wa)); wv = v_obj(wa);
    }
    array_push_raw(wv.u.o, v_obj(p));
    (void)it;
    return v_obj(p);
}

static Value mutil_iter_return(VM *vm, Value thisv) {
    if (thisv.t == V_OBJ && thisv.u.o) {
        Obj *st = (thisv.u.o->helper_items.t == V_OBJ && thisv.u.o->helper_items.u.o) ? thisv.u.o->helper_items.u.o : NULL;
        if (st) {
            obj_set(st, "\001_done", v_bool(1));
            mutil_on_cleanup(vm, st);
            mutil_iter_settle_waiters(vm, st);
        }
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Obj *r = mutil_iter_result(vm, 1, v_undef());
    Obj *p = promise_new(vm);
    promise_resolve_value(vm, p, v_obj(r));
    return v_obj(p);
}

static Value mutil_events_on(VM *vm, int argc, Value *argv) {
    Value emitter = argc > 0 ? argv[0] : v_undef();
    Value evname = argc > 1 ? argv[1] : v_undef();
    Obj *st = obj_new(OBJ_OBJECT);
    obj_set(st, "\001_queue", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(st, "\001_waiters", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(st, "\001_done", v_bool(0));
    obj_set(st, "\001_error", v_undef());
    obj_set(st, "\001_emitter", emitter);
    obj_set(st, "\001_event", evname);
    Obj *it = obj_new(OBJ_OBJECT); it->proto = vm->object_proto;
    it->helper_items = v_obj(st);
    obj_define_data(it, "next", modn_new_fn("next", 14081), 1, 0, 1);
    obj_define_data(it, "return", modn_new_fn("return", 14082), 1, 0, 1);
    Value self_fn = modn_new_fn("[Symbol.asyncIterator]", 14083);
    obj_define_data(it, "Symbol.\037asyncIterator", self_fn, 1, 0, 1);
    Value onf = modn_new_fn("onIterData", 14084);
    if (onf.t == V_OBJ && onf.u.o) {
        Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "\001mode", v_num(14084)); obj_set(c, "\001_shared", v_obj(st));
        onf.u.o->helper_items = v_obj(c);
    }
    obj_set(st, "\001_on", onf);
    Value args[2]; args[0] = evname; args[1] = onf;
    mutil_events_call_method(vm, emitter, "on", 2, args);
    if (vm_stopped(vm)) return v_undef();
    if (!(evname.t == V_STR && evname.u.s && !strcmp(evname.u.s, "error"))) {
        Value errf = modn_new_fn("onIterError", 14085);
        if (errf.t == V_OBJ && errf.u.o) {
            Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "\001mode", v_num(14085)); obj_set(c, "\001_shared", v_obj(st));
            errf.u.o->helper_items = v_obj(c);
        }
        obj_set(st, "\001_err", errf);
        Value eargs[2]; eargs[0] = v_str("error"); eargs[1] = errf;
        mutil_events_call_method(vm, emitter, "on", 2, eargs);
        if (vm_stopped(vm)) return v_undef();
    }
    if (argc > 2 && argv[2].t == V_OBJ && argv[2].u.o) {
        Value sv = get_property(vm, argv[2], "signal");
        if (sv.t == V_OBJ && sv.u.o) {
            Value abv = get_property(vm, sv, "aborted");
            if (!vm_stopped(vm) && value_to_bool(abv)) {
                obj_set(st, "\001_error", mutil_abort_error(vm));
                mutil_on_cleanup(vm, st);
            } else {
                Value add = get_property(vm, sv, "addEventListener");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else if (value_is_callable_value(add)) {
                    Value ahf = modn_new_fn("onIterAbort", 14086);
                    if (ahf.t == V_OBJ && ahf.u.o) {
                        Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "\001mode", v_num(14086)); obj_set(c, "\001_shared", v_obj(st));
                        ahf.u.o->helper_items = v_obj(c);
                    }
                    obj_set(st, "\001_abortfn", ahf);
                    obj_set(st, "\001_signal", sv);
                    Value aargs[2]; aargs[0] = v_str("abort"); aargs[1] = ahf;
                    call_value(vm, add, sv, 2, aargs);
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                }
            }
        }
    }
    return v_obj(it);
}

static Value mutil_events_add_abort_listener(VM *vm, int argc, Value *argv) {
    Value sig = argc > 0 ? argv[0] : v_undef();
    Value listener = argc > 1 ? argv[1] : v_undef();
    if (!(sig.t == V_OBJ && sig.u.o && vm->abort_signal_proto && obj_proto_chain_has(sig.u.o, vm->abort_signal_proto))) {
        char rb[128], msg[320];
        mutil_received_desc(rb, sizeof(rb), sig);
        snprintf(msg, sizeof(msg), "The \"signal\" argument must be an instance of AbortSignal. Received %s", rb);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    if (!value_is_callable_value(listener)) {
        char rb[128], msg[320];
        mutil_received_desc(rb, sizeof(rb), listener);
        snprintf(msg, sizeof(msg), "The \"listener\" argument must be of type function. Received %s", rb);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Obj *disp = obj_new(OBJ_OBJECT); disp->proto = vm->object_proto;
    Value abv = get_property(vm, sig, "aborted");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_obj(disp); }
    if (!value_to_bool(abv)) {
        Obj *h = obj_new(OBJ_OBJECT);
        obj_set(h, "\001mode", v_num(14087));
        obj_set(h, "\001_listener", listener);
        obj_set(h, "\001_signal", sig);
        obj_set(h, "\001_active", v_bool(1));
        Value wf = modn_new_fn("abortListenerWrapper", 14087);
        if (wf.t == V_OBJ && wf.u.o) wf.u.o->helper_items = v_obj(h);
        obj_set(h, "\001_wrapper", wf);
        Value add = get_property(vm, sig, "addEventListener");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (value_is_callable_value(add)) {
            Value aargs[2]; aargs[0] = v_str("abort"); aargs[1] = wf;
            call_value(vm, add, sig, 2, aargs);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        Value df = modn_new_fn("[Symbol.dispose]", 14088);
        if (df.t == V_OBJ && df.u.o) {
            Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "\001mode", v_num(14088)); obj_set(c, "\001_shared", v_obj(h));
            df.u.o->helper_items = v_obj(c);
        }
        obj_set(disp, "Symbol.\037dispose", df);
    } else {
        obj_set(disp, "Symbol.\037dispose", modn_new_fn("noop", 14089));
    }
    return v_obj(disp);
}

static void mutil_events_remove_abort_wrapper(VM *vm, Obj *h) {
    if (!value_to_bool(obj_get(h, "\001_active"))) return;
    obj_set(h, "\001_active", v_bool(0));
    Value sig = obj_get(h, "\001_signal"), wf = obj_get(h, "\001_wrapper");
    if (sig.t == V_OBJ && sig.u.o && wf.t == V_OBJ) {
        Value rm = get_property(vm, sig, "removeEventListener");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (value_is_callable_value(rm)) {
            Value args[2]; args[0] = v_str("abort"); args[1] = wf;
            call_value(vm, rm, sig, 2, args);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
}

/* ---------------- native dispatch ---------------- */
static Value mutil_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    if (mode >= 14000 && mode < 14001) return mutil_mime_ctor(vm, argc, argv);
    if (mode >= 14001 && mode < 14010) return mutil_params_ctor(vm);
    if (mode >= 14010 && mode < 14011) { Obj *st = mutil_mime_st(vm, thisv, "type"); return st ? obj_get(st, "\001_t") : v_undef(); }
    if (mode >= 14011 && mode < 14012) return mutil_mime_set_component(vm, thisv, argc, argv, 0);
    if (mode >= 14012 && mode < 14013) { Obj *st = mutil_mime_st(vm, thisv, "subtype"); return st ? obj_get(st, "\001_s") : v_undef(); }
    if (mode >= 14013 && mode < 14014) return mutil_mime_set_component(vm, thisv, argc, argv, 1);
    if (mode >= 14014 && mode < 14015) {
        Obj *st = mutil_mime_st(vm, thisv, "essence"); if (!st) return v_undef();
        char *s = mutil_mime_to_string_buf(st);
        /* essence: strip params */
        char *sc = strchr(s, ';'); if (sc) *sc = 0;
        Value r = v_str(s); free(s); return r;
    }
    if (mode >= 14015 && mode < 14016) { Obj *st = mutil_mime_st(vm, thisv, "params"); return st ? obj_get(st, "\001_p") : v_undef(); }
    if (mode >= 14016 && mode < 14017) { Obj *st = mutil_mime_st(vm, thisv, "type"); if (!st) return v_undef(); char *s = mutil_mime_to_string_buf(st); Value r = v_str(s); free(s); return r; }
    if (mode >= 14017 && mode < 14018) { Obj *st = mutil_mime_st(vm, thisv, "type"); if (!st) return v_undef(); char *s = mutil_mime_to_string_buf(st); Value r = v_str(s); free(s); return r; }
    if (mode >= 14020 && mode < 14021) { /* params.delete */
        Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef();
        Value nv = value_to_string(vm, argc > 0 ? argv[0] : v_undef()); if (vm_stopped(vm)) return v_undef();
        char *ns = value_to_cstring(vm, nv); char *low = mutil_lower_n(ns ? ns : "", ns ? strlen(ns) : 0); free(ns);
        int idx = mutil_params_find(st, low); free(low);
        if (idx >= 0) {
            Value pv = obj_get(st, "\001_pairs"); Obj *arr = pv.u.o;
            for (int j = idx; j + 1 < arr->len; j++) arr->items[j] = arr->items[j + 1];
            arr->len--;
        }
        return v_undef();
    }
    if (mode >= 14021 && mode < 14022) { /* params.get */
        Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef();
        Value nv = value_to_string(vm, argc > 0 ? argv[0] : v_undef()); if (vm_stopped(vm)) return v_undef();
        char *ns = value_to_cstring(vm, nv); char *low = mutil_lower_n(ns ? ns : "", ns ? strlen(ns) : 0); free(ns);
        int idx = mutil_params_find(st, low); free(low);
        if (idx < 0) return v_null();
        Value pv = obj_get(st, "\001_pairs"); Obj *it = pv.u.o->items[idx].u.o;
        return it->len > 1 ? it->items[1] : v_str("");
    }
    if (mode >= 14022 && mode < 14023) { /* params.has */
        Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef();
        Value nv = value_to_string(vm, argc > 0 ? argv[0] : v_undef()); if (vm_stopped(vm)) return v_undef();
        char *ns = value_to_cstring(vm, nv); char *low = mutil_lower_n(ns ? ns : "", ns ? strlen(ns) : 0); free(ns);
        int idx = mutil_params_find(st, low); free(low);
        return v_bool(idx >= 0);
    }
    if (mode >= 14023 && mode < 14024) { /* params.set */
        Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef();
        Value nv = value_to_string(vm, argc > 0 ? argv[0] : v_undef()); if (vm_stopped(vm)) return v_undef();
        Value vv = value_to_string(vm, argc > 1 ? argv[1] : v_undef()); if (vm_stopped(vm)) return v_undef();
        char *ns = value_to_cstring(vm, nv); char *vs = value_to_cstring(vm, vv);
        if (!ns) ns = xstrdup("");
        if (!vs) vs = xstrdup("");
        size_t bad = 0;
        if (!*ns || mutil_token_invalid_at(ns, strlen(ns), &bad)) {
            mutil_mime_syntax_error(vm, "parameter name", ns, bad, bad > 0); free(ns); free(vs); return v_undef();
        }
        if (mutil_value_invalid_at(vs, &bad)) {
            mutil_mime_syntax_error(vm, "parameter value", vs, bad, bad > 0); free(ns); free(vs); return v_undef();
        }
        char *low = mutil_lower_n(ns, strlen(ns));
        int idx = mutil_params_find(st, low);
        if (idx >= 0) {
            Value pv = obj_get(st, "\001_pairs"); Obj *it = pv.u.o->items[idx].u.o;
            if (it->len > 1) it->items[1] = v_str(vs); else array_push_raw(it, v_str(vs));
        } else mutil_params_push(st, low, vs);
        free(low); free(ns); free(vs);
        return v_undef();
    }
    if (mode >= 14024 && mode < 14025) { /* entries iterator */
        Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef();
        Value pv = obj_get(st, "\001_pairs");
        Obj *arr = obj_new(OBJ_ARRAY); arr->proto = vm->array_proto;
        if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY) for (int i = 0; i < pv.u.o->len; i++) {
            Value it = pv.u.o->items[i];
            if (it.t == V_OBJ && it.u.o && it.u.o->type == OBJ_ARRAY) {
                Obj *pair = obj_new(OBJ_ARRAY);
                for (int j = 0; j < it.u.o->len; j++) array_push_raw(pair, it.u.o->items[j]);
                array_push_raw(arr, v_obj(pair));
            }
        }
        Value vmfn = get_property(vm, v_obj(arr), "values");
        if (vm_stopped(vm)) return v_undef();
        return call_value(vm, vmfn, v_obj(arr), 0, NULL);
    }
    if (mode >= 14025 && mode < 14026) { /* keys iterator */
        Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef();
        Value pv = obj_get(st, "\001_pairs");
        Obj *arr = obj_new(OBJ_ARRAY); arr->proto = vm->array_proto;
        if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY) for (int i = 0; i < pv.u.o->len; i++) {
            Value it = pv.u.o->items[i];
            if (it.t == V_OBJ && it.u.o && it.u.o->type == OBJ_ARRAY && it.u.o->len > 0) array_push_raw(arr, it.u.o->items[0]);
        }
        Value vmfn = get_property(vm, v_obj(arr), "values");
        if (vm_stopped(vm)) return v_undef();
        return call_value(vm, vmfn, v_obj(arr), 0, NULL);
    }
    if (mode >= 14026 && mode < 14027) { /* values iterator */
        Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef();
        Value pv = obj_get(st, "\001_pairs");
        Obj *arr = obj_new(OBJ_ARRAY); arr->proto = vm->array_proto;
        if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY) for (int i = 0; i < pv.u.o->len; i++) {
            Value it = pv.u.o->items[i];
            if (it.t == V_OBJ && it.u.o && it.u.o->type == OBJ_ARRAY && it.u.o->len > 1) array_push_raw(arr, it.u.o->items[1]);
        }
        Value vmfn = get_property(vm, v_obj(arr), "values");
        if (vm_stopped(vm)) return v_undef();
        return call_value(vm, vmfn, v_obj(arr), 0, NULL);
    }
    if (mode >= 14027 && mode < 14028) { Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef(); char *s = mutil_params_to_string_buf(st); Value r = v_str(s); free(s); return r; }
    if (mode >= 14028 && mode < 14029) { Obj *st = mutil_params_st(vm, thisv); if (!st) return v_undef(); char *s = mutil_params_to_string_buf(st); Value r = v_str(s); free(s); return r; }
    if (mode >= 14030 && mode < 14040) return mutil_diff(vm, argc, argv);
    if (mode >= 14040 && mode < 14041) return mutil_system_error_map(vm);
    if (mode >= 14041 && mode < 14042) return mutil_system_error_name(vm, argc, argv);
    if (mode >= 14042 && mode < 14043) return mutil_system_error_message(vm, argc, argv);
    if (mode >= 14043 && mode < 14044) return mutil_errno_exception(vm, argc, argv, 0);
    if (mode >= 14044 && mode < 14045) return mutil_errno_exception(vm, argc, argv, 1);
    if (mode >= 14045 && mode < 14046) return mutil_extend(vm, argc, argv);
    if (mode >= 14046 && mode < 14047) return mutil_to_usv_string(vm, argc, argv);
    if (mode >= 14047 && mode < 14048) return mutil_call_sites(vm, argc, argv);
    if (mode >= 14048 && mode < 14049) return mutil_transferable_abort_signal(vm, argc, argv);
    if (mode >= 14049 && mode < 14050) return abort_controller_new(vm);
    if (mode >= 14050 && mode < 14051) return mutil_aborted(vm, argc, argv);
    if (mode >= 14051 && mode < 14052) return mutil_log(vm, argc, argv);
    if (mode >= 14060 && mode < 14061) return mutil_events_once(vm, argc, argv);
    if (mode >= 14061 && mode < 14062) return mutil_events_on(vm, argc, argv);
    if (mode >= 14062 && mode < 14063) return mutil_events_get_listeners(vm, argc, argv);
    if (mode >= 14063 && mode < 14064) return mutil_events_listener_count(vm, argc, argv);
    if (mode >= 14064 && mode < 14065) return mutil_events_get_max(vm, argc, argv);
    if (mode >= 14065 && mode < 14066) return mutil_events_set_max(vm, argc, argv);
    if (mode >= 14066 && mode < 14067) return mutil_events_add_abort_listener(vm, argc, argv);
    if (mode >= 14070 && mode < 14071) { /* EventEmitterAsyncResource ctor */
        Obj *self = obj_new(OBJ_OBJECT);
        Value pv = env_get(vm->global, "\001_mutil_ee_proto");
        if (pv.t == V_OBJ && pv.u.o) self->proto = pv.u.o;
        modn_events_obj(vm, v_obj(self), 1);
        obj_set(self, "emitDestroy", modn_new_fn("emitDestroy", 14089));
        return v_obj(self);
    }
    if (mode >= 14072 && mode < 14073) { /* once event handler */
        Obj *h = mutil_ctx_data(fn);
        if (h) {
            Value pv = obj_get(h, "\001_p");
            if (!value_to_bool(obj_get(h, "\001_done"))) {
                obj_set(h, "\001_done", v_bool(1));
                mutil_once_cleanup(vm, h);
                Obj *arr = obj_new(OBJ_ARRAY); arr->proto = vm->array_proto;
                for (int i = 0; i < argc; i++) array_push_raw(arr, argv[i]);
                if (pv.t == V_OBJ && pv.u.o) promise_resolve_value(vm, pv.u.o, v_obj(arr));
            }
        }
        return v_undef();
    }
    if (mode >= 14073 && mode < 14074) { /* once error handler */
        Obj *h = mutil_ctx_data(fn);
        if (h) {
            Value pv = obj_get(h, "\001_p");
            if (!value_to_bool(obj_get(h, "\001_done"))) {
                obj_set(h, "\001_done", v_bool(1));
                mutil_once_cleanup(vm, h);
                if (pv.t == V_OBJ && pv.u.o) promise_settle(vm, pv.u.o, 2, argc > 0 ? argv[0] : v_undef());
            }
        }
        return v_undef();
    }
    if (mode >= 14074 && mode < 14075) { /* once abort */
        Obj *ah = mutil_ctx_data(fn);
        if (ah) {
            Value pv = obj_get(ah, "\001_p"), hov = obj_get(ah, "\001_onceh");
            if (hov.t == V_OBJ && hov.u.o && !value_to_bool(obj_get(hov.u.o, "\001_done"))) {
                obj_set(hov.u.o, "\001_done", v_bool(1));
                mutil_once_cleanup(vm, hov.u.o);
                if (pv.t == V_OBJ && pv.u.o) promise_settle(vm, pv.u.o, 2, mutil_abort_error(vm));
            }
        }
        return v_undef();
    }
    if (mode >= 14081 && mode < 14082) return mutil_iter_next(vm, thisv);
    if (mode >= 14082 && mode < 14083) return mutil_iter_return(vm, thisv);
    if (mode >= 14083 && mode < 14084) return thisv;
    if (mode >= 14084 && mode < 14085) { /* on iterator data event */
        Obj *st = mutil_ctx_data(fn);
        if (st) {
            Obj *args = obj_new(OBJ_ARRAY);
            for (int i = 0; i < argc; i++) array_push_raw(args, argv[i]);
            Value qv = obj_get(st, "\001_queue");
            if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) array_push_raw(qv.u.o, v_obj(args));
            mutil_iter_settle_waiters(vm, st);
        }
        return v_undef();
    }
    if (mode >= 14085 && mode < 14086) { /* on iterator error */
        Obj *st = mutil_ctx_data(fn);
        if (st) {
            obj_set(st, "\001_error", argc > 0 ? argv[0] : v_undef());
            obj_set(st, "\001_done", v_bool(1));
            mutil_on_cleanup(vm, st);
            mutil_iter_settle_waiters(vm, st);
        }
        return v_undef();
    }
    if (mode >= 14086 && mode < 14087) { /* on iterator abort */
        Obj *st = mutil_ctx_data(fn);
        if (st) {
            obj_set(st, "\001_error", mutil_abort_error(vm));
            obj_set(st, "\001_done", v_bool(1));
            mutil_on_cleanup(vm, st);
            mutil_iter_settle_waiters(vm, st);
        }
        return v_undef();
    }
    if (mode >= 14087 && mode < 14088) { /* abort listener wrapper */
        Obj *h = mutil_ctx_data(fn);
        if (h) {
            if (value_to_bool(obj_get(h, "\001_active"))) {
                mutil_events_remove_abort_wrapper(vm, h);
                Value lv = obj_get(h, "\001_listener");
                if (value_is_callable_value(lv)) call_value(vm, lv, v_undef(), argc, argv);
            }
        }
        return v_undef();
    }
    if (mode >= 14088 && mode < 14089) { /* disposable dispose */
        Obj *h = mutil_ctx_data(fn);
        if (h) mutil_events_remove_abort_wrapper(vm, h);
        return v_undef();
    }
    if (mode >= 14089 && mode < 14090) return v_undef();
    if (mode >= 14090 && mode < 14091) { /* aborted listener */
        Obj *h = mutil_ctx_data(fn);
        if (h) {
            Value pv = obj_get(h, "\001_p");
            if (pv.t == V_OBJ && pv.u.o && !value_to_bool(obj_get(h, "\001_done"))) {
                obj_set(h, "\001_done", v_bool(1));
                promise_resolve_value(vm, pv.u.o, argc > 0 ? argv[0] : v_undef());
            }
        }
        return v_undef();
    }
    if (mode >= 14093 && mode < 14094) { /* EventEmitter.init */
        if (thisv.t == V_OBJ && thisv.u.o) modn_events_obj(vm, thisv, 1);
        return v_undef();
    }
    if (mode >= 14095 && mode < 14096) { /* captureRejections getter */
        Value v = env_get(vm->global, "\001_mutil_ee_capture");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_bool(0); }
        return v.t == V_BOOL ? v : v_bool(0);
    }
    if (mode >= 14096 && mode < 14097) { /* captureRejections setter */
        Value v = argc > 0 ? argv[0] : v_undef();
        if (v.t != V_BOOL) {
            char rb[128], msg[320];
            mutil_received_desc(rb, sizeof(rb), v);
            snprintf(msg, sizeof(msg), "The \"EventEmitter.captureRejections\" property must be of type boolean. Received %s", rb);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
        env_define(vm->global, "\001_mutil_ee_capture", v);
        return v_undef();
    }
    if (mode >= 14097 && mode < 14098) { /* defaultMaxListeners getter */
        Value v = env_get(vm->global, "\001_mutil_ee_default_max");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_num(10); }
        return v.t == V_NUM ? v : v_num(10);
    }
    if (mode >= 14098 && mode < 14099) { /* defaultMaxListeners setter */
        Value v = argc > 0 ? argv[0] : v_undef();
        if (v.t != V_NUM) {
            char rb[128], msg[320];
            mutil_received_desc(rb, sizeof(rb), v);
            snprintf(msg, sizeof(msg), "The \"defaultMaxListeners\" argument must be of type number. Received %s", rb);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
        double d = v.u.n;
        if (!isfinite(d) || d < 0) {
            char msg[220], num[64];
            if (isnan(d)) snprintf(num, sizeof(num), "NaN");
            else if (isinf(d)) snprintf(num, sizeof(num), d < 0 ? "-Infinity" : "Infinity");
            else snprintf(num, sizeof(num), "%.15g", d);
            snprintf(msg, sizeof(msg), "The value of \"defaultMaxListeners\" is out of range. It must be >= 0. Received %s", num);
            modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
            return v_undef();
        }
        env_define(vm->global, "\001_mutil_ee_default_max", v_num(d));
        return v_undef();
    }
    if (mode >= 14099 && mode < 14100) { /* lazy EventEmitterAsyncResource getter */
        Value v = env_get(vm->global, "\001_mutil_ee_async_resource");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
        return v;
    }
    return v_undef();
}

/* ---------------- module augmentation ---------------- */
static void mutil_make_mime_proto(VM *vm, Obj *proto, const char *kind) {
    if (!proto) return;
    Value ctor = modn_new_fn(kind, !strcmp(kind, "MIMEType") ? 14000 : 14001);
    obj_define_data(proto, "constructor", ctor, 1, 0, 1);
    if (!strcmp(kind, "MIMEType")) {
        obj_define_accessor(proto, "type", modn_new_fn("get type", 14010), modn_new_fn("set type", 14011));
        obj_define_accessor(proto, "subtype", modn_new_fn("get subtype", 14012), modn_new_fn("set subtype", 14013));
        obj_define_accessor(proto, "essence", modn_new_fn("get essence", 14014), v_undef());
        obj_define_accessor(proto, "params", modn_new_fn("get params", 14015), v_undef());
        const char *names[] = {"toString", "toJSON", NULL};
        double modes[] = {14016, 14017};
        for (int i = 0; names[i]; i++) obj_define_data(proto, names[i], modn_new_fn(names[i], modes[i]), 1, 0, 1);
    } else {
        static const struct { const char *n; double m; } meths[] = {
            {"delete", 14020}, {"get", 14021}, {"has", 14022}, {"set", 14023},
            {"entries", 14024}, {"keys", 14025}, {"values", 14026}, {"toString", 14027}, {"toJSON", 14028}, {NULL, 0}
        };
        for (int i = 0; meths[i].n; i++) obj_define_data(proto, meths[i].n, modn_new_fn(meths[i].n, meths[i].m), 1, 0, 1);
        Value ent = obj_get(proto, "entries");
        obj_define_data(proto, "Symbol.\037iterator", ent, 1, 0, 1);
        { Prop *ip = obj_find_prop(proto, "Symbol.\037iterator"); if (ip) ip->enumerable = 0; }
    }
}

static void mutil_augment_util(VM *vm, Obj *u) {
    Obj *mp = obj_new(OBJ_OBJECT); mp->proto = vm->object_proto;
    Obj *pp = obj_new(OBJ_OBJECT); pp->proto = vm->object_proto;
    mutil_make_mime_proto(vm, mp, "MIMEType");
    mutil_make_mime_proto(vm, pp, "MIMEParams");
    env_define(vm->global, "\001_mutil_mime_proto", v_obj(mp));
    env_define(vm->global, "\001_mutil_params_proto", v_obj(pp));
    /* pre-seed prototypes so constructors resolve them */
    env_define(vm->global, "\001_mutil_mime_ctor", modn_new_fn("MIMEType", 14000));
    env_define(vm->global, "\001_mutil_params_ctor", modn_new_fn("MIMEParams", 14001));
    {
        Value mc = env_get(vm->global, "\001_mutil_mime_ctor");
        Value pc = env_get(vm->global, "\001_mutil_params_ctor");
        if (mc.t == V_OBJ && mc.u.o) { obj_define_data(mc.u.o, "prototype", v_obj(mp), 0, 0, 0); obj_define_data(mp, "constructor", mc, 1, 0, 1); }
        if (pc.t == V_OBJ && pc.u.o) { obj_define_data(pc.u.o, "prototype", v_obj(pp), 0, 0, 0); obj_define_data(pp, "constructor", pc, 1, 0, 1); }
        obj_set(u, "MIMEType", mc);
        obj_set(u, "MIMEParams", pc);
    }
    modn_def(u, "diff", 14030);
    modn_def(u, "getSystemErrorMap", 14040);
    modn_def(u, "getSystemErrorName", 14041);
    modn_def(u, "getSystemErrorMessage", 14042);
    modn_def(u, "_errnoException", 14043);
    modn_def(u, "_exceptionWithHostPort", 14044);
    modn_def(u, "_extend", 14045);
    modn_def(u, "toUSVString", 14046);
    modn_def(u, "getCallSites", 14047);
    modn_def(u, "getCallSite", 14047);
    modn_def(u, "transferableAbortSignal", 14048);
    modn_def(u, "transferableAbortController", 14049);
    modn_def(u, "aborted", 14050);
    modn_def(u, "log", 14051);
    modn_def(u, "debug", 13111);
    modn_def(u, "setTraceSigInt", 14089);
    modn_def(u, "setTraceSigInt", 14089);
}

static void mutil_fn_meta(Obj *f, const char *name, int len) {
    if (!f) return;
    if (name && (!f->name || strcmp(f->name, name))) { free(f->name); f->name = xstrdup(name); }
    Prop *lp = obj_find_prop(f, "length");
    if (lp) { lp->val = v_num(len); lp->writable = 0; lp->enumerable = 0; lp->configurable = 1; lp->accessor = 0; }
    else obj_define_data(f, "length", v_num(len), 0, 0, 1);
    Prop *np = obj_find_prop(f, "name");
    if (np) { np->val = v_str(f->name ? f->name : ""); np->writable = 0; np->enumerable = 0; np->configurable = 1; np->accessor = 0; }
    else obj_define_data(f, "name", v_str(f->name ? f->name : ""), 0, 0, 1);
}
static void mutil_reorder_props(Obj *o, const char *const *order) {
    if (!o) return;
    Prop *remain = o->props; o->props = NULL; Prop *tail = NULL;
    for (int i = 0; order && order[i]; i++) {
        Prop **pp = &remain;
        while (*pp && strcmp((*pp)->key, order[i])) pp = &(*pp)->next;
        if (!*pp) continue;
        Prop *p = *pp; *pp = p->next; p->next = NULL;
        if (tail) tail->next = p; else o->props = p;
        tail = p;
    }
    if (remain) { if (tail) tail->next = remain; else o->props = remain; }
}
static void mutil_make_ev_acc(VM *vm, Obj *ev, const char *key, double gm, double sm, int config) {
    Value g = modn_new_fn("get", gm), st = modn_new_fn("set", sm);
    if (g.t == V_OBJ && g.u.o) mutil_fn_meta(g.u.o, "get", 0);
    if (st.t == V_OBJ && st.u.o) mutil_fn_meta(st.u.o, "set", 1);
    obj_define_accessor(ev, key, g, st);
    Prop *p = obj_find_prop(ev, key);
    if (p) { p->enumerable = 1; p->configurable = config; }
}
static void mutil_finalize_events(VM *vm, Obj *ev, Obj *ep) {
    (void)vm;
    static const struct { const char *k, *n; int l; } smeta[] = {
        {"once", "once", 2}, {"on", "on", 2}, {"getEventListeners", "getEventListeners", 2},
        {"getMaxListeners", "getMaxListeners", 1}, {"setMaxListeners", "", 0},
        {"addAbortListener", "addAbortListener", 2}, {"init", "", 1}, {"listenerCount", "", 2}, {NULL, NULL, 0}
    };
    for (int i = 0; smeta[i].k; i++) {
        Value v = get_property(vm, v_obj(ev), smeta[i].k);
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } break; }
        if (v.t == V_OBJ && v.u.o) mutil_fn_meta(v.u.o, smeta[i].n, smeta[i].l);
    }
    if (ep) {
        static const struct { const char *k, *n; int l; } pmeta[] = {
            {"setMaxListeners", "setMaxListeners", 1}, {"getMaxListeners", "getMaxListeners", 0}, {"emit", "emit", 1},
            {"addListener", "addListener", 2}, {"on", "addListener", 2}, {"prependListener", "prependListener", 2},
            {"once", "once", 2}, {"prependOnceListener", "prependOnceListener", 2}, {"removeListener", "removeListener", 2},
            {"off", "removeListener", 2}, {"removeAllListeners", "removeAllListeners", 1}, {"listeners", "listeners", 1},
            {"rawListeners", "rawListeners", 1}, {"listenerCount", "listenerCount", 2}, {"eventNames", "eventNames", 0},
            {"hasListeners", "hasListeners", 1}, {NULL, NULL, 0}
        };
        for (int i = 0; pmeta[i].k; i++) {
            Value v = get_property(vm, v_obj(ep), pmeta[i].k);
            if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } break; }
            if (v.t == V_OBJ && v.u.o) mutil_fn_meta(v.u.o, pmeta[i].n, pmeta[i].l);
        }
        obj_define_data(ep, "_events", v_undef(), 1, 1, 1);
        obj_define_data(ep, "_eventsCount", v_num(0), 1, 1, 1);
        obj_define_data(ep, "_maxListeners", v_undef(), 1, 1, 1);
        static const char *const ep_order[] = {"constructor", "_events", "_eventsCount", "_maxListeners", "setMaxListeners",
            "getMaxListeners", "emit", "addListener", "on", "prependListener", "once", "prependOnceListener", "removeListener",
            "off", "removeAllListeners", "listeners", "rawListeners", "listenerCount", "eventNames", "hasListeners", NULL};
        mutil_reorder_props(ep, ep_order);
    }
    {
        Prop *pp = obj_find_prop(ev, "prototype");
        if (pp) { pp->writable = 1; pp->enumerable = 0; pp->configurable = 0; pp->accessor = 0; }
    }
    static const char *const ev_order[] = {"length", "name", "prototype", "addAbortListener", "once", "on",
        "getEventListeners", "getMaxListeners", "EventEmitter", "usingDomains", "captureRejectionSymbol",
        "captureRejections", "EventEmitterAsyncResource", "errorMonitor", "defaultMaxListeners",
        "kMaxEventTargetListeners", "kMaxEventTargetListenersWarned", "setMaxListeners", "init", "listenerCount", NULL};
    mutil_reorder_props(ev, ev_order);
}
static void mutil_augment_events(VM *vm, Obj *ev) {
    modn_def(ev, "once", 14060);
    modn_def(ev, "on", 14061);
    modn_def(ev, "getEventListeners", 14062);
    modn_def(ev, "listenerCount", 14063);
    modn_def(ev, "getMaxListeners", 14064);
    modn_def(ev, "setMaxListeners", 14065);
    modn_def(ev, "addAbortListener", 14066);
    modn_def(ev, "init", 14093);
    obj_define_data(ev, "usingDomains", v_bool(0), 1, 1, 1);
    {
        Value ex = env_get(vm->global, "\001_mutil_ee_default_max");
        if (!(ex.t == V_NUM)) env_define(vm->global, "\001_mutil_ee_default_max", v_num(10));
        ex = env_get(vm->global, "\001_mutil_ee_capture");
        if (!(ex.t == V_BOOL)) env_define(vm->global, "\001_mutil_ee_capture", v_bool(0));
    }
    /* errorMonitor must be a described Symbol("events.errorMonitor") */
    {
        Value symctor = env_get(vm->global, "Symbol");
        Value sym = v_undef();
        if (symctor.t == V_OBJ && value_is_callable_value(symctor)) {
            Value a1[1] = { v_str("events.errorMonitor") };
            sym = call_value(vm, symctor, v_undef(), 1, a1);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sym = v_undef(); }
        }
        if (sym.t != V_UNDEF) obj_set(ev, "errorMonitor", sym);
    }
    {
        Value symctor = env_get(vm->global, "Symbol");
        Value sym = v_undef();
        if (symctor.t == V_OBJ && symctor.u.o) {
            Value sfor = get_property(vm, symctor, "for");
            if (!vm_stopped(vm) && value_is_callable_value(sfor)) {
                Value a1[1] = { v_str("nodejs.rejection") };
                sym = call_value(vm, sfor, symctor, 1, a1);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sym = v_undef(); }
            }
        }
        if (sym.t == V_UNDEF) { Obj *so = obj_new(OBJ_SYMBOL); so->name = xstrdup("Symbol(nodejs.rejection)"); sym = v_obj(so); }
        obj_set(ev, "captureRejectionSymbol", sym);
    }
    {
        Value ep = get_property(vm, v_obj(ev), "prototype");
        Obj *epo = (ep.t == V_OBJ && ep.u.o) ? ep.u.o : NULL;
        if (epo) env_define(vm->global, "\001_mutil_ee_proto", ep);
        mutil_make_ev_acc(vm, ev, "captureRejections", 14095, 14096, 0);
        mutil_make_ev_acc(vm, ev, "defaultMaxListeners", 14097, 14098, 0);
        Value er = modn_new_fn("EventEmitterAsyncResource", 14070);
        if (er.t == V_OBJ && er.u.o) {
            mutil_fn_meta(er.u.o, "EventEmitterAsyncResource", 0);
            if (epo) obj_define_data(er.u.o, "prototype", v_obj(epo), 0, 0, 0);
        }
        env_define(vm->global, "\001_mutil_ee_async_resource", er);
        Value lg = modn_new_fn("lazyEventEmitterAsyncResource", 14099);
        if (lg.t == V_OBJ && lg.u.o) mutil_fn_meta(lg.u.o, "lazyEventEmitterAsyncResource", 0);
        obj_define_accessor(ev, "EventEmitterAsyncResource", lg, v_undef());
        Prop *ap = obj_find_prop(ev, "EventEmitterAsyncResource");
        if (ap) { ap->enumerable = 1; ap->configurable = 1; }
        mutil_finalize_events(vm, ev, epo);
    }
}
