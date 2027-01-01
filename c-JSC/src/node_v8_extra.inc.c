/* c-JSC node:v8 value serializer / deserializer and Serializer/Deserializer
 * classes. Pure C99; binary structured-clone wire format (CJSC v1). */
static Value mv8x_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mv8x_serialize_value(VM *vm, Value v, int *ok);
static Value mv8x_deserialize_bytes(VM *vm, const unsigned char *p, int n, int *ok);

#define V8X_UNDEF 0
#define V8X_NULL 1
#define V8X_FALSE 2
#define V8X_TRUE 3
#define V8X_NUM 4
#define V8X_STR 5
#define V8X_BIGINT 6
#define V8X_ARRAY 7
#define V8X_OBJECT 8
#define V8X_DATE 9
#define V8X_REGEXP 10
#define V8X_MAP 11
#define V8X_SET 12
#define V8X_ERROR 13
#define V8X_AB 14
#define V8X_TA 15
#define V8X_DV 16
#define V8X_BOXED 17
#define V8X_BACKREF 18
#define V8X_HOLE 19
#define V8X_SAB 20
#define V8X_DOMEX 21

typedef struct {
    Buf b;
    Obj **seen;
    int seen_n, seen_cap;
    int err;
} V8XW;

typedef struct {
    const unsigned char *p;
    int n, pos;
    Value *seen;
    int seen_n, seen_cap;
    int err;
} V8XR;

static void v8x_wu8(V8XW *w, unsigned v) { buf_putc(&w->b, (char)(v & 0xff)); }
static void v8x_wu32(V8XW *w, uint32_t v) {
    buf_putc(&w->b, (char)(v & 0xff)); buf_putc(&w->b, (char)((v >> 8) & 0xff));
    buf_putc(&w->b, (char)((v >> 16) & 0xff)); buf_putc(&w->b, (char)((v >> 24) & 0xff));
}
static void v8x_wu64(V8XW *w, uint64_t v) {
    for (int i = 0; i < 8; i++) buf_putc(&w->b, (char)((v >> (8 * i)) & 0xff));
}
static void v8x_wf64(V8XW *w, double d) {
    uint64_t u = 0; memcpy(&u, &d, 8); v8x_wu64(w, u);
}
static void v8x_wstr(V8XW *w, const char *s) {
    if (!s) s = "";
    size_t n = strlen(s);
    if (n > 0x7fffffffu) n = 0x7fffffffu;
    v8x_wu32(w, (uint32_t)n);
    if (n) buf_append_n(&w->b, s, n);
}

static int v8x_wseen(V8XW *w, Obj *o) {
    for (int i = 0; i < w->seen_n; i++) if (w->seen[i] == o) return i;
    return -1;
}
static int v8x_wseen_add(V8XW *w, Obj *o) {
    if (w->seen_n >= w->seen_cap) {
        int nc = w->seen_cap ? w->seen_cap * 2 : 64;
        w->seen = xrealloc(w->seen, (size_t)nc * sizeof(Obj *));
        w->seen_cap = nc;
    }
    w->seen[w->seen_n] = o;
    return w->seen_n++;
}
static void v8x_wfail(VM *vm, V8XW *w, const char *name, const char *msg) {
    if (w->err || vm_stopped(vm)) return;
    w->err = 1;
    vm_throw_named(vm, name, msg);
}
static char *v8x_repr_value(VM *vm, Value v) {
    Value sv = value_to_string(vm, v);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return xstrdup("Object"); }
    char *s = value_to_cstring(vm, sv);
    return s ? s : xstrdup("Object");
}
static void v8x_wvalue(VM *vm, V8XW *w, Value v, int depth) {
    if (w->err || vm_stopped(vm)) return;
    if (depth > 256) { v8x_wfail(vm, w, "RangeError", "Maximum call stack size exceeded"); return; }
    if (v.t == V_UNDEF) { v8x_wu8(w, V8X_UNDEF); return; }
    if (v.t == V_NULL) { v8x_wu8(w, V8X_NULL); return; }
    if (v.t == V_BOOL) { v8x_wu8(w, v.u.b ? V8X_TRUE : V8X_FALSE); return; }
    if (v.t == V_NUM) { v8x_wu8(w, V8X_NUM); v8x_wf64(w, v.u.n); return; }
    if (v.t == V_STR) { v8x_wu8(w, V8X_STR); v8x_wstr(w, v.u.s ? v.u.s : ""); return; }
    if (v.t != V_OBJ || !v.u.o) { v8x_wfail(vm, w, "Error", "Object could not be cloned."); return; }
    Obj *o = v.u.o;
    int si = v8x_wseen(w, o);
    if (si >= 0) { v8x_wu8(w, V8X_BACKREF); v8x_wu32(w, (uint32_t)si); return; }
    if (value_is_callable_value(v)) {
        char *r = v8x_repr_value(vm, v);
        char msg[300]; snprintf(msg, sizeof(msg), "%s could not be cloned.", r); free(r);
        v8x_wfail(vm, w, "Error", msg); return;
    }
    if (o->type == OBJ_SYMBOL) {
        Value dv = get_property(vm, v, "description");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); dv = v_undef(); }
        char *ds = (dv.t == V_STR && dv.u.s) ? xstrdup(dv.u.s) : xstrdup("");
        char msg[300]; snprintf(msg, sizeof(msg), "Symbol(%s) could not be cloned.", ds); free(ds);
        v8x_wfail(vm, w, "Error", msg); return;
    }
    if (big_is(v)) {
        v8x_wseen_add(w, o);
        Value bs = obj_get(o, "__bigint");
        v8x_wu8(w, V8X_BIGINT);
        v8x_wstr(w, bs.t == V_STR && bs.u.s ? bs.u.s : "0");
        return;
    }
    if (o->is_arraybuffer) {
        if (o->ab_detached) { v8x_wfail(vm, w, "Error", "Cannot clone a detached ArrayBuffer"); return; }
        v8x_wseen_add(w, o);
        Obj *srcb = ta_buffer_bytes(o);
        int len = srcb ? srcb->len : 0;
        if (o->is_sharedarraybuffer) {
            v8x_wu8(w, V8X_SAB);
            v8x_wu8(w, (unsigned)(o->sab_growable ? 1 : 0));
            v8x_wu32(w, (uint32_t)o->ab_max_length);
        } else {
            v8x_wu8(w, V8X_AB);
            v8x_wu8(w, (unsigned)(o->ab_resizable ? 1 : 0));
            v8x_wu32(w, (uint32_t)o->ab_max_length);
        }
        v8x_wu32(w, (uint32_t)len);
        if (srcb) for (int i = 0; i < len; i++) v8x_wu8(w, (unsigned)(srcb->items[i].t == V_NUM ? (int)srcb->items[i].u.n : 0));
        return;
    }
    if (o->ta_kind > 0) {
        if (!o->ta_buffer) { v8x_wfail(vm, w, "Error", "TypedArray has no buffer"); return; }
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_TA);
        v8x_wu8(w, (unsigned)o->ta_kind);
        v8x_wu8(w, (unsigned)(o->ta_auto_length ? 1 : 0));
        v8x_wu32(w, (uint32_t)o->ta_offset);
        v8x_wu32(w, (uint32_t)(o->ta_fixed_length > 0 ? o->ta_fixed_length : o->ta_length));
        v8x_wvalue(vm, w, v_obj(o->ta_buffer), depth + 1);
        return;
    }
    if (o->is_dataview) {
        if (!o->dv_buffer) { v8x_wfail(vm, w, "Error", "DataView has no buffer"); return; }
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_DV);
        v8x_wu32(w, (uint32_t)o->dv_offset);
        v8x_wu32(w, (uint32_t)(o->dv_fixed_length > 0 ? o->dv_fixed_length : o->dv_length));
        v8x_wvalue(vm, w, v_obj(o->dv_buffer), depth + 1);
        return;
    }
    if (o->is_weak || o->is_weakref || o->is_finreg || o->type == OBJ_PROMISE || o->type == OBJ_PROXY ||
        o->is_url || o->is_usp || o->is_headers || o->is_formdata || o->is_rs || o->is_rs_ctl) {
        const char *cls = "Object";
        if (o->is_weak) cls = o->type == OBJ_MAP ? "WeakMap" : "WeakSet";
        else if (o->is_weakref) cls = "WeakRef";
        else if (o->is_finreg) cls = "FinalizationRegistry";
        else if (o->type == OBJ_PROMISE) cls = "Promise";
        else if (o->type == OBJ_PROXY) cls = "Proxy";
        char msg[128]; snprintf(msg, sizeof(msg), "#<%s> could not be cloned.", cls);
        v8x_wfail(vm, w, "Error", msg); return;
    }
    if (o->type == OBJ_ARRAY) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_ARRAY);
        v8x_wu32(w, (uint32_t)o->len);
        for (int i = 0; i < o->len && !w->err && !vm_stopped(vm); i++) {
            Prop *ap = array_index_prop(o, (unsigned)i);
            if (!ap && o->present && !o->present[i]) { v8x_wu8(w, V8X_HOLE); continue; }
            Value iv;
            if (ap) {
                if (ap->accessor) { iv = get_property(vm, v, ap->key ? ap->key : ""); if (vm_stopped(vm)) return; }
                else iv = ap->val;
            } else iv = o->items[i];
            v8x_wvalue(vm, w, iv, depth + 1);
        }
        return;
    }
    if (o->type == OBJ_MAP) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_MAP);
        v8x_wu32(w, (uint32_t)o->entry_count);
        for (int i = 0; i < o->entry_count && !w->err && !vm_stopped(vm); i++) {
            v8x_wvalue(vm, w, o->keys[i], depth + 1);
            v8x_wvalue(vm, w, o->vals[i], depth + 1);
        }
        return;
    }
    if (o->type == OBJ_SET) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_SET);
        v8x_wu32(w, (uint32_t)o->entry_count);
        for (int i = 0; i < o->entry_count && !w->err && !vm_stopped(vm); i++)
            v8x_wvalue(vm, w, o->keys[i], depth + 1);
        return;
    }
    if (o->type == OBJ_DATE) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_DATE); v8x_wf64(w, o->date_ms);
        return;
    }
    if (o->type == OBJ_REGEXP) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_REGEXP);
        v8x_wstr(w, o->regex_pattern ? o->regex_pattern : "");
        v8x_wstr(w, o->regex_flags ? o->regex_flags : "");
        return;
    }
    if (o->is_domexception) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_DOMEX);
        Value nv = obj_get(o, "__de_name"), mv = obj_get(o, "__de_message");
        v8x_wstr(w, nv.t == V_STR && nv.u.s ? nv.u.s : "Error");
        v8x_wstr(w, mv.t == V_STR && mv.u.s ? mv.u.s : "");
        return;
    }
    if (o->type == OBJ_ERROR) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_ERROR);
        Value nv = get_property(vm, v, "name");
        if (vm_stopped(vm)) return;
        v8x_wstr(w, nv.t == V_STR && nv.u.s ? nv.u.s : "Error");
        int has_msg = obj_has(o, "message");
        Value mv = has_msg ? get_property(vm, v, "message") : v_undef();
        if (vm_stopped(vm)) return;
        char *ms = has_msg ? value_to_ecma_string(vm, mv) : xstrdup("");
        if (vm_stopped(vm)) { free(ms); return; }
        v8x_wstr(w, ms ? ms : ""); free(ms);
        Value sv = get_property(vm, v, "stack");
        if (vm_stopped(vm)) return;
        v8x_wu8(w, sv.t == V_STR ? 1 : 0);
        if (sv.t == V_STR) v8x_wstr(w, sv.u.s ? sv.u.s : "");
        int has_cause = obj_has(o, "cause");
        v8x_wu8(w, has_cause ? 1 : 0);
        if (has_cause) {
            Value cv = get_property(vm, v, "cause");
            if (vm_stopped(vm)) return;
            v8x_wvalue(vm, w, cv, depth + 1);
        }
        return;
    }
    if (o->type == OBJ_OBJECT && obj_has_boxed_prim(o)) {
        Value pv = obj_get_boxed_prim(o);
        if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_SYMBOL) {
            v8x_wfail(vm, w, "Error", "Symbol could not be cloned."); return;
        }
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_BOXED);
        v8x_wvalue(vm, w, pv, depth + 1);
        return;
    }
    if (o->type == OBJ_OBJECT) {
        v8x_wseen_add(w, o);
        v8x_wu8(w, V8X_OBJECT);
        int cnt = 0;
        for (Prop *pr = o->props; pr; pr = pr->next)
            if (pr->enumerable && pr->key && !is_symbol_key(pr->key)) cnt++;
        v8x_wu32(w, (uint32_t)cnt);
        for (Prop *pr = o->props; pr && !w->err && !vm_stopped(vm); pr = pr->next) {
            if (!pr->enumerable || !pr->key || is_symbol_key(pr->key)) continue;
            v8x_wstr(w, pr->key);
            Value pv;
            if (pr->accessor) { pv = get_property(vm, v, pr->key); if (vm_stopped(vm)) return; }
            else pv = pr->val;
            v8x_wvalue(vm, w, pv, depth + 1);
        }
        return;
    }
    v8x_wfail(vm, w, "Error", "Object could not be cloned.");
}

static int v8x_ru8(V8XR *r, unsigned *out) {
    if (r->err || r->pos + 1 > r->n) { r->err = 1; return 0; }
    *out = r->p[r->pos++]; return 1;
}
static int v8x_ru32(V8XR *r, uint32_t *out) {
    if (r->err || r->pos + 4 > r->n) { r->err = 1; return 0; }
    const unsigned char *p = r->p + r->pos; r->pos += 4;
    *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return 1;
}
static int v8x_ru64(V8XR *r, uint64_t *out) {
    if (r->err || r->pos + 8 > r->n) { r->err = 1; return 0; }
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v |= ((uint64_t)r->p[r->pos + i]) << (8 * i);
    r->pos += 8; *out = v; return 1;
}
static int v8x_rf64(V8XR *r, double *out) {
    uint64_t u = 0; if (!v8x_ru64(r, &u)) return 0;
    memcpy(out, &u, 8); return 1;
}
static char *v8x_rstr(VM *vm, V8XR *r) {
    uint32_t n = 0; if (!v8x_ru32(r, &n) || n > 100000000u || r->pos + (int)n > r->n) { r->err = 1; return NULL; }
    char *s = xstrndup((const char *)r->p + r->pos, (int)n);
    r->pos += (int)n; (void)vm; return s;
}
static int v8x_rseen_reserve(V8XR *r) {
    if (r->seen_n >= r->seen_cap) {
        int nc = r->seen_cap ? r->seen_cap * 2 : 64;
        r->seen = xrealloc(r->seen, (size_t)nc * sizeof(Value));
        r->seen_cap = nc;
    }
    int idx = r->seen_n++;
    r->seen[idx] = v_undef();
    return idx;
}
static void v8x_rseen_set(VM *vm, V8XR *r, int idx, Value v) {
    r->seen[idx] = v;
    gc_push_handle(v);
}
static void v8x_rerror(VM *vm, V8XR *r) {
    if (r->err) vm_throw_named(vm, "Error", "Unable to deserialize cloned data.");
}

static Value v8x_rvalue(VM *vm, V8XR *r, int depth) {
    if (r->err || vm_stopped(vm)) return v_undef();
    if (depth > 256) { r->err = 1; return v_undef(); }
    unsigned tag = 0; if (!v8x_ru8(r, &tag)) { v8x_rerror(vm, r); return v_undef(); }
    switch (tag) {
        case V8X_UNDEF: return v_undef();
        case V8X_NULL: return v_null();
        case V8X_FALSE: return v_bool(0);
        case V8X_TRUE: return v_bool(1);
        case V8X_NUM: {
            double d = 0; if (!v8x_rf64(r, &d)) { v8x_rerror(vm, r); return v_undef(); }
            return v_num(d);
        }
        case V8X_STR: {
            char *s = v8x_rstr(vm, r); if (!s) { v8x_rerror(vm, r); return v_undef(); }
            return v_str_take(s);
        }
        case V8X_BIGINT: {
            char *s = v8x_rstr(vm, r); if (!s) { v8x_rerror(vm, r); return v_undef(); }
            int idx = v8x_rseen_reserve(r);
            Value bv = bigint_from_cstr(vm, s, NULL); free(s);
            if (vm_stopped(vm)) { r->err = 1; return v_undef(); }
            v8x_rseen_set(vm, r, idx, bv);
            return bv;
        }
        case V8X_BACKREF: {
            uint32_t idx = 0; if (!v8x_ru32(r, &idx) || (int)idx >= r->seen_n) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            return r->seen[idx];
        }
        case V8X_HOLE: return v_undef();
        case V8X_ARRAY: {
            uint32_t len = 0; if (!v8x_ru32(r, &len) || len > 50000000u) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(a));
            for (uint32_t i = 0; i < len; i++) {
                if (r->err || vm_stopped(vm)) return v_undef();
                if (r->pos < r->n && r->p[r->pos] == V8X_HOLE) { r->pos++; array_push_hole_raw(a); continue; }
                Value it = v8x_rvalue(vm, r, depth + 1);
                if (r->err || vm_stopped(vm)) return v_undef();
                array_push_raw(a, it);
            }
            return v_obj(a);
        }
        case V8X_OBJECT: {
            uint32_t cnt = 0; if (!v8x_ru32(r, &cnt) || cnt > 50000000u) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(o));
            for (uint32_t i = 0; i < cnt; i++) {
                char *k = v8x_rstr(vm, r); if (!k) { v8x_rerror(vm, r); return v_undef(); }
                Value val = v8x_rvalue(vm, r, depth + 1);
                if (r->err || vm_stopped(vm)) { free(k); return v_undef(); }
                obj_set(o, k, val); free(k);
            }
            return v_obj(o);
        }
        case V8X_MAP: {
            uint32_t cnt = 0; if (!v8x_ru32(r, &cnt) || cnt > 20000000u) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            Obj *m = obj_new(OBJ_MAP); m->proto = vm->map_proto;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(m));
            for (uint32_t i = 0; i < cnt; i++) {
                Value k = v8x_rvalue(vm, r, depth + 1);
                Value val = v8x_rvalue(vm, r, depth + 1);
                if (r->err || vm_stopped(vm)) return v_undef();
                map_entry_push(m, k, val);
            }
            return v_obj(m);
        }
        case V8X_SET: {
            uint32_t cnt = 0; if (!v8x_ru32(r, &cnt) || cnt > 20000000u) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            Obj *st = obj_new(OBJ_SET); st->proto = vm->set_proto;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(st));
            for (uint32_t i = 0; i < cnt; i++) {
                Value k = v8x_rvalue(vm, r, depth + 1);
                if (r->err || vm_stopped(vm)) return v_undef();
                map_entry_push(st, k, v_undef());
            }
            return v_obj(st);
        }
        case V8X_DATE: {
            double ms = 0; if (!v8x_rf64(r, &ms)) { v8x_rerror(vm, r); return v_undef(); }
            Value dv = make_date(vm, ms);
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, dv);
            return dv;
        }
        case V8X_REGEXP: {
            char *pat = v8x_rstr(vm, r); if (!pat) { v8x_rerror(vm, r); return v_undef(); }
            char *fl = v8x_rstr(vm, r); if (!fl) { free(pat); v8x_rerror(vm, r); return v_undef(); }
            Obj *ro = make_regexp(vm, pat, fl); free(pat); free(fl);
            if (vm_stopped(vm)) { r->err = 1; return v_undef(); }
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(ro));
            return v_obj(ro);
        }
        case V8X_DOMEX: {
            char *nm = v8x_rstr(vm, r); if (!nm) { v8x_rerror(vm, r); return v_undef(); }
            char *mg = v8x_rstr(vm, r); if (!mg) { free(nm); v8x_rerror(vm, r); return v_undef(); }
            Obj *n = dom_exception_alloc(vm, mg, nm); free(nm); free(mg);
            if (vm->dom_exception_proto) n->proto = vm->dom_exception_proto;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(n));
            return v_obj(n);
        }
        case V8X_ERROR: {
            char *nm = v8x_rstr(vm, r); if (!nm) { v8x_rerror(vm, r); return v_undef(); }
            char *msg = v8x_rstr(vm, r); if (!msg) { free(nm); v8x_rerror(vm, r); return v_undef(); }
            unsigned hs = 0, hc = 0;
            if (!v8x_ru8(r, &hs)) { free(nm); free(msg); v8x_rerror(vm, r); return v_undef(); }
            char *stk = NULL;
            if (hs) { stk = v8x_rstr(vm, r); if (!stk) { free(nm); free(msg); v8x_rerror(vm, r); return v_undef(); } }
            if (!v8x_ru8(r, &hc)) { free(nm); free(msg); free(stk); v8x_rerror(vm, r); return v_undef(); }
            Obj *n = obj_new(OBJ_ERROR); n->proto = vm->object_proto;
            static const char *const std_errors[] = {"Error", "EvalError", "RangeError", "ReferenceError", "SyntaxError", "TypeError", "URIError", NULL};
            const char *pname = "Error";
            for (int ei = 0; std_errors[ei]; ei++) if (!strcmp(nm, std_errors[ei])) { pname = std_errors[ei]; break; }
            int pslot = xc_error_slot_from_name(pname);
            Obj *pp = xc_error_intrinsic_proto(vm, pslot);
            if (pp) n->proto = pp;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(n));
            obj_define_data(n, "name", v_str(nm), 1, 0, 1);
            obj_define_data(n, "message", v_str(msg), 1, 0, 1);
            if (stk) obj_define_data(n, "stack", v_str_take(stk), 1, 0, 1);
            free(nm); free(msg);
            if (hc) {
                Value cv = v8x_rvalue(vm, r, depth + 1);
                if (r->err || vm_stopped(vm)) return v_undef();
                obj_define_data(n, "cause", cv, 1, 0, 1);
            }
            return v_obj(n);
        }
        case V8X_BOXED: {
            Value pv = v8x_rvalue(vm, r, depth + 1);
            if (r->err || vm_stopped(vm)) return v_undef();
            Obj *n = obj_new(OBJ_OBJECT); n->proto = vm->object_proto;
            if (pv.t == V_STR) n->proto = vm->string_proto;
            else if (pv.t == V_NUM) n->proto = vm->number_proto;
            else if (pv.t == V_BOOL) n->proto = vm->boolean_proto ? vm->boolean_proto : vm->object_proto;
            else if (pv.t == V_OBJ && pv.u.o && big_is(pv)) n->proto = vm->bigint_proto ? vm->bigint_proto : vm->object_proto;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, v_obj(n));
            obj_set_boxed_prim(n, pv);
            return v_obj(n);
        }
        case V8X_AB:
        case V8X_SAB: {
            unsigned flags = 0, flen = 0; uint32_t len = 0, maxlen = 0;
            if (!v8x_ru8(r, &flags)) { v8x_rerror(vm, r); return v_undef(); }
            if (!v8x_ru32(r, &maxlen)) { v8x_rerror(vm, r); return v_undef(); }
            if (!v8x_ru32(r, &len) || len > 1000000000u || r->pos + (int)len > r->n) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            Value nv;
            if (tag == V8X_SAB) nv = sab_new_buf(vm, (int)maxlen, (int)maxlen, flags ? 1 : 0);
            else nv = ab_new(vm, (int)maxlen);
            if (nv.t != V_OBJ || !nv.u.o) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            Obj *nb = nv.u.o;
            if (tag != V8X_SAB) {
                if (flags) { nb->ab_resizable = 1; nb->ab_max_length = (int)maxlen; }
                else { nb->ab_resizable = 0; nb->ab_max_length = (int)len; }
            }
            Obj *dst = ta_buffer_bytes(nb);
            int dl = dst ? dst->len : 0;
            if (dst && dl > (int)len) {
                /* resizable buffer view length limited to serialized len */
                for (int i = 0; i < dl; i++) dst->items[i] = v_num(0);
            }
            for (uint32_t i = 0; i < len; i++) {
                unsigned b = 0; v8x_ru8(r, &b);
                if (i < (uint32_t)dl) dst->items[i] = v_num((double)b);
            }
            (void)flen;
            int idx = v8x_rseen_reserve(r); v8x_rseen_set(vm, r, idx, nv);
            return nv;
        }
        case V8X_TA: {
            unsigned kind = 0, flags = 0; uint32_t off = 0, flen = 0;
            if (!v8x_ru8(r, &kind) || !v8x_ru8(r, &flags) || !v8x_ru32(r, &off) || !v8x_ru32(r, &flen)) { v8x_rerror(vm, r); return v_undef(); }
            int idx = v8x_rseen_reserve(r);
            Value bv = v8x_rvalue(vm, r, depth + 1);
            if (r->err || vm_stopped(vm)) return v_undef();
            if (bv.t != V_OBJ || !bv.u.o || !bv.u.o->is_arraybuffer) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            Obj *nb = bv.u.o;
            int es = ta_elem_size(ta_id_of_kind((int)kind)); if (es <= 0) es = 1;
            int blen = ab_bytes_len(nb, NULL);
            int len;
            if (flags & 1) len = ((int)off <= blen) ? (blen - (int)off) / es : 0;
            else len = ((int)off <= blen && (long)off + (long)flen * es <= blen) ? (int)flen : 0;
            Obj *na = ta_new_view(vm, (int)kind, nb, (int)off, len);
            na->ta_auto_length = (flags & 1) ? 1 : 0;
            na->ta_fixed_length = (flags & 1) ? (int)flen : ((int)flen > 0 ? (int)flen : len);
            v8x_rseen_set(vm, r, idx, v_obj(na));
            return v_obj(na);
        }
        case V8X_DV: {
            uint32_t off = 0, flen = 0;
            if (!v8x_ru32(r, &off) || !v8x_ru32(r, &flen)) { v8x_rerror(vm, r); return v_undef(); }
            int idx = v8x_rseen_reserve(r);
            Value bv = v8x_rvalue(vm, r, depth + 1);
            if (r->err || vm_stopped(vm)) return v_undef();
            if (bv.t != V_OBJ || !bv.u.o || !bv.u.o->is_arraybuffer) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            int blen = ab_bytes_len(bv.u.o, NULL);
            if ((int)off > blen) off = 0;
            int len = ((int)off <= blen && (long)off + flen <= (long)blen) ? (int)flen : 0;
            Value args[3] = { bv, v_num((double)off), v_num((double)len) };
            Value rv = dataview_new(vm, 3, args);
            if (rv.t != V_OBJ || !rv.u.o) { r->err = 1; v8x_rerror(vm, r); return v_undef(); }
            rv.u.o->dv_fixed_length = (int)flen;
            v8x_rseen_set(vm, r, idx, rv);
            return rv;
        }
        default:
            r->err = 1; v8x_rerror(vm, r); return v_undef();
    }
}

static Value mv8x_serialize_buf(VM *vm, Value v, int *ok) {
    int hmark = gc_handle_count;
    V8XW w; memset(&w, 0, sizeof(w)); buf_init(&w.b);
    static const unsigned char hdr[5] = { 'C', 'J', 'S', 'C', 1 };
    buf_append_n(&w.b, (const char *)hdr, 5);
    v8x_wvalue(vm, &w, v, 0);
    if (w.err || vm_stopped(vm) || w.b.len > 0x7fffffffu) {
        if (!w.err && !vm_stopped(vm)) vm_throw_named(vm, "Error", "Object could not be cloned.");
        *ok = 0; free(w.b.data); free(w.seen); gc_pop_handles(hmark); return v_undef();
    }
    Value out = modb_alloc_raw(vm, (int)w.b.len);
    if (out.t == V_OBJ && out.u.o) for (size_t i = 0; i < w.b.len; i++) modb_byte_set(out.u.o, (int)i, (unsigned char)w.b.data[i]);
    free(w.b.data); free(w.seen); gc_pop_handles(hmark);
    *ok = 1; return out;
}
static Value mv8x_serialize_value(VM *vm, Value v, int *ok) {
    return mv8x_serialize_buf(vm, v, ok);
}
static Value mv8x_parse_bytes(VM *vm, const unsigned char *p, int n, int *ok) {
    int hmark = gc_handle_count;
    static const unsigned char hdr[5] = { 'C', 'J', 'S', 'C', 1 };
    if (n < 5 || memcmp(p, hdr, 5) != 0) {
        *ok = 0; vm_throw_named(vm, "Error", "Unable to deserialize cloned data."); gc_pop_handles(hmark); return v_undef();
    }
    V8XR r; memset(&r, 0, sizeof(r)); r.p = p; r.n = n; r.pos = 5;
    Value out = v8x_rvalue(vm, &r, 0);
    int good = !r.err && !vm_stopped(vm);
    if (!good && !vm_stopped(vm)) vm_throw_named(vm, "Error", "Unable to deserialize cloned data.");
    free(r.seen);
    gc_pop_handles(hmark);
    *ok = good;
    return good ? out : v_undef();
}
static Value mv8x_deserialize_value(VM *vm, Value v, int *ok) {
    if (v.t != V_OBJ || !v.u.o) {
        *ok = 0; vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef();
    }
    unsigned char *p = NULL; int n = 0;
    if (!modb_get_ta_bytes(vm, v, &p, &n)) {
        *ok = 0; vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef();
    }
    Value r = mv8x_parse_bytes(vm, p, n, ok);
    free(p);
    return r;
}
static Value mv8x_deserialize_bytes(VM *vm, const unsigned char *p, int n, int *ok) {
    return mv8x_parse_bytes(vm, p, n, ok);
}

/* ---------- Serializer class ---------- */
static Value mv8x_ser_release(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    V8XW *w = (V8XW *)thisv.u.o->gen_state;
    if (!w) return modb_alloc_raw(vm, 0);
    thisv.u.o->gen_state = NULL;
    Value out = modb_alloc_raw(vm, (int)w->b.len);
    if (out.t == V_OBJ && out.u.o) for (size_t i = 0; i < w->b.len; i++) modb_byte_set(out.u.o, (int)i, (unsigned char)w->b.data[i]);
    free(w->b.data); free(w->seen); free(w);
    return out;
}
static int mv8x_read_u32_raw(VM *vm, V8XR *r, uint32_t *out) {
    if (!r || r->err || r->pos + 4 > r->n) { if (r) r->err = 1; (void)vm; return 0; }
    const unsigned char *p = r->p + r->pos; r->pos += 4;
    *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return 1;
}

static Value mv8x_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)fn;
    int m = (int)mode;
    if (m >= 15901 && m < 15902) { /* v8.serialize */
        int ok = 0; Value r = mv8x_serialize_buf(vm, argc > 0 ? argv[0] : v_undef(), &ok);
        return ok ? r : v_undef();
    }
    if (m >= 15902 && m < 15903) { /* v8.deserialize */
        int ok = 0; Value r = mv8x_deserialize_value(vm, argc > 0 ? argv[0] : v_undef(), &ok);
        return ok ? r : v_undef();
    }
    if (m >= 15910 && m < 15911) { /* Serializer constructor */
        if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor Serializer cannot be invoked without 'new'"); return v_undef(); }
        Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
        if (self->gen_state) { V8XW *old = (V8XW *)self->gen_state; free(old->b.data); free(old->seen); free(old); }
        V8XW *w = xmalloc(sizeof(V8XW)); memset(w, 0, sizeof(*w)); buf_init(&w->b);
        self->gen_state = w;
        return v_obj(self);
    }
    if (m >= 15911 && m < 15912) { /* writeHeader */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XW *w = (V8XW *)thisv.u.o->gen_state;
        if (!w) { vm_throw_named(vm, "Error", "Serializer has already been released"); return v_undef(); }
        static const unsigned char hdr[5] = { 'C', 'J', 'S', 'C', 1 };
        buf_append_n(&w->b, (const char *)hdr, 5);
        return v_undef();
    }
    if (m >= 15912 && m < 15913) { /* writeValue */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XW *w = (V8XW *)thisv.u.o->gen_state;
        if (!w) { vm_throw_named(vm, "Error", "Serializer has already been released"); return v_undef(); }
        v8x_wvalue(vm, w, argc > 0 ? argv[0] : v_undef(), 0);
        return v_undef();
    }
    if (m >= 15913 && m < 15914) { /* releaseBuffer */
        return mv8x_ser_release(vm, thisv);
    }
    if (m >= 15914 && m < 15915) { /* transferArrayBuffer */
        if (argc < 2) return v_undef();
        double id = value_to_number(argv[0]);
        if (argv[1].t != V_OBJ || !argv[1].u.o || !argv[1].u.o->is_arraybuffer) {
            vm_throw_type(vm, "The \"arrayBuffer\" argument must be an instance of ArrayBuffer"); return v_undef();
        }
        if (id < 0) { vm_throw_named(vm, "RangeError", "The value of \"id\" is out of range"); return v_undef(); }
        return v_undef();
    }
    if (m >= 15915 && m < 15916) { /* writeUint32 */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XW *w = (V8XW *)thisv.u.o->gen_state;
        if (!w) { vm_throw_named(vm, "Error", "Serializer has already been released"); return v_undef(); }
        double d = argc > 0 ? value_to_number(argv[0]) : 0;
        if (vm_stopped(vm)) return v_undef();
        if (d < 0 || d > 4294967295.0 || d != (double)(uint32_t)d) { vm_throw_named(vm, "RangeError", "The value of \"value\" is out of range"); return v_undef(); }
        v8x_wu32(w, (uint32_t)d);
        return v_undef();
    }
    if (m >= 15916 && m < 15917) { /* writeUint64 */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XW *w = (V8XW *)thisv.u.o->gen_state;
        if (!w) { vm_throw_named(vm, "Error", "Serializer has already been released"); return v_undef(); }
        uint64_t uv = 0;
        if (argc > 0 && big_is(argv[0])) {
            vm_throw_type(vm, "Cannot convert a BigInt value to a number"); return v_undef();
        }
        double d = argc > 0 ? value_to_number(argv[0]) : 0;
        if (vm_stopped(vm)) return v_undef();
        if (d < 0 || d > 18446744073709551615.0) { vm_throw_named(vm, "RangeError", "The value of \"value\" is out of range"); return v_undef(); }
        uv = (uint64_t)d;
        /* Node's JS API truncates writeUint64 input to 32 bits. */
        v8x_wu64(w, (uint64_t)(uint32_t)(uv & 0xffffffffu));
        return v_undef();
    }
    if (m >= 15917 && m < 15918) { /* writeDouble */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XW *w = (V8XW *)thisv.u.o->gen_state;
        if (!w) { vm_throw_named(vm, "Error", "Serializer has already been released"); return v_undef(); }
        double d = argc > 0 ? value_to_number(argv[0]) : 0;
        if (vm_stopped(vm)) return v_undef();
        v8x_wf64(w, d);
        return v_undef();
    }
    if (m >= 15918 && m < 15919) { /* writeRawBytes */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XW *w = (V8XW *)thisv.u.o->gen_state;
        if (!w) { vm_throw_named(vm, "Error", "Serializer has already been released"); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (argc < 1 || !modb_get_ta_bytes(vm, argv[0], &p, &n)) {
            if (!vm_stopped(vm)) vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView");
            return v_undef();
        }
        if (n > 0 && p) buf_append_n(&w->b, (const char *)p, (size_t)n);
        free(p);
        return v_undef();
    }
    if (m >= 15919 && m < 15920) return v_undef(); /* _setTreatArrayBufferViewsAsHostObjects */
    if (m >= 15920 && m < 15921) { /* _getDataCloneError */
        Value ev = env_get(vm->global, "Error");
        return ev;
    }
    if (m >= 15930 && m < 15931) { /* Deserializer constructor */
        if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor Deserializer cannot be invoked without 'new'"); return v_undef(); }
        Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
        if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) {
            vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef();
        }
        if (self->gen_state) { V8XR *old = (V8XR *)self->gen_state; free((void *)old->p); free(old->seen); free(old); }
        V8XR *r = xmalloc(sizeof(V8XR)); memset(r, 0, sizeof(*r));
        unsigned char *cp = xmalloc((size_t)(n > 0 ? n : 1));
        if (n > 0 && p) memcpy(cp, p, (size_t)n);
        free(p);
        r->p = cp; r->n = n; r->pos = 0;
        self->gen_state = r;
        return v_obj(self);
    }
    if (m >= 15931 && m < 15932) { /* readHeader */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XR *r = (V8XR *)thisv.u.o->gen_state;
        if (!r) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        static const unsigned char hdr[5] = { 'C', 'J', 'S', 'C', 1 };
        if (r->pos + 5 > r->n || memcmp(r->p + r->pos, hdr, 5) != 0) {
            vm_throw_named(vm, "Error", "Unable to deserialize cloned data."); return v_undef();
        }
        r->pos += 5; return v_bool(1);
    }
    if (m >= 15932 && m < 15933) { /* readValue */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XR *r = (V8XR *)thisv.u.o->gen_state;
        if (!r) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Value out = v8x_rvalue(vm, r, 0);
        if (r->err || vm_stopped(vm)) { if (!vm_stopped(vm)) vm_throw_named(vm, "Error", "Unable to deserialize cloned data."); return v_undef(); }
        return out;
    }
    if (m >= 15933 && m < 15934) { /* getWireFormatVersion */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XR *r = (V8XR *)thisv.u.o->gen_state;
        return v_num(r && r->pos >= 5 ? 15 : 0);
    }
    if (m >= 15934 && m < 15935) { /* Deserializer.transferArrayBuffer */
        if (argc < 2) return v_undef();
        if (argv[1].t != V_OBJ || !argv[1].u.o || !argv[1].u.o->is_arraybuffer) {
            vm_throw_type(vm, "The \"arrayBuffer\" argument must be an instance of ArrayBuffer"); return v_undef();
        }
        return v_undef();
    }
    if (m >= 15935 && m < 15936) { /* readUint32 */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XR *r = (V8XR *)thisv.u.o->gen_state;
        uint32_t out = 0;
        if (!r || !mv8x_read_u32_raw(vm, r, &out)) { vm_throw_named(vm, "Error", "Unable to deserialize cloned data."); return v_undef(); }
        return v_num((double)out);
    }
    if (m >= 15936 && m < 15937) { /* readUint64 */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XR *r = (V8XR *)thisv.u.o->gen_state;
        uint64_t out = 0;
        if (!r || !v8x_ru64(r, &out)) { vm_throw_named(vm, "Error", "Unable to deserialize cloned data."); return v_undef(); }
        Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
        array_push_raw(a, v_num((double)(uint32_t)(out & 0xffffffffu)));
        array_push_raw(a, v_num((double)(uint32_t)(out >> 32)));
        return v_obj(a);
    }
    if (m >= 15937 && m < 15938) { /* readDouble */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XR *r = (V8XR *)thisv.u.o->gen_state;
        double out = 0;
        if (!r || !v8x_rf64(r, &out)) { vm_throw_named(vm, "Error", "Unable to deserialize cloned data."); return v_undef(); }
        return v_num(out);
    }
    if (m >= 15938 && m < 15940) { /* readRawBytes / _readRawBytes */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        V8XR *r = (V8XR *)thisv.u.o->gen_state;
        double dn = argc > 0 ? value_to_number(argv[0]) : 0;
        if (vm_stopped(vm)) return v_undef();
        if (!r || dn < 0 || dn > (double)(r->n - r->pos)) { vm_throw_named(vm, "Error", "Unable to deserialize cloned data."); return v_undef(); }
        int len = (int)dn;
        Value out = modb_alloc_raw(vm, len);
        for (int i = 0; i < len; i++) if (out.t == V_OBJ && out.u.o) modb_byte_set(out.u.o, i, r->p[r->pos + i]);
        r->pos += len;
        return out;
    }
    if (m >= 15940 && m < 15941) { /* DefaultSerializer ctor */
        if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor DefaultSerializer cannot be invoked without 'new'"); return v_undef(); }
        Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
        V8XW *w = xmalloc(sizeof(V8XW)); memset(w, 0, sizeof(*w)); buf_init(&w->b);
        self->gen_state = w;
        return v_obj(self);
    }
    if (m >= 15941 && m < 15942) { /* DefaultDeserializer ctor */
        if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor DefaultDeserializer cannot be invoked without 'new'"); return v_undef(); }
        Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
        if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) {
            vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef();
        }
        if (self->gen_state) { V8XR *old = (V8XR *)self->gen_state; free((void *)old->p); free(old->seen); free(old); }
        V8XR *r = xmalloc(sizeof(V8XR)); memset(r, 0, sizeof(*r));
        unsigned char *cp = xmalloc((size_t)(n > 0 ? n : 1));
        if (n > 0 && p) memcpy(cp, p, (size_t)n);
        free(p);
        r->p = cp; r->n = n; r->pos = 0;
        self->gen_state = r;
        return v_obj(self);
    }
    if (m >= 15942 && m < 15943) return v_undef(); /* _writeHostObject */
    if (m >= 15943 && m < 15944) return v_undef(); /* _readHostObject */
    (void)name;
    return v_undef();
}

static void mv8x_set_fn_len(Value ctor, double len) {
    if (ctor.t != V_OBJ || !ctor.u.o) return;
    Prop *p = obj_find_prop(ctor.u.o, "length");
    if (p && !p->accessor) p->val = v_num(len);
}
static void mv8x_add_method(Obj *proto, const char *name, double mode) {
    obj_define_data(proto, name, modn_new_fn(name, mode), 1, 0, 1);
}
static Obj *mv8x_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    /* Build Serializer/Deserializer classes first so they can be placed in Node key order. */
    Value ser_ctor = modn_new_fn("Serializer", 15910);
    function_define_meta(ser_ctor.u.o, "Serializer", 0);
    mv8x_set_fn_len(ser_ctor, 0);
    Obj *ser_proto = obj_new(OBJ_OBJECT);
    if (vm->object_proto) ser_proto->proto = vm->object_proto;
    mv8x_add_method(ser_proto, "writeHeader", 15911);
    mv8x_add_method(ser_proto, "writeValue", 15912);
    mv8x_add_method(ser_proto, "releaseBuffer", 15913);
    mv8x_add_method(ser_proto, "transferArrayBuffer", 15914);
    mv8x_add_method(ser_proto, "writeUint32", 15915);
    mv8x_add_method(ser_proto, "writeUint64", 15916);
    mv8x_add_method(ser_proto, "writeDouble", 15917);
    mv8x_add_method(ser_proto, "writeRawBytes", 15918);
    mv8x_add_method(ser_proto, "_setTreatArrayBufferViewsAsHostObjects", 15919);
    obj_define_data(ser_proto, "constructor", ser_ctor, 1, 0, 1);
    mv8x_add_method(ser_proto, "_getDataCloneError", 15920);
    obj_define_data(ser_ctor.u.o, "prototype", v_obj(ser_proto), 0, 0, 0);

    Value des_ctor = modn_new_fn("Deserializer", 15930);
    function_define_meta(des_ctor.u.o, "Deserializer", 1);
    mv8x_set_fn_len(des_ctor, 1);
    Obj *des_proto = obj_new(OBJ_OBJECT);
    if (vm->object_proto) des_proto->proto = vm->object_proto;
    mv8x_add_method(des_proto, "readHeader", 15931);
    mv8x_add_method(des_proto, "readValue", 15932);
    mv8x_add_method(des_proto, "getWireFormatVersion", 15933);
    mv8x_add_method(des_proto, "transferArrayBuffer", 15934);
    mv8x_add_method(des_proto, "readUint32", 15935);
    mv8x_add_method(des_proto, "readUint64", 15936);
    mv8x_add_method(des_proto, "readDouble", 15937);
    mv8x_add_method(des_proto, "_readRawBytes", 15939);
    obj_define_data(des_proto, "constructor", des_ctor, 1, 0, 1);
    mv8x_add_method(des_proto, "readRawBytes", 15938);
    obj_define_data(des_ctor.u.o, "prototype", v_obj(des_proto), 0, 0, 0);

    Value dser_ctor = modn_new_fn("DefaultSerializer", 15940);
    function_define_meta(dser_ctor.u.o, "DefaultSerializer", 0);
    mv8x_set_fn_len(dser_ctor, 0);
    Obj *dser_proto = obj_new(OBJ_OBJECT);
    dser_proto->proto = ser_proto;
    obj_define_data(dser_proto, "constructor", dser_ctor, 1, 0, 1);
    mv8x_add_method(dser_proto, "_writeHostObject", 15942);
    obj_define_data(dser_ctor.u.o, "prototype", v_obj(dser_proto), 0, 0, 0);

    Value ddes_ctor = modn_new_fn("DefaultDeserializer", 15941);
    function_define_meta(ddes_ctor.u.o, "DefaultDeserializer", 1);
    mv8x_set_fn_len(ddes_ctor, 0);
    Obj *ddes_proto = obj_new(OBJ_OBJECT);
    ddes_proto->proto = des_proto;
    obj_define_data(ddes_proto, "constructor", ddes_ctor, 1, 0, 1);
    mv8x_add_method(ddes_proto, "_readHostObject", 15943);
    obj_define_data(ddes_ctor.u.o, "prototype", v_obj(ddes_proto), 0, 0, 0);

    /* Node v22 Object.keys order */
    const char *nkeys[] = {
        "cachedDataVersionTag","getHeapSnapshot","getHeapStatistics","getHeapSpaceStatistics",
        "getHeapCodeStatistics","getCppHeapStatistics","setFlagsFromString",NULL
    };
    for (int i = 0; nkeys[i]; i++) modn_def(m, nkeys[i], 12600);
    obj_set(m, "Serializer", ser_ctor);
    obj_set(m, "Deserializer", des_ctor);
    obj_set(m, "DefaultSerializer", dser_ctor);
    obj_set(m, "DefaultDeserializer", ddes_ctor);
    obj_set(m, "deserialize", modn_new_fn("deserialize", 15902));
    obj_set(m, "takeCoverage", modn_new_fn("takeCoverage", 12600));
    obj_set(m, "stopCoverage", modn_new_fn("stopCoverage", 12600));
    obj_set(m, "serialize", modn_new_fn("serialize", 15901));
    obj_set(m, "writeHeapSnapshot", modn_new_fn("writeHeapSnapshot", 12600));
    {
        Obj *ph = obj_new(OBJ_OBJECT);
        const char *pfs[] = {"createHook","on","onInit","onBefore","onAfter","onSettled","onPromiseSettled","onGC",NULL};
        for (int i = 0; pfs[i]; i++) modn_def(ph, pfs[i], 12600);
        obj_set(m, "promiseHooks", v_obj(ph));
        modn_def(m, "queryObjects", 12600);
        Obj *ss = obj_new(OBJ_OBJECT);
        obj_set(ss, "isBuildingSnapshot", v_bool(0));
        modn_def(ss, "initialize", 12600);
        modn_def(ss, "getEmbedderDataSnapshot", 12600);
        obj_set(m, "startupSnapshot", v_obj(ss));
        modn_def(m, "setHeapSnapshotNearHeapLimit", 12600);
        modn_def(m, "GCProfiler", 12600);
        modn_def(m, "isStringOneByteRepresentation", 12600);
    }
    return m;
}
