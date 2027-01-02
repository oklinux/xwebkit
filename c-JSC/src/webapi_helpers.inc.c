static int ds_obj_disposed(Obj *o) {
    Prop *p = obj_find_prop(o, "__ds_disposed");
    return p && p->val.t == V_BOOL && p->val.u.b;
}
static Obj *ds_require_brand(VM *vm, Value thisv, int async, const char *what) {
    Obj *o = thisv.t == V_OBJ ? thisv.u.o : NULL;
    if (!o || !o->is_disposable || (!!o->disposable_async != !!async)) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%s called on incompatible receiver", what);
        vm_throw_named(vm, "TypeError", msg);
        return NULL;
    }
    return o;
}
static Obj *ds_items_obj(Obj *o) {
    Prop *p = obj_find_prop(o, "__ds_items");
    return (p && p->val.t == V_OBJ && p->val.u.o->type == OBJ_ARRAY) ? p->val.u.o : NULL;
}
static Value ds_new(VM *vm, int async) {
    Obj *d = obj_new(OBJ_OBJECT);
    d->proto = async ? vm->async_disposable_stack_proto : vm->disposable_stack_proto;
    if (!d->proto) d->proto = vm->object_proto;
    d->is_disposable = 1;
    d->disposable_async = async;
    obj_set(d, "__ds_items", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(d, "__ds_disposed", v_bool(0));
    obj_set(d, "__ds_error_has", v_bool(0));
    obj_set(d, "__ds_error", v_undef());
    return v_obj(d);
}
static Value ds_make_suppressed(VM *vm, Value error, Value suppressed) {
    Obj *e = obj_new(OBJ_ERROR);
    e->type = OBJ_ERROR;
    {
        Obj *ep = xc_error_intrinsic_proto(vm, XE_IDX_SUPPRESSEDERROR);
        if (ep) e->proto = ep;
    }
    obj_set(e, "error", error);
    obj_set(e, "suppressed", suppressed);
    obj_set(e, "message", v_str("An error was suppressed during disposal"));
    return v_obj(e);
}
static void ds_record_error(VM *vm, Obj *st, Value err) {
    Prop *hp = obj_find_prop(st, "__ds_error_has");
    int had = hp && hp->val.t == V_BOOL && hp->val.u.b;
    Prop *ep = obj_find_prop(st, "__ds_error");
    Value prior = ep ? ep->val : v_undef();
    if (had) err = ds_make_suppressed(vm, err, prior);
    obj_set(st, "__ds_error", err);
    obj_set(st, "__ds_error_has", v_bool(1));
}
static int ds_call_record(VM *vm, Obj *rec, Value *out) {
    *out = v_undef();
    if (!rec || rec->len < 3) return 1;
    int kind = (int)value_to_number(rec->items[0]);
    Value val = rec->items[1], fn = rec->items[2];
    Value res = v_undef();
    if (kind == 0 || kind == 3) {
        if (fn.t == V_OBJ) res = call_value(vm, fn, val, 0, NULL);
    } else if (kind == 1 || kind == 4) {
        if (fn.t == V_OBJ) { Value args[1] = { val }; res = call_value(vm, fn, v_undef(), 1, args); }
    } else {
        if (fn.t == V_OBJ) res = call_value(vm, fn, v_undef(), 0, NULL);
    }
    if (vm->throwing) {
        *out = vm->thrown;
        vm->throwing = 0;
        vm->thrown = v_undef();
        return 0;
    }
    *out = res;
    return !vm->failed;
}
static Value ds_dispose(VM *vm, Value thisv) {
    Obj *st = ds_require_brand(vm, thisv, 0, "DisposableStack.prototype.dispose");
    if (!st) return v_undef();
    if (ds_obj_disposed(st)) return v_undef();
    obj_set(st, "__ds_disposed", v_bool(1));
    obj_set(st, "__ds_error_has", v_bool(0));
    obj_set(st, "__ds_error", v_undef());
    Obj *items = ds_items_obj(st);
    while (items && items->len > 0 && !vm->failed) {
        Value rec = items->items[--items->len];
        if (rec.t == V_OBJ && rec.u.o && rec.u.o->type == OBJ_ARRAY) {
            Value ex;
            if (!ds_call_record(vm, rec.u.o, &ex)) ds_record_error(vm, st, ex);
        }
    }
    if (items) items->len = 0;
    if (!vm->failed) {
        Prop *hp = obj_find_prop(st, "__ds_error_has");
        if (hp && hp->val.t == V_BOOL && hp->val.u.b) {
            Prop *ep = obj_find_prop(st, "__ds_error");
            vm->throwing = 1;
            vm->thrown = ep ? ep->val : v_undef();
        }
    }
    return v_undef();
}
static Value ds_use_impl(VM *vm, Value thisv, int argc, Value *argv, int async) {
    Obj *st = ds_require_brand(vm, thisv, async, async ? "AsyncDisposableStack.prototype.use" : "DisposableStack.prototype.use");
    if (!st) return v_undef();
    Value val = argc > 0 ? argv[0] : v_undef();
    if (ds_obj_disposed(st)) {
        vm_throw_named(vm, "ReferenceError", async ? "AsyncDisposableStack is disposed" : "DisposableStack is disposed");
        return v_undef();
    }
    if (val.t == V_UNDEF || val.t == V_NULL) return val;
    Value m = v_undef();
    if (async) {
        m = get_property(vm, val, "Symbol.\037asyncDispose");
        if (vm_stopped(vm)) return v_undef();
        if (m.t == V_UNDEF || m.t == V_NULL) {
            m = get_property(vm, val, "Symbol.\037dispose");
            if (vm_stopped(vm)) return v_undef();
        }
    } else {
        m = get_property(vm, val, "Symbol.\037dispose");
        if (vm_stopped(vm)) return v_undef();
    }
    if (m.t == V_UNDEF || m.t == V_NULL) {
        vm_throw_type(vm, "Object is not disposable");
        return v_undef();
    }
    if (!value_is_callable_value(m)) {
        vm_throw_type(vm, "Disposable method is not a function");
        return v_undef();
    }
    Obj *items = ds_items_obj(st);
    if (items) {
        Obj *rec = obj_new(OBJ_ARRAY);
        array_push_raw(rec, v_num(async ? 3 : 0));
        array_push_raw(rec, val);
        array_push_raw(rec, m);
        array_push_raw(items, v_obj(rec));
    }
    return val;
}
static Value ds_adopt_impl(VM *vm, Value thisv, int argc, Value *argv, int async) {
    Obj *st = ds_require_brand(vm, thisv, async, async ? "AsyncDisposableStack.prototype.adopt" : "DisposableStack.prototype.adopt");
    if (!st) return v_undef();
    if (ds_obj_disposed(st)) {
        vm_throw_named(vm, "ReferenceError", async ? "AsyncDisposableStack is disposed" : "DisposableStack is disposed");
        return v_undef();
    }
    Value val = argc > 0 ? argv[0] : v_undef();
    Value fn = argc > 1 ? argv[1] : v_undef();
    if (!value_is_callable_value(fn)) {
        vm_throw_type(vm, "onDispose is not a function");
        return v_undef();
    }
    Obj *items = ds_items_obj(st);
    if (items) {
        Obj *rec = obj_new(OBJ_ARRAY);
        array_push_raw(rec, v_num(async ? 4 : 1));
        array_push_raw(rec, val);
        array_push_raw(rec, fn);
        array_push_raw(items, v_obj(rec));
    }
    return val;
}
static Value ds_defer_impl(VM *vm, Value thisv, int argc, Value *argv, int async) {
    Obj *st = ds_require_brand(vm, thisv, async, async ? "AsyncDisposableStack.prototype.defer" : "DisposableStack.prototype.defer");
    if (!st) return v_undef();
    if (ds_obj_disposed(st)) {
        vm_throw_named(vm, "ReferenceError", async ? "AsyncDisposableStack is disposed" : "DisposableStack is disposed");
        return v_undef();
    }
    Value fn = argc > 0 ? argv[0] : v_undef();
    if (!value_is_callable_value(fn)) {
        vm_throw_type(vm, "onDispose is not a function");
        return v_undef();
    }
    Obj *items = ds_items_obj(st);
    if (items) {
        Obj *rec = obj_new(OBJ_ARRAY);
        array_push_raw(rec, v_num(async ? 5 : 2));
        array_push_raw(rec, v_undef());
        array_push_raw(rec, fn);
        array_push_raw(items, v_obj(rec));
    }
    return v_undef();
}
static Value ds_move_impl(VM *vm, Value thisv, int async) {
    Obj *st = ds_require_brand(vm, thisv, async, async ? "AsyncDisposableStack.prototype.move" : "DisposableStack.prototype.move");
    if (!st) return v_undef();
    if (ds_obj_disposed(st)) {
        vm_throw_named(vm, "ReferenceError", async ? "AsyncDisposableStack is disposed" : "DisposableStack is disposed");
        return v_undef();
    }
    Value nv = ds_new(vm, async);
    Obj *src = ds_items_obj(st), *dst = ds_items_obj(nv.u.o);
    if (src && dst) {
        for (int i = 0; i < src->len; i++) array_push_raw(dst, src->items[i]);
        src->len = 0;
    }
    obj_set(st, "__ds_disposed", v_bool(1));
    return nv;
}
static Value ds_disposed_get(VM *vm, Value thisv, int async) {
    Obj *st = ds_require_brand(vm, thisv, async, async ? "get AsyncDisposableStack.prototype.disposed" : "get DisposableStack.prototype.disposed");
    if (!st) return v_undef();
    return v_bool(ds_obj_disposed(st));
}
static Obj *ds_make_cont(VM *vm, Obj *st, int reject) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = B_ADS_CONT;
    f->name = xstrdup(reject ? "asyncDisposeReject" : "asyncDisposeFulfill");
    f->proto = vm->function_proto;
    f->promise_owner = st;
    f->promise_reject = reject;
    return f;
}
static Value ds_async_continue(VM *vm, Obj *st, int rejected, Value value) {
    if (!st || !st->is_disposable || !st->disposable_async) return v_undef();
    if (rejected) ds_record_error(vm, st, value);
    Obj *items = ds_items_obj(st);
    while (items && items->len > 0 && !vm->failed) {
        Value rec = items->items[--items->len];
        if (rec.t != V_OBJ || !rec.u.o || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 3) continue;
        Value res = v_undef();
        if (!ds_call_record(vm, rec.u.o, &res)) {
            if (vm->failed) return v_undef();
            ds_record_error(vm, st, res);
            continue;
        }
        Obj *wait = NULL;
        if (res.t == V_OBJ && res.u.o && res.u.o->type == OBJ_PROMISE) {
            wait = res.u.o;
        } else if (res.t == V_OBJ && res.u.o) {
            Value thenv = get_property(vm, res, "then");
            if (vm->throwing) {
                Value ex = vm->thrown;
                vm->throwing = 0;
                vm->thrown = v_undef();
                ds_record_error(vm, st, ex);
                continue;
            }
            if (vm->failed) return v_undef();
            if (value_is_callable_value(thenv)) {
                Obj *bp = promise_new(vm);
                Value args[2] = { v_obj(make_promise_callback(vm, bp, 0)), v_obj(make_promise_callback(vm, bp, 1)) };
                call_value(vm, thenv, res, 2, args);
                if (vm->throwing) {
                    Value ex = vm->thrown;
                    vm->throwing = 0;
                    vm->thrown = v_undef();
                    ds_record_error(vm, st, ex);
                    continue;
                }
                if (vm->failed) return v_undef();
                wait = bp;
            }
        }
        if (!wait) {
            wait = promise_new(vm);
            promise_settle(vm, wait, 1, v_undef());
        }
        Obj *f0 = ds_make_cont(vm, st, 0);
        Obj *f1 = ds_make_cont(vm, st, 1);
        promise_attach(vm, wait, v_obj(f0), v_obj(f1));
        return v_undef();
    }
    Prop *pp = obj_find_prop(st, "__ds_promise");
    Value pv = pp ? pp->val : v_undef();
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) {
        Prop *hp = obj_find_prop(st, "__ds_error_has");
        if (hp && hp->val.t == V_BOOL && hp->val.u.b) {
            Prop *ep = obj_find_prop(st, "__ds_error");
            promise_settle(vm, pv.u.o, 2, ep ? ep->val : v_undef());
        } else {
            promise_settle(vm, pv.u.o, 1, v_undef());
        }
    }
    return v_undef();
}
static Value ds_dispose_async_impl(VM *vm, Value thisv) {
    Obj *st = ds_require_brand(vm, thisv, 1, "AsyncDisposableStack.prototype.disposeAsync");
    Obj *p = promise_new(vm);
    if (!st) {
        Value ex = vm->thrown;
        vm->throwing = 0;
        vm->thrown = v_undef();
        promise_settle(vm, p, 2, ex);
        return v_obj(p);
    }
    if (ds_obj_disposed(st)) {
        promise_settle(vm, p, 1, v_undef());
        return v_obj(p);
    }
    obj_set(st, "__ds_disposed", v_bool(1));
    obj_set(st, "__ds_error_has", v_bool(0));
    obj_set(st, "__ds_error", v_undef());
    obj_set(st, "__ds_promise", v_obj(p));
    ds_async_continue(vm, st, 0, v_undef());
    return v_obj(p);
}
static const char *const up_comp_names[8] = {
    "protocol","username","password","hostname","port","pathname","search","hash"
};
typedef struct {
    char *names[64];
    int n;
    int next_num;
    int has_regex;
    int kind;
} UpCaps;
static void up_caps_push(UpCaps *c, const char *name) {
    if (c->n >= 63) return;
    c->names[c->n++] = name ? xstrdup(name) : NULL;
}
static void up_caps_push_num(UpCaps *c) {
    char b[24]; snprintf(b, sizeof(b), "%d", c->next_num++);
    up_caps_push(c, b);
}
static void up_caps_free(UpCaps *c) {
    for (int i = 0; i < c->n; i++) free(c->names[i]);
    c->n = 0;
}
static void up_re_lit(Buf *b, unsigned char ch) {
    if (strchr(".^$*+?()[]{}|\\", ch)) buf_putc(b, '\\');
    buf_putc(b, (char)ch);
}
static int up_read_paren(const char *p, const char **endp, char **raw_out, size_t *len_out) {
    if (*p != '(') return 0;
    int depth = 1, in_class = 0;
    size_t i = 1;
    for (; p[i]; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c == '\\' && p[i + 1]) { i++; continue; }
        if (c == '[') { in_class = 1; continue; }
        if (c == ']') { in_class = 0; continue; }
        if (in_class) continue;
        if (c == '(') depth++;
        else if (c == ')') {
            depth--;
            if (depth == 0) {
                *raw_out = xstrndup(p + 1, i - 1);
                *len_out = i - 1;
                *endp = p + i + 1;
                return 1;
            }
        }
    }
    return 0;
}
static void up_emit_raw_regex(Buf *re, UpCaps *caps, const char *s, size_t n) {
    int in_class = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\\' && i + 1 < n) {
            unsigned char d = (unsigned char)s[i + 1];
            if (!in_class && d == 'd') { buf_append(re, "[0-9]"); i++; continue; }
            if (!in_class && d == 'w') { buf_append(re, "[A-Za-z0-9_]"); i++; continue; }
            if (!in_class && d == 's') { buf_append(re, "[[:space:]]"); i++; continue; }
            buf_putc(re, '\\'); buf_putc(re, (char)d); i++; continue;
        }
        if (c == '[') in_class = 1;
        else if (c == ']' && in_class) in_class = 0;
        if (!in_class && c == '(') {
            buf_putc(re, '(');
            up_caps_push(caps, NULL);
            if (i + 2 < n && s[i + 1] == '?' && (s[i + 2] == ':' || s[i + 2] == '=' || s[i + 2] == '!')) i += 2;
            continue;
        }
        buf_putc(re, (char)c);
    }
}
static int up_translate_seq(const char **pp, int stop_brace, Buf *re, UpCaps *caps, int kind);
static int up_translate_token_group(const char **pp, Buf *re, UpCaps *caps, int kind) {
    /* translate one atom group's inner/body and optional modifier; *pp advanced */
    const char *p = *pp;
    char mod = 0;
    if (*p == '(') {
        const char *e; char *raw = NULL; size_t rn = 0;
        if (!up_read_paren(p, &e, &raw, &rn)) return 0;
        p = e;
        if (*p == '?' || *p == '+' || *p == '*') mod = *p++;
        buf_putc(re, '('); up_caps_push_num(caps);
        up_emit_raw_regex(re, caps, raw, rn);
        buf_putc(re, ')');
        if (mod) buf_putc(re, mod);
        caps->has_regex = 1;
        free(raw); *pp = p; return 1;
    }
    if (*p == ':') {
        const char *q = p + 1, *ns = q;
        while (isalnum((unsigned char)*q) || *q == '_' || *q == '$') q++;
        if (q == ns) { up_re_lit(re, ':'); *pp = p + 1; return 1; }
        char *name = xstrndup(ns, (size_t)(q - ns));
        int custom = 0; char *raw = NULL; size_t rn = 0;
        if (*q == '(') {
            const char *e;
            if (!up_read_paren(q, &e, &raw, &rn)) { free(name); return 0; }
            q = e; custom = 1; caps->has_regex = 1;
        }
        if (*q == '?' || *q == '+' || *q == '*') mod = *q++;
        const char *cls = kind == 3 ? "[^./]+" : (kind == 0 ? "[^:/]+" : "[^/]+");
        int seg_opt = (kind == 5 && (mod == '?' || mod == '*'));
        int slash_wrap = 0;
        if (seg_opt && re->len > 0 && re->data[re->len - 1] == '/') {
            re->len--; re->data[re->len] = 0; slash_wrap = 1;
            buf_putc(re, '('); up_caps_push(caps, NULL); buf_putc(re, '/');
        }
        if (custom) {
            buf_putc(re, '('); up_caps_push(caps, name);
            up_emit_raw_regex(re, caps, raw, rn);
            buf_putc(re, ')');
            if (mod && !slash_wrap) buf_putc(re, mod);
        } else if (kind == 5 && (mod == '+' || mod == '*')) {
            buf_putc(re, '('); up_caps_push(caps, name);
            buf_putc(re, '('); up_caps_push(caps, NULL); buf_append(re, cls); buf_putc(re, ')');
            buf_putc(re, '('); up_caps_push(caps, NULL); buf_putc(re, '/'); buf_append(re, cls); buf_putc(re, ')');
            buf_putc(re, '*'); buf_putc(re, ')');
            if (mod == '*' && !slash_wrap) buf_putc(re, '?');
        } else {
            buf_putc(re, '('); up_caps_push(caps, name); buf_append(re, cls); buf_putc(re, ')');
            if ((mod == '?' || mod == '+' || mod == '*') && !slash_wrap) buf_putc(re, mod);
        }
        if (slash_wrap) { buf_putc(re, ')'); buf_putc(re, '?'); }
        free(name); free(raw); *pp = q; return 1;
    }
    if (*p == '*') {
        p++;
        if (*p == '?' || *p == '+' || *p == '*') mod = *p++;
        buf_putc(re, '('); up_caps_push_num(caps);
        buf_append(re, mod == '+' ? ".+" : ".*");
        buf_putc(re, ')');
        if (mod == '?') buf_putc(re, '?');
        *pp = p; return 1;
    }
    if (*p == '{') {
        p++;
        buf_putc(re, '('); up_caps_push(caps, NULL);
        if (!up_translate_seq(&p, 1, re, caps, kind)) return 0;
        if (*p != '}') return 0;
        p++;
        buf_putc(re, ')');
        if (*p == '?' || *p == '+' || *p == '*') buf_putc(re, *p++);
        *pp = p; return 1;
    }
    return 0;
}
static int up_translate_seq(const char **pp, int stop_brace, Buf *re, UpCaps *caps, int kind) {
    const char *p = *pp;
    while (*p) {
        if (stop_brace && *p == '}') { *pp = p; return 1; }
        if (*p == '\\') {
            p++;
            if (!*p) return 0;
            up_re_lit(re, (unsigned char)*p++);
            continue;
        }
        if (*p == '{' || *p == '(' || *p == ':' || *p == '*') {
            const char *before = p;
            if (*p == '*' && p[1] == '/' && 0) { }
            if (!up_translate_token_group(&p, re, caps, kind)) return 0;
            (void)before;
            continue;
        }
        if (*p == '}' || *p == ')') return 0;
        up_re_lit(re, (unsigned char)*p++);
    }
    if (stop_brace) return 0;
    *pp = p;
    return 1;
}
static int up_translate_pattern(const char *pat, int kind, Buf *re, UpCaps *caps) {
    memset(caps, 0, sizeof(*caps));
    caps->kind = kind;
    buf_init(re);
    buf_append(re, "^(");
    up_caps_push(caps, NULL);
    const char *p = pat ? pat : "";
    if (!up_translate_seq(&p, 0, re, caps, kind)) { up_caps_free(caps); free(re->data); re->data = NULL; re->len = re->cap = 0; return 0; }
    buf_append(re, ")$");
    return 1;
}
static int up_match_component(VM *vm, const char *pat, int kind, const char *input, Obj *groups) {
    Buf re; UpCaps caps;
    if (!up_translate_pattern(pat, kind, &re, &caps)) return 0;
    regex_t rg;
    if (regcomp(&rg, re.data ? re.data : "", REG_EXTENDED) != 0) {
        up_caps_free(&caps); free(re.data); return 0;
    }
    regmatch_t pm[64];
    int ok = regexec(&rg, input ? input : "", 64, pm, 0) == 0;
    if (ok) {
        if (pm[0].rm_so != 0 || pm[0].rm_eo != (regoff_t)strlen(input ? input : "")) ok = 0;
    }
    if (ok && groups) {
        for (int i = 0; i < caps.n && i + 1 < 64; i++) {
            if (!caps.names[i]) continue;
            regoff_t so = pm[i + 1].rm_so, eo = pm[i + 1].rm_eo;
            if (so < 0 || eo < so) continue;
            char *val = xstrndup((input ? input : "") + so, (size_t)(eo - so));
            obj_set(groups, caps.names[i], v_str_take(val));
        }
    }
    regfree(&rg);
    up_caps_free(&caps);
    free(re.data);
    return ok;
}
static char *up_canon_component(const char *s, int kind) {
    const char *p = s ? s : "";
    size_t len = strlen(p);
    if (kind == 0 && len && p[len - 1] == ':') len--;
    if (kind == 6 && *p == '?') { p++; len--; }
    if (kind == 7 && *p == '#') { p++; len--; }
    char *out = xstrndup(p, len);
    if (kind == 0 || kind == 3) for (char *q = out; *q; q++) *q = (char)tolower((unsigned char)*q);
    return out;
}
static int up_q_is_modifier(const char *s, const char *pos) {
    if (pos > s && (pos[-1] == '}' || pos[-1] == ')')) return 1;
    const char *q = pos;
    while (q > s && (isalnum((unsigned char)q[-1]) || q[-1] == '_' || q[-1] == '$')) q--;
    if (q < pos && q > s && q[-1] == ':') return 1;
    return 0;
}
static void up_split_rel(const char *s, char **path_out, char **search_out, char **hash_out,
                         const char **hash_sep_out, const char **q_sep_out, char **work_out) {
    char *work = xstrdup(s ? s : "");
    char *h = strchr(work, '#');
    char *hash = NULL;
    if (h) { hash = xstrdup(h + 1); *h = 0; }
    char *q = NULL;
    for (char *c = work; *c; c++) {
        if (*c == '\\' && c[1]) { c++; continue; }
        if (*c == '?' && !up_q_is_modifier(work, c)) { q = c; break; }
    }
    char *search = NULL;
    if (q) { search = xstrdup(q + 1); *q = 0; }
    *path_out = xstrdup(work);
    *search_out = search;
    *hash_out = hash;
    if (hash_sep_out) *hash_sep_out = h ? h : NULL;
    if (q_sep_out) *q_sep_out = q ? q : NULL;
    if (work_out) *work_out = work; else free(work);
}
static int up_parse_pattern_string(VM *vm, const char *input, const char *base, char *comp[8], char **base_norm) {
    for (int i = 0; i < 8; i++) comp[i] = NULL;
    *base_norm = NULL;
    const char *sp = strstr(input ? input : "", "://");
    if (!sp) {
        if (!base || !*base) return 0;
        Value bv = url_new(vm, base, NULL);
        if (bv.t != V_OBJ || !bv.u.o) { vm->throwing = 1; return 0; }
        char *sch = url_field_dup(vm, bv.u.o, "__url_scheme");
        size_t sl = strlen(sch); if (sl && sch[sl - 1] == ':') sch[sl - 1] = 0;
        char *host = url_field_dup(vm, bv.u.o, "__url_host");
        char *port = url_field_dup(vm, bv.u.o, "__url_port");
        char *bpath = url_field_dup(vm, bv.u.o, "__url_path");
        Value hrefv = url_build_href(vm, bv.u.o);
        *base_norm = value_to_cstring(vm, hrefv);
        comp[0] = xstrdup(sch); comp[1] = xstrdup("*"); comp[2] = xstrdup("*");
        comp[3] = xstrdup(host); comp[4] = xstrdup(port);
        char *path = NULL, *search = NULL, *hash = NULL;
        up_split_rel(input, &path, &search, &hash, NULL, NULL, NULL);
        char *resolved = NULL;
        if (path[0] == '/') resolved = xstrdup(path);
        else {
            const char *bs = strrchr(bpath, '/');
            size_t dlen = bs ? (size_t)(bs - bpath + 1) : 0;
            Buf pb; buf_init(&pb);
            if (dlen) buf_append_n(&pb, bpath, dlen); else buf_putc(&pb, '/');
            buf_append(&pb, path);
            char *joined = buf_take(&pb);
            resolved = url_normalize_path(joined);
            free(joined);
        }
        comp[5] = resolved ? resolved : xstrdup("/");
        /* if relative path empty, base directory/file semantics: keep normalized joined */
        comp[6] = xstrdup(search ? search : "*"); comp[7] = xstrdup(hash ? hash : "*");
        free(path); free(search); free(hash); free(sch); free(host); free(port); free(bpath);
        return 1;
    }
    size_t slen = (size_t)(sp - (input ? input : ""));
    char *scheme = xstrndup(input, slen);
    char *rest = xstrdup(sp + 3);
    char *path = NULL, *search = NULL, *hash = NULL;
    up_split_rel(rest, &path, &search, &hash, NULL, NULL, NULL);
    /* rest was not split in-place by up_split_rel since it copies; split manually */
    free(path); free(search); free(hash);
    char *h = strchr(rest, '#');
    if (h) { hash = xstrdup(h + 1); *h = 0; }
    char *q = NULL;
    for (char *c = rest; *c; c++) {
        if (*c == '\\' && c[1]) { c++; continue; }
        if (*c == '?' && !up_q_is_modifier(rest, c)) { q = c; break; }
    }
    if (q) { search = xstrdup(q + 1); *q = 0; }
    char *slash = strchr(rest, '/');
    char *authority, *pathname;
    if (slash) { authority = xstrndup(rest, (size_t)(slash - rest)); pathname = xstrdup(slash); }
    else { authority = xstrdup(rest); pathname = xstrdup("*"); }
    char *user = xstrdup("*"), *pass = xstrdup("*");
    char *at = strrchr(authority, '@');
    char *hostport = NULL;
    if (at) {
        *at = 0;
        char *ui = xstrdup(authority);
        char *c = strchr(ui, ':');
        free(user); free(pass);
        if (c) { *c = 0; user = xstrdup(ui); pass = xstrdup(c + 1); }
        else { user = xstrdup(ui); pass = xstrdup("*"); }
        free(ui); hostport = xstrdup(at + 1);
    } else hostport = xstrdup(authority);
    char *hostname = NULL, *port = NULL;
    if (hostport[0] == '[') {
        char *rb = strchr(hostport, ']');
        if (rb) {
            hostname = xstrndup(hostport, (size_t)(rb - hostport + 1));
            port = xstrdup(rb[1] == ':' ? rb + 2 : "");
        } else { hostname = xstrdup(hostport); port = xstrdup(""); }
    } else {
        char *c = strrchr(hostport, ':');
        if (c) { hostname = xstrndup(hostport, (size_t)(c - hostport)); port = xstrdup(c + 1); }
        else { hostname = xstrdup(hostport); port = xstrdup(""); }
    }
    comp[0] = scheme;
    comp[1] = user; comp[2] = pass; comp[3] = hostname; comp[4] = port;
    comp[5] = pathname;
    comp[6] = xstrdup(search ? search : "*");
    comp[7] = xstrdup(hash ? hash : "*");
    free(authority); free(hostport); free(rest); free(search); free(hash);
    return 1;
}
static int up_parse_object_init(VM *vm, Value obj, char *comp[8], char **base_norm) {
    for (int i = 0; i < 8; i++) comp[i] = NULL;
    *base_norm = NULL;
    Value bv = get_property(vm, obj, "baseURL");
    if (vm_stopped(vm)) return 0;
    int have_base = (bv.t != V_UNDEF && bv.t != V_NULL);
    if (have_base) {
        char *bs = value_to_cstring(vm, bv);
        Value u = url_new(vm, bs, NULL);
        free(bs);
        if (u.t != V_OBJ || !u.u.o) return 0;
        char *sch = url_field_dup(vm, u.u.o, "__url_scheme");
        size_t sl = strlen(sch); if (sl && sch[sl - 1] == ':') sch[sl - 1] = 0;
        char *host = url_field_dup(vm, u.u.o, "__url_host");
        char *port = url_field_dup(vm, u.u.o, "__url_port");
        char *bpath = url_field_dup(vm, u.u.o, "__url_path");
        comp[0] = xstrdup(sch); comp[1] = xstrdup("*"); comp[2] = xstrdup("*");
        comp[3] = xstrdup(host); comp[4] = xstrdup(port); comp[5] = xstrdup(bpath);
        comp[6] = xstrdup("*"); comp[7] = xstrdup("*");
        free(sch); free(host); free(port); free(bpath);
    } else {
        for (int i = 0; i < 8; i++) comp[i] = xstrdup("*");
    }
    for (int i = 0; i < 8; i++) {
        Value v = get_property(vm, obj, up_comp_names[i]);
        if (vm_stopped(vm)) return 0;
        if (v.t == V_UNDEF) continue;
        char *s = value_to_cstring(vm, v);
        if (i == 5 && have_base && s[0] && s[0] != '/') {
            Value basev = get_property(vm, obj, "baseURL");
            char *bs = value_to_cstring(vm, basev);
            Value bu = url_new(vm, bs, NULL);
            free(bs);
            char *bp = bu.t == V_OBJ && bu.u.o ? url_field_dup(vm, bu.u.o, "__url_path") : xstrdup("/");
            const char *bsl = strrchr(bp, '/');
            size_t dl = bsl ? (size_t)(bsl - bp + 1) : 0;
            Buf pb; buf_init(&pb);
            if (dl) buf_append_n(&pb, bp, dl); else buf_putc(&pb, '/');
            buf_append(&pb, s);
            char *joined = buf_take(&pb);
            char *norm = url_normalize_path(joined);
            free(joined); free(bp); free(s);
            s = norm ? norm : xstrdup("/");
        }
        free(comp[i]); comp[i] = s;
    }
    return 1;
}
static Obj *up_proto_from_global(VM *vm) {
    Value c = env_get(vm->global, "URLPattern");
    if (c.t == V_OBJ && c.u.o) {
        Value p = get_property(vm, c, "prototype");
        if (p.t == V_OBJ && p.u.o) return p.u.o;
    }
    return vm->object_proto;
}
static Value urlpattern_new(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) { vm_throw_type(vm, "Failed to construct 'URLPattern': Please use the 'new' operator"); return v_undef(); }
    char *comp[8] = {0}; char *base_norm = NULL;
    int ok = 0;
    if (argc < 1 || argv[0].t == V_UNDEF || argv[0].t == V_NULL) {
        for (int i = 0; i < 8; i++) comp[i] = xstrdup("*");
        ok = 1;
    } else if (argv[0].t == V_STR) {
        char *inp = value_to_cstring(vm, argv[0]);
        char *base = NULL;
        if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) base = value_to_cstring(vm, argv[1]);
        ok = up_parse_pattern_string(vm, inp, base, comp, &base_norm);
        free(inp); free(base);
    } else if (argv[0].t == V_OBJ) {
        if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) {
            vm_throw_type(vm, "Failed to construct 'URLPattern': baseURL cannot be used with object input");
            return v_undef();
        }
        ok = up_parse_object_init(vm, argv[0], comp, &base_norm);
    } else {
        ok = 0;
    }
    if (!ok || vm_stopped(vm)) {
        for (int i = 0; i < 8; i++) free(comp[i]);
        free(base_norm);
        if (!vm_stopped(vm)) vm_throw_type(vm, "Failed to construct 'URLPattern': invalid pattern");
        return v_undef();
    }
    char *pats[8]; int has_re = 0;
    for (int i = 0; i < 8; i++) {
        pats[i] = up_canon_component(comp[i], i);
        free(comp[i]);
        Buf re; UpCaps caps;
        if (!up_translate_pattern(pats[i], i, &re, &caps)) {
            for (int j = 0; j < i; j++) free(pats[j]);
            free(pats[i]); free(base_norm);
            vm_throw_type(vm, "Failed to construct 'URLPattern': invalid pattern syntax");
            return v_undef();
        }
        if (caps.has_regex) has_re = 1;
        up_caps_free(&caps); free(re.data);
    }
    Obj *o = obj_new(OBJ_OBJECT);
    o->is_urlpattern = 1;
    o->proto = up_proto_from_global(vm);
    for (int i = 0; i < 8; i++) {
        char key[64]; snprintf(key, sizeof(key), "__up_c_%s", up_comp_names[i]);
        obj_set(o, key, v_str(pats[i]));
    }
    obj_set(o, "protocol", v_str(pats[0]));
    obj_set(o, "username", v_str(pats[1]));
    obj_set(o, "password", v_str(pats[2]));
    obj_set(o, "hostname", v_str(pats[3]));
    obj_set(o, "port", v_str(pats[4]));
    obj_set(o, "pathname", v_str(pats[5]));
    obj_set(o, "search", v_str(pats[6]));
    obj_set(o, "hash", v_str(pats[7]));
    obj_set(o, "__pathname", v_str(pats[5]));
    obj_set(o, "__search", v_str(pats[6]));
    obj_set(o, "__hash", v_str(pats[7]));
    obj_set(o, "test", make_native_value(B_UP_TEST, "test"));
    obj_set(o, "exec", make_native_value(B_UP_EXEC, "exec"));
    obj_set(o, "hasRegExpGroups", v_bool(has_re));
    obj_set(o, "baseURL", v_str(base_norm ? base_norm : "about:blank"));
    free(base_norm);
    return v_obj(o);
}
static Value urlpattern_invoke(VM *vm, Value thisv, Value input, int want_exec) {
    if (thisv.t != V_OBJ || !thisv.u.o || !thisv.u.o->is_urlpattern) {
        vm_throw_type(vm, "URLPattern method called on incompatible receiver");
        return v_undef();
    }
    char *in_comp[8];
    for (int i = 0; i < 8; i++) in_comp[i] = xstrdup("");
    Obj *inputs_arr = obj_new(OBJ_ARRAY);
    if (input.t == V_OBJ && input.u.o) {
        Value bv = get_property(vm, input, "baseURL");
        char *bs = NULL;
        if (bv.t != V_UNDEF && bv.t != V_NULL) {
            bs = value_to_cstring(vm, bv);
            Value u = url_new(vm, bs, NULL);
            if (u.t == V_OBJ && u.u.o) {
                char *v = url_field_dup(vm, u.u.o, "__url_scheme"); size_t l = strlen(v); if (l && v[l-1] == ':') v[l-1] = 0;
                free(in_comp[0]); in_comp[0] = v;
                v = url_field_dup(vm, u.u.o, "__url_username"); free(in_comp[1]); in_comp[1] = v;
                v = url_field_dup(vm, u.u.o, "__url_password"); free(in_comp[2]); in_comp[2] = v;
                v = url_field_dup(vm, u.u.o, "__url_host"); free(in_comp[3]); in_comp[3] = v;
                v = url_field_dup(vm, u.u.o, "__url_port"); free(in_comp[4]); in_comp[4] = v;
                v = url_field_dup(vm, u.u.o, "__url_path"); free(in_comp[5]); in_comp[5] = v;
                v = url_field_dup(vm, u.u.o, "__url_search"); if (v[0] == '?') memmove(v, v + 1, strlen(v)); free(in_comp[6]); in_comp[6] = v;
                v = url_field_dup(vm, u.u.o, "__url_hash"); if (v[0] == '#') memmove(v, v + 1, strlen(v)); free(in_comp[7]); in_comp[7] = v;
            }
        }
        for (int i = 0; i < 8; i++) {
            Value v = get_property(vm, input, up_comp_names[i]);
            if (vm_stopped(vm)) return v_undef();
            if (v.t == V_UNDEF) continue;
            char *s = value_to_cstring(vm, v);
            if (i == 5 && bs && s[0] && s[0] != '/') {
                Value bu = url_new(vm, bs, NULL);
                char *bp = bu.t == V_OBJ && bu.u.o ? url_field_dup(vm, bu.u.o, "__url_path") : xstrdup("/");
                const char *sl = strrchr(bp, '/'); size_t dl = sl ? (size_t)(sl - bp + 1) : 0;
                Buf pb; buf_init(&pb); if (dl) buf_append_n(&pb, bp, dl); else buf_putc(&pb, '/'); buf_append(&pb, s);
                char *joined = buf_take(&pb); char *norm = url_normalize_path(joined);
                free(joined); free(bp); free(s); s = norm ? norm : xstrdup("/");
            } else if (i == 6 && s[0] == '?') {
                memmove(s, s + 1, strlen(s));
            } else if (i == 7 && s[0] == '#') {
                memmove(s, s + 1, strlen(s));
            }
            free(in_comp[i]); in_comp[i] = s;
        }
        free(bs);
        array_push_raw(inputs_arr, input);
    } else {
        char *s = (input.t == V_UNDEF) ? xstrdup("") : value_to_cstring(vm, input);
        if (vm_stopped(vm)) { free(s); return v_undef(); }
        const char *sp = strstr(s, "://");
        if (sp) {
            Value u = url_new(vm, s, NULL);
            if (u.t == V_OBJ && u.u.o) {
                char *v = url_field_dup(vm, u.u.o, "__url_scheme"); size_t l = strlen(v); if (l && v[l-1] == ':') v[l-1] = 0;
                free(in_comp[0]); in_comp[0] = v;
                v = url_field_dup(vm, u.u.o, "__url_username"); free(in_comp[1]); in_comp[1] = v;
                v = url_field_dup(vm, u.u.o, "__url_password"); free(in_comp[2]); in_comp[2] = v;
                v = url_field_dup(vm, u.u.o, "__url_host"); free(in_comp[3]); in_comp[3] = v;
                v = url_field_dup(vm, u.u.o, "__url_port"); free(in_comp[4]); in_comp[4] = v;
                v = url_field_dup(vm, u.u.o, "__url_path"); free(in_comp[5]); in_comp[5] = v;
                v = url_field_dup(vm, u.u.o, "__url_search"); if (v[0] == '?') memmove(v, v + 1, strlen(v)); free(in_comp[6]); in_comp[6] = v;
                v = url_field_dup(vm, u.u.o, "__url_hash"); if (v[0] == '#') memmove(v, v + 1, strlen(v)); free(in_comp[7]); in_comp[7] = v;
            }
        } else {
            char *path = NULL, *search = NULL, *hash = NULL;
            up_split_rel(s, &path, &search, &hash, NULL, NULL, NULL);
            free(in_comp[5]);
            if (!path[0]) in_comp[5] = xstrdup("/");
            else if (path[0] != '/') { Buf pb; buf_init(&pb); buf_putc(&pb, '/'); buf_append(&pb, path); in_comp[5] = buf_take(&pb); }
            else in_comp[5] = xstrdup(path);
            if (search) { free(in_comp[6]); in_comp[6] = search; search = NULL; }
            if (hash) { free(in_comp[7]); in_comp[7] = hash; hash = NULL; }
            free(path); free(search); free(hash);
        }
        array_push_raw(inputs_arr, input.t == V_STR ? input : v_str_take(s));
        if (input.t != V_STR) s = NULL;
        free(s);
    }
    Obj *comp_groups[8] = {0};
    int all_ok = 1;
    for (int i = 0; i < 8; i++) {
        char key[64]; snprintf(key, sizeof(key), "__up_c_%s", up_comp_names[i]);
        Value pv = get_property(vm, thisv, key);
        char *pat = value_to_cstring(vm, pv);
        if (want_exec) comp_groups[i] = obj_new(OBJ_OBJECT);
        if (!up_match_component(vm, pat, i, in_comp[i], comp_groups[i])) all_ok = 0;
        free(pat);
        if (!all_ok) break;
    }
    Value result;
    if (!want_exec) {
        result = v_bool(all_ok);
    } else if (!all_ok) {
        result = v_null();
    } else {
        Obj *r = obj_new(OBJ_OBJECT);
        for (int i = 0; i < 8; i++) {
            Obj *co = obj_new(OBJ_OBJECT);
            obj_set(co, "input", v_str(in_comp[i]));
            obj_set(co, "groups", v_obj(comp_groups[i] ? comp_groups[i] : obj_new(OBJ_OBJECT)));
            obj_set(r, up_comp_names[i], v_obj(co));
        }
        obj_set(r, "inputs", v_obj(inputs_arr));
        result = v_obj(r);
    }
    for (int i = 0; i < 8; i++) free(in_comp[i]);
    return result;
}
static Value iter_materialize(VM *vm, Value src) {
    Obj *out = obj_new(OBJ_ARRAY);
    if (src.t == V_OBJ && src.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < src.u.o->len; i++) array_push_raw(out, src.u.o->items[i]);
        return v_obj(out);
    }
    if (src.t == V_OBJ && (src.u.o->type == OBJ_MAP || src.u.o->type == OBJ_SET)) {
        Obj *m = src.u.o;
        for (int i = 0; i < m->entry_count; i++) {
            if (m->type == OBJ_MAP) {
                Obj *pair = obj_new(OBJ_ARRAY);
                array_push_raw(pair, m->keys[i]); array_push_raw(pair, m->vals[i]);
                array_push_raw(out, v_obj(pair));
            } else array_push_raw(out, m->keys[i]);
        }
        return v_obj(out);
    }
    if (src.t == V_STR) {
        const char *str = src.u.s ? src.u.s : "";
        for (const char *q = str; *q; q++) array_push_raw(out, v_str_take(xstrndup(q, 1)));
        return v_obj(out);
    }
    if (src.t == V_OBJ) {
        Value itf = get_property(vm, src, "Symbol.\037iterator");
        if (promise_then_callable(itf)) {
            Value it = call_value(vm, itf, src, 0, NULL);
            long guard = 0;
            while (!vm_stopped(vm) && guard++ < 1000000) {
                Value nf = get_property(vm, it, "next");
                if (nf.t != V_OBJ) break;
                Value step = call_value(vm, nf, it, 0, NULL);
                if (vm_stopped(vm)) break;
                Value done = get_property(vm, step, "done");
                if (value_to_bool(done)) break;
                array_push_raw(out, get_property(vm, step, "value"));
            }
        }
    }
    return v_obj(out);
}
static Value timer_schedule(VM *vm, int argc, Value *argv, int repeat);
static int idb_cmp_key(VM *vm, Value a, Value b) {
    if (a.t == V_NUM && b.t == V_NUM) return a.u.n < b.u.n ? -1 : (a.u.n > b.u.n ? 1 : 0);
    char *as = value_to_cstring(vm, a), *bs = value_to_cstring(vm, b); int r = strcmp(as, bs); free(as); free(bs); return r < 0 ? -1 : (r > 0 ? 1 : 0);
}
static int idb_key_match(VM *vm, Value range, Value key) {
    if (range.t != V_OBJ) return 1;
    Value single = get_property(vm, range, "__single"); if (single.t != V_UNDEF) return idb_cmp_key(vm, key, single) == 0;
    Value lo = get_property(vm, range, "lower"); if (lo.t != V_UNDEF && lo.t != V_NULL) { int c = idb_cmp_key(vm, key, lo); if (c < 0) return 0; if (c == 0 && value_to_bool(get_property(vm, range, "lowerOpen"))) return 0; }
    Value hi = get_property(vm, range, "upper"); if (hi.t != V_UNDEF && hi.t != V_NULL) { int c = idb_cmp_key(vm, key, hi); if (c > 0) return 0; if (c == 0 && value_to_bool(get_property(vm, range, "upperOpen"))) return 0; }
    return 1;
}
static Value timer_schedule(VM *vm, int argc, Value *argv, int repeat);
static Obj *cache_map(VM *vm) { Value m = env_get(vm->global, "__cache_storage"); if (m.t != V_OBJ) { m = v_obj(obj_new(OBJ_OBJECT)); env_define(vm->global, "__cache_storage", m); } return m.u.o; }
static char *cache_req_key(VM *vm, Value req) {
    if (req.t == V_STR) return value_to_cstring(vm, req);
    if (req.t == V_OBJ) { Value u = get_property(vm, req, "url"); if (u.t != V_UNDEF && u.t != V_NULL) return value_to_cstring(vm, u); Value h = get_property(vm, req, "href"); if (h.t != V_UNDEF) return value_to_cstring(vm, h); }
    return value_to_cstring(vm, req);
}
static Value cache_new_object(VM *vm, const char *name) {
    Obj *c = obj_new(OBJ_OBJECT); obj_set(c, "name", v_str(name)); obj_set(c, "__entries", v_obj(obj_new(OBJ_OBJECT)));
    def_native(c, "put", B_CACHE_REQ_PUT); def_native(c, "add", B_CACHE_REQ_ADD); def_native(c, "addAll", B_CACHE_REQ_ADDALL);
    def_native(c, "delete", B_CACHE_REQ_DELETE); def_native(c, "keys", B_CACHE_REQ_KEYS); def_native(c, "match", B_CACHE_REQ_MATCH); def_native(c, "matchAll", B_CACHE_REQ_MATCH);
    return v_obj(c);
}
static Value cache_lookup_entry(VM *vm, Value cache, Value req) {
    Value ent = get_property(vm, cache, "__entries"); char *key = cache_req_key(vm, req); Value r = v_undef();
    if (ent.t == V_OBJ) { r = get_property(vm, ent, key); if (r.t == V_UNDEF) { char *hn = xmalloc(strlen(key)+32); snprintf(hn, strlen(key)+32, "https://example.com%s", key[0]=='/'?key:""); r = get_property(vm, ent, hn); free(hn); } }
    free(key); return r;
}
static void mut_notify(VM *vm, const char *type, Value target, Value added, Value removed, const char *attr_name) {
    Value reg = env_get(vm->global, "__mut_observers"); if (reg.t != V_OBJ || reg.u.o->type != OBJ_ARRAY) return;
    Obj *arr = reg.u.o;
    for (int i = 0; i < arr->len; i++) {
        Value obsv = arr->items[i]; if (obsv.t != V_OBJ) continue; Obj *ob = obsv.u.o;
        if (!value_to_bool(get_property(vm, obsv, "__observed"))) continue;
        Value tg = get_property(vm, obsv, "__target"); if (tg.t != V_OBJ) continue;
        int match = tg.u.o == target.u.o;
        Value opts = get_property(vm, obsv, "__opts");
        if (!match && opts.t == V_OBJ && value_to_bool(get_property(vm, opts, "subtree"))) {
            Value cur = target; for (int g = 0; cur.t == V_OBJ && g < 1000; g++) { if (cur.u.o == tg.u.o) { match = 1; break; } cur = get_property(vm, cur, "parentNode"); }
        }
        if (!match) continue;
        if (!strcmp(type, "childList") && opts.t == V_OBJ) { Value cl = get_property(vm, opts, "childList"); if (cl.t != V_UNDEF && !value_to_bool(cl)) continue; }
        if (!strcmp(type, "attributes") && opts.t == V_OBJ) { Value at = get_property(vm, opts, "attributes"); if (at.t != V_UNDEF && !value_to_bool(at)) continue; }
        if (opts.t == V_OBJ) { Value af = get_property(vm, opts, "attributeFilter"); if (af.t == V_OBJ && af.u.o->type == OBJ_ARRAY && attr_name) { int found = 0; for (int j = 0; j < af.u.o->len; j++) { char *s2 = value_to_cstring(vm, af.u.o->items[j]); if (!strcmp(s2, attr_name)) found = 1; free(s2); } if (!found) continue; } }
        Value pend = get_property(vm, obsv, "__pending"); if (pend.t != V_OBJ) { pend = v_obj(obj_new(OBJ_ARRAY)); obj_set(ob, "__pending", pend); }
        Obj *rec = obj_new(OBJ_OBJECT); obj_set(rec, "type", v_str(type)); obj_set(rec, "target", target);
        Obj *an = obj_new(OBJ_ARRAY), *rn = obj_new(OBJ_ARRAY); if (added.t == V_OBJ) array_push_raw(an, added); if (removed.t == V_OBJ) array_push_raw(rn, removed);
        obj_set(rec, "addedNodes", v_obj(an)); obj_set(rec, "removedNodes", v_obj(rn)); obj_set(rec, "attributeName", attr_name ? v_str(attr_name) : v_null()); obj_set(rec, "oldValue", v_null()); obj_set(rec, "previousSibling", v_null()); obj_set(rec, "nextSibling", v_null());
        array_push_raw(pend.u.o, v_obj(rec));
        if (!value_to_bool(get_property(vm, obsv, "__scheduled"))) {
            obj_set(ob, "__scheduled", v_bool(1));
            Obj *fn = obj_new(OBJ_NATIVE); fn->native_id = B_MUT_FIRE; fn->name = xstrdup("observerFire"); fn->proto = vm->function_proto;
            Value args[3] = { v_obj(fn), v_num(0), obsv }; timer_schedule(vm, 3, args, 0);
        }
    }
}
static void hist_set_url(VM *vm, Value loc, const char *u) {
    if (loc.t != V_OBJ) return;
    if (!u || !*u) return;
    Obj *l = loc.u.o;
    if (u[0] == '/') {
        const char *q = strchr(u, '?'), *h = strchr(u, '#');
        const char *pe = q ? q : (h ? h : u + strlen(u));
        char path[1024]; size_t pn = (size_t)(pe - u); if (pn >= sizeof(path)) pn = sizeof(path)-1; memcpy(path, u, pn); path[pn] = 0;
        obj_set(l, "pathname", v_str(path));
        if (q) { const char *se = h && h > q ? h : u + strlen(u); char *qs = xstrndup(q, (size_t)(se - q)); obj_set(l, "search", v_str(qs)); free(qs); } else obj_set(l, "search", v_str(""));
        obj_set(l, "hash", v_str(h ? h : ""));
        char *href0 = value_to_cstring(vm, get_property(vm, loc, "href")); (void)href0;
    } else {
        const char *sp = strstr(u, "://");
        if (sp) {
            char *proto = xstrndup(u, (size_t)(sp - u) + 1); obj_set(l, "protocol", v_str(proto)); free(proto);
            const char *hs = sp + 3; const char *he = hs; while (*he && *he != '/' && *he != '?' && *he != '#') he++;
            char *hostport = xstrndup(hs, (size_t)(he - hs));
            char *colon = strchr(hostport, ':'); if (colon) { *colon = 0; obj_set(l, "port", v_str(colon + 1)); } else obj_set(l, "port", v_str(""));
            obj_set(l, "hostname", v_str(hostport)); char *hp = xstrndup(hs, (size_t)(he - hs)); obj_set(l, "host", v_str(hp)); free(hp); free(hostport);
            char *orig = xstrndup(u, (size_t)(he - u)); obj_set(l, "origin", v_str(orig)); free(orig);
            const char *path = *he ? he : "/"; const char *q = strchr(path, '?'), *hh = strchr(path, '#');
            const char *pe = q ? q : (hh ? hh : path + strlen(path));
            char *p = xstrndup(path, (size_t)(pe - path)); obj_set(l, "pathname", v_str(*p ? p : "/")); free(p);
            if (q) { const char *se = hh && hh > q ? hh : u + strlen(u); char *qs = xstrndup(q, (size_t)(se - q)); obj_set(l, "search", v_str(qs)); free(qs); } else obj_set(l, "search", v_str(""));
            obj_set(l, "hash", v_str(hh ? hh : ""));
        }
    }
    obj_set(l, "href", v_str(u));
}
static void idb_schedule_fire(VM *vm, Value req, const char *type) {
    Obj *fn = obj_new(OBJ_NATIVE); fn->native_id = B_IDB_FIRE; fn->name = xstrdup("idbFire"); fn->proto = vm->function_proto;
    Value args[4] = { v_obj(fn), v_num(0), req, v_str(type) };
    timer_schedule(vm, 4, args, 0);
}
static Obj *idb_global_map(VM *vm) {
    Value gv = env_get(vm->global, "__idb_dbs");
    if (gv.t != V_OBJ) { gv = v_obj(obj_new(OBJ_OBJECT)); env_define(vm->global, "__idb_dbs", gv); }
    return gv.u.o;
}
static char *idb_key_str(VM *vm, Value k, Value keyPath, Value val) {
    if (keyPath.t == V_STR && keyPath.u.s && *keyPath.u.s && val.t == V_OBJ) {
        Value kv = get_property(vm, val, keyPath.u.s); if (kv.t != V_UNDEF) k = kv;
    }
    return value_to_cstring(vm, k);
}
static Value idb_request(VM *vm) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "result", v_undef()); obj_set(r, "error", v_null()); obj_set(r, "source", v_null()); obj_set(r, "transaction", v_null());
    obj_set(r, "readyState", v_str("pending")); obj_set(r, "onsuccess", v_null()); obj_set(r, "onerror", v_null()); obj_set(r, "onupgradeneeded", v_null()); obj_set(r, "onblocked", v_null());
    return v_obj(r);
}
static Value idb_store_new(VM *vm, const char *name, Value opts) {
    Obj *st = obj_new(OBJ_OBJECT);
    obj_set(st, "name", v_str(name)); obj_set(st, "__data", v_obj(obj_new(OBJ_OBJECT))); obj_set(st, "__keys", v_obj(obj_new(OBJ_ARRAY))); obj_set(st, "__indexes", v_obj(obj_new(OBJ_OBJECT))); obj_set(st, "__keyPath", v_null()); obj_set(st, "autoIncrement", v_bool(0));
    if (opts.t == V_OBJ) {
        Value kp = get_property(vm, opts, "keyPath"); if (kp.t != V_UNDEF) obj_set(st, "__keyPath", kp);
        Value ai = get_property(vm, opts, "autoIncrement"); if (ai.t != V_UNDEF) obj_set(st, "autoIncrement", v_bool(value_to_bool(ai)));
    }
    def_native(st, "put", B_IDB_STORE_PUT); def_native(st, "add", B_IDB_STORE_PUT); def_native(st, "get", B_IDB_STORE_GET); def_native(st, "getAll", B_IDB_STORE_GETALL);
    def_native(st, "getAllKeys", B_IDB_STORE_GETALL); def_native(st, "delete", B_IDB_STORE_DELETE); def_native(st, "clear", B_IDB_STORE_CLEAR); def_native(st, "count", B_IDB_STORE_COUNT);
    def_native(st, "getKey", B_IDB_STORE_GET); def_native(st, "openCursor", B_IDB_OPEN_CURSOR); def_native(st, "openKeyCursor", B_IDB_OPEN_CURSOR);
    def_native(st, "createIndex", B_IDB_INDEX_OP); def_native(st, "deleteIndex", B_IDB_INDEX_OP); def_native(st, "index", B_IDB_INDEX_OP); def_native(st, "indexNames", B_IDB_INDEX_OP);
    return v_obj(st);
}
static Value idb_tx_new(VM *vm, Value db, Value store_names, Value mode) {
    Obj *tx = obj_new(OBJ_OBJECT);
    obj_set(tx, "__db", db); obj_set(tx, "mode", mode.t == V_STR ? mode : v_str("readonly")); obj_set(tx, "oncomplete", v_null()); obj_set(tx, "onerror", v_null()); obj_set(tx, "onabort", v_null());
    obj_set(tx, "__stores", store_names);
    def_native(tx, "objectStore", B_IDB_TX_STORE); def_native(tx, "abort", B_IDB_ABORT); def_native(tx, "commit", B_IDB_ABORT);
    obj_set(tx, "__ops", v_num(0));
    return v_obj(tx);
}
static void idb_attach_tx(VM *vm, Value req, Value st) {
    if (st.t != V_OBJ || req.t != V_OBJ) return;
    Value tx = get_property(vm, st, "__tx");
    if (tx.t == V_OBJ) {
        obj_set(req.u.o, "__tx", tx);
        double n = value_to_number(get_property(vm, tx, "__ops")); obj_set(tx.u.o, "__ops", v_num(n + 1));
    }
}
/* ---------- WebCrypto: Crypto / SubtleCrypto / CryptoKey (pure C) ---------- */
static const unsigned char xc_sbox[256] = {
0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16 };
static void aes_expand(const unsigned char *key, int nk, unsigned char *rk) {
    int nr = nk + 6, words = 4 * (nr + 1); memcpy(rk, key, (size_t)nk * 4);
    unsigned char rcon = 1;
    for (int i = nk; i < words; i++) {
        unsigned char t[4]; memcpy(t, rk + 4 * (i - 1), 4);
        if (i % nk == 0) { unsigned char u = t[0]; t[0] = xc_sbox[t[1]] ^ rcon; t[1] = xc_sbox[t[2]]; t[2] = xc_sbox[t[3]]; t[3] = xc_sbox[u]; rcon = (unsigned char)((rcon << 1) ^ ((rcon & 0x80) ? 0x1b : 0)); }
        else if (nk > 6 && i % nk == 4) { t[0] = xc_sbox[t[0]]; t[1] = xc_sbox[t[1]]; t[2] = xc_sbox[t[2]]; t[3] = xc_sbox[t[3]]; }
        for (int j = 0; j < 4; j++) rk[4 * i + j] = rk[4 * (i - nk) + j] ^ t[j];
    }
}
static unsigned char xtime(unsigned char x) { return (unsigned char)((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }
static void aes_encrypt_block(const unsigned char *rk, int nr, const unsigned char in[16], unsigned char out[16]) {
    unsigned char s[16]; for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= nr; r++) {
        for (int i = 0; i < 16; i++) s[i] = xc_sbox[s[i]];
        unsigned char t[16]; t[0]=s[0]; t[4]=s[4]; t[8]=s[8]; t[12]=s[12]; t[1]=s[5]; t[5]=s[9]; t[9]=s[13]; t[13]=s[1]; t[2]=s[10]; t[6]=s[14]; t[10]=s[2]; t[14]=s[6]; t[3]=s[15]; t[7]=s[3]; t[11]=s[7]; t[15]=s[11];
        if (r != nr) { for (int c = 0; c < 4; c++) { unsigned char a0 = t[c*4], a1 = t[c*4+1], a2 = t[c*4+2], a3 = t[c*4+3]; unsigned char xr = a0 ^ a1 ^ a2 ^ a3; t[c*4] ^= xr ^ xtime(a0 ^ a1); t[c*4+1] ^= xr ^ xtime(a1 ^ a2); t[c*4+2] ^= xr ^ xtime(a2 ^ a3); t[c*4+3] ^= xr ^ xtime(a3 ^ a0); } }
        for (int i = 0; i < 16; i++) s[i] = t[i] ^ rk[16 * r + i];
    }
    memcpy(out, s, 16);
}
static void gcm_gmul(const unsigned char x[16], const unsigned char y[16], unsigned char out[16]) {
    unsigned char z[16] = {0}, v[16]; memcpy(v, y, 16);
    for (int i = 0; i < 128; i++) {
        if ((x[i / 8] >> (7 - (i % 8))) & 1) for (int j = 0; j < 16; j++) z[j] ^= v[j];
        int lsb = v[15] & 1; unsigned char carry = 0;
        for (int j = 0; j < 16; j++) { unsigned char nc = (unsigned char)(v[j] & 1); v[j] = (unsigned char)((v[j] >> 1) | (carry << 7)); carry = nc; }
        if (lsb) v[0] ^= 0xe1;
    }
    memcpy(out, z, 16);
}
static void gcm_ghash_update(const unsigned char h[16], unsigned char y[16], const unsigned char *data, size_t n) {
    while (n > 0) { size_t take = n < 16 ? n : 16; unsigned char blk[16]; memset(blk, 0, 16); memcpy(blk, data, take); for (int i = 0; i < 16; i++) y[i] ^= blk[i]; gcm_gmul(y, h, y); data += take; n -= take; }
}
static void gcm_inc32(unsigned char cb[16]) { for (int i = 15; i >= 12; i--) { cb[i]++; if (cb[i] != 0) break; } }
static void aes_gcm_run(const unsigned char *key, int keylen, const unsigned char *iv, size_t ivlen, const unsigned char *aad, size_t aadlen, const unsigned char *in, size_t n, unsigned char *out, unsigned char tag[16], int decrypt) {
    int nk = keylen == 32 ? 8 : keylen == 24 ? 6 : 4, nr = nk + 6; unsigned char rk[240]; aes_expand(key, nk, rk);
    unsigned char zero[16] = {0}, h[16], j0[16]; aes_encrypt_block(rk, nr, zero, h);
    if (ivlen == 12) { memcpy(j0, iv, 12); memset(j0 + 12, 0, 4); j0[15] = 1; }
    else { memset(j0, 0, 16); gcm_ghash_update(h, j0, iv, ivlen); unsigned char lb[16] = {0}; unsigned long long bits = (unsigned long long)ivlen * 8; for (int i = 0; i < 8; i++) lb[15 - i] = (unsigned char)(bits >> (8 * i)); gcm_ghash_update(h, j0, lb, 16); }
    unsigned char cb[16]; memcpy(cb, j0, 16); unsigned char ks[16]; size_t off = 0;
    while (off < n) { gcm_inc32(cb); aes_encrypt_block(rk, nr, cb, ks); size_t take = n - off < 16 ? n - off : 16; for (size_t i = 0; i < take; i++) out[off + i] = in[off + i] ^ ks[i]; off += take; }
    unsigned char y[16] = {0};
    if (aadlen) gcm_ghash_update(h, y, aad, aadlen);
    const unsigned char *cdata = decrypt ? in : out;
    if (n) gcm_ghash_update(h, y, cdata, n);
    unsigned char lb[16] = {0}; unsigned long long ab = (unsigned long long)aadlen * 8, cb2 = (unsigned long long)n * 8; for (int i = 0; i < 8; i++) { lb[7 - i] = (unsigned char)(ab >> (8 * i)); lb[15 - i] = (unsigned char)(cb2 >> (8 * i)); }
    gcm_ghash_update(h, y, lb, 16);
    unsigned char ej[16]; aes_encrypt_block(rk, nr, j0, ej); for (int i = 0; i < 16; i++) tag[i] = y[i] ^ ej[i];
    (void)keylen;
}

static void hmac_hash(int which, const unsigned char *key, size_t klen, const unsigned char *msg, size_t mlen, unsigned char *out, size_t *olen);
static int crypto_hash_len(int w);
static Value chacha_order_usages(VM *vm, Value usages);
static unsigned char xc_inv_sbox[256];
static int xc_inv_sbox_ready = 0;
static unsigned char aes_gf_mul(unsigned char a, unsigned char b) {
    unsigned char p = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1) p ^= a;
        int hi = a & 0x80;
        a = (unsigned char)(a << 1);
        if (hi) a ^= 0x1b;
        b >>= 1;
    }
    return p;
}
static void aes_decrypt_block(const unsigned char *rk, int nr, const unsigned char in[16], unsigned char out[16]) {
    if (!xc_inv_sbox_ready) {
        for (int i = 0; i < 256; i++) xc_inv_sbox[xc_sbox[i]] = (unsigned char)i;
        xc_inv_sbox_ready = 1;
    }
    unsigned char s[16], t[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[16 * nr + i];
    for (int r = nr - 1; r >= 0; r--) {
        t[0]=s[0]; t[4]=s[4]; t[8]=s[8]; t[12]=s[12];
        t[1]=s[13]; t[5]=s[1]; t[9]=s[5]; t[13]=s[9];
        t[2]=s[10]; t[6]=s[14]; t[10]=s[2]; t[14]=s[6];
        t[3]=s[7]; t[7]=s[11]; t[11]=s[15]; t[15]=s[3];
        for (int i = 0; i < 16; i++) s[i] = xc_inv_sbox[t[i]] ^ rk[16 * r + i];
        if (r > 0) {
            for (int c = 0; c < 4; c++) {
                unsigned char a0=s[c*4], a1=s[c*4+1], a2=s[c*4+2], a3=s[c*4+3];
                t[c*4]   = (unsigned char)(aes_gf_mul(a0,14) ^ aes_gf_mul(a1,11) ^ aes_gf_mul(a2,13) ^ aes_gf_mul(a3,9));
                t[c*4+1] = (unsigned char)(aes_gf_mul(a0,9)  ^ aes_gf_mul(a1,14) ^ aes_gf_mul(a2,11) ^ aes_gf_mul(a3,13));
                t[c*4+2] = (unsigned char)(aes_gf_mul(a0,13) ^ aes_gf_mul(a1,9)  ^ aes_gf_mul(a2,14) ^ aes_gf_mul(a3,11));
                t[c*4+3] = (unsigned char)(aes_gf_mul(a0,11) ^ aes_gf_mul(a1,13) ^ aes_gf_mul(a2,9)  ^ aes_gf_mul(a3,14));
            }
            memcpy(s, t, 16);
        }
    }
    memcpy(out, s, 16);
}
static unsigned char *crypto_aes_cbc_run(const unsigned char *key, size_t kn, const unsigned char *iv, const unsigned char *in, size_t n, int decrypt, int padding, size_t *out_n, const char **ename, const char **emsg) {
    if (((decrypt || !padding) && (n % 16) != 0) || (decrypt && padding && n == 0)) { *ename = "OperationError"; *emsg = "AES-CBC data length is invalid"; return NULL; }
    int nk = kn == 32 ? 8 : kn == 24 ? 6 : 4, nr = nk + 6;
    unsigned char rk[240]; aes_expand(key, nk, rk);
    if (!decrypt) {
        size_t pad = padding ? 16 - (n % 16) : 0;
        size_t total = n + pad;
        unsigned char *out = (unsigned char *)malloc(total ? total : 1);
        if (!out) { *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
        unsigned char prev[16]; memcpy(prev, iv, 16);
        for (size_t off = 0; off < total; off += 16) {
            unsigned char blk[16], enc[16];
            for (size_t i = 0; i < 16; i++) {
                size_t idx = off + i;
                if (idx < n) blk[i] = in[idx];
                else blk[i] = padding ? (unsigned char)pad : 0;
            }
            for (int i = 0; i < 16; i++) blk[i] ^= prev[i];
            aes_encrypt_block(rk, nr, blk, enc);
            memcpy(out + off, enc, 16); memcpy(prev, enc, 16);
        }
        *out_n = total; return out;
    }
    unsigned char *tmp = (unsigned char *)malloc(n ? n : 1);
    if (!tmp) { *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    unsigned char prev[16]; memcpy(prev, iv, 16);
    for (size_t off = 0; off < n; off += 16) {
        unsigned char dec[16];
        aes_decrypt_block(rk, nr, in + off, dec);
        for (int i = 0; i < 16; i++) tmp[off + (size_t)i] = dec[i] ^ prev[i];
        memcpy(prev, in + off, 16);
    }
    size_t len = n;
    if (padding) {
        unsigned char pad = tmp[n - 1];
        if (pad < 1 || pad > 16 || pad > n) { free(tmp); *ename = "OperationError"; *emsg = "AES-CBC invalid padding"; return NULL; }
        for (size_t i = 0; i < pad; i++) if (tmp[n - 1 - i] != pad) { free(tmp); *ename = "OperationError"; *emsg = "AES-CBC invalid padding"; return NULL; }
        len -= pad;
    }
    unsigned char *out = (unsigned char *)malloc(len ? len : 1);
    if (!out) { free(tmp); *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    if (len) memcpy(out, tmp, len);
    free(tmp); *out_n = len; return out;
}
static unsigned char *crypto_aes_ctr_run(const unsigned char *key, size_t kn, const unsigned char *ctr, size_t ctrn, int counter_bits, const unsigned char *in, size_t n, size_t *out_n, const char **ename, const char **emsg) {
    unsigned char *out = (unsigned char *)malloc(n ? n : 1);
    if (!out) { *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    int nk = kn == 32 ? 8 : kn == 24 ? 6 : 4, nr = nk + 6;
    unsigned char rk[240]; aes_expand(key, nk, rk);
    unsigned char cb[16]; memcpy(cb, ctr, 16);
    size_t blocks = (n + 15) / 16;
    size_t cbits = (size_t)counter_bits;
    size_t pos = 0;
    for (size_t b = 0; b < blocks; b++) {
        unsigned char ks[16]; aes_encrypt_block(rk, nr, cb, ks);
        size_t take = n - pos < 16 ? n - pos : 16;
        for (size_t i = 0; i < take; i++) out[pos + i] = in[pos + i] ^ ks[i];
        pos += take;
        if (b + 1 < blocks) {
            int carry = 1;
            for (size_t bit = 0; bit < cbits && carry; bit++) {
                size_t bi = 15 - bit / 8;
                unsigned char mask = (unsigned char)(1u << (bit % 8));
                if (cb[bi] & mask) cb[bi] = (unsigned char)(cb[bi] & ~mask);
                else { cb[bi] |= mask; carry = 0; }
            }
            if (carry) { free(out); *ename = "OperationError"; *emsg = "AES-CTR counter overflow"; return NULL; }
        }
    }
    *out_n = n; return out;
}

/* ---------- w227: WebCrypto AES-KW (RFC 3394, pure C) ---------- */
static const char *const crypto_aes_kw_usage[] = { "wrapKey", "unwrapKey", NULL };
static unsigned char *crypto_aes_kw_wrap(const unsigned char *kek, size_t kn, const unsigned char *plain, size_t n, size_t *out_n, const char **ename, const char **emsg) {
    if (n < 16 || (n % 8) != 0) { *ename = "OperationError"; *emsg = "The operation failed for an operation-specific reason"; return NULL; }
    int nk = kn == 32 ? 8 : kn == 24 ? 6 : 4, nr = nk + 6;
    unsigned char rk[240]; aes_expand(kek, nk, rk);
    size_t nblk = n / 8;
    unsigned char *out = (unsigned char *)malloc(n + 8);
    if (!out) { *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    unsigned char a[8] = {0xA6,0xA6,0xA6,0xA6,0xA6,0xA6,0xA6,0xA6};
    memcpy(out + 8, plain, n);
    for (int j = 0; j < 6; j++) {
        for (size_t i = 0; i < nblk; i++) {
            unsigned char blk[16], enc[16];
            memcpy(blk, a, 8); memcpy(blk + 8, out + 8 + i * 8, 8);
            aes_encrypt_block(rk, nr, blk, enc);
            uint64_t t = (uint64_t)nblk * (uint64_t)j + (uint64_t)i + 1;
            for (int q = 0; q < 8; q++) a[q] = (unsigned char)(enc[q] ^ (unsigned char)(t >> (56 - 8 * q)));
            memcpy(out + 8 + i * 8, enc + 8, 8);
        }
    }
    memcpy(out, a, 8);
    *out_n = n + 8;
    return out;
}
static unsigned char *crypto_aes_kw_unwrap(const unsigned char *kek, size_t kn, const unsigned char *ct, size_t n, size_t *out_n, const char **ename, const char **emsg) {
    if (n < 24 || (n % 8) != 0) { *ename = "OperationError"; *emsg = "The operation failed for an operation-specific reason"; return NULL; }
    int nk = kn == 32 ? 8 : kn == 24 ? 6 : 4, nr = nk + 6;
    unsigned char rk[240]; aes_expand(kek, nk, rk);
    size_t nblk = (n - 8) / 8;
    unsigned char *out = (unsigned char *)malloc(n);
    if (!out) { *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    unsigned char a[8]; memcpy(a, ct, 8);
    memcpy(out + 8, ct + 8, n - 8);
    for (int j = 5; j >= 0; j--) {
        for (size_t idx = nblk; idx > 0; idx--) {
            size_t i = idx - 1;
            uint64_t t = (uint64_t)nblk * (uint64_t)j + (uint64_t)idx;
            unsigned char blk[16], dec[16];
            for (int q = 0; q < 8; q++) blk[q] = (unsigned char)(a[q] ^ (unsigned char)(t >> (56 - 8 * q)));
            memcpy(blk + 8, out + 8 + i * 8, 8);
            aes_decrypt_block(rk, nr, blk, dec);
            memcpy(a, dec, 8);
            memcpy(out + 8 + i * 8, dec + 8, 8);
        }
    }
    static const unsigned char iv[8] = {0xA6,0xA6,0xA6,0xA6,0xA6,0xA6,0xA6,0xA6};
    unsigned char diff = 0;
    for (int i = 0; i < 8; i++) diff |= (unsigned char)(a[i] ^ iv[i]);
    if (diff) { free(out); *ename = "OperationError"; *emsg = "The operation failed for an operation-specific reason"; return NULL; }
    memmove(out, out + 8, n - 8);
    *out_n = n - 8;
    return out;
}
static unsigned char *crypto_hkdf_run(int hw, const unsigned char *key, size_t kn, const unsigned char *salt, size_t saltn, const unsigned char *info, size_t infon, size_t outlen, const char **ename, const char **emsg) {
    int hlen = crypto_hash_len(hw);
    if (outlen > (size_t)255 * (size_t)hlen) { *ename = "OperationError"; *emsg = "HKDF output length exceeds 255 * hash length"; return NULL; }
    unsigned char zeros[128] = {0};
    unsigned char prk[64]; size_t plen = 0;
    hmac_hash(hw, saltn ? salt : zeros, saltn ? saltn : (size_t)hlen, key, kn, prk, &plen);
    unsigned char *out = (unsigned char *)malloc(outlen ? outlen : 1);
    if (!out) { *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    unsigned char *msg = (unsigned char *)malloc((size_t)hlen + infon + 1);
    if (!msg) { free(out); *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    size_t pos = 0; unsigned char prev[64]; size_t prevn = 0;
    for (unsigned ctr = 1; pos < outlen; ctr++) {
        size_t m = 0;
        if (prevn) { memcpy(msg, prev, prevn); m += prevn; }
        if (infon) { memcpy(msg + m, info, infon); m += infon; }
        msg[m++] = (unsigned char)ctr;
        size_t olen = 0; hmac_hash(hw, prk, plen, msg, m, prev, &olen); prevn = olen;
        size_t take = outlen - pos < prevn ? outlen - pos : prevn;
        memcpy(out + pos, prev, take); pos += take;
    }
    free(msg); return out;
}


/* ---------- w231: Keccak-p / SHA3 / TurboSHAKE / KT128 / KT256 (pure C) ---------- */
static void ks_f1600(uint64_t st[25], int nrounds) {
    static const uint64_t rc[24] = {
        0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808aULL, 0x8000000080008000ULL,
        0x000000000000808bULL, 0x0000000080000001ULL, 0x8000000080008081ULL, 0x8000000000008009ULL,
        0x000000000000008aULL, 0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000aULL,
        0x000000008000808bULL, 0x800000000000008bULL, 0x8000000000008089ULL, 0x8000000000008003ULL,
        0x8000000000008002ULL, 0x8000000000000080ULL, 0x000000000000800aULL, 0x800000008000000aULL,
        0x8000000080008081ULL, 0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL };
    static const int rotc[24] = {1,3,6,10,15,21,28,36,45,55,2,14,27,41,56,8,25,43,62,18,39,61,20,44};
    static const int piln[24] = {10,7,11,17,18,3,5,16,8,21,24,4,15,23,19,13,12,2,20,14,22,9,6,1};
    int r0 = 24 - nrounds;
    for (int r = r0; r < 24; r++) {
        uint64_t bc[5], t;
        for (int i = 0; i < 5; i++) bc[i] = st[i] ^ st[i + 5] ^ st[i + 10] ^ st[i + 15] ^ st[i + 20];
        for (int i = 0; i < 5; i++) { t = bc[(i + 4) % 5] ^ ((bc[(i + 1) % 5] << 1) | (bc[(i + 1) % 5] >> 63)); for (int j = 0; j < 25; j += 5) st[j + i] ^= t; }
        t = st[1];
        for (int i = 0; i < 24; i++) {
            int j = piln[i]; bc[0] = st[j];
            st[j] = (t << rotc[i]) | (t >> (64 - rotc[i])); t = bc[0];
        }
        for (int j = 0; j < 25; j += 5) { for (int i = 0; i < 5; i++) bc[i] = st[j + i]; for (int i = 0; i < 5; i++) st[j + i] = bc[i] ^ ((~bc[(i + 1) % 5]) & bc[(i + 2) % 5]); }
        st[0] ^= rc[r];
    }
}
static void ks_sponge_xof(int rate, int nrounds, unsigned char suffix, const unsigned char *in, size_t inlen, unsigned char *out, size_t outlen) {
    uint64_t st[25]; memset(st, 0, sizeof(st));
    while (inlen >= (size_t)rate) {
        for (int i = 0; i < rate; i++) { size_t w = (size_t)i / 8; int sh = (int)((i % 8) * 8); st[w] ^= ((uint64_t)in[i]) << sh; }
        ks_f1600(st, nrounds); in += rate; inlen -= (size_t)rate;
    }
    unsigned char blk[200]; memset(blk, 0, sizeof(blk));
    if (inlen) memcpy(blk, in, inlen);
    blk[inlen] ^= suffix; blk[rate - 1] ^= 0x80;
    for (int i = 0; i < rate; i++) { size_t w = (size_t)i / 8; int sh = (int)((i % 8) * 8); st[w] ^= ((uint64_t)blk[i]) << sh; }
    ks_f1600(st, nrounds);
    while (outlen > 0) {
        unsigned char ob[200];
        for (int i = 0; i < 25; i++) { uint64_t v = st[i]; for (int j = 0; j < 8; j++) ob[8 * i + j] = (unsigned char)(v >> (8 * j)); }
        size_t take = outlen < (size_t)rate ? outlen : (size_t)rate;
        memcpy(out, ob, take); out += take; outlen -= take;
        if (outlen) ks_f1600(st, nrounds);
    }
}
static void sha3_digest_w(int which, const unsigned char *in, size_t inlen, unsigned char *out) {
    if (which == 4) ks_sponge_xof(136, 24, 0x06, in, inlen, out, 32);
    else if (which == 5) ks_sponge_xof(104, 24, 0x06, in, inlen, out, 48);
    else ks_sponge_xof(72, 24, 0x06, in, inlen, out, 64);
}
static int kt_hash(int is256, const unsigned char *msg, size_t mlen, const unsigned char *cust, size_t clen, unsigned char *out, size_t olen) {
    int rate = is256 ? 136 : 168;
    size_t cvlen = is256 ? 64 : 32;
    size_t need = mlen + clen + 10;
    unsigned char *S = (unsigned char *)malloc(need ? need : 1);
    if (!S) return 0;
    if (mlen) memcpy(S, msg, mlen);
    if (clen && cust) memcpy(S + mlen, cust, clen);
    size_t pos = mlen + clen;
    unsigned char rev[10]; int n = 0; size_t x = clen;
    while (x > 0) { rev[n++] = (unsigned char)(x & 255); x >>= 8; }
    for (int i = n - 1; i >= 0; i--) S[pos++] = rev[i];
    S[pos++] = (unsigned char)n;
    size_t total = pos;
    if (total <= 8192) {
        ks_sponge_xof(rate, 12, 0x07, S, total, out, olen);
        free(S); return 1;
    }
    size_t nblocks = (total - 8192 + 8191) / 8192;
    size_t fncap = 8192 + 8 + nblocks * cvlen + 12;
    unsigned char *FN = (unsigned char *)malloc(fncap);
    if (!FN) { free(S); return 0; }
    memcpy(FN, S, 8192);
    memset(FN + 8192, 0, 8); FN[8192] = 0x03;
    size_t off = 8192, fi = 8200;
    while (off < total) {
        size_t bs = total - off < 8192 ? total - off : 8192;
        ks_sponge_xof(rate, 12, 0x0B, S + off, bs, FN + fi, cvlen);
        fi += cvlen; off += bs;
    }
    n = 0; x = nblocks;
    while (x > 0) { rev[n++] = (unsigned char)(x & 255); x >>= 8; }
    for (int i = n - 1; i >= 0; i--) FN[fi++] = rev[i];
    FN[fi++] = (unsigned char)n;
    FN[fi++] = 0xFF; FN[fi++] = 0xFF;
    ks_sponge_xof(rate, 12, 0x06, FN, fi, out, olen);
    free(FN); free(S); return 1;
}

static int ks_left_enc_len(size_t x) { int n = 0; do { n++; x >>= 8; } while (x); return 1 + n; }
static int ks_right_enc_len(size_t x) { int n = 0; do { n++; x >>= 8; } while (x); return 1 + n; }
static int ks_left_enc(size_t x, unsigned char *out) {
    int n = 0; size_t t = x;
    do { n++; t >>= 8; } while (t);
    out[0] = (unsigned char)n;
    for (int i = 0; i < n; i++) out[1 + i] = (unsigned char)((x >> (8 * (n - 1 - i))) & 0xFF);
    return 1 + n;
}
static int ks_right_enc(size_t x, unsigned char *out) {
    int n = 0; size_t t = x;
    do { n++; t >>= 8; } while (t);
    for (int i = 0; i < n; i++) out[i] = (unsigned char)((x >> (8 * (n - 1 - i))) & 0xFF);
    out[n] = (unsigned char)n;
    return 1 + n;
}
static void ks_kmac_hash(int is256, const unsigned char *key, size_t klen, const unsigned char *msg, size_t mlen,
                         const unsigned char *cust, size_t clen, unsigned int outbits, unsigned char *out) {
    size_t rate = is256 ? 136 : 168;
    size_t raw_ns = (size_t)ks_left_enc_len(32) + 4 + (size_t)ks_left_enc_len(clen * 8) + clen;
    size_t pad_ns = ((ks_left_enc_len(rate) + raw_ns + rate - 1) / rate) * rate;
    size_t raw_k = (size_t)ks_left_enc_len(klen * 8) + klen;
    size_t pad_k = ((ks_left_enc_len(rate) + raw_k + rate - 1) / rate) * rate;
    size_t total = pad_ns + pad_k + mlen + (size_t)ks_right_enc_len(outbits);
    unsigned char *buf = (unsigned char *)malloc(total ? total : 1);
    if (!buf) return;
    size_t pos = 0;
    pos += (size_t)ks_left_enc(rate, buf + pos);
    pos += (size_t)ks_left_enc(32, buf + pos);
    memcpy(buf + pos, "KMAC", 4); pos += 4;
    pos += (size_t)ks_left_enc(clen * 8, buf + pos);
    if (clen) { memcpy(buf + pos, cust, clen); pos += clen; }
    while (pos % rate) buf[pos++] = 0;
    pos += (size_t)ks_left_enc(rate, buf + pos);
    pos += (size_t)ks_left_enc(klen * 8, buf + pos);
    if (klen) { memcpy(buf + pos, key, klen); pos += klen; }
    while (pos % rate) buf[pos++] = 0;
    if (mlen) { memcpy(buf + pos, msg, mlen); pos += mlen; }
    pos += (size_t)ks_right_enc(outbits, buf + pos);
    ks_sponge_xof((int)rate, 24, 0x04, buf, pos, out, (size_t)(outbits / 8));
    free(buf);
}
static void hmac_hash(int which, const unsigned char *key, size_t klen, const unsigned char *msg, size_t mlen, unsigned char *out, size_t *olen) {
    size_t block = (which == 2 || which == 3) ? 128 : which == 4 ? 136 : which == 5 ? 104 : which == 6 ? 72 : 64;
    size_t dlen = which == 0 ? 20 : which == 1 ? 32 : which == 2 ? 48 : which == 3 ? 64 : which == 4 ? 32 : which == 5 ? 48 : 64;
    unsigned char k[136] = {0};
    if (klen > block) {
        unsigned char tmp[64];
        if (which == 0) sha1_digest(key, klen, tmp);
        else if (which == 1) sha256_digest(key, klen, tmp);
        else if (which == 4 || which == 5 || which == 6) sha3_digest_w(which, key, klen, tmp);
        else sha512_digest(key, klen, tmp, which == 2);
        memcpy(k, tmp, dlen);
    } else memcpy(k, key, klen);
    size_t need = block + (mlen > dlen ? mlen : dlen);
    unsigned char *buf = (unsigned char *)malloc(need ? need : 1);
    if (!buf) { *olen = 0; return; }
    for (size_t i = 0; i < block; i++) buf[i] = k[i] ^ 0x36;
    if (mlen) memcpy(buf + block, msg, mlen);
    unsigned char inner[64];
    if (which == 0) sha1_digest(buf, block + mlen, inner);
    else if (which == 1) sha256_digest(buf, block + mlen, inner);
    else if (which == 4 || which == 5 || which == 6) sha3_digest_w(which, buf, block + mlen, inner);
    else sha512_digest(buf, block + mlen, inner, which == 2);
    for (size_t i = 0; i < block; i++) buf[i] = k[i] ^ 0x5c;
    memcpy(buf + block, inner, dlen);
    if (which == 0) sha1_digest(buf, block + dlen, out);
    else if (which == 1) sha256_digest(buf, block + dlen, out);
    else if (which == 4 || which == 5 || which == 6) sha3_digest_w(which, buf, block + dlen, out);
    else sha512_digest(buf, block + dlen, out, which == 2);
    *olen = dlen; free(buf);
}
static const char *crypto_hash_canon(int w) {
    return w == 0 ? "SHA-1" : w == 1 ? "SHA-256" : w == 2 ? "SHA-384" : w == 3 ? "SHA-512" : w == 4 ? "SHA3-256" : w == 5 ? "SHA3-384" : w == 6 ? "SHA3-512" : "";
}
static int crypto_hash_id(const char *nm) {
    if (!nm) return -1;
    char up[16]; size_t n = strlen(nm); if (n >= sizeof(up)) return -1;
    for (size_t i = 0; i <= n; i++) up[i] = (char)toupper((unsigned char)nm[i]);
    if (!strcmp(up, "SHA-1")) return 0;
    if (!strcmp(up, "SHA-256")) return 1;
    if (!strcmp(up, "SHA-384")) return 2;
    if (!strcmp(up, "SHA-512")) return 3;
    if (!strcmp(up, "SHA3-256")) return 4;
    if (!strcmp(up, "SHA3-384")) return 5;
    if (!strcmp(up, "SHA3-512")) return 6;
    return -1;
}
static int crypto_hash_len(int w) { return w == 0 ? 20 : w == 1 ? 32 : w == 2 ? 48 : (w == 3 || w == 6) ? 64 : w == 4 ? 32 : w == 5 ? 48 : 64; }
static int crypto_hash_block_bits(int w) { return (w == 2 || w == 3) ? 1024 : w == 4 ? 1088 : w == 5 ? 832 : w == 6 ? 576 : 512; }
static void crypto_hash_bytes(int w, const unsigned char *msg, size_t len, unsigned char *out, size_t *olen) {
    if (w == 0) { sha1_digest(msg, len, out); *olen = 20; }
    else if (w == 1) { sha256_digest(msg, len, out); *olen = 32; }
    else if (w == 2) { sha512_digest(msg, len, out, 1); *olen = 48; }
    else if (w == 4) { sha3_digest_w(4, msg, len, out); *olen = 32; }
    else if (w == 5) { sha3_digest_w(5, msg, len, out); *olen = 48; }
    else if (w == 6) { sha3_digest_w(6, msg, len, out); *olen = 64; }
    else { sha512_digest(msg, len, out, 0); *olen = 64; }
}
static unsigned char *crypto_bs_copy(Value v, size_t *out_len) {
    *out_len = 0;
    if (v.t != V_OBJ || !v.u.o) return NULL;
    Obj *o = v.u.o;
    Obj *buf = NULL; size_t off = 0, len = 0, es = 1;
    if (o->is_arraybuffer || o->is_sharedarraybuffer) {
        if (o->is_arraybuffer && (o->ab_detached || ta_buffer_detached(o))) { unsigned char *e = (unsigned char *)malloc(1); return e; }
        Obj *bytes = ta_buffer_bytes(o);
        if (!bytes) { unsigned char *e = (unsigned char *)malloc(1); return e; }
        buf = o; off = 0; len = (size_t)bytes->len;
    } else if (o->ta_kind > 0) {
        buf = o->ta_buffer;
        if (!buf || !buf->is_arraybuffer) return NULL;
        if (buf->ab_detached || ta_buffer_detached(buf)) { unsigned char *e = (unsigned char *)malloc(1); return e; }
        Obj *bytes = ta_buffer_bytes(buf); if (!bytes) return NULL;
        off = (size_t)(o->ta_offset > 0 ? o->ta_offset : 0);
        es = (size_t)(o->ta_esize > 0 ? o->ta_esize : 1);
        len = (size_t)(o->ta_length > 0 ? o->ta_length : 0) * es;
        if (off > (size_t)bytes->len) { *out_len = 0; unsigned char *e = (unsigned char *)malloc(1); return e; }
        if (off + len > (size_t)bytes->len) len = (size_t)bytes->len - off;
    } else if (o->is_dataview) {
        buf = o->dv_buffer;
        if (!buf || !buf->is_arraybuffer) return NULL;
        if (buf->ab_detached || ta_buffer_detached(buf)) { unsigned char *e = (unsigned char *)malloc(1); return e; }
        Obj *bytes = ta_buffer_bytes(buf); if (!bytes) return NULL;
        off = (size_t)(o->dv_offset > 0 ? o->dv_offset : 0);
        len = (size_t)(o->dv_length > 0 ? o->dv_length : 0);
        if (off > (size_t)bytes->len) { *out_len = 0; unsigned char *e = (unsigned char *)malloc(1); return e; }
        if (off + len > (size_t)bytes->len) len = (size_t)bytes->len - off;
    } else return NULL;
    Obj *bytes = ta_buffer_bytes(buf);
    if (!bytes) return NULL;
    unsigned char *p = (unsigned char *)malloc(len + 1);
    if (!p) return NULL;
    for (size_t i = 0; i < len; i++) p[i] = (unsigned char)((unsigned)value_to_number(bytes->items[off + i]) & 0xFFu);
    *out_len = len;
    return p;
}
static void crypto_random_bytes(unsigned char *out, size_t n) {
    size_t got = 0;
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) {
        while (got < n) { size_t r = fread(out + got, 1, n - got, f); if (r == 0) break; got += r; }
        fclose(f);
    }
    while (got < n) out[got++] = (unsigned char)(rand() & 0xFF);
}
static Value crypto_error_value(VM *vm, const char *name, const char *msg) {
    if (name && !strcmp(name, "TypeError")) {
        Obj *e = obj_new(OBJ_ERROR);
        Obj *ep = xc_error_intrinsic_proto(vm, XE_IDX_TYPEERROR);
        if (ep) e->proto = ep;
        obj_define_data(e, "message", v_str(msg ? msg : ""), 1, 0, 1);
        return v_obj(e);
    }
    Obj *e = dom_exception_alloc(vm, msg ? msg : "", name ? name : "OperationError");
    return v_obj(e);
}
static Value crypto_reject(VM *vm, Obj *p, const char *name, const char *msg) {
    promise_settle(vm, p, 2, crypto_error_value(vm, name, msg));
    return v_obj(p);
}
static char *crypto_alg_upper(VM *vm, Value alg) {
    Value nv = alg.t == V_OBJ ? get_property(vm, alg, "name") : alg;
    char *s = value_to_cstring(vm, nv);
    if (!s) return xstrdup("");
    for (char *q = s; *q; q++) *q = (char)toupper((unsigned char)*q);
    return s;
}
static int crypto_hash_from_value(VM *vm, Value hashv, char out[16]) {
    Value nv = hashv.t == V_OBJ ? get_property(vm, hashv, "name") : hashv;
    char *raw = value_to_cstring(vm, nv);
    if (!raw) return -1;
    int w = crypto_hash_id(raw);
    if (w >= 0) { strncpy(out, crypto_hash_canon(w), 15); out[15] = 0; }
    free(raw);
    return w;
}
static int crypto_usage_allowed(const char *u, const char *const *allowed) {
    for (int i = 0; allowed[i]; i++) if (!strcmp(u, allowed[i])) return 1;
    return 0;
}
static int crypto_parse_usages(VM *vm, Value uv, const char *const *allowed, int allow_empty, Value *out, const char **ename, const char **emsg) {
    if (uv.t != V_OBJ || !uv.u.o || uv.u.o->type != OBJ_ARRAY) {
        *ename = "TypeError"; *emsg = "Usages must be a sequence of key usages"; return 0;
    }
    Obj *a = obj_new(OBJ_ARRAY);
    for (int i = 0; i < uv.u.o->len; i++) {
        char *u = value_to_cstring(vm, uv.u.o->items[i]);
        if (vm_stopped(vm)) { free(u); *ename = "TypeError"; *emsg = "Invalid key usage value"; return 0; }
        if (!u) continue;
        if (!crypto_usage_allowed(u, allowed)) { free(u); *ename = "SyntaxError"; *emsg = "Unsupported key usage for the key algorithm"; return 0; }
        int dup = 0;
        for (int j = 0; j < a->len; j++) {
            const char *e = a->items[j].t == V_STR ? a->items[j].u.s : "";
            if (!strcmp(e, u)) { dup = 1; break; }
        }
        if (!dup) array_push_raw(a, v_str(u));
        free(u);
    }
    if (a->len == 0 && !allow_empty) { *ename = "SyntaxError"; *emsg = "Usages cannot be empty when creating a key."; return 0; }
    *out = v_obj(a);
    return 1;
}
static int crypto_parse_usages_label(VM *vm, Value uv, const char *const *allowed, const char *label, int import_empty, Value *out, const char **ename, const char **emsg) {
    if (uv.t != V_OBJ || !uv.u.o || uv.u.o->type != OBJ_ARRAY) {
        *ename = "TypeError"; *emsg = "Usages must be a sequence of key usages"; return 0;
    }
    Obj *a = obj_new(OBJ_ARRAY);
    for (int i = 0; i < uv.u.o->len; i++) {
        char *u = value_to_cstring(vm, uv.u.o->items[i]);
        if (vm_stopped(vm)) { free(u); *ename = "TypeError"; *emsg = "Invalid key usage value"; return 0; }
        if (!u) continue;
        if (!crypto_usage_allowed(u, allowed)) {
            free(u); *ename = "SyntaxError";
            static char buf[128];
            snprintf(buf, sizeof(buf), "Unsupported key usage for %s key", label);
            *emsg = buf; return 0;
        }
        int dup = 0;
        for (int j = 0; j < a->len; j++) {
            const char *e = a->items[j].t == V_STR ? a->items[j].u.s : "";
            if (!strcmp(e, u)) { dup = 1; break; }
        }
        if (!dup) array_push_raw(a, v_str(u));
        free(u);
    }
    if (a->len == 0) {
        *ename = "SyntaxError";
        *emsg = import_empty ? "Usages cannot be empty when importing a secret key." : "Usages cannot be empty when creating a key.";
        return 0;
    }
    *out = v_obj(a);
    return 1;
}
static Obj *crypto_new_key(VM *vm, const char *type, const char *alg, int hashw, int bits, const unsigned char *raw, size_t n, int extractable, Value usages) {
    Obj *k = obj_new(OBJ_OBJECT);
    k->is_cryptokey = 1;
    if (vm->cryptokey_proto) k->proto = vm->cryptokey_proto;
    obj_set(k, "type", v_str(type));
    Obj *al = obj_new(OBJ_OBJECT);
    obj_set(al, "name", v_str(alg));
    if (bits >= 0 && strcmp(alg, "ChaCha20-Poly1305")) obj_set(al, "length", v_num((double)bits));
    if (hashw >= 0) {
        Obj *ho = obj_new(OBJ_OBJECT);
        obj_set(ho, "name", v_str(crypto_hash_canon(hashw)));
        obj_set(al, "hash", v_obj(ho));
    }
    obj_set(k, "algorithm", v_obj(al));
    obj_set(k, "extractable", v_bool(extractable));
    obj_set(k, "usages", usages);
    obj_set(k, "__raw", ab_from_bytes(vm, (const char *)(raw ? raw : (const unsigned char *)""), (int)n));
    return k;
}
static int crypto_key_valid(Value v) { return v.t == V_OBJ && v.u.o && v.u.o->is_cryptokey; }
static int crypto_key_has_usage(VM *vm, Value key, const char *usage) {
    if (!crypto_key_valid(key)) return 0;
    Value uv = get_property(vm, key, "usages");
    if (uv.t != V_OBJ || !uv.u.o || uv.u.o->type != OBJ_ARRAY) return 0;
    for (int i = 0; i < uv.u.o->len; i++) {
        char *u = value_to_cstring(vm, uv.u.o->items[i]);
        int eq = u && !strcmp(u, usage);
        free(u);
        if (eq) return 1;
    }
    return 0;
}
static int crypto_key_alg(VM *vm, Value key, const char *want) {
    if (!crypto_key_valid(key)) return 0;
    Value av = get_property(vm, key, "algorithm");
    if (av.t != V_OBJ) return 0;
    Value nv = get_property(vm, av, "name");
    char *nm = value_to_cstring(vm, nv);
    if (!nm) return 0;
    for (char *q = nm; *q; q++) *q = (char)toupper((unsigned char)*q);
    int ok = !strcmp(nm, want);
    free(nm);
    return ok;
}
static unsigned char *crypto_key_raw_copy(Value key, size_t *n) {
    *n = 0;
    if (!crypto_key_valid(key)) return NULL;
    Value r = obj_get(key.u.o, "__raw");
    return crypto_bs_copy(r, n);
}
static int crypto_key_hash_id(VM *vm, Value key) {
    if (!crypto_key_valid(key)) return -1;
    Value av = get_property(vm, key, "algorithm");
    if (av.t != V_OBJ) return -1;
    Value hv = get_property(vm, av, "hash");
    if (hv.t == V_UNDEF) return -1;
    char canon[16];
    return crypto_hash_from_value(vm, hv, canon);
}
static int crypto_aes_key_len(Value key, size_t *kn) {
    *kn = 0;
    if (!crypto_key_valid(key)) return 0;
    Value av = obj_get(key.u.o, "algorithm");
    if (av.t != V_OBJ) return 0;
    Value lv = obj_get(av.u.o, "length");
    if (lv.t == V_NUM) {
        int bits = (int)value_to_number(lv);
        if (bits == 128 || bits == 192 || bits == 256) { *kn = (size_t)(bits / 8); return 1; }
    }
    return 0;
}
static int crypto_gcm_parse(VM *vm, Value algv, unsigned char **iv, size_t *ivn, unsigned char **aad, size_t *aadn, int *taglen, const char **ename, const char **emsg) {
    *iv = NULL; *ivn = 0; *aad = NULL; *aadn = 0; *taglen = 16;
    if (algv.t != V_OBJ) { *ename = "TypeError"; *emsg = "AES-GCM algorithm parameters are required"; return 0; }
    Value ivv = get_property(vm, algv, "iv");
    if (ivv.t == V_UNDEF) { *ename = "TypeError"; *emsg = "AES-GCM iv is required"; return 0; }
    unsigned char *ivp = crypto_bs_copy(ivv, ivn);
    if (!ivp) { *ename = "TypeError"; *emsg = "AES-GCM iv is not a BufferSource"; return 0; }
    if (*ivn == 0) { free(ivp); *ename = "OperationError"; *emsg = "AES-GCM iv cannot be empty"; return 0; }
    Value aav = get_property(vm, algv, "additionalData");
    if (aav.t != V_UNDEF && aav.t != V_NULL) {
        unsigned char *ap = crypto_bs_copy(aav, aadn);
        if (!ap) { free(ivp); *ename = "TypeError"; *emsg = "AES-GCM additionalData is not a BufferSource"; return 0; }
        *aad = ap;
    }
    Value tl = get_property(vm, algv, "tagLength");
    int bits = 128;
    if (tl.t != V_UNDEF && tl.t != V_NULL) {
        double dn = value_to_number(tl);
        if (!(dn == dn) || dn != (double)(int)dn) { free(ivp); free(*aad); *aad = NULL; *ename = "OperationError"; *emsg = "AES-GCM tagLength must be an integer"; return 0; }
        bits = (int)dn;
    }
    if (!(bits == 32 || bits == 64 || bits == 96 || bits == 104 || bits == 112 || bits == 120 || bits == 128)) { free(ivp); free(*aad); *aad = NULL; *ename = "OperationError"; *emsg = "AES-GCM tagLength must be 32, 64, 96, 104, 112, 120, or 128"; return 0; }
    *taglen = bits / 8; *iv = ivp;
    return 1;
}
static unsigned char *crypto_gcm_encrypt(const unsigned char *key, size_t kn, const unsigned char *iv, size_t ivn, const unsigned char *aad, size_t aadn, int taglen, const unsigned char *in, size_t n, size_t *out_n) {
    unsigned char *out = (unsigned char *)malloc(n + (size_t)taglen + 1);
    if (!out) return NULL;
    unsigned char tag[16];
    aes_gcm_run(key, (int)kn, iv, ivn, aad, aadn, in, n, out, tag, 0);
    memcpy(out + n, tag, (size_t)taglen);
    *out_n = n + (size_t)taglen;
    return out;
}
static unsigned char *crypto_gcm_decrypt(const unsigned char *key, size_t kn, const unsigned char *iv, size_t ivn, const unsigned char *aad, size_t aadn, int taglen, const unsigned char *in, size_t n, size_t *out_n, const char **ename, const char **emsg) {
    if (n < (size_t)taglen) { *ename = "OperationError"; *emsg = "AES-GCM ciphertext is too short"; return NULL; }
    size_t clen = n - (size_t)taglen;
    unsigned char *out = (unsigned char *)malloc(clen + 1);
    if (!out) return NULL;
    unsigned char tag[16];
    aes_gcm_run(key, (int)kn, iv, ivn, aad, aadn, in, clen, out, tag, 1);
    unsigned char diff = 0;
    for (int i = 0; i < taglen; i++) diff |= (unsigned char)(tag[i] ^ in[clen + (size_t)i]);
    if (diff) { free(out); *ename = "OperationError"; *emsg = "AES-GCM authentication failed"; return NULL; }
    *out_n = clen;
    return out;
}
/* ---------- w230: ChaCha20-Poly1305 AEAD (RFC 8439), pure C ---------- */
static uint32_t cc20_rotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
static uint32_t cc20_load32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void cc20_store32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}
static void cc20_qr(uint32_t st[16], int a, int b, int c, int d) {
    st[a] += st[b]; st[d] ^= st[a]; st[d] = cc20_rotl32(st[d], 16);
    st[c] += st[d]; st[b] ^= st[c]; st[b] = cc20_rotl32(st[b], 12);
    st[a] += st[b]; st[d] ^= st[a]; st[d] = cc20_rotl32(st[d], 8);
    st[c] += st[d]; st[b] ^= st[c]; st[b] = cc20_rotl32(st[b], 7);
}
static void chacha20_block(const unsigned char key[32], uint32_t counter, const unsigned char nonce[12], unsigned char out[64]) {
    uint32_t st[16], w[16];
    st[0] = 0x61707865u; st[1] = 0x3320646eu; st[2] = 0x79622d32u; st[3] = 0x6b206574u;
    for (int i = 0; i < 8; i++) st[4 + i] = cc20_load32(key + 4 * i);
    st[12] = counter;
    for (int i = 0; i < 3; i++) st[13 + i] = cc20_load32(nonce + 4 * i);
    memcpy(w, st, sizeof(w));
    for (int i = 0; i < 10; i++) {
        cc20_qr(w, 0, 4, 8, 12); cc20_qr(w, 1, 5, 9, 13); cc20_qr(w, 2, 6, 10, 14); cc20_qr(w, 3, 7, 11, 15);
        cc20_qr(w, 0, 5, 10, 15); cc20_qr(w, 1, 6, 11, 12); cc20_qr(w, 2, 7, 8, 13); cc20_qr(w, 3, 4, 9, 14);
    }
    for (int i = 0; i < 16; i++) cc20_store32(out + 4 * i, w[i] + st[i]);
}
static void chacha20_xor(const unsigned char key[32], uint32_t counter, const unsigned char nonce[12], const unsigned char *in, size_t n, unsigned char *out) {
    unsigned char ks[64]; size_t off = 0;
    while (off < n) {
        chacha20_block(key, counter, nonce, ks);
        size_t take = n - off < 64 ? n - off : 64;
        for (size_t i = 0; i < take; i++) out[off + i] = in[off + i] ^ ks[i];
        off += take; counter++;
    }
}
typedef struct { uint32_t r[5], h[5], pad[4]; unsigned char buf[16]; size_t leftover; } Poly1305State;
static void poly1305_init(Poly1305State *st, const unsigned char key[32]) {
    st->r[0] = (cc20_load32(key + 0)) & 0x3ffffffu;
    st->r[1] = (cc20_load32(key + 3) >> 2) & 0x3ffff03u;
    st->r[2] = (cc20_load32(key + 6) >> 4) & 0x3ffc0ffu;
    st->r[3] = (cc20_load32(key + 9) >> 6) & 0x3f03fffu;
    st->r[4] = (cc20_load32(key + 12) >> 8) & 0x00fffffu;
    memset(st->h, 0, sizeof(st->h));
    for (int i = 0; i < 4; i++) st->pad[i] = cc20_load32(key + 16 + 4 * i);
    st->leftover = 0;
}
static void poly1305_blocks(Poly1305State *st, const unsigned char *m, size_t bytes, uint32_t hibit) {
    uint32_t r0 = st->r[0], r1 = st->r[1], r2 = st->r[2], r3 = st->r[3], r4 = st->r[4];
    uint32_t s1 = r1 * 5u, s2 = r2 * 5u, s3 = r3 * 5u, s4 = r4 * 5u;
    uint32_t h0 = st->h[0], h1 = st->h[1], h2 = st->h[2], h3 = st->h[3], h4 = st->h[4];
    while (bytes >= 16) {
        uint64_t d0, d1, d2, d3, d4; uint32_t c;
        h0 += (cc20_load32(m + 0)) & 0x3ffffffu;
        h1 += (cc20_load32(m + 3) >> 2) & 0x3ffffffu;
        h2 += (cc20_load32(m + 6) >> 4) & 0x3ffffffu;
        h3 += (cc20_load32(m + 9) >> 6) & 0x3ffffffu;
        h4 += (cc20_load32(m + 12) >> 8) | hibit;
        d0 = (uint64_t)h0 * r0 + (uint64_t)h1 * s4 + (uint64_t)h2 * s3 + (uint64_t)h3 * s2 + (uint64_t)h4 * s1;
        d1 = (uint64_t)h0 * r1 + (uint64_t)h1 * r0 + (uint64_t)h2 * s4 + (uint64_t)h3 * s3 + (uint64_t)h4 * s2;
        d2 = (uint64_t)h0 * r2 + (uint64_t)h1 * r1 + (uint64_t)h2 * r0 + (uint64_t)h3 * s4 + (uint64_t)h4 * s3;
        d3 = (uint64_t)h0 * r3 + (uint64_t)h1 * r2 + (uint64_t)h2 * r1 + (uint64_t)h3 * r0 + (uint64_t)h4 * s4;
        d4 = (uint64_t)h0 * r4 + (uint64_t)h1 * r3 + (uint64_t)h2 * r2 + (uint64_t)h3 * r1 + (uint64_t)h4 * r0;
        c = (uint32_t)(d0 >> 26); h0 = (uint32_t)d0 & 0x3ffffffu;
        d1 += c; c = (uint32_t)(d1 >> 26); h1 = (uint32_t)d1 & 0x3ffffffu;
        d2 += c; c = (uint32_t)(d2 >> 26); h2 = (uint32_t)d2 & 0x3ffffffu;
        d3 += c; c = (uint32_t)(d3 >> 26); h3 = (uint32_t)d3 & 0x3ffffffu;
        d4 += c; c = (uint32_t)(d4 >> 26); h4 = (uint32_t)d4 & 0x3ffffffu;
        h0 += c * 5u; c = h0 >> 26; h0 &= 0x3ffffffu; h1 += c;
        m += 16; bytes -= 16;
    }
    st->h[0] = h0; st->h[1] = h1; st->h[2] = h2; st->h[3] = h3; st->h[4] = h4;
}
static void poly1305_update(Poly1305State *st, const unsigned char *m, size_t bytes) {
    uint32_t hibit = (1u << 24);
    if (st->leftover) {
        size_t want = 16 - st->leftover;
        if (want > bytes) want = bytes;
        memcpy(st->buf + st->leftover, m, want);
        st->leftover += want; m += want; bytes -= want;
        if (st->leftover < 16) return;
        poly1305_blocks(st, st->buf, 16, hibit);
        st->leftover = 0;
    }
    if (bytes >= 16) {
        size_t full = bytes & ~(size_t)15;
        poly1305_blocks(st, m, full, hibit);
        m += full; bytes -= full;
    }
    if (bytes) { memcpy(st->buf, m, bytes); st->leftover = bytes; }
}
static void poly1305_finish(Poly1305State *st, unsigned char mac[16]) {
    uint32_t h0, h1, h2, h3, h4, c, g0, g1, g2, g3, g4, mask;
    uint64_t f;
    if (st->leftover) {
        size_t i = st->leftover;
        st->buf[i++] = 1;
        while (i < 16) st->buf[i++] = 0;
        st->leftover = 0;
        poly1305_blocks(st, st->buf, 16, 0);
    }
    h0 = st->h[0]; h1 = st->h[1]; h2 = st->h[2]; h3 = st->h[3]; h4 = st->h[4];
    c = h1 >> 26; h1 &= 0x3ffffffu; h2 += c;
    c = h2 >> 26; h2 &= 0x3ffffffu; h3 += c;
    c = h3 >> 26; h3 &= 0x3ffffffu; h4 += c;
    c = h4 >> 26; h4 &= 0x3ffffffu; h0 += c * 5u;
    c = h0 >> 26; h0 &= 0x3ffffffu; h1 += c;

    g0 = h0 + 5u; c = g0 >> 26; g0 &= 0x3ffffffu;
    g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffffu;
    g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffffu;
    g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffffu;
    g4 = h4 + c - (1u << 26);

    mask = (g4 >> 31) - 1u;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    mask = ~mask;
    h0 = (h0 & mask) | g0; h1 = (h1 & mask) | g1; h2 = (h2 & mask) | g2;
    h3 = (h3 & mask) | g3; h4 = (h4 & mask) | g4;

    h0 = ((h0) | (h1 << 26)) & 0xffffffffu;
    h1 = ((h1 >> 6) | (h2 << 20)) & 0xffffffffu;
    h2 = ((h2 >> 12) | (h3 << 14)) & 0xffffffffu;
    h3 = ((h3 >> 18) | (h4 << 8)) & 0xffffffffu;

    f = (uint64_t)h0 + st->pad[0]; h0 = (uint32_t)f;
    f = (uint64_t)h1 + st->pad[1] + (f >> 32); h1 = (uint32_t)f;
    f = (uint64_t)h2 + st->pad[2] + (f >> 32); h2 = (uint32_t)f;
    f = (uint64_t)h3 + st->pad[3] + (f >> 32); h3 = (uint32_t)f;
    cc20_store32(mac + 0, h0); cc20_store32(mac + 4, h1);
    cc20_store32(mac + 8, h2); cc20_store32(mac + 12, h3);
}
static void crypto_chacha20_poly1305_tag(const unsigned char key[32], const unsigned char nonce[12], const unsigned char *aad, size_t aadn, const unsigned char *ct, size_t n, unsigned char tag[16]) {
    unsigned char polykey[64];
    Poly1305State st;
    static const unsigned char zeros[16] = {0};
    unsigned char lens[16];
    chacha20_block(key, 0, nonce, polykey);
    poly1305_init(&st, polykey);
    if (aadn) {
        poly1305_update(&st, aad, aadn);
        size_t pad = (16 - (aadn & 15)) & 15;
        if (pad) poly1305_update(&st, zeros, pad);
    }
    if (n) {
        poly1305_update(&st, ct, n);
        size_t pad = (16 - (n & 15)) & 15;
        if (pad) poly1305_update(&st, zeros, pad);
    }
    uint64_t al = (uint64_t)aadn, cl = (uint64_t)n;
    for (int i = 0; i < 8; i++) { lens[i] = (unsigned char)(al >> (8 * i)); lens[8 + i] = (unsigned char)(cl >> (8 * i)); }
    poly1305_update(&st, lens, 16);
    poly1305_finish(&st, tag);
}
static unsigned char *crypto_chacha_encrypt(const unsigned char key[32], const unsigned char iv[12], const unsigned char *aad, size_t aadn, const unsigned char *in, size_t n, size_t *out_n) {
    unsigned char *out = (unsigned char *)malloc(n + 17);
    if (!out) return NULL;
    if (n) chacha20_xor(key, 1, iv, in, n, out);
    crypto_chacha20_poly1305_tag(key, iv, aad, aadn, out, n, (unsigned char *)(out + n));
    *out_n = n + 16;
    return out;
}
static unsigned char *crypto_chacha_decrypt(const unsigned char key[32], const unsigned char iv[12], const unsigned char *aad, size_t aadn, const unsigned char *in, size_t n, size_t *out_n, const char **ename, const char **emsg) {
    if (n < 16) { *ename = "OperationError"; *emsg = "The operation failed for an operation-specific reason"; return NULL; }
    size_t clen = n - 16;
    unsigned char tag[16], diff = 0;
    crypto_chacha20_poly1305_tag(key, iv, aad, aadn, in, clen, tag);
    for (int i = 0; i < 16; i++) diff |= (unsigned char)(tag[i] ^ in[clen + (size_t)i]);
    if (diff) { *ename = "OperationError"; *emsg = "The operation failed for an operation-specific reason"; return NULL; }
    unsigned char *out = (unsigned char *)malloc(clen + 1);
    if (!out) { *ename = "OperationError"; *emsg = "Out of memory"; return NULL; }
    if (clen) chacha20_xor(key, 1, iv, in, clen, out);
    *out_n = clen;
    return out;
}
static void crypto_pbkdf2(int hw, const unsigned char *pass, size_t passlen, const unsigned char *salt, size_t saltlen, int iters, unsigned char *out, size_t outlen) {
    int hlen = crypto_hash_len(hw);
    size_t blocks = (outlen + (size_t)hlen - 1) / (size_t)hlen;
    unsigned char *u = (unsigned char *)malloc((size_t)hlen + saltlen + 4);
    unsigned char *t = (unsigned char *)malloc((size_t)hlen);
    unsigned char *acc = (unsigned char *)malloc((size_t)hlen);
    if (!u || !t || !acc) { free(u); free(t); free(acc); return; }
    size_t pos = 0;
    for (size_t b = 1; b <= blocks; b++) {
        if (saltlen) memcpy(u, salt, saltlen);
        u[saltlen] = (unsigned char)((b >> 24) & 0xFF);
        u[saltlen + 1] = (unsigned char)((b >> 16) & 0xFF);
        u[saltlen + 2] = (unsigned char)((b >> 8) & 0xFF);
        u[saltlen + 3] = (unsigned char)(b & 0xFF);
        size_t olen = 0;
        hmac_hash(hw, pass, passlen, u, saltlen + 4, t, &olen);
        memcpy(acc, t, (size_t)hlen);
        for (int i = 1; i < iters; i++) {
            hmac_hash(hw, pass, passlen, t, (size_t)hlen, t, &olen);
            for (int j = 0; j < hlen; j++) acc[j] ^= t[j];
        }
        size_t take = outlen - pos < (size_t)hlen ? outlen - pos : (size_t)hlen;
        memcpy(out + pos, acc, take);
        pos += take;
        if (pos >= outlen) break;
    }
    free(u); free(t); free(acc);
}
static Value crypto_get_random_values(VM *vm, Value thisv, int argc, Value *argv) {
    if (!(thisv.t == V_OBJ && thisv.u.o && thisv.u.o->is_crypto)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || (argv[0].u.o->ta_kind <= 0 && !argv[0].u.o->is_dataview)) {
        vm_throw_type(vm, "The provided value is not of type 'ArrayBufferView'"); return v_undef();
    }
    Obj *o = argv[0].u.o;
    if (o->is_dataview) { vm_throw_dom_exception(vm, "TypeMismatchError", "The provided ArrayBufferView is not an integer typed array"); return v_undef(); }
    int k = o->ta_kind;
    if (!(k == 1 || k == 2 || k == 3 || k == 4 || k == 5 || k == 6 || k == 9 || k == 11 || k == 12)) {
        vm_throw_dom_exception(vm, "TypeMismatchError", "The provided ArrayBufferView is not an integer typed array"); return v_undef();
    }
    Obj *buf = o->ta_buffer;
    if (!buf || !buf->is_arraybuffer) { vm_throw_type(vm, "The provided value is not of type 'ArrayBufferView'"); return v_undef(); }
    if (buf->ab_detached || ta_buffer_detached(buf)) return argv[0];
    Obj *bytes = ta_buffer_bytes(buf);
    if (!bytes) return argv[0];
    size_t off = (size_t)(o->ta_offset > 0 ? o->ta_offset : 0);
    size_t es = (size_t)(o->ta_esize > 0 ? o->ta_esize : 1);
    size_t len = (size_t)(o->ta_length > 0 ? o->ta_length : 0) * es;
    if (len > 65536) { vm_throw_dom_exception(vm, "QuotaExceededError", "The requested length exceeds 65,536 bytes"); return v_undef(); }
    if (off > (size_t)bytes->len) len = 0;
    else if (off + len > (size_t)bytes->len) len = (size_t)bytes->len - off;
    if (len) {
        unsigned char *tmp = (unsigned char *)malloc(len);
        if (tmp) {
            crypto_random_bytes(tmp, len);
            for (size_t i = 0; i < len; i++) bytes->items[off + i] = v_num((double)tmp[i]);
            free(tmp);
        }
    }
    return argv[0];
}
static Value crypto_random_uuid_value(VM *vm, Value thisv) {
    if (!(thisv.t == V_OBJ && thisv.u.o && thisv.u.o->is_crypto)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    unsigned char r[16]; crypto_random_bytes(r, 16);
    r[6] = (unsigned char)((r[6] & 0x0F) | 0x40);
    r[8] = (unsigned char)((r[8] & 0x3F) | 0x80);
    char buf[40];
    snprintf(buf, sizeof(buf), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             r[0],r[1],r[2],r[3],r[4],r[5],r[6],r[7],r[8],r[9],r[10],r[11],r[12],r[13],r[14],r[15]);
    return v_str(buf);
}
static int crypto_format_kind(const char *fmt) {
    if (!fmt) return 0;
    if (!strcmp(fmt, "raw")) return 1;
    if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8") || !strcmp(fmt, "jwk")) return 2;
    return 0;
}
/* ---------- w223: WebCrypto RSA bigint + JWK import/export + PKCS1/PSS/OAEP ---------- */
#define RB_MAX 260
typedef struct { uint32_t d[RB_MAX]; int n; } RBig;
static void rb_norm(RBig *a) { while (a->n > 0 && a->d[a->n - 1] == 0) a->n--; }
static void rb_zero(RBig *a) { memset(a, 0, sizeof(*a)); }
static void rb_from_u32(RBig *a, uint32_t v) { rb_zero(a); if (v) { a->d[0] = v; a->n = 1; } }
static int rb_cmp(const RBig *a, const RBig *b) {
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = a->n - 1; i >= 0; i--) if (a->d[i] != b->d[i]) return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}
static void rb_sub(RBig *a, const RBig *b) {
    uint64_t borrow = 0;
    for (int i = 0; i < a->n; i++) {
        uint64_t bv = (i < b->n ? b->d[i] : 0) + borrow;
        uint64_t av = a->d[i];
        if (av >= bv) { a->d[i] = (uint32_t)(av - bv); borrow = 0; }
        else { a->d[i] = (uint32_t)((1ULL << 32) + av - bv); borrow = 1; }
    }
    rb_norm(a);
}
static void rb_add(RBig *a, const RBig *b) {
    uint64_t carry = 0; int n = a->n > b->n ? a->n : b->n;
    for (int i = 0; i < n; i++) {
        uint64_t s = carry + (i < a->n ? a->d[i] : 0) + (i < b->n ? b->d[i] : 0);
        a->d[i] = (uint32_t)s; carry = s >> 32;
    }
    a->n = n; if (carry && n < RB_MAX) a->d[a->n++] = (uint32_t)carry;
}
static void rb_from_bytes(RBig *a, const unsigned char *p, size_t len) {
    rb_zero(a); while (len > 0 && *p == 0) { p++; len--; }
    int n = (int)((len + 3) / 4);
    if (n > RB_MAX) n = RB_MAX;
    for (int i = 0; i < n; i++) {
        size_t end = len - (size_t)i * 4; size_t start = end >= 4 ? end - 4 : 0;
        uint32_t v = 0; for (size_t j = start; j < end; j++) v = (v << 8) | p[j];
        a->d[i] = v;
    }
    a->n = n; rb_norm(a);
}
static void rb_to_bytes(const RBig *a, unsigned char *out, size_t len) {
    memset(out, 0, len);
    for (size_t i = 0; i < len; i++) {
        int limb = (int)(i / 4); int sh = (int)((i % 4) * 8);
        /* out is big-endian: byte i from left corresponds to little-endian limb index len-1-i */
        size_t pos = len - 1 - i; int li = (int)(pos / 4); int b = (int)((pos % 4) * 8);
        if (li < a->n) out[i] = (unsigned char)((a->d[li] >> b) & 0xFF);
    }
}
static int rb_bitlen(const RBig *a) {
    if (a->n == 0) return 0;
    uint32_t v = a->d[a->n - 1]; int b = 0; while (v) { b++; v >>= 1; }
    return (a->n - 1) * 32 + b;
}
static int rb_getbit(const RBig *a, int bit) {
    int i = bit / 32; if (i >= a->n) return 0;
    return (int)((a->d[i] >> (bit % 32)) & 1);
}
static void rb_shl1(RBig *a) {
    uint32_t carry = 0;
    for (int i = 0; i < a->n; i++) { uint32_t nc = a->d[i] >> 31; a->d[i] = (a->d[i] << 1) | carry; carry = nc; }
    if (carry && a->n < RB_MAX) a->d[a->n++] = carry;
}
static void rb_pow2mod(RBig *out, int bits, const RBig *m) {
    RBig r; rb_from_u32(&r, 1);
    for (int i = 0; i < bits; i++) { rb_shl1(&r); if (rb_cmp(&r, m) >= 0) rb_sub(&r, m); }
    *out = r;
}
static void rb_mont_mul(const RBig *a, const RBig *b, const RBig *m, uint32_t inv, RBig *out) {
    int k = m->n;
    uint32_t t[2 * RB_MAX + 4]; memset(t, 0, sizeof(uint32_t) * (size_t)(2 * k + 2));
    for (int i = 0; i < k; i++) {
        uint64_t carry = 0;
        for (int j = 0; j < k; j++) {
            uint64_t cur = (uint64_t)t[i + j] + (uint64_t)a->d[i] * b->d[j] + carry;
            t[i + j] = (uint32_t)cur; carry = cur >> 32;
        }
        int p = i + k;
        while (carry) { uint64_t cur = (uint64_t)t[p] + carry; t[p] = (uint32_t)cur; carry = cur >> 32; p++; }
    }
    for (int i = 0; i < k; i++) {
        uint32_t m0 = (uint32_t)(0u - (uint32_t)((uint64_t)t[i] * inv));
        uint64_t carry = 0;
        for (int j = 0; j < k; j++) {
            uint64_t cur = (uint64_t)t[i + j] + (uint64_t)m0 * m->d[j] + carry;
            t[i + j] = (uint32_t)cur; carry = cur >> 32;
        }
        int p = i + k;
        while (carry) { uint64_t cur = (uint64_t)t[p] + carry; t[p] = (uint32_t)cur; carry = cur >> 32; p++; }
    }
    rb_zero(out); out->n = k + 1;
    for (int i = 0; i <= k; i++) out->d[i] = t[k + i];
    rb_norm(out);
    while (rb_cmp(out, m) >= 0) rb_sub(out, m);
}
static int rb_modpow(const RBig *base, const RBig *exp, const RBig *mod, RBig *out) {
    if (mod->n == 0 || !(mod->d[0] & 1)) return 0;
    int k = mod->n;
    uint32_t inv = 1; for (int i = 0; i < 5; i++) inv *= (uint32_t)(2u - mod->d[0] * inv);
    RBig R, R2, b; rb_pow2mod(&R, 32 * k, mod); rb_pow2mod(&R2, 64 * k, mod);
    b = *base;
    while (rb_cmp(&b, mod) >= 0) rb_sub(&b, mod);
    RBig bm; rb_mont_mul(&b, &R2, mod, inv, &bm);
    RBig acc = R; int bl = rb_bitlen(exp);
    for (int i = bl - 1; i >= 0; i--) {
        rb_mont_mul(&acc, &acc, mod, inv, &acc);
        if (rb_getbit(exp, i)) rb_mont_mul(&acc, &bm, mod, inv, &acc);
    }
    RBig one; rb_from_u32(&one, 1);
    rb_mont_mul(&acc, &one, mod, inv, out);
    return 1;
}
static char *rsa_b64url_enc(const unsigned char *p, size_t n) {
    static const char *tab = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    size_t olen = (n * 4 + 2) / 3; char *o = (char *)malloc(olen + 1); size_t oi = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16; if (i + 1 < n) v |= (uint32_t)p[i + 1] << 8; if (i + 2 < n) v |= p[i + 2];
        o[oi++] = tab[(v >> 18) & 63]; o[oi++] = tab[(v >> 12) & 63];
        if (i + 1 < n) o[oi++] = tab[(v >> 6) & 63]; if (i + 2 < n) o[oi++] = tab[v & 63];
    }
    o[oi] = 0; return o;
}
static int rsa_b64val(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A'; if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52; if (c == '-' || c == '+') return 62; if (c == '_' || c == '/') return 63; return -1;
}
static unsigned char *rsa_b64url_dec(const char *s, size_t *outn) {
    *outn = 0; if (!s) return NULL; size_t sl = strlen(s); unsigned char *o = (unsigned char *)malloc(sl * 3 / 4 + 4); size_t oi = 0; uint32_t acc = 0; int bits = 0;
    for (size_t i = 0; i < sl; i++) {
        int v = rsa_b64val((unsigned char)s[i]); if (v < 0) { if (s[i] == '=') break; free(o); return NULL; }
        acc = (acc << 6) | (uint32_t)v; bits += 6;
        if (bits >= 8) { bits -= 8; o[oi++] = (unsigned char)((acc >> bits) & 0xFF); }
    }
    *outn = oi; return o;
}
static char *rsa_prop_str(VM *vm, Obj *o, const char *name) {
    Value v = get_property(vm, v_obj(o), name);
    if (v.t == V_UNDEF || v.t == V_NULL) return NULL;
    return value_to_cstring(vm, v);
}
static int rsa_big_prop(Obj *key, const char *name, RBig *out, size_t *rawlen) {
    Value v = obj_get(key, name);
    if (v.t != V_STR || !v.u.s) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(v.u.s, &n); if (!b) return 0;
    rb_from_bytes(out, b, n); if (rawlen) *rawlen = n; free(b); return 1;
}
static int rsa_alg_kind_upper(const char *s) {
    if (!s) return -1;
    if (!strcmp(s, "RSASSA-PKCS1-V1_5") || !strcmp(s, "RSASSA-PKCS1-V1_5")) return 0;
    if (!strcmp(s, "RSA-PSS")) return 1;
    if (!strcmp(s, "RSA-OAEP")) return 2;
    return -1;
}
static const char *rsa_alg_canon(int kind) { return kind == 0 ? "RSASSA-PKCS1-v1_5" : kind == 1 ? "RSA-PSS" : "RSA-OAEP"; }
static int rsa_key_kind(VM *vm, Value key) {
    if (!crypto_key_valid(key)) return -1;
    Value av = get_property(vm, key, "algorithm"); if (av.t != V_OBJ) return -1;
    Value nv = get_property(vm, av, "name"); if (nv.t != V_STR) return -1;
    char up[64]; size_t n = strlen(nv.u.s); if (n >= sizeof(up)) return -1;
    for (size_t i = 0; i <= n; i++) up[i] = (char)toupper((unsigned char)nv.u.s[i]);
    return rsa_alg_kind_upper(up);
}
static void rsa_key_type(VM *vm, Value key, char *out, size_t cap) {
    Value tv = get_property(vm, key, "type"); char *s = value_to_cstring(vm, tv); snprintf(out, cap, "%s", s ? s : ""); free(s);
}
static const char *rsa_digest_prefix(int hw, size_t *plen) {
    static const unsigned char p1[] = {0x30,0x21,0x30,0x09,0x06,0x05,0x2b,0x0e,0x03,0x02,0x1a,0x05,0x00,0x04,0x14};
    static const unsigned char p256[] = {0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20};
    static const unsigned char p384[] = {0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02,0x05,0x00,0x04,0x30};
    static const unsigned char p512[] = {0x30,0x51,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x03,0x05,0x00,0x04,0x40};
    static const unsigned char p3_256[] = {0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x08,0x05,0x00,0x04,0x20};
    static const unsigned char p3_384[] = {0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x09,0x05,0x00,0x04,0x30};
    static const unsigned char p3_512[] = {0x30,0x51,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x0a,0x05,0x00,0x04,0x40};
    if (hw == 0) { *plen = sizeof(p1); return (const char *)p1; }
    if (hw == 1) { *plen = sizeof(p256); return (const char *)p256; }
    if (hw == 2) { *plen = sizeof(p384); return (const char *)p384; }
    if (hw == 4) { *plen = sizeof(p3_256); return (const char *)p3_256; }
    if (hw == 5) { *plen = sizeof(p3_384); return (const char *)p3_384; }
    if (hw == 6) { *plen = sizeof(p3_512); return (const char *)p3_512; }
    *plen = sizeof(p512); return (const char *)p512;
}
static void rsa_mgf1(int hw, const unsigned char *seed, size_t seedlen, unsigned char *out, size_t outlen) {
    int hlen = crypto_hash_len(hw); size_t done = 0; uint32_t counter = 0;
    unsigned char *buf = (unsigned char *)malloc(seedlen + 4);
    while (done < outlen) {
        memcpy(buf, seed, seedlen); buf[seedlen] = (unsigned char)(counter >> 24); buf[seedlen+1] = (unsigned char)(counter >> 16); buf[seedlen+2] = (unsigned char)(counter >> 8); buf[seedlen+3] = (unsigned char)counter;
        unsigned char dig[64]; size_t dl = 0; crypto_hash_bytes(hw, buf, seedlen + 4, dig, &dl);
        size_t take = outlen - done < (size_t)hlen ? outlen - done : (size_t)hlen;
        memcpy(out + done, dig, take); done += take; counter++;
    }
    free(buf);
}
static void rsa_jwk_set_bytes(Obj *jwk, const char *name, const unsigned char *p, size_t n) {
    char *s = rsa_b64url_enc(p, n); obj_set(jwk, name, v_str(s)); free(s);
}

static void rb_shr1(RBig *a) {
    uint32_t carry = 0;
    for (int i = a->n - 1; i >= 0; i--) { uint32_t nc = a->d[i] & 1u; a->d[i] = (a->d[i] >> 1) | (carry << 31); carry = nc; }
    rb_norm(a);
}
static uint32_t rb_mod_small(const RBig *a, uint32_t m) {
    uint64_t r = 0;
    for (int i = a->n - 1; i >= 0; i--) r = ((r << 32) | a->d[i]) % m;
    return (uint32_t)r;
}
static void rb_mul_small(RBig *a, uint32_t m) {
    uint64_t carry = 0;
    for (int i = 0; i < a->n; i++) { uint64_t cur = (uint64_t)a->d[i] * m + carry; a->d[i] = (uint32_t)cur; carry = cur >> 32; }
    while (carry) { if (a->n >= RB_MAX) break; a->d[a->n++] = (uint32_t)carry; carry >>= 32; }
}
static uint32_t rb_div_small(RBig *a, uint32_t d) {
    uint64_t rem = 0;
    for (int i = a->n - 1; i >= 0; i--) { uint64_t cur = (rem << 32) | a->d[i]; a->d[i] = (uint32_t)(cur / d); rem = cur % d; }
    rb_norm(a); return (uint32_t)rem;
}
static void rb_add_small(RBig *a, uint32_t v) { RBig t; rb_from_u32(&t, v); rb_add(a, &t); }
static void rb_sub_small(RBig *a, uint32_t v) { RBig t; rb_from_u32(&t, v); rb_sub(a, &t); }
static void rb_mul_full(const RBig *a, const RBig *b, RBig *out) {
    rb_zero(out);
    for (int i = 0; i < a->n; i++) {
        uint64_t carry = 0;
        for (int j = 0; j < b->n; j++) {
            uint64_t cur = (uint64_t)out->d[i + j] + (uint64_t)a->d[i] * b->d[j] + carry;
            out->d[i + j] = (uint32_t)cur; carry = cur >> 32;
        }
        int pos = i + b->n;
        while (carry) { uint64_t cur = (uint64_t)out->d[pos] + carry; out->d[pos] = (uint32_t)cur; carry = cur >> 32; pos++; }
    }
    out->n = a->n + b->n; rb_norm(out);
}
static int rb_is_one(const RBig *a) { return a->n == 1 && a->d[0] == 1; }
static int rb_is_probable_prime(const RBig *n) {
    static const uint32_t smalls[] = {3,5,7,11,13,17,19,23,29,31,37,41,43,47,53,59,61,67,71,73,79,83,89,97,101,103,107,109,113,127,131,137,139,149,151,157,163,167,173,179,181,191,193,197,199,211,223,227,229,233,239,241,251,257,263,269,271,277,281,283,293,307,311,313,317,331,337,347,349,353,359,367,373,379,383,389,397,401,409,419,421,431,433,439,443,449,457,461,463,467,479,487,491,499,503,509,521,523,541,547,557,563,569,571,577,587,593,599,601,607,613,617,619,631,641,643,647,653,659,661,673,677,683,691,701,709,719,727,733,739,743,751,757,761,769,773,787,797,809,811,821,823,827,829,839,853,857,859,863,877,881,883,887,907,911,919,929,937,941,947,953,967,971,977,983,991,997};
    for (size_t i = 0; i < sizeof(smalls) / sizeof(smalls[0]); i++) if (rb_mod_small(n, smalls[i]) == 0) return 0;
    RBig nm1 = *n; rb_sub_small(&nm1, 1);
    RBig d = nm1; int s = 0; while (d.n > 0 && !(d.d[0] & 1u)) { rb_shr1(&d); s++; }
    static const uint32_t bases[] = {2,3,5,7,11,13,17,19,23,29,31,37,41,43};
    RBig two; rb_from_u32(&two, 2);
    for (size_t bi = 0; bi < sizeof(bases) / sizeof(bases[0]); bi++) {
        RBig b; rb_from_u32(&b, bases[bi]); if (rb_cmp(&b, n) >= 0) continue;
        RBig x; if (!rb_modpow(&b, &d, n, &x)) return 0;
        if (rb_is_one(&x) || rb_cmp(&x, &nm1) == 0) continue;
        int passed = 0;
        for (int r = 1; r < s; r++) {
            RBig x2; if (!rb_modpow(&x, &two, n, &x2)) return 0; x = x2;
            if (rb_cmp(&x, &nm1) == 0) { passed = 1; break; }
            if (rb_is_one(&x)) return 0;
        }
        if (!passed) return 0;
    }
    return 1;
}
static void rb_random_candidate(RBig *out, int bits) {
    int bytes = (bits + 7) / 8; unsigned char *b = (unsigned char *)malloc((size_t)bytes);
    crypto_random_bytes(b, (size_t)bytes);
    int top = bits & 7; if (top) b[0] &= (unsigned char)((1u << top) - 1);
    b[0] |= (unsigned char)(1u << ((top ? top : 8) - 1));
    b[bytes - 1] |= 1; b[bytes - 1] |= 2;
    rb_from_bytes(out, b, (size_t)bytes); free(b);
}
static unsigned char *rb_to_be_alloc(const RBig *a, size_t *outlen) {
    int bl = rb_bitlen(a); size_t len = (size_t)((bl + 7) / 8);
    unsigned char *b = (unsigned char *)malloc(len ? len : 1);
    rb_to_bytes(a, b, len); *outlen = len; return b;
}
static void rsa_store_big(Obj *k, const char *name, const RBig *v) {
    size_t n = 0; unsigned char *b = rb_to_be_alloc(v, &n); rsa_jwk_set_bytes(k, name, b, n); free(b);
}
static int rb_inv_mod_small_e(const RBig *a, uint32_t e, RBig *out) {
    uint32_t am = rb_mod_small(a, e), t = 0;
    for (uint32_t i = 1; i < e; i++) { if (((1ULL + (uint64_t)i * am) % e) == 0) { t = i; break; } }
    if (!t) return 0;
    *out = *a; rb_mul_small(out, t); rb_add_small(out, 1); rb_div_small(out, e); return 1;
}
static Obj *rsa_build_key(VM *vm, int kind, int hw, int is_priv, int extractable, Value usages, int bits,
                          const RBig *N, const RBig *E, const RBig *D, const RBig *P, const RBig *Q, const RBig *DP, const RBig *DQ, const RBig *QI) {
    Obj *k = crypto_new_key(vm, is_priv ? "private" : "public", rsa_alg_canon(kind), hw, bits, (const unsigned char *)"", 0, extractable, usages);
    obj_set(k, "__rsa_kind", v_num(kind));
    obj_set(k, "__rsa_bytes", v_num(bits / 8));
    rsa_store_big(k, "__rsa_n", N); rsa_store_big(k, "__rsa_e", E);
    if (is_priv) {
        rsa_store_big(k, "__rsa_d", D); rsa_store_big(k, "__rsa_p", P); rsa_store_big(k, "__rsa_q", Q);
        rsa_store_big(k, "__rsa_dp", DP); rsa_store_big(k, "__rsa_dq", DQ); rsa_store_big(k, "__rsa_qi", QI);
    }
    Obj *al2 = obj_new(OBJ_OBJECT);
    obj_set(al2, "name", v_str(rsa_alg_canon(kind)));
    Obj *ho = obj_new(OBJ_OBJECT); obj_set(ho, "name", v_str(crypto_hash_canon(hw))); obj_set(al2, "hash", v_obj(ho));
    obj_set(al2, "modulusLength", v_num(bits));
    size_t en = 0; unsigned char *eb = rb_to_be_alloc(E, &en);
    Value abv = ab_from_bytes(vm, (const char *)eb, (int)en); free(eb);
    if (abv.t == V_OBJ && abv.u.o) obj_set(al2, "publicExponent", v_obj(ta_new_view(vm, 1, abv.u.o, 0, (int)en)));
    obj_set(k, "algorithm", v_obj(al2));
    return k;
}
static int rsa_generate_key(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    int kind = rsa_alg_kind_upper(alg); free(alg);
    if (kind < 0) return 0;
    if (argc < 3) return crypto_reject(vm, p, "TypeError", "Failed to execute 'generateKey' on 'SubtleCrypto': 3 arguments required"), 1;
    Value hv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "hash") : v_undef();
    if (hv.t == V_UNDEF || hv.t == V_NULL) return crypto_reject(vm, p, "TypeError", "RsaHashedKeyGenParams.hash is required"), 1;
    char canon[16]; int hw = crypto_hash_from_value(vm, hv, canon);
    if (hw < 0) return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1;
    Value lv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "modulusLength") : v_undef();
    if (lv.t == V_UNDEF) return crypto_reject(vm, p, "TypeError", "RsaHashedKeyGenParams.modulusLength is required"), 1;
    double dmod = value_to_number(lv); int bits = (int)dmod;
    if (!(dmod == (double)bits) || bits < 512 || (bits & 1)) return crypto_reject(vm, p, "OperationError", "RSA modulus length must be an even integer of at least 512 bits"), 1;
    uint32_t e = 65537;
    Value ev = argv[0].t == V_OBJ ? get_property(vm, argv[0], "publicExponent") : v_undef();
    if (ev.t != V_UNDEF && ev.t != V_NULL) {
        size_t en = 0; unsigned char *eb = crypto_bs_copy(ev, &en);
        if (!eb) return crypto_reject(vm, p, "TypeError", "publicExponent is not a BufferSource"), 1;
        if (en == 0 || en > 4) { free(eb); return crypto_reject(vm, p, "OperationError", "RSA publicExponent must be between 3 and 2^32-1"), 1; }
        e = 0; for (size_t i = 0; i < en; i++) e = (e << 8) | eb[i]; free(eb);
        if (e < 3 || !(e & 1)) return crypto_reject(vm, p, "OperationError", "RSA publicExponent must be an odd integer greater than 1"), 1;
        if (e > 1000000u) return crypto_reject(vm, p, "NotSupportedError", "RSA publicExponent is too large"), 1;
    }
    if (argv[2].t != V_OBJ || argv[2].u.o->type != OBJ_ARRAY) return crypto_reject(vm, p, "TypeError", "Usages must be a sequence of key usages"), 1;
    Obj *pubu = obj_new(OBJ_ARRAY), *privu = obj_new(OBJ_ARRAY);
    for (int i = 0; i < argv[2].u.o->len; i++) {
        char *u = value_to_cstring(vm, argv[2].u.o->items[i]); if (!u) continue;
        int ispub = 0, ispriv = 0;
        if (kind == 2) { ispub = !strcmp(u, "encrypt") || !strcmp(u, "wrapKey"); ispriv = !strcmp(u, "decrypt") || !strcmp(u, "unwrapKey"); }
        else { ispub = !strcmp(u, "verify"); ispriv = !strcmp(u, "sign"); }
        if (!ispub && !ispriv) { free(u); return crypto_reject(vm, p, "SyntaxError", "Unsupported key usage for the key algorithm"), 1; }
        if (ispub) array_push_raw(pubu, v_str(u)); if (ispriv) array_push_raw(privu, v_str(u)); free(u);
    }
    int extractable = value_to_bool(argv[1]);
    int pbits = bits / 2;
    RBig P, Q, N, PM1, QM1, PHI, D, DP, DQ, QI, E; rb_from_u32(&E, e);
    for (;;) {
        for (;;) {
            rb_random_candidate(&P, pbits);
            if (rb_mod_small(&P, e) == 1) continue;
            if (rb_is_probable_prime(&P)) break;
        }
        for (;;) {
            rb_random_candidate(&Q, pbits);
            if (rb_cmp(&Q, &P) == 0) continue;
            if (rb_mod_small(&Q, e) == 1) continue;
            if (rb_is_probable_prime(&Q)) break;
        }
        rb_mul_full(&P, &Q, &N); if (rb_bitlen(&N) == bits) break;
    }
    PM1 = P; rb_sub_small(&PM1, 1); QM1 = Q; rb_sub_small(&QM1, 1);
    rb_mul_full(&PM1, &QM1, &PHI);
    if (!rb_inv_mod_small_e(&PHI, e, &D) || !rb_inv_mod_small_e(&PM1, e, &DP) || !rb_inv_mod_small_e(&QM1, e, &DQ)) return crypto_reject(vm, p, "OperationError", "RSA key generation failed"), 1;
    RBig PM2 = P; rb_sub_small(&PM2, 2);
    if (!rb_modpow(&Q, &PM2, &P, &QI)) return crypto_reject(vm, p, "OperationError", "RSA key generation failed"), 1;
    Obj *priv = rsa_build_key(vm, kind, hw, 1, extractable, v_obj(privu), bits, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
    Obj *pub = rsa_build_key(vm, kind, hw, 0, 1, v_obj(pubu), bits, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
    Obj *pair = obj_new(OBJ_OBJECT); obj_set(pair, "publicKey", v_obj(pub)); obj_set(pair, "privateKey", v_obj(priv));
    promise_settle(vm, p, 1, v_obj(pair)); return 1;
}


typedef struct { unsigned char *d; size_t n, cap; } DerBuf;
static void derb_begin(DerBuf *b) { b->d = NULL; b->n = 0; b->cap = 0; }
static void derb_free(DerBuf *b) { free(b->d); b->d = NULL; b->n = b->cap = 0; }
static void derb_raw(DerBuf *b, const unsigned char *p, size_t n) {
    if (b->n + n > b->cap) { size_t nc = b->cap ? b->cap * 2 : 128; while (nc < b->n + n) nc *= 2; b->d = (unsigned char *)realloc(b->d, nc); b->cap = nc; }
    memcpy(b->d + b->n, p, n); b->n += n;
}
static void derb_put(DerBuf *b, int tag, const unsigned char *p, size_t n) {
    unsigned char hdr[8]; size_t hi = 0; hdr[hi++] = (unsigned char)tag;
    if (n < 128) hdr[hi++] = (unsigned char)n;
    else { int nb = 0; size_t t = n; while (t) { nb++; t >>= 8; } hdr[hi++] = (unsigned char)(0x80 | nb); for (int i = nb - 1; i >= 0; i--) hdr[hi++] = (unsigned char)((n >> (8 * i)) & 0xFF); }
    derb_raw(b, hdr, hi); derb_raw(b, p, n);
}
static void derb_put_int(DerBuf *b, const RBig *a) {
    size_t bn = 0; unsigned char *raw = rb_to_be_alloc(a, &bn);
    int pad = (bn > 0 && (raw[0] & 0x80)) ? 1 : 0;
    size_t clen = bn + (size_t)pad; unsigned char *c = (unsigned char *)malloc(clen ? clen : 1);
    if (clen == 0) { c[0] = 0; clen = 1; }
    else { if (pad) c[0] = 0; memcpy(c + pad, raw, bn); }
    derb_put(b, 0x02, c, clen); free(c); free(raw);
}
static int der_next(const unsigned char **pp, const unsigned char *end, int *tag, const unsigned char **val, size_t *len) {
    const unsigned char *p = *pp; if (p >= end) return 0;
    *tag = *p++; if (p >= end) return 0;
    size_t l = *p++;
    if (l & 0x80) { int n = (int)(l & 0x7f); if (n == 0 || n > 4 || p + n > end) return 0; l = 0; for (int i = 0; i < n; i++) l = (l << 8) | *p++; }
    if (p + l > end) return 0; *val = p; *len = l; *pp = p + l; return 1;
}
static int der_parse_int(const unsigned char **pp, const unsigned char *end, RBig *out) {
    int tag; const unsigned char *v; size_t l;
    if (!der_next(pp, end, &tag, &v, &l) || tag != 2 || l == 0 || l > RB_MAX * 4) return 0;
    rb_from_bytes(out, v, l); return 1;
}
static const unsigned char rsa_algid_der[] = {0x30,0x0d,0x06,0x09,0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x01,0x05,0x00};
static int rsa_check_algid(const unsigned char *v, size_t l) {
    return l >= 11 && v[0] == 0x06 && v[1] == 0x09 && memcmp(v + 2, rsa_algid_der + 4, 9) == 0;
}
static int rsa_export_der(VM *vm, Obj *p, Value keyv, char *fmt) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Obj *key = keyv.u.o; int kind = rsa_key_kind(vm, keyv);
    if (kind < 0 || obj_get(key, "__rsa_n").t == V_UNDEF) return crypto_reject(vm, p, "NotSupportedError", "Unsupported key export algorithm"), 1;
    char kt[16]; rsa_key_type(vm, keyv, kt, sizeof(kt));
    if ((is_priv && strcmp(kt, "private")) || (!is_priv && strcmp(kt, "public"))) return crypto_reject(vm, p, "InvalidAccessError", "Key type does not match key format"), 1;
    RBig N, E, D, P, Q, DP, DQ, QI;
    if (!rsa_big_prop(key, "__rsa_n", &N, NULL) || !rsa_big_prop(key, "__rsa_e", &E, NULL)) return crypto_reject(vm, p, "OperationError", "Invalid RSA key material"), 1;
    if (is_priv && (!rsa_big_prop(key, "__rsa_d", &D, NULL) || !rsa_big_prop(key, "__rsa_p", &P, NULL) || !rsa_big_prop(key, "__rsa_q", &Q, NULL) || !rsa_big_prop(key, "__rsa_dp", &DP, NULL) || !rsa_big_prop(key, "__rsa_dq", &DQ, NULL) || !rsa_big_prop(key, "__rsa_qi", &QI, NULL))) return crypto_reject(vm, p, "OperationError", "Invalid RSA key material"), 1;
    DerBuf out; derb_begin(&out);
    if (!is_priv) {
        DerBuf pubseq; derb_begin(&pubseq); derb_put_int(&pubseq, &N); derb_put_int(&pubseq, &E);
        DerBuf seqwrap; derb_begin(&seqwrap); derb_put(&seqwrap, 0x30, pubseq.d, pubseq.n); derb_free(&pubseq);
        DerBuf body; derb_begin(&body); derb_raw(&body, rsa_algid_der, sizeof(rsa_algid_der));
        unsigned char *bits = (unsigned char *)malloc(seqwrap.n + 1); bits[0] = 0; memcpy(bits + 1, seqwrap.d, seqwrap.n);
        derb_put(&body, 0x03, bits, seqwrap.n + 1); free(bits); derb_free(&seqwrap);
        derb_put(&out, 0x30, body.d, body.n); derb_free(&body);
    } else {
        RBig ver; rb_from_u32(&ver, 0); DerBuf rsa; derb_begin(&rsa);
        derb_put_int(&rsa, &ver); derb_put_int(&rsa, &N); derb_put_int(&rsa, &E); derb_put_int(&rsa, &D);
        derb_put_int(&rsa, &P); derb_put_int(&rsa, &Q); derb_put_int(&rsa, &DP); derb_put_int(&rsa, &DQ); derb_put_int(&rsa, &QI);
        DerBuf rsawrap; derb_begin(&rsawrap); derb_put(&rsawrap, 0x30, rsa.d, rsa.n); derb_free(&rsa);
        DerBuf body; derb_begin(&body); derb_put_int(&body, &ver); derb_raw(&body, rsa_algid_der, sizeof(rsa_algid_der));
        derb_put(&body, 0x04, rsawrap.d, rsawrap.n); derb_free(&rsawrap);
        derb_put(&out, 0x30, body.d, body.n); derb_free(&body);
    }
    Value res = ab_from_bytes(vm, (const char *)out.d, (int)out.n); derb_free(&out);
    promise_settle(vm, p, 1, res); return 1;
}
static int rsa_import_der(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int kind = rsa_alg_kind_upper(alg); int is_priv = !strcmp(fmt, "pkcs8"); free(fmt); free(alg);
    if (kind < 0) return crypto_reject(vm, p, "NotSupportedError", "Unsupported import algorithm"), 1;
    size_t dn = 0; unsigned char *der = crypto_bs_copy(argv[1], &dn);
    if (!der) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    const unsigned char *p0 = der, *end0 = der + dn; int tag; const unsigned char *v; size_t l;
    RBig N, E, D, P, Q, DP, DQ, QI, VER;
    int ok = 0;
    if (der_next(&p0, end0, &tag, &v, &l) && tag == 0x30) {
        const unsigned char *p1 = v, *end1 = v + l;
        if (!is_priv) {
            const unsigned char *av, *bv; size_t al, bl;
            if (der_next(&p1, end1, &tag, &av, &al) && tag == 0x30 && rsa_check_algid(av, al)
                && der_next(&p1, end1, &tag, &bv, &bl) && tag == 0x03 && bl >= 2 && bv[0] == 0) {
                const unsigned char *p2 = bv + 1, *end2 = bv + bl; const unsigned char *sv; size_t sl;
                if (der_next(&p2, end2, &tag, &sv, &sl) && tag == 0x30) {
                    const unsigned char *p3 = sv, *end3 = sv + sl;
                    if (der_parse_int(&p3, end3, &N) && der_parse_int(&p3, end3, &E)) ok = 1;
                }
            }
        } else {
            const unsigned char *av, *ov; size_t al, ol;
            if (der_parse_int(&p1, end1, &VER) && der_next(&p1, end1, &tag, &av, &al) && tag == 0x30 && rsa_check_algid(av, al)
                && der_next(&p1, end1, &tag, &ov, &ol) && tag == 0x04) {
                const unsigned char *p2 = ov, *end2 = ov + ol; const unsigned char *sv; size_t sl;
                if (der_next(&p2, end2, &tag, &sv, &sl) && tag == 0x30) {
                    const unsigned char *p3 = sv, *end3 = sv + sl;
                    if (der_parse_int(&p3, end3, &VER) && der_parse_int(&p3, end3, &N) && der_parse_int(&p3, end3, &E)
                        && der_parse_int(&p3, end3, &D) && der_parse_int(&p3, end3, &P) && der_parse_int(&p3, end3, &Q)
                        && der_parse_int(&p3, end3, &DP) && der_parse_int(&p3, end3, &DQ) && der_parse_int(&p3, end3, &QI)) ok = 1;
                }
            }
        }
    }
    free(der);
    if (!ok || N.n == 0 || E.n == 0) return crypto_reject(vm, p, "DataError", "Invalid RSA key data"), 1;
    Value hv = argv[2].t == V_OBJ ? get_property(vm, argv[2], "hash") : v_undef();
    if (hv.t == V_UNDEF) return crypto_reject(vm, p, "TypeError", "RSA algorithm hash is required"), 1;
    char canon[16]; int hw = crypto_hash_from_value(vm, hv, canon);
    if (hw < 0) return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1;
    static const char *const pk_pub[] = {"verify", NULL}; static const char *const pk_priv[] = {"sign", NULL};
    static const char *const oa_pub[] = {"encrypt", "wrapKey", NULL}; static const char *const oa_priv[] = {"decrypt", "unwrapKey", NULL};
    const char *const *allow = (kind == 2) ? (is_priv ? oa_priv : oa_pub) : (is_priv ? pk_priv : pk_pub);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], allow, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    int bits = rb_bitlen(&N);
    Obj *k = rsa_build_key(vm, kind, hw, is_priv, value_to_bool(argv[3]), usages, bits, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}

static int rsa_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int kind = rsa_alg_kind_upper(alg);
    if (kind < 0) { free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported import algorithm"), 1; }
    if (argv[1].t != V_OBJ) { free(fmt); free(alg); return crypto_reject(vm, p, "TypeError", "JWK keyData must be an object"), 1; }
    Obj *jwk = argv[1].u.o;
    char *kty = rsa_prop_str(vm, jwk, "kty");
    if (!kty || strcmp(kty, "RSA")) { free(kty); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "Invalid JWK kty"), 1; }
    free(kty);
    char *nstr = rsa_prop_str(vm, jwk, "n"), *estr = rsa_prop_str(vm, jwk, "e"), *dstr = rsa_prop_str(vm, jwk, "d");
    if (!nstr || !estr) { free(nstr); free(estr); free(dstr); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "JWK n and e are required"), 1; }
    size_t nn = 0, en = 0; unsigned char *nb = rsa_b64url_dec(nstr, &nn), *eb = rsa_b64url_dec(estr, &en);
    RBig N, E; rb_from_bytes(&N, nb, nn); rb_from_bytes(&E, eb, en);
    if (N.n == 0 || E.n == 0) { free(nb); free(eb); free(nstr); free(estr); free(dstr); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "Invalid RSA JWK"), 1; }
    int is_priv = dstr && *dstr;
    char *pstr = NULL, *qstr = NULL, *dpstr = NULL, *dqstr = NULL, *qistr = NULL;
    if (is_priv) {
        pstr = rsa_prop_str(vm, jwk, "p"); qstr = rsa_prop_str(vm, jwk, "q"); dpstr = rsa_prop_str(vm, jwk, "dp"); dqstr = rsa_prop_str(vm, jwk, "dq"); qistr = rsa_prop_str(vm, jwk, "qi");
        if (!pstr || !qstr || !dpstr || !dqstr || !qistr) {
            free(nb); free(eb); free(nstr); free(estr); free(dstr); free(pstr); free(qstr); free(dpstr); free(dqstr); free(qistr); free(fmt); free(alg);
            return crypto_reject(vm, p, "DataError", "RSA private JWK is missing CRT parameters"), 1;
        }
    }
    Value hv = argv[2].t == V_OBJ ? get_property(vm, argv[2], "hash") : v_undef();
    if (hv.t == V_UNDEF) { free(nb); free(eb); free(nstr); free(estr); free(dstr); free(pstr); free(qstr); free(dpstr); free(dqstr); free(qistr); free(fmt); free(alg); return crypto_reject(vm, p, "TypeError", "RSA algorithm hash is required"), 1; }
    char canon[16]; int hw = crypto_hash_from_value(vm, hv, canon);
    if (hw < 0) { free(nb); free(eb); free(nstr); free(estr); free(dstr); free(pstr); free(qstr); free(dpstr); free(dqstr); free(qistr); free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1; }
    static const char *const pk_pub[] = {"verify", NULL}; static const char *const pk_priv[] = {"sign", NULL};
    static const char *const oa_pub[] = {"encrypt", "wrapKey", NULL}; static const char *const oa_priv[] = {"decrypt", "unwrapKey", NULL};
    const char *const *allow = (kind == 2) ? (is_priv ? oa_priv : oa_pub) : (is_priv ? pk_priv : pk_pub);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], allow, 0, &usages, &ename, &emsg)) {
        free(nb); free(eb); free(nstr); free(estr); free(dstr); free(pstr); free(qstr); free(dpstr); free(dqstr); free(qistr); free(fmt); free(alg);
        return crypto_reject(vm, p, ename, emsg), 1;
    }
    int bits = rb_bitlen(&N), bytes = N.n * 4;
    Obj *k = crypto_new_key(vm, is_priv ? "private" : "public", rsa_alg_canon(kind), hw, bits, (const unsigned char *)"", 0, value_to_bool(argv[3]), usages);
    obj_set(k, "__rsa_kind", v_num(kind));
    rsa_jwk_set_bytes(k, "__rsa_n", nb, nn); rsa_jwk_set_bytes(k, "__rsa_e", eb, en);
    obj_set(k, "__rsa_bytes", v_num(bytes));
    {
        Obj *al2 = obj_new(OBJ_OBJECT);
        obj_set(al2, "name", v_str(rsa_alg_canon(kind)));
        Obj *ho = obj_new(OBJ_OBJECT); obj_set(ho, "name", v_str(crypto_hash_canon(hw))); obj_set(al2, "hash", v_obj(ho));
        obj_set(al2, "modulusLength", v_num(bits));
        Value abv = ab_from_bytes(vm, (const char *)eb, en);
        if (abv.t == V_OBJ && abv.u.o) obj_set(al2, "publicExponent", v_obj(ta_new_view(vm, 1, abv.u.o, 0, (int)en)));
        obj_set(k, "algorithm", v_obj(al2));
    }
    if (is_priv) {
        size_t q = 0; unsigned char *b;
#define RSA_STORE_STR(prop, str) do { size_t z_ = 0; unsigned char *bb_ = rsa_b64url_dec((str), &z_); if (!bb_) bb_ = (unsigned char *)malloc(1); rsa_jwk_set_bytes(k, (prop), bb_, z_); free(bb_); } while (0)
        RSA_STORE_STR("__rsa_d", dstr); RSA_STORE_STR("__rsa_p", pstr); RSA_STORE_STR("__rsa_q", qstr); RSA_STORE_STR("__rsa_dp", dpstr); RSA_STORE_STR("__rsa_dq", dqstr); RSA_STORE_STR("__rsa_qi", qistr);
#undef RSA_STORE_STR
        (void)q; (void)b;
    }
    free(nb); free(eb); free(nstr); free(estr); free(dstr); free(pstr); free(qstr); free(dpstr); free(dqstr); free(qistr); free(fmt); free(alg);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static const char *rsa_jwk_alg_name(int kind, int hw) {
    static const char *rs[] = {"RS1","RS256","RS384","RS512"};
    static const char *ps[] = {"PS1","PS256","PS384","PS512"};
    static const char *oa[] = {"RSA-OAEP","RSA-OAEP-256","RSA-OAEP-384","RSA-OAEP-512"};
    if (hw < 0 || hw > 3) hw = 1;
    return kind == 0 ? rs[hw] : kind == 1 ? ps[hw] : oa[hw];
}
static int rsa_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Obj *key = keyv.u.o; int kind = rsa_key_kind(vm, keyv);
    if (kind < 0 || obj_get(key, "__rsa_n").t == V_UNDEF) return crypto_reject(vm, p, "NotSupportedError", "Unsupported key export algorithm"), 1;
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "kty", v_str("RSA"));
    const char *props[] = {"__rsa_n","__rsa_e","__rsa_d","__rsa_p","__rsa_q","__rsa_dp","__rsa_dq","__rsa_qi"};
    const char *names[] = {"n","e","d","p","q","dp","dq","qi"};
    int count = (obj_get(key, "__rsa_d").t != V_UNDEF) ? 8 : 2;
    for (int i = 0; i < count; i++) { Value v = obj_get(key, props[i]); if (v.t == V_STR) obj_set(jwk, names[i], v_str(v.u.s)); }
    int hw = crypto_key_hash_id(vm, keyv);
    obj_set(jwk, "alg", v_str(rsa_jwk_alg_name(kind, hw)));
    obj_set(jwk, "ext", v_bool(1));
    Value uv = get_property(vm, keyv, "usages");
    Obj *ops = obj_new(OBJ_ARRAY);
    if (uv.t == V_OBJ && uv.u.o && uv.u.o->type == OBJ_ARRAY) for (int i = 0; i < uv.u.o->len; i++) array_push_raw(ops, uv.u.o->items[i]);
    obj_set(jwk, "key_ops", v_obj(ops));
    promise_settle(vm, p, 1, v_obj(jwk)); return 1;
}
static int rsa_pss_em(VM *vm, int hw, const unsigned char *sig_or_em, size_t emLen, int emBits, const unsigned char *msg, size_t mlen, int sLen, unsigned char *emOut) {
    int hlen = crypto_hash_len(hw); if (emLen < (size_t)(hlen + sLen + 2)) return 0;
    unsigned char mh[64]; size_t ml = 0; crypto_hash_bytes(hw, msg, mlen, mh, &ml);
    int dbLen = (int)emLen - hlen - 1; unsigned char salt[64]; if (sLen > 0) crypto_random_bytes(salt, (size_t)sLen); else sLen = 0;
    /* caller expects to verify too; support verify when sig_or_em is marker? separate sign/verify below */
    (void)sig_or_em; (void)emOut; (void)emBits; (void)dbLen; (void)salt; return 0;
}
static int rsa_pss_sign(VM *vm, int hw, int sLen, const unsigned char *msg, size_t mlen, const RBig *N, int modBits, const RBig *D, unsigned char *sig, size_t *siglen) {
    int emBits = modBits - 1, emLen = (emBits + 7) / 8, hlen = crypto_hash_len(hw);
    if (sLen < 0) sLen = hlen;
    if (emLen < hlen + sLen + 2) return 0;
    unsigned char mh[64]; size_t ml = 0; crypto_hash_bytes(hw, msg, mlen, mh, &ml);
    unsigned char *salt = (unsigned char *)malloc((size_t)(sLen ? sLen : 1)); crypto_random_bytes(salt, (size_t)sLen);
    unsigned char *mprime = (unsigned char *)malloc(8 + (size_t)hlen + (size_t)sLen);
    memset(mprime, 0, 8); memcpy(mprime + 8, mh, (size_t)hlen); memcpy(mprime + 8 + hlen, salt, (size_t)sLen);
    unsigned char H[64]; size_t hl = 0; crypto_hash_bytes(hw, mprime, 8 + (size_t)hlen + (size_t)sLen, H, &hl);
    int dbLen = emLen - hlen - 1;
    unsigned char *DB = (unsigned char *)malloc((size_t)dbLen); memset(DB, 0, (size_t)dbLen);
    DB[dbLen - 1 - sLen] = 0x01; memcpy(DB + dbLen - sLen, salt, (size_t)sLen);
    unsigned char *dbMask = (unsigned char *)malloc((size_t)dbLen); rsa_mgf1(hw, H, (size_t)hlen, dbMask, (size_t)dbLen);
    for (int i = 0; i < dbLen; i++) DB[i] ^= dbMask[i];
    int zeroBits = 8 * emLen - emBits; if (zeroBits > 0) DB[0] &= (unsigned char)(0xFF >> zeroBits);
    unsigned char *EM = (unsigned char *)malloc((size_t)emLen); memcpy(EM, DB, (size_t)dbLen); memcpy(EM + dbLen, H, (size_t)hlen); EM[emLen - 1] = 0xBC;
    RBig m; rb_from_bytes(&m, EM, (size_t)emLen); RBig s; rb_modpow(&m, D, N, &s);
    rb_to_bytes(&s, sig, (size_t)emLen); *siglen = (size_t)emLen;
    free(salt); free(mprime); free(DB); free(dbMask); free(EM); return 1;
}
static int rsa_pss_verify(VM *vm, int hw, int sLen, const unsigned char *msg, size_t mlen, const RBig *N, int modBits, const RBig *E, const unsigned char *sig, size_t siglen) {
    int emBits = modBits - 1, emLen = (emBits + 7) / 8, hlen = crypto_hash_len(hw);
    if (sLen < 0) sLen = hlen;
    if (emLen < hlen + sLen + 2 || siglen != (size_t)emLen) return 0;
    RBig s; rb_from_bytes(&s, sig, siglen); if (rb_cmp(&s, N) >= 0) return 0;
    RBig m; rb_modpow(&s, E, N, &m); unsigned char *EM = (unsigned char *)malloc((size_t)emLen); rb_to_bytes(&m, EM, (size_t)emLen);
    int ok = 0;
    if (EM[emLen - 1] == 0xBC) {
        int dbLen = emLen - hlen - 1; unsigned char *DB = (unsigned char *)malloc((size_t)dbLen); memcpy(DB, EM, (size_t)dbLen);
        int zeroBits = 8 * emLen - emBits; if (zeroBits > 0) DB[0] &= (unsigned char)(0xFF >> zeroBits);
        unsigned char *dbMask = (unsigned char *)malloc((size_t)dbLen); rsa_mgf1(hw, EM + dbLen, (size_t)hlen, dbMask, (size_t)dbLen);
        for (int i = 0; i < dbLen; i++) DB[i] ^= dbMask[i];
        if (zeroBits > 0) DB[0] &= (unsigned char)(0xFF >> zeroBits);
        int pos = dbLen - 1 - sLen;
        if (pos >= 0 && DB[pos] == 0x01) {
            int good = 1; for (int i = 0; i < pos; i++) if (DB[i] != 0) { good = 0; break; }
            if (good) {
                unsigned char mh[64]; size_t ml = 0; crypto_hash_bytes(hw, msg, mlen, mh, &ml);
                size_t pl = 8 + (size_t)hlen + (size_t)sLen; unsigned char *mprime = (unsigned char *)malloc(pl);
                memset(mprime, 0, 8); memcpy(mprime + 8, mh, (size_t)hlen); memcpy(mprime + 8 + hlen, DB + pos + 1, (size_t)sLen);
                unsigned char H2[64]; size_t h2l = 0; crypto_hash_bytes(hw, mprime, pl, H2, &h2l);
                unsigned char diff = 0; for (int i = 0; i < hlen; i++) diff |= (unsigned char)(H2[i] ^ EM[dbLen + i]);
                ok = (diff == 0); free(mprime);
            }
        }
        free(DB); free(dbMask);
    }
    free(EM); return ok;
}
static int rsa_sign_verify_op(VM *vm, Obj *p, int isverify, int argc, Value *argv, char *alg) {
    int kind = rsa_alg_kind_upper(alg); free(alg);
    if (kind < 0) return crypto_reject(vm, p, "NotSupportedError", "Unsupported signing algorithm"), 1;
    if (isverify && argc < 4) return crypto_reject(vm, p, "TypeError", "Failed to execute 'verify' on 'SubtleCrypto': 4 arguments required"), 1;
    if (!isverify && argc < 3) return crypto_reject(vm, p, "TypeError", "Failed to execute 'sign' on 'SubtleCrypto': 3 arguments required"), 1;
    if (rsa_key_kind(vm, argv[1]) != kind) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], isverify ? "verify" : "sign")) return crypto_reject(vm, p, "InvalidAccessError", isverify ? "Unable to use this key to verify" : "Unable to use this key to sign"), 1;
    char kt[16]; rsa_key_type(vm, argv[1], kt, sizeof(kt));
    if ((isverify && strcmp(kt, "public")) || (!isverify && strcmp(kt, "private"))) return crypto_reject(vm, p, "InvalidAccessError", "Key type mismatch"), 1;
    int hw = crypto_key_hash_id(vm, argv[1]); if (hw < 0) return crypto_reject(vm, p, "OperationError", "Invalid RSA key hash"), 1;
    Obj *key = argv[1].u.o; RBig N, E, D; rsa_big_prop(key, "__rsa_n", &N, NULL); rsa_big_prop(key, "__rsa_e", &E, NULL); rsa_big_prop(key, "__rsa_d", &D, NULL);
    int k = (int)value_to_number(obj_get(key, "__rsa_bytes")); if (k <= 0) k = rb_bitlen(&N) / 8;
    Value datav = isverify ? argv[3] : argv[2];
    size_t dn = 0; unsigned char *data = crypto_bs_copy(datav, &dn);
    if (!data) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    int sLen = -1;
    if (kind == 1) {
        Value sl = get_property(vm, argv[0], "saltLength");
        if (sl.t != V_UNDEF) { double sd = value_to_number(sl); sLen = (int)sd; }
    }
    if (!isverify) {
        unsigned char *sig = (unsigned char *)malloc((size_t)k);
        if (kind == 0) {
            size_t plen = 0; const char *pfx = rsa_digest_prefix(hw, &plen); int hlen = crypto_hash_len(hw);
            if (k < (int)(plen + hlen + 11)) { free(data); free(sig); return crypto_reject(vm, p, "OperationError", "RSA modulus too short"), 1; }
            unsigned char *EM = (unsigned char *)malloc((size_t)k); memset(EM, 0, (size_t)k); EM[0] = 0; EM[1] = 1;
            size_t ps = (size_t)k - (size_t)plen - (size_t)hlen - 3; memset(EM + 2, 0xFF, ps); EM[2 + ps] = 0;
            memcpy(EM + 3 + ps, pfx, plen); crypto_hash_bytes(hw, data, dn, EM + 3 + ps + plen, &(size_t){0});
            RBig m; rb_from_bytes(&m, EM, (size_t)k); RBig s; rb_modpow(&m, &D, &N, &s); rb_to_bytes(&s, sig, (size_t)k); free(EM);
        } else {
            size_t slen = 0; if (!rsa_pss_sign(vm, hw, sLen, data, dn, &N, rb_bitlen(&N), &D, sig, &slen)) { free(data); free(sig); return crypto_reject(vm, p, "OperationError", "RSA-PSS signing failed"), 1; }
        }
        free(data);
        Value out = ab_from_bytes(vm, (const char *)sig, k); free(sig); promise_settle(vm, p, 1, out); return 1;
    }
    size_t sn = 0; unsigned char *sig = crypto_bs_copy(argv[2], &sn);
    if (!sig) { free(data); return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1; }
    int ok = 0;
    if (kind == 1) ok = rsa_pss_verify(vm, hw, sLen, data, dn, &N, rb_bitlen(&N), &E, sig, sn);
    else if (sn == (size_t)k) {
        RBig s; rb_from_bytes(&s, sig, sn); if (rb_cmp(&s, &N) < 0) {
            RBig m; rb_modpow(&s, &E, &N, &m); unsigned char *EM = (unsigned char *)malloc((size_t)k); rb_to_bytes(&m, EM, (size_t)k);
            size_t plen = 0; const char *pfx = rsa_digest_prefix(hw, &plen); int hlen = crypto_hash_len(hw);
            unsigned char *exp = (unsigned char *)malloc((size_t)k); memset(exp, 0, (size_t)k); exp[0] = 0; exp[1] = 1;
            size_t ps = (size_t)k - (size_t)plen - (size_t)hlen - 3; memset(exp + 2, 0xFF, ps); exp[2 + ps] = 0;
            memcpy(exp + 3 + ps, pfx, plen); crypto_hash_bytes(hw, data, dn, exp + 3 + ps + plen, &(size_t){0});
            unsigned char diff = 0; for (int i = 0; i < k; i++) diff |= (unsigned char)(EM[i] ^ exp[i]); ok = (diff == 0); free(EM); free(exp);
        }
    }
    free(data); free(sig); promise_settle(vm, p, 1, v_bool(ok)); return 1;
}
static int rsa_oaep_op(VM *vm, Obj *p, int isdec, int argc, Value *argv, char *alg) {
    free(alg);
    if (rsa_key_kind(vm, argv[1]) != 2) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], isdec ? "decrypt" : "encrypt")) return crypto_reject(vm, p, "InvalidAccessError", isdec ? "Unable to use this key to decrypt" : "Unable to use this key to encrypt"), 1;
    char kt[16]; rsa_key_type(vm, argv[1], kt, sizeof(kt));
    if ((!isdec && strcmp(kt, "public")) || (isdec && strcmp(kt, "private"))) return crypto_reject(vm, p, "InvalidAccessError", "Key type mismatch"), 1;
    int hw = crypto_key_hash_id(vm, argv[1]); if (hw < 0) return crypto_reject(vm, p, "OperationError", "Invalid RSA-OAEP key hash"), 1;
    int hlen = crypto_hash_len(hw);
    Obj *key = argv[1].u.o; RBig N, E, D; rsa_big_prop(key, "__rsa_n", &N, NULL); rsa_big_prop(key, "__rsa_e", &E, NULL); rsa_big_prop(key, "__rsa_d", &D, NULL);
    int k = (int)value_to_number(obj_get(key, "__rsa_bytes")); if (k <= 0) k = rb_bitlen(&N) / 8;
    unsigned char *label = NULL; size_t llen = 0;
    if (argv[0].t == V_OBJ) {
        Value lv = get_property(vm, argv[0], "label");
        if (lv.t != V_UNDEF && lv.t != V_NULL) { label = crypto_bs_copy(lv, &llen); if (!label) return crypto_reject(vm, p, "TypeError", "RSA-OAEP label is not a BufferSource"), 1; }
    }
    size_t inlen = 0; unsigned char *in = crypto_bs_copy(argv[2], &inlen);
    if (!in) { free(label); return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1; }
    unsigned char lhash[64]; size_t lhl = 0; crypto_hash_bytes(hw, label ? label : (const unsigned char *)"", llen, lhash, &lhl); free(label);
    if (!isdec) {
        if (inlen > (size_t)(k - 2 * hlen - 2)) { free(in); return crypto_reject(vm, p, "OperationError", "RSA-OAEP message too long"), 1; }
        unsigned char *EM = (unsigned char *)malloc((size_t)k); memset(EM, 0, (size_t)k);
        int dbLen = k - hlen - 1; unsigned char *DB = EM + 1 + hlen; memcpy(DB, lhash, (size_t)hlen);
        size_t ps = (size_t)dbLen - (size_t)hlen - 1 - inlen; memset(DB + hlen, 0, ps); DB[hlen + ps] = 0x01; memcpy(DB + hlen + ps + 1, in, inlen);
        unsigned char *seed = EM + 1; crypto_random_bytes(seed, (size_t)hlen);
        unsigned char *dbMask = (unsigned char *)malloc((size_t)dbLen); rsa_mgf1(hw, seed, (size_t)hlen, dbMask, (size_t)dbLen);
        for (int i = 0; i < dbLen; i++) DB[i] ^= dbMask[i];
        unsigned char *seedMask = (unsigned char *)malloc((size_t)hlen); rsa_mgf1(hw, DB, (size_t)dbLen, seedMask, (size_t)hlen);
        for (int i = 0; i < hlen; i++) seed[i] ^= seedMask[i];
        free(dbMask); free(seedMask);
        RBig m; rb_from_bytes(&m, EM, (size_t)k); RBig c; rb_modpow(&m, &E, &N, &c);
        unsigned char *out = (unsigned char *)malloc((size_t)k); rb_to_bytes(&c, out, (size_t)k); free(EM); free(in);
        Value res = ab_from_bytes(vm, (const char *)out, k); free(out); promise_settle(vm, p, 1, res); return 1;
    }
    if (inlen != (size_t)k) { free(in); return crypto_reject(vm, p, "OperationError", "RSA-OAEP ciphertext length mismatch"), 1; }
    RBig c; rb_from_bytes(&c, in, inlen); free(in); if (rb_cmp(&c, &N) >= 0) return crypto_reject(vm, p, "OperationError", "RSA-OAEP decryption failed"), 1;
    RBig m; rb_modpow(&c, &D, &N, &m); unsigned char *EM = (unsigned char *)malloc((size_t)k); rb_to_bytes(&m, EM, (size_t)k);
    int ok = (EM[0] == 0); int dbLen = k - hlen - 1;
    unsigned char *seed = (unsigned char *)malloc((size_t)hlen); memcpy(seed, EM + 1, (size_t)hlen);
    unsigned char *DB = (unsigned char *)malloc((size_t)dbLen); memcpy(DB, EM + 1 + hlen, (size_t)dbLen);
    unsigned char *sm = (unsigned char *)malloc((size_t)hlen); rsa_mgf1(hw, DB, (size_t)dbLen, sm, (size_t)hlen);
    for (int i = 0; i < hlen; i++) seed[i] ^= sm[i];
    unsigned char *dm = (unsigned char *)malloc((size_t)dbLen); rsa_mgf1(hw, seed, (size_t)hlen, dm, (size_t)dbLen);
    for (int i = 0; i < dbLen; i++) DB[i] ^= dm[i];
    unsigned char diff = 0; for (int i = 0; i < hlen; i++) diff |= (unsigned char)(DB[i] ^ lhash[i]); if (diff) ok = 0;
    int idx = -1; for (int i = hlen; i < dbLen; i++) { if (DB[i] == 0) continue; if (DB[i] == 1) { idx = i; } else ok = 0; break; }
    if (idx < 0) ok = 0;
    int outn = idx >= 0 ? dbLen - idx - 1 : 0;
    unsigned char *msg = NULL; if (ok && outn > 0) { msg = (unsigned char *)malloc((size_t)outn); memcpy(msg, DB + idx + 1, (size_t)outn); }
    free(EM); free(seed); free(DB); free(sm); free(dm);
    if (!ok) { free(msg); return crypto_reject(vm, p, "OperationError", "RSA-OAEP decryption failed"), 1; }
    Value res = ab_from_bytes(vm, (const char *)(msg ? msg : (unsigned char *)""), outn); free(msg); promise_settle(vm, p, 1, res); return 1;
}

/* ---------- w224: WebCrypto ECDSA / ECDH (P-256, P-384, P-521) ---------- */
typedef struct {
    const char *name;
    int bits, bytes;
    const char *p, *b, *gx, *gy, *n;
} EcSpec;
static const EcSpec ec_specs[3] = {
    { "P-256", 256, 32,
      "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff",
      "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b",
      "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296",
      "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5",
      "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551" },
    { "P-384", 384, 48,
      "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000ffffffff",
      "b3312fa7e23ee7e4988e056be3f82d19181d9c6efe8141120314088f5013875ac656398d8a2ed19d2a85c8edd3ec2aef",
      "aa87ca22be8b05378eb1c71ef320ad746e1d3b628ba79b9859f741e082542a385502f25dbf55296c3a545e3872760ab7",
      "3617de4a96262c6f5d9e98bf9292dc29f8f41dbd289a147ce9da3113b5f0b8c00a60b1ce1d7e819d7a431d7c90ea0e5f",
      "ffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973" },
    { "P-521", 521, 66,
      "01ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
      "0051953eb9618e1c9a1f929a21a0b68540eea2da725b99b315f3b8b489918ef109e156193951ec7e937b1652c0bd3bb1bf073573df883d2c34f1ef451fd46b503f00",
      "00c6858e06b70404e9cd9e3ecb662395b4429c648139053fb521f828af606b4d3dbaa14b5e77efe75928fe1dc127a2ffa8de3348b3c1856a429bf97e7e31c2e5bd66",
      "011839296a789a3bc0045c8a5fb42c7d1bd998f54449579b446817afbd17273e662c97ee72995ef42640c550b9013fad0761353c7086a272c24088be94769fd16650",
      "01fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffa51868783bf2f966b7fcc0148f709a5d03bb5c9b8899c47aebb6fb71e91386409" }
};
typedef struct {
    int id, bits, bytes;
    RBig p, a, b, gx, gy, n, pm2, nm2;
    uint32_t inv, ninv;
    RBig r2, one, rmont, nr2, nrmont;
    RBig am, bm, gxm, gym, two, three, eight;
} EcCtx;
typedef struct { RBig X, Y, Z; int inf; } EcPoint;

static int rb_is_zero(const RBig *a) { return a->n == 0; }
static int rb_eq(const RBig *a, const RBig *b) {
    if (a->n != b->n) return 0;
    for (int i = 0; i < a->n; i++) if (a->d[i] != b->d[i]) return 0;
    return 1;
}
static void rb_from_hex(RBig *out, const char *hex) {
    size_t l = strlen(hex), nb = l / 2;
    unsigned char *b = (unsigned char *)malloc(nb ? nb : 1);
    for (size_t i = 0; i < nb; i++) {
        int hi = hex[2 * i], lo = hex[2 * i + 1];
        hi = hi >= 'a' ? hi - 'a' + 10 : hi >= 'A' ? hi - 'A' + 10 : hi - '0';
        lo = lo >= 'a' ? lo - 'a' + 10 : lo >= 'A' ? lo - 'A' + 10 : lo - '0';
        b[i] = (unsigned char)((hi << 4) | lo);
    }
    rb_from_bytes(out, b, nb); free(b);
}
static uint32_t ec_mont_inv32(uint32_t m0) {
    uint32_t inv = 1;
    for (int i = 0; i < 5; i++) inv *= (uint32_t)(2u - m0 * inv);
    return inv;
}
static void ec_mul(EcCtx *c, const RBig *a, const RBig *b, RBig *out) {
    rb_mont_mul(a, b, &c->p, c->inv, out);
}
static void ec_add(EcCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a; rb_add(&t, b); if (rb_cmp(&t, &c->p) >= 0) rb_sub(&t, &c->p); *out = t;
}
static void ec_sub(EcCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a;
    if (rb_cmp(&t, b) >= 0) rb_sub(&t, b);
    else { rb_add(&t, &c->p); rb_sub(&t, b); }
    *out = t;
}
static void ec_to_mont(EcCtx *c, const RBig *x, RBig *out) { rb_mont_mul(x, &c->r2, &c->p, c->inv, out); }
static void ec_from_mont(EcCtx *c, const RBig *x, RBig *out) { rb_mont_mul(x, &c->one, &c->p, c->inv, out); }
static void ec_small_mont(EcCtx *c, uint32_t v, RBig *out) { RBig t; rb_from_u32(&t, v); ec_to_mont(c, &t, out); }
static int ec_ctx_init(EcCtx *c, int id) {
    memset(c, 0, sizeof(*c));
    const EcSpec *s = &ec_specs[id];
    c->id = id; c->bits = s->bits; c->bytes = s->bytes;
    rb_from_hex(&c->p, s->p); rb_from_hex(&c->b, s->b);
    rb_from_hex(&c->gx, s->gx); rb_from_hex(&c->gy, s->gy); rb_from_hex(&c->n, s->n);
    c->a = c->p; rb_sub_small(&c->a, 3);
    c->pm2 = c->p; rb_sub_small(&c->pm2, 2);
    c->nm2 = c->n; rb_sub_small(&c->nm2, 2);
    c->inv = ec_mont_inv32(c->p.d[0]); c->ninv = ec_mont_inv32(c->n.d[0]);
    rb_pow2mod(&c->rmont, 32 * c->p.n, &c->p);
    rb_pow2mod(&c->r2, 64 * c->p.n, &c->p);
    rb_pow2mod(&c->nrmont, 32 * c->n.n, &c->n);
    rb_pow2mod(&c->nr2, 64 * c->n.n, &c->n);
    rb_from_u32(&c->one, 1);
    ec_to_mont(c, &c->a, &c->am); ec_to_mont(c, &c->b, &c->bm);
    ec_to_mont(c, &c->gx, &c->gxm); ec_to_mont(c, &c->gy, &c->gym);
    ec_small_mont(c, 2, &c->two); ec_small_mont(c, 3, &c->three); ec_small_mont(c, 8, &c->eight);
    return 1;
}
/* scalar arithmetic modulo n with Montgomery domain */
static void en_mul(EcCtx *c, const RBig *a, const RBig *b, RBig *out) { rb_mont_mul(a, b, &c->n, c->ninv, out); }
static void en_to_mont(EcCtx *c, const RBig *x, RBig *out) { rb_mont_mul(x, &c->nr2, &c->n, c->ninv, out); }
static void en_from_mont(EcCtx *c, const RBig *x, RBig *out) { rb_mont_mul(x, &c->one, &c->n, c->ninv, out); }
static void en_add(EcCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a; rb_add(&t, b); if (rb_cmp(&t, &c->n) >= 0) rb_sub(&t, &c->n); *out = t;
}
static void ec_nreduce(EcCtx *c, RBig *x) { while (rb_cmp(x, &c->n) >= 0) rb_sub(x, &c->n); }
static void ec_ninv(EcCtx *c, const RBig *a, RBig *out) { rb_modpow(a, &c->nm2, &c->n, out); }
static void ec_mont_inv(EcCtx *c, const RBig *a, RBig *out) {
    RBig acc = c->rmont, base = *a;
    int bl = rb_bitlen(&c->pm2);
    for (int i = bl - 1; i >= 0; i--) {
        ec_mul(c, &acc, &acc, &acc);
        if (rb_getbit(&c->pm2, i)) ec_mul(c, &acc, &base, &acc);
    }
    *out = acc;
}
static int ec_point_affine(EcCtx *c, const EcPoint *P, RBig *xs, RBig *ys) {
    if (P->inf) return 0;
    RBig zi, z2, z3, xm, ym, acc, t;
    ec_mont_inv(c, &P->Z, &zi);
    ec_mul(c, &zi, &zi, &z2); ec_mul(c, &z2, &zi, &z3);
    ec_mul(c, &P->X, &z2, &xm); ec_mul(c, &P->Y, &z3, &ym);
    ec_from_mont(c, &xm, &acc); ec_from_mont(c, &ym, &t);
    if (xs) *xs = acc; if (ys) *ys = t;
    return 1;
}
static void ec_pmake(EcCtx *c, const RBig *xm, const RBig *ym, EcPoint *P) {
    P->X = *xm; P->Y = *ym; P->Z = c->rmont; P->inf = 0;
}
static void ec_pdouble(EcCtx *c, const EcPoint *P, EcPoint *out) {
    EcPoint R; R.inf = 0;
    if (P->inf || rb_is_zero(&P->Y)) { memset(&R, 0, sizeof(R)); R.inf = 1; *out = R; return; }
    RBig A, B, C, D, E, F, X3, Y3, Z3, t1, t2;
    ec_mul(c, &P->X, &P->X, &A);
    ec_mul(c, &P->Y, &P->Y, &B);
    ec_mul(c, &B, &B, &C);
    ec_add(c, &P->X, &B, &t1); ec_mul(c, &t1, &t1, &t1); ec_sub(c, &t1, &A, &t1); ec_sub(c, &t1, &C, &t1); ec_add(c, &t1, &t1, &D);
    ec_mul(c, &P->Z, &P->Z, &t2); ec_mul(c, &t2, &t2, &t2); ec_mul(c, &t2, &c->am, &t2);
    ec_add(c, &A, &A, &E); ec_add(c, &E, &A, &E); ec_add(c, &E, &t2, &E);
    ec_mul(c, &E, &E, &F);
    ec_add(c, &D, &D, &t1); ec_sub(c, &F, &t1, &X3);
    ec_sub(c, &D, &X3, &t1); ec_mul(c, &E, &t1, &t1);
    ec_add(c, &C, &C, &t2); ec_add(c, &t2, &t2, &t2); ec_add(c, &t2, &t2, &t2);
    ec_sub(c, &t1, &t2, &Y3);
    ec_mul(c, &P->Y, &P->Z, &t1); ec_add(c, &t1, &t1, &Z3);
    R.X = X3; R.Y = Y3; R.Z = Z3; *out = R;
}
static void ec_padd(EcCtx *c, const EcPoint *P, const EcPoint *Q, EcPoint *out) {
    if (P->inf) { *out = *Q; return; }
    if (Q->inf) { *out = *P; return; }
    RBig Z1Z1, Z2Z2, U1, U2, S1, S2, H, r, HH, HHH, V, X3, Y3, Z3, t1, t2;
    ec_mul(c, &P->Z, &P->Z, &Z1Z1); ec_mul(c, &Q->Z, &Q->Z, &Z2Z2);
    ec_mul(c, &P->X, &Z2Z2, &U1); ec_mul(c, &Q->X, &Z1Z1, &U2);
    ec_mul(c, &Q->Z, &Z2Z2, &t1); ec_mul(c, &P->Y, &t1, &S1);
    ec_mul(c, &P->Z, &Z1Z1, &t1); ec_mul(c, &Q->Y, &t1, &S2);
    ec_sub(c, &U2, &U1, &H); ec_sub(c, &S2, &S1, &r);
    if (rb_is_zero(&H)) {
        if (rb_is_zero(&r)) { ec_pdouble(c, P, out); return; }
        memset(out, 0, sizeof(*out)); out->inf = 1; return;
    }
    ec_mul(c, &H, &H, &HH); ec_mul(c, &H, &HH, &HHH); ec_mul(c, &U1, &HH, &V);
    ec_mul(c, &r, &r, &X3); ec_sub(c, &X3, &HHH, &X3); ec_add(c, &V, &V, &t1); ec_sub(c, &X3, &t1, &X3);
    ec_sub(c, &V, &X3, &t1); ec_mul(c, &r, &t1, &t1); ec_mul(c, &S1, &HHH, &t2); ec_sub(c, &t1, &t2, &Y3);
    ec_mul(c, &P->Z, &Q->Z, &t1); ec_mul(c, &t1, &H, &Z3);
    out->X = X3; out->Y = Y3; out->Z = Z3; out->inf = 0;
}
static void ec_pmul(EcCtx *c, const EcPoint *P, const RBig *k, EcPoint *out) {
    EcPoint R; memset(&R, 0, sizeof(R)); R.inf = 1;
    int bl = rb_bitlen(k);
    for (int i = bl - 1; i >= 0; i--) {
        EcPoint t; ec_pdouble(c, &R, &t); R = t;
        if (rb_getbit(k, i)) { ec_padd(c, &R, P, &t); R = t; }
    }
    *out = R;
}
static void ec_gpoint(EcCtx *c, EcPoint *G) { ec_pmake(c, &c->gxm, &c->gym, G); }
static int ec_parse_point_m(EcCtx *c, const unsigned char *raw, size_t len, RBig *xm, RBig *ym) {
    if (len != (size_t)(1 + 2 * c->bytes) || raw[0] != 0x04) return 0;
    RBig x, y; rb_from_bytes(&x, raw + 1, (size_t)c->bytes); rb_from_bytes(&y, raw + 1 + c->bytes, (size_t)c->bytes);
    if (rb_cmp(&x, &c->p) >= 0 || rb_cmp(&y, &c->p) >= 0) return 0;
    RBig XM, YM, lhs, rhs, t;
    ec_to_mont(c, &x, &XM); ec_to_mont(c, &y, &YM);
    ec_mul(c, &YM, &YM, &lhs);
    ec_mul(c, &XM, &XM, &t); ec_mul(c, &t, &XM, &t);
    ec_add(c, &XM, &XM, &rhs); ec_add(c, &rhs, &XM, &rhs); /* 3X */
    ec_sub(c, &t, &rhs, &t); ec_add(c, &t, &c->bm, &rhs);
    if (!rb_eq(&lhs, &rhs)) return 0;
    *xm = XM; *ym = YM; return 1;
}
static void ec_rand_scalar(EcCtx *c, RBig *out) {
    unsigned char *b = (unsigned char *)malloc((size_t)c->bytes);
    int rem = c->bits % 8;
    unsigned char mask = rem ? (unsigned char)((1u << rem) - 1u) : 0xFFu;
    for (;;) {
        crypto_random_bytes(b, (size_t)c->bytes);
        b[0] &= mask;
        rb_from_bytes(out, b, (size_t)c->bytes);
        if (out->n > 0 && rb_cmp(out, &c->n) < 0) break;
    }
    free(b);
}
static int ec_curve_id(const char *s) {
    if (!s) return -1;
    if (!strcmp(s, "P-256")) return 0;
    if (!strcmp(s, "P-384")) return 1;
    if (!strcmp(s, "P-521")) return 2;
    return -1;
}
static const char *ec_upper(char *s) { for (char *q = s; *q; q++) *q = (char)toupper((unsigned char)*q); return s; }
static int ec_alg_kind(const char *up) {
    if (up && !strcmp(up, "ECDSA")) return 1;
    if (up && !strcmp(up, "ECDH")) return 2;
    return -1;
}
static const char *ec_kind_name(int kind) { return kind == 1 ? "ECDSA" : "ECDH"; }
static int ec_key_info(VM *vm, Value key, int *kind, int *cid, int *is_priv) {
    if (!crypto_key_valid(key)) return 0;
    Obj *k = key.u.o;
    Value av = get_property(vm, key, "algorithm");
    if (av.t != V_OBJ) return 0;
    char *nm = value_to_cstring(vm, get_property(vm, av, "name"));
    if (!nm) return 0;
    ec_upper(nm); *kind = ec_alg_kind(nm); free(nm);
    if (*kind < 0) return 0;
    char *crv = value_to_cstring(vm, get_property(vm, av, "namedCurve"));
    if (!crv) return 0;
    *cid = ec_curve_id(crv); free(crv);
    if (*cid < 0) return 0;
    char *tp = value_to_cstring(vm, obj_get(k, "type"));
    *is_priv = tp && !strcmp(tp, "private");
    free(tp);
    return 1;
}
static Value ec_usages_filter(VM *vm, Value uv, const char *k1, const char *k2) {
    Obj *a = obj_new(OBJ_ARRAY);
    if (uv.t == V_OBJ && uv.u.o && uv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < uv.u.o->len; i++) {
            char *u = value_to_cstring(vm, uv.u.o->items[i]);
            if (u && ((k1 && !strcmp(u, k1)) || (k2 && !strcmp(u, k2)))) {
                int dup = 0;
                for (int j = 0; j < a->len; j++) if (a->items[j].t == V_STR && !strcmp(a->items[j].u.s, u)) dup = 1;
                if (!dup) array_push_raw(a, v_str(u));
            }
            free(u);
        }
    }
    return v_obj(a);
}
static int ec_jwk_b64_prop(Obj *o, const char *name, unsigned char *out, int bytes, size_t *outlen) {
    Value v = obj_get(o, name);
    if (v.t != V_STR || !v.u.s) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(v.u.s, &n);
    if (!b || n > (size_t)bytes) { free(b); return 0; }
    memset(out, 0, (size_t)bytes);
    memcpy(out + (bytes - (int)n), b, n);
    if (outlen) *outlen = n;
    free(b); return 1;
}
static Obj *ec_make_key(VM *vm, int kind, int cid, int is_priv, int extractable, Value usages,
                        const unsigned char *dbytes, const unsigned char *xbytes, const unsigned char *ybytes, const char *jwkalg) {
    EcCtx c; ec_ctx_init(&c, cid);
    unsigned char *raw = (unsigned char *)malloc((size_t)(1 + 2 * c.bytes));
    raw[0] = 0x04; memcpy(raw + 1, xbytes, (size_t)c.bytes); memcpy(raw + 1 + c.bytes, ybytes, (size_t)c.bytes);
    Obj *k = crypto_new_key(vm, is_priv ? "private" : "public", ec_kind_name(kind), -1, -1, raw, (size_t)(1 + 2 * c.bytes), extractable, usages);
    free(raw);
    Obj *al = obj_new(OBJ_OBJECT);
    obj_set(al, "name", v_str(ec_kind_name(kind)));
    obj_set(al, "namedCurve", v_str(ec_specs[cid].name));
    obj_set(k, "algorithm", v_obj(al));
    obj_set(k, "__ec_curve", v_str(ec_specs[cid].name));
    obj_set(k, "__ec_kind", v_num(kind));
    if (dbytes) { char *s = rsa_b64url_enc(dbytes, (size_t)c.bytes); obj_set(k, "__ec_d", v_str(s)); free(s); }
    if (xbytes) { char *s = rsa_b64url_enc(xbytes, (size_t)c.bytes); obj_set(k, "__ec_x", v_str(s)); free(s); }
    if (ybytes) { char *s = rsa_b64url_enc(ybytes, (size_t)c.bytes); obj_set(k, "__ec_y", v_str(s)); free(s); }
    if (jwkalg && *jwkalg) obj_set(k, "__ec_jwk_alg", v_str(jwkalg));
    return k;
}
static int ec_generate_key(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    int kind = ec_alg_kind(alg), cid = -1;
    Value crv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "namedCurve") : v_undef();
    char *crvs = crv.t == V_STR ? value_to_cstring(vm, crv) : NULL;
    if (crvs) { cid = ec_curve_id(crvs); free(crvs); }
    if (cid < 0) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported namedCurve"), 1; }
    static const char *const ec_sign_use[] = {"sign", "verify", NULL};
    static const char *const ec_dh_use[] = {"deriveBits", "deriveKey", NULL};
    const char *const *allowed = kind == 1 ? ec_sign_use : ec_dh_use;
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[2], allowed, 0, &usages, &ename, &emsg)) { free(alg); return crypto_reject(vm, p, ename, emsg), 1; }
    Value priv_usages = kind == 1 ? ec_usages_filter(vm, usages, "sign", NULL) : usages;
    Value pub_usages = kind == 1 ? ec_usages_filter(vm, usages, "verify", NULL) : ec_usages_filter(vm, usages, NULL, NULL);
    if (kind == 1 && priv_usages.t == V_OBJ && priv_usages.u.o->len == 0) { free(alg); return crypto_reject(vm, p, "SyntaxError", "Usages cannot be empty when creating a key."), 1; }
    EcCtx c; ec_ctx_init(&c, cid);
    RBig d, x, y; EcPoint G, Q;
    ec_rand_scalar(&c, &d);
    ec_gpoint(&c, &G);
    ec_pmul(&c, &G, &d, &Q);
    if (!ec_point_affine(&c, &Q, &x, &y)) { free(alg); return crypto_reject(vm, p, "OperationError", "EC key generation failed"), 1; }
    unsigned char *db = (unsigned char *)malloc((size_t)c.bytes);
    unsigned char *xb = (unsigned char *)malloc((size_t)c.bytes);
    unsigned char *yb = (unsigned char *)malloc((size_t)c.bytes);
    rb_to_bytes(&d, db, (size_t)c.bytes); rb_to_bytes(&x, xb, (size_t)c.bytes); rb_to_bytes(&y, yb, (size_t)c.bytes);
    int ext = value_to_bool(argv[1]);
    Obj *pub = ec_make_key(vm, kind, cid, 0, ext, pub_usages, NULL, xb, yb, NULL);
    Obj *priv = ec_make_key(vm, kind, cid, 1, ext, priv_usages, db, xb, yb, NULL);
    free(db); free(xb); free(yb); free(alg);
    Obj *pair = obj_new(OBJ_OBJECT);
    obj_set(pair, "publicKey", v_obj(pub)); obj_set(pair, "privateKey", v_obj(priv));
    promise_settle(vm, p, 1, v_obj(pair)); return 1;
}
static int ec_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int kind = ec_alg_kind(alg); free(alg); free(fmt);
    if (argv[1].t != V_OBJ) return crypto_reject(vm, p, "TypeError", "JWK keyData must be an object"), 1;
    Obj *jwk = argv[1].u.o;
    char *kty = rsa_prop_str(vm, jwk, "kty");
    if (!kty || strcmp(kty, "EC")) { free(kty); return crypto_reject(vm, p, "DataError", "Invalid JWK kty"), 1; }
    free(kty);
    char *crv = rsa_prop_str(vm, jwk, "crv"); int cid = ec_curve_id(crv);
    Value kcrv = argv[2].t == V_OBJ ? get_property(vm, argv[2], "namedCurve") : v_undef();
    char *kcrvs = kcrv.t == V_STR ? value_to_cstring(vm, kcrv) : NULL;
    int kcid = ec_curve_id(kcrvs); free(kcrvs);
    if (!crv || kcid < 0 || cid < 0 || cid != kcid) { free(crv); return crypto_reject(vm, p, "DataError", "Invalid JWK curve"), 1; }
    EcCtx c; ec_ctx_init(&c, cid);
    unsigned char *xb = (unsigned char *)malloc((size_t)c.bytes), *yb = (unsigned char *)malloc((size_t)c.bytes), *db = (unsigned char *)malloc((size_t)c.bytes);
    int has_d = obj_get(jwk, "d").t != V_UNDEF;
    if (!ec_jwk_b64_prop(jwk, "x", xb, c.bytes, NULL) || !ec_jwk_b64_prop(jwk, "y", yb, c.bytes, NULL)) { free(crv); free(xb); free(yb); free(db); return crypto_reject(vm, p, "DataError", "Invalid JWK coordinate"), 1; }
    RBig xm, ym, x, y;
    {
        unsigned char *raw = (unsigned char *)malloc((size_t)(1 + 2 * c.bytes));
        raw[0] = 0x04; memcpy(raw + 1, xb, (size_t)c.bytes); memcpy(raw + 1 + c.bytes, yb, (size_t)c.bytes);
        int okp = ec_parse_point_m(&c, raw, (size_t)(1 + 2 * c.bytes), &xm, &ym);
        free(raw);
        if (!okp) { free(crv); free(xb); free(yb); free(db); return crypto_reject(vm, p, "DataError", "Invalid EC key point"), 1; }
    }
    RBig d; rb_zero(&d);
    if (has_d) {
        if (!ec_jwk_b64_prop(jwk, "d", db, c.bytes, NULL)) { free(crv); free(xb); free(yb); free(db); return crypto_reject(vm, p, "DataError", "Invalid JWK d"), 1; }
        rb_from_bytes(&d, db, (size_t)c.bytes);
        if (d.n == 0 || rb_cmp(&d, &c.n) >= 0) { free(crv); free(xb); free(yb); free(db); return crypto_reject(vm, p, "DataError", "Invalid JWK d"), 1; }
        EcPoint G, Q; ec_gpoint(&c, &G); ec_pmul(&c, &G, &d, &Q);
        if (!ec_point_affine(&c, &Q, &x, &y)) { free(crv); free(xb); free(yb); free(db); return crypto_reject(vm, p, "DataError", "Invalid JWK d"), 1; }
        unsigned char *cx = (unsigned char *)malloc((size_t)c.bytes), *cy = (unsigned char *)malloc((size_t)c.bytes);
        rb_to_bytes(&x, cx, (size_t)c.bytes); rb_to_bytes(&y, cy, (size_t)c.bytes);
        int mismatch = memcmp(cx, xb, (size_t)c.bytes) != 0 || memcmp(cy, yb, (size_t)c.bytes) != 0;
        free(cx); free(cy);
        if (mismatch) { free(crv); free(xb); free(yb); free(db); return crypto_reject(vm, p, "DataError", "JWK d does not match public key"), 1; }
    }
    static const char *const ec_sign_pub[] = {"verify", NULL}, *const ec_sign_priv[] = {"sign", NULL};
    static const char *const ec_dh_pub[] = {NULL}, *const ec_dh_priv[] = {"deriveBits", "deriveKey", NULL};
    const char *const *allowed = kind == 1 ? (has_d ? ec_sign_priv : ec_sign_pub) : (has_d ? ec_dh_priv : ec_dh_pub);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], allowed, 1, &usages, &ename, &emsg)) { free(crv); free(xb); free(yb); free(db); return crypto_reject(vm, p, ename, emsg), 1; }
    char *jalg = rsa_prop_str(vm, jwk, "alg");
    Obj *k = ec_make_key(vm, kind, cid, has_d, value_to_bool(argv[3]), usages, has_d ? db : NULL, xb, yb, jalg);
    free(jalg); free(crv); free(xb); free(yb); free(db);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int ec_import_raw(VM *vm, Obj *p, int argc, Value *argv, int kind, int cid, char *fmt, char *alg) {
    free(fmt); free(alg);
    size_t dn = 0; unsigned char *raw = crypto_bs_copy(argv[1], &dn);
    if (!raw) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    EcCtx c; ec_ctx_init(&c, cid);
    RBig xm, ym;
    if (!ec_parse_point_m(&c, raw, dn, &xm, &ym)) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid EC public key data"), 1; }
    unsigned char *xb = (unsigned char *)malloc((size_t)c.bytes), *yb = (unsigned char *)malloc((size_t)c.bytes);
    memcpy(xb, raw + 1, (size_t)c.bytes); memcpy(yb, raw + 1 + c.bytes, (size_t)c.bytes);
    static const char *const ec_sign_pub[] = {"verify", NULL};
    static const char *const ec_dh_pub[] = {NULL};
    const char *const *allowed = kind == 1 ? ec_sign_pub : ec_dh_pub;
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], allowed, 1, &usages, &ename, &emsg)) { free(raw); free(xb); free(yb); return crypto_reject(vm, p, ename, emsg), 1; }
    Obj *k = ec_make_key(vm, kind, cid, 0, value_to_bool(argv[3]), usages, NULL, xb, yb, NULL);
    free(raw); free(xb); free(yb);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static const unsigned char ec_oid_ecpub[] = {0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01};
static const unsigned char ec_oid_p256[] = {0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07};
static const unsigned char ec_oid_p384[] = {0x06,0x05,0x2b,0x81,0x04,0x00,0x22};
static const unsigned char ec_oid_p521[] = {0x06,0x05,0x2b,0x81,0x04,0x00,0x23};
static const unsigned char *ec_curve_oid(int cid, size_t *n) {
    if (cid == 0) { *n = sizeof(ec_oid_p256); return ec_oid_p256; }
    if (cid == 1) { *n = sizeof(ec_oid_p384); return ec_oid_p384; }
    *n = sizeof(ec_oid_p521); return ec_oid_p521;
}
static const unsigned char ec_oid_ecpub_c[] = {0x2a,0x86,0x48,0xce,0x3d,0x02,0x01};
static const unsigned char ec_oid_p256_c[] = {0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07};
static const unsigned char ec_oid_p384_c[] = {0x2b,0x81,0x04,0x00,0x22};
static const unsigned char ec_oid_p521_c[] = {0x2b,0x81,0x04,0x00,0x23};
static int ec_export_der(VM *vm, Obj *p, Value keyv, char *fmt) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    int kind, cid, is_priv_key; if (!ec_key_info(vm, keyv, &kind, &cid, &is_priv_key)) return crypto_reject(vm, p, "NotSupportedError", "Unsupported key export algorithm"), 1;
    if (is_priv != is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key type does not match key format"), 1;
    EcCtx c; ec_ctx_init(&c, cid);
    Obj *key = keyv.u.o;
    Value rv = obj_get(key, "__raw"); size_t rn = 0; unsigned char *raw = crypto_bs_copy(rv, &rn);
    if (!raw || rn != (size_t)(1 + 2 * c.bytes)) { free(raw); return crypto_reject(vm, p, "OperationError", "Invalid EC key material"), 1; }
    DerBuf algid; derb_begin(&algid); derb_raw(&algid, ec_oid_ecpub, sizeof(ec_oid_ecpub));
    size_t oidn = 0; const unsigned char *oid = ec_curve_oid(cid, &oidn); derb_raw(&algid, oid, oidn);
    DerBuf algseq; derb_begin(&algseq); derb_put(&algseq, 0x30, algid.d, algid.n); derb_free(&algid);
    DerBuf out; derb_begin(&out);
    if (!is_priv) {
        DerBuf body; derb_begin(&body); derb_raw(&body, algseq.d, algseq.n);
        unsigned char *bits = (unsigned char *)malloc(rn + 1); bits[0] = 0; memcpy(bits + 1, raw, rn);
        derb_put(&body, 0x03, bits, rn + 1); free(bits);
        derb_put(&out, 0x30, body.d, body.n); derb_free(&body);
    } else {
        Value dv = obj_get(key, "__ec_d"); size_t dn = 0;
        unsigned char *db = rsa_b64url_dec(dv.t == V_STR ? dv.u.s : "", &dn);
        if (!db || dn == 0 || dn > (size_t)c.bytes) { free(db); free(raw); derb_free(&algseq); derb_free(&out); return crypto_reject(vm, p, "OperationError", "Invalid EC private key"), 1; }
        unsigned char *dfix = (unsigned char *)malloc((size_t)c.bytes); memset(dfix, 0, (size_t)c.bytes); memcpy(dfix + (c.bytes - (int)dn), db, dn);
        DerBuf ecpriv; derb_begin(&ecpriv);
        RBig one; rb_from_u32(&one, 1); derb_put_int(&ecpriv, &one);
        derb_put(&ecpriv, 0x04, dfix, (size_t)c.bytes);
        unsigned char *pbits = (unsigned char *)malloc(rn + 1); pbits[0] = 0; memcpy(pbits + 1, raw, rn);
        DerBuf pubseq; derb_begin(&pubseq); derb_put(&pubseq, 0x03, pbits, rn + 1); free(pbits);
        DerBuf pubwrap; derb_begin(&pubwrap); derb_put(&pubwrap, 0xa1, pubseq.d, pubseq.n); derb_free(&pubseq);
        derb_raw(&ecpriv, pubwrap.d, pubwrap.n); derb_free(&pubwrap);
        DerBuf ecseq; derb_begin(&ecseq); derb_put(&ecseq, 0x30, ecpriv.d, ecpriv.n); derb_free(&ecpriv);
        RBig ver0; rb_from_u32(&ver0, 0);
        DerBuf body; derb_begin(&body); derb_put_int(&body, &ver0);
        derb_raw(&body, algseq.d, algseq.n);
        derb_put(&body, 0x04, ecseq.d, ecseq.n); derb_free(&ecseq);
        derb_put(&out, 0x30, body.d, body.n); derb_free(&body);
        free(db); free(dfix);
    }
    derb_free(&algseq); free(raw);
    Value res = ab_from_bytes(vm, (const char *)out.d, (int)out.n); derb_free(&out);
    promise_settle(vm, p, 1, res); return 1;
}
static int ec_der_oid_match(const unsigned char *v, size_t l, int *cid) {
    if (l == sizeof(ec_oid_p256_c) && !memcmp(v, ec_oid_p256_c, l)) { *cid = 0; return 1; }
    if (l == sizeof(ec_oid_p384_c) && !memcmp(v, ec_oid_p384_c, l)) { *cid = 1; return 1; }
    if (l == sizeof(ec_oid_p521_c) && !memcmp(v, ec_oid_p521_c, l)) { *cid = 2; return 1; }
    return 0;
}
static int ec_import_der(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int kind = ec_alg_kind(alg); int is_priv = !strcmp(fmt, "pkcs8"); free(fmt); free(alg);
    size_t dn = 0; unsigned char *der = crypto_bs_copy(argv[1], &dn);
    if (!der) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    const unsigned char *p0 = der, *end0 = der + dn; int tag, cid = -1; const unsigned char *v; size_t l;
    unsigned char *pubraw = NULL, *db = NULL; size_t publen = 0, dlen = 0;
    int ok = 0;
    if (der_next(&p0, end0, &tag, &v, &l) && tag == 0x30) {
        const unsigned char *p1 = v, *end1 = v + l;
        const unsigned char *av; size_t al;
        int verok = 1;
        if (is_priv) { const unsigned char *vv; size_t vl; verok = der_next(&p1, end1, &tag, &vv, &vl) && tag == 0x02; }
        if (verok && der_next(&p1, end1, &tag, &av, &al) && tag == 0x30) {
            const unsigned char *pa = av, *enda = av + al; const unsigned char *o1, *o2; size_t l1, l2;
            if (der_next(&pa, enda, &tag, &o1, &l1) && tag == 0x06 && l1 == sizeof(ec_oid_ecpub_c) && !memcmp(o1, ec_oid_ecpub_c, l1)
                && der_next(&pa, enda, &tag, &o2, &l2) && tag == 0x06 && ec_der_oid_match(o2, l2, &cid)) {
                if (!is_priv) {
                    const unsigned char *bv; size_t bl;
                    if (der_next(&p1, end1, &tag, &bv, &bl) && tag == 0x03 && bl >= 2 && bv[0] == 0) {
                        publen = bl - 1; pubraw = (unsigned char *)malloc(publen); memcpy(pubraw, bv + 1, publen); ok = 1;
                    }
                } else {
                    const unsigned char *ov; size_t ol;
                    if (der_next(&p1, end1, &tag, &ov, &ol) && tag == 0x04) {
                        const unsigned char *p2 = ov, *end2 = ov + ol; const unsigned char *sv; size_t sl;
                        if (der_next(&p2, end2, &tag, &sv, &sl) && tag == 0x30) {
                            const unsigned char *p3 = sv, *end3 = sv + sl; RBig ver;
                            if (der_parse_int(&p3, end3, &ver) && der_next(&p3, end3, &tag, &ov, &ol) && tag == 0x04) {
                                dlen = ol; db = (unsigned char *)malloc(dlen); memcpy(db, ov, dlen);
                                while (p3 < end3) {
                                    if (!der_next(&p3, end3, &tag, &ov, &ol)) break;
                                    if (tag == 0xa1) {
                                        const unsigned char *p4 = ov, *end4 = ov + ol; const unsigned char *pv; size_t pl;
                                        if (der_next(&p4, end4, &tag, &pv, &pl) && tag == 0x03 && pl >= 2 && pv[0] == 0) {
                                            publen = pl - 1; pubraw = (unsigned char *)malloc(publen); memcpy(pubraw, pv + 1, publen);
                                        }
                                    }
                                }
                                ok = 1;
                            }
                        }
                    }
                }
            }
        }
    }
    free(der);
    if (!ok || cid < 0) { free(pubraw); free(db); return crypto_reject(vm, p, "DataError", "Invalid EC key data"), 1; }
    EcCtx c; ec_ctx_init(&c, cid);
    RBig d; rb_zero(&d);
    if (is_priv) {
        rb_from_bytes(&d, db, dlen);
        if (d.n == 0 || rb_cmp(&d, &c.n) >= 0) { free(pubraw); free(db); return crypto_reject(vm, p, "DataError", "Invalid EC private key"), 1; }
        if (!pubraw) {
            EcPoint G, Q; RBig x, y; ec_gpoint(&c, &G); ec_pmul(&c, &G, &d, &Q);
            if (!ec_point_affine(&c, &Q, &x, &y)) { free(db); return crypto_reject(vm, p, "DataError", "Invalid EC private key"), 1; }
            publen = (size_t)(1 + 2 * c.bytes); pubraw = (unsigned char *)malloc(publen); pubraw[0] = 0x04;
            rb_to_bytes(&x, pubraw + 1, (size_t)c.bytes); rb_to_bytes(&y, pubraw + 1 + c.bytes, (size_t)c.bytes);
        } else {
            if (publen != (size_t)(1 + 2 * c.bytes) || pubraw[0] != 0x04) { free(pubraw); free(db); return crypto_reject(vm, p, "DataError", "Invalid EC public key"), 1; }
            RBig xm, ym; if (!ec_parse_point_m(&c, pubraw, publen, &xm, &ym)) { free(pubraw); free(db); return crypto_reject(vm, p, "DataError", "Invalid EC public key"), 1; }
        }
    } else {
        if (!pubraw || publen != (size_t)(1 + 2 * c.bytes) || pubraw[0] != 0x04) { free(pubraw); return crypto_reject(vm, p, "DataError", "Invalid EC public key"), 1; }
        RBig xm, ym; if (!ec_parse_point_m(&c, pubraw, publen, &xm, &ym)) { free(pubraw); return crypto_reject(vm, p, "DataError", "Invalid EC public key"), 1; }
    }
    static const char *const ec_sign_pub[] = {"verify", NULL}, *const ec_sign_priv[] = {"sign", NULL};
    static const char *const ec_dh_pub[] = {NULL}, *const ec_dh_priv[] = {"deriveBits", "deriveKey", NULL};
    const char *const *allowed = kind == 1 ? (is_priv ? ec_sign_priv : ec_sign_pub) : (is_priv ? ec_dh_priv : ec_dh_pub);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], allowed, 1, &usages, &ename, &emsg)) { free(pubraw); free(db); return crypto_reject(vm, p, ename, emsg), 1; }
    unsigned char *dfix = NULL;
    if (is_priv) { dfix = (unsigned char *)malloc((size_t)c.bytes); memset(dfix, 0, (size_t)c.bytes); memcpy(dfix + (c.bytes - (int)dlen), db, dlen); }
    Obj *k = ec_make_key(vm, kind, cid, is_priv, value_to_bool(argv[3]), usages, dfix, pubraw + 1, pubraw + 1 + c.bytes, NULL);
    free(dfix); free(db); free(pubraw);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int ec_import_any(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int kind = ec_alg_kind(alg);
    if (kind < 0) { free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported import algorithm"), 1; }
    if (!strcmp(fmt, "jwk")) return ec_import_jwk(vm, p, argc, argv, fmt, alg);
    if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8")) return ec_import_der(vm, p, argc, argv, fmt, alg);
    Value kcrv = argv[2].t == V_OBJ ? get_property(vm, argv[2], "namedCurve") : v_undef();
    char *kcrvs = kcrv.t == V_STR ? value_to_cstring(vm, kcrv) : NULL;
    int cid = ec_curve_id(kcrvs); free(kcrvs);
    if (cid < 0) { free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported namedCurve"), 1; }
    return ec_import_raw(vm, p, argc, argv, kind, cid, fmt, alg);
}
static int ec_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    int kind, cid, is_priv; if (!ec_key_info(vm, keyv, &kind, &cid, &is_priv)) return crypto_reject(vm, p, "NotSupportedError", "Unsupported key export algorithm"), 1;
    Obj *key = keyv.u.o;
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "kty", v_str("EC"));
    Value xv = obj_get(key, "__ec_x"), yv = obj_get(key, "__ec_y");
    if (xv.t == V_STR) obj_set(jwk, "x", v_str(xv.u.s));
    if (yv.t == V_STR) obj_set(jwk, "y", v_str(yv.u.s));
    obj_set(jwk, "crv", v_str(ec_specs[cid].name));
    if (is_priv) { Value dv = obj_get(key, "__ec_d"); if (dv.t == V_STR) obj_set(jwk, "d", v_str(dv.u.s)); }
    if (!is_priv) { Value jav = obj_get(key, "__ec_jwk_alg"); if (jav.t == V_STR) obj_set(jwk, "alg", v_str(jav.u.s)); }
    promise_settle(vm, p, 1, v_obj(jwk)); return 1;
}
static int ec_export_raw(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    int kind, cid, is_priv;
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!ec_key_info(vm, keyv, &kind, &cid, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (is_priv) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Value res = ab_from_bytes(vm, (const char *)raw, (int)n); free(raw);
    promise_settle(vm, p, 1, res); return 1;
}
static int ec_key_priv_scalar(VM *vm, EcCtx *c, Obj *key, RBig *d) {
    Value dv = obj_get(key, "__ec_d"); if (dv.t != V_STR) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(dv.u.s, &n);
    if (!b || n == 0 || n > (size_t)c->bytes) { free(b); return 0; }
    rb_from_bytes(d, b, n); free(b);
    return d->n > 0 && rb_cmp(d, &c->n) < 0;
}
static int ec_key_pub_point(VM *vm, EcCtx *c, Obj *key, EcPoint *Q) {
    Value rv = obj_get(key, "__raw"); size_t n = 0; unsigned char *raw = crypto_bs_copy(rv, &n);
    if (!raw) return 0;
    RBig xm, ym; int ok = ec_parse_point_m(c, raw, n, &xm, &ym);
    free(raw);
    if (!ok) return 0;
    ec_pmake(c, &xm, &ym, Q); return 1;
}
static int ec_ecdsa_sign_verify(VM *vm, Obj *p, int isverify, int argc, Value *argv, char *alg) {
    free(alg);
    Value hashv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "hash") : v_undef();
    if (hashv.t == V_UNDEF) return crypto_reject(vm, p, "TypeError", "ECDSA algorithm hash is required"), 1;
    char canon[16]; int hw = crypto_hash_from_value(vm, hashv, canon);
    if (hw < 0) return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1;
    int kind, cid, is_priv;
    if (!ec_key_info(vm, argv[1], &kind, &cid, &is_priv) || kind != 1) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], isverify ? "verify" : "sign")) return crypto_reject(vm, p, "InvalidAccessError", isverify ? "Unable to use this key to verify" : "Unable to use this key to sign"), 1;
    if ((!isverify && !is_priv) || (isverify && is_priv)) return crypto_reject(vm, p, "InvalidAccessError", "Key type mismatch"), 1;
    Value datav = isverify ? argv[3] : argv[2];
    size_t dn = 0; unsigned char *data = crypto_bs_copy(datav, &dn);
    if (!data) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    unsigned char dig[64]; size_t hlen = 0; crypto_hash_bytes(hw, data, dn, dig, &hlen); free(data);
    EcCtx c; ec_ctx_init(&c, cid);
    RBig z; int take = c.bytes < (int)hlen ? c.bytes : (int)hlen;
    rb_from_bytes(&z, dig, (size_t)take); ec_nreduce(&c, &z);
    Obj *key = argv[1].u.o;
    if (!isverify) {
        RBig d; if (!ec_key_priv_scalar(vm, &c, key, &d)) return crypto_reject(vm, p, "OperationError", "Invalid EC private key"), 1;
        EcPoint G; ec_gpoint(&c, &G);
        RBig r, s, k, x, y;
        for (int tries = 0; tries < 64; tries++) {
            ec_rand_scalar(&c, &k);
            EcPoint R; ec_pmul(&c, &G, &k, &R);
            if (!ec_point_affine(&c, &R, &x, &y)) continue;
            r = x; ec_nreduce(&c, &r);
            if (r.n == 0) continue;
            RBig rM, dM, zM, sumM, kinv, t;
            en_to_mont(&c, &r, &rM); en_to_mont(&c, &d, &dM);
            en_mul(&c, &rM, &dM, &t); en_from_mont(&c, &t, &t);
            en_add(&c, &z, &t, &sumM);
            ec_ninv(&c, &k, &kinv);
            RBig kM, sum_mont;
            en_to_mont(&c, &kinv, &kM); en_to_mont(&c, &sumM, &sum_mont);
            en_mul(&c, &kM, &sum_mont, &t); en_from_mont(&c, &t, &s);
            if (s.n == 0) continue;
            size_t sn = (size_t)c.bytes * 2; unsigned char *out = (unsigned char *)malloc(sn);
            rb_to_bytes(&r, out, (size_t)c.bytes); rb_to_bytes(&s, out + c.bytes, (size_t)c.bytes);
            Value res = ab_from_bytes(vm, (const char *)out, (int)sn); free(out);
            promise_settle(vm, p, 1, res); return 1;
        }
        return crypto_reject(vm, p, "OperationError", "ECDSA signing failed"), 1;
    }
    size_t sn = 0; unsigned char *sig = crypto_bs_copy(argv[2], &sn);
    if (!sig) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    if (sn != (size_t)c.bytes * 2) { free(sig); promise_settle(vm, p, 1, v_bool(0)); return 1; }
    RBig r, s; rb_from_bytes(&r, sig, (size_t)c.bytes); rb_from_bytes(&s, sig + c.bytes, (size_t)c.bytes); free(sig);
    if (r.n == 0 || s.n == 0 || rb_cmp(&r, &c.n) >= 0 || rb_cmp(&s, &c.n) >= 0) { promise_settle(vm, p, 1, v_bool(0)); return 1; }
    EcPoint Q; if (!ec_key_pub_point(vm, &c, key, &Q)) return crypto_reject(vm, p, "OperationError", "Invalid EC public key"), 1;
    RBig w, u1, u2, tM;
    ec_ninv(&c, &s, &w);
    en_to_mont(&c, &z, &tM); en_to_mont(&c, &w, &u1); en_mul(&c, &tM, &u1, &u1); en_from_mont(&c, &u1, &u1);
    en_to_mont(&c, &r, &tM); en_to_mont(&c, &w, &u2); en_mul(&c, &tM, &u2, &u2); en_from_mont(&c, &u2, &u2);
    EcPoint G, A, B, R; ec_gpoint(&c, &G);
    ec_pmul(&c, &G, &u1, &A); ec_pmul(&c, &Q, &u2, &B); ec_padd(&c, &A, &B, &R);
    if (R.inf) { promise_settle(vm, p, 1, v_bool(0)); return 1; }
    RBig x, y; if (!ec_point_affine(&c, &R, &x, &y)) { promise_settle(vm, p, 1, v_bool(0)); return 1; }
    ec_nreduce(&c, &x);
    promise_settle(vm, p, 1, v_bool(rb_eq(&x, &r))); return 1;
}
static int ec_ecdh_op(VM *vm, Obj *p, int iskey, int argc, Value *argv, char *alg) {
    free(alg);
    if (argv[0].t != V_OBJ) return crypto_reject(vm, p, "TypeError", "ECDH algorithm parameters are required"), 1;
    Value pubv = get_property(vm, argv[0], "public");
    int k1, c1, priv1, k2, c2, priv2;
    if (!ec_key_info(vm, argv[1], &k1, &c1, &priv1) || k1 != 2 || !priv1) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], iskey ? "deriveKey" : "deriveBits")) return crypto_reject(vm, p, "InvalidAccessError", iskey ? "Unable to use this key to deriveKey" : "Unable to use this key to deriveBits"), 1;
    if (!ec_key_info(vm, pubv, &k2, &c2, &priv2) || k2 != 2 || priv2) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (c1 != c2) return crypto_reject(vm, p, "InvalidAccessError", "Named curve mismatch"), 1;
    EcCtx c; ec_ctx_init(&c, c1);
    Obj *privk = argv[1].u.o, *pubk = pubv.u.o;
    RBig d; if (!ec_key_priv_scalar(vm, &c, privk, &d)) return crypto_reject(vm, p, "OperationError", "Invalid EC private key"), 1;
    EcPoint Q, S; if (!ec_key_pub_point(vm, &c, pubk, &Q)) return crypto_reject(vm, p, "OperationError", "Invalid EC public key"), 1;
    ec_pmul(&c, &Q, &d, &S);
    if (S.inf) return crypto_reject(vm, p, "OperationError", "ECDH derived point at infinity"), 1;
    RBig x, y; if (!ec_point_affine(&c, &S, &x, &y)) return crypto_reject(vm, p, "OperationError", "ECDH failed"), 1;
    unsigned char *xb = (unsigned char *)malloc((size_t)c.bytes); rb_to_bytes(&x, xb, (size_t)c.bytes);
    int outbits = 0;
    static const char *const ec_hmac_usage[] = {"sign", "verify", NULL};
    static const char *const ec_aes_usage[] = {"encrypt", "decrypt", "wrapKey", "unwrapKey", NULL};
    char canon[16]; char dalg[32] = ""; int derived_hash = -1; Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!iskey) {
        if (argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_NULL) {
            double ld = value_to_number(argv[2]);
            if (!(ld >= 0) || ld != (double)(long long)ld || ((long long)ld % 8) != 0) { free(xb); return crypto_reject(vm, p, "OperationError", "length must be a multiple of 8"), 1; }
            outbits = (int)ld;
        } else outbits = c.bytes * 8;
        if (outbits > c.bytes * 8) { free(xb); return crypto_reject(vm, p, "OperationError", "derived bit length is too small"), 1; }
    } else {
        Value dv = argv[2];
        char *dalg_up = crypto_alg_upper(vm, dv);
        if (!strcmp(dalg_up, "HMAC")) {
            Value dhv = dv.t == V_OBJ ? get_property(vm, dv, "hash") : v_undef();
            if (dhv.t == V_UNDEF) { free(dalg_up); free(xb); return crypto_reject(vm, p, "TypeError", "HmacKeyParams.hash is required"), 1; }
            derived_hash = crypto_hash_from_value(vm, dhv, canon);
            if (derived_hash < 0) { free(dalg_up); free(xb); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1; }
            outbits = crypto_hash_block_bits(derived_hash);
            if (derived_hash >= 4) {
                Value lv0 = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                if (lv0.t == V_UNDEF || lv0.t == V_NULL) { free(dalg_up); free(xb); return crypto_reject(vm, p, "NotSupportedError", "Explicit algorithm length member is required"), 1; }
                if (value_to_number(lv0) == 0) { free(dalg_up); free(xb); return crypto_reject(vm, p, "TypeError", "The property 'algorithm.length' must not be zero. Received 0"), 1; }
            }
            if (dv.t == V_OBJ) {
                Value lv = get_property(vm, dv, "length");
                if (lv.t != V_UNDEF && lv.t != V_NULL) {
                    double ld = value_to_number(lv);
                    if (!(ld > 0) || ld != (double)(int)ld) { free(dalg_up); free(xb); return crypto_reject(vm, p, "OperationError", "HmacKeyParams.length is invalid"), 1; }
                    outbits = (int)ld;
                }
            }
            if (!crypto_parse_usages(vm, argv[4], ec_hmac_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); free(xb); return crypto_reject(vm, p, ename, emsg), 1; }
            strcpy(dalg, "HMAC");
        } else if (!strcmp(dalg_up, "AES-GCM") || !strcmp(dalg_up, "AES-CBC") || !strcmp(dalg_up, "AES-CTR")) {
            Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
            if (lv.t == V_UNDEF) { free(dalg_up); free(xb); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"), 1; }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); free(xb); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256"), 1; }
            outbits = bits;
            if (!crypto_parse_usages(vm, argv[4], ec_aes_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); free(xb); return crypto_reject(vm, p, ename, emsg), 1; }
            strncpy(dalg, dalg_up, 31); dalg[31] = 0;
        } else if (!strcmp(dalg_up, "AES-KW")) {
            Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
            if (lv.t == V_UNDEF) { free(dalg_up); free(xb); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"), 1; }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); free(xb); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256"), 1; }
            outbits = bits;
            if (!crypto_parse_usages_label(vm, argv[4], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(dalg_up); free(xb); return crypto_reject(vm, p, ename, emsg), 1; }
            strncpy(dalg, dalg_up, 31); dalg[31] = 0;
        } else if (!strcmp(dalg_up, "CHACHA20-POLY1305")) {
            outbits = 256;
            if (!crypto_parse_usages_label(vm, argv[4], ec_aes_usage, "ChaCha20-Poly1305", 1, &usages, &ename, &emsg)) { free(dalg_up); free(xb); return crypto_reject(vm, p, ename, emsg), 1; }
            usages = chacha_order_usages(vm, usages);
            strcpy(dalg, "ChaCha20-Poly1305");
        } else { free(dalg_up); free(xb); return crypto_reject(vm, p, "NotSupportedError", "Unsupported derived key algorithm"), 1; }
        free(dalg_up);
        if (outbits > c.bytes * 8) { free(xb); return crypto_reject(vm, p, "OperationError", "derived bit length is too small"), 1; }
    }
    size_t outlen = (size_t)(outbits / 8);
    unsigned char *out = (unsigned char *)malloc(outlen ? outlen : 1);
    for (size_t i = 0; i < outlen; i++) out[i] = i < (size_t)c.bytes ? xb[i] : 0;
    free(xb);
    if (!iskey) {
        Value res = ab_from_bytes(vm, (const char *)out, (int)outlen); free(out);
        promise_settle(vm, p, 1, res); return 1;
    }
    Obj *nk = crypto_new_key(vm, "secret", dalg, derived_hash, outbits, out, outlen, value_to_bool(argv[3]), usages);
    free(out);
    promise_settle(vm, p, 1, v_obj(nk)); return 1;
}

/* ---------- w225: WebCrypto Ed25519 (Edwards25519, RFC 8032) ---------- */
typedef struct {
    RBig p, d, sqrtm1, L, bx, by;
    RBig pm2, p58, lm2, one;
    uint32_t inv, linv;
    RBig r2, rmont, lr2, lmont;
    RBig dm, d2m, bxm, bym, sm;
} EdCtx;
typedef struct { RBig X, Y, Z, T; } EdPoint;

static void rb_from_le(RBig *out, const unsigned char *p, size_t len) {
    rb_zero(out);
    for (size_t i = 0; i < len; i++) {
        int limb = (int)(i / 4), sh = (int)((i % 4) * 8);
        if (limb < RB_MAX) out->d[limb] |= ((uint32_t)p[i]) << sh;
    }
    for (int i = 0; i < RB_MAX; i++) if (out->d[i]) out->n = i + 1;
}
static void rb_to_le(const RBig *a, unsigned char *out, size_t len) {
    for (size_t i = 0; i < len; i++) {
        int limb = (int)(i / 4), sh = (int)((i % 4) * 8);
        out[i] = limb < a->n ? (unsigned char)((a->d[limb] >> sh) & 0xFFu) : 0;
    }
}
static void ed_fmul(EdCtx *c, const RBig *a, const RBig *b, RBig *out) { rb_mont_mul(a, b, &c->p, c->inv, out); }
static void ed_fadd(EdCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a; rb_add(&t, b); if (rb_cmp(&t, &c->p) >= 0) rb_sub(&t, &c->p); *out = t;
}
static void ed_fsub(EdCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a;
    if (rb_cmp(&t, b) >= 0) rb_sub(&t, b);
    else { rb_add(&t, &c->p); rb_sub(&t, b); }
    *out = t;
}
static void ed_fneg(EdCtx *c, const RBig *a, RBig *out) {
    if (a->n == 0) { rb_zero(out); } else { RBig t = c->p; rb_sub(&t, a); *out = t; }
}
static void ed_to_mont(EdCtx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->r2, &c->p, c->inv, out); }
static void ed_from_mont(EdCtx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->one, &c->p, c->inv, out); }
static void ed_fpow(EdCtx *c, const RBig *base, const RBig *exp, RBig *out) {
    RBig acc = c->rmont, b = *base;
    int bl = rb_bitlen(exp);
    for (int i = bl - 1; i >= 0; i--) {
        ed_fmul(c, &acc, &acc, &acc);
        if (rb_getbit(exp, i)) ed_fmul(c, &acc, &b, &acc);
    }
    *out = acc;
}
static void ed_finv(EdCtx *c, const RBig *a, RBig *out) { ed_fpow(c, a, &c->pm2, out); }
static void ed_smul(EdCtx *c, const RBig *a, const RBig *b, RBig *out) { rb_mont_mul(a, b, &c->L, c->linv, out); }
static void ed_stom(EdCtx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->lr2, &c->L, c->linv, out); }
static void ed_sfrom(EdCtx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->one, &c->L, c->linv, out); }
static void ed_sadd(EdCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a; rb_add(&t, b); if (rb_cmp(&t, &c->L) >= 0) rb_sub(&t, &c->L); *out = t;
}
static void ed_ctx_init(EdCtx *c) {
    memset(c, 0, sizeof(*c));
    rb_from_hex(&c->p, "7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffed");
    rb_from_hex(&c->d, "52036cee2b6ffe738cc740797779e89800700a4d4141d8ab75eb4dca135978a3");
    rb_from_hex(&c->sqrtm1, "2b8324804fc1df0b2b4d00993dfbd7a72f431806ad2fe478c4ee1b274a0ea0b0");
    rb_from_hex(&c->L, "1000000000000000000000000000000014def9dea2f79cd65812631a5cf5d3ed");
    rb_from_hex(&c->bx, "216936d3cd6e53fec0a4e231fdd6dc5c692cc7609525a7b2c9562d608f25d51a");
    rb_from_hex(&c->by, "6666666666666666666666666666666666666666666666666666666666666658");
    c->pm2 = c->p; rb_sub_small(&c->pm2, 2);
    c->p58 = c->p; rb_sub_small(&c->p58, 5); rb_div_small(&c->p58, 8);
    c->lm2 = c->L; rb_sub_small(&c->lm2, 2);
    rb_from_u32(&c->one, 1);
    c->inv = ec_mont_inv32(c->p.d[0]); c->linv = ec_mont_inv32(c->L.d[0]);
    rb_pow2mod(&c->rmont, 32 * c->p.n, &c->p); rb_pow2mod(&c->r2, 64 * c->p.n, &c->p);
    rb_pow2mod(&c->lmont, 32 * c->L.n, &c->L); rb_pow2mod(&c->lr2, 64 * c->L.n, &c->L);
    ed_to_mont(c, &c->d, &c->dm);
    ed_fadd(c, &c->dm, &c->dm, &c->d2m);
    ed_to_mont(c, &c->bx, &c->bxm); ed_to_mont(c, &c->by, &c->bym);
    ed_to_mont(c, &c->sqrtm1, &c->sm);
}
static void ed_identity(EdCtx *c, EdPoint *P) {
    rb_zero(&P->X); P->Y = c->rmont; P->Z = c->rmont; rb_zero(&P->T);
}
static void ed_basepoint(EdCtx *c, EdPoint *P) {
    P->X = c->bxm; P->Y = c->bym; P->Z = c->rmont; ed_fmul(c, &c->bxm, &c->bym, &P->T);
}
static void ed_padd(EdCtx *c, const EdPoint *P, const EdPoint *Q, EdPoint *out) {
    RBig t1, t2, A, B, C, D, E, F, G, H, X3, Y3, Z3, T3;
    ed_fsub(c, &P->Y, &P->X, &t1); ed_fsub(c, &Q->Y, &Q->X, &t2); ed_fmul(c, &t1, &t2, &A);
    ed_fadd(c, &P->Y, &P->X, &t1); ed_fadd(c, &Q->Y, &Q->X, &t2); ed_fmul(c, &t1, &t2, &B);
    ed_fmul(c, &P->T, &Q->T, &t1); ed_fmul(c, &t1, &c->d2m, &C);
    ed_fmul(c, &P->Z, &Q->Z, &t1); ed_fadd(c, &t1, &t1, &D);
    ed_fsub(c, &B, &A, &E); ed_fsub(c, &D, &C, &F); ed_fadd(c, &D, &C, &G); ed_fadd(c, &B, &A, &H);
    ed_fmul(c, &E, &F, &X3); ed_fmul(c, &G, &H, &Y3); ed_fmul(c, &E, &H, &T3); ed_fmul(c, &F, &G, &Z3);
    out->X = X3; out->Y = Y3; out->Z = Z3; out->T = T3;
}
static void ed_pneg(EdCtx *c, const EdPoint *P, EdPoint *out) {
    EdPoint R = *P; ed_fneg(c, &P->X, &R.X); ed_fneg(c, &P->T, &R.T); *out = R;
}
static void ed_pmul(EdCtx *c, const EdPoint *P, const RBig *k, EdPoint *out) {
    EdPoint R, T; ed_identity(c, &R);
    int bl = rb_bitlen(k);
    for (int i = bl - 1; i >= 0; i--) {
        ed_padd(c, &R, &R, &T); R = T;
        if (rb_getbit(k, i)) { ed_padd(c, &R, P, &T); R = T; }
    }
    *out = R;
}
static int ed_encode(EdCtx *c, const EdPoint *P, unsigned char out[32]) {
    RBig zi, xm, ym, xs, ys;
    ed_finv(c, &P->Z, &zi);
    ed_fmul(c, &P->X, &zi, &xm); ed_fmul(c, &P->Y, &zi, &ym);
    ed_from_mont(c, &xm, &xs); ed_from_mont(c, &ym, &ys);
    if (rb_cmp(&ys, &c->p) >= 0) return 0;
    rb_to_le(&ys, out, 32);
    out[31] &= 0x7f;
    if ((xs.d[0] & 1u) != 0) out[31] |= 0x80;
    return 1;
}
static void ed_reduce_le(EdCtx *c, const unsigned char *bytes, size_t len, RBig *out) {
    RBig r; rb_zero(&r);
    for (size_t i = len; i > 0; i--) {
        unsigned char b = bytes[i - 1];
        for (int j = 7; j >= 0; j--) {
            rb_shl1(&r);
            if ((b >> j) & 1u) rb_add_small(&r, 1);
            if (rb_cmp(&r, &c->L) >= 0) rb_sub(&r, &c->L);
        }
    }
    *out = r;
}
static int ed_decode(EdCtx *c, const unsigned char in[32], EdPoint *P) {
    unsigned char buf[32]; memcpy(buf, in, 32);
    int sign = (buf[31] >> 7) & 1; buf[31] &= 0x7f;
    RBig y; rb_from_le(&y, buf, 32);
    if (rb_cmp(&y, &c->p) >= 0) return 0;
    RBig yM, y2M, uM, vM, v3, v7, uv7, pwr, xM, x2, vx2, t, uNeg, xs;
    ed_to_mont(c, &y, &yM);
    ed_fmul(c, &yM, &yM, &y2M);
    ed_fsub(c, &y2M, &c->rmont, &uM);
    ed_fmul(c, &c->dm, &y2M, &t); ed_fadd(c, &t, &c->rmont, &vM);
    ed_fmul(c, &vM, &vM, &t); ed_fmul(c, &t, &vM, &v3);
    ed_fmul(c, &v3, &v3, &t); ed_fmul(c, &t, &vM, &v7);
    ed_fmul(c, &uM, &v7, &uv7);
    ed_fpow(c, &uv7, &c->p58, &pwr);
    ed_fmul(c, &uM, &v3, &t); ed_fmul(c, &t, &pwr, &xM);
    ed_fmul(c, &xM, &xM, &x2); ed_fmul(c, &x2, &vM, &vx2);
    if (!rb_eq(&vx2, &uM)) {
        ed_fneg(c, &uM, &uNeg);
        if (!rb_eq(&vx2, &uNeg)) return 0;
        ed_fmul(c, &xM, &c->sm, &xM);
        ed_fmul(c, &xM, &xM, &t); ed_fmul(c, &t, &vM, &vx2);
        if (!rb_eq(&vx2, &uM)) return 0;
    }
    ed_from_mont(c, &xM, &xs);
    if (xs.n == 0 && sign) return 0;
    if ((int)(xs.d[0] & 1u) != sign) { ed_fneg(c, &xM, &xM); }
    P->X = xM; P->Y = yM; P->Z = c->rmont; ed_fmul(c, &xM, &yM, &P->T);
    return 1;
}
static void ed_expand_seed(EdCtx *c, const unsigned char seed[32], RBig *a_reduced, unsigned char prefix[32], unsigned char pub[32]) {
    unsigned char h[64]; size_t hl = 0;
    crypto_hash_bytes(3, seed, 32, h, &hl);
    h[0] &= 248; h[31] &= 127; h[31] |= 64;
    ed_reduce_le(c, h, 32, a_reduced);
    memcpy(prefix, h + 32, 32);
    EdPoint B, A; ed_basepoint(c, &B); ed_pmul(c, &B, a_reduced, &A); ed_encode(c, &A, pub);
}
static void ed_sign_core(EdCtx *c, const unsigned char seed[32], const unsigned char pub[32], const unsigned char *msg, size_t mlen, unsigned char sig[64]) {
    RBig a, r, k, ka, prod, S;
    unsigned char prefix[32], pub2[32], *buf, h1[64], h2[64], Rbytes[32]; size_t hl = 0;
    ed_expand_seed(c, seed, &a, prefix, pub2);
    buf = (unsigned char *)malloc(64 + mlen + 1); memcpy(buf, prefix, 32); if (mlen) memcpy(buf + 32, msg, mlen);
    crypto_hash_bytes(3, buf, 32 + mlen, h1, &hl);
    ed_reduce_le(c, h1, 64, &r);
    EdPoint B, R; ed_basepoint(c, &B); ed_pmul(c, &B, &r, &R); ed_encode(c, &R, Rbytes);
    memcpy(buf, Rbytes, 32); memcpy(buf + 32, pub, 32); if (mlen) memcpy(buf + 64, msg, mlen);
    crypto_hash_bytes(3, buf, 64 + mlen, h2, &hl); free(buf);
    ed_reduce_le(c, h2, 64, &k);
    {
        RBig kM, aM, t;
        ed_stom(c, &k, &kM); ed_stom(c, &a, &aM); ed_smul(c, &kM, &aM, &t); ed_sfrom(c, &t, &ka);
        ed_sadd(c, &r, &ka, &S);
    }
    (void)ka; (void)prod;
    memcpy(sig, Rbytes, 32); rb_to_le(&S, sig + 32, 32);
}
static int ed_verify_core(EdCtx *c, const unsigned char pub[32], const unsigned char *msg, size_t mlen, const unsigned char sig[64]) {
    EdPoint A, R, B, SA, kA, rhs;
    if (!ed_decode(c, pub, &A)) return 0;
    if (!ed_decode(c, sig, &R)) return 0;
    RBig S; rb_from_le(&S, sig + 32, 32);
    if (rb_cmp(&S, &c->L) >= 0) return 0;
    unsigned char *buf = (unsigned char *)malloc(64 + mlen + 1);
    memcpy(buf, sig, 32); memcpy(buf + 32, pub, 32); if (mlen) memcpy(buf + 64, msg, mlen);
    unsigned char h[64]; size_t hl = 0; crypto_hash_bytes(3, buf, 64 + mlen, h, &hl); free(buf);
    RBig k; ed_reduce_le(c, h, 64, &k);
    ed_basepoint(c, &B);
    ed_pmul(c, &B, &S, &SA);
    ed_pmul(c, &A, &k, &kA);
    ed_padd(c, &R, &kA, &rhs);
    unsigned char e1[32], e2[32];
    ed_encode(c, &SA, e1); ed_encode(c, &rhs, e2);
    return memcmp(e1, e2, 32) == 0;
}
static int ed_key_info(VM *vm, Value key, int *is_priv) {
    if (!crypto_key_valid(key)) return 0;
    Value av = get_property(vm, key, "algorithm");
    if (av.t != V_OBJ) return 0;
    char *nm = value_to_cstring(vm, get_property(vm, av, "name"));
    if (!nm) return 0;
    ec_upper(nm); int ok = !strcmp(nm, "ED25519"); free(nm);
    if (!ok) return 0;
    char *tp = value_to_cstring(vm, obj_get(key.u.o, "type"));
    *is_priv = tp && !strcmp(tp, "private");
    free(tp);
    return 1;
}
static Obj *ed_make_key(VM *vm, int is_priv, int extractable, Value usages, const unsigned char *seed, const unsigned char *pub) {
    Obj *k = crypto_new_key(vm, is_priv ? "private" : "public", "Ed25519", -1, -1, pub, 32, extractable, usages);
    char *xs = rsa_b64url_enc(pub, 32); obj_set(k, "__ed_x", v_str(xs)); free(xs);
    if (seed) { char *ds = rsa_b64url_enc(seed, 32); obj_set(k, "__ed_d", v_str(ds)); free(ds); }
    return k;
}
static int ed_generate_key(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    free(alg);
    static const char *const ed_use[] = {"sign", "verify", NULL};
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[2], ed_use, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Value priv_use = ec_usages_filter(vm, usages, "sign", NULL);
    Value pub_use = ec_usages_filter(vm, usages, "verify", NULL);
    if (priv_use.t == V_OBJ && priv_use.u.o->len == 0) return crypto_reject(vm, p, "SyntaxError", "Usages cannot be empty when creating a key."), 1;
    EdCtx c; ed_ctx_init(&c);
    unsigned char seed[32], prefix[32], pub[32]; RBig a;
    crypto_random_bytes(seed, 32);
    ed_expand_seed(&c, seed, &a, prefix, pub);
    int ext = value_to_bool(argv[1]);
    Obj *pubk = ed_make_key(vm, 0, 1, pub_use, NULL, pub);
    Obj *privk = ed_make_key(vm, 1, ext, priv_use, seed, pub);
    Obj *pair = obj_new(OBJ_OBJECT);
    obj_set(pair, "publicKey", v_obj(pubk)); obj_set(pair, "privateKey", v_obj(privk));
    promise_settle(vm, p, 1, v_obj(pair)); return 1;
}
static int ed_b64_exact(Obj *o, const char *name, unsigned char out[32]) {
    Value v = obj_get(o, name); if (v.t != V_STR || !v.u.s) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(v.u.s, &n);
    if (!b || n != 32) { free(b); return 0; }
    memcpy(out, b, 32); free(b); return 1;
}
static int ed_jwk_meta_ok(VM *vm, Obj *jwk, int extractable, Value usages) {
    Value extv = get_property(vm, v_obj(jwk), "ext");
    if (extv.t != V_UNDEF && extv.t != V_NULL && !value_to_bool(extv) && extractable) return 0;
    Value kov = get_property(vm, v_obj(jwk), "key_ops");
    if (kov.t != V_UNDEF && kov.t != V_NULL) {
        if (kov.t != V_OBJ || !kov.u.o || kov.u.o->type != OBJ_ARRAY) return -1;
        if (usages.t == V_OBJ && usages.u.o && usages.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < usages.u.o->len; i++) {
                char *u = value_to_cstring(vm, usages.u.o->items[i]); if (!u) return 0;
                int found = 0;
                for (int j = 0; j < kov.u.o->len; j++) {
                    char *v = value_to_cstring(vm, kov.u.o->items[j]);
                    if (v && !strcmp(u, v)) found = 1;
                    free(v);
                }
                free(u);
                if (!found) return 0;
            }
        }
    }
    return 1;
}
static int ed_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    if (argv[1].t != V_OBJ) return crypto_reject(vm, p, "TypeError", "JWK keyData must be an object"), 1;
    Obj *jwk = argv[1].u.o;
    char *kty = rsa_prop_str(vm, jwk, "kty"), *crv = rsa_prop_str(vm, jwk, "crv");
    int meta_ok = kty && !strcmp(kty, "OKP") && crv && !strcmp(crv, "Ed25519");
    free(kty); free(crv);
    if (!meta_ok) return crypto_reject(vm, p, "DataError", "Invalid Ed25519 JWK"), 1;
    { Value av_ = get_property(vm, v_obj(jwk), "alg");
      if (av_.t != V_UNDEF && av_.t != V_NULL && (av_.t != V_STR || (strcmp(av_.u.s, "Ed25519") && strcmp(av_.u.s, "EdDSA"))))
          return crypto_reject(vm, p, "DataError", "JWK \"alg\" does not match the requested algorithm"), 1;
      Value uv_ = get_property(vm, v_obj(jwk), "use");
      if (uv_.t != V_UNDEF && uv_.t != V_NULL && (uv_.t != V_STR || strcmp(uv_.u.s, "sig")))
          return crypto_reject(vm, p, "DataError", "Invalid JWK \"use\" Parameter"), 1;
    }
    unsigned char pub[32], seed[32]; int has_d = obj_get(jwk, "d").t != V_UNDEF;
    if (!ed_b64_exact(jwk, "x", pub)) return crypto_reject(vm, p, "DataError", "Invalid JWK x"), 1;
    EdCtx c; ed_ctx_init(&c);
    if (has_d) {
        if (!ed_b64_exact(jwk, "d", seed)) return crypto_reject(vm, p, "DataError", "Invalid JWK d"), 1;
        unsigned char prefix[32], pub2[32]; RBig a;
        ed_expand_seed(&c, seed, &a, prefix, pub2);
        if (memcmp(pub2, pub, 32) != 0) return crypto_reject(vm, p, "DataError", "JWK d does not match public key"), 1;
    }
    static const char *const ed_pub[] = {"verify", NULL}, *const ed_priv[] = {"sign", NULL};
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], has_d ? ed_priv : ed_pub, has_d ? 0 : 1, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    int ext = value_to_bool(argv[3]);
    { int mo_ = ed_jwk_meta_ok(vm, jwk, ext, usages);
      if (mo_ < 0) return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
      if (mo_ == 0) return crypto_reject(vm, p, "DataError", "JWK metadata mismatch"), 1;
    }
    Obj *k = ed_make_key(vm, has_d, ext, usages, has_d ? seed : NULL, pub);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static const unsigned char ed_spki_prefix[] = {0x30,0x2a,0x30,0x05,0x06,0x03,0x2b,0x65,0x70,0x03,0x21,0x00};
static const unsigned char ed_pkcs8_prefix[] = {0x30,0x2e,0x02,0x01,0x00,0x30,0x05,0x06,0x03,0x2b,0x65,0x70,0x04,0x22,0x04,0x20};
static int ed_import_der(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt); free(alg);
    size_t dn = 0; unsigned char *der = crypto_bs_copy(argv[1], &dn);
    if (!der) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    EdCtx c; ed_ctx_init(&c);
    unsigned char pub[32], seed[32];
    if (!is_priv) {
        if (dn != sizeof(ed_spki_prefix) + 32 || memcmp(der, ed_spki_prefix, sizeof(ed_spki_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid Ed25519 SPKI"), 1; }
        memcpy(pub, der + sizeof(ed_spki_prefix), 32);
    } else {
        if (dn != sizeof(ed_pkcs8_prefix) + 32 || memcmp(der, ed_pkcs8_prefix, sizeof(ed_pkcs8_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid Ed25519 PKCS8"), 1; }
        memcpy(seed, der + sizeof(ed_pkcs8_prefix), 32);
        unsigned char prefix[32]; RBig a; ed_expand_seed(&c, seed, &a, prefix, pub);
    }
    free(der);
    static const char *const ed_pub[] = {"verify", NULL}, *const ed_priv[] = {"sign", NULL};
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], is_priv ? ed_priv : ed_pub, is_priv ? 0 : 1, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = ed_make_key(vm, is_priv, value_to_bool(argv[3]), usages, is_priv ? seed : NULL, pub);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int ed_import_raw(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    size_t dn = 0; unsigned char *raw = crypto_bs_copy(argv[1], &dn);
    if (!raw) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    if (dn != 32) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid Ed25519 public key length"), 1; }
    unsigned char pub[32]; memcpy(pub, raw, 32); free(raw);
    static const char *const ed_pub[] = {"verify", NULL};
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[4], ed_pub, 1, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = ed_make_key(vm, 0, value_to_bool(argv[3]), usages, NULL, pub);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int ed_import_any(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    if (!strcmp(fmt, "jwk")) return ed_import_jwk(vm, p, argc, argv, fmt, alg);
    if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8")) return ed_import_der(vm, p, argc, argv, fmt, alg);
    return ed_import_raw(vm, p, argc, argv, fmt, alg);
}
static int ed_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    int is_priv; if (!ed_key_info(vm, keyv, &is_priv)) return crypto_reject(vm, p, "NotSupportedError", "Unsupported key export algorithm"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "alg", v_str("Ed25519"));
    obj_set(jwk, "kty", v_str("OKP"));
    obj_set(jwk, "crv", v_str("Ed25519"));
    Value xv = obj_get(keyv.u.o, "__ed_x"); if (xv.t == V_STR) obj_set(jwk, "x", v_str(xv.u.s));
    if (is_priv) { Value dv = obj_get(keyv.u.o, "__ed_d"); if (dv.t == V_STR) obj_set(jwk, "d", v_str(dv.u.s)); }
    promise_settle(vm, p, 1, v_obj(jwk)); return 1;
}
static int ed_export_der(VM *vm, Obj *p, Value keyv, char *fmt) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    int is_priv_key; if (!ed_key_info(vm, keyv, &is_priv_key)) return crypto_reject(vm, p, "NotSupportedError", "Unsupported key export algorithm"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (is_priv != is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key type does not match key format"), 1;
    unsigned char der[64]; size_t n = 0;
    if (!is_priv) {
        n = sizeof(ed_spki_prefix) + 32; memcpy(der, ed_spki_prefix, sizeof(ed_spki_prefix));
        Value xv = obj_get(keyv.u.o, "__ed_x"); size_t xn = 0; unsigned char *xb = rsa_b64url_dec(xv.t == V_STR ? xv.u.s : "", &xn);
        if (!xb || xn != 32) { free(xb); return crypto_reject(vm, p, "OperationError", "Invalid Ed25519 key"), 1; }
        memcpy(der + sizeof(ed_spki_prefix), xb, 32); free(xb);
    } else {
        n = sizeof(ed_pkcs8_prefix) + 32; memcpy(der, ed_pkcs8_prefix, sizeof(ed_pkcs8_prefix));
        Value dv = obj_get(keyv.u.o, "__ed_d"); size_t dn = 0; unsigned char *db = rsa_b64url_dec(dv.t == V_STR ? dv.u.s : "", &dn);
        if (!db || dn != 32) { free(db); return crypto_reject(vm, p, "OperationError", "Invalid Ed25519 key"), 1; }
        memcpy(der + sizeof(ed_pkcs8_prefix), db, 32); free(db);
    }
    Value res = ab_from_bytes(vm, (const char *)der, (int)n);
    promise_settle(vm, p, 1, res); return 1;
}
static int ed_export_raw(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    int is_priv;
    if (!crypto_key_valid(keyv) || !ed_key_info(vm, keyv, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (is_priv) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Value res = ab_from_bytes(vm, (const char *)raw, (int)n); free(raw);
    promise_settle(vm, p, 1, res); return 1;
}
static int ed_sign_verify_op(VM *vm, Obj *p, int isverify, int argc, Value *argv, char *alg) {
    free(alg);
    int is_priv; if (!ed_key_info(vm, argv[1], &is_priv)) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], isverify ? "verify" : "sign")) return crypto_reject(vm, p, "InvalidAccessError", isverify ? "Unable to use this key to verify" : "Unable to use this key to sign"), 1;
    if ((!isverify && !is_priv) || (isverify && is_priv)) return crypto_reject(vm, p, "InvalidAccessError", "Key type mismatch"), 1;
    Value datav = isverify ? argv[3] : argv[2];
    size_t mn = 0; unsigned char *msg = crypto_bs_copy(datav, &mn);
    if (!msg) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    EdCtx c; ed_ctx_init(&c);
    unsigned char pub[32]; size_t pn = 0; unsigned char *raw = crypto_key_raw_copy(argv[1], &pn);
    if (!raw || pn != 32) { free(raw); free(msg); return crypto_reject(vm, p, "OperationError", "Invalid Ed25519 public key"), 1; }
    memcpy(pub, raw, 32); free(raw);
    if (!isverify) {
        Value dv = obj_get(argv[1].u.o, "__ed_d"); size_t dn = 0; unsigned char *seed = rsa_b64url_dec(dv.t == V_STR ? dv.u.s : "", &dn);
        if (!seed || dn != 32) { free(seed); free(msg); return crypto_reject(vm, p, "OperationError", "Invalid Ed25519 private key"), 1; }
        unsigned char sig[64]; ed_sign_core(&c, seed, pub, msg, mn, sig); free(seed); free(msg);
        Value res = ab_from_bytes(vm, (const char *)sig, 64);
        promise_settle(vm, p, 1, res); return 1;
    }
    size_t sn = 0; unsigned char *sig = crypto_bs_copy(argv[2], &sn);
    if (!sig) { free(msg); return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1; }
    int ok = sn == 64 && ed_verify_core(&c, pub, msg, mn, sig);
    free(sig); free(msg);
    promise_settle(vm, p, 1, v_bool(ok)); return 1;
}

/* ---------- w229: WebCrypto Ed448 (RFC 8032, pure C + SHAKE256) ---------- */
static void shake256(const unsigned char *in, size_t inlen, unsigned char *out, size_t outlen) {
    static const uint64_t rc[24] = {
        0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808aULL, 0x8000000080008000ULL,
        0x000000000000808bULL, 0x0000000080000001ULL, 0x8000000080008081ULL, 0x8000000000008009ULL,
        0x000000000000008aULL, 0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000aULL,
        0x000000008000808bULL, 0x800000000000008bULL, 0x8000000000008089ULL, 0x8000000000008003ULL,
        0x8000000000008002ULL, 0x8000000000000080ULL, 0x000000000000800aULL, 0x800000008000000aULL,
        0x8000000080008081ULL, 0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL };
    static const int rotc[24] = {1,3,6,10,15,21,28,36,45,55,2,14,27,41,56,8,25,43,62,18,39,61,20,44};
    static const int piln[24] = {10,7,11,17,18,3,5,16,8,21,24,4,15,23,19,13,12,2,20,14,22,9,6,1};
    uint64_t st[25]; memset(st, 0, sizeof(st));
    const size_t rate = 136;
    while (inlen >= rate) {
        for (int i = 0; i < 17; i++) {
            uint64_t v = 0;
            for (int j = 7; j >= 0; j--) v = (v << 8) | in[8 * i + j];
            st[i] ^= v;
        }
        for (int r = 0; r < 24; r++) {
            uint64_t bc[5], t;
            for (int i = 0; i < 5; i++) bc[i] = st[i] ^ st[i + 5] ^ st[i + 10] ^ st[i + 15] ^ st[i + 20];
            for (int i = 0; i < 5; i++) { t = bc[(i + 4) % 5] ^ ((bc[(i + 1) % 5] << 1) | (bc[(i + 1) % 5] >> 63)); for (int j = 0; j < 25; j += 5) st[j + i] ^= t; }
            t = st[1];
            for (int i = 0; i < 24; i++) {
                int j = piln[i]; bc[0] = st[j];
                st[j] = (t << rotc[i]) | (t >> (64 - rotc[i])); t = bc[0];
            }
            for (int j = 0; j < 25; j += 5) { for (int i = 0; i < 5; i++) bc[i] = st[j + i]; for (int i = 0; i < 5; i++) st[j + i] = bc[i] ^ ((~bc[(i + 1) % 5]) & bc[(i + 2) % 5]); }
            st[0] ^= rc[r];
        }
        in += rate; inlen -= rate;
    }
    unsigned char pad[136]; memset(pad, 0, sizeof(pad));
    if (inlen) memcpy(pad, in, inlen);
    pad[inlen] ^= 0x1F; pad[135] ^= 0x80;
    for (int i = 0; i < 17; i++) {
        uint64_t v = 0;
        for (int j = 7; j >= 0; j--) v = (v << 8) | pad[8 * i + j];
        st[i] ^= v;
    }
    for (int r = 0; r < 24; r++) {
        uint64_t bc[5], t;
        for (int i = 0; i < 5; i++) bc[i] = st[i] ^ st[i + 5] ^ st[i + 10] ^ st[i + 15] ^ st[i + 20];
        for (int i = 0; i < 5; i++) { t = bc[(i + 4) % 5] ^ ((bc[(i + 1) % 5] << 1) | (bc[(i + 1) % 5] >> 63)); for (int j = 0; j < 25; j += 5) st[j + i] ^= t; }
        t = st[1];
        for (int i = 0; i < 24; i++) {
            int j = piln[i]; bc[0] = st[j];
            st[j] = (t << rotc[i]) | (t >> (64 - rotc[i])); t = bc[0];
        }
        for (int j = 0; j < 25; j += 5) { for (int i = 0; i < 5; i++) bc[i] = st[j + i]; for (int i = 0; i < 5; i++) st[j + i] = bc[i] ^ ((~bc[(i + 1) % 5]) & bc[(i + 2) % 5]); }
        st[0] ^= rc[r];
    }
    while (outlen > 0) {
        unsigned char blk[136];
        for (int i = 0; i < 17; i++) { uint64_t v = st[i]; for (int j = 0; j < 8; j++) blk[8 * i + j] = (unsigned char)(v >> (8 * j)); }
        size_t take = outlen < rate ? outlen : rate;
        memcpy(out, blk, take); out += take; outlen -= take;
        if (!outlen) break;
        for (int r = 0; r < 24; r++) {
            uint64_t bc[5], t;
            for (int i = 0; i < 5; i++) bc[i] = st[i] ^ st[i + 5] ^ st[i + 10] ^ st[i + 15] ^ st[i + 20];
            for (int i = 0; i < 5; i++) { t = bc[(i + 4) % 5] ^ ((bc[(i + 1) % 5] << 1) | (bc[(i + 1) % 5] >> 63)); for (int j = 0; j < 25; j += 5) st[j + i] ^= t; }
            t = st[1];
            for (int i = 0; i < 24; i++) {
                int j = piln[i]; bc[0] = st[j];
                st[j] = (t << rotc[i]) | (t >> (64 - rotc[i])); t = bc[0];
            }
            for (int j = 0; j < 25; j += 5) { for (int i = 0; i < 5; i++) bc[i] = st[j + i]; for (int i = 0; i < 5; i++) st[j + i] = bc[i] ^ ((~bc[(i + 1) % 5]) & bc[(i + 2) % 5]); }
            st[0] ^= rc[r];
        }
    }
}
typedef struct {
    RBig p, d, L, bx, by;
    RBig pm2, pp14, one;
    uint32_t inv, linv;
    RBig r2, rmont, lr2, lmont;
    RBig dm, d2m, bxm, bym;
} Ed448Ctx;
typedef struct { RBig X, Y, Z, T; } Ed448Point;

static void ed448_fmul(Ed448Ctx *c, const RBig *a, const RBig *b, RBig *out) { rb_mont_mul(a, b, &c->p, c->inv, out); }
static void ed448_fadd(Ed448Ctx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a; rb_add(&t, b); if (rb_cmp(&t, &c->p) >= 0) rb_sub(&t, &c->p); *out = t;
}
static void ed448_fsub(Ed448Ctx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a;
    if (rb_cmp(&t, b) >= 0) rb_sub(&t, b);
    else { rb_add(&t, &c->p); rb_sub(&t, b); }
    *out = t;
}
static void ed448_fneg(Ed448Ctx *c, const RBig *a, RBig *out) {
    if (a->n == 0) rb_zero(out);
    else { RBig t = c->p; rb_sub(&t, a); *out = t; }
}
static void ed448_to_mont(Ed448Ctx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->r2, &c->p, c->inv, out); }
static void ed448_from_mont(Ed448Ctx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->one, &c->p, c->inv, out); }
static void ed448_fpow(Ed448Ctx *c, const RBig *base, const RBig *exp, RBig *out) {
    RBig acc = c->rmont, b = *base;
    int bl = rb_bitlen(exp);
    for (int i = bl - 1; i >= 0; i--) {
        ed448_fmul(c, &acc, &acc, &acc);
        if (rb_getbit(exp, i)) ed448_fmul(c, &acc, &b, &acc);
    }
    *out = acc;
}
static void ed448_finv(Ed448Ctx *c, const RBig *a, RBig *out) { ed448_fpow(c, a, &c->pm2, out); }
static void ed448_smul(Ed448Ctx *c, const RBig *a, const RBig *b, RBig *out) { rb_mont_mul(a, b, &c->L, c->linv, out); }
static void ed448_stom(Ed448Ctx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->lr2, &c->L, c->linv, out); }
static void ed448_sfrom(Ed448Ctx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->one, &c->L, c->linv, out); }
static void ed448_sadd(Ed448Ctx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a; rb_add(&t, b); if (rb_cmp(&t, &c->L) >= 0) rb_sub(&t, &c->L); *out = t;
}
static void ed448_ctx_init(Ed448Ctx *c) {
    memset(c, 0, sizeof(*c));
    rb_from_hex(&c->p, "fffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
    rb_from_hex(&c->L, "3fffffffffffffffffffffffffffffffffffffffffffffffffffffff7cca23e9c44edb49aed63690216cc2728dc58f552378c292ab5844f3");
    rb_from_hex(&c->bx, "4f1970c66bed0ded221d15a622bf36da9e146570470f1767ea6de324a3d3a46412ae1af72ab66511433b80e18b00938e2626a82bc70cc05e");
    rb_from_hex(&c->by, "693f46716eb6bc248876203756c9c7624bea73736ca3984087789c1e05a0c2d73ad3ff1ce67c39c4fdbd132c4ed7c8ad9808795bf230fa14");
    { RBig n; rb_from_u32(&n, 39081); c->d = c->p; rb_sub(&c->d, &n); }
    c->pm2 = c->p; rb_sub_small(&c->pm2, 2);
    c->pp14 = c->p; rb_add_small(&c->pp14, 1); rb_div_small(&c->pp14, 4);
    rb_from_u32(&c->one, 1);
    c->inv = ec_mont_inv32(c->p.d[0]); c->linv = ec_mont_inv32(c->L.d[0]);
    rb_pow2mod(&c->rmont, 32 * c->p.n, &c->p); rb_pow2mod(&c->r2, 64 * c->p.n, &c->p);
    rb_pow2mod(&c->lmont, 32 * c->L.n, &c->L); rb_pow2mod(&c->lr2, 64 * c->L.n, &c->L);
    ed448_to_mont(c, &c->d, &c->dm);
    ed448_fadd(c, &c->dm, &c->dm, &c->d2m);
    ed448_to_mont(c, &c->bx, &c->bxm);
    ed448_to_mont(c, &c->by, &c->bym);
}
static void ed448_identity(Ed448Ctx *c, Ed448Point *P) {
    rb_zero(&P->X); P->Y = c->rmont; P->Z = c->rmont; rb_zero(&P->T);
}
static void ed448_basepoint(Ed448Ctx *c, Ed448Point *P) {
    P->X = c->bxm; P->Y = c->bym; P->Z = c->rmont; ed448_fmul(c, &c->bxm, &c->bym, &P->T);
}
static void ed448_padd(Ed448Ctx *c, const Ed448Point *P, const Ed448Point *Q, Ed448Point *out) {
    RBig t1, t2, A, B, C, D, E, F, G, H, X3, Y3, Z3, T3;
    ed448_fmul(c, &P->X, &Q->X, &A);
    ed448_fmul(c, &P->Y, &Q->Y, &B);
    ed448_fmul(c, &P->T, &Q->T, &t1); ed448_fmul(c, &t1, &c->dm, &C);
    ed448_fmul(c, &P->Z, &Q->Z, &D);
    ed448_fadd(c, &P->X, &P->Y, &t1); ed448_fadd(c, &Q->X, &Q->Y, &t2); ed448_fmul(c, &t1, &t2, &E);
    ed448_fsub(c, &E, &A, &E); ed448_fsub(c, &E, &B, &E);
    ed448_fsub(c, &D, &C, &F); ed448_fadd(c, &D, &C, &G); ed448_fsub(c, &B, &A, &H);
    ed448_fmul(c, &E, &F, &X3); ed448_fmul(c, &G, &H, &Y3); ed448_fmul(c, &E, &H, &T3); ed448_fmul(c, &F, &G, &Z3);
    out->X = X3; out->Y = Y3; out->Z = Z3; out->T = T3;
}
static void ed448_pmul(Ed448Ctx *c, const Ed448Point *P, const RBig *k, Ed448Point *out) {
    Ed448Point R, T; ed448_identity(c, &R);
    int bl = rb_bitlen(k);
    for (int i = bl - 1; i >= 0; i--) {
        ed448_padd(c, &R, &R, &T); R = T;
        if (rb_getbit(k, i)) { ed448_padd(c, &R, P, &T); R = T; }
    }
    *out = R;
}
static int ed448_encode(Ed448Ctx *c, const Ed448Point *P, unsigned char out[57]) {
    RBig zi, xm, ym, xs, ys;
    ed448_finv(c, &P->Z, &zi);
    ed448_fmul(c, &P->X, &zi, &xm); ed448_fmul(c, &P->Y, &zi, &ym);
    ed448_from_mont(c, &xm, &xs); ed448_from_mont(c, &ym, &ys);
    if (rb_cmp(&ys, &c->p) >= 0) return 0;
    rb_to_le(&ys, out, 57);
    out[56] = (unsigned char)((xs.d[0] & 1u) ? 0x80 : 0);
    return 1;
}
static void ed448_reduce_le(Ed448Ctx *c, const unsigned char *bytes, size_t len, RBig *out) {
    RBig r; rb_zero(&r);
    for (size_t i = len; i > 0; i--) {
        unsigned char b = bytes[i - 1];
        for (int j = 7; j >= 0; j--) {
            rb_shl1(&r);
            if ((b >> j) & 1u) rb_add_small(&r, 1);
            if (rb_cmp(&r, &c->L) >= 0) rb_sub(&r, &c->L);
        }
    }
    *out = r;
}
static int ed448_decode(Ed448Ctx *c, const unsigned char in[57], Ed448Point *P) {
    unsigned char buf[57]; memcpy(buf, in, 57);
    int sign = (buf[56] >> 7) & 1; buf[56] &= 0x7f;
    if (buf[56] != 0) return 0;
    RBig y; rb_from_le(&y, buf, 57);
    if (rb_cmp(&y, &c->p) >= 0) return 0;
    RBig yM, y2M, uM, vM, t, invv, wM, sqrtM, xs;
    ed448_to_mont(c, &y, &yM);
    ed448_fmul(c, &yM, &yM, &y2M);
    ed448_fsub(c, &c->rmont, &y2M, &uM);
    ed448_fmul(c, &c->dm, &y2M, &t);
    ed448_fsub(c, &c->rmont, &t, &vM);
    ed448_finv(c, &vM, &invv);
    ed448_fmul(c, &uM, &invv, &wM);
    ed448_fpow(c, &wM, &c->pp14, &sqrtM);
    ed448_fmul(c, &sqrtM, &sqrtM, &t);
    if (!rb_eq(&t, &wM)) return 0;
    ed448_from_mont(c, &sqrtM, &xs);
    if (xs.n == 0 && sign) return 0;
    if ((int)(xs.d[0] & 1u) != sign) ed448_fneg(c, &sqrtM, &sqrtM);
    P->X = sqrtM; P->Y = yM; P->Z = c->rmont; ed448_fmul(c, &sqrtM, &yM, &P->T);
    return 1;
}
static const unsigned char ed448_dom[10] = { 'S','i','g','E','d','4','4','8',0,0 };
static void ed448_expand_seed(Ed448Ctx *c, const unsigned char seed[57], RBig *a_reduced, unsigned char prefix[57], unsigned char pub[57]) {
    unsigned char h[114];
    shake256(seed, 57, h, 114);
    h[0] &= 252; h[55] |= 128; h[56] = 0;
    ed448_reduce_le(c, h, 57, a_reduced);
    memcpy(prefix, h + 57, 57);
    Ed448Point B, A; ed448_basepoint(c, &B); ed448_pmul(c, &B, a_reduced, &A); ed448_encode(c, &A, pub);
}
static void ed448_sign_core(Ed448Ctx *c, const unsigned char seed[57], const unsigned char pub[57], const unsigned char *msg, size_t mlen, unsigned char sig[114]) {
    RBig a, r, k, kM, aM, t, ka, S;
    unsigned char prefix[57], pub2[57], h1[114], h2[114], Rbytes[57];
    ed448_expand_seed(c, seed, &a, prefix, pub2);
    unsigned char *buf = (unsigned char *)malloc(10 + 57 + 57 + mlen + 1);
    memcpy(buf, ed448_dom, 10); memcpy(buf + 10, prefix, 57); if (mlen) memcpy(buf + 67, msg, mlen);
    shake256(buf, 67 + mlen, h1, 114);
    ed448_reduce_le(c, h1, 114, &r);
    Ed448Point B, R; ed448_basepoint(c, &B); ed448_pmul(c, &B, &r, &R); ed448_encode(c, &R, Rbytes);
    memcpy(buf, ed448_dom, 10); memcpy(buf + 10, Rbytes, 57); memcpy(buf + 67, pub, 57); if (mlen) memcpy(buf + 124, msg, mlen);
    shake256(buf, 124 + mlen, h2, 114); free(buf);
    ed448_reduce_le(c, h2, 114, &k);
    ed448_stom(c, &k, &kM); ed448_stom(c, &a, &aM); ed448_smul(c, &kM, &aM, &t); ed448_sfrom(c, &t, &ka);
    ed448_sadd(c, &r, &ka, &S);
    memcpy(sig, Rbytes, 57); rb_to_le(&S, sig + 57, 57);
}
static int ed448_verify_core(Ed448Ctx *c, const unsigned char pub[57], const unsigned char *msg, size_t mlen, const unsigned char sig[114]) {
    Ed448Point A, R, B, SA, kA, rhs;
    if (!ed448_decode(c, pub, &A)) return 0;
    if (!ed448_decode(c, sig, &R)) return 0;
    RBig S; rb_from_le(&S, sig + 57, 57);
    if (rb_cmp(&S, &c->L) >= 0) return 0;
    unsigned char *buf = (unsigned char *)malloc(10 + 57 + 57 + mlen + 1);
    memcpy(buf, ed448_dom, 10); memcpy(buf + 10, sig, 57); memcpy(buf + 67, pub, 57); if (mlen) memcpy(buf + 124, msg, mlen);
    unsigned char h[114]; shake256(buf, 124 + mlen, h, 114); free(buf);
    RBig k; ed448_reduce_le(c, h, 114, &k);
    ed448_basepoint(c, &B);
    ed448_pmul(c, &B, &S, &SA);
    ed448_pmul(c, &A, &k, &kA);
    ed448_padd(c, &R, &kA, &rhs);
    unsigned char e1[57], e2[57];
    ed448_encode(c, &SA, e1); ed448_encode(c, &rhs, e2);
    return memcmp(e1, e2, 57) == 0;
}
static int ed448_key_info(VM *vm, Value key, int *is_priv) {
    if (!crypto_key_valid(key)) return 0;
    Value av = get_property(vm, key, "algorithm");
    if (av.t != V_OBJ) return 0;
    char *nm = value_to_cstring(vm, get_property(vm, av, "name"));
    if (!nm) return 0;
    ec_upper(nm); int ok = !strcmp(nm, "ED448"); free(nm);
    if (!ok) return 0;
    char *tp = value_to_cstring(vm, obj_get(key.u.o, "type"));
    *is_priv = tp && !strcmp(tp, "private");
    free(tp);
    return 1;
}
static Obj *ed448_make_key(VM *vm, int is_priv, int extractable, Value usages, const unsigned char *seed, const unsigned char *pub) {
    Obj *k = crypto_new_key(vm, is_priv ? "private" : "public", "Ed448", -1, -1, pub, 57, extractable, usages);
    char *xs = rsa_b64url_enc(pub, 57); obj_set(k, "__ed448_x", v_str(xs)); free(xs);
    if (seed) { char *ds = rsa_b64url_enc(seed, 57); obj_set(k, "__ed448_d", v_str(ds)); free(ds); }
    return k;
}
static int ed448_parse_usages(VM *vm, Value uv, int is_priv, int is_gen, Value *out, const char **ename, const char **emsg) {
    if (uv.t != V_OBJ || !uv.u.o || uv.u.o->type != OBJ_ARRAY) {
        *ename = "TypeError"; *emsg = "Usages must be a sequence of key usages"; return 0;
    }
    Obj *a = obj_new(OBJ_ARRAY);
    for (int i = 0; i < uv.u.o->len; i++) {
        char *u = value_to_cstring(vm, uv.u.o->items[i]);
        if (vm_stopped(vm)) { free(u); *ename = "TypeError"; *emsg = "Invalid key usage value"; return 0; }
        if (!u) continue;
        if (strcmp(u, "sign") && strcmp(u, "verify")) {
            free(u); *ename = "SyntaxError"; *emsg = "Unsupported key usage for Ed448 key"; return 0;
        }
        int ok = is_priv ? !strcmp(u, "sign") : !strcmp(u, "verify");
        if (!ok) { free(u); *ename = "SyntaxError"; *emsg = "Unsupported key usage for Ed448 key"; return 0; }
        int dup = 0;
        for (int j = 0; j < a->len; j++) if (a->items[j].t == V_STR && !strcmp(a->items[j].u.s, u)) { dup = 1; break; }
        if (!dup) array_push_raw(a, v_str(u));
        free(u);
    }
    if (a->len == 0 && is_priv) {
        *ename = "SyntaxError";
        *emsg = is_gen ? "Usages cannot be empty when creating a key." : "Usages cannot be empty when importing a private key.";
        return 0;
    }
    *out = v_obj(a); return 1;
}
static int okp_verify_usages(VM *vm, Value uv, const char *label, Value *out, const char **ename, const char **emsg) {
    if (uv.t != V_OBJ || !uv.u.o || uv.u.o->type != OBJ_ARRAY) {
        *ename = "TypeError"; *emsg = "Usages must be a sequence of key usages"; return 0;
    }
    Obj *a = obj_new(OBJ_ARRAY); int have = 0;
    for (int i = 0; i < uv.u.o->len; i++) {
        char *u = value_to_cstring(vm, uv.u.o->items[i]);
        if (vm_stopped(vm)) { free(u); *ename = "TypeError"; *emsg = "Invalid key usage value"; return 0; }
        if (!u) continue;
        if (strcmp(u, "verify")) {
            free(u); *ename = "SyntaxError";
            static char buf[128]; snprintf(buf, sizeof(buf), "Unsupported key usage for %s key", label);
            *emsg = buf; return 0;
        }
        if (!have) { array_push_raw(a, v_str("verify")); have = 1; }
        free(u);
    }
    *out = v_obj(a); return 1;
}
static int ed448_generate_key(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    free(alg);
    static const char *const ed_use[] = {"sign", "verify", NULL};
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages(vm, argv[2], ed_use, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Value priv_use = ec_usages_filter(vm, usages, "sign", NULL);
    Value pub_use = ec_usages_filter(vm, usages, "verify", NULL);
    if (priv_use.t == V_OBJ && priv_use.u.o->len == 0) return crypto_reject(vm, p, "SyntaxError", "Usages cannot be empty when creating a key."), 1;
    Ed448Ctx c; ed448_ctx_init(&c);
    unsigned char seed[57], prefix[57], pub[57]; RBig a;
    crypto_random_bytes(seed, 57);
    ed448_expand_seed(&c, seed, &a, prefix, pub);
    int ext = value_to_bool(argv[1]);
    Obj *pubk = ed448_make_key(vm, 0, 1, pub_use, NULL, pub);
    Obj *privk = ed448_make_key(vm, 1, ext, priv_use, seed, pub);
    Obj *pair = obj_new(OBJ_OBJECT);
    obj_set(pair, "publicKey", v_obj(pubk)); obj_set(pair, "privateKey", v_obj(privk));
    promise_settle(vm, p, 1, v_obj(pair)); return 1;
}
static int ed448_b64_exact(Obj *o, const char *name, unsigned char out[57]) {
    Value v = obj_get(o, name); if (v.t != V_STR || !v.u.s) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(v.u.s, &n);
    if (!b || n != 57) { free(b); return 0; }
    memcpy(out, b, 57); free(b); return 1;
}
static int ed448_jwk_meta_ok(VM *vm, Obj *jwk, int extractable, Value usages) {
    Value extv = get_property(vm, v_obj(jwk), "ext");
    if (extv.t != V_UNDEF && extv.t != V_NULL && !value_to_bool(extv) && extractable) return 0;
    Value kov = get_property(vm, v_obj(jwk), "key_ops");
    if (kov.t != V_UNDEF && kov.t != V_NULL) {
        if (kov.t != V_OBJ || !kov.u.o || kov.u.o->type != OBJ_ARRAY) return -1;
        if (usages.t == V_OBJ && usages.u.o && usages.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < usages.u.o->len; i++) {
                char *u = value_to_cstring(vm, usages.u.o->items[i]); if (!u) return 0;
                int found = 0;
                for (int j = 0; j < kov.u.o->len; j++) {
                    char *v = value_to_cstring(vm, kov.u.o->items[j]);
                    if (v && !strcmp(u, v)) found = 1;
                    free(v);
                }
                free(u);
                if (!found) return 0;
            }
        }
    }
    return 1;
}
static int ed448_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    if (argv[1].t != V_OBJ || !argv[1].u.o) return crypto_reject(vm, p, "TypeError", "JWK keyData must be an object"), 1;
    Obj *jwk = argv[1].u.o;
    char *kty = rsa_prop_str(vm, jwk, "kty");
    if (!kty || strcmp(kty, "OKP")) { free(kty); return crypto_reject(vm, p, "DataError", "Invalid JWK \"kty\" Parameter"), 1; }
    free(kty);
    char *crv = rsa_prop_str(vm, jwk, "crv");
    if (!crv || strcmp(crv, "Ed448")) { free(crv); return crypto_reject(vm, p, "DataError", "JWK \"crv\" Parameter and algorithm name mismatch"), 1; }
    free(crv);
    { Value av_ = get_property(vm, v_obj(jwk), "alg");
      if (av_.t != V_UNDEF && av_.t != V_NULL && (av_.t != V_STR || (strcmp(av_.u.s, "Ed448") && strcmp(av_.u.s, "EdDSA"))))
          return crypto_reject(vm, p, "DataError", "JWK \"alg\" does not match the requested algorithm"), 1;
      Value uv_ = get_property(vm, v_obj(jwk), "use");
      if (uv_.t != V_UNDEF && uv_.t != V_NULL && (uv_.t != V_STR || strcmp(uv_.u.s, "sig")))
          return crypto_reject(vm, p, "DataError", "Invalid JWK \"use\" Parameter"), 1;
    }
    unsigned char pub[57], seed[57]; int has_d = obj_get(jwk, "d").t != V_UNDEF;
    if (!ed448_b64_exact(jwk, "x", pub)) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    Ed448Ctx c; ed448_ctx_init(&c);
    if (has_d) {
        if (!ed448_b64_exact(jwk, "d", seed)) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
        unsigned char prefix[57], pub2[57]; RBig a;
        ed448_expand_seed(&c, seed, &a, prefix, pub2);
        if (memcmp(pub2, pub, 57) != 0) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    }
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!ed448_parse_usages(vm, argv[4], has_d, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    int ext = value_to_bool(argv[3]);
    { Value extv_ = get_property(vm, v_obj(jwk), "ext");
      if (extv_.t != V_UNDEF && extv_.t != V_NULL && !value_to_bool(extv_) && ext)
          return crypto_reject(vm, p, "DataError", "JWK \"ext\" Parameter and extractable mismatch"), 1;
      int mo_ = ed448_jwk_meta_ok(vm, jwk, ext, usages);
      if (mo_ < 0) return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
      if (mo_ == 0) return crypto_reject(vm, p, "DataError", "Key operations and usage mismatch"), 1;
    }
    Obj *k = ed448_make_key(vm, has_d, ext, usages, has_d ? seed : NULL, pub);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static const unsigned char ed448_spki_prefix[] = {0x30,0x43,0x30,0x05,0x06,0x03,0x2b,0x65,0x71,0x03,0x3a,0x00};
static const unsigned char ed448_pkcs8_prefix[] = {0x30,0x47,0x02,0x01,0x00,0x30,0x05,0x06,0x03,0x2b,0x65,0x71,0x04,0x3b,0x04,0x39};
static int ed448_import_der(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt); free(alg);
    size_t dn = 0; unsigned char *der = crypto_bs_copy(argv[1], &dn);
    if (!der) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    Ed448Ctx c; ed448_ctx_init(&c);
    unsigned char pub[57], seed[57];
    if (!is_priv) {
        if (dn != sizeof(ed448_spki_prefix) + 57 || memcmp(der, ed448_spki_prefix, sizeof(ed448_spki_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
        memcpy(pub, der + sizeof(ed448_spki_prefix), 57);
    } else {
        if (dn != sizeof(ed448_pkcs8_prefix) + 57 || memcmp(der, ed448_pkcs8_prefix, sizeof(ed448_pkcs8_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
        memcpy(seed, der + sizeof(ed448_pkcs8_prefix), 57);
        unsigned char prefix[57]; RBig a; ed448_expand_seed(&c, seed, &a, prefix, pub);
    }
    free(der);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!ed448_parse_usages(vm, argv[4], is_priv, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = ed448_make_key(vm, is_priv, value_to_bool(argv[3]), usages, is_priv ? seed : NULL, pub);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int ed448_import_raw(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    size_t dn = 0; unsigned char *raw = crypto_bs_copy(argv[1], &dn);
    if (!raw) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    if (dn != 57) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
    unsigned char pub[57]; memcpy(pub, raw, 57); free(raw);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!ed448_parse_usages(vm, argv[4], 0, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = ed448_make_key(vm, 0, value_to_bool(argv[3]), usages, NULL, pub);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int ed448_import_any(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    if (!strcmp(fmt, "jwk")) return ed448_import_jwk(vm, p, argc, argv, fmt, alg);
    if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8")) return ed448_import_der(vm, p, argc, argv, fmt, alg);
    return ed448_import_raw(vm, p, argc, argv, fmt, alg);
}
static int ed448_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    int is_priv; if (!ed448_key_info(vm, keyv, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "alg", v_str("Ed448"));
    obj_set(jwk, "kty", v_str("OKP"));
    obj_set(jwk, "crv", v_str("Ed448"));
    Value xv = obj_get(keyv.u.o, "__ed448_x"); if (xv.t == V_STR) obj_set(jwk, "x", v_str(xv.u.s));
    if (is_priv) { Value dv = obj_get(keyv.u.o, "__ed448_d"); if (dv.t == V_STR) obj_set(jwk, "d", v_str(dv.u.s)); }
    promise_settle(vm, p, 1, v_obj(jwk)); return 1;
}
static int ed448_export_der(VM *vm, Obj *p, Value keyv, char *fmt) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    int is_priv_key; if (!ed448_key_info(vm, keyv, &is_priv_key)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (!is_priv && is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    if (is_priv && !is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a private key"), 1;
    unsigned char der[80]; size_t n = 0;
    if (!is_priv) {
        n = sizeof(ed448_spki_prefix) + 57; memcpy(der, ed448_spki_prefix, sizeof(ed448_spki_prefix));
        Value xv = obj_get(keyv.u.o, "__ed448_x"); size_t xn = 0; unsigned char *xb = rsa_b64url_dec(xv.t == V_STR ? xv.u.s : "", &xn);
        if (!xb || xn != 57) { free(xb); return crypto_reject(vm, p, "OperationError", "Invalid Ed448 key"), 1; }
        memcpy(der + sizeof(ed448_spki_prefix), xb, 57); free(xb);
    } else {
        n = sizeof(ed448_pkcs8_prefix) + 57; memcpy(der, ed448_pkcs8_prefix, sizeof(ed448_pkcs8_prefix));
        Value dv = obj_get(keyv.u.o, "__ed448_d"); size_t dn = 0; unsigned char *db = rsa_b64url_dec(dv.t == V_STR ? dv.u.s : "", &dn);
        if (!db || dn != 57) { free(db); return crypto_reject(vm, p, "OperationError", "Invalid Ed448 key"), 1; }
        memcpy(der + sizeof(ed448_pkcs8_prefix), db, 57); free(db);
    }
    Value res = ab_from_bytes(vm, (const char *)der, (int)n);
    promise_settle(vm, p, 1, res); return 1;
}
static int ed448_export_raw(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    int is_priv;
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!ed448_key_info(vm, keyv, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (is_priv) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Value res = ab_from_bytes(vm, (const char *)raw, (int)n); free(raw);
    promise_settle(vm, p, 1, res); return 1;
}
static int ed448_sign_verify_op(VM *vm, Obj *p, int isverify, int argc, Value *argv, char *alg) {
    free(alg);
    int is_priv; if (!ed448_key_info(vm, argv[1], &is_priv)) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], isverify ? "verify" : "sign")) return crypto_reject(vm, p, "InvalidAccessError", isverify ? "Unable to use this key to verify" : "Unable to use this key to sign"), 1;
    if ((!isverify && !is_priv) || (isverify && is_priv)) return crypto_reject(vm, p, "InvalidAccessError", "Key type mismatch"), 1;
    Value datav = isverify ? argv[3] : argv[2];
    size_t mn = 0; unsigned char *msg = crypto_bs_copy(datav, &mn);
    if (!msg) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    Ed448Ctx c; ed448_ctx_init(&c);
    unsigned char pub[57]; size_t pn = 0; unsigned char *raw = crypto_key_raw_copy(argv[1], &pn);
    if (!raw || pn != 57) { free(raw); free(msg); return crypto_reject(vm, p, "OperationError", "Invalid Ed448 public key"), 1; }
    memcpy(pub, raw, 57); free(raw);
    if (!isverify) {
        Value dv = obj_get(argv[1].u.o, "__ed448_d"); size_t dn = 0; unsigned char *seed = rsa_b64url_dec(dv.t == V_STR ? dv.u.s : "", &dn);
        if (!seed || dn != 57) { free(seed); free(msg); return crypto_reject(vm, p, "OperationError", "Invalid Ed448 private key"), 1; }
        unsigned char sig[114]; ed448_sign_core(&c, seed, pub, msg, mn, sig); free(seed); free(msg);
        Value res = ab_from_bytes(vm, (const char *)sig, 114);
        promise_settle(vm, p, 1, res); return 1;
    }
    size_t sn = 0; unsigned char *sig = crypto_bs_copy(argv[2], &sn);
    if (!sig) { free(msg); return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1; }
    int ok = sn == 114 && ed448_verify_core(&c, pub, msg, mn, sig);
    free(sig); free(msg);
    promise_settle(vm, p, 1, v_bool(ok)); return 1;
}

/* ---------- w226: WebCrypto X25519 (Montgomery Curve25519, RFC 7748, pure C) ---------- */
typedef struct {
    RBig p, pm2, a24m, r2, rmont, one;
    uint32_t inv;
} XCtx;

static void xw_fmul(XCtx *c, const RBig *a, const RBig *b, RBig *out) { rb_mont_mul(a, b, &c->p, c->inv, out); }
static void xw_fadd(XCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a; rb_add(&t, b); if (rb_cmp(&t, &c->p) >= 0) rb_sub(&t, &c->p); *out = t;
}
static void xw_fsub(XCtx *c, const RBig *a, const RBig *b, RBig *out) {
    RBig t = *a;
    if (rb_cmp(&t, b) >= 0) rb_sub(&t, b);
    else { rb_add(&t, &c->p); rb_sub(&t, b); }
    *out = t;
}
static void xw_to_mont(XCtx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->r2, &c->p, c->inv, out); }
static void xw_from_mont(XCtx *c, const RBig *a, RBig *out) { rb_mont_mul(a, &c->one, &c->p, c->inv, out); }
static void xw_fpow(XCtx *c, const RBig *base, const RBig *exp, RBig *out) {
    RBig acc = c->rmont, b = *base;
    int bl = rb_bitlen(exp);
    for (int i = bl - 1; i >= 0; i--) {
        xw_fmul(c, &acc, &acc, &acc);
        if (rb_getbit(exp, i)) xw_fmul(c, &acc, &b, &acc);
    }
    *out = acc;
}
static void xw_ctx_init(XCtx *c) {
    memset(c, 0, sizeof(*c));
    rb_from_hex(&c->p, "7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffed");
    c->pm2 = c->p; rb_sub_small(&c->pm2, 2);
    rb_from_u32(&c->one, 1);
    c->inv = ec_mont_inv32(c->p.d[0]);
    rb_pow2mod(&c->rmont, 32 * c->p.n, &c->p);
    rb_pow2mod(&c->r2, 64 * c->p.n, &c->p);
    RBig a24; rb_from_u32(&a24, 121665);
    xw_to_mont(c, &a24, &c->a24m);
}
static void xw_cswap(RBig *a, RBig *b, int swap) {
    if (swap) { RBig t = *a; *a = *b; *b = t; }
}
static int xw_scalar_mult(XCtx *c, unsigned char out[32], const unsigned char scalar[32], const unsigned char point[32]) {
    unsigned char kb[32], ub[32];
    memcpy(kb, scalar, 32); kb[0] &= 248; kb[31] &= 127; kb[31] |= 64;
    RBig k; rb_from_le(&k, kb, 32);
    memcpy(ub, point, 32); ub[31] &= 127;
    RBig u; rb_from_le(&u, ub, 32);
    while (rb_cmp(&u, &c->p) >= 0) rb_sub(&u, &c->p);
    RBig x1, x2, z2, x3, z3;
    xw_to_mont(c, &u, &x1);
    x2 = c->rmont; rb_zero(&z2); x3 = x1; z3 = c->rmont;
    int swap = 0;
    for (int t = 254; t >= 0; t--) {
        int kt = rb_getbit(&k, t);
        swap ^= kt;
        xw_cswap(&x2, &x3, swap); xw_cswap(&z2, &z3, swap);
        swap = kt;
        RBig A, AA, B, BB, E, C, D, DA, CB, t1, t2;
        xw_fadd(c, &x2, &z2, &A);
        xw_fmul(c, &A, &A, &AA);
        xw_fsub(c, &x2, &z2, &B);
        xw_fmul(c, &B, &B, &BB);
        xw_fsub(c, &AA, &BB, &E);
        xw_fadd(c, &x3, &z3, &C);
        xw_fsub(c, &x3, &z3, &D);
        xw_fmul(c, &D, &A, &DA);
        xw_fmul(c, &C, &B, &CB);
        xw_fadd(c, &DA, &CB, &t1);
        xw_fmul(c, &t1, &t1, &x3);
        xw_fsub(c, &DA, &CB, &t2);
        xw_fmul(c, &t2, &t2, &t1);
        xw_fmul(c, &x1, &t1, &z3);
        xw_fmul(c, &AA, &BB, &t1);
        x2 = t1;
        xw_fmul(c, &c->a24m, &E, &t1);
        xw_fadd(c, &AA, &t1, &t2);
        xw_fmul(c, &E, &t2, &z2);
    }
    xw_cswap(&x2, &x3, swap); xw_cswap(&z2, &z3, swap);
    RBig zi, resM, res;
    xw_fpow(c, &z2, &c->pm2, &zi);
    xw_fmul(c, &x2, &zi, &resM);
    xw_from_mont(c, &resM, &res);
    rb_to_le(&res, out, 32);
    int nz = 0; for (int i = 0; i < 32; i++) nz |= out[i];
    return nz != 0;
}
static int xw_public_from_priv(XCtx *c, const unsigned char d[32], unsigned char pub[32]) {
    static const unsigned char base[32] = { 9 };
    return xw_scalar_mult(c, pub, d, base);
}
static int xw_parse_usages(VM *vm, Value uv, int is_priv, int is_gen, Value *out, const char **ename, const char **emsg) {
    if (uv.t != V_OBJ || !uv.u.o || uv.u.o->type != OBJ_ARRAY) {
        *ename = "TypeError"; *emsg = "Usages must be a sequence of key usages"; return 0;
    }
    int have_db = 0, have_dk = 0;
    for (int i = 0; i < uv.u.o->len; i++) {
        char *u = value_to_cstring(vm, uv.u.o->items[i]);
        if (vm_stopped(vm)) { free(u); *ename = "TypeError"; *emsg = "Invalid key usage value"; return 0; }
        if (!u) continue;
        if (!strcmp(u, "deriveBits")) have_db = 1;
        else if (!strcmp(u, "deriveKey")) have_dk = 1;
        else { free(u); *ename = "SyntaxError"; *emsg = "Unsupported key usage for X25519 key"; return 0; }
        free(u);
    }
    if (!is_priv) {
        if (have_db || have_dk) { *ename = "SyntaxError"; *emsg = "Unsupported key usage for X25519 key"; return 0; }
        *out = v_obj(obj_new(OBJ_ARRAY)); return 1;
    }
    if (!have_db && !have_dk) {
        *ename = "SyntaxError";
        *emsg = is_gen ? "Usages cannot be empty when creating a key." : "Usages cannot be empty when importing a private key.";
        return 0;
    }
    Obj *a = obj_new(OBJ_ARRAY);
    if (have_dk) array_push_raw(a, v_str("deriveKey"));
    if (have_db) array_push_raw(a, v_str("deriveBits"));
    *out = v_obj(a); return 1;
}
static int x25519_key_info(VM *vm, Value key, int *is_priv) {
    if (!crypto_key_valid(key)) return 0;
    Value av = get_property(vm, key, "algorithm");
    if (av.t != V_OBJ) return 0;
    char *nm = value_to_cstring(vm, get_property(vm, av, "name"));
    if (!nm) return 0;
    ec_upper(nm); int ok = !strcmp(nm, "X25519"); free(nm);
    if (!ok) return 0;
    char *tp = value_to_cstring(vm, obj_get(key.u.o, "type"));
    *is_priv = tp && !strcmp(tp, "private");
    free(tp);
    return 1;
}
static int x25519_hidden32(Obj *key, const char *name, unsigned char out[32]) {
    Value v = obj_get(key, name);
    if (v.t != V_STR || !v.u.s) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(v.u.s, &n);
    if (!b || n != 32) { free(b); return 0; }
    memcpy(out, b, 32); free(b); return 1;
}
static Obj *x25519_make_key(VM *vm, int is_priv, int extractable, Value usages, const unsigned char xb[32], const unsigned char db[32]) {
    Obj *k = crypto_new_key(vm, is_priv ? "private" : "public", "X25519", -1, -1, xb, 32, extractable, usages);
    char *xs = rsa_b64url_enc(xb, 32); obj_set(k, "__x", v_str(xs)); free(xs);
    if (db) { char *ds = rsa_b64url_enc(db, 32); obj_set(k, "__d", v_str(ds)); free(ds); }
    return k;
}
static int x25519_generate_key(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    free(alg);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!xw_parse_usages(vm, argv[2], 1, 1, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    unsigned char seed[32], pub[32];
    crypto_random_bytes(seed, 32);
    XCtx c; xw_ctx_init(&c);
    xw_public_from_priv(&c, seed, pub);
    int ext = value_to_bool(argv[1]);
    Obj *pubk = x25519_make_key(vm, 0, 1, v_obj(obj_new(OBJ_ARRAY)), pub, NULL);
    Obj *privk = x25519_make_key(vm, 1, ext, usages, pub, seed);
    Obj *pair = obj_new(OBJ_OBJECT);
    obj_set(pair, "publicKey", v_obj(pubk)); obj_set(pair, "privateKey", v_obj(privk));
    promise_settle(vm, p, 1, v_obj(pair)); return 1;
}
static int x25519_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    if (argv[1].t != V_OBJ || !argv[1].u.o) return crypto_reject(vm, p, "TypeError", "JWK keyData must be an object"), 1;
    Obj *jwk = argv[1].u.o;
    char *kty = rsa_prop_str(vm, jwk, "kty");
    if (!kty || strcmp(kty, "OKP")) { free(kty); return crypto_reject(vm, p, "DataError", "Invalid JWK \"kty\" Parameter"), 1; }
    free(kty);
    char *crv = rsa_prop_str(vm, jwk, "crv");
    if (!crv || strcmp(crv, "X25519")) { free(crv); return crypto_reject(vm, p, "DataError", "JWK \"crv\" Parameter and algorithm name mismatch"), 1; }
    free(crv);
    int has_d = obj_get(jwk, "d").t != V_UNDEF;
    if (has_d) {
        Value uv = get_property(vm, v_obj(jwk), "use");
        if (uv.t != V_UNDEF && uv.t != V_NULL && (uv.t != V_STR || strcmp(uv.u.s, "enc")))
            return crypto_reject(vm, p, "DataError", "Invalid JWK \"use\" Parameter"), 1;
    }
    Value kov = get_property(vm, v_obj(jwk), "key_ops");
    if (kov.t != V_UNDEF && kov.t != V_NULL && (kov.t != V_OBJ || !kov.u.o || kov.u.o->type != OBJ_ARRAY))
        return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
    unsigned char xb[32], db[32];
    if (!ed_b64_exact(jwk, "x", xb)) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    if (has_d) {
        if (!ed_b64_exact(jwk, "d", db)) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
        unsigned char pub2[32]; XCtx c; xw_ctx_init(&c); xw_public_from_priv(&c, db, pub2);
        if (memcmp(pub2, xb, 32) != 0) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    }
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!xw_parse_usages(vm, argv[4], has_d, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    int ext = value_to_bool(argv[3]);
    Value extv = get_property(vm, v_obj(jwk), "ext");
    if (extv.t != V_UNDEF && extv.t != V_NULL && !value_to_bool(extv) && ext)
        return crypto_reject(vm, p, "DataError", "JWK \"ext\" Parameter and extractable mismatch"), 1;
    if (kov.t == V_OBJ && kov.u.o && usages.t == V_OBJ) {
        for (int i = 0; i < usages.u.o->len; i++) {
            char *u = value_to_cstring(vm, usages.u.o->items[i]); int found = 0;
            for (int j = 0; j < kov.u.o->len; j++) {
                char *v = value_to_cstring(vm, kov.u.o->items[j]);
                if (u && v && !strcmp(u, v)) found = 1;
                free(v);
            }
            free(u);
            if (!found) return crypto_reject(vm, p, "DataError", "Key operations and usage mismatch"), 1;
        }
    }
    Obj *k = x25519_make_key(vm, has_d, ext, usages, xb, has_d ? db : NULL);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static const unsigned char x25519_spki_prefix[] = {0x30,0x2a,0x30,0x05,0x06,0x03,0x2b,0x65,0x6e,0x03,0x21,0x00};
static const unsigned char x25519_pkcs8_prefix[] = {0x30,0x2e,0x02,0x01,0x00,0x30,0x05,0x06,0x03,0x2b,0x65,0x6e,0x04,0x22,0x04,0x20};
static int x25519_import_der(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt); free(alg);
    size_t dn = 0; unsigned char *der = crypto_bs_copy(argv[1], &dn);
    if (!der) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    unsigned char xb[32], db[32];
    if (!is_priv) {
        if (dn != sizeof(x25519_spki_prefix) + 32 || memcmp(der, x25519_spki_prefix, sizeof(x25519_spki_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
        memcpy(xb, der + sizeof(x25519_spki_prefix), 32);
    } else {
        if (dn != sizeof(x25519_pkcs8_prefix) + 32 || memcmp(der, x25519_pkcs8_prefix, sizeof(x25519_pkcs8_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
        memcpy(db, der + sizeof(x25519_pkcs8_prefix), 32);
        XCtx c; xw_ctx_init(&c); xw_public_from_priv(&c, db, xb);
    }
    free(der);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!xw_parse_usages(vm, argv[4], is_priv, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = x25519_make_key(vm, is_priv, value_to_bool(argv[3]), usages, xb, is_priv ? db : NULL);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int x25519_import_raw(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    size_t dn = 0; unsigned char *raw = crypto_bs_copy(argv[1], &dn);
    if (!raw) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    if (dn != 32) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
    unsigned char xb[32]; memcpy(xb, raw, 32); free(raw);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!xw_parse_usages(vm, argv[4], 0, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = x25519_make_key(vm, 0, value_to_bool(argv[3]), usages, xb, NULL);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int x25519_import_any(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    if (!strcmp(fmt, "jwk")) return x25519_import_jwk(vm, p, argc, argv, fmt, alg);
    if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8")) return x25519_import_der(vm, p, argc, argv, fmt, alg);
    return x25519_import_raw(vm, p, argc, argv, fmt, alg);
}
static int x25519_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    int is_priv;
    if (!crypto_key_valid(keyv) || !x25519_key_info(vm, keyv, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "kty", v_str("OKP"));
    obj_set(jwk, "crv", v_str("X25519"));
    Value xv = obj_get(keyv.u.o, "__x"); if (xv.t == V_STR) obj_set(jwk, "x", v_str(xv.u.s));
    if (is_priv) { Value dv = obj_get(keyv.u.o, "__d"); if (dv.t == V_STR) obj_set(jwk, "d", v_str(dv.u.s)); }
    promise_settle(vm, p, 1, v_obj(jwk)); return 1;
}
static int x25519_export_der(VM *vm, Obj *p, Value keyv, char *fmt) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt);
    int is_priv_key;
    if (!crypto_key_valid(keyv) || !x25519_key_info(vm, keyv, &is_priv_key)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (!is_priv && is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    if (is_priv && !is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a private key"), 1;
    unsigned char der[64]; size_t n = 0;
    unsigned char b[32];
    if (!x25519_hidden32(keyv.u.o, is_priv ? "__d" : "__x", b)) return crypto_reject(vm, p, "OperationError", "Invalid X25519 key"), 1;
    if (!is_priv) {
        n = sizeof(x25519_spki_prefix) + 32; memcpy(der, x25519_spki_prefix, sizeof(x25519_spki_prefix));
    } else {
        n = sizeof(x25519_pkcs8_prefix) + 32; memcpy(der, x25519_pkcs8_prefix, sizeof(x25519_pkcs8_prefix));
    }
    memcpy(der + (n - 32), b, 32);
    Value res = ab_from_bytes(vm, (const char *)der, (int)n);
    promise_settle(vm, p, 1, res); return 1;
}
static int x25519_export_raw(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    int is_priv;
    if (!crypto_key_valid(keyv) || !x25519_key_info(vm, keyv, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (is_priv) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Value res = ab_from_bytes(vm, (const char *)raw, (int)n); free(raw);
    promise_settle(vm, p, 1, res); return 1;
}
static int x25519_derive_op(VM *vm, Obj *p, int iskey, int argc, Value *argv, char *alg) {
    free(alg);
    if (argv[0].t != V_OBJ || !argv[0].u.o) return crypto_reject(vm, p, "TypeError", "X25519 algorithm parameters are required"), 1;
    Value pubv = get_property(vm, argv[0], "public");
    if (pubv.t == V_UNDEF || pubv.t == V_NULL) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'EcdhKeyDeriveParams' because 'public' is required in 'EcdhKeyDeriveParams'."), 1;
    if (!crypto_key_valid(pubv)) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: public in passed algorithm is not of type CryptoKey."), 1;
    int priv1 = 0, priv2 = 0;
    if (!x25519_key_info(vm, argv[1], &priv1)) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], iskey ? "deriveKey" : "deriveBits")) return crypto_reject(vm, p, "InvalidAccessError", iskey ? "baseKey does not have deriveKey usage" : "baseKey does not have deriveBits usage"), 1;
    if (!priv1) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!x25519_key_info(vm, pubv, &priv2) || priv2) return crypto_reject(vm, p, "InvalidAccessError", "algorithm.public must be a public key"), 1;
    unsigned char d[32], x[32], sec[32];
    if (!x25519_hidden32(argv[1].u.o, "__d", d)) return crypto_reject(vm, p, "OperationError", "Invalid X25519 private key"), 1;
    if (!x25519_hidden32(pubv.u.o, "__x", x)) return crypto_reject(vm, p, "OperationError", "Invalid X25519 public key"), 1;
    XCtx c; xw_ctx_init(&c);
    if (!xw_scalar_mult(&c, sec, d, x)) return crypto_reject(vm, p, "OperationError", "The operation failed for an operation-specific reason"), 1;
    int outbits = 0;
    static const char *const xw_hmac_usage[] = {"sign", "verify", NULL};
    static const char *const xw_aes_usage[] = {"encrypt", "decrypt", "wrapKey", "unwrapKey", NULL};
    char canon[16]; char dalg[32] = ""; int derived_hash = -1; Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!iskey) {
        if (argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_NULL) {
            double ld = value_to_number(argv[2]);
            if (!(ld >= 0) || ld != (double)(long long)ld || ((long long)ld % 8) != 0) return crypto_reject(vm, p, "OperationError", "length must be a multiple of 8"), 1;
            outbits = (int)ld;
        } else outbits = 256;
        if (outbits > 256) return crypto_reject(vm, p, "OperationError", "derived bit length is too small"), 1;
    } else {
        Value dv = argv[2];
        char *dalg_up = crypto_alg_upper(vm, dv);
        if (!strcmp(dalg_up, "HMAC")) {
            Value dhv = dv.t == V_OBJ ? get_property(vm, dv, "hash") : v_undef();
            if (dhv.t == V_UNDEF) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "HmacKeyParams.hash is required"), 1; }
            derived_hash = crypto_hash_from_value(vm, dhv, canon);
            if (derived_hash < 0) { free(dalg_up); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1; }
            outbits = crypto_hash_block_bits(derived_hash);
            if (derived_hash >= 4) {
                Value lv0 = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                if (lv0.t == V_UNDEF || lv0.t == V_NULL) { free(dalg_up); return crypto_reject(vm, p, "NotSupportedError", "Explicit algorithm length member is required"), 1; }
                if (value_to_number(lv0) == 0) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "The property 'algorithm.length' must not be zero. Received 0"), 1; }
            }
            if (dv.t == V_OBJ) {
                Value lv = get_property(vm, dv, "length");
                if (lv.t != V_UNDEF && lv.t != V_NULL) {
                    double ld = value_to_number(lv);
                    if (!(ld > 0) || ld != (double)(int)ld) { free(dalg_up); return crypto_reject(vm, p, "OperationError", "HmacKeyParams.length is invalid"), 1; }
                    outbits = (int)ld;
                }
            }
            if (!crypto_parse_usages(vm, argv[4], xw_hmac_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            strcpy(dalg, "HMAC");
        } else if (!strcmp(dalg_up, "AES-GCM") || !strcmp(dalg_up, "AES-CBC") || !strcmp(dalg_up, "AES-CTR")) {
            Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
            if (lv.t == V_UNDEF) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"), 1; }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256 bits"), 1; }
            outbits = bits;
            if (!crypto_parse_usages(vm, argv[4], xw_aes_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            strncpy(dalg, dalg_up, 31); dalg[31] = 0;
        } else if (!strcmp(dalg_up, "AES-KW")) {
            Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
            if (lv.t == V_UNDEF) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"), 1; }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256 bits"), 1; }
            outbits = bits;
            if (!crypto_parse_usages_label(vm, argv[4], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            strncpy(dalg, dalg_up, 31); dalg[31] = 0;
        } else if (!strcmp(dalg_up, "CHACHA20-POLY1305")) {
            outbits = 256;
            if (!crypto_parse_usages_label(vm, argv[4], xw_aes_usage, "ChaCha20-Poly1305", 1, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            usages = chacha_order_usages(vm, usages);
            strcpy(dalg, "ChaCha20-Poly1305");
        } else { free(dalg_up); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1; }
        free(dalg_up);
        if (outbits > 256) return crypto_reject(vm, p, "OperationError", "derived bit length is too small"), 1;
    }
    size_t outlen = (size_t)(outbits / 8);
    unsigned char *out = (unsigned char *)malloc(outlen ? outlen : 1);
    for (size_t i = 0; i < outlen; i++) out[i] = i < 32 ? sec[i] : 0;
    if (!iskey) {
        Value res = ab_from_bytes(vm, (const char *)out, (int)outlen); free(out);
        promise_settle(vm, p, 1, res); return 1;
    }
    Obj *nk = crypto_new_key(vm, "secret", dalg, derived_hash, outbits, out, outlen, value_to_bool(argv[3]), usages);
    free(out);
    if (!strcmp(dalg, "HMAC") && derived_hash >= 0) {
        Obj *al = obj_new(OBJ_OBJECT);
        obj_set(al, "name", v_str("HMAC"));
        obj_set(al, "length", v_num((double)outbits));
        Obj *ho = obj_new(OBJ_OBJECT);
        obj_set(ho, "name", v_str(crypto_hash_canon(derived_hash)));
        obj_set(al, "hash", v_obj(ho));
        obj_set(nk, "algorithm", v_obj(al));
    }
    promise_settle(vm, p, 1, v_obj(nk)); return 1;
}

/* ---------- w228: WebCrypto X448 (Montgomery Curve448, RFC 7748, pure C) ---------- */
static void x448_ctx_init(XCtx *c) {
    memset(c, 0, sizeof(*c));
    rb_from_hex(&c->p, "fffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
    c->pm2 = c->p; rb_sub_small(&c->pm2, 2);
    rb_from_u32(&c->one, 1);
    c->inv = ec_mont_inv32(c->p.d[0]);
    rb_pow2mod(&c->rmont, 32 * c->p.n, &c->p);
    rb_pow2mod(&c->r2, 64 * c->p.n, &c->p);
    RBig a24; rb_from_u32(&a24, 39081);
    xw_to_mont(c, &a24, &c->a24m);
}
static int x448_scalar_mult(XCtx *c, unsigned char out[56], const unsigned char scalar[56], const unsigned char point[56]) {
    unsigned char kb[56];
    memcpy(kb, scalar, 56); kb[0] &= 252; kb[55] |= 128;
    RBig k; rb_from_le(&k, kb, 56);
    RBig u; rb_from_le(&u, point, 56);
    while (rb_cmp(&u, &c->p) >= 0) rb_sub(&u, &c->p);
    RBig x1, x2, z2, x3, z3;
    xw_to_mont(c, &u, &x1);
    x2 = c->rmont; rb_zero(&z2); x3 = x1; z3 = c->rmont;
    int swap = 0;
    for (int t = 447; t >= 0; t--) {
        int kt = rb_getbit(&k, t);
        swap ^= kt;
        xw_cswap(&x2, &x3, swap); xw_cswap(&z2, &z3, swap);
        swap = kt;
        RBig A, AA, B, BB, E, C, D, DA, CB, t1, t2;
        xw_fadd(c, &x2, &z2, &A);
        xw_fmul(c, &A, &A, &AA);
        xw_fsub(c, &x2, &z2, &B);
        xw_fmul(c, &B, &B, &BB);
        xw_fsub(c, &AA, &BB, &E);
        xw_fadd(c, &x3, &z3, &C);
        xw_fsub(c, &x3, &z3, &D);
        xw_fmul(c, &D, &A, &DA);
        xw_fmul(c, &C, &B, &CB);
        xw_fadd(c, &DA, &CB, &t1);
        xw_fmul(c, &t1, &t1, &x3);
        xw_fsub(c, &DA, &CB, &t2);
        xw_fmul(c, &t2, &t2, &t1);
        xw_fmul(c, &x1, &t1, &z3);
        xw_fmul(c, &AA, &BB, &t1);
        x2 = t1;
        xw_fmul(c, &c->a24m, &E, &t1);
        xw_fadd(c, &AA, &t1, &t2);
        xw_fmul(c, &E, &t2, &z2);
    }
    xw_cswap(&x2, &x3, swap); xw_cswap(&z2, &z3, swap);
    RBig zi, resM, res;
    xw_fpow(c, &z2, &c->pm2, &zi);
    xw_fmul(c, &x2, &zi, &resM);
    xw_from_mont(c, &resM, &res);
    rb_to_le(&res, out, 56);
    int nz = 0; for (int i = 0; i < 56; i++) nz |= out[i];
    return nz != 0;
}
static int x448_public_from_priv(XCtx *c, const unsigned char d[56], unsigned char pub[56]) {
    static const unsigned char base[56] = { 5 };
    return x448_scalar_mult(c, pub, d, base);
}
static int x448_parse_usages(VM *vm, Value uv, int is_priv, int is_gen, Value *out, const char **ename, const char **emsg) {
    if (uv.t != V_OBJ || !uv.u.o || uv.u.o->type != OBJ_ARRAY) {
        *ename = "TypeError"; *emsg = "Usages must be a sequence of key usages"; return 0;
    }
    int have_db = 0, have_dk = 0;
    for (int i = 0; i < uv.u.o->len; i++) {
        char *u = value_to_cstring(vm, uv.u.o->items[i]);
        if (vm_stopped(vm)) { free(u); *ename = "TypeError"; *emsg = "Invalid key usage value"; return 0; }
        if (!u) continue;
        if (!strcmp(u, "deriveBits")) have_db = 1;
        else if (!strcmp(u, "deriveKey")) have_dk = 1;
        else { free(u); *ename = "SyntaxError"; *emsg = "Unsupported key usage for X448 key"; return 0; }
        free(u);
    }
    if (!is_priv) {
        if (have_db || have_dk) { *ename = "SyntaxError"; *emsg = "Unsupported key usage for X448 key"; return 0; }
        *out = v_obj(obj_new(OBJ_ARRAY)); return 1;
    }
    if (!have_db && !have_dk) {
        *ename = "SyntaxError";
        *emsg = is_gen ? "Usages cannot be empty when creating a key." : "Usages cannot be empty when importing a private key.";
        return 0;
    }
    Obj *a = obj_new(OBJ_ARRAY);
    if (have_dk) array_push_raw(a, v_str("deriveKey"));
    if (have_db) array_push_raw(a, v_str("deriveBits"));
    *out = v_obj(a); return 1;
}
static int x448_key_info(VM *vm, Value key, int *is_priv) {
    if (!crypto_key_valid(key)) return 0;
    Value av = get_property(vm, key, "algorithm");
    if (av.t != V_OBJ) return 0;
    char *nm = value_to_cstring(vm, get_property(vm, av, "name"));
    if (!nm) return 0;
    ec_upper(nm); int ok = !strcmp(nm, "X448"); free(nm);
    if (!ok) return 0;
    char *tp = value_to_cstring(vm, obj_get(key.u.o, "type"));
    *is_priv = tp && !strcmp(tp, "private");
    free(tp);
    return 1;
}
static int x448_hidden(Obj *key, const char *name, unsigned char out[56]) {
    Value v = obj_get(key, name);
    if (v.t != V_STR || !v.u.s) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(v.u.s, &n);
    if (!b || n != 56) { free(b); return 0; }
    memcpy(out, b, 56); free(b); return 1;
}
static int x448_b64_exact(Obj *o, const char *name, unsigned char out[56]) {
    Value v = obj_get(o, name); if (v.t != V_STR || !v.u.s) return 0;
    size_t n = 0; unsigned char *b = rsa_b64url_dec(v.u.s, &n);
    if (!b || n != 56) { free(b); return 0; }
    memcpy(out, b, 56); free(b); return 1;
}
static Obj *x448_make_key(VM *vm, int is_priv, int extractable, Value usages, const unsigned char xb[56], const unsigned char db[56]) {
    Obj *k = crypto_new_key(vm, is_priv ? "private" : "public", "X448", -1, -1, xb, 56, extractable, usages);
    char *xs = rsa_b64url_enc(xb, 56); obj_set(k, "__x", v_str(xs)); free(xs);
    if (db) { char *ds = rsa_b64url_enc(db, 56); obj_set(k, "__d", v_str(ds)); free(ds); }
    return k;
}
static int x448_generate_key(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    free(alg);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!x448_parse_usages(vm, argv[2], 1, 1, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    unsigned char seed[56], pub[56];
    crypto_random_bytes(seed, 56);
    XCtx c; x448_ctx_init(&c);
    x448_public_from_priv(&c, seed, pub);
    int ext = value_to_bool(argv[1]);
    Obj *pubk = x448_make_key(vm, 0, 1, v_obj(obj_new(OBJ_ARRAY)), pub, NULL);
    Obj *privk = x448_make_key(vm, 1, ext, usages, pub, seed);
    Obj *pair = obj_new(OBJ_OBJECT);
    obj_set(pair, "publicKey", v_obj(pubk)); obj_set(pair, "privateKey", v_obj(privk));
    promise_settle(vm, p, 1, v_obj(pair)); return 1;
}
static int x448_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    if (argv[1].t != V_OBJ || !argv[1].u.o) return crypto_reject(vm, p, "TypeError", "JWK keyData must be an object"), 1;
    Obj *jwk = argv[1].u.o;
    char *kty = rsa_prop_str(vm, jwk, "kty");
    if (!kty || strcmp(kty, "OKP")) { free(kty); return crypto_reject(vm, p, "DataError", "Invalid JWK \"kty\" Parameter"), 1; }
    free(kty);
    char *crv = rsa_prop_str(vm, jwk, "crv");
    if (!crv || strcmp(crv, "X448")) { free(crv); return crypto_reject(vm, p, "DataError", "JWK \"crv\" Parameter and algorithm name mismatch"), 1; }
    free(crv);
    int has_d = obj_get(jwk, "d").t != V_UNDEF;
    if (has_d) {
        Value uv = get_property(vm, v_obj(jwk), "use");
        if (uv.t != V_UNDEF && uv.t != V_NULL && (uv.t != V_STR || strcmp(uv.u.s, "enc")))
            return crypto_reject(vm, p, "DataError", "Invalid JWK \"use\" Parameter"), 1;
    }
    Value kov = get_property(vm, v_obj(jwk), "key_ops");
    if (kov.t != V_UNDEF && kov.t != V_NULL && (kov.t != V_OBJ || !kov.u.o || kov.u.o->type != OBJ_ARRAY))
        return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
    unsigned char xb[56], db[56];
    if (!x448_b64_exact(jwk, "x", xb)) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    if (has_d) {
        if (!x448_b64_exact(jwk, "d", db)) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
        unsigned char pub2[56]; XCtx c; x448_ctx_init(&c); x448_public_from_priv(&c, db, pub2);
        if (memcmp(pub2, xb, 56) != 0) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    }
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!x448_parse_usages(vm, argv[4], has_d, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    int ext = value_to_bool(argv[3]);
    Value extv = get_property(vm, v_obj(jwk), "ext");
    if (extv.t != V_UNDEF && extv.t != V_NULL && !value_to_bool(extv) && ext)
        return crypto_reject(vm, p, "DataError", "JWK \"ext\" Parameter and extractable mismatch"), 1;
    if (kov.t == V_OBJ && kov.u.o && usages.t == V_OBJ) {
        for (int i = 0; i < usages.u.o->len; i++) {
            char *u = value_to_cstring(vm, usages.u.o->items[i]); int found = 0;
            for (int j = 0; j < kov.u.o->len; j++) {
                char *v = value_to_cstring(vm, kov.u.o->items[j]);
                if (u && v && !strcmp(u, v)) found = 1;
                free(v);
            }
            free(u);
            if (!found) return crypto_reject(vm, p, "DataError", "Key operations and usage mismatch"), 1;
        }
    }
    Obj *k = x448_make_key(vm, has_d, ext, usages, xb, has_d ? db : NULL);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static const unsigned char x448_spki_prefix[] = {0x30,0x42,0x30,0x05,0x06,0x03,0x2b,0x65,0x6f,0x03,0x39,0x00};
static const unsigned char x448_pkcs8_prefix[] = {0x30,0x46,0x02,0x01,0x00,0x30,0x05,0x06,0x03,0x2b,0x65,0x6f,0x04,0x3a,0x04,0x38};
static int x448_import_der(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt); free(alg);
    size_t dn = 0; unsigned char *der = crypto_bs_copy(argv[1], &dn);
    if (!der) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    unsigned char xb[56], db[56];
    if (!is_priv) {
        if (dn != sizeof(x448_spki_prefix) + 56 || memcmp(der, x448_spki_prefix, sizeof(x448_spki_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
        memcpy(xb, der + sizeof(x448_spki_prefix), 56);
    } else {
        if (dn != sizeof(x448_pkcs8_prefix) + 56 || memcmp(der, x448_pkcs8_prefix, sizeof(x448_pkcs8_prefix)) != 0) { free(der); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
        memcpy(db, der + sizeof(x448_pkcs8_prefix), 56);
        XCtx c; x448_ctx_init(&c); x448_public_from_priv(&c, db, xb);
    }
    free(der);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!x448_parse_usages(vm, argv[4], is_priv, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = x448_make_key(vm, is_priv, value_to_bool(argv[3]), usages, xb, is_priv ? db : NULL);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int x448_import_raw(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt); free(alg);
    size_t dn = 0; unsigned char *raw = crypto_bs_copy(argv[1], &dn);
    if (!raw) return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"), 1;
    if (dn != 56) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1; }
    unsigned char xb[56]; memcpy(xb, raw, 56); free(raw);
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!x448_parse_usages(vm, argv[4], 0, 0, &usages, &ename, &emsg)) return crypto_reject(vm, p, ename, emsg), 1;
    Obj *k = x448_make_key(vm, 0, value_to_bool(argv[3]), usages, xb, NULL);
    promise_settle(vm, p, 1, v_obj(k)); return 1;
}
static int x448_import_any(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    if (!strcmp(fmt, "jwk")) return x448_import_jwk(vm, p, argc, argv, fmt, alg);
    if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8")) return x448_import_der(vm, p, argc, argv, fmt, alg);
    return x448_import_raw(vm, p, argc, argv, fmt, alg);
}
static int x448_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    int is_priv;
    if (!crypto_key_valid(keyv) || !x448_key_info(vm, keyv, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "kty", v_str("OKP"));
    obj_set(jwk, "crv", v_str("X448"));
    Value xv = obj_get(keyv.u.o, "__x"); if (xv.t == V_STR) obj_set(jwk, "x", v_str(xv.u.s));
    if (is_priv) { Value dv = obj_get(keyv.u.o, "__d"); if (dv.t == V_STR) obj_set(jwk, "d", v_str(dv.u.s)); }
    promise_settle(vm, p, 1, v_obj(jwk)); return 1;
}
static int x448_export_der(VM *vm, Obj *p, Value keyv, char *fmt) {
    int is_priv = !strcmp(fmt, "pkcs8"); free(fmt);
    int is_priv_key;
    if (!crypto_key_valid(keyv) || !x448_key_info(vm, keyv, &is_priv_key)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (!is_priv && is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    if (is_priv && !is_priv_key) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a private key"), 1;
    unsigned char der[96]; size_t n = 0;
    unsigned char b[56];
    if (!x448_hidden(keyv.u.o, is_priv ? "__d" : "__x", b)) return crypto_reject(vm, p, "OperationError", "Invalid X448 key"), 1;
    if (!is_priv) {
        n = sizeof(x448_spki_prefix) + 56; memcpy(der, x448_spki_prefix, sizeof(x448_spki_prefix));
    } else {
        n = sizeof(x448_pkcs8_prefix) + 56; memcpy(der, x448_pkcs8_prefix, sizeof(x448_pkcs8_prefix));
    }
    memcpy(der + (n - 56), b, 56);
    Value res = ab_from_bytes(vm, (const char *)der, (int)n);
    promise_settle(vm, p, 1, res); return 1;
}
static int x448_export_raw(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    int is_priv;
    if (!crypto_key_valid(keyv) || !x448_key_info(vm, keyv, &is_priv)) return 0;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    if (is_priv) return crypto_reject(vm, p, "InvalidAccessError", "Key must be a public key"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    Value res = ab_from_bytes(vm, (const char *)raw, (int)n); free(raw);
    promise_settle(vm, p, 1, res); return 1;
}
static int x448_derive_op(VM *vm, Obj *p, int iskey, int argc, Value *argv, char *alg) {
    free(alg);
    if (argv[0].t != V_OBJ || !argv[0].u.o) return crypto_reject(vm, p, "TypeError", "X448 algorithm parameters are required"), 1;
    Value pubv = get_property(vm, argv[0], "public");
    if (pubv.t == V_UNDEF || pubv.t == V_NULL) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'EcdhKeyDeriveParams' because 'public' is required in 'EcdhKeyDeriveParams'."), 1;
    if (!crypto_key_valid(pubv)) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: public in passed algorithm is not of type CryptoKey."), 1;
    int priv1 = 0, priv2 = 0;
    if (!x448_key_info(vm, argv[1], &priv1)) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!crypto_key_has_usage(vm, argv[1], iskey ? "deriveKey" : "deriveBits")) return crypto_reject(vm, p, "InvalidAccessError", iskey ? "baseKey does not have deriveKey usage" : "baseKey does not have deriveBits usage"), 1;
    if (!priv1) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1;
    if (!x448_key_info(vm, pubv, &priv2) || priv2) return crypto_reject(vm, p, "InvalidAccessError", "algorithm.public must be a public key"), 1;
    unsigned char d[56], x[56], sec[56];
    if (!x448_hidden(argv[1].u.o, "__d", d)) return crypto_reject(vm, p, "OperationError", "Invalid X448 private key"), 1;
    if (!x448_hidden(pubv.u.o, "__x", x)) return crypto_reject(vm, p, "OperationError", "Invalid X448 public key"), 1;
    XCtx c; x448_ctx_init(&c);
    if (!x448_scalar_mult(&c, sec, d, x)) return crypto_reject(vm, p, "OperationError", "The operation failed for an operation-specific reason"), 1;
    int outbits = 0;
    static const char *const x4_hmac_usage[] = {"sign", "verify", NULL};
    static const char *const x4_aes_usage[] = {"encrypt", "decrypt", "wrapKey", "unwrapKey", NULL};
    char canon[16]; char dalg[32] = ""; int derived_hash = -1; Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!iskey) {
        if (argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_NULL) {
            double ld = value_to_number(argv[2]);
            if (!(ld >= 0) || ld != (double)(long long)ld || ((long long)ld % 8) != 0) return crypto_reject(vm, p, "OperationError", "length must be a multiple of 8"), 1;
            outbits = (int)ld;
        } else outbits = 448;
        if (outbits > 448) return crypto_reject(vm, p, "OperationError", "derived bit length is too small"), 1;
    } else {
        Value dv = argv[2];
        char *dalg_up = crypto_alg_upper(vm, dv);
        if (!strcmp(dalg_up, "HMAC")) {
            Value dhv = dv.t == V_OBJ ? get_property(vm, dv, "hash") : v_undef();
            if (dhv.t == V_UNDEF) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "HmacKeyParams.hash is required"), 1; }
            derived_hash = crypto_hash_from_value(vm, dhv, canon);
            if (derived_hash < 0) { free(dalg_up); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1; }
            outbits = crypto_hash_block_bits(derived_hash);
            if (derived_hash >= 4) {
                Value lv0 = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                if (lv0.t == V_UNDEF || lv0.t == V_NULL) { free(dalg_up); return crypto_reject(vm, p, "NotSupportedError", "Explicit algorithm length member is required"), 1; }
                if (value_to_number(lv0) == 0) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "The property 'algorithm.length' must not be zero. Received 0"), 1; }
            }
            if (dv.t == V_OBJ) {
                Value lv = get_property(vm, dv, "length");
                if (lv.t != V_UNDEF && lv.t != V_NULL) {
                    double ld = value_to_number(lv);
                    if (!(ld > 0) || ld != (double)(int)ld) { free(dalg_up); return crypto_reject(vm, p, "OperationError", "HmacKeyParams.length is invalid"), 1; }
                    outbits = (int)ld;
                }
            }
            if (!crypto_parse_usages_label(vm, argv[4], x4_hmac_usage, "HMAC", 1, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            strcpy(dalg, "HMAC");
        } else if (!strcmp(dalg_up, "AES-GCM") || !strcmp(dalg_up, "AES-CBC") || !strcmp(dalg_up, "AES-CTR")) {
            Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
            if (lv.t == V_UNDEF) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"), 1; }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256 bits"), 1; }
            outbits = bits;
            if (!crypto_parse_usages_label(vm, argv[4], x4_aes_usage, dalg_up, 1, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            strncpy(dalg, dalg_up, 31); dalg[31] = 0;
        } else if (!strcmp(dalg_up, "AES-KW")) {
            Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
            if (lv.t == V_UNDEF) { free(dalg_up); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"), 1; }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256 bits"), 1; }
            outbits = bits;
            if (!crypto_parse_usages_label(vm, argv[4], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            strncpy(dalg, dalg_up, 31); dalg[31] = 0;
        } else if (!strcmp(dalg_up, "CHACHA20-POLY1305")) {
            outbits = 256;
            if (!crypto_parse_usages_label(vm, argv[4], x4_aes_usage, "ChaCha20-Poly1305", 1, &usages, &ename, &emsg)) { free(dalg_up); return crypto_reject(vm, p, ename, emsg), 1; }
            usages = chacha_order_usages(vm, usages);
            strcpy(dalg, "ChaCha20-Poly1305");
        } else { free(dalg_up); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1; }
        free(dalg_up);
        if (outbits > 448) return crypto_reject(vm, p, "OperationError", "derived bit length is too small"), 1;
    }
    size_t outlen = (size_t)(outbits / 8);
    unsigned char *out = (unsigned char *)malloc(outlen ? outlen : 1);
    for (size_t i = 0; i < outlen; i++) out[i] = i < 56 ? sec[i] : 0;
    if (!iskey) {
        Value res = ab_from_bytes(vm, (const char *)out, (int)outlen); free(out);
        promise_settle(vm, p, 1, res); return 1;
    }
    Obj *nk = crypto_new_key(vm, "secret", dalg, derived_hash, outbits, out, outlen, value_to_bool(argv[3]), usages);
    free(out);
    if (!strcmp(dalg, "HMAC") && derived_hash >= 0) {
        Obj *al = obj_new(OBJ_OBJECT);
        obj_set(al, "name", v_str("HMAC"));
        obj_set(al, "length", v_num((double)outbits));
        Obj *ho = obj_new(OBJ_OBJECT);
        obj_set(ho, "name", v_str(crypto_hash_canon(derived_hash)));
        obj_set(al, "hash", v_obj(ho));
        obj_set(nk, "algorithm", v_obj(al));
    }
    promise_settle(vm, p, 1, v_obj(nk)); return 1;
}

static int aeskw_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    free(alg);
    Value jv = argv[1];
    if (jv.t != V_OBJ || !jv.u.o) return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 2nd argument cannot be converted to dictionary."), 1;
    Value kty = get_property(vm, jv, "kty");
    char *ktys = kty.t == V_UNDEF ? NULL : value_to_cstring(vm, kty);
    if (!ktys || strcmp(ktys, "oct")) { free(ktys); return crypto_reject(vm, p, "DataError", "Invalid JWK \"kty\" Parameter"), 1; }
    free(ktys);
    Value kv = get_property(vm, jv, "k");
    if (kv.t != V_STR || !kv.u.s) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    size_t n = 0; unsigned char *raw = rsa_b64url_dec(kv.u.s, &n);
    if (!raw || !(n == 16 || n == 24 || n == 32)) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid key length"), 1; }
    Value av = get_property(vm, jv, "alg");
    if (av.t != V_UNDEF && av.t != V_NULL) {
        char *as = value_to_cstring(vm, av);
        const char *want = n == 16 ? "A128KW" : n == 24 ? "A192KW" : "A256KW";
        if (!as || strcmp(as, want)) { free(as); free(raw); return crypto_reject(vm, p, "DataError", "JWK \"alg\" does not match the requested algorithm"), 1; }
        free(as);
    }
    int extractable = value_to_bool(argv[3]);
    Value ev = get_property(vm, jv, "ext");
    if (ev.t != V_UNDEF && !value_to_bool(ev) && extractable) { free(raw); return crypto_reject(vm, p, "DataError", "JWK \"ext\" Parameter and extractable mismatch"), 1; }
    Value opsv = get_property(vm, jv, "key_ops");
    if (opsv.t != V_UNDEF && (opsv.t != V_OBJ || !opsv.u.o || opsv.u.o->type != OBJ_ARRAY)) {
        free(raw); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
    }
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages_label(vm, argv[4], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(raw); return crypto_reject(vm, p, ename, emsg), 1; }
    if (opsv.t == V_OBJ && opsv.u.o) {
        for (int i = 0; i < usages.u.o->len; i++) {
            Value u = usages.u.o->items[i];
            int found = 0;
            for (int j = 0; j < opsv.u.o->len; j++) {
                char *o = value_to_cstring(vm, opsv.u.o->items[j]);
                int eq = o && u.t == V_STR && !strcmp(o, u.u.s);
                free(o);
                if (eq) { found = 1; break; }
            }
            if (!found) { free(raw); return crypto_reject(vm, p, "DataError", "Key operations and usage mismatch"), 1; }
        }
    }
    Obj *k = crypto_new_key(vm, "secret", "AES-KW", -1, (int)(n * 8), raw, n, extractable, usages);
    obj_set(k, "__fmt", v_str("jwk"));
    obj_set(k, "__ext", argv[3]);
    free(raw);
    promise_settle(vm, p, 1, v_obj(k));
    return 1;
}
static int aeskw_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw || !(n == 16 || n == 24 || n == 32)) { free(raw); return crypto_reject(vm, p, "OperationError", "Invalid AES-KW key"), 1; }
    const char *alg = n == 16 ? "A128KW" : n == 24 ? "A192KW" : "A256KW";
    Obj *jwk = obj_new(OBJ_OBJECT);
    Obj *ops = obj_new(OBJ_ARRAY);
    Value uv = get_property(vm, keyv, "usages");
    if (uv.t == V_OBJ && uv.u.o && uv.u.o->type == OBJ_ARRAY) for (int i = 0; i < uv.u.o->len; i++) array_push_raw(ops, uv.u.o->items[i]);
    obj_set(jwk, "key_ops", v_obj(ops));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "alg", v_str(alg));
    obj_set(jwk, "kty", v_str("oct"));
    char *b = rsa_b64url_enc(raw, n);
    obj_set(jwk, "k", v_str(b));
    free(b); free(raw);
    promise_settle(vm, p, 1, v_obj(jwk));
    return 1;
}
/* ---------- w228: generic oct JWK import/export for AES-GCM/CBC/CTR and HMAC ---------- */
static int secret_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt, const char *algname) {
    free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    char jalg[24]; int has_alg = 1;
    if (!strcmp(algname, "HMAC")) {
        int hw = crypto_key_hash_id(vm, keyv);
        if (hw == 0) strcpy(jalg, "HS1");
        else if (hw == 1) strcpy(jalg, "HS256");
        else if (hw == 2) strcpy(jalg, "HS384");
        else if (hw == 3) strcpy(jalg, "HS512");
        else if (hw >= 4 && hw <= 6) has_alg = 0;
        else { free(raw); return crypto_reject(vm, p, "OperationError", "Invalid HMAC key hash"), 1; }
    } else {
        if (!(n == 16 || n == 24 || n == 32)) { free(raw); return crypto_reject(vm, p, "OperationError", "Invalid AES key length"), 1; }
        const char *sfx = !strcmp(algname, "AES-GCM") ? "GCM" : !strcmp(algname, "AES-CBC") ? "CBC" : "CTR";
        snprintf(jalg, sizeof(jalg), "A%d%s", (int)(n * 8), sfx);
    }
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    if (has_alg) obj_set(jwk, "alg", v_str(jalg));
    obj_set(jwk, "kty", v_str("oct"));
    char *b = rsa_b64url_enc(raw, n);
    obj_set(jwk, "k", v_str(b));
    free(b); free(raw);
    promise_settle(vm, p, 1, v_obj(jwk));
    return 1;
}
static int secret_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *fmt, char *alg) {
    free(fmt);
    int is_hmac = !strcmp(alg, "HMAC");
    if (argv[1].t != V_OBJ || !argv[1].u.o) { free(alg); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 2nd argument cannot be converted to a dictionary"), 1; }
    Value jv = argv[1];
    Value kty = get_property(vm, jv, "kty");
    char *ktys = kty.t == V_UNDEF ? NULL : value_to_cstring(vm, kty);
    if (!ktys || strcmp(ktys, "oct")) { free(ktys); free(alg); return crypto_reject(vm, p, "DataError", "Invalid JWK \"kty\" Parameter"), 1; }
    free(ktys);
    int hashw = -1;
    if (is_hmac) {
        Value hv = argv[2].t == V_OBJ ? get_property(vm, argv[2], "hash") : v_undef();
        if (hv.t == V_UNDEF) { free(alg); return crypto_reject(vm, p, "TypeError", "HmacImportParams.hash is required"), 1; }
        char canon[16]; hashw = crypto_hash_from_value(vm, hv, canon);
        if (hashw < 0) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"), 1; }
    }
    Value kv = get_property(vm, jv, "k");
    size_t n = 0; unsigned char *raw = NULL;
    if (kv.t == V_STR && kv.u.s) raw = rsa_b64url_dec(kv.u.s, &n);
    if (is_hmac) {
        Value lv0 = argv[2].t == V_OBJ ? get_property(vm, argv[2], "length") : v_undef();
        int has_lv0 = (lv0.t != V_UNDEF && lv0.t != V_NULL);
        int req0 = has_lv0 ? (int)value_to_number(lv0) : 0;
        if (has_lv0 && req0 == 0) { free(raw); free(alg); return crypto_reject(vm, p, "DataError", "HmacImportParams.length cannot be 0"), 1; }
        if (!raw || n == 0) { free(raw); free(alg); return crypto_reject(vm, p, "DataError", "Zero-length key is not supported"), 1; }
        if (has_lv0 && req0 != (int)(n * 8)) { free(raw); free(alg); return crypto_reject(vm, p, "DataError", "Invalid key length"), 1; }
    } else {
        if (!raw || !(n == 16 || n == 24 || n == 32)) { free(raw); free(alg); return crypto_reject(vm, p, "DataError", "Invalid key length"), 1; }
    }
    Value uv = get_property(vm, jv, "use");
    if (uv.t != V_UNDEF && uv.t != V_NULL) {
        const char *want_use = is_hmac ? "sig" : "enc";
        if (uv.t != V_STR || !uv.u.s || strcmp(uv.u.s, want_use)) { free(raw); free(alg); return crypto_reject(vm, p, "DataError", "Invalid JWK \"use\" Parameter"), 1; }
    }
    if (!is_hmac) {
        Value av = get_property(vm, jv, "alg");
        if (av.t != V_UNDEF && av.t != V_NULL) {
            char *as = value_to_cstring(vm, av);
            const char *sfx = !strcmp(alg, "AES-GCM") ? "GCM" : !strcmp(alg, "AES-CBC") ? "CBC" : "CTR";
            char want[24]; snprintf(want, sizeof(want), "A%d%s", (int)(n * 8), sfx);
            if (!as || strcmp(as, want)) { free(as); free(raw); free(alg); return crypto_reject(vm, p, "DataError", "JWK \"alg\" does not match the requested algorithm"), 1; }
            free(as);
        }
    } else if (hashw >= 0 && hashw <= 3) {
        Value av = get_property(vm, jv, "alg");
        if (av.t != V_UNDEF && av.t != V_NULL) {
            char *as = value_to_cstring(vm, av);
            const char *want = hashw == 0 ? "HS1" : hashw == 1 ? "HS256" : hashw == 2 ? "HS384" : "HS512";
            if (!as || strcmp(as, want)) { free(as); free(raw); free(alg); return crypto_reject(vm, p, "DataError", "JWK \"alg\" does not match the requested algorithm"), 1; }
            free(as);
        }
    }
    int extractable = value_to_bool(argv[3]);
    Value ev = get_property(vm, jv, "ext");
    if (ev.t != V_UNDEF && ev.t != V_NULL && !value_to_bool(ev) && extractable) { free(raw); free(alg); return crypto_reject(vm, p, "DataError", "JWK \"ext\" Parameter and extractable mismatch"), 1; }
    Value opsv = get_property(vm, jv, "key_ops");
    if (opsv.t != V_UNDEF && opsv.t != V_NULL && (opsv.t != V_OBJ || !opsv.u.o || opsv.u.o->type != OBJ_ARRAY)) {
        free(raw); free(alg); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
    }
    static const char *const s_hmac_usage[] = {"sign", "verify", NULL};
    static const char *const s_aes_usage[] = {"encrypt", "decrypt", "wrapKey", "unwrapKey", NULL};
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages_label(vm, argv[4], is_hmac ? s_hmac_usage : s_aes_usage, alg, 1, &usages, &ename, &emsg)) { free(raw); free(alg); return crypto_reject(vm, p, ename, emsg), 1; }
    if (opsv.t == V_OBJ && opsv.u.o) {
        for (int i = 0; i < usages.u.o->len; i++) {
            Value u = usages.u.o->items[i];
            int found = 0;
            for (int j = 0; j < opsv.u.o->len; j++) {
                char *o = value_to_cstring(vm, opsv.u.o->items[j]);
                int eq = o && u.t == V_STR && !strcmp(o, u.u.s);
                free(o);
                if (eq) { found = 1; break; }
            }
            if (!found) { free(raw); free(alg); return crypto_reject(vm, p, "DataError", "Key operations and usage mismatch"), 1; }
        }
    }
    Obj *k = crypto_new_key(vm, "secret", alg, is_hmac ? hashw : -1, (int)(n * 8), raw, n, extractable, usages);
    obj_set(k, "__fmt", v_str("jwk"));
    obj_set(k, "__ext", argv[3]);
    free(raw); free(alg);
    promise_settle(vm, p, 1, v_obj(k));
    return 1;
}
/* ---------- w230: WebCrypto ChaCha20-Poly1305 key + JWK helpers ---------- */
static const char *const crypto_chacha_usage[] = { "encrypt", "decrypt", "wrapKey", "unwrapKey", NULL };
static Value chacha_order_usages(VM *vm, Value usages) {
    (void)vm;
    Obj *a = obj_new(OBJ_ARRAY);
    if (usages.t == V_OBJ && usages.u.o && usages.u.o->type == OBJ_ARRAY) {
        for (int i = 0; crypto_chacha_usage[i]; i++) {
            for (int j = 0; j < usages.u.o->len; j++) {
                Value u = usages.u.o->items[j];
                if (u.t == V_STR && u.u.s && !strcmp(u.u.s, crypto_chacha_usage[i])) { array_push_raw(a, u); break; }
            }
        }
    }
    return v_obj(a);
}
static int crypto_chacha_parse(VM *vm, Value algv, unsigned char iv[12], unsigned char **aad, size_t *aadn, const char **ename, const char **emsg) {
    *aad = NULL; *aadn = 0;
    Value ivv = algv.t == V_OBJ ? get_property(vm, algv, "iv") : v_undef();
    if (ivv.t == V_UNDEF) { *ename = "TypeError"; *emsg = "Failed to normalize algorithm: passed algorithm cannot be converted to 'AeadParams' because 'iv' is required in 'AeadParams'."; return 0; }
    size_t ivn = 0; unsigned char *ivp = crypto_bs_copy(ivv, &ivn);
    if (!ivp) { *ename = "TypeError"; *emsg = "Failed to normalize algorithm: iv in passed algorithm is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."; return 0; }
    if (ivn != 12) { free(ivp); *ename = "OperationError"; *emsg = "algorithm.iv must contain exactly 12 bytes"; return 0; }
    memcpy(iv, ivp, 12); free(ivp);
    Value aav = get_property(vm, algv, "additionalData");
    if (aav.t != V_UNDEF) {
        unsigned char *ap = crypto_bs_copy(aav, aadn);
        if (!ap) { *ename = "TypeError"; *emsg = "Failed to normalize algorithm: additionalData in passed algorithm is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."; return 0; }
        *aad = ap;
    }
    Value tl = get_property(vm, algv, "tagLength");
    if (tl.t != V_UNDEF) {
        double dn = value_to_number(tl);
        if (!isfinite(dn)) { free(*aad); *aad = NULL; *ename = "TypeError"; *emsg = "Failed to normalize algorithm: tagLength in passed algorithm is not a finite number."; return 0; }
        if (dn < 0 || dn > 255) { free(*aad); *aad = NULL; *ename = "TypeError"; *emsg = "Failed to normalize algorithm: tagLength in passed algorithm is outside the expected range of 0 to 255."; return 0; }
        int bits = (int)dn;
        if (bits != 128) {
            static char buf[128];
            snprintf(buf, sizeof(buf), "%d is not a valid ChaCha20-Poly1305 tag length", bits);
            free(*aad); *aad = NULL; *ename = "OperationError"; *emsg = buf; return 0;
        }
    }
    return 1;
}
static int chacha_export_jwk(VM *vm, Obj *p, Value keyv, char *fmt) {
    free(fmt);
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw || n != 32) { free(raw); return crypto_reject(vm, p, "OperationError", "Invalid ChaCha20-Poly1305 key"), 1; }
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "alg", v_str("C20P"));
    obj_set(jwk, "kty", v_str("oct"));
    char *b = rsa_b64url_enc(raw, n);
    obj_set(jwk, "k", v_str(b));
    free(b); free(raw);
    promise_settle(vm, p, 1, v_obj(jwk));
    return 1;
}
static int chacha_import_jwk(VM *vm, Obj *p, int argc, Value *argv, char *alg) {
    free(alg); (void)argc;
    Value jv = argv[1];
    if (jv.t != V_OBJ || !jv.u.o) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    Value kty = get_property(vm, jv, "kty");
    if (kty.t == V_UNDEF) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    char *ktys = value_to_cstring(vm, kty);
    if (!ktys || strcmp(ktys, "oct")) { free(ktys); return crypto_reject(vm, p, "DataError", "Invalid JWK \"kty\" Parameter"), 1; }
    free(ktys);
    Value kv = get_property(vm, jv, "k");
    if (kv.t != V_STR || !kv.u.s) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    size_t n = 0; unsigned char *raw = rsa_b64url_dec(kv.u.s, &n);
    if (!raw || n != 32) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid key length"), 1; }
    Value av = get_property(vm, jv, "alg");
    if (av.t != V_UNDEF) {
        char *as = value_to_cstring(vm, av);
        if (!as || strcmp(as, "C20P")) { free(as); free(raw); return crypto_reject(vm, p, "DataError", "JWK \"alg\" does not match the requested algorithm"), 1; }
        free(as);
    }
    Value uv = get_property(vm, jv, "use");
    if (uv.t != V_UNDEF) {
        if (uv.t != V_STR || !uv.u.s || strcmp(uv.u.s, "enc")) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid JWK \"use\" Parameter"), 1; }
    }
    int extractable = value_to_bool(argv[3]);
    Value ev = get_property(vm, jv, "ext");
    if (ev.t != V_UNDEF && !value_to_bool(ev) && extractable) { free(raw); return crypto_reject(vm, p, "DataError", "JWK \"ext\" Parameter and extractable mismatch"), 1; }
    Value opsv = get_property(vm, jv, "key_ops");
    if (opsv.t != V_UNDEF && (opsv.t != V_OBJ || !opsv.u.o || opsv.u.o->type != OBJ_ARRAY)) {
        free(raw); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
    }
    if (argv[4].t != V_OBJ || !argv[4].u.o || argv[4].u.o->type != OBJ_ARRAY) {
        free(raw); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 5th argument cannot be converted to sequence."), 1;
    }
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages_label(vm, argv[4], crypto_chacha_usage, "ChaCha20-Poly1305", 1, &usages, &ename, &emsg)) { free(raw); return crypto_reject(vm, p, ename, emsg), 1; }
    usages = chacha_order_usages(vm, usages);
    if (opsv.t == V_OBJ && opsv.u.o) {
        for (int i = 0; i < usages.u.o->len; i++) {
            Value u = usages.u.o->items[i];
            int found = 0;
            for (int j = 0; j < opsv.u.o->len; j++) {
                char *o = value_to_cstring(vm, opsv.u.o->items[j]);
                int eq = o && u.t == V_STR && !strcmp(o, u.u.s);
                free(o);
                if (eq) { found = 1; break; }
            }
            if (!found) { free(raw); return crypto_reject(vm, p, "DataError", "Key operations and usage mismatch"), 1; }
        }
    }
    Obj *k = crypto_new_key(vm, "secret", "ChaCha20-Poly1305", -1, -1, raw, 32, extractable, usages);
    obj_set(k, "__fmt", v_str("jwk"));
    obj_set(k, "__ext", argv[3]);
    free(raw);
    promise_settle(vm, p, 1, v_obj(k));
    return 1;
}

/* ---------- w232: cSHAKE128/256 digest + KMAC128/256 (SP 800-185, pure C) ---------- */
static const char *const crypto_kmac_usage[] = { "sign", "verify", NULL };
static Value kmac_order_usages(VM *vm, Value usages) {
    (void)vm;
    Obj *a = obj_new(OBJ_ARRAY);
    if (usages.t == V_OBJ && usages.u.o && usages.u.o->type == OBJ_ARRAY) {
        for (int i = 0; crypto_kmac_usage[i]; i++) {
            for (int j = 0; j < usages.u.o->len; j++) {
                Value u = usages.u.o->items[j];
                if (u.t == V_STR && u.u.s && !strcmp(u.u.s, crypto_kmac_usage[i])) { array_push_raw(a, u); break; }
            }
        }
    }
    return v_obj(a);
}
static int cshake_digest_op(VM *vm, Obj *p, int argc, Value *argv, int is256) {
    (void)argc;
    Value olv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "outputLength") : v_undef();
    if (olv.t == V_UNDEF)
        return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'CShakeParams' because 'outputLength' is required in 'CShakeParams'."), 1;
    double ld = value_to_number(olv);
    if (ld != ld || (ld - ld) != 0)
        return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: outputLength in passed algorithm is not a finite number."), 1;
    if (ld < 0 || ld > 4294967295.0)
        return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: outputLength in passed algorithm is outside the expected range of 0 to 4294967295."), 1;
    unsigned int ol = (unsigned int)ld;
    if (ol != 0 && (ol % 8) != 0)
        return crypto_reject(vm, p, "NotSupportedError", "Invalid CShakeParams outputLength"), 1;
    unsigned char *cust = NULL; size_t cn = 0;
    Value cv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "customization") : v_undef();
    if (cv.t != V_UNDEF) {
        cust = crypto_bs_copy(cv, &cn);
        if (!cust) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: customization in passed algorithm is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."), 1;
        if (cn > 0) { free(cust); return crypto_reject(vm, p, "NotSupportedError", "Unsupported CShakeParams customization"), 1; }
    }
    size_t dn = 0; unsigned char *data = crypto_bs_copy(argv[1], &dn);
    if (!data) { free(cust); return crypto_reject(vm, p, "TypeError", "Failed to execute 'digest' on 'SubtleCrypto': 2nd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."), 1; }
    size_t obytes = (size_t)(ol / 8);
    unsigned char *ob = (unsigned char *)malloc(obytes ? obytes : 1);
    if (!ob) { free(data); free(cust); return crypto_reject(vm, p, "OperationError", "The operation failed for an operation-specific reason"), 1; }
    ks_sponge_xof(is256 ? 136 : 168, 24, 0x1F, data, dn, ob, obytes);
    free(data); free(cust);
    Value out = ab_from_bytes(vm, (const char *)ob, (int)obytes);
    free(ob);
    promise_settle(vm, p, 1, out);
    return 1;
}
static int kmac_generate_key(VM *vm, Obj *p, int argc, Value *argv, const char *name, int is256) {
    (void)argc;
    if (argv[2].t != V_OBJ || !argv[2].u.o || argv[2].u.o->type != OBJ_ARRAY)
        return crypto_reject(vm, p, "TypeError", "Failed to execute 'generateKey' on 'SubtleCrypto': 3rd argument cannot be converted to sequence."), 1;
    double ld = is256 ? 256.0 : 128.0;
    if (argv[0].t == V_OBJ) {
        Value lv = get_property(vm, argv[0], "length");
        if (lv.t != V_UNDEF) {
            ld = value_to_number(lv);
            if (ld != ld || (ld - ld) != 0)
                return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: length in passed algorithm is not a finite number."), 1;
            if (ld < 0 || ld > 4294967295.0)
                return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: length in passed algorithm is outside the expected range of 0 to 4294967295."), 1;
        }
    }
    unsigned int ub = (unsigned int)ld;
    if (ub < 32 || (ub % 8) != 0)
        return crypto_reject(vm, p, "NotSupportedError", "Invalid key length"), 1;
    if (ub > 134217728u)
        return crypto_reject(vm, p, "OperationError", "Out of memory"), 1;
    int bits = (int)ub;
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages_label(vm, argv[2], crypto_kmac_usage, name, 0, &usages, &ename, &emsg))
        return crypto_reject(vm, p, ename, emsg), 1;
    usages = kmac_order_usages(vm, usages);
    size_t n = (size_t)(bits / 8);
    unsigned char *rnd = (unsigned char *)malloc(n ? n : 1);
    if (!rnd) return crypto_reject(vm, p, "OperationError", "Out of memory"), 1;
    crypto_random_bytes(rnd, n);
    Obj *k = crypto_new_key(vm, "secret", name, -1, bits, rnd, n, value_to_bool(argv[1]), usages);
    free(rnd);
    promise_settle(vm, p, 1, v_obj(k));
    return 1;
}
static int kmac_export_jwk(VM *vm, Obj *p, Value keyv, const char *name, int is256) {
    (void)name;
    if (!crypto_key_valid(keyv)) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"), 1;
    if (!value_to_bool(get_property(vm, keyv, "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"), 1;
    size_t n = 0; unsigned char *raw = crypto_key_raw_copy(keyv, &n);
    if (!raw || n == 0) { free(raw); return crypto_reject(vm, p, "OperationError", "Invalid KMAC key"), 1; }
    Obj *jwk = obj_new(OBJ_OBJECT);
    obj_set(jwk, "key_ops", get_property(vm, keyv, "usages"));
    obj_set(jwk, "ext", v_bool(1));
    obj_set(jwk, "alg", v_str(is256 ? "K256" : "K128"));
    obj_set(jwk, "kty", v_str("oct"));
    char *b = rsa_b64url_enc(raw, n);
    obj_set(jwk, "k", v_str(b));
    free(b); free(raw);
    promise_settle(vm, p, 1, v_obj(jwk));
    return 1;
}
static int kmac_import_jwk(VM *vm, Obj *p, int argc, Value *argv, const char *name, int is256) {
    (void)argc;
    Value jv = argv[1];
    if (jv.t == V_NULL) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    if (jv.t != V_OBJ || !jv.u.o) return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 2nd argument cannot be converted to a dictionary"), 1;
    Value kty = get_property(vm, jv, "kty");
    if (kty.t == V_UNDEF) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    char *ktys = value_to_cstring(vm, kty);
    if (!ktys || strcmp(ktys, "oct")) { free(ktys); return crypto_reject(vm, p, "DataError", "Invalid JWK \"kty\" Parameter"), 1; }
    free(ktys);
    Value kv = get_property(vm, jv, "k");
    if (kv.t == V_UNDEF) return crypto_reject(vm, p, "DataError", "Invalid keyData"), 1;
    size_t n = 0; unsigned char *raw = NULL;
    if (kv.t == V_STR && kv.u.s) raw = rsa_b64url_dec(kv.u.s, &n);
    if (!raw || n < 4) { free(raw); return crypto_reject(vm, p, "NotSupportedError", "Invalid key length"), 1; }
    if (argv[2].t == V_OBJ) {
        Value lv = get_property(vm, argv[2], "length");
        if (lv.t != V_UNDEF) {
            double ld = value_to_number(lv);
            if (ld != ld || (ld - ld) != 0) { free(raw); return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: length in passed algorithm is not a finite number."), 1; }
            if (ld < 0 || ld > 4294967295.0) { free(raw); return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: length in passed algorithm is outside the expected range of 0 to 4294967295."), 1; }
            unsigned int ub = (unsigned int)ld;
            if (ub < 32 || (ub % 8) != 0) { free(raw); return crypto_reject(vm, p, "NotSupportedError", "Invalid key length"), 1; }
            if ((double)ub != (double)(n * 8)) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid key length"), 1; }
        }
    }
    const char *wantalg = is256 ? "K256" : "K128";
    Value av = get_property(vm, jv, "alg");
    if (av.t != V_UNDEF) {
        char *as = value_to_cstring(vm, av);
        if (!as || strcmp(as, wantalg)) { free(as); free(raw); return crypto_reject(vm, p, "DataError", "JWK \"alg\" does not match the requested algorithm"), 1; }
        free(as);
    }
    Value uv = get_property(vm, jv, "use");
    if (uv.t != V_UNDEF) {
        if (uv.t != V_STR || !uv.u.s || strcmp(uv.u.s, "sig")) { free(raw); return crypto_reject(vm, p, "DataError", "Invalid JWK \"use\" Parameter"), 1; }
    }
    int extractable = value_to_bool(argv[3]);
    Value ev = get_property(vm, jv, "ext");
    if (ev.t != V_UNDEF && !value_to_bool(ev) && extractable) { free(raw); return crypto_reject(vm, p, "DataError", "JWK \"ext\" Parameter and extractable mismatch"), 1; }
    Value opsv = get_property(vm, jv, "key_ops");
    if (opsv.t != V_UNDEF && (opsv.t != V_OBJ || !opsv.u.o || opsv.u.o->type != OBJ_ARRAY)) {
        free(raw); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': key_ops in 2nd argument cannot be converted to sequence."), 1;
    }
    if (argv[4].t != V_OBJ || !argv[4].u.o || argv[4].u.o->type != OBJ_ARRAY) {
        free(raw); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 5th argument cannot be converted to sequence."), 1;
    }
    Value usages = v_undef(); const char *ename = NULL, *emsg = NULL;
    if (!crypto_parse_usages_label(vm, argv[4], crypto_kmac_usage, name, 1, &usages, &ename, &emsg)) { free(raw); return crypto_reject(vm, p, ename, emsg), 1; }
    usages = kmac_order_usages(vm, usages);
    if (opsv.t == V_OBJ && opsv.u.o) {
        for (int i = 0; i < usages.u.o->len; i++) {
            Value u = usages.u.o->items[i];
            int found = 0;
            for (int j = 0; j < opsv.u.o->len; j++) {
                char *o = value_to_cstring(vm, opsv.u.o->items[j]);
                int eq = o && u.t == V_STR && !strcmp(o, u.u.s);
                free(o);
                if (eq) { found = 1; break; }
            }
            if (!found) { free(raw); return crypto_reject(vm, p, "DataError", "Key operations and usage mismatch"), 1; }
        }
    }
    Obj *k = crypto_new_key(vm, "secret", name, -1, (int)(n * 8), raw, n, extractable, usages);
    obj_set(k, "__fmt", v_str("jwk"));
    obj_set(k, "__ext", argv[3]);
    free(raw);
    promise_settle(vm, p, 1, v_obj(k));
    return 1;
}
static int kmac_sign_verify(VM *vm, Obj *p, int isverify, int argc, Value *argv, const char *name, int is256) {
    (void)argc;
    Value olv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "outputLength") : v_undef();
    if (olv.t == V_UNDEF)
        return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'KmacParams' because 'outputLength' is required in 'KmacParams'."), 1;
    double ld = value_to_number(olv);
    if (ld != ld || (ld - ld) != 0)
        return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: outputLength in passed algorithm is not a finite number."), 1;
    if (ld < 0 || ld > 4294967295.0)
        return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: outputLength in passed algorithm is outside the expected range of 0 to 4294967295."), 1;
    unsigned int ol = (unsigned int)ld;
    if (ol != 0 && (ol % 8) != 0)
        return crypto_reject(vm, p, "NotSupportedError", "Invalid KmacParams outputLength"), 1;
    unsigned char *cust = NULL; size_t cn = 0;
    Value cv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "customization") : v_undef();
    if (cv.t != V_UNDEF) {
        cust = crypto_bs_copy(cv, &cn);
        if (!cust) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: customization in passed algorithm is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."), 1;
        if (cn > 512) { free(cust); return crypto_reject(vm, p, "OperationError", "The operation failed for an operation-specific reason"), 1; }
    }
    const char *opname = isverify ? "verify" : "sign";
    if (!crypto_key_valid(argv[1])) {
        static char kbuf[160]; snprintf(kbuf, sizeof(kbuf), "Failed to execute '%s' on 'SubtleCrypto': 2nd argument is not of type CryptoKey.", opname);
        free(cust); return crypto_reject(vm, p, "TypeError", kbuf), 1;
    }
    if (!crypto_key_alg(vm, argv[1], name)) { free(cust); return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"), 1; }
    if (!crypto_key_has_usage(vm, argv[1], isverify ? "verify" : "sign")) { free(cust); return crypto_reject(vm, p, "InvalidAccessError", isverify ? "Unable to use this key to verify" : "Unable to use this key to sign"), 1; }
    size_t kn = 0; unsigned char *key = crypto_key_raw_copy(argv[1], &kn);
    if (!key || kn < 4) { free(key); free(cust); return crypto_reject(vm, p, "NotSupportedError", "Invalid key length"), 1; }
    if (kn > 512) { free(key); free(cust); return crypto_reject(vm, p, "OperationError", "The operation failed for an operation-specific reason"), 1; }
    unsigned char *sigbuf = NULL; size_t sn = 0;
    if (isverify) {
        sigbuf = crypto_bs_copy(argv[2], &sn);
        if (!sigbuf) { free(key); free(cust); return crypto_reject(vm, p, "TypeError", "Failed to execute 'verify' on 'SubtleCrypto': 3rd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."), 1; }
    }
    Value datav = isverify ? argv[3] : argv[2];
    size_t dn = 0; unsigned char *data = crypto_bs_copy(datav, &dn);
    if (!data) {
        free(sigbuf); free(key); free(cust);
        if (isverify) return crypto_reject(vm, p, "TypeError", "Failed to execute 'verify' on 'SubtleCrypto': 4th argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."), 1;
        return crypto_reject(vm, p, "TypeError", "Failed to execute 'sign' on 'SubtleCrypto': 3rd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."), 1;
    }
    size_t obytes = (size_t)(ol / 8);
    unsigned char *mac = (unsigned char *)malloc(obytes ? obytes : 1);
    if (!mac) { free(sigbuf); free(key); free(data); free(cust); return crypto_reject(vm, p, "OperationError", "The operation failed for an operation-specific reason"), 1; }
    ks_kmac_hash(is256, key, kn, data, dn, cust, cn, ol, mac);
    free(key); free(data); free(cust);
    if (!isverify) {
        Value out = ab_from_bytes(vm, (const char *)mac, (int)obytes);
        free(mac); promise_settle(vm, p, 1, out); return 1;
    }
    int ok = (sn == obytes);
    if (ok) { unsigned char diff = 0; for (size_t i = 0; i < obytes; i++) diff |= (unsigned char)(mac[i] ^ sigbuf[i]); ok = (diff == 0); }
    free(mac); free(sigbuf);
    promise_settle(vm, p, 1, v_bool(ok));
    return 1;
}
static Value crypto_subtle(VM *vm, Value thisv, int argc, Value *argv, int id) {
    Obj *p = promise_new(vm);
    if (!(thisv.t == V_OBJ && thisv.u.o && thisv.u.o->is_subtle)) return crypto_reject(vm, p, "TypeError", "Illegal invocation");
    static const char *const hmac_usage[] = { "sign", "verify", NULL };
    static const char *const aes_usage[] = { "encrypt", "decrypt", "wrapKey", "unwrapKey", NULL };
    static const char *const derive_usage[] = { "deriveBits", "deriveKey", NULL };
    if (id == B_SUBTLE_DIGEST) {
        if (argc < 2) return crypto_reject(vm, p, "TypeError", "Failed to execute 'digest' on 'SubtleCrypto': 2 arguments required");
        if (argv[0].t == V_OBJ && get_property(vm, argv[0], "name").t == V_UNDEF)
            return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'Algorithm' because 'name' is required in 'Algorithm'.");
        char *up = crypto_alg_upper(vm, argv[0]);
        if (!strcmp(up, "CSHAKE128") || !strcmp(up, "CSHAKE256")) {
            int is256_ = !strcmp(up, "CSHAKE256");
            free(up);
            cshake_digest_op(vm, p, argc, argv, is256_);
            return v_obj(p);
        }
        if (!strcmp(up, "KT128") || !strcmp(up, "KT256")) {
            int is256 = !strcmp(up, "KT256");
            free(up);
            Value olv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "outputLength") : v_undef();
            if (olv.t == V_UNDEF)
                return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'KangarooTwelveParams' because 'outputLength' is required in 'KangarooTwelveParams'.");
            double ld = value_to_number(olv);
            if (ld != ld || (ld - ld) != 0)
                return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: outputLength in passed algorithm is not a finite number.");
            if (ld < 0 || ld > 4294967295.0)
                return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: outputLength in passed algorithm is outside the expected range of 0 to 4294967295.");
            unsigned int ol = (unsigned int)ld;
            if (ol == 0 || (ol % 8) != 0)
                return crypto_reject(vm, p, "OperationError", "Invalid KangarooTwelveParams outputLength");
            size_t obytes = (size_t)(ol / 8);
            unsigned char *cust = NULL; size_t cn = 0;
            Value cv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "customization") : v_undef();
            if (cv.t != V_UNDEF) {
                cust = crypto_bs_copy(cv, &cn);
                if (!cust) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: customization in passed algorithm is not instance of ArrayBuffer, Buffer, TypedArray, or DataView.");
                if (cn > 512) { free(cust); return crypto_reject(vm, p, "OperationError", "KangarooTwelveParams.customization must be at most 512 bytes"); }
            }
            size_t dn = 0; unsigned char *data = crypto_bs_copy(argv[1], &dn);
            if (!data) { free(cust); return crypto_reject(vm, p, "TypeError", "Failed to execute 'digest' on 'SubtleCrypto': 2nd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."); }
            unsigned char *ob = (unsigned char *)malloc(obytes ? obytes : 1);
            if (!ob || !kt_hash(is256, data, dn, cust, cn, ob, obytes)) {
                free(ob); free(data); free(cust);
                return crypto_reject(vm, p, "OperationError", "The operation failed for an operation-specific reason");
            }
            free(data); free(cust);
            Value out = ab_from_bytes(vm, (const char *)ob, (int)obytes);
            free(ob);
            promise_settle(vm, p, 1, out);
            return v_obj(p);
        }
        int w = crypto_hash_id(up); free(up);
        if (w < 0) return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name");
        size_t n = 0; unsigned char *data = crypto_bs_copy(argv[1], &n);
        if (!data) return crypto_reject(vm, p, "TypeError", "Failed to execute 'digest' on 'SubtleCrypto': 2nd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView.");
        unsigned char dig[64]; size_t dlen = 0;
        crypto_hash_bytes(w, data, n, dig, &dlen);
        free(data);
        Value out = ab_from_bytes(vm, (const char *)dig, (int)dlen);
        promise_settle(vm, p, 1, out);
        return v_obj(p);
    }
    if (id == B_SUBTLE_GENKEY) {
        if (argc < 3) return crypto_reject(vm, p, "TypeError", "Failed to execute 'generateKey' on 'SubtleCrypto': 3 arguments required");
        if (argv[0].t == V_OBJ && get_property(vm, argv[0], "name").t == V_UNDEF)
            return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'Algorithm' because 'name' is required in 'Algorithm'.");
        char *alg = crypto_alg_upper(vm, argv[0]);
        int extractable = value_to_bool(argv[1]);
        const char *ename = NULL, *emsg = NULL;
        if (!strcmp(alg, "KMAC128") || !strcmp(alg, "KMAC256")) {
            int is256_ = !strcmp(alg, "KMAC256");
            kmac_generate_key(vm, p, argc, argv, is256_ ? "KMAC256" : "KMAC128", is256_);
            free(alg); return v_obj(p);
        }
        if (!strcmp(alg, "CHACHA20-POLY1305")) {
            if (argv[2].t != V_OBJ || !argv[2].u.o || argv[2].u.o->type != OBJ_ARRAY) { free(alg); return crypto_reject(vm, p, "TypeError", "Failed to execute 'generateKey' on 'SubtleCrypto': 3rd argument cannot be converted to sequence."); }
            Value usages = v_undef();
            if (!crypto_parse_usages_label(vm, argv[2], crypto_chacha_usage, "ChaCha20-Poly1305", 0, &usages, &ename, &emsg)) { free(alg); return crypto_reject(vm, p, ename, emsg); }
            usages = chacha_order_usages(vm, usages);
            unsigned char rnd[32]; crypto_random_bytes(rnd, 32);
            Obj *k = crypto_new_key(vm, "secret", "ChaCha20-Poly1305", -1, -1, rnd, 32, extractable, usages);
            free(alg); promise_settle(vm, p, 1, v_obj(k)); return v_obj(p);
        }
        if (!strcmp(alg, "HMAC")) {
            Value hv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "hash") : v_undef();
            if (hv.t == V_UNDEF) { free(alg); return crypto_reject(vm, p, "TypeError", "HmacKeyGenParams.hash is required"); }
            char canon[16]; int hw = crypto_hash_from_value(vm, hv, canon);
            if (hw < 0) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"); }
            int bits = crypto_hash_block_bits(hw);
            if (argv[0].t == V_OBJ) {
                Value lv = get_property(vm, argv[0], "length");
                if (hw >= 4 && (lv.t == V_UNDEF || lv.t == V_NULL)) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Explicit algorithm length member is required"); }
                if (lv.t != V_UNDEF && lv.t != V_NULL) {
                    double dn = value_to_number(lv);
                    if (!(dn >= 0) || dn != (double)(int)dn) { free(alg); return crypto_reject(vm, p, "OperationError", "HmacKeyGenParams.length is invalid"); }
                    bits = (int)dn;
                }
            }
            if (bits <= 0) { free(alg); return crypto_reject(vm, p, "OperationError", "HmacKeyGenParams.length cannot be 0"); }
            Value usages = v_undef();
            if (!crypto_parse_usages(vm, argv[2], hmac_usage, 0, &usages, &ename, &emsg)) { free(alg); return crypto_reject(vm, p, ename, emsg); }
            size_t n = (size_t)((bits + 7) / 8);
            unsigned char *rnd = (unsigned char *)malloc(n ? n : 1);
            if (!rnd) { free(alg); return crypto_reject(vm, p, "OperationError", "Out of memory"); }
            crypto_random_bytes(rnd, n);
            Obj *k = crypto_new_key(vm, "secret", "HMAC", hw, bits, rnd, n, extractable, usages);
            free(rnd); free(alg);
            promise_settle(vm, p, 1, v_obj(k));
            return v_obj(p);
        }
        if (!strcmp(alg, "AES-KW")) {
            Value lv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "length") : v_undef();
            if (lv.t == V_UNDEF) { free(alg); return crypto_reject(vm, p, "TypeError", "AesKeyGenParams.length is required"); }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(alg); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256 bits"); }
            Value usages = v_undef();
            if (!crypto_parse_usages_label(vm, argv[2], crypto_aes_kw_usage, "AES-KW", 0, &usages, &ename, &emsg)) { free(alg); return crypto_reject(vm, p, ename, emsg); }
            size_t n = (size_t)(bits / 8);
            unsigned char rnd[32]; crypto_random_bytes(rnd, n);
            Obj *k = crypto_new_key(vm, "secret", "AES-KW", -1, bits, rnd, n, extractable, usages);
            free(alg);
            promise_settle(vm, p, 1, v_obj(k));
            return v_obj(p);
        }
        if (!strcmp(alg, "AES-GCM") || !strcmp(alg, "AES-CBC") || !strcmp(alg, "AES-CTR")) {
            Value lv = argv[0].t == V_OBJ ? get_property(vm, argv[0], "length") : v_undef();
            if (lv.t == V_UNDEF) { free(alg); return crypto_reject(vm, p, "TypeError", "AesKeyGenParams.length is required"); }
            int bits = (int)value_to_number(lv);
            if (!(bits == 128 || bits == 192 || bits == 256)) { free(alg); return crypto_reject(vm, p, "OperationError", "AES-GCM key length must be 128, 192, or 256"); }
            Value usages = v_undef();
            if (!crypto_parse_usages(vm, argv[2], aes_usage, 0, &usages, &ename, &emsg)) { free(alg); return crypto_reject(vm, p, ename, emsg); }
            size_t n = (size_t)(bits / 8);
            unsigned char rnd[32]; crypto_random_bytes(rnd, n);
            Obj *k = crypto_new_key(vm, "secret", alg, -1, bits, rnd, n, extractable, usages);
            free(alg);
            promise_settle(vm, p, 1, v_obj(k));
            return v_obj(p);
        }
        if (!strcmp(alg, "X25519")) { if (x25519_generate_key(vm, p, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "X448")) { if (x448_generate_key(vm, p, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "ED25519")) { if (ed_generate_key(vm, p, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "ED448")) { if (ed448_generate_key(vm, p, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "ECDSA") || !strcmp(alg, "ECDH")) { if (ec_generate_key(vm, p, argc, argv, alg)) return v_obj(p); }
        if (rsa_alg_kind_upper(alg) >= 0) { if (rsa_generate_key(vm, p, argc, argv, alg)) return v_obj(p); }
        free(alg);
        return crypto_reject(vm, p, "NotSupportedError", "Unsupported key generation algorithm");
    }
    if (id == B_SUBTLE_IMPORT) {
        if (argc < 5) return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 5 arguments required");
        if (argv[2].t == V_OBJ && get_property(vm, argv[2], "name").t == V_UNDEF)
            return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'Algorithm' because 'name' is required in 'Algorithm'.");
        char *fmt = value_to_cstring(vm, argv[0]);
        char *alg = crypto_alg_upper(vm, argv[2]);
        int extractable = value_to_bool(argv[3]);
        int fk = crypto_format_kind(fmt);
        if (fk == 0) { free(fmt); free(alg); return crypto_reject(vm, p, "TypeError", "Invalid KeyFormat enum value"); }
        if (!strcmp(alg, "CHACHA20-POLY1305")) {
            if (!strcmp(fmt, "jwk")) { chacha_import_jwk(vm, p, argc, argv, alg); return v_obj(p); }
            if (argv[4].t != V_OBJ || !argv[4].u.o || argv[4].u.o->type != OBJ_ARRAY) { free(fmt); free(alg); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 5th argument cannot be converted to sequence."); }
            for (int ui = 0; ui < argv[4].u.o->len; ui++) {
                char *u0 = value_to_cstring(vm, argv[4].u.o->items[ui]);
                int ok0 = u0 && crypto_usage_allowed(u0, crypto_chacha_usage);
                free(u0);
                if (!ok0) { free(fmt); free(alg); return crypto_reject(vm, p, "SyntaxError", "Unsupported key usage for ChaCha20-Poly1305 key"); }
            }
            static char cbuf[128]; snprintf(cbuf, sizeof(cbuf), "Unable to import ChaCha20-Poly1305 using %s format", fmt);
            free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", cbuf);
        }
        if (!strcmp(alg, "KMAC128") || !strcmp(alg, "KMAC256")) {
            int is256_ = !strcmp(alg, "KMAC256");
            const char *kname = is256_ ? "KMAC256" : "KMAC128";
            if (!strcmp(fmt, "jwk")) { kmac_import_jwk(vm, p, argc, argv, kname, is256_); free(fmt); free(alg); return v_obj(p); }
            if (argv[4].t != V_OBJ || !argv[4].u.o || argv[4].u.o->type != OBJ_ARRAY) { free(fmt); free(alg); return crypto_reject(vm, p, "TypeError", "Failed to execute 'importKey' on 'SubtleCrypto': 5th argument cannot be converted to sequence."); }
            for (int ui = 0; ui < argv[4].u.o->len; ui++) {
                char *u0 = value_to_cstring(vm, argv[4].u.o->items[ui]);
                int ok0 = u0 && crypto_usage_allowed(u0, crypto_kmac_usage);
                free(u0);
                if (!ok0) { static char ubuf[128]; snprintf(ubuf, sizeof(ubuf), "Unsupported key usage for %s key", kname); free(fmt); free(alg); return crypto_reject(vm, p, "SyntaxError", ubuf); }
            }
            static char kbuf[128]; snprintf(kbuf, sizeof(kbuf), "Unable to import %s using %s format", kname, fmt);
            free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", kbuf);
        }
        if (!strcmp(fmt, "jwk") && !strcmp(alg, "AES-KW")) { aeskw_import_jwk(vm, p, argc, argv, alg); return v_obj(p); }
        if (!strcmp(fmt, "jwk") && (!strcmp(alg, "AES-GCM") || !strcmp(alg, "AES-CBC") || !strcmp(alg, "AES-CTR") || !strcmp(alg, "HMAC"))) { secret_import_jwk(vm, p, argc, argv, fmt, alg); return v_obj(p); }
        if (!strcmp(alg, "X25519")) { if (x25519_import_any(vm, p, argc, argv, fmt, alg)) return v_obj(p); }
        if (!strcmp(alg, "X448")) { if (x448_import_any(vm, p, argc, argv, fmt, alg)) return v_obj(p); }
        if (!strcmp(alg, "ED25519")) { if (ed_import_any(vm, p, argc, argv, fmt, alg)) return v_obj(p); }
        if (!strcmp(alg, "ED448")) { if (ed448_import_any(vm, p, argc, argv, fmt, alg)) return v_obj(p); }
        if (!strcmp(alg, "ECDSA") || !strcmp(alg, "ECDH")) { if (ec_import_any(vm, p, argc, argv, fmt, alg)) return v_obj(p); }
        if (!strcmp(fmt, "jwk")) { if (rsa_import_jwk(vm, p, argc, argv, fmt, alg)) return v_obj(p); }
        if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8")) { if (rsa_import_der(vm, p, argc, argv, fmt, alg)) return v_obj(p); }
        if (fk != 1) { free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported key import format"); }
        const char *ename = NULL, *emsg = NULL;
        size_t n = 0; unsigned char *raw = crypto_bs_copy(argv[1], &n);
        if (!raw) { free(fmt); free(alg); return crypto_reject(vm, p, "TypeError", "keyData is not a BufferSource"); }
        int hw = -1, bits = (int)(n * 8); Value usages = v_undef();
        if (!strcmp(alg, "HMAC")) {
            Value hv = argv[2].t == V_OBJ ? get_property(vm, argv[2], "hash") : v_undef();
            if (hv.t == V_UNDEF) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, "TypeError", "HmacImportParams.hash is required"); }
            char canon[16]; hw = crypto_hash_from_value(vm, hv, canon);
            if (hw < 0) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"); }
            Value lv0 = argv[2].t == V_OBJ ? get_property(vm, argv[2], "length") : v_undef();
            int has_lv0 = (lv0.t != V_UNDEF && lv0.t != V_NULL);
            int req0 = has_lv0 ? (int)value_to_number(lv0) : 0;
            if (has_lv0 && req0 == 0) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "HmacImportParams.length cannot be 0"); }
            if (n == 0) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "Zero-length key is not supported"); }
            if (has_lv0) {
                if (req0 != (int)(n * 8)) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "Invalid key length"); }
                bits = req0;
            }
            if (!crypto_parse_usages(vm, argv[4], hmac_usage, 0, &usages, &ename, &emsg)) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, ename, emsg); }
        } else if (!strcmp(alg, "AES-GCM") || !strcmp(alg, "AES-CBC") || !strcmp(alg, "AES-CTR")) {
            if (!(n == 16 || n == 24 || n == 32)) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "Invalid key length"); }
            if (!crypto_parse_usages(vm, argv[4], aes_usage, 0, &usages, &ename, &emsg)) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, ename, emsg); }
        } else if (!strcmp(alg, "AES-KW")) {
            if (!(n == 16 || n == 24 || n == 32)) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, "DataError", "Invalid key length"); }
            if (!crypto_parse_usages_label(vm, argv[4], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, ename, emsg); }
        } else if (!strcmp(alg, "PBKDF2") || !strcmp(alg, "HKDF")) {
            if (!crypto_parse_usages(vm, argv[4], derive_usage, 0, &usages, &ename, &emsg)) { free(raw); free(fmt); free(alg); return crypto_reject(vm, p, ename, emsg); }
        } else {
            free(raw); free(fmt); free(alg);
            return crypto_reject(vm, p, "NotSupportedError", "Unsupported import algorithm");
        }
        Obj *k = crypto_new_key(vm, "secret", alg, hw, bits, raw, n, extractable, usages);
        obj_set(k, "__fmt", v_str(fmt));
        obj_set(k, "__ext", argv[3]);
        free(raw); free(fmt); free(alg);
        promise_settle(vm, p, 1, v_obj(k));
        return v_obj(p);
    }
    if (id == B_SUBTLE_EXPORT) {
        if (argc < 2) return crypto_reject(vm, p, "TypeError", "Failed to execute 'exportKey' on 'SubtleCrypto': 2 arguments required");
        char *fmt = value_to_cstring(vm, argv[0]);
        int fk = crypto_format_kind(fmt);
        if (fk == 0) { free(fmt); return crypto_reject(vm, p, "TypeError", "Invalid KeyFormat enum value"); }
        if (crypto_key_valid(argv[1]) && (crypto_key_alg(vm, argv[1], "KMAC128") || crypto_key_alg(vm, argv[1], "KMAC256"))) {
            int is256_ = crypto_key_alg(vm, argv[1], "KMAC256");
            const char *kname = is256_ ? "KMAC256" : "KMAC128";
            if (!value_to_bool(get_property(vm, argv[1], "extractable"))) { free(fmt); return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"); }
            if (!strcmp(fmt, "jwk")) { kmac_export_jwk(vm, p, argv[1], kname, is256_); free(fmt); return v_obj(p); }
            static char mbuf[128]; snprintf(mbuf, sizeof(mbuf), "Unable to export %s secret key using %s format", kname, fmt);
            free(fmt); return crypto_reject(vm, p, "NotSupportedError", mbuf);
        }
        if (crypto_key_valid(argv[1]) && crypto_key_alg(vm, argv[1], "CHACHA20-POLY1305")) {
            if (!value_to_bool(get_property(vm, argv[1], "extractable"))) { free(fmt); return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"); }
            if (!strcmp(fmt, "jwk")) { if (chacha_export_jwk(vm, p, argv[1], fmt)) return v_obj(p); }
            static char cbuf[128]; snprintf(cbuf, sizeof(cbuf), "Unable to export ChaCha20-Poly1305 secret key using %s format", fmt);
            free(fmt); return crypto_reject(vm, p, "NotSupportedError", cbuf);
        }
        { int ek_, ec_, ep_, edp_, exp_, exp448_, ed448p_; int isec_ = crypto_key_valid(argv[1]) && ec_key_info(vm, argv[1], &ek_, &ec_, &ep_);
          int ised_ = crypto_key_valid(argv[1]) && ed_key_info(vm, argv[1], &edp_);
          int ised448_ = crypto_key_valid(argv[1]) && ed448_key_info(vm, argv[1], &ed448p_);
          int isx_ = crypto_key_valid(argv[1]) && x25519_key_info(vm, argv[1], &exp_);
          int isx448_ = crypto_key_valid(argv[1]) && x448_key_info(vm, argv[1], &exp448_);
          if (!strcmp(fmt, "jwk")) { if (crypto_key_alg(vm, argv[1], "AES-KW")) { if (aeskw_export_jwk(vm, p, argv[1], xstrdup(fmt))) return v_obj(p); } else if (crypto_key_alg(vm, argv[1], "AES-GCM")) { if (secret_export_jwk(vm, p, argv[1], xstrdup(fmt), "AES-GCM")) return v_obj(p); } else if (crypto_key_alg(vm, argv[1], "AES-CBC")) { if (secret_export_jwk(vm, p, argv[1], xstrdup(fmt), "AES-CBC")) return v_obj(p); } else if (crypto_key_alg(vm, argv[1], "AES-CTR")) { if (secret_export_jwk(vm, p, argv[1], xstrdup(fmt), "AES-CTR")) return v_obj(p); } else if (crypto_key_alg(vm, argv[1], "HMAC")) { if (secret_export_jwk(vm, p, argv[1], xstrdup(fmt), "HMAC")) return v_obj(p); } else if (isx448_) { if (x448_export_jwk(vm, p, argv[1], fmt)) return v_obj(p); } else if (isx_) { if (x25519_export_jwk(vm, p, argv[1], fmt)) return v_obj(p); } else if (ised_) { if (ed_export_jwk(vm, p, argv[1], fmt)) return v_obj(p); } else if (ised448_) { if (ed448_export_jwk(vm, p, argv[1], fmt)) return v_obj(p); } else if (isec_) { if (ec_export_jwk(vm, p, argv[1], fmt)) return v_obj(p); } else if (rsa_export_jwk(vm, p, argv[1], fmt)) return v_obj(p); }
          if (!strcmp(fmt, "spki") || !strcmp(fmt, "pkcs8")) { if (isx448_) { if (x448_export_der(vm, p, argv[1], fmt)) return v_obj(p); } else if (isx_) { if (x25519_export_der(vm, p, argv[1], fmt)) return v_obj(p); } else if (ised_) { if (ed_export_der(vm, p, argv[1], fmt)) return v_obj(p); } else if (ised448_) { if (ed448_export_der(vm, p, argv[1], fmt)) return v_obj(p); } else if (isec_) { if (ec_export_der(vm, p, argv[1], fmt)) return v_obj(p); } else if (rsa_export_der(vm, p, argv[1], fmt)) return v_obj(p); }
          if (fk == 1) { char *fd_ = xstrdup(fmt); if (isx448_ && x448_export_raw(vm, p, argv[1], fd_)) return v_obj(p); if (isx_ && x25519_export_raw(vm, p, argv[1], fd_)) return v_obj(p); if (ised_ && ed_export_raw(vm, p, argv[1], fd_)) return v_obj(p); if (ised448_ && ed448_export_raw(vm, p, argv[1], fd_)) return v_obj(p); if (!ised_ && !ised448_ && !isx_ && !isx448_) { char *fd2_ = xstrdup(fmt); if (ec_export_raw(vm, p, argv[1], fd2_)) return v_obj(p); } }
        }
        if (fk != 1) { free(fmt); return crypto_reject(vm, p, "NotSupportedError", "Unsupported key export format"); }
        free(fmt);
        if (!crypto_key_valid(argv[1])) return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey");
        if (!value_to_bool(get_property(vm, argv[1], "extractable"))) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable");
        size_t n = 0; unsigned char *raw = crypto_key_raw_copy(argv[1], &n);
        if (!raw) return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable");
        Value out = ab_from_bytes(vm, (const char *)raw, (int)n); free(raw);
        promise_settle(vm, p, 1, out);
        return v_obj(p);
    }
    if (id == B_SUBTLE_SIGN || id == B_SUBTLE_VERIFY) {
        int isverify = id == B_SUBTLE_VERIFY;
        if (argc < (isverify ? 4 : 3)) return crypto_reject(vm, p, "TypeError", isverify ? "Failed to execute 'verify' on 'SubtleCrypto': 4 arguments required" : "Failed to execute 'sign' on 'SubtleCrypto': 3 arguments required");
        int no_name_ = (argv[0].t == V_OBJ && get_property(vm, argv[0], "name").t == V_UNDEF);
        char *alg = crypto_alg_upper(vm, argv[0]);
        if (no_name_) {
            if (!crypto_key_valid(argv[1])) {
                static char nb[160]; snprintf(nb, sizeof(nb), "Failed to execute '%s' on 'SubtleCrypto': 2nd argument is not of type CryptoKey.", isverify ? "verify" : "sign");
                free(alg); return crypto_reject(vm, p, "TypeError", nb);
            }
            free(alg); return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'Algorithm' because 'name' is required in 'Algorithm'.");
        }
        if (!strcmp(alg, "ED25519")) { if (ed_sign_verify_op(vm, p, isverify, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "ED448")) { if (ed448_sign_verify_op(vm, p, isverify, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "ECDSA")) { if (ec_ecdsa_sign_verify(vm, p, isverify, argc, argv, alg)) return v_obj(p); }
        if (rsa_alg_kind_upper(alg) >= 0) { if (rsa_sign_verify_op(vm, p, isverify, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "KMAC128") || !strcmp(alg, "KMAC256")) {
            int is256_ = !strcmp(alg, "KMAC256");
            kmac_sign_verify(vm, p, isverify, argc, argv, is256_ ? "KMAC256" : "KMAC128", is256_);
            free(alg); return v_obj(p);
        }
        if (strcmp(alg, "HMAC")) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported signing algorithm"); }
        free(alg);
        if (!crypto_key_alg(vm, argv[1], "HMAC")) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch");
        if (!crypto_key_has_usage(vm, argv[1], isverify ? "verify" : "sign")) return crypto_reject(vm, p, "InvalidAccessError", isverify ? "Unable to use this key to verify" : "Unable to use this key to sign");
        int hw = crypto_key_hash_id(vm, argv[1]);
        if (hw < 0) return crypto_reject(vm, p, "OperationError", "Invalid HMAC key hash");
        size_t kn = 0; unsigned char *key = crypto_key_raw_copy(argv[1], &kn);
        if (!key || kn == 0) { free(key); return crypto_reject(vm, p, "OperationError", "Invalid HMAC key"); }
        Value datav = isverify ? argv[3] : argv[2];
        size_t dn = 0; unsigned char *data = crypto_bs_copy(datav, &dn);
        if (!data) { free(key); return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"); }
        unsigned char mac[64]; size_t mlen = 0;
        hmac_hash(hw, key, kn, data, dn, mac, &mlen);
        free(key); free(data);
        if (!isverify) {
            Value out = ab_from_bytes(vm, (const char *)mac, (int)mlen); promise_settle(vm, p, 1, out); return v_obj(p);
        }
        size_t sn = 0; unsigned char *sig = crypto_bs_copy(argv[2], &sn);
        if (!sig) { return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"); }
        int ok = (sn == mlen);
        if (ok) { unsigned char diff = 0; for (size_t i = 0; i < mlen; i++) diff |= (unsigned char)(sig[i] ^ mac[i]); ok = (diff == 0); }
        free(sig);
        promise_settle(vm, p, 1, v_bool(ok));
        return v_obj(p);
    }
    if (id == B_SUBTLE_ENC || id == B_SUBTLE_DEC) {
        int isdec = id == B_SUBTLE_DEC;
        if (argc < 3) return crypto_reject(vm, p, "TypeError", isdec ? "Failed to execute 'decrypt' on 'SubtleCrypto': 3 arguments required" : "Failed to execute 'encrypt' on 'SubtleCrypto': 3 arguments required");
        char *alg = crypto_alg_upper(vm, argv[0]);
        if (!strcmp(alg, "RSA-OAEP")) { if (rsa_oaep_op(vm, p, isdec, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "CHACHA20-POLY1305")) {
            if (!crypto_key_alg(vm, argv[1], alg)) { free(alg); return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"); }
            if (!crypto_key_has_usage(vm, argv[1], isdec ? "decrypt" : "encrypt")) { free(alg); return crypto_reject(vm, p, "InvalidAccessError", isdec ? "Unable to use this key to decrypt" : "Unable to use this key to encrypt"); }
            size_t kn = 0; unsigned char *keyp = crypto_key_raw_copy(argv[1], &kn);
            if (!keyp || kn != 32) { free(keyp); free(alg); return crypto_reject(vm, p, "OperationError", "Invalid ChaCha20-Poly1305 key"); }
            unsigned char key[32]; memcpy(key, keyp, 32); free(keyp);
            unsigned char iv[12]; unsigned char *aad = NULL; size_t aadn = 0; const char *ename = NULL, *emsg = NULL;
            if (!crypto_chacha_parse(vm, argv[0], iv, &aad, &aadn, &ename, &emsg)) { free(alg); return crypto_reject(vm, p, ename, emsg); }
            size_t dn = 0; unsigned char *data = crypto_bs_copy(argv[2], &dn);
            if (!data) { free(aad); free(alg); return crypto_reject(vm, p, "TypeError", isdec ? "Failed to execute 'decrypt' on 'SubtleCrypto': 3rd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView." : "Failed to execute 'encrypt' on 'SubtleCrypto': 3rd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView."); }
            size_t on = 0; unsigned char *out = NULL;
            if (!isdec) out = crypto_chacha_encrypt(key, iv, aad, aadn, data, dn, &on);
            else out = crypto_chacha_decrypt(key, iv, aad, aadn, data, dn, &on, &ename, &emsg);
            free(aad); free(data); free(alg);
            if (!out) return crypto_reject(vm, p, ename ? ename : "OperationError", emsg ? emsg : "The operation failed for an operation-specific reason");
            Value res = ab_from_bytes(vm, (const char *)out, (int)on); free(out);
            promise_settle(vm, p, 1, res); return v_obj(p);
        }
        if (!strcmp(alg, "AES-KW") || !strcmp(alg, "X448")) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"); }
        int algkind = !strcmp(alg, "AES-GCM") ? 0 : !strcmp(alg, "AES-CBC") ? 1 : !strcmp(alg, "AES-CTR") ? 2 : -1;
        if (algkind < 0) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported encryption algorithm"); }
        if (!crypto_key_alg(vm, argv[1], alg)) { free(alg); return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"); }
        if (!crypto_key_has_usage(vm, argv[1], isdec ? "decrypt" : "encrypt")) { free(alg); return crypto_reject(vm, p, "InvalidAccessError", isdec ? "Unable to use this key to decrypt" : "Unable to use this key to encrypt"); }
        size_t kn = 0; if (!crypto_aes_key_len(argv[1], &kn)) { free(alg); return crypto_reject(vm, p, "OperationError", "Invalid AES key length"); }
        unsigned char *key = crypto_key_raw_copy(argv[1], &kn);
        if (!key || !(kn == 16 || kn == 24 || kn == 32)) { free(key); free(alg); return crypto_reject(vm, p, "OperationError", "Invalid AES key"); }
        const char *ename = NULL, *emsg = NULL;
        size_t dn = 0; unsigned char *data = crypto_bs_copy(argv[2], &dn);
        if (!data) { free(key); free(alg); return crypto_reject(vm, p, "TypeError", "The provided value is not of type 'BufferSource'"); }
        size_t on = 0; unsigned char *out = NULL;
        if (algkind == 0) {
            unsigned char *iv = NULL, *aad = NULL; size_t ivn = 0, aadn = 0; int taglen = 16;
            if (!crypto_gcm_parse(vm, argv[0], &iv, &ivn, &aad, &aadn, &taglen, &ename, &emsg)) { free(key); free(alg); free(data); return crypto_reject(vm, p, ename, emsg); }
            if (!isdec) out = crypto_gcm_encrypt(key, kn, iv, ivn, aad, aadn, taglen, data, dn, &on);
            else out = crypto_gcm_decrypt(key, kn, iv, ivn, aad, aadn, taglen, data, dn, &on, &ename, &emsg);
            free(iv); free(aad);
        } else if (algkind == 1) {
            if (argv[0].t != V_OBJ) { ename = "TypeError"; emsg = "AES-CBC algorithm parameters are required"; }
            else {
                Value ivv = get_property(vm, argv[0], "iv");
                if (ivv.t == V_UNDEF) { ename = "TypeError"; emsg = "AesCbcParams.iv is required"; }
                else {
                    size_t ivn = 0; unsigned char *iv = crypto_bs_copy(ivv, &ivn);
                    if (!iv) { ename = "TypeError"; emsg = "AES-CBC iv is not a BufferSource"; }
                    else if (ivn != 16) { ename = "OperationError"; emsg = "AES-CBC iv must be 16 bytes"; free(iv); iv = NULL; }
                    if (!ename) out = crypto_aes_cbc_run(key, kn, iv, data, dn, isdec, 1, &on, &ename, &emsg);
                    free(iv);
                }
            }
        } else {
            if (argv[0].t != V_OBJ) { ename = "TypeError"; emsg = "AES-CTR algorithm parameters are required"; }
            else {
                Value cv = get_property(vm, argv[0], "counter");
                if (cv.t == V_UNDEF) { ename = "TypeError"; emsg = "AesCtrParams.counter is required"; }
                else {
                    size_t cn = 0; unsigned char *ctr = crypto_bs_copy(cv, &cn);
                    if (!ctr) { ename = "TypeError"; emsg = "AES-CTR counter is not a BufferSource"; }
                    else if (cn != 16) { ename = "OperationError"; emsg = "AES-CTR counter must be 16 bytes"; free(ctr); ctr = NULL; }
                    int cbits = 128;
                    if (!ename) {
                        Value lv = get_property(vm, argv[0], "length");
                        if (lv.t != V_UNDEF && lv.t != V_NULL) {
                            double ld = value_to_number(lv);
                            if (!(ld >= 1) || ld != (double)(int)ld || ld > 128) { ename = "OperationError"; emsg = "AES-CTR counterLength must be between 1 and 128"; }
                            else cbits = (int)ld;
                        }
                    }
                    if (!ename) out = crypto_aes_ctr_run(key, kn, ctr, cn, cbits, data, dn, &on, &ename, &emsg);
                    free(ctr);
                }
            }
        }
        free(key); free(alg); free(data);
        if (!out) return crypto_reject(vm, p, ename ? ename : "OperationError", emsg ? emsg : "AES operation failed");
        Value res = ab_from_bytes(vm, (const char *)out, (int)on); free(out);
        promise_settle(vm, p, 1, res);
        return v_obj(p);
    }
    if (id == B_SUBTLE_DERIVE || id == B_SUBTLE_DERIVEKEY) {
        int iskey = id == B_SUBTLE_DERIVEKEY;
        if (argc < (iskey ? 5 : 3)) return crypto_reject(vm, p, "TypeError", iskey ? "Failed to execute 'deriveKey' on 'SubtleCrypto': 5 arguments required" : "Failed to execute 'deriveBits' on 'SubtleCrypto': 3 arguments required");
        char *alg = crypto_alg_upper(vm, argv[0]);
        if (!strcmp(alg, "X25519")) { if (x25519_derive_op(vm, p, iskey, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "X448")) { if (x448_derive_op(vm, p, iskey, argc, argv, alg)) return v_obj(p); }
        if (!strcmp(alg, "ECDH")) { if (ec_ecdh_op(vm, p, iskey, argc, argv, alg)) return v_obj(p); }
        if (strcmp(alg, "PBKDF2") && strcmp(alg, "HKDF")) { free(alg); return crypto_reject(vm, p, "NotSupportedError", "Unsupported key derivation algorithm"); }
        int is_hkdf = !strcmp(alg, "HKDF");
        free(alg);
        if (is_hkdf) {
            if (!crypto_key_alg(vm, argv[1], "HKDF")) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch");
            if (!crypto_key_has_usage(vm, argv[1], iskey ? "deriveKey" : "deriveBits")) return crypto_reject(vm, p, "InvalidAccessError", iskey ? "Unable to use this key to deriveKey" : "Unable to use this key to deriveBits");
            if (argv[0].t != V_OBJ) return crypto_reject(vm, p, "TypeError", "HKDF algorithm parameters are required");
            Value hv = get_property(vm, argv[0], "hash");
            if (hv.t == V_UNDEF) return crypto_reject(vm, p, "TypeError", "HkdfParams.hash is required");
            char canon[16]; int hw = crypto_hash_from_value(vm, hv, canon);
            if (hw < 0) return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name");
            size_t saltn = 0, infon = 0;
            unsigned char *salt = NULL, *info = NULL;
            Value saltv = get_property(vm, argv[0], "salt");
            if (saltv.t != V_UNDEF && saltv.t != V_NULL) { salt = crypto_bs_copy(saltv, &saltn); if (!salt) return crypto_reject(vm, p, "TypeError", "HKDF salt is not a BufferSource"); }
            Value infov = get_property(vm, argv[0], "info");
            if (infov.t != V_UNDEF && infov.t != V_NULL) { info = crypto_bs_copy(infov, &infon); if (!info) { free(salt); return crypto_reject(vm, p, "TypeError", "HKDF info is not a BufferSource"); } }
            size_t kn = 0; unsigned char *keyraw = crypto_key_raw_copy(argv[1], &kn);
            if (!keyraw) { free(salt); free(info); return crypto_reject(vm, p, "InvalidAccessError", "Invalid HKDF base key"); }
            int outbits = 0, derived_hash = -1;
            char dalg[32] = "";
            Value usages = v_undef();
            const char *ename = NULL, *emsg = NULL;
            if (!iskey) {
                double bd = argc > 2 ? value_to_number(argv[2]) : 0;
                if (!(bd >= 0) || bd != (double)(int)bd || ((int)bd % 8) != 0) { free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "OperationError", "length must be a multiple of 8"); }
                outbits = (int)bd;
            } else {
                Value dv = argv[2];
                char *dalg_up = crypto_alg_upper(vm, dv);
                if (!strcmp(dalg_up, "HMAC")) {
                    Value dhv = dv.t == V_OBJ ? get_property(vm, dv, "hash") : v_undef();
                    if (dhv.t == V_UNDEF) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "TypeError", "HmacKeyParams.hash is required"); }
                    derived_hash = crypto_hash_from_value(vm, dhv, canon);
                    if (derived_hash < 0) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"); }
                    outbits = crypto_hash_block_bits(derived_hash);
                    if (derived_hash >= 4) {
                        Value lv0 = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                        if (lv0.t == V_UNDEF || lv0.t == V_NULL) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "NotSupportedError", "Explicit algorithm length member is required"); }
                        if (value_to_number(lv0) == 0) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "TypeError", "The property 'algorithm.length' must not be zero. Received 0"); }
                    }
                    if (dv.t == V_OBJ) {
                        Value lv = get_property(vm, dv, "length");
                        if (lv.t != V_UNDEF && lv.t != V_NULL) {
                            double ld = value_to_number(lv);
                            if (!(ld > 0) || ld != (double)(int)ld) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "OperationError", "HmacKeyParams.length is invalid"); }
                            outbits = (int)ld;
                        }
                    }
                    if (!crypto_parse_usages(vm, argv[4], hmac_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                    strcpy(dalg, "HMAC");
                } else if (!strcmp(dalg_up, "AES-GCM") || !strcmp(dalg_up, "AES-CBC") || !strcmp(dalg_up, "AES-CTR")) {
                    Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                    if (lv.t == V_UNDEF) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"); }
                    int bits = (int)value_to_number(lv);
                    if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256"); }
                    outbits = bits;
                    if (!crypto_parse_usages(vm, argv[4], aes_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                    strncpy(dalg, dalg_up, 31); dalg[31] = 0;
                } else if (!strcmp(dalg_up, "AES-KW")) {
                    Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                    if (lv.t == V_UNDEF) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"); }
                    int bits = (int)value_to_number(lv);
                    if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256"); }
                    outbits = bits;
                    if (!crypto_parse_usages_label(vm, argv[4], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                    strncpy(dalg, dalg_up, 31); dalg[31] = 0;
                } else if (!strcmp(dalg_up, "CHACHA20-POLY1305")) {
                    outbits = 256;
                    if (!crypto_parse_usages_label(vm, argv[4], aes_usage, "ChaCha20-Poly1305", 1, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                    usages = chacha_order_usages(vm, usages);
                    strcpy(dalg, "ChaCha20-Poly1305");
                } else { free(dalg_up); free(salt); free(info); free(keyraw); return crypto_reject(vm, p, "NotSupportedError", "Unsupported derived key algorithm"); }
                free(dalg_up);
            }
            size_t outlen = (size_t)(outbits / 8);
            unsigned char *out = crypto_hkdf_run(hw, keyraw, kn, salt, saltn, info, infon, outlen, &ename, &emsg);
            free(salt); free(info); free(keyraw);
            if (!out) return crypto_reject(vm, p, ename ? ename : "OperationError", emsg ? emsg : "HKDF operation failed");
            if (!iskey) {
                Value res = ab_from_bytes(vm, (const char *)out, (int)outlen); free(out);
                promise_settle(vm, p, 1, res);
                return v_obj(p);
            }
            Obj *nk = crypto_new_key(vm, "secret", dalg, derived_hash, outbits, out, outlen, value_to_bool(argv[3]), usages);
            free(out);
            promise_settle(vm, p, 1, v_obj(nk));
            return v_obj(p);
        }
        if (!crypto_key_alg(vm, argv[1], "PBKDF2")) return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch");
        if (!crypto_key_has_usage(vm, argv[1], iskey ? "deriveKey" : "deriveBits")) return crypto_reject(vm, p, "InvalidAccessError", iskey ? "Unable to use this key to deriveKey" : "Unable to use this key to deriveBits");
        if (argv[0].t != V_OBJ) return crypto_reject(vm, p, "TypeError", "PBKDF2 algorithm parameters are required");
        Value saltv = get_property(vm, argv[0], "salt");
        if (saltv.t == V_UNDEF) return crypto_reject(vm, p, "TypeError", "Pbkdf2Params.salt is required");
        size_t saltn = 0; unsigned char *salt = crypto_bs_copy(saltv, &saltn);
        if (!salt) return crypto_reject(vm, p, "TypeError", "PBKDF2 salt is not a BufferSource");
        Value itv = get_property(vm, argv[0], "iterations");
        if (itv.t == V_UNDEF) { free(salt); return crypto_reject(vm, p, "TypeError", "Pbkdf2Params.iterations is required"); }
        double itd = value_to_number(itv);
        if (!(itd >= 1) || itd != (double)(int)itd) { free(salt); return crypto_reject(vm, p, "OperationError", "PBKDF2 iterations must be a positive integer"); }
        int iters = (int)itd;
        Value hv = get_property(vm, argv[0], "hash");
        if (hv.t == V_UNDEF) { free(salt); return crypto_reject(vm, p, "TypeError", "Pbkdf2Params.hash is required"); }
        char canon[16]; int hw = crypto_hash_from_value(vm, hv, canon);
        if (hw < 0) { free(salt); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"); }
        size_t kn = 0; unsigned char *keyraw = crypto_key_raw_copy(argv[1], &kn);
        if (!keyraw) { free(salt); return crypto_reject(vm, p, "InvalidAccessError", "Invalid PBKDF2 base key"); }
        int outbits = 0, derived_hash = -1;
        char dalg[32] = "";
        Value usages = v_undef();
        const char *ename = NULL, *emsg = NULL;
        if (!iskey) {
            double bd = argc > 2 ? value_to_number(argv[2]) : 0;
            if (!(bd >= 0) || bd != (double)(int)bd || ((int)bd % 8) != 0) { free(salt); free(keyraw); return crypto_reject(vm, p, "OperationError", "length must be a multiple of 8"); }
            outbits = (int)bd;
        } else {
            Value dv = argv[2];
            char *dalg_up = crypto_alg_upper(vm, dv);
            if (!strcmp(dalg_up, "HMAC")) {
                Value dhv = dv.t == V_OBJ ? get_property(vm, dv, "hash") : v_undef();
                if (dhv.t == V_UNDEF) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "TypeError", "HmacKeyParams.hash is required"); }
                derived_hash = crypto_hash_from_value(vm, dhv, canon);
                if (derived_hash < 0) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"); }
                outbits = crypto_hash_block_bits(derived_hash);
                if (derived_hash >= 4) {
                    Value lv0 = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                    if (lv0.t == V_UNDEF || lv0.t == V_NULL) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "NotSupportedError", "Explicit algorithm length member is required"); }
                    if (value_to_number(lv0) == 0) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "TypeError", "The property 'algorithm.length' must not be zero. Received 0"); }
                }
                if (dv.t == V_OBJ) {
                    Value lv = get_property(vm, dv, "length");
                    if (lv.t != V_UNDEF && lv.t != V_NULL) {
                        double ld = value_to_number(lv);
                        if (!(ld > 0) || ld != (double)(int)ld) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "OperationError", "HmacKeyParams.length is invalid"); }
                        outbits = (int)ld;
                    }
                }
                if (!crypto_parse_usages(vm, argv[4], hmac_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                strcpy(dalg, "HMAC");
            } else if (!strcmp(dalg_up, "AES-GCM") || !strcmp(dalg_up, "AES-CBC") || !strcmp(dalg_up, "AES-CTR")) {
                Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                if (lv.t == V_UNDEF) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"); }
                int bits = (int)value_to_number(lv);
                if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256"); }
                outbits = bits;
                if (!crypto_parse_usages(vm, argv[4], aes_usage, 0, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                strncpy(dalg, dalg_up, 31); dalg[31] = 0;
            } else if (!strcmp(dalg_up, "AES-KW")) {
                Value lv = dv.t == V_OBJ ? get_property(vm, dv, "length") : v_undef();
                if (lv.t == V_UNDEF) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "TypeError", "AesDerivedKeyParams.length is required"); }
                int bits = (int)value_to_number(lv);
                if (!(bits == 128 || bits == 192 || bits == 256)) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "OperationError", "AES key length must be 128, 192, or 256"); }
                outbits = bits;
                if (!crypto_parse_usages_label(vm, argv[4], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                strncpy(dalg, dalg_up, 31); dalg[31] = 0;
            } else if (!strcmp(dalg_up, "CHACHA20-POLY1305")) {
                outbits = 256;
                if (!crypto_parse_usages_label(vm, argv[4], aes_usage, "ChaCha20-Poly1305", 1, &usages, &ename, &emsg)) { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, ename, emsg); }
                usages = chacha_order_usages(vm, usages);
                strcpy(dalg, "ChaCha20-Poly1305");
            } else { free(dalg_up); free(salt); free(keyraw); return crypto_reject(vm, p, "NotSupportedError", "Unsupported derived key algorithm"); }
            free(dalg_up);
        }
        size_t outlen = (size_t)(outbits / 8);
        unsigned char *out = (unsigned char *)malloc(outlen ? outlen : 1);
        if (!out) { free(salt); free(keyraw); return crypto_reject(vm, p, "OperationError", "Out of memory"); }
        if (outlen) crypto_pbkdf2(hw, keyraw, kn, salt, saltn, iters, out, outlen);
        free(salt); free(keyraw);
        if (!iskey) {
            Value res = ab_from_bytes(vm, (const char *)out, (int)outlen); free(out);
            promise_settle(vm, p, 1, res);
            return v_obj(p);
        }
        Obj *nk = crypto_new_key(vm, "secret", dalg, derived_hash, outbits, out, outlen, value_to_bool(argv[3]), usages);
        free(out);
        promise_settle(vm, p, 1, v_obj(nk));
        return v_obj(p);
    }
    if (id == B_SUBTLE_WRAP || id == B_SUBTLE_UNWRAP) {
        int isunwrap = id == B_SUBTLE_UNWRAP;
        if (argc < (isunwrap ? 7 : 4)) return crypto_reject(vm, p, "TypeError", isunwrap ? "Failed to execute 'unwrapKey' on 'SubtleCrypto': 7 arguments required" : "Failed to execute 'wrapKey' on 'SubtleCrypto': 4 arguments required");
        char *fmt = value_to_cstring(vm, argv[0]);
        int fk = crypto_format_kind(fmt);
        if (fk == 0) { free(fmt); return crypto_reject(vm, p, "TypeError", "Invalid KeyFormat enum value"); }
        if (fk != 1) { free(fmt); return crypto_reject(vm, p, "NotSupportedError", "Unsupported key format"); }
        free(fmt);
        Value wrapkey = argv[2];
        Value algv = argv[3];
        Value inkey = argv[1];
        if (algv.t == V_OBJ) {
            Value nmv = get_property(vm, algv, "name");
            if (nmv.t == V_UNDEF || nmv.t == V_NULL) return crypto_reject(vm, p, "TypeError", "Failed to normalize algorithm: passed algorithm cannot be converted to 'Algorithm' because 'name' is required in 'Algorithm'.");
        }
        char *walg = crypto_alg_upper(vm, algv);
        int walg_gcm = !strcmp(walg, "AES-GCM");
        int walg_kw = !strcmp(walg, "AES-KW");
        int walg_cc = !strcmp(walg, "CHACHA20-POLY1305");
        if (!walg_gcm && !walg_kw && !walg_cc) {
            if (!crypto_key_alg(vm, wrapkey, walg)) { free(walg); return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"); }
            free(walg);
            return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name");
        }
        const char *want_alg = walg_cc ? "CHACHA20-POLY1305" : (walg_gcm ? "AES-GCM" : "AES-KW");
        if (!crypto_key_alg(vm, wrapkey, want_alg)) { free(walg); return crypto_reject(vm, p, "InvalidAccessError", "Key algorithm mismatch"); }
        if (!crypto_key_has_usage(vm, wrapkey, isunwrap ? "unwrapKey" : "wrapKey")) { free(walg); return crypto_reject(vm, p, "InvalidAccessError", isunwrap ? "Unable to use this key to unwrapKey" : "Unable to use this key to wrapKey"); }
        size_t kn = 0, rawn = 0; unsigned char *key = NULL; unsigned char ckey[32]; unsigned char cciv[12];
        if (walg_cc) {
            key = crypto_key_raw_copy(wrapkey, &rawn);
            if (!key || rawn != 32) { free(key); free(walg); return crypto_reject(vm, p, "OperationError", "Invalid ChaCha20-Poly1305 key"); }
            memcpy(ckey, key, 32);
        } else {
            if (!crypto_aes_key_len(wrapkey, &kn)) { free(walg); return crypto_reject(vm, p, "OperationError", walg_kw ? "Invalid AES-KW key length" : "Invalid AES-GCM key length"); }
            key = crypto_key_raw_copy(wrapkey, &rawn);
            if (!key || !(rawn == 16 || rawn == 24 || rawn == 32) || rawn != kn) { free(key); free(walg); return crypto_reject(vm, p, "OperationError", walg_kw ? "Invalid AES-KW key" : "Invalid AES-GCM key"); }
        }
        unsigned char *iv = NULL, *aad = NULL; size_t ivn = 0, aadn = 0; int taglen = 16; const char *ename = NULL, *emsg = NULL;
        if (walg_cc && !crypto_chacha_parse(vm, algv, cciv, &aad, &aadn, &ename, &emsg)) { free(key); free(walg); return crypto_reject(vm, p, ename, emsg); }
        if (walg_gcm && !crypto_gcm_parse(vm, algv, &iv, &ivn, &aad, &aadn, &taglen, &ename, &emsg)) { free(key); free(walg); return crypto_reject(vm, p, ename, emsg); }
        if (!isunwrap) {
            if (!crypto_key_valid(inkey)) { free(key); free(walg); free(iv); free(aad); return crypto_reject(vm, p, "InvalidAccessError", "key is not a CryptoKey"); }
            if (!value_to_bool(get_property(vm, inkey, "extractable"))) { free(key); free(walg); free(iv); free(aad); return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"); }
            size_t dn = 0; unsigned char *data = crypto_key_raw_copy(inkey, &dn);
            if (!data) { free(key); free(walg); free(iv); free(aad); return crypto_reject(vm, p, "InvalidAccessError", "key is not extractable"); }
            size_t on = 0; unsigned char *out = NULL;
            if (walg_cc) out = crypto_chacha_encrypt(ckey, cciv, aad, aadn, data, dn, &on);
            else if (walg_kw) out = crypto_aes_kw_wrap(key, rawn, data, dn, &on, &ename, &emsg);
            else out = crypto_gcm_encrypt(key, rawn, iv, ivn, aad, aadn, taglen, data, dn, &on);
            free(key); free(walg); free(iv); free(aad); free(data);
            if (!out) return crypto_reject(vm, p, ename ? ename : "OperationError", emsg ? emsg : (walg_cc ? "The operation failed for an operation-specific reason" : "AES-KW wrap failed"));
            Value res = ab_from_bytes(vm, (const char *)out, (int)on); free(out);
            promise_settle(vm, p, 1, res); return v_obj(p);
        }
        size_t dn = 0; unsigned char *data = crypto_bs_copy(inkey, &dn);
        if (!data) { free(key); free(walg); free(iv); free(aad); return crypto_reject(vm, p, "TypeError", walg_cc ? "Failed to execute 'unwrapKey' on 'SubtleCrypto': 2nd argument is not instance of ArrayBuffer, Buffer, TypedArray, or DataView." : "wrappedKey is not a BufferSource"); }
        size_t on = 0; unsigned char *plain = NULL;
        if (walg_cc) plain = crypto_chacha_decrypt(ckey, cciv, aad, aadn, data, dn, &on, &ename, &emsg);
        else if (walg_kw) plain = crypto_aes_kw_unwrap(key, rawn, data, dn, &on, &ename, &emsg);
        else plain = crypto_gcm_decrypt(key, rawn, iv, ivn, aad, aadn, taglen, data, dn, &on, &ename, &emsg);
        free(key); free(walg); free(iv); free(aad); free(data);
        if (!plain) return crypto_reject(vm, p, ename ? ename : "OperationError", emsg ? emsg : (walg_cc ? "The operation failed for an operation-specific reason" : "AES-KW unwrap failed"));
        Value outalg = argv[4];
        char *ualg = crypto_alg_upper(vm, outalg);
        int uhw = -1, ubits = (int)(on * 8); Value usages = v_undef();
        if (!strcmp(ualg, "HMAC")) {
            Value hv = outalg.t == V_OBJ ? get_property(vm, outalg, "hash") : v_undef();
            if (hv.t == V_UNDEF) { free(ualg); free(plain); return crypto_reject(vm, p, "TypeError", "HmacImportParams.hash is required"); }
            char canon[16]; uhw = crypto_hash_from_value(vm, hv, canon);
            if (uhw < 0) { free(ualg); free(plain); return crypto_reject(vm, p, "NotSupportedError", "Unrecognized algorithm name"); }
            if (on == 0) { free(ualg); free(plain); return crypto_reject(vm, p, "DataError", "Zero-length key is not supported"); }
            if (outalg.t == V_OBJ) {
                Value lv = get_property(vm, outalg, "length");
                if (lv.t != V_UNDEF && lv.t != V_NULL) {
                    int req = (int)value_to_number(lv);
                    if (req != (int)(on * 8)) { free(ualg); free(plain); return crypto_reject(vm, p, "DataError", "Invalid key length"); }
                    ubits = req;
                }
            }
            if (!crypto_parse_usages(vm, argv[6], hmac_usage, 0, &usages, &ename, &emsg)) { free(ualg); free(plain); return crypto_reject(vm, p, ename, emsg); }
        } else if (!strcmp(ualg, "AES-GCM") || !strcmp(ualg, "AES-CBC") || !strcmp(ualg, "AES-CTR") || !strcmp(ualg, "AES-KW")) {
            if (!(on == 16 || on == 24 || on == 32)) { free(ualg); free(plain); return crypto_reject(vm, p, "DataError", "AES key data must be 128, 192, or 256 bits"); }
            if (!strcmp(ualg, "AES-KW")) {
                if (!crypto_parse_usages_label(vm, argv[6], crypto_aes_kw_usage, "AES-KW", 1, &usages, &ename, &emsg)) { free(ualg); free(plain); return crypto_reject(vm, p, ename, emsg); }
            } else if (!crypto_parse_usages_label(vm, argv[6], aes_usage, ualg, 1, &usages, &ename, &emsg)) { free(ualg); free(plain); return crypto_reject(vm, p, ename, emsg); }
        } else if (!strcmp(ualg, "CHACHA20-POLY1305")) {
            free(ualg); free(plain);
            return crypto_reject(vm, p, "NotSupportedError", "Unable to import ChaCha20-Poly1305 using raw format");
        } else if (!strcmp(ualg, "ED448") || !strcmp(ualg, "ED25519") || !strcmp(ualg, "X448") || !strcmp(ualg, "X25519")) {
            int ise448 = !strcmp(ualg, "ED448"), ise = !strcmp(ualg, "ED25519"), isx448 = !strcmp(ualg, "X448");
            size_t need = ise448 ? 57 : isx448 ? 56 : 32;
            if (on != need) { free(ualg); free(plain); return crypto_reject(vm, p, "DataError", "Invalid keyData"); }
            int uok = 1;
            if (ise448) uok = ed448_parse_usages(vm, argv[6], 0, 0, &usages, &ename, &emsg);
            else if (ise) uok = okp_verify_usages(vm, argv[6], "Ed25519", &usages, &ename, &emsg);
            else if (isx448) uok = x448_parse_usages(vm, argv[6], 0, 0, &usages, &ename, &emsg);
            else uok = xw_parse_usages(vm, argv[6], 0, 0, &usages, &ename, &emsg);
            if (!uok) { free(ualg); free(plain); return crypto_reject(vm, p, ename, emsg); }
            int ext = value_to_bool(argv[5]);
            Obj *nk;
            if (ise448) nk = ed448_make_key(vm, 0, ext, usages, NULL, plain);
            else if (ise) nk = ed_make_key(vm, 0, ext, usages, NULL, plain);
            else if (isx448) nk = x448_make_key(vm, 0, ext, usages, plain, NULL);
            else nk = x25519_make_key(vm, 0, ext, usages, plain, NULL);
            free(ualg); free(plain);
            promise_settle(vm, p, 1, v_obj(nk)); return v_obj(p);
        } else { free(ualg); free(plain); return crypto_reject(vm, p, "NotSupportedError", "Unsupported unwrapped key algorithm"); }
        Obj *nk = crypto_new_key(vm, "secret", ualg, uhw, ubits, plain, on, value_to_bool(argv[5]), usages);
        if (!strcmp(ualg, "HMAC") && uhw >= 0) {
            Obj *al = obj_new(OBJ_OBJECT);
            obj_set(al, "name", v_str("HMAC"));
            obj_set(al, "length", v_num((double)ubits));
            Obj *ho = obj_new(OBJ_OBJECT);
            obj_set(ho, "name", v_str(crypto_hash_canon(uhw)));
            obj_set(al, "hash", v_obj(ho));
            obj_set(nk, "algorithm", v_obj(al));
        }
        free(ualg); free(plain);
        promise_settle(vm, p, 1, v_obj(nk));
        return v_obj(p);
    }
    (void)hmac_usage; (void)aes_usage; (void)derive_usage;
    return crypto_reject(vm, p, "NotSupportedError", "Unsupported crypto.subtle operation");
}
static Value native_dispatch(VM *vm, Value thisv, int argc, Value *argv, int id);
static void formdata_collect(VM *vm, Value fd, Value node) {
    if (node.t != V_OBJ || node.u.o->type != OBJ_OBJECT) return;
    Value tnv = get_property(vm, node, "tagName"); char *tn = value_to_cstring(vm, tnv);
    int isInput = !strcasecmp(tn, "input"), isSel = !strcasecmp(tn, "select"), isTa = !strcasecmp(tn, "textarea");
    if (isInput || isSel || isTa) {
        Value dis = get_property(vm, node, "disabled");
        Value nmv = get_property(vm, node, "name"); char *nm = value_to_cstring(vm, nmv);
        int skip = value_to_bool(dis) || !*nm;
        char *type = NULL;
        if (isInput) { type = value_to_cstring(vm, get_property(vm, node, "type")); if (!*type) { free(type); type = xstrdup("text"); } if (!strcasecmp(type,"submit")||!strcasecmp(type,"button")||!strcasecmp(type,"reset")||!strcasecmp(type,"file")||!strcasecmp(type,"image")) skip = 1; }
        if (isInput && (!strcasecmp(type,"checkbox")||!strcasecmp(type,"radio")) && !value_to_bool(get_property(vm, node, "checked"))) skip = 1;
        if (!skip) {
            if (isSel) {
                Value ch = get_property(vm, node, "childNodes");
                if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) {
                    int picked = 0, any = 0;
                    for (int i = 0; i < ch.u.o->len; i++) {
                        Value opt = ch.u.o->items[i]; if (opt.t != V_OBJ) continue;
                        Value ot = get_property(vm, opt, "tagName"); char *ots = value_to_cstring(vm, ot); int ok = !strcasecmp(ots,"option"); free(ots); if (!ok) continue;
                        any = 1; Value selv = get_property(vm, opt, "selected");
                        if (value_to_bool(selv) || (!picked && i == ch.u.o->len - 1)) { Value vv = get_property(vm, opt, "value"); if (vv.t == V_UNDEF || vv.t == V_NULL) vv = v_str(""); Value args[2] = { v_str(nm), vv }; native_dispatch(vm, fd, 2, args, B_FD_APPEND); picked = 1; }
                    }
                    (void)any;
                }
            } else {
                Value vv = get_property(vm, node, "value"); if (vv.t == V_UNDEF || vv.t == V_NULL) vv = v_str(""); if (isTa && *value_to_cstring(vm, vv) == 0) vv = get_property(vm, node, "textContent");
                Value args[2] = { v_str(nm), vv }; native_dispatch(vm, fd, 2, args, B_FD_APPEND);
            }
        }
        free(nm); if (type) free(type);
    }
    free(tn);
    Value ch = get_property(vm, node, "childNodes");
    if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) for (int i = 0; i < ch.u.o->len; i++) formdata_collect(vm, fd, ch.u.o->items[i]);
}
static Value iter_helper_new(VM *vm, Obj *items, const char *tag) {
    Obj *o = obj_new(OBJ_OBJECT);
    if (vm) {
        Obj **slot = &vm->usp_iter_proto;
        if (tag && !strcmp(tag, "FormData Iterator")) slot = &vm->formdata_iter_proto;
        else if (tag && !strcmp(tag, "Headers Iterator")) slot = &vm->headers_iter_proto;
        if (!*slot) {
            Obj *p = obj_new(OBJ_OBJECT);
            p->proto = vm->iterator_proto ? vm->iterator_proto : vm->object_proto;
            def_native(p, "next", B_IH_NEXT);
            obj_define_data(p, "Symbol.\037iterator", make_native_value(B_ITER_SELF, "[Symbol.iterator]"), 1, 0, 1);
            obj_define_data(p, "Symbol.\037toStringTag", v_str(tag ? tag : "Iterator"), 0, 0, 1);
            *slot = p;
        }
        o->proto = *slot;
    }
    obj_set(o, "__items", v_obj(items));
    obj_set(o, "__idx", v_num(0));
    return v_obj(o);
}
/* Create a lazy Iterator Helper (kind 1..5, 7 concat) or Iterator.from wrapper (kind 6).
   The underlying direct iterator lives in iter_source; helper_inner holds the
   active inner iterator for flatMap/concat; helper_items holds concat entries. */
static Value iterator_helper_new(VM *vm, Value underlying, int kind, Value fn, double limit, Value next_method) {
    Obj *o = obj_new(OBJ_OBJECT);
    if (kind == 6) {
        if (vm && vm->wrap_iter_proto) o->proto = vm->wrap_iter_proto;
        else if (vm && vm->iterator_proto) o->proto = vm->iterator_proto;
    } else if (vm && vm->iterator_helper_proto) {
        o->proto = vm->iterator_helper_proto;
    } else if (vm && vm->iterator_proto) {
        o->proto = vm->iterator_proto;
    }
    o->iterator_kind = 5;
    o->helper_kind = kind;
    o->helper_state = 0;
    o->helper_limit = limit;
    o->helper_counter = 0;
    o->helper_fn = fn;
    o->helper_inner = v_undef();
    o->helper_inner_next = v_undef();
    o->helper_items = v_undef();
    o->iter_source = underlying;
    o->iter_next_method = next_method;
    return v_obj(o);
}
static Obj *iter_items_of(VM *vm, Value it) {
    Value iv = get_property(vm, it, "__items");
    return (iv.t == V_OBJ && iv.u.o->type == OBJ_ARRAY) ? iv.u.o : NULL;
}
static int iter_start_index(VM *vm, Value it, Obj *items) {
    if (!items) return 0;
    int idx = it.t == V_OBJ ? (int)value_to_number(get_property(vm, it, "__idx")) : 0;
    if (idx < 0) idx = 0;
    if (idx > items->len) idx = items->len;
    return idx;
}
static Value xhr_new(VM *vm) {
    Obj *x = obj_new(OBJ_OBJECT);
    obj_set(x, "__method", v_str("GET"));
    obj_set(x, "__url", v_str(""));
    obj_set(x, "__headers", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(x, "readyState", v_num(0));
    obj_set(x, "status", v_num(0));
    obj_set(x, "statusText", v_str(""));
    obj_set(x, "responseText", v_str(""));
    obj_set(x, "response", v_str(""));
    obj_set(x, "responseType", v_str(""));
    obj_set(x, "onload", v_null());
    obj_set(x, "onreadystatechange", v_null());
    obj_set(x, "onerror", v_null());
    obj_set(x, "onabort", v_null()); obj_set(x, "ontimeout", v_null()); obj_set(x, "onprogress", v_null()); obj_set(x, "onloadstart", v_null()); obj_set(x, "onloadend", v_null());
    obj_set(x, "timeout", v_num(0)); obj_set(x, "withCredentials", v_bool(0)); obj_set(x, "responseURL", v_str("")); obj_set(x, "responseXML", v_null());
    { Obj *up = obj_new(OBJ_OBJECT); obj_set(up, "onprogress", v_null()); obj_set(up, "onload", v_null()); obj_set(up, "onerror", v_null()); obj_set(up, "onabort", v_null()); obj_set(up, "onloadend", v_null()); obj_set(x, "upload", v_obj(up)); }
    def_native(x, "overrideMimeType", B_DOM_NOOP); def_native(x, "addEventListener", B_DOM_NOOP); def_native(x, "removeEventListener", B_DOM_NOOP); def_native(x, "dispatchEvent", B_DOM_NOOP);
    def_native(x, "open", B_XHR_OPEN);
    def_native(x, "send", B_XHR_SEND);
    def_native(x, "setRequestHeader", B_XHR_SETHEADER);
    def_native(x, "getResponseHeader", B_XHR_GETHEADER);
    def_native(x, "getAllResponseHeaders", B_XHR_GETALLHEADERS);
    def_native(x, "abort", B_XHR_ABORT);
    return v_obj(x);
}
static void xhr_fire(VM *vm, Value x, const char *name) {
    if (x.t != V_OBJ) return;
    Value cb = get_property(vm, x, name);
    if (promise_then_callable(cb)) {
        Obj *ev = obj_new(OBJ_OBJECT);
        obj_set(ev, "type", v_str(name + 2));
        obj_set(ev, "target", x);
        Value args[1] = { v_obj(ev) };
        call_value(vm, cb, x, 1, args);
    }
}
static int xhr_b64_val(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62; if (c == '/') return 63;
    return -1;
}
static Value dom_parser_new(VM *vm, int argc, Value *argv) {
    (void)argc; (void)argv;
    Obj *o = obj_new(OBJ_OBJECT);
    def_native(o, "parseFromString", B_DOMPARSE);
    return v_obj(o);
}
static Value intl_display_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_dn_proto ? vm->intl_dn_proto : vm->object_proto; o->proto = vm->intl_dn_proto ? vm->intl_dn_proto : vm->object_proto;
    const char *locale = "en-US", *type = "language";
    if (argc > 0 && argv[0].t != V_UNDEF) locale = value_to_cstring(vm, argv[0]);
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value tv = get_property(vm, opts, "type");
        if (tv.t != V_UNDEF) type = value_to_cstring(vm, tv);
    }
    obj_set(o, "__locale", v_str(locale));
    obj_set(o, "__type", v_str(type));
    def_native(o, "of", B_DN_OF);
    return v_obj(o);
}
static Value dn_of(VM *vm, Value thisv, Value codev) {
    char *code = value_to_cstring(vm, codev);
    char *locale = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__locale")) : xstrdup("en-US");
    int zh = (strstr(locale, "zh") != NULL);
    const char *out = code;
    static const char *codes[] = { "US", "CN", "JP", "GB", "DE", "FR", "KR", "SG", "RU", "IN" };
    static const char *en[] = { "United States", "China", "Japan", "United Kingdom", "Germany", "France", "South Korea", "Singapore", "Russia", "India" };
    static const char *cn[] = { "美国", "中国", "日本", "英国", "德国", "法国", "韩国", "新加坡", "俄罗斯", "印度" };
    for (int i = 0; i < 10; i++) if (!strcmp(code, codes[i])) { out = zh ? cn[i] : en[i]; break; }
    Value r = v_str(out);
    free(code); free(locale);
    return r;
}
static Value intl_reltime_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_rtf_proto ? vm->intl_rtf_proto : vm->object_proto; o->proto = vm->intl_rtf_proto ? vm->intl_rtf_proto : vm->object_proto;
    const char *locale = "en-US", *numeric = "always", *style = "long";
    if (argc > 0 && argv[0].t != V_UNDEF) locale = value_to_cstring(vm, argv[0]);
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value nv = get_property(vm, opts, "numeric"); if (nv.t != V_UNDEF) numeric = value_to_cstring(vm, nv);
        Value sv = get_property(vm, opts, "style"); if (sv.t != V_UNDEF) style = value_to_cstring(vm, sv);
    }
    obj_set(o, "__locale", v_str(locale));
    obj_set(o, "__numeric", v_str(numeric));
    obj_set(o, "__style", v_str(style));
    def_native(o, "format", B_RTF_FORMAT);
    def_native(o, "formatToParts", B_RTF_PARTS);
    def_native(o, "resolvedOptions", B_RTF_RESOLVED);
    return v_obj(o);
}
static Value rtf_format(VM *vm, Value thisv, double val, Value unitv) {
    char *unit = value_to_cstring(vm, unitv);
    char *numeric = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__numeric")) : xstrdup("always");
    const char *plural = fabs(val) == 1 ? "" : "s";
    Buf b; buf_init(&b);
    if (!strcmp(numeric, "auto") && val == 0) {
        buf_append(&b, !strcmp(unit, "day") ? "today" : (!strcmp(unit, "hour") ? "this hour" : (!strcmp(unit, "minute") ? "this minute" : "now")));
    } else if (val < 0) {
        char num[64]; snprintf(num, sizeof(num), "%.0f", fabs(val));
        buf_append(&b, num); buf_putc(&b, ' '); buf_append(&b, unit); buf_append(&b, plural); buf_append(&b, " ago");
    } else {
        buf_append(&b, "in "); char num[64]; snprintf(num, sizeof(num), "%.0f", val);
        buf_append(&b, num); buf_putc(&b, ' '); buf_append(&b, unit); buf_append(&b, plural);
    }
    free(unit); free(numeric);
    return v_str_take(buf_take(&b));
}
static Value rtf_parts(VM *vm, Value thisv, double val, Value unitv) {
    Obj *out = obj_new(OBJ_ARRAY);
    Value rendered = rtf_format(vm, thisv, val, unitv);
    char *s = rendered.t == V_STR ? xstrdup(rendered.u.s ? rendered.u.s : "") : xstrdup("");
    char *sp = strchr(s, ' ');
    if (sp) {
        Obj *a = obj_new(OBJ_OBJECT); obj_set(a, "type", v_str("literal"));
        obj_set(a, "value", v_str_take(xstrndup(s, (size_t)(sp - s)))); array_push_raw(out, v_obj(a));
        Obj *b = obj_new(OBJ_OBJECT); obj_set(b, "type", v_str("literal")); obj_set(b, "value", v_str(sp + 1));
        array_push_raw(out, v_obj(b));
    } else {
        Obj *a = obj_new(OBJ_OBJECT); obj_set(a, "type", v_str("literal")); obj_set(a, "value", v_str(s));
        array_push_raw(out, v_obj(a));
    }
    free(s);
    return v_obj(out);
}
/* Exact decimal expansion of a positive finite double: value = digits * 10^exp10. */
static int js_num_mul_small(uint32_t *limbs, int nl, uint32_t mult) {
    uint64_t carry = 0;
    for (int i = 0; i < nl; i++) {
        uint64_t cur = (uint64_t)limbs[i] * (uint64_t)mult + carry;
        limbs[i] = (uint32_t)(cur % 1000000000ULL);
        carry = cur / 1000000000ULL;
    }
    if (carry) limbs[nl++] = (uint32_t)carry;
    return nl;
}
static void js_num_exact_dec(double a, char *out, int *out_len, int *out_exp) {
    uint64_t bits; memcpy(&bits, &a, sizeof(bits));
    int be = (int)((bits >> 52) & 0x7ffu);
    uint64_t mant = bits & ((1ULL << 52) - 1);
    int e2;
    if (be == 0) { e2 = -1074; }
    else { mant |= (1ULL << 52); e2 = be - 1075; }
    uint32_t limbs[128]; int nl = 0;
    uint64_t m = mant;
    do { limbs[nl++] = (uint32_t)(m % 1000000000ULL); m /= 1000000000ULL; } while (m);
    if (e2 >= 0) { for (int i = 0; i < e2; i++) nl = js_num_mul_small(limbs, nl, 2); }
    else { for (int i = 0; i < -e2; i++) nl = js_num_mul_small(limbs, nl, 5); }
    int pos = 0; char tmp[16];
    snprintf(tmp, sizeof(tmp), "%u", limbs[nl - 1]);
    size_t tl = strlen(tmp); memcpy(out + pos, tmp, tl); pos += (int)tl;
    for (int i = nl - 2; i >= 0; i--) {
        snprintf(tmp, sizeof(tmp), "%09u", limbs[i]);
        memcpy(out + pos, tmp, 9); pos += 9;
    }
    out[pos] = 0;
    int len = pos, exp10 = (e2 < 0) ? e2 : 0;
    while (len > 1 && out[len - 1] == '0') { len--; exp10++; }
    out[len] = 0;
    *out_len = len; *out_exp = exp10;
}
/* Round significand to keep digits; ties toward larger magnitude unless tie_even. */
static char *js_num_round_sig(const char *digits, int len, int exp10, int keep, int tie_even, int *out_E) {
    int E = exp10 + len - 1;
    char *r = xmalloc((size_t)keep + 1);
    if (keep >= len) {
        memcpy(r, digits, (size_t)len);
        memset(r + len, '0', (size_t)(keep - len));
        r[keep] = 0;
    } else {
        memcpy(r, digits, (size_t)keep);
        r[keep] = 0;
        int round_up = 0;
        if (digits[keep] > '5') round_up = 1;
        else if (digits[keep] == '5') {
            if (!tie_even) round_up = 1;
            else {
                int nz = 0;
                for (int j = keep + 1; j < len; j++) if (digits[j] != '0') { nz = 1; break; }
                if (nz) round_up = 1;
                else round_up = ((r[keep - 1] - '0') & 1);
            }
        }
        if (round_up) {
            int i = keep - 1;
            while (i >= 0 && r[i] == '9') { r[i] = '0'; i--; }
            if (i >= 0) r[i]++;
            else { r[0] = '1'; for (int j = 1; j < keep; j++) r[j] = '0'; E++; }
        }
    }
    *out_E = E;
    return r;
}
static char *js_num_zero_fixed(int f, int neg) {
    char *o = xmalloc((size_t)f + 4); int k = 0;
    if (neg) o[k++] = '-';
    o[k++] = '0';
    if (f > 0) { o[k++] = '.'; for (int i = 0; i < f; i++) o[k++] = '0'; }
    o[k] = 0; return o;
}
static char *js_num_fixed_str(double x, int f) {
    double a = fabs(x); int neg = x < 0 && a != 0;
    if (a >= 1e21) return js_number_to_string_shortest(x);
    if (a == 0) return js_num_zero_fixed(f, neg);
    char dec[1024]; int len = 0, exp10 = 0;
    js_num_exact_dec(a, dec, &len, &exp10);
    int E0 = exp10 + len - 1;
    int keep = E0 + f + 1;
    char *R = NULL; int rlen = 0;
    if (keep <= 0) {
        if (keep == 0 && dec[0] >= '5') { R = xstrdup("1"); rlen = 1; }
        else return js_num_zero_fixed(f, neg);
    } else {
        int E = 0;
        char *sig = js_num_round_sig(dec, len, exp10, keep, 0, &E);
        int extra = E - E0;
        rlen = keep + extra;
        R = xmalloc((size_t)rlen + 1);
        memcpy(R, sig, (size_t)keep);
        for (int i = 0; i < extra; i++) R[keep + i] = '0';
        R[rlen] = 0;
        free(sig);
    }
    Buf out; buf_init(&out);
    if (neg) buf_putc(&out, '-');
    if (f == 0) {
        buf_append_n(&out, R, (size_t)rlen);
    } else if (rlen <= f) {
        buf_putc(&out, '0'); buf_putc(&out, '.');
        for (int i = 0; i < f - rlen; i++) buf_putc(&out, '0');
        buf_append_n(&out, R, (size_t)rlen);
    } else {
        buf_append_n(&out, R, (size_t)(rlen - f));
        buf_putc(&out, '.');
        buf_append_n(&out, R + (rlen - f), (size_t)f);
    }
    free(R);
    return buf_take(&out);
}
static char *js_num_exp_from_digits(const char *digits, int nd, int exp, int neg) {
    char out[512]; int k = 0;
    if (neg) out[k++] = '-';
    out[k++] = digits[0];
    if (nd > 1) { out[k++] = '.'; for (int i = 1; i < nd; i++) out[k++] = digits[i]; }
    out[k++] = 'e';
    if (exp < 0) { out[k++] = '-'; exp = -exp; } else out[k++] = '+';
    k += snprintf(out + k, sizeof(out) - (size_t)k, "%d", exp);
    out[k] = 0; return xstrdup(out);
}
static char *js_num_exponential_str(double x, int f, int has_f) {
    double a = fabs(x); int neg = x < 0 && a != 0;
    if (a == 0) {
        int nd = has_f ? f + 1 : 1;
        char digits[128];
        digits[0] = '0'; for (int i = 1; i < nd; i++) digits[i] = '0';
        return js_num_exp_from_digits(digits, nd, 0, 0);
    }
    char dec[1024]; int len = 0, exp10 = 0;
    js_num_exact_dec(a, dec, &len, &exp10);
    if (has_f) {
        int nd = f + 1, E = 0;
        char *sig = js_num_round_sig(dec, len, exp10, nd, has_f ? 0 : 1, &E);
        char *r = js_num_exp_from_digits(sig, nd, E, neg);
        free(sig); return r;
    }
    int nd = 1;
    for (; nd <= 17; nd++) {
        int E = 0;
        char *sig = js_num_round_sig(dec, len, exp10, nd, has_f ? 0 : 1, &E);
        char *cand = js_num_exp_from_digits(sig, nd, E, 0);
        int ok = (strtod(cand, NULL) == a);
        free(sig);
        if (ok) {
            char *r = xmalloc(strlen(cand) + (size_t)(neg ? 2 : 1));
            if (neg) { r[0] = '-'; strcpy(r + 1, cand); } else strcpy(r, cand);
            free(cand); return r;
        }
        free(cand);
    }
    {
        int E = 0;
        char *sig = js_num_round_sig(dec, len, exp10, 17, 1, &E);
        char *r = js_num_exp_from_digits(sig, 17, E, neg);
        free(sig); return r;
    }
}
static char *js_num_precision_str(double x, int p) {
    double a = fabs(x); int neg = x < 0 && a != 0;
    if (a == 0) {
        if (p == 1) return xstrdup("0");
        char *o = xmalloc((size_t)p + 3); o[0] = '0'; o[1] = '.';
        for (int i = 1; i < p; i++) o[1 + i] = '0';
        o[p + 1] = 0; return o;
    }
    char dec[1024]; int len = 0, exp10 = 0;
    js_num_exact_dec(a, dec, &len, &exp10);
    int E = 0;
    char *sig = js_num_round_sig(dec, len, exp10, p, 0, &E);
    if (E < -6 || E >= p) {
        char *r = js_num_exp_from_digits(sig, p, E, neg);
        free(sig); return r;
    }
    Buf out; buf_init(&out);
    if (neg) buf_putc(&out, '-');
    int pos = E + 1;
    if (pos <= 0) {
        buf_putc(&out, '0'); buf_putc(&out, '.');
        for (int i = 0; i < -pos; i++) buf_putc(&out, '0');
        buf_append_n(&out, sig, (size_t)p);
    } else if (pos >= p) {
        buf_append_n(&out, sig, (size_t)p);
        for (int i = p; i < pos; i++) buf_putc(&out, '0');
    } else {
        buf_append_n(&out, sig, (size_t)pos);
        buf_putc(&out, '.');
        buf_append_n(&out, sig + pos, (size_t)(p - pos));
    }
    free(sig);
    return buf_take(&out);
}
static char *js_num_radix_str(double x, int base) {
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    if (x == 0) return xstrdup("0");
    int neg = x < 0;
    if (neg) x = -x;
    double ip = floor(x), frac = x - ip;
    Buf rev; buf_init(&rev);
    if (ip == 0) buf_putc(&rev, '0');
    else {
        uint64_t bits; memcpy(&bits, &ip, sizeof(bits));
        int ex = (int)((bits >> 52) & 0x7ffu);
        uint64_t mant = (bits & ((1ULL << 52) - 1)) | (ex ? (1ULL << 52) : 0);
        int shift = ex ? ex - 1075 : -1074;
        uint32_t limbs[40]; int nl = 0;
        memset(limbs, 0, sizeof(limbs));
        if (shift >= 0) {
            int ws = shift / 32, bs = shift % 32;
            limbs[ws] = (uint32_t)(mant & 0xffffffffu);
            limbs[ws + 1] = (uint32_t)(mant >> 32);
            nl = ws + 2;
            if (bs) {
                uint64_t carry = 0;
                for (int i = 0; i < nl; i++) {
                    uint64_t v = ((uint64_t)limbs[i] << bs) | carry;
                    limbs[i] = (uint32_t)v;
                    carry = v >> 32;
                }
                if (carry && nl < 40) limbs[nl++] = (uint32_t)carry;
            }
        } else {
            int rs = -shift;
            if (rs >= 64) mant = 0;
            else mant >>= rs;
            limbs[0] = (uint32_t)(mant & 0xffffffffu);
            limbs[1] = (uint32_t)(mant >> 32);
            nl = 2;
        }
        while (nl > 1 && limbs[nl - 1] == 0) nl--;
        if (nl == 1 && limbs[0] == 0) buf_putc(&rev, '0');
        while (nl > 0) {
            uint64_t rem = 0;
            for (int i = nl - 1; i >= 0; i--) {
                uint64_t cur = (rem << 32) | limbs[i];
                limbs[i] = (uint32_t)(cur / (uint64_t)base);
                rem = cur % (uint64_t)base;
            }
            buf_putc(&rev, digits[(int)rem]);
            while (nl > 0 && limbs[nl - 1] == 0) nl--;
        }
    }
    Buf ipf; buf_init(&ipf);
    for (size_t i = rev.len; i > 0; i--) buf_putc(&ipf, rev.data[i - 1]);
    free(rev.data);
    Buf fb; buf_init(&fb);
    if (frac != 0) {
        double delta = 0.5 * (nextafter(x, INFINITY) - x);
        if (!(delta > 0) || isinf(delta)) delta = 0.5 * (x - nextafter(x, 0));
        double rem = frac, sd = delta;
        int guard = 0;
        while (rem != 0 && guard++ < 4096) {
            rem *= (double)base;
            sd *= (double)base;
            int d = (int)rem;
            if (d < 0) d = 0;
            if (d >= base) d = base - 1;
            rem -= (double)d;
            buf_putc(&fb, digits[d]);
            if (rem < sd) break;
            if (rem > 1.0 - sd) {
                int carry = 1;
                while (carry && fb.len) {
                    char ch = fb.data[fb.len - 1];
                    int dv = (ch >= 'a') ? ch - 'a' + 10 : (ch - '0');
                    dv++;
                    if (dv < base) { fb.data[fb.len - 1] = digits[dv]; carry = 0; }
                    else { fb.len--; fb.data[fb.len] = 0; }
                }
                if (carry) {
                    for (size_t k = ipf.len; k > 0 && carry; k--) {
                        char ch = ipf.data[k - 1];
                        int dv = (ch >= 'a') ? ch - 'a' + 10 : (ch - '0');
                        dv++;
                        if (dv < base) { ipf.data[k - 1] = digits[dv]; carry = 0; }
                        else { ipf.data[k - 1] = '0'; }
                    }
                    if (carry) {
                        Buf tmp; buf_init(&tmp);
                        buf_putc(&tmp, '1');
                        buf_append_n(&tmp, ipf.data ? ipf.data : "", ipf.len);
                        free(ipf.data); ipf = tmp;
                    }
                }
                break;
            }
        }
    }
    Buf out; buf_init(&out);
    if (neg) buf_putc(&out, '-');
    buf_append_n(&out, ipf.data ? ipf.data : "", ipf.len);
    if (fb.len) { buf_putc(&out, '.'); buf_append_n(&out, fb.data, fb.len); }
    free(ipf.data); free(fb.data);
    return buf_take(&out);
}
static Value rtf_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", thisv.t == V_OBJ ? get_property(vm, thisv, "__locale") : v_str("en-US"));
    obj_set(r, "numeric", thisv.t == V_OBJ ? get_property(vm, thisv, "__numeric") : v_str("always"));
    obj_set(r, "style", thisv.t == V_OBJ ? get_property(vm, thisv, "__style") : v_str("long"));
    return v_obj(r);
}
static int bigint_ws_len(const unsigned char *p) {
    if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\v' || *p == '\f' || *p == '\r') return 1;
    if (p[0] == 0xC2 && p[1] == 0xA0) return 2;
    if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) return 3;
    if (p[0] == 0xE2 && p[1] == 0x80 && ((p[2] >= 0x80 && p[2] <= 0x8A) || p[2] == 0xA8 || p[2] == 0xA9)) return 3;
    if (p[0] == 0xE2 && p[1] == 0x81 && p[2] == 0x9F) return 3;
    if (p[0] == 0xE3 && p[1] == 0x80 && p[2] == 0x80) return 3;
    return 0;
}
static int bigint_parse_str(const char *src, char **out) {
    const unsigned char *p = (const unsigned char *)(src ? src : "");
    for (;;) { int n = bigint_ws_len(p); if (!n) break; p += n; }
    const unsigned char *end = p + strlen((const char *)p);
    for (;;) {
        if (end <= p) break;
        const unsigned char *q = end - 1;
        while (q > p && (*q & 0xC0) == 0x80) q--;
        int n = bigint_ws_len(q);
        if (!n || q + n != end) break;
        end = q;
    }
    if (p == end) { *out = xstrdup("0"); return 1; }
    int neg = 0;
    int nondec = (end - p >= 2 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X' || p[1] == 'b' || p[1] == 'B' || p[1] == 'o' || p[1] == 'O'));
    if (nondec) {
        int base = (p[1] == 'x' || p[1] == 'X') ? 16 : ((p[1] == 'b' || p[1] == 'B') ? 2 : 8);
        p += 2;
        if (p == end) return 0;
        char *r = xstrdup("0");
        for (; p < end; p++) {
            int d = hexval((char)*p);
            if (d < 0 || d >= base) { free(r); return 0; }
            char *t = big_mul_abs(r, base == 16 ? "16" : (base == 8 ? "8" : "2")); free(r); r = t;
            char ds[2] = { (char)('0' + d), 0 };
            t = big_add_abs(r, ds); free(r); r = t;
        }
        *out = r; return 1;
    }
    if (*p == '-' || *p == '+') { neg = *p == '-'; p++; }
    if (p == end) return 0;
    const unsigned char *digits = p;
    for (; p < end; p++) if (*p < '0' || *p > '9') return 0;
    char *dig = xstrndup((const char *)digits, (size_t)(end - digits));
    char *r = big_norm(dig); free(dig);
    if (neg && strcmp(r, "0")) { Buf b; buf_init(&b); buf_putc(&b, '-'); buf_append(&b, r); free(r); r = buf_take(&b); }
    *out = r; return 1;
}
static char *big_to_bin(const char *abs) {
    if (!strcmp(abs, "0")) return xstrdup("0");
    char *cur = xstrdup(abs); Buf rev; buf_init(&rev);
    while (strcmp(cur, "0")) {
        int rem = 0; Buf q; buf_init(&q);
        for (char *d = cur; *d; d++) { int v = rem * 10 + (*d - '0'); if (q.len || v / 2) buf_putc(&q, (char)('0' + v / 2)); rem = v % 2; }
        buf_putc(&rev, (char)('0' + rem));
        char *nq = buf_take(&q); free(cur); cur = nq; if (!cur[0]) { free(cur); cur = xstrdup("0"); }
    }
    free(cur);
    Buf out; buf_init(&out);
    for (int i = rev.len - 1; i >= 0; i--) buf_putc(&out, rev.data[i]);
    free(rev.data);
    return buf_take(&out);
}
static char *big_from_bin(const char *bin) {
    char *r = xstrdup("0");
    for (const char *p = bin; *p; p++) {
        char *t = big_mul_abs(r, "2"); free(r); r = t;
        if (*p == '1') { char *u = big_add_abs(r, "1"); free(r); r = u; }
    }
    return r;
}
static char *big_pow2_str(int bits);
static char *big_twos(const char *s, const char *pow2) {
    if (s[0] != '-') return xstrdup(s);
    char *r = big_sub_abs(pow2, s + 1); return r;
}
static char *big_bitop(const char *a, const char *b, int op) {
    char *ba = big_to_bin(a[0] == '-' ? a + 1 : a), *bb = big_to_bin(b[0] == '-' ? b + 1 : b);
    size_t la = strlen(ba), lb = strlen(bb); int wbits = (int)((la > lb ? la : lb) + 2);
    free(ba); free(bb);
    char *pow2 = big_pow2_str(wbits), *half = big_pow2_str(wbits - 1);
    char *ta = big_twos(a, pow2), *tb = big_twos(b, pow2);
    char *xba = big_to_bin(ta), *xbb = big_to_bin(tb);
    size_t xla = strlen(xba), xlb = strlen(xbb);
    char *out = xmalloc((size_t)wbits + 1); out[wbits] = 0;
    for (size_t i = 0; i < (size_t)wbits; i++) {
        int da = i < xla ? xba[xla - 1 - i] - '0' : 0;
        int db = i < xlb ? xbb[xlb - 1 - i] - '0' : 0;
        int v = op == OP_BAND ? (da & db) : (op == OP_BOR ? (da | db) : (da ^ db));
        out[wbits - 1 - i] = (char)('0' + v);
    }
    char *r = big_from_bin(out);
    if (big_cmp_abs(r, half) >= 0) {
        char *mag = big_sub_abs(pow2, r); free(r);
        Buf t; buf_init(&t); buf_putc(&t, '-'); buf_append(&t, mag); free(mag);
        r = buf_take(&t);
    }
    free(ta); free(tb); free(xba); free(xbb); free(out); free(pow2); free(half);
    return r;
}
static char *big_shift(const char *a, const char *b, int left) {
    long k = strtol(b, NULL, 10);
    if (k < 0) { left = !left; k = -k; }
    if (k > 100000) k = 100000;
    int neg = a[0] == '-'; const char *abs = neg ? a + 1 : a;
    if (left) {
        char *ba = big_to_bin(abs); Buf out; buf_init(&out); buf_append(&out, ba);
        for (long i = 0; i < k; i++) buf_putc(&out, '0');
        char *bin = buf_take(&out); char *r = big_from_bin(bin); free(ba); free(bin);
        if (neg && strcmp(r, "0")) { Buf t; buf_init(&t); buf_putc(&t, '-'); buf_append(&t, r); free(r); return buf_take(&t); }
        return r;
    }
    if (k == 0) return xstrdup(a);
    char *work = xstrdup(abs);
    if (neg) {
        char *p = big_pow2_str((int)k); char *m1 = big_sub_abs(p, "1"); free(p);
        char *sum = big_add_abs(work, m1); free(work); free(m1); work = sum;
    }
    char *ba = big_to_bin(work); free(work);
    size_t n = strlen(ba); char *r;
    if ((long)n > k) { char *bin = xstrndup(ba, n - (size_t)k); r = big_from_bin(bin); free(bin); }
    else r = xstrdup("0");
    free(ba);
    if (neg && strcmp(r, "0")) { Buf t; buf_init(&t); buf_putc(&t, '-'); buf_append(&t, r); free(r); return buf_take(&t); }
    return r;
}
static char *big_pow2_str(int bits) {
    if (bits <= 0) return xstrdup("1");
    char *r = xstrdup("1");
    for (int i = 0; i < bits; i++) { char *t = big_mul_abs(r, "2"); free(r); r = t; }
    return r;
}
static char *big_u_n(const char *src, int bits) {
    if (bits <= 0) return xstrdup("0");
    int neg = src[0] == '-'; const char *p = neg ? src + 1 : src;
    char *mod = big_pow2_str(bits);
    char *rem = NULL; char *q = big_divmod_abs(p, mod, &rem); free(q);
    if (neg && strcmp(rem, "0")) { char *t = big_sub_abs(mod, rem); free(rem); rem = t; }
    free(mod);
    return rem;
}
static Value bigint_from_cstr(VM *vm, const char *src, int *ok) {
    char *norm = NULL;
    if (!bigint_parse_str(src, &norm)) {
        if (ok) *ok = 0;
        if (vm) vm_throw_named(vm, "SyntaxError", "Cannot convert to BigInt");
        return v_undef();
    }
    if (ok) *ok = 1;
    Obj *o = obj_new(OBJ_OBJECT);
    if (vm) o->proto = vm->bigint_proto ? vm->bigint_proto : vm->object_proto;
    obj_set(o, "__bigint", v_str(norm));
    free(norm);
    if (vm) {
        def_native(o, "toString", B_BIGINT_TOSTRING);
        def_native(o, "toLocaleString", B_BIGINT_LOCALE);
        def_native(o, "valueOf", B_BIGINT_VALUEOF);
    }
    return v_obj(o);
}
static Value bigint_make_str(VM *vm, char *s) { Value v = bigint_from_cstr(vm, s, NULL); free(s); return v; }
static int bigint_coerce_str(VM *vm, Value v, char **out) {
    if (!big_is(v) && v.t == V_OBJ && v.u.o && obj_has_boxed_prim(v.u.o)) {
        Value pv = obj_get_boxed_prim(v.u.o);
        if (big_is(pv)) v = pv;
    }
    if (big_is(v)) { Value x = obj_get(v.u.o, "__bigint"); *out = xstrdup(x.t == V_STR && x.u.s ? x.u.s : "0"); return 1; }
    if (v.t == V_STR) {
        const char *ss = v.u.s ? v.u.s : "";
        const char *p = ss;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) { *out = xstrdup("0"); return 1; }
        if (bigint_parse_str(ss, out)) return 1;
        return 0;
    }
    if (v.t == V_NUM) {
        if (!isfinite(v.u.n) || trunc(v.u.n) != v.u.n) return 0;
        char buf[64]; snprintf(buf, sizeof(buf), "%.0f", v.u.n); *out = xstrdup(buf); return 1;
    }
    if (v.t == V_BOOL) { *out = xstrdup(v.u.b ? "1" : "0"); return 1; }
    return 0;
}
static int bigint_cmp_str(const char *a, const char *b) {
    int na = a[0] == '-', nb = b[0] == '-';
    const char *pa = na ? a + 1 : a, *pb = nb ? b + 1 : b;
    if (na != nb) return na ? -1 : 1;
    int c = big_cmp_abs(pa, pb);
    return na ? -c : c;
}
static char *bigint_add_str(const char *a, const char *b) {
    int na = a[0] == '-', nb = b[0] == '-';
    const char *pa = na ? a + 1 : a, *pb = nb ? b + 1 : b;
    if (na == nb) { char *r = big_add_abs(pa, pb); if (na && strcmp(r, "0")) { Buf x; buf_init(&x); buf_putc(&x, '-'); buf_append(&x, r); free(r); return buf_take(&x); } return r; }
    int c = big_cmp_abs(pa, pb);
    if (!c) return xstrdup("0");
    char *r = c > 0 ? big_sub_abs(pa, pb) : big_sub_abs(pb, pa);
    int neg = c > 0 ? na : nb;
    if (neg && strcmp(r, "0")) { Buf x; buf_init(&x); buf_putc(&x, '-'); buf_append(&x, r); free(r); return buf_take(&x); }
    return r;
}
static char *bigint_neg_str(const char *a) {
    if (!strcmp(a, "0")) return xstrdup("0");
    if (a[0] == '-') return xstrdup(a + 1);
    Buf b; buf_init(&b); buf_putc(&b, '-'); buf_append(&b, a); return buf_take(&b);
}
static Value bigint_apply(VM *vm, int op, Value l, Value r, int *handled) {
    if (!(big_is(l) || big_is(r))) return v_undef();
    char *a = NULL, *b = NULL;
    int ac = bigint_coerce_str(vm, l, &a), bc = bigint_coerce_str(vm, r, &b);
    if ((op == OP_EQ || op == OP_NE || op == OP_SEQ || op == OP_SNEQ)) {
        *handled = 1;
        int lb = big_is(l), rb = big_is(r);
        int eq;
        if (op == OP_SEQ || op == OP_SNEQ)
            eq = lb && rb && bigint_cmp_str(a, b) == 0;
        else
            eq = ac && bc && bigint_cmp_str(a, b) == 0;
        free(a); free(b);
        if (op == OP_EQ || op == OP_SEQ) return v_bool(eq);
        return v_bool(!eq);
    }
    int arithop = (op == OP_ADD || op == OP_SUB || op == OP_MUL || op == OP_DIV || op == OP_MOD ||
                   op == OP_POW || op == OP_BAND || op == OP_BOR || op == OP_BXOR ||
                   op == OP_SHL || op == OP_SHR || op == OP_USHR);
    if (arithop) {
        *handled = 1;
        if (!big_is(l) || !big_is(r) || op == OP_USHR) {
            free(a); free(b);
            vm_throw_named(vm, "TypeError", "Cannot mix BigInt and other types");
            return v_undef();
        }
    }
    if (!ac || !bc) { free(a); free(b); if (op == OP_ADD || op == OP_SUB || op == OP_MUL || op == OP_DIV || op == OP_MOD || op == OP_POW || op == OP_LT || op == OP_GT || op == OP_LE || op == OP_GE || op == OP_BAND || op == OP_BOR || op == OP_BXOR || op == OP_SHL || op == OP_SHR) { *handled = 1; vm_throw_named(vm, "TypeError", "Cannot mix BigInt and other types"); return v_undef(); } return v_undef(); }
    if (op == OP_ADD || op == OP_SUB || op == OP_MUL || op == OP_DIV || op == OP_MOD || op == OP_POW ||
        op == OP_BAND || op == OP_BOR || op == OP_BXOR || op == OP_SHL || op == OP_SHR ||
        op == OP_LT || op == OP_GT || op == OP_LE || op == OP_GE) *handled = 1;
    Value out = v_undef();
    switch (op) {
    case OP_ADD: { char *x = bigint_add_str(a, b); out = bigint_make_str(vm, x); break; }
    case OP_SUB: { char *nb = bigint_neg_str(b); char *x = bigint_add_str(a, nb); free(nb); out = bigint_make_str(vm, x); break; }
    case OP_MUL: {
        int na = a[0] == '-', nb = b[0] == '-';
        char *x = big_mul_abs(na ? a + 1 : a, nb ? b + 1 : b);
        if ((na != nb) && strcmp(x, "0")) { Buf t; buf_init(&t); buf_putc(&t, '-'); buf_append(&t, x); free(x); out = bigint_from_cstr(vm, buf_take(&t), NULL); }
        else out = bigint_make_str(vm, x);
        break;
    }
    case OP_DIV: case OP_MOD: {
        if (!strcmp(b, "0")) { vm_throw_named(vm, "RangeError", "Division by zero"); free(a); free(b); return v_undef(); }
        int na = a[0] == '-', nb = b[0] == '-';
        char *rem = NULL;
        char *q = big_divmod_abs(na ? a + 1 : a, nb ? b + 1 : b, &rem);
        const char *use = op == OP_DIV ? q : rem;
        int neg = (op == OP_DIV) ? (na != nb) : na;
        if (neg && strcmp(use, "0")) { Buf t; buf_init(&t); buf_putc(&t, '-'); buf_append(&t, use); out = bigint_from_cstr(vm, buf_take(&t), NULL); }
        else out = bigint_from_cstr(vm, use, NULL);
        free(q); free(rem);
        break;
    }
    case OP_POW: {
        if (b[0] == '-') { vm_throw_named(vm, "RangeError", "Exponent must be positive"); free(a); free(b); return v_undef(); }
        long e = strtol(b, NULL, 10); if (e > 100000) e = 100000;
        char *res = xstrdup("1"); char *base = big_norm(a);
        while (e > 0) { if (e & 1) { char *t = big_mul_abs(res, base); free(res); res = t; } char *sq = big_mul_abs(base, base); free(base); base = sq; e >>= 1; }
        free(base); out = bigint_make_str(vm, res); break;
    }
    case OP_BAND: case OP_BOR: case OP_BXOR: {
        char *x = big_bitop(a, b, op);
        if (!x) { vm_throw_named(vm, "TypeError", "BigInt bitwise operation unsupported for negative values"); out = v_undef(); }
        else out = bigint_make_str(vm, x);
        break;
    }
    case OP_SHL: case OP_SHR: {
        char *x = big_shift(a, b, op == OP_SHL);
        if (!x) { vm_throw_named(vm, "TypeError", "BigInt shift unsupported for negative values"); out = v_undef(); }
        else out = bigint_make_str(vm, x);
        break;
    }
    case OP_LT: case OP_GT: case OP_LE: case OP_GE: {
        int c = bigint_cmp_str(a, b);
        if (op == OP_LT) out = v_bool(c < 0); else if (op == OP_GT) out = v_bool(c > 0);
        else if (op == OP_LE) out = v_bool(c <= 0); else out = v_bool(c >= 0);
        break;
    }
    default: *handled = 0; break;
    }
    free(a); free(b);
    return out;
}
static int bigint_cmp_double(const char *a, double d, int *ordered) {
    if (isnan(d)) { *ordered = 0; return 0; }
    *ordered = 1;
    if (d == INFINITY) return -1;
    if (d == -INFINITY) return 1;
    double t = trunc(d);
    char buf[512];
    if (t == 0) strcpy(buf, "0");
    else snprintf(buf, sizeof(buf), "%.0f", t);
    char *tn = big_norm(buf);
    int c = bigint_cmp_str(a, tn);
    free(tn);
    if (c != 0) return c;
    if (d > t) return -1;
    if (d < t) return 1;
    return 0;
}
static int bigint_cmp_other(const char *a, Value other, int *ordered) {
    *ordered = 1;
    if (big_is(other)) {
        Value ov = obj_get(other.u.o, "__bigint");
        const char *os = ov.t == V_STR && ov.u.s ? ov.u.s : "0";
        return bigint_cmp_str(a, os);
    }
    if (other.t == V_STR) {
        const char *ss = other.u.s ? other.u.s : "";
        const char *p = ss;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) return bigint_cmp_str(a, "0");
        char *b = NULL;
        if (!bigint_parse_str(ss, &b)) { *ordered = 0; return 0; }
        int c = bigint_cmp_str(a, b);
        free(b);
        return c;
    }
    if (other.t == V_UNDEF) { *ordered = 0; return 0; }
    if (other.t == V_NULL) return bigint_cmp_str(a, "0");
    if (other.t == V_BOOL) return bigint_cmp_str(a, other.u.b ? "1" : "0");
    if (other.t == V_NUM) return bigint_cmp_double(a, other.u.n, ordered);
    *ordered = 0;
    return 0;
}
static Value bigint_rel_compare(VM *vm, int op, Value l, Value r, int *done) {
    if (!(big_is(l) || big_is(r))) return v_undef();
    *done = 1;
    if ((l.t == V_OBJ && l.u.o && l.u.o->type == OBJ_SYMBOL) ||
        (r.t == V_OBJ && r.u.o && r.u.o->type == OBJ_SYMBOL)) {
        vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a number");
        return v_undef();
    }
    int big_left = big_is(l);
    Value bigv = big_left ? l : r;
    Value other = big_left ? r : l;
    Value bv = obj_get(bigv.u.o, "__bigint");
    const char *a = bv.t == V_STR && bv.u.s ? bv.u.s : "0";
    int ordered = 0;
    int c = bigint_cmp_other(a, other, &ordered);
    if (!ordered) return v_bool(0);
    if (!big_left) c = -c;
    int res = op == OP_LT ? c < 0 : (op == OP_GT ? c > 0 : (op == OP_LE ? c <= 0 : c >= 0));
    return v_bool(res);
}
static void symbol_attach_proto(VM *vm, Obj *sym) {
    if (!vm || !vm->global) return;
    Value sc = env_get(vm->global, "Symbol");
    if (sc.t == V_OBJ) {
        Value pv = obj_get(sc.u.o, "prototype");
        if (pv.t == V_OBJ) sym->proto = pv.u.o;
    }
}
static char *group_digit_string(const char *s) {
    int neg = s[0] == '-'; const char *p = neg ? s + 1 : s;
    size_t n = strlen(p); Buf b; buf_init(&b);
    if (neg) buf_putc(&b, '-');
    for (size_t i = 0; i < n; i++) { if (i && (n - i) % 3 == 0) buf_putc(&b, ','); buf_putc(&b, p[i]); }
    return buf_take(&b);
}
static Value intl_segmenter_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_seg_proto ? vm->intl_seg_proto : vm->object_proto; o->proto = vm->intl_seg_proto ? vm->intl_seg_proto : vm->object_proto;
    Value opts = argc > 1 ? argv[1] : v_undef();
    const char *gran = "grapheme";
    if (opts.t == V_OBJ) { Value g = get_property(vm, opts, "granularity"); if (g.t != V_UNDEF) { const char *gs = value_to_cstring(vm, g); if (!strcmp(gs,"word") || !strcmp(gs,"sentence")) gran = gs; } }
    obj_set(o, "__gran", v_str(gran));
    obj_set(o, "__locale", argc > 0 && argv[0].t != V_UNDEF ? argv[0] : v_str("en-US"));
    def_native(o, "segment", B_SEG_SEGMENT);
    def_native(o, "resolvedOptions", B_SEG_RESOLVED);
    return v_obj(o);
}
static Value seg_segment(VM *vm, Value thisv, int argc, Value *argv) {
    if (argc < 1) return v_obj(obj_new(OBJ_ARRAY));
    const char *inp = value_to_cstring(vm, argv[0]);
    const char *gran = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__gran")) : xstrdup("grapheme");
    Obj *out = obj_new(OBJ_ARRAY); size_t len = strlen(inp);
    if (!strcmp(gran, "grapheme")) {
        size_t i = 0; while (i < len) { size_t j = i + 1; while (j < len && ((unsigned char)inp[j] & 0xC0) == 0x80) j++;
            Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "segment", v_str_take(xstrndup(inp + i, j - i))); obj_set(o, "index", v_num((double)i)); obj_set(o, "input", v_str(inp)); array_push_raw(out, v_obj(o)); i = j; }
    } else if (!strcmp(gran, "word")) {
        size_t i = 0; while (i < len) { while (i < len && isspace((unsigned char)inp[i])) i++; if (i >= len) break; size_t j = i; while (j < len && !isspace((unsigned char)inp[j])) j++;
            Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "segment", v_str_take(xstrndup(inp + i, j - i))); obj_set(o, "index", v_num((double)i)); obj_set(o, "input", v_str(inp)); obj_set(o, "isWordLike", v_bool(1)); array_push_raw(out, v_obj(o)); i = j; }
    } else {
        size_t i = 0; while (i < len) { size_t j = i; while (j < len) { char c = inp[j++]; if ((c == '.' || c == '!' || c == '?') && (j >= len || isspace((unsigned char)inp[j]))) break; }
            while (j < len && isspace((unsigned char)inp[j])) j++;
            Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "segment", v_str_take(xstrndup(inp + i, j - i))); obj_set(o, "index", v_num((double)i)); obj_set(o, "input", v_str(inp)); array_push_raw(out, v_obj(o)); i = j; }
    }
    return v_obj(out);
}
static Value intl_durfmt_new(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_durfmt_proto ? vm->intl_durfmt_proto : vm->object_proto; o->proto = vm->intl_durfmt_proto ? vm->intl_durfmt_proto : vm->object_proto;
    Value opts = argc > 1 ? argv[1] : v_undef();
    const char *style = "long";
    if (opts.t == V_OBJ) { Value st = get_property(vm, opts, "style"); if (st.t != V_UNDEF) style = value_to_cstring(vm, st); }
    obj_set(o, "__style", v_str(style));
    def_native(o, "format", B_DF_FORMAT);
    def_native(o, "formatToParts", B_DF_PARTS);
    return v_obj(o);
}
static const char *dur_units[] = {"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
static const char *dur_long_s[] = {"year","month","week","day","hour","minute","second","millisecond","microsecond","nanosecond"};
static const char *dur_long_p[] = {"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
static const char *dur_short[] = {"yr","mo","wk","d","hr","min","sec","ms","μs","ns"};
static char *dur_format_value(VM *vm, Value thisv, Value dur, Obj **parts_out) {
    const char *style = thisv.t == V_OBJ ? value_to_cstring(vm, get_property(vm, thisv, "__style")) : xstrdup("long");
    Buf b; buf_init(&b); Obj *parts = parts_out ? obj_new(OBJ_ARRAY) : NULL; int first = 1;
    if (dur.t == V_OBJ) for (int i = 0; i < 10; i++) {
        Value v = get_property(vm, dur, dur_units[i]);
        double d = v.t == V_UNDEF ? 0 : value_to_number(v);
        if (d == 0) continue;
        if (!first) { if (parts) { Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str("literal")); obj_set(p, "value", v_str(", ")); array_push_raw(parts, v_obj(p)); } buf_append(&b, ", "); }
        first = 0;
        char nb[64]; snprintf(nb, sizeof(nb), "%.0f", d);
        const char *unit = !strcmp(style, "short") ? dur_short[i] : (d == 1 ? dur_long_s[i] : dur_long_p[i]);
        buf_append(&b, nb);
        buf_putc(&b, ' ');
        buf_append(&b, unit);
        if (parts) { Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str("integer")); obj_set(p, "value", v_str(nb)); obj_set(p, "unit", v_str(dur_units[i])); array_push_raw(parts, v_obj(p)); Obj *q = obj_new(OBJ_OBJECT); obj_set(q, "type", v_str("unit")); obj_set(q, "value", v_str(unit)); obj_set(q, "unit", v_str(dur_units[i])); array_push_raw(parts, v_obj(q)); }
    }
    if (parts_out) *parts_out = parts;
    return buf_take(&b);
}
static void ws_fire(VM *vm, Value ws, const char *type, Value extra_key, Value extra_val) {
    if (ws.t != V_OBJ) return;
    Obj *ev = obj_new(OBJ_OBJECT);
    obj_set(ev, "type", v_str(type)); obj_set(ev, "target", ws); obj_set(ev, "currentTarget", ws);
    if (extra_key.t == V_STR) obj_set(ev, extra_key.u.s, extra_val);
    char onkey[64]; snprintf(onkey, sizeof(onkey), "on%s", type);
    Value cb = get_property(vm, ws, onkey);
    if (promise_then_callable(cb)) { Value a[1] = { v_obj(ev) }; call_value(vm, cb, ws, 1, a); }
    Value lv = get_property(vm, ws, "__listeners");
    if (lv.t == V_OBJ && lv.u.o->type == OBJ_ARRAY) {
        Obj *list = lv.u.o;
        for (int i = 0; i < list->len; i++) {
            Value rec = list->items[i];
            if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
            char *rt = value_to_cstring(vm, rec.u.o->items[0]);
            int match = !strcmp(rt, type); free(rt);
            if (match) { Value fn = rec.u.o->items[1]; Value a[1] = { v_obj(ev) }; call_value(vm, fn, ws, 1, a); }
        }
    }
}
static void ws_send_frame(VM *vm, Value thisv, const char *data, size_t len, int opcode);
static Obj *ws_sockets[64];
static void modnet_gc_mark(void);
static void moddg_gc_mark(void);
static void modmore_gc_mark(void);
static void es_gc_mark(void);
static void mcl_gc_mark(void);
static void msqlite_gc_mark(void);
static void mtrs_gc_mark(void);
static void mzx_gc_mark(void);
static void mme_gc_mark(void);
static void msc_gc_mark(void);
static void gc_mark_extra_roots(void) { for (int i = 0; i < 64; i++) if (ws_sockets[i]) gc_mark_obj(ws_sockets[i]); es_gc_mark(); modnet_gc_mark(); moddg_gc_mark(); modmore_gc_mark(); mcl_gc_mark(); msqlite_gc_mark(); mtrs_gc_mark(); mzx_gc_mark(); mme_gc_mark(); msc_gc_mark(); }
static char *ws_rbuf[64];
static size_t ws_rlen[64];
static int ws_count = 0;
static void ws_pump(VM *vm) {
    for (int wi = 0; wi < ws_count; wi++) {
        Obj *ws = ws_sockets[wi];
        if (!ws) continue;
        Value rsv = obj_get(ws, "readyState");
        if (rsv.t != V_NUM || (int)rsv.u.n != 1) continue;
        Value fdv = obj_get(ws, "__fd"); int fd = fdv.t == V_NUM ? (int)fdv.u.n : -1;
        if (fd < 0) continue;
        char tmp[8192];
        for (;;) {
            ssize_t n = recv(fd, tmp, sizeof(tmp), MSG_DONTWAIT);
            if (n > 0) {
                ws_rbuf[wi] = xrealloc(ws_rbuf[wi], ws_rlen[wi] + (size_t)n);
                memcpy(ws_rbuf[wi] + ws_rlen[wi], tmp, (size_t)n);
                ws_rlen[wi] += (size_t)n;
            } else break;
        }
        while (ws_rlen[wi] >= 2) {
            unsigned char *b = (unsigned char *)ws_rbuf[wi];
            int op = b[0] & 0x0F; int masked = b[1] & 0x80; size_t plen = b[1] & 0x7F; size_t off = 2; 
            if (plen == 126) { if (ws_rlen[wi] < 4) break; plen = ((size_t)b[2] << 8) | b[3]; off = 4; }
            else if (plen == 127) { if (ws_rlen[wi] < 10) break; plen = 0; for (int i = 0; i < 8; i++) plen = (plen << 8) | b[2 + i]; off = 10; }
            size_t maskoff = off; if (masked) off += 4;
            if (ws_rlen[wi] < off + plen) break;
            char *payload = xmalloc(plen + 1);
            for (size_t i = 0; i < plen; i++) payload[i] = masked ? (char)(b[off + i] ^ b[maskoff + (i % 4)]) : (char)b[off + i];
            payload[plen] = 0;
            ws_rlen[wi] -= off + plen;
            if (ws_rlen[wi] > 0) memmove(ws_rbuf[wi], ws_rbuf[wi] + off + plen, ws_rlen[wi]);
            Value wsv = v_obj(ws);
            if (op == 1) {
                Value sv = v_str_take(payload);
                ws_fire(vm, wsv, "message", v_str("data"), sv);
                payload = NULL;
            } else if (op == 2) {
                Obj *ba = obj_new(OBJ_ARRAY);
                for (size_t i = 0; i < plen; i++) array_push_raw(ba, v_num((unsigned char)payload[i]));
                ws_fire(vm, wsv, "message", v_str("data"), v_obj(ba));
            } else if (op == 8) {
                obj_set(ws, "readyState", v_num(3));
                close(fd); obj_set(ws, "__fd", v_num(-1));
                ws_fire(vm, wsv, "close", v_undef(), v_undef());
            } else if (op == 9) {
                ws_send_frame(vm, wsv, payload, plen, 10);
            }
            if (payload) free(payload);
            if (vm->failed) break;
        }
    }
}
static int ws_has_open(VM *vm) {
    (void)vm;
    for (int i = 0; i < ws_count; i++) {
        Obj *ws = ws_sockets[i]; if (!ws) continue;
        Value rsv = obj_get(ws, "readyState");
        if (rsv.t == V_NUM && (int)rsv.u.n == 1) return 1;
    }
    return 0;
}
static int ws_wait(VM *vm) {
    if (!ws_has_open(vm)) return 0;
    fd_set rfds; FD_ZERO(&rfds); int maxfd = -1;
    for (int i = 0; i < ws_count; i++) {
        Obj *ws = ws_sockets[i]; if (!ws) continue;
        Value rsv = obj_get(ws, "readyState"); if (rsv.t != V_NUM || (int)rsv.u.n != 1) continue;
        Value fdv = obj_get(ws, "__fd"); int fd = fdv.t == V_NUM ? (int)fdv.u.n : -1;
        if (fd >= 0) { FD_SET(fd, &rfds); if (fd > maxfd) maxfd = fd; }
    }
    if (maxfd >= 0) { struct timeval tv; tv.tv_sec = 0; tv.tv_usec = 50000; int sr=select(maxfd + 1, &rfds, NULL, NULL, &tv); (void)sr; ws_pump(vm); }
    return 1;
}
static void task_push_fn(VM *vm, Value fn, int argc, Value *argv) {
    if (vm->task_count == vm->task_cap) { vm->task_cap = vm->task_cap ? vm->task_cap * 2 : 8; vm->tasks = xrealloc(vm->tasks, sizeof(Task) * (size_t)vm->task_cap); }
    Task *t = &vm->tasks[vm->task_count++];
    t->id = ++vm->next_task_id; t->fn = fn; t->argc = argc; t->repeat = 0;
    t->argv = argc ? xmalloc(sizeof(Value) * (size_t)argc) : NULL;
    for (int i = 0; i < argc; i++) t->argv[i] = argv[i];
}
static int ws_connect_url(VM *vm, const char *url, Obj *ws) {
    if (strncmp(url, "ws://", 5) != 0) { vm_throw_named(vm, "SyntaxError", "Only ws:// URLs are supported"); return -1; }
    const char *p = url + 5, *slash = strchr(p, '/');
    char host[256] = {0}; int port = 80; const char *path = slash ? slash : "/";
    size_t hlen = slash ? (size_t)(slash - p) : strlen(p);
    if (hlen >= sizeof(host)) hlen = sizeof(host) - 1;
    memcpy(host, p, hlen); host[hlen] = 0;
    char *colon = strrchr(host, ':');
    if (colon) { *colon = 0; port = atoi(colon + 1); if (port <= 0) port = 80; }
    char portstr[16]; snprintf(portstr, sizeof(portstr), "%d", port);
    struct addrinfo hints; memset(&hints, 0, sizeof(hints)); hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, portstr, &hints, &res) != 0 || !res) { vm_throw_named(vm, "Error", "WebSocket: cannot resolve host"); return -1; }
    int fd = -1;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol); if (fd < 0) continue;
        int fl = fcntl(fd, F_GETFL, 0); fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (rc < 0 && errno == EINPROGRESS) {
            fd_set wfds; FD_ZERO(&wfds); FD_SET(fd, &wfds);
            struct timeval tv; tv.tv_sec = 3; tv.tv_usec = 0;
            if (select(fd + 1, NULL, &wfds, NULL, &tv) > 0) { int soerr = 0; socklen_t sl = sizeof(soerr); getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl); if (soerr == 0) rc = 0; }
        }
        if (rc == 0) { fcntl(fd, F_SETFL, fl); break; }
        close(fd); fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) { vm_throw_named(vm, "Error", "WebSocket: connection failed"); return -1; }
    static unsigned seed = 0x1234abcd;
    unsigned char keyraw[16]; for (int i = 0; i < 16; i++) { seed = seed * 1103515245u + 12345u; keyraw[i] = (unsigned char)(seed >> 16); }
    char *key = b64_encode_cstr((char *)keyraw, 16);
    char req[2048];
    int rn = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n", path, host, port, key);
    free(key);
    if (send(fd, req, (size_t)rn, 0) != rn) { close(fd); vm_throw_named(vm, "Error", "WebSocket: handshake write failed"); return -1; }
    char resp[4096]; int total = 0; ssize_t r;
    while (total < (int)sizeof(resp) - 1) {
        r = recv(fd, resp + total, sizeof(resp) - 1 - (size_t)total, 0);
        if (r <= 0) break; total += (int)r; resp[total] = 0;
        if (strstr(resp, "\r\n\r\n")) break;
    }
    if (total <= 0 || strstr(resp, " 101 ") == NULL) { close(fd); vm_throw_named(vm, "Error", "WebSocket: handshake failed"); return -1; }
    obj_set(ws, "__fd", v_num(fd));
    return fd;
}
static Value websocket_new(VM *vm, int argc, Value *argv) {
    if (argc < 1) { vm_throw_named(vm, "TypeError", "WebSocket requires a URL"); return v_undef(); }
    char *url = value_to_cstring(vm, argv[0]);
    Obj *ws = obj_new(OBJ_OBJECT);
    if (vm->global) {
        Value ctor = env_get(vm->global, "WebSocket");
        Value pv = ctor.t == V_OBJ ? obj_get(ctor.u.o, "prototype") : v_undef();
        if (pv.t == V_OBJ) ws->proto = pv.u.o;
    }
    obj_set(ws, "__url", v_str(url));
    obj_set(ws, "url", v_str(url));
    obj_set(ws, "readyState", v_num(0));
    obj_set(ws, "binaryType", v_str("blob"));
    obj_set(ws, "bufferedAmount", v_num(0));
    obj_set(ws, "protocol", v_str("")); obj_set(ws, "extensions", v_str(""));
    const char *proto = "open";
    obj_set(ws, "onopen", v_null()); obj_set(ws, "onmessage", v_null()); obj_set(ws, "onerror", v_null()); obj_set(ws, "onclose", v_null());
    obj_set(ws, "__listeners", v_obj(obj_new(OBJ_ARRAY)));
    def_native(ws, "addEventListener", B_ET_ADD);
    def_native(ws, "removeEventListener", B_ET_REMOVE);
    def_native(ws, "dispatchEvent", B_ET_DISPATCH);
    def_native(ws, "send", B_WS_SEND);
    def_native(ws, "close", B_WS_CLOSE);
    (void)proto;
    if (ws_connect_url(vm, url, ws) >= 0) {
        if (ws_count < 64) { ws_sockets[ws_count] = ws; ws_rbuf[ws_count] = NULL; ws_rlen[ws_count] = 0; ws_count++; }
        Value wsv = v_obj(ws);
        Value task = make_native_value(B_WS_OPEN_TASK, "ws_open_task");
        task_push_fn(vm, task, 1, &wsv);
    } else { vm->throwing = 0; vm->thrown = v_undef(); obj_set(ws, "readyState", v_num(3)); Value errv = v_obj(ws); Value task = make_native_value(B_WS_EVENT_TASK, "ws_error_task"); task_push_fn(vm, task, 2, (Value[]){ v_str("error"), errv }); }
    free(url);
    return v_obj(ws);
}
static void ws_send_frame(VM *vm, Value thisv, const char *data, size_t len, int opcode) {
    if (thisv.t != V_OBJ) return;
    int fd = (int)value_to_number(get_property(vm, thisv, "__fd"));
    if (fd < 0) return;
    unsigned char hdr[14]; size_t hn = 0;
    hdr[hn++] = (unsigned char)(0x80 | opcode);
    if (len < 126) hdr[hn++] = (unsigned char)(0x80 | len);
    else if (len < 65536) { hdr[hn++] = 0x80 | 126; hdr[hn++] = (unsigned char)((len >> 8) & 0xFF); hdr[hn++] = (unsigned char)(len & 0xFF); }
    else { hdr[hn++] = 0x80 | 127; for (int i = 7; i >= 0; i--) hdr[hn++] = (unsigned char)((len >> (i * 8)) & 0xFF); }
    unsigned char mask[4] = {0x12, 0x34, 0x56, 0x78};
    memcpy(hdr + hn, mask, 4); hn += 4;
    char *out = xmalloc(hn + len);
    memcpy(out, hdr, hn);
    for (size_t i = 0; i < len; i++) out[hn + i] = (char)((unsigned char)data[i] ^ mask[i % 4]);
    size_t sent = 0; while (sent < hn + len) { ssize_t k = send(fd, out + sent, hn + len - sent, 0); if (k <= 0) break; sent += (size_t)k; }
    free(out);
}
static void style_parse_text(VM *vm, Value st, const char *text) {
    if (st.t != V_OBJ || !text) return;
    char *copy = xstrdup(text); char *save = NULL;
    for (char *part = strtok_r(copy, ";", &save); part; part = strtok_r(NULL, ";", &save)) {
        char *colon = strchr(part, ':'); if (!colon) continue;
        *colon = 0; char *k = part; char *v = colon + 1;
        while (*k == ' ' || *k == '\t') k++;
        while (*v == ' ' || *v == '\t') v++;
        char *e = v + strlen(v); while (e > v && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n')) *--e = 0;
        if (!*k) continue;
        int important = 0; size_t vlen = strlen(v);
        if (vlen >= 10 && !strcasecmp(v + vlen - 9, "important")) { important = 1; v[vlen - 9] = 0; e = v + strlen(v); while (e > v && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '!')) *--e = 0; }
        char camel[256]; int j = 0; for (int i = 0; k[i] && j < 250; i++) { if (k[i] == '-') { i++; if (!k[i]) break; camel[j++] = (char)toupper((unsigned char)k[i]); } else camel[j++] = k[i]; }
        camel[j] = 0;
        obj_set(st.u.o, camel, v_str(v));
        Value imp = get_property(vm, st, "__important");
        if (imp.t == V_OBJ) { if (important) obj_set(imp.u.o, camel, v_bool(1)); else { Prop *pr = obj_find_prop(imp.u.o, camel); if (pr) obj_set(imp.u.o, camel, v_bool(0)); } }
    }
    free(copy);
}
static Value make_simple_style(VM *vm) {
    Obj *st = obj_new(OBJ_OBJECT);
    VM *svm = vm ? vm : g_vm;
    if (svm && svm->css_style_decl_proto) st->proto = svm->css_style_decl_proto;
    obj_set(st, "__important", v_obj(obj_new(OBJ_OBJECT))); obj_set(st, "cssFloat", v_str("")); obj_set(st, "parentRule", v_null()); obj_set(st, "cssPropertyName", v_str(""));
    return v_obj(st);
}
static Value css_rule_list_new(VM *vm) {
    Obj *a = obj_new(OBJ_ARRAY);
    if (vm && vm->css_rule_list_proto) a->proto = vm->css_rule_list_proto;
    return v_obj(a);
}
static Value dom_ctor_kind(VM *vm, int kind, int argc, Value *argv) {
    if (kind == 7) { /* Attr */
        char *nm = argc > 0 ? value_to_cstring(vm, argv[0]) : xstrdup("");
        Value n = dom_new_node(2, nm);
        obj_set(n.u.o, "name", v_str(nm)); obj_set(n.u.o, "nodeName", v_str(nm)); free(nm);
        return n;
    }
    if (kind == 2) { /* Text */
        Value n = dom_new_node(3, "#text");
        if (argc > 0) { char *d = value_to_cstring(vm, argv[0]); obj_set(n.u.o, "data", v_str(d)); obj_set(n.u.o, "textContent", v_str(d)); free(d); }
        return n;
    }
    if (kind == 3) { /* Comment */
        Value n = dom_new_node(8, "#comment");
        if (argc > 0) { char *d = value_to_cstring(vm, argv[0]); obj_set(n.u.o, "data", v_str(d)); free(d); }
        return n;
    }
    if (kind == 4) { /* DocumentFragment */
        Value n = dom_new_node(11, "#document-fragment");
        obj_set(n.u.o, "nodeName", v_str("#document-fragment")); return n;
    }
    if (kind == 5) { /* ShadowRoot */
        Value n = dom_new_node(11, "#shadow-root"); return n;
    }
    const char *name = "DIV";
    if ((kind == 0 || kind == 1) && argc > 0 && argv[0].t == V_STR && argv[0].u.s) name = argv[0].u.s;
    if (kind == 6) name = "DIV";
    Value n = dom_new_node(1, kind == 1 || kind == 6 ? name : "DIV");
    obj_set(n.u.o, "style", make_simple_style(vm));
    obj_set(n.u.o, "attributes", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(n.u.o, "id", v_str("")); obj_set(n.u.o, "className", v_str(""));
    def_native(n.u.o, "setAttribute", B_DOM_SETATTR);
    def_native(n.u.o, "getAttribute", B_DOM_GETATTR);
    def_native(n.u.o, "hasAttribute", B_DOM_HASATTR);
    def_native(n.u.o, "removeAttribute", B_DOM_RM_ATTR);
    if (kind == 1 || kind == 2 || kind == 6) {

    }
    obj_set(n.u.o, "__proto_props__", v_bool(1));
    {
        struct { const char *name; const char *op; int id; } meths[] = {
            {"append","append",B_DOM_APPEND}, {"prepend","prepend",B_DOM_PREPEND}, {"remove","remove",B_DOM_REMOVE_EL},
            {"removeChild","removeChild",B_DOM_REMOVECHILD}, {"insertBefore","insertBefore",B_DOM_INSERTBEFORE}, {"replaceChildren","replaceChildren",B_DOM_REPLACECHILDREN},
            {"contains","contains",B_DOM_CONTAINS}, {"cloneNode","cloneNode",B_DOM_CLONE}
        };
        for (size_t i = 0; i < sizeof(meths)/sizeof(meths[0]); i++) {
            Value fn = make_native_value(meths[i].id, meths[i].name);
            if (fn.t == V_OBJ) obj_set(fn.u.o, "__op", v_str(meths[i].op));
            obj_set(n.u.o, meths[i].name, fn);
        }
        Value clv = make_native_value(B_DOM_CLASSLIST, "get classList");
        obj_define_accessor(n.u.o, "classList", clv, v_undef());
        obj_set(n.u.o, "__listeners", v_obj(obj_new(OBJ_ARRAY)));
    }
    return n;
}
static void css_add_matches(VM *vm, Value el, const char *sel_list, const char *decls, Obj *matched) {
    char *copy = xstrdup(sel_list); char *sv = NULL;
    for (char *part = strtok_r(copy, ",", &sv); part; part = strtok_r(NULL, ",", &sv)) {
        while (*part == ' ' || *part == '\t' || *part == '\n' || *part == '\r') part++;
        char *e = part + strlen(part); while (e > part && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
        if (!*part || part[0] == '@') continue;
        if (!dom_match_complex(vm, el, part, strlen(part))) continue;
        int spec = 1; const char *q = part; char last = ' ';
        for (; *q; q++) { if (*q == '#') { spec += 1000; last = '#'; } else if (*q == '.') { spec += 100; last = '.'; } else if (*q == ':' && q[1] != ':') { spec += 100; last = ':'; } else if (isalpha((unsigned char)*q) && last != '#' && last != '.' && last != ':' && last != '-') { spec += 1; last = 'a'; while (isalnum((unsigned char)*q) || *q == '-') q++; if (!*q) break; q--; } else if (*q != ' ') last = *q; }
        Obj *rec = obj_new(OBJ_ARRAY); array_push_raw(rec, v_num(spec)); array_push_raw(rec, v_str(decls)); array_push_raw(rec, v_str(part));
        array_push_raw(matched, v_obj(rec));
    }
    free(copy);
}
static void css_collect_style_rules(VM *vm, Value node, Value doc, Obj *matched, Value el) {
    if (node.t != V_OBJ) return;
    Value nt = get_property(vm, node, "nodeType"); int t = (int)value_to_number(nt);
    if (t == 1) {
        Value tg = get_property(vm, node, "tagName");
        if (tg.t == V_STR && tg.u.s && !strcasecmp(tg.u.s, "STYLE")) {
            Value tx = get_property(vm, node, "textContent"); const char *css = tx.t == V_STR && tx.u.s ? tx.u.s : "";
            const char *p = css;
            while (*p) {
                const char *lb = strchr(p, '{'); if (!lb) break;
                const char *rb = strchr(lb + 1, '}'); if (!rb) break;
                char *sel = xstrndup(p, (size_t)(lb - p)), *decls = xstrndup(lb + 1, (size_t)(rb - lb - 1));
                char *se = sel + strlen(sel); while (se > sel && (se[-1]==' '||se[-1]=='\t'||se[-1]=='\n'||se[-1]=='\r')) *--se = 0;
                if (sel[0] != '@' && !strstr(sel, "@")) css_add_matches(vm, el, sel, decls, matched);
                free(sel); free(decls); p = rb + 1;
            }
        }
    }
    Value ch = get_property(vm, node, "childNodes");
    if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) for (int i = 0; i < ch.u.o->len; i++) css_collect_style_rules(vm, ch.u.o->items[i], doc, matched, el);
}
static void css_apply_text(VM *vm, Obj *out, const char *text) {
    char *copy = xstrdup(text ? text : ""); char *save = NULL;
    for (char *part = strtok_r(copy, ";", &save); part; part = strtok_r(NULL, ";", &save)) {
        char *colon = strchr(part, ':'); if (!colon) continue;
        *colon = 0; char *k = part, *v = colon + 1;
        while (*k == ' ' || *k == '\t') k++; while (*v == ' ' || *v == '\t') v++;
        char *e = v + strlen(v); while (e > v && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
        if (!*k || !*v) continue;
        int imp = 0; size_t vl = strlen(v); if (vl >= 10 && !strcasecmp(v + vl - 9, "important")) { imp = 1; v[vl - 9] = 0; e = v + strlen(v); while (e > v && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '!')) *--e = 0; }
        char camel[256]; int j = 0; for (int i = 0; k[i] && j < 250; i++) { if (k[i] == '-') { i++; if (!k[i]) break; camel[j++] = (char)toupper((unsigned char)k[i]); } else camel[j++] = k[i]; }
        camel[j] = 0;
        Value old = obj_get(out, camel); int oldimp = get_property(vm, v_obj(out), "__imp").t == V_OBJ && value_to_bool(obj_get(get_property(vm, v_obj(out), "__imp").u.o, camel));
        if (old.t == V_UNDEF || imp || !oldimp) { obj_set(out, camel, v_str(v)); Value impo = get_property(vm, v_obj(out), "__imp"); if (impo.t == V_OBJ) obj_set(impo.u.o, camel, v_bool(imp)); }
    }
    free(copy);
}
static Value css_rule_new(VM *vm, const char *sel, const char *decls) {
    Obj *r = obj_new(OBJ_OBJECT);
    if (vm && vm->css_style_rule_proto) r->proto = vm->css_style_rule_proto;
    obj_set(r, "__selector", v_str(sel ? sel : "")); obj_set(r, "type", v_num(1)); obj_set(r, "parentStyleSheet", v_null()); obj_set(r, "parentRule", v_null()); obj_set(r, "cssRules", css_rule_list_new(vm)); obj_set(r, "keyText", v_str("")); obj_set(r, "keyframeRules", css_rule_list_new(vm)); obj_set(r, "conditionText", v_str("")); obj_set(r, "media", css_rule_list_new(vm)); obj_set(r, "href", v_null()); obj_set(r, "styleSheet", v_null()); obj_set(r, "supportsText", v_str("")); obj_set(r, "name", v_str("")); obj_set(r, "namespaceURI", v_str("")); obj_set(r, "prefix", v_null());
    Value st = make_simple_style(vm); if (decls) style_parse_text(vm, st, decls); obj_set(st.u.o, "parentRule", v_obj(r)); obj_set(r, "__style", st);
    return v_obj(r);
}
static void css_parse_rules_into(VM *vm, Obj *sheet, const char *text) {
    Value rules = get_property(vm, v_obj(sheet), "cssRules"); if (rules.t != V_OBJ || rules.u.o->type != OBJ_ARRAY) { rules = css_rule_list_new(vm); obj_set(sheet, "cssRules", rules); }
    const char *p = text ? text : "";
    while (*p) {
        const char *lb = strchr(p, '{'); if (!lb) break;
        const char *rb = strchr(lb + 1, '}'); if (!rb) break;
        char *sel = xstrndup(p, (size_t)(lb - p)); char *decls = xstrndup(lb + 1, (size_t)(rb - lb - 1));
        char *se = sel + strlen(sel); while (se > sel && (se[-1]==' '||se[-1]=='\t'||se[-1]=='\n'||se[-1]=='\r')) *--se = 0;
        if (sel[0] && sel[0] != '@') { Value rule = css_rule_new(vm, sel, decls); obj_set(rule.u.o, "parentStyleSheet", v_obj(sheet)); array_push_raw(rules.u.o, rule); }
        free(sel); free(decls); p = rb + 1;
    }
}
static Value css_sheet_for_style(VM *vm, Value snode) {
    Obj *sheet = obj_new(OBJ_OBJECT);
    if (vm && vm->css_style_sheet_proto) sheet->proto = vm->css_style_sheet_proto;
    obj_set(sheet, "cssRules", css_rule_list_new(vm));
    def_native(sheet, "insertRule", B_CSS_INSERT); def_native(sheet, "deleteRule", B_CSS_DELETE); def_native(sheet, "replaceSync", B_CSS_REPLACE);
    def_native(sheet, "addRule", B_CSS_INSERT); def_native(sheet, "removeRule", B_CSS_DELETE);
    obj_set(sheet, "ownerNode", snode); obj_set(sheet, "href", v_null()); obj_set(sheet, "disabled", v_bool(0)); obj_set(sheet, "type", v_str("text/css"));
    Value tx = get_property(vm, snode, "textContent"); if (tx.t == V_STR && tx.u.s) css_parse_rules_into(vm, sheet, tx.u.s);
    return v_obj(sheet);
}
static void css_collect_sheets(VM *vm, Value node, Obj *out) {
    if (node.t != V_OBJ) return;
    int nt = (int)value_to_number(get_property(vm, node, "nodeType"));
    if (nt == 1) {
        Value tg = get_property(vm, node, "tagName");
        if (tg.t == V_STR && tg.u.s) {
            if (!strcasecmp(tg.u.s, "STYLE")) array_push_raw(out, css_sheet_for_style(vm, node));
            else if (!strcasecmp(tg.u.s, "LINK")) { Value rel = get_property(vm, node, "rel"); if (rel.t == V_STR && rel.u.s && !strcasecmp(rel.u.s, "stylesheet")) { Obj *sh = obj_new(OBJ_OBJECT); obj_set(sh, "cssRules", v_obj(obj_new(OBJ_ARRAY))); obj_set(sh, "ownerNode", node); obj_set(sh, "href", get_property(vm, node, "href")); obj_set(sh, "disabled", v_bool(0)); array_push_raw(out, v_obj(sh)); } }
        }
    }
    Value ch = get_property(vm, node, "childNodes");
    if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) for (int i = 0; i < ch.u.o->len; i++) css_collect_sheets(vm, ch.u.o->items[i], out);
}
static Value get_computed_style(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "__imp", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(o, "getPropertyValue", make_native_value(B_COMPUTED_GET, "getPropertyValue"));
    obj_set(o, "getPropertyPriority", make_native_value(B_STYLE_PRIORITY, "getPropertyPriority"));
    obj_set(o, "setProperty", make_native_value(B_CSSTYLE, "setProperty"));
    obj_set(o, "removeProperty", make_native_value(B_STYLE_REMOVE, "removeProperty"));
    obj_set(o, "item", make_native_value(B_DOM_NOOP, "item")); obj_set(o, "length", v_num(0)); obj_set(o, "cssText", v_str("")); obj_set(o, "background", v_str("")); obj_set(o, "margin", v_str("0px")); obj_set(o, "padding", v_str("0px")); obj_set(o, "font", v_str("")); obj_set(o, "color", v_str("rgb(0, 0, 0)")); obj_set(o, "fontSize", v_str("16px")); obj_set(o, "fontFamily", v_str("sans-serif")); obj_set(o, "display", v_str("block")); obj_set(o, "visibility", v_str("visible")); obj_set(o, "opacity", v_str("1"));
    if (argc < 1 || argv[0].t != V_OBJ) { return v_obj(o); }
    Value el = argv[0]; Value doc = get_property(vm, el, "ownerDocument");
    if (doc.t != V_OBJ) doc = env_get(vm->global, "document");
    Obj *matched = obj_new(OBJ_ARRAY);
    if (doc.t == V_OBJ) css_collect_style_rules(vm, doc, doc, matched, el);
    for (int i = 1; i < matched->len; i++) { Value key = matched->items[i]; int j = i - 1; while (j >= 0) { Value cur = matched->items[j]; if (value_to_number(cur.u.o->items[0]) <= value_to_number(key.u.o->items[0])) break; matched->items[j + 1] = cur; j--; } matched->items[j + 1] = key; }
    for (int i = 0; i < matched->len; i++) {
        Value rec = matched->items[i]; if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
        char *dt = value_to_cstring(vm, rec.u.o->items[1]); css_apply_text(vm, o, dt); free(dt);
    }
    Value st = get_property(vm, el, "style");
    if (st.t == V_OBJ) for (Prop *pr = st.u.o->props; pr; pr = pr->next) if (!pr->accessor && pr->key && pr->key[0] != '_' && pr->val.t == V_STR) { obj_set(o, pr->key, pr->val); Value imp = get_property(vm, st, "__important"); if (imp.t == V_OBJ && value_to_bool(obj_get(imp.u.o, pr->key))) { Value impo = get_property(vm, v_obj(o), "__imp"); if (impo.t == V_OBJ) obj_set(impo.u.o, pr->key, v_bool(1)); } }
    const char *inh[] = {"color","fontFamily","fontSize","fontWeight","fontStyle","lineHeight","letterSpacing","textAlign","visibility","whiteSpace","direction","cursor",NULL};
    Value par = get_property(vm, el, "parentNode");
    if (par.t == V_OBJ && value_to_number(get_property(vm, par, "nodeType")) == 1) {
        Value parst = get_property(vm, par, "style"); (void)parst;
        for (int i = 0; inh[i]; i++) { Value cur = obj_get(o, inh[i]); if (cur.t == V_UNDEF || (cur.t == V_STR && cur.u.s && cur.u.s[0] == '\0')) { Value ps = get_computed_style(vm, 1, &par); obj_set(o, inh[i], get_property(vm, ps, inh[i])); } }
    }
    return v_obj(o);
}
static Value make_simple_worker(VM *vm, int argc, Value *argv) {
    Obj *w = obj_new(OBJ_OBJECT);
    obj_set(w, "__url", argc > 0 ? value_to_string(vm, argv[0]) : v_str(""));
    obj_set(w, "onmessage", v_null()); obj_set(w, "onerror", v_null()); obj_set(w, "onmessageerror", v_null());
    def_native(w, "postMessage", B_WSIMPLE_POST);
    def_native(w, "terminate", B_WSIMPLE_NOOP);
    def_native(w, "addEventListener", B_ET_ADD);
    def_native(w, "removeEventListener", B_ET_REMOVE);
    obj_set(w, "__listeners", v_obj(obj_new(OBJ_ARRAY)));
    return v_obj(w);
}
static Value promise_resolved_value(VM *vm, Value v) {
    if (!vm->global) return v;
    Value p = env_get(vm->global, "Promise");
    if (p.t != V_OBJ) return v;
    Value fn = get_property(vm, p, "resolve");
    if (fn.t != V_OBJ) return v;
    return call_value(vm, fn, p, 1, &v);
}
static Value promise_rejected_value(VM *vm, const char *msg) {
    Obj *p = promise_new(vm);
    vm_throw_type(vm, msg);
    Value ex = vm->thrown;
    vm->thrown = v_undef(); vm->throwing = 0;
    promise_settle(vm, p, 2, ex);
    return v_obj(p);
}
static void rs_stream_fail(VM *vm, Value rsv, Value err);
static Obj *stream_proto_from_global(VM *vm, const char *name) {
    if (!vm || !vm->global) return NULL;
    Value c = env_get(vm->global, name);
    if (c.t != V_OBJ) return NULL;
    Value pv = get_property(vm, c, "prototype");
    return pv.t == V_OBJ ? pv.u.o : NULL;
}
static double stream_read_hwm(VM *vm, Value st, double dflt) {
    Value v = get_property(vm, st, "__rs_hwm");
    if (v.t == V_NUM) return v.u.n;
    Value w = get_property(vm, st, "__ws_hwm");
    if (w.t == V_NUM) return w.u.n;
    return dflt;
}
static int stream_parse_strategy(VM *vm, Value strat, double default_hwm, double *out_hwm, Value *out_size, int *out_hwm_set) {
    *out_hwm = default_hwm;
    *out_size = v_undef();
    if (out_hwm_set) *out_hwm_set = 0;
    if (strat.t == V_UNDEF || strat.t == V_NULL) return 1;
    if (strat.t != V_OBJ) {
        vm_throw_named(vm, "TypeError", "QueuingStrategy must be an object");
        return 0;
    }
    Value sz = get_property(vm, strat, "size");
    if (vm_stopped(vm)) return 0;
    if (sz.t != V_UNDEF) {
        if (!value_is_callable_value(sz)) { vm_throw_named(vm, "TypeError", "QueuingStrategy size must be a function"); return 0; }
        *out_size = sz;
    }
    Value hw = get_property(vm, strat, "highWaterMark");
    if (vm_stopped(vm)) return 0;
    if (hw.t != V_UNDEF) {
        if (big_is(hw)) { vm_throw_named(vm, "TypeError", "Cannot convert a BigInt value to a number"); return 0; }
        double d = value_to_number(hw);
        if (vm_stopped(vm)) return 0;
        if (isnan(d) || d < 0) { vm_throw_named(vm, "RangeError", "highWaterMark must be a non-negative number"); return 0; }
        *out_hwm = d;
        if (out_hwm_set) *out_hwm_set = 1;
    }
    return 1;
}
static int stream_size_call(VM *vm, Value alg, Value chunk, double *out) {
    if (alg.t == V_UNDEF || alg.t == V_NULL) { *out = 1.0; return 1; }
    if (!value_is_callable_value(alg)) { *out = 1.0; return 1; }
    Value a[1] = { chunk };
    Value r = call_value(vm, alg, v_undef(), 1, a);
    if (vm_stopped(vm)) return 0;
    if (big_is(r)) { vm_throw_named(vm, "TypeError", "Cannot convert a BigInt value to a number"); return 0; }
    double d = value_to_number(r);
    if (vm_stopped(vm)) return 0;
    if (isnan(d) || d < 0) { vm_throw_named(vm, "RangeError", "Invalid stream chunk size"); return 0; }
    *out = d;
    return 1;
}
static int stream_thenable_to_promise(VM *vm, Value v, Value *out_promise) {
    *out_promise = v_undef();
    if (v.t != V_OBJ || !v.u.o) return 0;
    if (v.u.o->type == OBJ_PROMISE) { *out_promise = v; return 1; }
    int oldt = vm->throwing; Value oldth = vm->thrown;
    vm->throwing = 0; vm->thrown = v_undef();
    Value then = get_property(vm, v, "then");
    if (vm->throwing) {
        Value ex = vm->thrown;
        vm->throwing = oldt; vm->thrown = oldth;
        Obj *p = promise_new(vm);
        promise_settle(vm, p, 2, ex);
        *out_promise = v_obj(p);
        return 1;
    }
    if (!value_is_callable_value(then)) {
        vm->throwing = oldt; vm->thrown = oldth;
        return 0;
    }
    Obj *p = promise_new(vm);
    Value onF = v_obj(make_promise_callback(vm, p, 0));
    Value onR = v_obj(make_promise_callback(vm, p, 1));
    Value a[2] = { onF, onR };
    call_value(vm, then, v, 2, a);
    if (vm->throwing) {
        Value ex = vm->thrown;
        vm->throwing = oldt; vm->thrown = oldth;
        promise_settle(vm, p, 2, ex);
    } else {
        vm->throwing = oldt; vm->thrown = oldth;
    }
    *out_promise = v_obj(p);
    return 1;
}
static Obj *stream_make_cb(VM *vm, Obj *owner, int id, int reject, const char *name) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = id;
    f->name = xstrdup(name);
    f->promise_owner = owner;
    f->promise_reject = reject;
    f->proto = vm->function_proto;
    return f;
}
static Obj *stream_make_rs_controller(VM *vm, Value rsv) {
    Obj *c = obj_new(OBJ_OBJECT);
    c->is_rs_ctl = 1;
    Obj *p = stream_proto_from_global(vm, "ReadableStreamDefaultController");
    if (p) c->proto = p;
    obj_set(c, "__rs", rsv);
    return c;
}
static Obj *stream_make_byte_controller(VM *vm, Value rsv) {
    Obj *c = obj_new(OBJ_OBJECT);
    c->is_rs_ctl = 1;
    Obj *p = stream_proto_from_global(vm, "ReadableByteStreamController");
    if (p) c->proto = p;
    obj_set(c, "__rs_byte_ctl", v_bool(1));
    obj_set(c, "__rs", rsv);
    return c;
}
static void rs_maybe_pull(VM *vm, Value rsv) {
    if (rsv.t != V_OBJ || !rsv.u.o || !rsv.u.o->is_rs) return;
    if (value_to_bool(get_property(vm, rsv, "__closed"))) return;
    Value er = get_property(vm, rsv, "__errored");
    if (er.t != V_NULL && er.t != V_UNDEF) return;
    if (value_to_bool(get_property(vm, rsv, "__rs_pulling"))) { obj_set(rsv.u.o, "__rs_pull_again", v_bool(1)); return; }
    if (!value_to_bool(get_property(vm, rsv, "__rs_started"))) return;
    Value pull = get_property(vm, rsv, "__rs_pull");
    if (!value_is_callable_value(pull)) return;
    double hwm = stream_read_hwm(vm, rsv, 1.0);
    double qsz = 0;
    Value qsv = get_property(vm, rsv, "__rs_queue_size");
    if (qsv.t == V_NUM) qsz = qsv.u.n;
    int allow_pull = hwm > qsz;
    if (value_to_bool(get_property(vm, rsv, "__rs_byte"))) {
        Value bv = get_property(vm, rsv, "__rs_byob_pending");
        Value pv = get_property(vm, rsv, "__pending");
        int has_byob = bv.t == V_OBJ && bv.u.o && bv.u.o->type == OBJ_ARRAY && bv.u.o->len > 0;
        int has_pend = pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY && pv.u.o->len > 0;
        allow_pull = allow_pull || has_byob || has_pend;
    }
    if (!allow_pull) return;
    Value ctl = get_property(vm, rsv, "__rs_ctl");
    if (ctl.t != V_OBJ) return;
    obj_set(rsv.u.o, "__rs_pulling", v_bool(1));
    obj_set(rsv.u.o, "__rs_pull_again", v_bool(0));
    int oldt = vm->throwing; Value oldth = vm->thrown;
    vm->throwing = 0; vm->thrown = v_undef();
    Value a[1] = { ctl };
    Value ret = call_value(vm, pull, rsv, 1, a);
    if (vm->throwing) {
        Value ex = vm->thrown;
        vm->throwing = oldt; vm->thrown = oldth;
        obj_set(rsv.u.o, "__rs_pulling", v_bool(0));
        rs_stream_fail(vm, rsv, ex);
        return;
    }
    vm->throwing = oldt; vm->thrown = oldth;
    Value pr;
    int isp = stream_thenable_to_promise(vm, ret, &pr);
    if (vm->throwing) {
        Value ex = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
        obj_set(rsv.u.o, "__rs_pulling", v_bool(0));
        rs_stream_fail(vm, rsv, ex);
        return;
    }
    if (isp) {
        Value onF = v_obj(stream_make_cb(vm, rsv.u.o, B_RS_PULL_CB, 0, "pullFulfilled"));
        Value onR = v_obj(stream_make_cb(vm, rsv.u.o, B_RS_PULL_CB, 1, "pullRejected"));
        promise_attach_ex(vm, pr.u.o, onF, onR, 0);
    } else {
        obj_set(rsv.u.o, "__rs_pulling", v_bool(0));
        if (value_to_bool(get_property(vm, rsv, "__rs_pull_again"))) {
            obj_set(rsv.u.o, "__rs_pull_again", v_bool(0));
            rs_maybe_pull(vm, rsv);
        }
    }
}
static Value rs_new_ex2(VM *vm, Value source, double hwm, Value size_alg, int is_byte, double auto_alloc, int read_auto) {
    Obj *rs = obj_new(OBJ_OBJECT);
    rs->is_rs = 1;
    Obj *rp = stream_proto_from_global(vm, "ReadableStream");
    if (rp) rs->proto = rp;
    obj_set(rs, "__rs_stream", v_bool(1));
    obj_set(rs, "__locked", v_bool(0)); obj_set(rs, "__queue", v_obj(obj_new(OBJ_ARRAY))); obj_set(rs, "__pending", v_obj(obj_new(OBJ_ARRAY))); obj_set(rs, "__readers", v_obj(obj_new(OBJ_ARRAY))); obj_set(rs, "__closed", v_bool(0)); obj_set(rs, "__errored", v_null());
    obj_set(rs, "__rs_hwm", v_num(hwm)); obj_set(rs, "__rs_size_alg", size_alg); obj_set(rs, "__rs_queue_size", v_num(0)); obj_set(rs, "__rs_qsizes", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(rs, "__rs_pulling", v_bool(0)); obj_set(rs, "__rs_pull_again", v_bool(0)); obj_set(rs, "__rs_started", v_bool(0));
    obj_set(rs, "__rs_byte", v_bool(is_byte));
    if (is_byte) {
        obj_set(rs, "__rs_byob_pending", v_obj(obj_new(OBJ_ARRAY)));
    }
    Value cancel_v = v_undef(), pull_v = v_undef(), start_v = v_undef();
    if (source.t == V_OBJ) {
        start_v = get_property(vm, source, "start");
        if (vm_stopped(vm)) return v_undef();
        pull_v = get_property(vm, source, "pull");
        if (vm_stopped(vm)) return v_undef();
        cancel_v = get_property(vm, source, "cancel");
        if (vm_stopped(vm)) return v_undef();
        if (promise_then_callable(cancel_v)) obj_set(rs, "__cancel", cancel_v);
        if (promise_then_callable(pull_v)) obj_set(rs, "__rs_pull", pull_v);
        if (read_auto && is_byte) {
            Value av = get_property(vm, source, "autoAllocateChunkSize");
            if (vm_stopped(vm)) return v_undef();
            if (av.t != V_UNDEF) {
                if (big_is(av)) { vm_throw_named(vm, "TypeError", "Cannot convert a BigInt value to a number"); return v_undef(); }
                double d = value_to_number(av);
                if (vm_stopped(vm)) return v_undef();
                if (!isfinite(d) || d < 1.0 || floor(d) != d) { vm_throw_named(vm, "RangeError", "autoAllocateChunkSize must be a positive integer"); return v_undef(); }
                auto_alloc = d;
            }
        }
    }
    if (is_byte) obj_set(rs, "__auto_alloc_size", v_num(auto_alloc));
    Obj *ctl = is_byte ? stream_make_byte_controller(vm, v_obj(rs)) : stream_make_rs_controller(vm, v_obj(rs));
    obj_set(rs, "__rs_ctl", v_obj(ctl));
    int start_pending = 0;
    if (source.t == V_OBJ) {
        Value start = start_v;
        if (promise_then_callable(start)) {
            Value a[1] = { v_obj(ctl) };
            int oldt = vm->throwing; Value oldth = vm->thrown;
            vm->throwing = 0; vm->thrown = v_undef();
            Value sr = call_value(vm, start, source, 1, a);
            if (vm->throwing) {
                Value ex = vm->thrown; vm->thrown = oldth; vm->throwing = oldt;
                vm->thrown = ex; vm->throwing = 1;
                return v_undef();
            }
            vm->throwing = oldt; vm->thrown = oldth;
            Value sp; int isp = stream_thenable_to_promise(vm, sr, &sp);
            if (vm_stopped(vm)) return v_undef();
            if (isp) {
                start_pending = 1;
                Value onF = v_obj(stream_make_cb(vm, rs, B_RS_START_CB, 0, "startFulfilled"));
                Value onR = v_obj(stream_make_cb(vm, rs, B_RS_START_CB, 1, "startRejected"));
                promise_attach_ex(vm, sp.u.o, onF, onR, 0);
            }
        }
    }
    if (!start_pending) {
        obj_set(rs, "__rs_started", v_bool(1));
        rs_maybe_pull(vm, v_obj(rs));
    }
    return v_obj(rs);
}
static Value rs_new_ex(VM *vm, Value source, double hwm, Value size_alg) {
    return rs_new_ex2(vm, source, hwm, size_alg, 0, 0.0, 0);
}
static Value rs_new(VM *vm, int argc, Value *argv) {
    int is_byte = 0;
    Value source = argc > 0 ? argv[0] : v_undef();
    double hwm = 1.0; Value sz = v_undef(); int hwm_set = 0;
    if (!stream_parse_strategy(vm, argc > 1 ? argv[1] : v_undef(), 1.0, &hwm, &sz, &hwm_set)) return v_undef();
    if (source.t == V_OBJ) {
        Value tv = get_property(vm, source, "type");
        if (vm_stopped(vm)) return v_undef();
        if (tv.t != V_UNDEF) {
            if (tv.t == V_STR && tv.u.s && !strcmp(tv.u.s, "bytes")) is_byte = 1;
            else { vm_throw_type(vm, "The type property must be 'bytes' or undefined"); return v_undef(); }
        }
    }
    if (is_byte && sz.t != V_UNDEF) { vm_throw_named(vm, "RangeError", "The strategy.size property is not allowed for byte streams"); return v_undef(); }
    if (is_byte && !hwm_set) hwm = 0.0;
    return rs_new_ex2(vm, source, hwm, sz, is_byte, 0.0, is_byte ? 1 : 0);
}
static Value rs_ctor_impl(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_named(vm, "TypeError", "Constructor ReadableStream requires 'new'");
        return v_undef();
    }
    return rs_new(vm, argc, argv);
}
static void ws_update_ready_promises(VM *vm, Value wsv) {
    if (wsv.t != V_OBJ || !wsv.u.o || !wsv.u.o->is_ws) return;
    double hwm = stream_read_hwm(vm, wsv, 1.0);
    double qsz = 0;
    Value qv = get_property(vm, wsv, "__ws_queue_size");
    if (qv.t == V_NUM) qsz = qv.u.n;
    if (qsz >= hwm) return;
    Value wrs = get_property(vm, wsv, "__writers");
    if (wrs.t != V_OBJ || wrs.u.o->type != OBJ_ARRAY) return;
    for (int i = 0; i < wrs.u.o->len; i++) {
        Value wr = wrs.u.o->items[i];
        if (wr.t != V_OBJ) continue;
        Value rp = get_property(vm, wr, "__ready_promise");
        if (rp.t == V_OBJ && rp.u.o && rp.u.o->type == OBJ_PROMISE && rp.u.o->promise_data && rp.u.o->promise_data->state == 0) {
            promise_settle(vm, rp.u.o, 1, v_undef());
        }
    }
}
static void ws_note_write_enqueued(VM *vm, Value writer, Value wsv) {
    double hwm = stream_read_hwm(vm, wsv, 1.0);
    double qsz = 0;
    Value qv = get_property(vm, wsv, "__ws_queue_size");
    if (qv.t == V_NUM) qsz = qv.u.n;
    if (qsz < hwm || writer.t != V_OBJ) return;
    Value rp = get_property(vm, writer, "__ready_promise");
    int settled = 1;
    if (rp.t == V_OBJ && rp.u.o && rp.u.o->type == OBJ_PROMISE && rp.u.o->promise_data) settled = rp.u.o->promise_data->state != 0;
    if (settled) {
        Obj *np = promise_new(vm);
        obj_set(writer.u.o, "__ready_promise", v_obj(np));
    }
}
static Value ws_new_writer(VM *vm, Value ws) {
    Obj *w = obj_new(OBJ_OBJECT); obj_set(w, "__ws", ws);
    def_native(w, "write", B_WRITE_OP); def_native(w, "close", B_WRITE_OP); def_native(w, "abort", B_WRITE_OP);
    obj_set(w, "desiredSize", v_num(0));
    return v_obj(w);
}
static Value ws_new_ex(VM *vm, Value sink, double hwm, Value size_alg) {
    Obj *ws = obj_new(OBJ_OBJECT);
    ws->is_ws = 1;
    Obj *wp = stream_proto_from_global(vm, "WritableStream"); if (wp) ws->proto = wp;
    obj_set(ws, "__ws_stream", v_bool(1)); obj_set(ws, "__state", v_str("writable")); obj_set(ws, "__errored", v_null()); obj_set(ws, "__writers", v_obj(obj_new(OBJ_ARRAY))); obj_set(ws, "__locked", v_bool(0)); obj_set(ws, "__sink", sink);
    obj_set(ws, "__ws_hwm", v_num(hwm)); obj_set(ws, "__ws_size_alg", size_alg); obj_set(ws, "__ws_queue_size", v_num(0));
    Obj *ctl = obj_new(OBJ_OBJECT); ctl->is_ws_ctl = 1;
    Obj *cp = stream_proto_from_global(vm, "WritableStreamDefaultController"); if (cp) ctl->proto = cp;
    obj_set(ctl, "__ws", v_obj(ws));
    def_native(ctl, "signal", B_WSIMPLE_NOOP);
    int start_pending = 0;
    obj_set(ws, "__ws_started", v_bool(0));
    obj_set(ws, "__ws_ops", v_obj(obj_new(OBJ_ARRAY))); obj_set(ws, "__ws_processing", v_bool(0)); obj_set(ws, "__ws_closing", v_bool(0)); obj_set(ws, "__ws_current", v_null());
    if (sink.t == V_OBJ) {
        Value prectl = get_property(vm, sink, "__ts_ctl");
        if (prectl.t == V_OBJ && prectl.u.o && prectl.u.o->is_ts_ctl) {
            obj_set(prectl.u.o, "__writable", v_obj(ws));
            obj_set(prectl.u.o, "__ts_writable", v_obj(ws));
        }
        Value start = get_property(vm, sink, "start");
        if (vm_stopped(vm)) return v_undef();
        if (promise_then_callable(start)) {
            Value a[1] = { v_obj(ctl) };
            int oldt = vm->throwing; Value oldth = vm->thrown;
            vm->throwing = 0; vm->thrown = v_undef();
            Value sr = call_value(vm, start, sink, 1, a);
            if (vm->throwing) {
                Value ex = vm->thrown; vm->thrown = oldth; vm->throwing = oldt;
                vm->thrown = ex; vm->throwing = 1;
                return v_undef();
            }
            vm->throwing = oldt; vm->thrown = oldth;
            Value sp; int isp = stream_thenable_to_promise(vm, sr, &sp);
            if (vm_stopped(vm)) return v_undef();
            if (isp) {
                start_pending = 1;
                obj_set(ws, "__ws_start_promise", sp);
                Value onF = v_obj(stream_make_cb(vm, ws, B_WS_START_CB, 0, "startFulfilled"));
                Value onR = v_obj(stream_make_cb(vm, ws, B_WS_START_CB, 1, "startRejected"));
                promise_attach_ex(vm, sp.u.o, onF, onR, 0);
            }
        }
    }
    if (!start_pending) obj_set(ws, "__ws_started", v_bool(1));
    return v_obj(ws);
}
static Value ws_new_impl(VM *vm, int argc, Value *argv) {
    double hwm = 1.0; Value sz = v_undef();
    if (!stream_parse_strategy(vm, argc > 1 ? argv[1] : v_undef(), 1.0, &hwm, &sz, NULL)) return v_undef();
    return ws_new_ex(vm, argc > 0 ? argv[0] : v_undef(), hwm, sz);
}
static Value ws_ctor_impl(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_named(vm, "TypeError", "Constructor WritableStream requires 'new'");
        return v_undef();
    }
    return ws_new_impl(vm, argc, argv);
}
static Value transform_new(VM *vm, int argc, Value *argv) {
    double wh = 1.0, rh = 0.0; Value wsz = v_undef(), rsz = v_undef();
    if (!stream_parse_strategy(vm, argc > 1 ? argv[1] : v_undef(), 1.0, &wh, &wsz, NULL)) return v_undef();
    if (!stream_parse_strategy(vm, argc > 2 ? argv[2] : v_undef(), 0.0, &rh, &rsz, NULL)) return v_undef();
    Obj *o = obj_new(OBJ_OBJECT);
    o->is_ts = 1;
    Obj *tp = stream_proto_from_global(vm, "TransformStream"); if (tp) o->proto = tp;
    Value readable = rs_new_ex(vm, v_undef(), rh, rsz);
    if (vm->throwing) return v_undef();
    Obj *tctl = obj_new(OBJ_OBJECT);
    tctl->is_ts_ctl = 1;
    Obj *tcp = stream_proto_from_global(vm, "TransformStreamDefaultController"); if (tcp) tctl->proto = tcp;
    obj_set(tctl, "__ts", v_obj(o));
    obj_set(tctl, "__rs", readable);
    obj_set(tctl, "__ts_state", v_str("transforming"));
    Value transformer = argc > 0 ? argv[0] : v_undef();
    Value tstart = v_undef(), ttransform = v_undef(), tflush = v_undef();
    if (argc > 0 && argv[0].t == V_OBJ) {
        obj_set(o, "__transformer", argv[0]);
        tstart = get_property(vm, argv[0], "start");
        if (vm->throwing) return v_undef();
        ttransform = get_property(vm, argv[0], "transform");
        if (vm->throwing) return v_undef();
        tflush = get_property(vm, argv[0], "flush");
        if (vm->throwing) return v_undef();
        if (!promise_then_callable(tstart)) tstart = v_undef();
        if (!promise_then_callable(ttransform)) ttransform = v_undef();
        if (!promise_then_callable(tflush)) tflush = v_undef();
    }
    obj_set(tctl, "__ts_transformer", transformer);
    obj_set(tctl, "__ts_start", tstart);
    obj_set(tctl, "__ts_transform", ttransform);
    obj_set(tctl, "__ts_flush", tflush);
    Obj *sink = obj_new(OBJ_OBJECT);
    def_native(sink, "start", B_TS_SINK_START);
    def_native(sink, "write", B_TS_SINK_WRITE);
    def_native(sink, "close", B_TS_SINK_CLOSE);
    def_native(sink, "abort", B_TS_SINK_ABORT);
    obj_set(sink, "__ts_ctl", v_obj(tctl));
    Value writable = ws_new_ex(vm, v_obj(sink), wh, wsz);
    if (vm->throwing) return v_undef();
    obj_set(o, "__readable", readable); obj_set(o, "__ts_writable", writable);
    obj_set(o, "__ts_ctl", v_obj(tctl));
    obj_set(tctl, "__writable", writable);
    obj_set(tctl, "__ts_writable", writable);
    if (writable.t == V_OBJ) {
        obj_set(writable.u.o, "__ts_ctl", v_obj(tctl));
        obj_set(writable.u.o, "__transform", v_null());
    }
    if (readable.t == V_OBJ) {
        obj_set(readable.u.o, "__ts_ctl", v_obj(tctl));
        obj_set(readable.u.o, "__rs_canceled", v_bool(0));
        def_native(readable.u.o, "__cancel", B_TS_RS_CANCEL);
    }
    return v_obj(o);
}
static Value ts_ctor_impl(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_named(vm, "TypeError", "Constructor TransformStream requires 'new'");
        return v_undef();
    }
    return transform_new(vm, argc, argv);
}
static double f16_round(double d) {
    float f = (float)d; uint32_t u; memcpy(&u, &f, 4);
    uint32_t sign = (u >> 16) & 0x8000u;
    int exp = (int)((u >> 23) & 0xFFu) - 127;
    uint32_t mant = u & 0x7FFFFFu;
    uint16_t h = 0;
    if (exp == 128) h = (uint16_t)(sign | 0x7C00u | (mant ? 0x200u : 0));
    else if (exp > 15) h = (uint16_t)(sign | 0x7C00u);
    else if (exp < -24) h = (uint16_t)sign;
    else if (exp < -14) {
        mant |= 0x800000u; int shift = -14 - exp + 13;
        uint32_t m = mant >> shift, rem = mant & ((1u << shift) - 1u), halfbit = 1u << (shift - 1);
        if (rem > halfbit || (rem == halfbit && (m & 1u))) m++;
        h = (uint16_t)(sign | m);
    } else {
        uint32_t m = mant >> 13, rem = mant & 0x1FFFu;
        if (rem > 0x1000u || (rem == 0x1000u && (m & 1u))) m++;
        if (m >= 0x400u) { m = 0; exp++; }
        if (exp > 15) h = (uint16_t)(sign | 0x7C00u);
        else h = (uint16_t)(sign | ((uint32_t)(exp + 15) << 10) | m);
    }
    uint32_t he = (h >> 10) & 0x1Fu, hm = h & 0x3FFu, out;
    if (he == 0) {
        if (hm == 0) out = sign << 16;
        else { int e = 1; while (!(hm & 0x400u)) { hm <<= 1; e--; } hm &= 0x3FFu; out = (sign << 16) | ((uint32_t)(e - 15 + 127) << 23) | (hm << 13); }
    } else if (he == 31) out = (sign << 16) | 0x7F800000u | (hm << 13);
    else out = (sign << 16) | ((uint32_t)(he - 15 + 127) << 23) | (hm << 13);
    memcpy(&f, &out, 4); return (double)f;
}
static Value intl_locale_new(VM *vm, int argc, Value *argv) {
    char *tag = argc > 0 ? value_to_cstring(vm, argv[0]) : xstrdup("en");
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_locale_proto ? vm->intl_locale_proto : vm->object_proto; o->proto = vm->intl_locale_proto ? vm->intl_locale_proto : vm->object_proto;
    char lang[64] = "en", script[16] = "", region[16] = "";
    char *p = tag; int i = 0; while (*p && *p != '-' && i < 63) lang[i++] = (char)tolower((unsigned char)*p++); lang[i] = 0;
    if (*p == '-') p++;
    if (p[0] && p[1] && p[2] && p[3] && p[4] == '-' ) { script[0] = (char)toupper((unsigned char)p[0]); for (int k = 1; k < 4; k++) script[k] = (char)tolower((unsigned char)p[k]); script[4] = 0; p += 5; if (*p == '-') p++; }
    else if (p[0] && p[1] && p[1] != '-') { script[0] = (char)toupper((unsigned char)p[0]); script[1] = (char)tolower((unsigned char)p[1]); script[2] = (char)toupper((unsigned char)p[2]); script[3] = (char)tolower((unsigned char)p[3]); script[4] = 0; p += 4; if (*p == '-') p++; }
    if (p[0] && p[1] && (!p[2] || p[2] == '-')) { region[0] = (char)toupper((unsigned char)p[0]); region[1] = (char)toupper((unsigned char)p[1]); region[2] = 0; p += 2; }
    obj_set(o, "language", v_str(lang)); obj_set(o, "script", script[0] ? v_str(script) : v_undef()); obj_set(o, "region", region[0] ? v_str(region) : v_undef());
    obj_set(o, "baseName", v_str(tag));
    Buf bn; buf_init(&bn); buf_append(&bn, lang); if (script[0]) { buf_putc(&bn, '-'); buf_append(&bn, script); } if (region[0]) { buf_putc(&bn, '-'); buf_append(&bn, region); }
    char *base = buf_take(&bn); obj_set(o, "baseName", v_str(base));
    const char *cal = "gregory", *ns = "latn", *hc = "h23";
    if (argc > 1 && argv[1].t == V_OBJ) {
        Value q = get_property(vm, argv[1], "calendar"); if (q.t == V_STR) cal = q.u.s;
        q = get_property(vm, argv[1], "numberingSystem"); if (q.t == V_STR) ns = q.u.s;
        q = get_property(vm, argv[1], "hourCycle"); if (q.t == V_STR) hc = q.u.s;
    }
    obj_set(o, "calendar", v_str(cal)); obj_set(o, "numberingSystem", v_str(ns)); obj_set(o, "hourCycle", v_str(hc));
    obj_set(o, "caseFirst", v_str("false")); obj_set(o, "numeric", v_bool(0));
    obj_set(o, "__tag", v_str(base));
    def_native(o, "toString", B_LOCALE_TOSTRING);
    obj_set(o, "maximize", make_native_value(B_WSIMPLE_NOOP, "maximize"));
    obj_set(o, "minimize", make_native_value(B_WSIMPLE_NOOP, "minimize"));
    free(tag); free(base);
    return v_obj(o);
}
static Value intl_supported(VM *vm, int argc, Value *argv) {
    Obj *a = obj_new(OBJ_ARRAY);
    if (argc < 1) return v_obj(a);
    char *k = value_to_cstring(vm, argv[0]);
    const char **list = NULL;
    static const char *cals[] = {"buddhist","chinese","coptic","dangi","ethioaa","ethiopic","gregory","hebrew","indian","islamic","islamic-civil","islamic-rgsa","islamic-tbla","islamic-umalqura","iso8601","japanese","persian","roc",NULL};
    static const char *colls[] = {"compat","dict","emoji","eor","phonebk","phonetic","pinyin","searchjl","stroke","trad","unihan","zhuyin",NULL};
    static const char *nums[] = {"arab","arabext","beng","deva","fullwide","gujr","guru","hanidec","khmr","knda","laoo","latn","mlym","mong","mymr","orya","tamldec","telu","thai","tibt",NULL};
    static const char *units[] = {"acre","bit","byte","celsius","centimeter","day","degree","fahrenheit","foot","gigabyte","gram","hectare","hour","inch","kilobyte","kilogram","kilometer","liter","megabyte","meter","mile","millisecond","millimeter","minute","month","ounce","percent","pound","second","stone","terabyte","yard","year",NULL};
    static const char *tzs[] = {"UTC","Africa/Cairo","Africa/Johannesburg","America/Chicago","America/Los_Angeles","America/New_York","America/Sao_Paulo","Asia/Shanghai","Asia/Tokyo","Australia/Sydney","Europe/Berlin","Europe/London","Europe/Paris","Asia/Singapore",NULL};
    static const char *currs[] = {"AUD","BRL","CAD","CHF","CNY","EUR","GBP","INR","JPY","KRW","RUB","USD",NULL};
    if (!strcmp(k,"calendar")) list = cals; else if (!strcmp(k,"collation")) list = colls; else if (!strcmp(k,"numberingSystem")) list = nums; else if (!strcmp(k,"unit")) list = units; else if (!strcmp(k,"timeZone")) list = tzs; else if (!strcmp(k,"currency")) list = currs;
    if (!list) { vm_throw_named(vm, "RangeError", "Invalid key"); free(k); return v_undef(); }
    for (int i = 0; list[i]; i++) array_push_raw(a, v_str(list[i]));
    free(k); return v_obj(a);
}
static Value dom_make_text(VM *vm, const char *s) {
    Value n = dom_new_node(3, "#text");
    char *d = xstrdup(s ? s : ""); obj_set(n.u.o, "data", v_str(d)); obj_set(n.u.o, "textContent", v_str(d)); free(d);
    return n;
}
static Value dom_serialize(Value node) {
    if (node.t != V_OBJ) return v_str("");
    Buf b; buf_init(&b);
    if (node.u.o->type == OBJ_ARRAY) { for (int i = 0; i < node.u.o->len; i++) { Value q = dom_serialize(node.u.o->items[i]); if (q.t == V_STR) buf_append(&b, q.u.s); } return v_str_take(buf_take(&b)); }
    Value nt = obj_get(node.u.o, "nodeType");
    int type = nt.t == V_NUM ? (int)nt.u.n : 0;
    Value txt = obj_get(node.u.o, "textContent");
    if (type == 3) { if (obj_get(node.u.o, "data").t == V_STR) buf_append(&b, obj_get(node.u.o, "data").u.s); return v_str_take(buf_take(&b)); }
    if (type == 1) {
        Value tg = obj_get(node.u.o, "tagName"); const char *tag = tg.t == V_STR && tg.u.s ? tg.u.s : "DIV";
        buf_putc(&b, '<'); for (const char *q = tag; *q; q++) buf_putc(&b, (char)tolower((unsigned char)*q));
        Value attrs = obj_get(node.u.o, "attributes");
        if (attrs.t == V_OBJ) for (Prop *pr = attrs.u.o->props; pr; pr = pr->next) if (pr->val.t == V_STR) { buf_putc(&b, ' '); buf_append(&b, pr->key); buf_append(&b, "=\""); buf_append(&b, pr->val.u.s); buf_putc(&b, '"'); }
        buf_putc(&b, '>');
        Value ch = obj_get(node.u.o, "childNodes");
        if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY && ch.u.o->len > 0) { Value q = dom_serialize(ch); if (q.t == V_STR) buf_append(&b, q.u.s); }
        else if (txt.t == V_STR && txt.u.s) buf_append(&b, txt.u.s);
        buf_append(&b, "</"); for (const char *q = tag; *q; q++) buf_putc(&b, (char)tolower((unsigned char)*q)); buf_putc(&b, '>');
    } else {
        Value ch = obj_get(node.u.o, "childNodes");
        if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) { Value q = dom_serialize(ch); if (q.t == V_STR) buf_append(&b, q.u.s); }
    }
    return v_str_take(buf_take(&b));
}
static Value dom_clone_value(VM *vm, Value node, int deep) {
    if (node.t != V_OBJ) return node;
    Obj *o = node.u.o;
    Value nt = get_property(vm, node, "nodeType"); int type = nt.t == V_NUM ? (int)nt.u.n : 1;
    Value nv;
    if (type == 3) { Value d = get_property(vm, node, "data"); nv = dom_make_text(vm, d.t == V_STR ? d.u.s : ""); }
    else {
        Value tg = get_property(vm, node, "tagName"); const char *tag = tg.t == V_STR && tg.u.s ? tg.u.s : "DIV";
        nv = dom_ctor_kind(vm, 6, 0, NULL);
        obj_set(nv.u.o, "tagName", v_str(tag)); obj_set(nv.u.o, "nodeName", v_str(tag));
        Value attrs = get_property(vm, node, "attributes");
        Value nattrs = get_property(vm, nv, "attributes");
        if (attrs.t == V_OBJ) for (Prop *pr = attrs.u.o->props; pr; pr = pr->next) if (!pr->accessor && pr->key && pr->key[0] != '_' && pr->val.t == V_STR) { obj_set(nv.u.o, pr->key, pr->val); if (nattrs.t == V_OBJ) obj_set(nattrs.u.o, pr->key, pr->val); }
        Value cls = get_property(vm, node, "className"); if (cls.t == V_STR) obj_set(nv.u.o, "className", cls);
        Value id = get_property(vm, node, "id"); if (id.t == V_STR) obj_set(nv.u.o, "id", id);
    }
    if (deep) {
        Value ch = get_property(vm, node, "childNodes");
        if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) for (int i = 0; i < ch.u.o->len; i++) { Value c = dom_clone_value(vm, ch.u.o->items[i], 1); dom_append(nv, c); }
    }
    (void)o;
    return nv;
}
static Value dom_tokenlist(VM *vm, Value el) {
    Obj *l = obj_new(OBJ_OBJECT); obj_set(l, "__el", el);
    def_native(l, "add", B_DTL_ADD); def_native(l, "remove", B_DTL_REMOVE); def_native(l, "contains", B_DTL_CONTAINS);
    def_native(l, "toggle", B_DTL_TOGGLE); def_native(l, "replace", B_DTL_REPLACE); def_native(l, "toString", B_DTL_OP);
    def_native(l, "item", B_DTL_ITEM); def_native(l, "forEach", B_DTL_FOREACH);
    def_native(l, "entries", B_DTL_ENTRIES); def_native(l, "keys", B_DTL_KEYS); def_native(l, "values", B_DTL_VALUES);
    def_native(l, "supports", B_DTL_SUPPORTS);
    obj_define_accessor(l, "value", make_native_value(B_DTL_OP, "get value"), make_native_value(B_DTL_INDEX, "set value"));
    obj_define_accessor(l, "length", make_native_value(B_DTL_LEN, "get length"), v_undef());
    return v_obj(l);
}
static void dom_class_sync(VM *vm, Value el, const char *cls) {
    obj_set(el.u.o, "className", v_str(cls ? cls : ""));
}
static char *dom_class_str(VM *vm, Value el) {
    return value_to_cstring(vm, get_property(vm, el, "className"));
}
static int tree_node_type(Value n) { if (n.t != V_OBJ) return 0; Value t = obj_get(n.u.o, "nodeType"); return t.t == V_NUM ? (int)t.u.n : 0; }
static int tree_accept(VM *vm, Value walker, Value n) {
    int nt = tree_node_type(n); if (nt <= 0 || nt > 12) return 0;
    Value ws = get_property(vm, walker, "whatToShow"); unsigned mask = ws.t == V_NUM ? (unsigned)ws.u.n : 0xFFFFFFFFu;
    if (!(mask & (1u << (nt - 1)))) return 0;
    Value f = get_property(vm, walker, "filter");
    if (f.t == V_OBJ) {
        Value fn = f;
        if (f.u.o->type != OBJ_FUNC) fn = get_property(vm, f, "acceptNode");
        if (fn.t == V_OBJ && fn.u.o->type == OBJ_FUNC) { Value r = call_value(vm, fn, f, 1, &n); if (vm->throwing) return 0; return (int)value_to_number(r) == 1; }
    }
    return 1;
}
static void tree_build(VM *vm, Value walker, Value n, Obj *out) {
    Value ch = get_property(vm, n, "childNodes");
    if (ch.t != V_OBJ || ch.u.o->type != OBJ_ARRAY) return;
    for (int i = 0; i < ch.u.o->len; i++) {
        Value c = ch.u.o->items[i]; if (c.t != V_OBJ) continue;
        if (tree_accept(vm, walker, c)) array_push_raw(out, c);
        tree_build(vm, walker, c, out);
    }
}
static void event_invoke_listeners(VM *vm, Value target, Value ev, const char *type, int capture) {
    Value lv = get_property(vm, target, "__listeners");
    Obj *list = (lv.t == V_OBJ && lv.u.o->type == OBJ_ARRAY) ? lv.u.o : NULL;
    if (list) {
    Obj *snap = obj_new(OBJ_ARRAY);
    for (int i = 0; i < list->len; i++) array_push_raw(snap, list->items[i]);
    for (int i = 0; i < snap->len; i++) {
        if (value_to_bool(get_property(vm, ev, "__immediate"))) break;
        Value rec = snap->items[i];
        if (rec.t != V_OBJ || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 3) continue;
        char *rt = value_to_cstring(vm, rec.u.o->items[0]);
        int match = !strcmp(rt, type) ? 1 : 0;
        free(rt);
        if (!match) continue;
        int rc = rec.u.o->len >= 4 ? value_to_bool(rec.u.o->items[3]) : 0;
        if (rc != capture) continue;
        int live = 0;
        for (int li = 0; li < list->len; li++) if (list->items[li].t == V_OBJ && list->items[li].u.o == rec.u.o) { live = 1; break; }
        if (!live) continue;
        Value fn = rec.u.o->items[1];
        obj_set(ev.u.o, "currentTarget", target);
        if (promise_then_callable(fn)) {
            Value args[1] = { ev }; call_value(vm, fn, target, 1, args);
        } else if (fn.t == V_OBJ) {
            Value h = get_property(vm, fn, "handleEvent");
            if (h.t == V_OBJ) { Value args[1] = { ev }; call_value(vm, h, fn, 1, args); }
        }
        if (rec.u.o->len >= 3 && value_to_bool(rec.u.o->items[2])) {
            for (int j = 0; j < list->len; j++) {
                Value lr = list->items[j];
                if (lr.t == V_OBJ && lr.u.o->type == OBJ_ARRAY && lr.u.o->len >= 2 && strict_eq(lr.u.o->items[1], fn)) {
                    int lcap = lr.u.o->len >= 4 ? value_to_bool(lr.u.o->items[3]) : 0;
                    char *lt = value_to_cstring(vm, lr.u.o->items[0]); int same = !strcmp(lt, type) && lcap == rc; free(lt);
                    if (same) { for (int k = j; k + 1 < list->len; k++) list->items[k] = list->items[k + 1]; list->len--; break; }
                }
            }
        }
        if (vm_stopped(vm)) break;
    }
    }
    if (!capture && !value_to_bool(get_property(vm, ev, "__stopped"))) {
        char key[64]; snprintf(key, sizeof(key), "on%.50s", type ? type : "");
        Value h = get_property(vm, target, key);
        if (promise_then_callable(h)) {
            obj_set(ev.u.o, "currentTarget", target);
            Value args[1] = { ev }; Value r = call_value(vm, h, target, 1, args);
            if (value_to_bool(r)) { if (value_to_bool(get_property(vm, ev, "cancelable"))) obj_set(ev.u.o, "defaultPrevented", v_bool(1)); }
        } else if (h.t == V_OBJ) {
            Value he = get_property(vm, h, "handleEvent"); if (he.t == V_OBJ) { Value args[1] = { ev }; call_value(vm, he, h, 1, args); }
        }
    }
}
static int dom_deep_equal(VM *vm, Value a, Value b) {
    if (a.t != V_OBJ || b.t != V_OBJ) return strict_eq(a, b);
    if (a.u.o == b.u.o) return 1;
    Value ta = get_property(vm, a, "nodeType"), tb = get_property(vm, b, "nodeType");
    if ((int)value_to_number(ta) != (int)value_to_number(tb)) return 0;
    Value na = get_property(vm, a, "nodeName"), nb = get_property(vm, b, "nodeName");
    if (!strict_eq(na, nb) && !(na.t == V_STR && nb.t == V_STR && !strcmp(na.u.s ? na.u.s : "", nb.u.s ? nb.u.s : ""))) return 0;
    Value da = get_property(vm, a, "data"), db = get_property(vm, b, "data");
    if (da.t == V_STR || db.t == V_STR) { if (strcmp(da.t == V_STR && da.u.s ? da.u.s : "", db.t == V_STR && db.u.s ? db.u.s : "")) return 0; }
    Value aa = get_property(vm, a, "attributes"), ab = get_property(vm, b, "attributes");
    if (aa.t == V_OBJ && ab.t == V_OBJ) {
        for (Prop *pp = aa.u.o->props; pp; pp = pp->next) { if (!pp->key || pp->key[0] == '_' || pp->accessor) continue; Value ob = get_property(vm, ab, pp->key); if (!strict_eq(pp->val, ob)) return 0; }
        for (Prop *pp = ab.u.o->props; pp; pp = pp->next) { if (!pp->key || pp->key[0] == '_' || pp->accessor) continue; if (!obj_has(aa.u.o, pp->key)) return 0; }
    }
    Value ca = get_property(vm, a, "childNodes"), cb = get_property(vm, b, "childNodes");
    int la = ca.t == V_OBJ && ca.u.o->type == OBJ_ARRAY ? ca.u.o->len : 0;
    int lb = cb.t == V_OBJ && cb.u.o->type == OBJ_ARRAY ? cb.u.o->len : 0;
    if (la != lb) return 0;
    for (int i = 0; i < la; i++) if (!dom_deep_equal(vm, ca.u.o->items[i], cb.u.o->items[i])) return 0;
    return 1;
}
static int dom_is_ancestor(VM *vm, Value anc, Value n) {
    if (anc.t != V_OBJ || n.t != V_OBJ) return 0;
    Value cur = get_property(vm, n, "parentNode");
    for (int g = 0; cur.t == V_OBJ && g < 10000; g++) { if (cur.u.o == anc.u.o) return 1; cur = get_property(vm, cur, "parentNode"); }
    return 0;
}
static Value native_dispatch(VM *vm, Value thisv, int argc, Value *argv, int id);
static Value gen_next_impl(VM *vm, Value thisv, int argc, Value *argv);
static Value gen_return_impl(VM *vm, Value thisv, int argc, Value *argv);
static Value gen_throw_impl(VM *vm, Value thisv, int argc, Value *argv);
static Value doc_write_impl(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    Buf b; buf_init(&b);
    for (int i = 0; i < argc; i++) { char *t = value_to_cstring(vm, argv[i]); buf_append(&b, t); free(t); }
    char *txt = buf_take(&b);
    /* append text into body if present */
    if (vm->global) {
        Value doc = env_get(vm->global, "document");
        if (doc.t == V_OBJ) {
            Value body = get_property(vm, doc, "body");
            if (body.t == V_OBJ && body.u.o->type == OBJ_OBJECT) {
                Value ch = get_property(vm, body, "childNodes");
                if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) {
                    Value tn = dom_new_node(3, "#text"); obj_set(tn.u.o, "data", v_str(txt)); obj_set(tn.u.o, "textContent", v_str(txt));
                    array_push_raw(ch.u.o, tn); obj_set(tn.u.o, "parentNode", body);
                }
                Value tc = get_property(vm, body, "textContent");
                const char *old = tc.t == V_STR && tc.u.s ? tc.u.s : "";
                Buf nb; buf_init(&nb); buf_append(&nb, old); buf_append(&nb, txt);
                obj_set(body.u.o, "textContent", v_str_take(buf_take(&nb)));
            }
        }
    }
    free(txt); return v_undef();
}
static Value doc_getbyname(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *out = obj_new(OBJ_ARRAY);
    if (argc < 1 || thisv.t != V_OBJ) return v_obj(out);
    char *name = value_to_cstring(vm, argv[0]);
    /* walk all elements via getElementsByTagName("*") */
    Value star = v_str("*");
    Value all = native_dispatch(vm, thisv, 1, &star, B_DOM_GETBYTAG);
    if (all.t == V_OBJ && all.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < all.u.o->len; i++) {
            Value el = all.u.o->items[i];
            if (el.t != V_OBJ) continue;
            Value n = get_property(vm, el, "name");
            if (n.t == V_STR && n.u.s && !strcmp(n.u.s, name)) array_push_raw(out, el);
        }
    }
    free(name); return v_obj(out);
}
static void dom_collect_text(Value node, Buf *b) {
    if (node.t != V_OBJ) return;
    Value nt = obj_get(node.u.o, "nodeType"); int type = nt.t == V_NUM ? (int)nt.u.n : 0;
    if (type == 2) { Value v = obj_get(node.u.o, "value"); if (v.t == V_STR && v.u.s) buf_append(b, v.u.s); return; }
    if (type == 3 || type == 4 || type == 7 || type == 8) { Value d = obj_get(node.u.o, "data"); if (d.t == V_STR && d.u.s) buf_append(b, d.u.s); return; }
    Value ch = obj_get(node.u.o, "childNodes");
    if (ch.t == V_OBJ && ch.u.o->type == OBJ_ARRAY) for (int i = 0; i < ch.u.o->len; i++) dom_collect_text(ch.u.o->items[i], b);
}
static char *headers_to_text(VM *vm, Value hv) {
    if (hv.t != V_OBJ) return xstrdup("");
    Buf b; buf_init(&b);
    Value arr = get_property(vm, hv, "__headers");
    if (arr.t == V_OBJ && arr.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < arr.u.o->len; i++) {
            Value pr = arr.u.o->items[i];
            if (pr.t == V_OBJ && pr.u.o->type == OBJ_ARRAY && pr.u.o->len >= 2) {
                char *k = value_to_cstring(vm, pr.u.o->items[0]);
                char *v = value_to_cstring(vm, pr.u.o->items[1]);
                buf_append(&b, k); buf_append(&b, ": "); buf_append(&b, v); buf_append(&b, "\r\n");
                free(k); free(v);
            }
        }
        return b.data ? b.data : xstrdup("");
    }
    if (hv.u.o->type == OBJ_OBJECT) {
        for (Prop *pp = hv.u.o->props; pp; pp = pp->next) {
            if (pp->accessor) continue;
            char *k = xstrdup(pp->key);
            char *v = value_to_cstring(vm, pp->val);
            buf_append(&b, k); buf_append(&b, ": "); buf_append(&b, v); buf_append(&b, "\r\n");
            free(k); free(v);
        }
        return b.data ? b.data : xstrdup("");
    }
    free(b.data);
    return xstrdup("");
}
static int http_fetch_raw(const char *method, const char *url, const char *reqbody, const char *extra_headers, char **body_out, int *status_out, char **reason_out, char **headers_out) {
    if (!url || strncmp(url, "http://", 7) != 0) return -1;
    const char *p = url + 7, *slash = strchr(p, '/');
    char host[256] = {0}; int port = 80; const char *path = slash ? slash : "/";
    size_t hlen = slash ? (size_t)(slash - p) : strlen(p);
    if (hlen >= sizeof(host)) hlen = sizeof(host) - 1;
    memcpy(host, p, hlen); host[hlen] = 0;
    char *colon = strrchr(host, ':');
    if (colon) { *colon = 0; port = atoi(colon + 1); if (port <= 0) port = 80; }
    char portstr[16]; snprintf(portstr, sizeof(portstr), "%d", port);
    struct addrinfo hints; memset(&hints, 0, sizeof(hints)); hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, portstr, &hints, &res) != 0 || !res) return -1;
    int fd = -1;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol); if (fd < 0) continue;
        int fl = fcntl(fd, F_GETFL, 0); fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (rc < 0 && errno == EINPROGRESS) { fd_set wfds; FD_ZERO(&wfds); FD_SET(fd, &wfds); struct timeval tv; tv.tv_sec = 5; tv.tv_usec = 0;
            if (select(fd + 1, NULL, &wfds, NULL, &tv) > 0) { int soerr = 0; socklen_t sl = sizeof(soerr); getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl); if (soerr == 0) rc = 0; } }
        if (rc == 0) { fcntl(fd, F_SETFL, fl); break; }
        close(fd); fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) return -1;
    Buf req; buf_init(&req);
    buf_append(&req, method ? method : "GET"); buf_putc(&req, ' '); buf_append(&req, path); buf_append(&req, " HTTP/1.1\r\nHost: ");
    buf_append(&req, host); if (port != 80) { buf_putc(&req, ':'); char pb[16]; snprintf(pb, sizeof(pb), "%d", port); buf_append(&req, pb); }
    buf_append(&req, "\r\nConnection: close\r\nUser-Agent: xcjs/0.1\r\nAccept: */*\r\n");
    if (extra_headers && *extra_headers) { buf_append(&req, extra_headers); if (extra_headers[strlen(extra_headers)-1] != '\n') buf_append(&req, "\r\n"); }
    size_t blen = reqbody ? strlen(reqbody) : 0;
    if (blen > 0) { char cl[64]; snprintf(cl, sizeof(cl), "Content-Length: %zu\r\n", blen); buf_append(&req, cl); }
    buf_append(&req, "\r\n"); if (blen > 0) buf_append_n(&req, reqbody, blen);
    size_t sent = 0, total = req.len;
    while (sent < total) { ssize_t n = send(fd, req.data + sent, total - sent, 0); if (n <= 0) break; sent += (size_t)n; }
    free(req.data);
    Buf raw; buf_init(&raw); char tmp[8192]; ssize_t r;
    while ((r = recv(fd, tmp, sizeof(tmp), 0)) > 0) buf_append_n(&raw, tmp, (size_t)r);
    close(fd);
    if (raw.len == 0) { free(raw.data); return -1; }
    char *hdr_end = NULL;
    for (size_t i = 0; i + 3 < raw.len; i++) if (raw.data[i] == '\r' && raw.data[i+1] == '\n' && raw.data[i+2] == '\r' && raw.data[i+3] == '\n') { hdr_end = raw.data + i; break; }
    if (!hdr_end) { free(raw.data); return -1; }
    *hdr_end = 0;
    char *body = hdr_end + 4; size_t body_len = raw.len - (size_t)(body - raw.data);
    int status = 0; char *reason = xstrdup("");
    if (!strncmp(raw.data, "HTTP/", 5)) {
        char *stcopy = xstrdup(raw.data);
        char *sp = strchr(stcopy, ' ');
        if (sp) { status = atoi(sp + 1); char *rs = strchr(sp + 1, ' '); if (rs) { char *e = strchr(rs, '\r'); if (!e) e = strchr(rs, '\n'); if (!e) e = strchr(rs, '\r'); if (e) *e = 0; free(reason); reason = xstrdup(rs + 1); } }
        free(stcopy);
    }
    char *hs = xstrdup(raw.data); char *hscan = xstrdup(raw.data); int chunked = 0; long clen = -1;
    for (char *line = strtok(hscan, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (!strncasecmp(line, "Transfer-Encoding:", 18) && strstr(line, "chunked")) chunked = 1;
        if (!strncasecmp(line, "Content-Length:", 15)) clen = atol(line + 15);
    }
    char *out_body = NULL;
    if (chunked) {
        Buf dec; buf_init(&dec); size_t pos = 0;
        while (pos < body_len) {
            char *nl = memchr(body + pos, '\n', body_len - pos); if (!nl) break;
            long n = strtol(body + pos, NULL, 16); size_t next = (size_t)(nl - body) + 1;
            if (n <= 0 || next + (size_t)n > body_len) break;
            buf_append_n(&dec, body + next, (size_t)n); pos = next + (size_t)n + 2;
        }
        out_body = dec.data ? dec.data : xstrdup("");
    } else {
        if (clen >= 0 && (size_t)clen < body_len) body_len = (size_t)clen;
        out_body = xstrndup(body, body_len);
    }
    free(hscan);
    *body_out = out_body; *status_out = status; *reason_out = reason; *headers_out = hs;
    free(raw.data); return 0;
}
static Value headers_from_text(VM *vm, const char *htext) {
    Value hv = headers_new_obj(vm, v_undef());
    if (hv.t != V_OBJ) return hv;
    Obj *h = hv.u.o;
    Value lv = get_property(vm, hv, "__headers");
    Obj *list = lv.t == V_OBJ && lv.u.o->type == OBJ_ARRAY ? lv.u.o : NULL;
    if (!htext) return hv;
    char *copy = xstrdup(htext);
    for (char *line = strtok(copy, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        char *colon = strchr(line, ':'); if (!colon) continue;
        *colon = 0; char *v = colon + 1; while (*v == ' ' || *v == '\t') v++;
        char *k = line; for (char *q = k; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 32;
        (void)h;
        if (list) hd_add_pair(vm, list, k, v, 1);
    }
    free(copy); return hv;
}
static Value timer_schedule(VM *vm, int argc, Value *argv, int repeat) {
    if (argc < 1 || !promise_then_callable(argv[0])) return v_num(0);
    if (vm->task_count == vm->task_cap) { vm->task_cap = vm->task_cap ? vm->task_cap * 2 : 8; vm->tasks = xrealloc(vm->tasks, sizeof(Task) * (size_t)vm->task_cap); }
    Task *t = &vm->tasks[vm->task_count++];
    t->id = ++vm->next_task_id; t->fn = argv[0]; t->argc = argc > 2 ? argc - 2 : 0;
    t->argv = t->argc ? xmalloc(sizeof(Value) * (size_t)t->argc) : NULL;
    for (int i = 0; i < t->argc; i++) t->argv[i] = argv[2 + i];
    t->repeat = repeat;
    return v_num(t->id);
}

/* ---------------- Temporal helpers ---------------- */
static long long t_days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
static void t_civil_from_days(long long z, int *y, int *m, int *d) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long yy = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    unsigned mm = mp + (mp < 10 ? 3 : -9);
    *y = (int)(yy + (mm <= 2)); *m = (int)mm; *d = (int)dd;
}
static int t_days_in_month(int y, int m) {
    static const int dm[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m < 1 || m > 12) return 30;
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return dm[m - 1];
}
static int t_parse_date_str(const char *s, int *y, int *m, int *d) {
    *y = 1970; *m = 1; *d = 1;
    int n = sscanf(s, "%d-%d-%d", y, m, d); if (n < 3) n = sscanf(s, "%d/%d/%d", y, m, d);
    if (n < 3) return 0;
    if (*m < 1 || *m > 12 || *d < 1 || *d > 31) return 0;
    return 1;
}
static void t_parse_time_str(const char *s, double *vals) {
    vals[0]=vals[1]=vals[2]=vals[3]=0;
    const char *pt = strchr(s, 'T'); const char *sp = strchr(s, ' ');
    if (!pt && !sp && strchr(s, '-') != NULL) { vals[4]=0; vals[5]=0; return; } /* date-only string: no time part */
    const char *p = pt ? pt + 1 : (sp ? sp + 1 : s);
    while (*p == ' ') p++;
    int h=0, mi=0, se=0, ms=0, us=0, ns=0; int n = sscanf(p, "%d:%d:%d.%d", &h, &mi, &se, &ms);
    if (n < 1) n = sscanf(p, "%d", &h);
    if (se < 0) se = 0; if (ms < 0) ms = 0;
    /* fractional part up to 9 digits */
    const char *dot = strchr(p, '.');
    if (dot) { const char *q = dot + 1; char frac[10]; int k = 0; while (*q >= '0' && *q <= '9' && k < 9) frac[k++] = *q++; frac[k] = 0; while (k < 9) frac[k++] = '0'; ms = (frac[0]-'0')*100 + (frac[1]-'0')*10 + (frac[2]-'0'); us = (frac[3]-'0')*100 + (frac[4]-'0')*10 + (frac[5]-'0'); ns = (frac[6]-'0')*100 + (frac[7]-'0')*10 + (frac[8]-'0'); }
    vals[0]=h; vals[1]=mi; vals[2]=se; vals[3]=ms; vals[4]=us; vals[5]=ns;
}
static int t_parse_duration_str(const char *s, double *out) {
    for (int i = 0; i < 10; i++) out[i] = 0;
    if (!s || (*s != 'P' && *s != '-' && *s != '+')) return 0;
    int neg = 0; if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    if (*s == 'P') s++;
    int in_time = 0; double sign = neg ? -1 : 1;
    while (*s) {
        if (*s == 'T') { in_time = 1; s++; continue; }
        char *end = NULL; double val = strtod(s, &end); if (end == s) { s++; continue; }
        s = end; char u = *s ? *s++ : 0;
        int idx = -1;
        if (!in_time) { if (u=='Y') idx=0; else if (u=='M') idx=1; else if (u=='W') idx=2; else if (u=='D') idx=3; }
        else { if (u=='H') idx=4; else if (u=='M') idx=5; else if (u=='S') idx=6; }
        if (idx >= 0) out[idx] += sign * val;
    }
    return 1;
}
static void t_set_proto(Obj *o, const char *ctor_name) {
    if (!g_vm || !g_vm->global) return;
    Value T = env_get(g_vm->global, "Temporal");
    if (T.t != V_OBJ) return;
    Value C = get_property(g_vm, T, ctor_name);
    if (C.t != V_OBJ) return;
    Value P = get_property(g_vm, C, "prototype");
    if (P.t == V_OBJ) o->proto = P.u.o;
}
static Obj *t_make_instant(VM *vm, double ms) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "Instant"); obj_set(o, "__t", v_str("instant")); obj_set(o, "epochMilliseconds", v_num(ms)); obj_set(o, "epochMicroseconds", v_num(ms * 1000.0)); obj_set(o, "epochNanoseconds", v_num(ms * 1000000.0));
    double es = ms / 1000.0; if (es == (double)(long long)es) obj_set(o, "epochSeconds", v_num(es)); else obj_set(o, "epochSeconds", v_num(es));
    return o;
}
static int t_is_leap_year(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static void t_fill_date_fields(Obj *o, int y, int m, int d) {
    long long days = t_days_from_civil(y, (unsigned)m, (unsigned)d);
    long long jan1 = t_days_from_civil(y, 1, 1);
    int doy = (int)(days - jan1) + 1;
    int dow = (int)(((days + 3) % 7 + 7) % 7) + 1;
    int jan1dow = (int)(((jan1 + 3) % 7 + 7) % 7) + 1;
    int week = (doy - dow + 10) / 7;
    if (week < 1) week = 52 + (t_is_leap_year(y - 1) && jan1dow == 5 ? 1 : 0);
    else if (week == 53 && !(jan1dow == 4 || (t_is_leap_year(y) && jan1dow == 3))) week = 1;
    char mc[8]; snprintf(mc, sizeof(mc), "M%02d", m);
    obj_set(o, "calendarId", v_str("iso8601")); obj_set(o, "era", v_str(y > 0 ? "ce" : "bce")); obj_set(o, "eraYear", v_num(y > 0 ? y : 1 - y));
    obj_set(o, "monthCode", v_str(mc)); obj_set(o, "dayOfWeek", v_num(dow)); obj_set(o, "dayOfYear", v_num(doy)); obj_set(o, "weekOfYear", v_num(week));
    obj_set(o, "daysInWeek", v_num(7)); obj_set(o, "daysInMonth", v_num(t_days_in_month(y, m))); obj_set(o, "daysInYear", v_num(t_is_leap_year(y) ? 366 : 365));
    obj_set(o, "monthsInYear", v_num(12)); obj_set(o, "inLeapYear", v_bool(t_is_leap_year(y)));
}
static Obj *t_make_pdate(int y, int m, int d) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "PlainDate"); obj_set(o, "__t", v_str("pdate")); obj_set(o, "year", v_num(y)); obj_set(o, "month", v_num(m)); obj_set(o, "day", v_num(d)); t_fill_date_fields(o, y, m, d);
    return o;
}
static Obj *t_make_ptime(double *v) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "PlainTime"); obj_set(o, "__t", v_str("ptime")); obj_set(o, "hour", v_num(v[0])); obj_set(o, "minute", v_num(v[1])); obj_set(o, "second", v_num(v[2])); obj_set(o, "millisecond", v_num(v[3])); obj_set(o, "microsecond", v_num(v[4])); obj_set(o, "nanosecond", v_num(v[5])); obj_set(o, "calendarId", v_str("iso8601"));
    return o;
}
static Obj *t_make_pdt(int y, int m, int d, double *tv) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "PlainDateTime"); obj_set(o, "__t", v_str("pdt")); obj_set(o, "year", v_num(y)); obj_set(o, "month", v_num(m)); obj_set(o, "day", v_num(d));
    obj_set(o, "hour", v_num(tv[0])); obj_set(o, "minute", v_num(tv[1])); obj_set(o, "second", v_num(tv[2])); obj_set(o, "millisecond", v_num(tv[3])); obj_set(o, "microsecond", v_num(tv[4])); obj_set(o, "nanosecond", v_num(tv[5])); t_fill_date_fields(o, y, m, d);
    return o;
}
static Obj *t_make_dur(double *f) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "Duration"); obj_set(o, "__t", v_str("dur"));
    const char *names[10] = {"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
    for (int i = 0; i < 10; i++) obj_set(o, names[i], v_num(f[i]));
    double sign = 0; for (int i = 0; i < 10; i++) if (f[i]) { sign = f[i] > 0 ? 1 : -1; break; }
    obj_set(o, "sign", v_num(sign)); obj_set(o, "blank", v_bool(sign == 0));
    return o;
}
static Obj *t_make_zdt(VM *vm, double ms, const char *tz);
static double t_dur_field(VM *vm, Value v, const char *name) { if (v.t == V_OBJ) { Value x = get_property(vm, v, name); if (x.t != V_UNDEF) return value_to_number(x); } return 0; }
static void t_get_dur(VM *vm, Value v, double *f) {
    for (int i = 0; i < 10; i++) f[i] = 0;
    if (v.t == V_STR) { char *cs = value_to_cstring(vm, v); t_parse_duration_str(cs, f); free(cs); return; }
    if (v.t == V_OBJ) {
        const char *names[10] = {"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
        for (int i = 0; i < 10; i++) f[i] = t_dur_field(vm, v, names[i]);
    }
}
static double t_dur_ms(VM *vm, Value v) { double f[10]; t_get_dur(vm, v, f); return ((f[0]*365.0+f[1]*30.0+f[2]*7.0+f[3])*86400000.0) + f[4]*3600000.0 + f[5]*60000.0 + f[6]*1000.0 + f[7] + f[8]/1000.0 + f[9]/1e6; }
static void t_time_from_ms(double ms, double *v) {
    if (ms < 0) ms = fmod(ms, 86400000.0) + 86400000.0;
    ms = fmod(ms, 86400000.0); if (ms < 0) ms += 86400000.0;
    double h = floor(ms / 3600000.0); ms -= h * 3600000.0; double mi = floor(ms / 60000.0); ms -= mi * 60000.0; double se = floor(ms / 1000.0); ms -= se * 1000.0;
    v[0]=h; v[1]=mi; v[2]=se; v[3]=floor(ms); v[4]=0; v[5]=0;
}
static double t_time_ms(double *v) { return v[0]*3600000.0 + v[1]*60000.0 + v[2]*1000.0 + v[3] + v[4]/1000.0 + v[5]/1e6; }
static void t_obj_fields(VM *vm, Value v, int *y, int *m, int *d) {
    *y = 1970; *m = 1; *d = 1;
    if (v.t == V_STR) { char *cs = value_to_cstring(vm, v); t_parse_date_str(cs, y, m, d); free(cs); }
    else if (v.t == V_OBJ) { *y = (int)value_to_number(get_property(vm, v, "year")); Value mv = get_property(vm, v, "month"); if (mv.t == V_UNDEF) { Value mcv = get_property(vm, v, "monthCode"); if (mcv.t == V_STR && mcv.u.s && mcv.u.s[0] == 'M') *m = atoi(mcv.u.s + 1); } else *m = (int)value_to_number(mv); *d = (int)value_to_number(get_property(vm, v, "day")); if (*m <= 0) *m = 1; if (*d <= 0) *d = 1; }
}
static void t_obj_time(VM *vm, Value v, double *tv) {
    tv[0]=tv[1]=tv[2]=tv[3]=tv[4]=tv[5]=0;
    if (v.t == V_STR) { char *cs = value_to_cstring(vm, v); t_parse_time_str(cs, tv); free(cs); }
    else if (v.t == V_OBJ) { tv[0]=t_dur_field(vm,v,"hour"); tv[1]=t_dur_field(vm,v,"minute"); tv[2]=t_dur_field(vm,v,"second"); tv[3]=t_dur_field(vm,v,"millisecond"); tv[4]=t_dur_field(vm,v,"microsecond"); tv[5]=t_dur_field(vm,v,"nanosecond"); }
}
static void t_parse_datetime_str(const char *s, int *y, int *m, int *d, double *tv) {
    t_parse_date_str(s, y, m, d); t_parse_time_str(s, tv);
}
static Obj *t_make_zdt(VM *vm, double ms, const char *tz) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "ZonedDateTime"); obj_set(o, "__t", v_str("zdt")); obj_set(o, "epochMilliseconds", v_num(ms)); obj_set(o, "epochMicroseconds", v_num(ms * 1000.0)); obj_set(o, "epochSeconds", v_num(ms / 1000.0)); obj_set(o, "epochNanoseconds", v_num(ms * 1000000.0)); obj_set(o, "timeZoneId", v_str(tz && *tz ? tz : "UTC")); obj_set(o, "calendarId", v_str("iso8601")); obj_set(o, "offset", v_str("+00:00")); obj_set(o, "offsetNanoseconds", v_num(0)); obj_set(o, "hoursInDay", v_num(24));
    long long days = (long long)floor(ms / 86400000.0); double rem = ms - (double)days * 86400000.0; if (rem < 0) { rem += 86400000.0; days--; }
    int y, m, d; t_civil_from_days(days, &y, &m, &d); double tv[6]; t_time_from_ms(rem, tv);
    obj_set(o, "year", v_num(y)); obj_set(o, "month", v_num(m)); obj_set(o, "day", v_num(d)); obj_set(o, "hour", v_num(tv[0])); obj_set(o, "minute", v_num(tv[1])); obj_set(o, "second", v_num(tv[2])); obj_set(o, "millisecond", v_num(tv[3])); obj_set(o, "microsecond", v_num(0)); obj_set(o, "nanosecond", v_num(0)); t_fill_date_fields(o, y, m, d);
    return o;
}
static Obj *t_parse_date(VM *vm, Value v) {
    int y, m, d; t_obj_fields(vm, v, &y, &m, &d);
    if (v.t == V_STR) { char *cs = value_to_cstring(vm, v); const char *t = strchr(cs, 'T'); int dup=0; (void)t; (void)dup; t_parse_date_str(cs, &y, &m, &d); free(cs); }
    if (m < 1) m = 1; if (m > 12) m = 12; if (d < 1) d = 1; if (d > t_days_in_month(y,m)) d = t_days_in_month(y,m);
    return t_make_pdate(y, m, d);
}
static Obj *t_parse_time(VM *vm, Value v) {
    double tv[6]; t_obj_time(vm, v, tv);
    tv[0] = fmod(tv[0], 24.0); if (tv[0] < 0) tv[0] += 24.0;
    return t_make_ptime(tv);
}
static Obj *t_parse_pdt(VM *vm, Value v) {
    int y = 1970, m = 1, d = 1; double tv[6] = {0,0,0,0,0,0};
    if (v.t == V_STR) { char *cs = value_to_cstring(vm, v); t_parse_datetime_str(cs, &y, &m, &d, tv); free(cs); }
    else if (v.t == V_OBJ) { t_obj_fields(vm, v, &y, &m, &d); t_obj_time(vm, v, tv); }
    return t_make_pdt(y, m, d, tv);
}
static double t_prop_num(Obj *o, const char *k) { Prop *p = obj_find_prop(o, k); return p ? value_to_number(p->val) : 0; }
static Obj *t_make_ym(int y, int m) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "PlainYearMonth"); obj_set(o, "__t", v_str("ym")); obj_set(o, "year", v_num(y)); obj_set(o, "month", v_num(m));
    long long days = t_days_from_civil(y, (unsigned)m, 1); (void)days;
    char mc[8]; snprintf(mc, sizeof(mc), "M%02d", m);
    obj_set(o, "calendarId", v_str("iso8601")); obj_set(o, "era", v_str(y > 0 ? "ce" : "bce")); obj_set(o, "eraYear", v_num(y > 0 ? y : 1 - y)); obj_set(o, "monthCode", v_str(mc));
    obj_set(o, "daysInMonth", v_num(t_days_in_month(y, m))); obj_set(o, "daysInYear", v_num(t_is_leap_year(y) ? 366 : 365)); obj_set(o, "monthsInYear", v_num(12)); obj_set(o, "inLeapYear", v_bool(t_is_leap_year(y)));
    return o;
}
static Obj *t_make_md(int m, int d) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "PlainMonthDay"); obj_set(o, "__t", v_str("md")); obj_set(o, "month", v_num(m)); obj_set(o, "day", v_num(d));
    char mc[8]; snprintf(mc, sizeof(mc), "M%02d", m); obj_set(o, "monthCode", v_str(mc)); obj_set(o, "calendarId", v_str("iso8601"));
    return o;
}
static Obj *t_parse_ym(VM *vm, Value v) {
    int y = 1970, m = 1, d = 1; t_obj_fields(vm, v, &y, &m, &d);
    if (v.t == V_STR) { char *cs = value_to_cstring(vm, v); t_parse_date_str(cs, &y, &m, &d); free(cs); }
    if (m < 1) m = 1; if (m > 12) m = 12;
    return t_make_ym(y, m);
}
static Obj *t_parse_md(VM *vm, Value v) {
    int y = 1972, m = 1, d = 1; t_obj_fields(vm, v, &y, &m, &d);
    if (v.t == V_STR) {
        char *cs = value_to_cstring(vm, v); int dashes = 0; for (char *q = cs; *q; q++) if (*q == '-') dashes++;
        const char *p = cs; while (*p == '-') p++;
        if (cs[0] == '-' && cs[1] == '-') { int mm = 1, dd = 1; if (sscanf(cs + 2, "%d-%d", &mm, &dd) == 2) { m = mm; d = dd; } }
        else if (dashes == 1) { int mm = 1, dd = 1; if (sscanf(p, "%d-%d", &mm, &dd) == 2) { m = mm; d = dd; } }
        else t_parse_date_str(cs, &y, &m, &d);
        free(cs);
    }
    if (m < 1) m = 1; if (m > 12) m = 12; if (d < 1) d = 1; if (d > t_days_in_month(1972, m)) d = t_days_in_month(1972, m);
    return t_make_md(m, d);
}

/* ---------------- Temporal rounding / overflow / ISO fields helpers ---------------- */
static const char *t_unit_names[10] = {"year","month","week","day","hour","minute","second","millisecond","microsecond","nanosecond"};
static const double t_unit_ns[10] = {
    365.0*86400000000000.0, 30.0*86400000000000.0, 7.0*86400000000000.0, 86400000000000.0,
    3600000000000.0, 60000000000.0, 1000000000.0, 1000000.0, 1000.0, 1.0
};
static int t_unit_rank_str(const char *s) {
    if (!s) return -1;
    for (int i = 0; i < 10; i++) {
        if (!strcmp(s, t_unit_names[i])) return i;
        size_t n = strlen(t_unit_names[i]);
        if (!strncmp(s, t_unit_names[i], n) && !strcmp(s + n, "s")) return i;
    }
    return -1;
}
static int t_round_mode_id(const char *s) {
    if (!s) return 0;
    if (!strcmp(s, "halfExpand")) return 0;
    if (!strcmp(s, "ceil")) return 1;
    if (!strcmp(s, "floor")) return 2;
    if (!strcmp(s, "trunc")) return 3;
    if (!strcmp(s, "halfEven")) return 4;
    if (!strcmp(s, "halfTrunc")) return 5;
    if (!strcmp(s, "halfCeil")) return 6;
    if (!strcmp(s, "halfFloor")) return 7;
    return -1;
}
static double t_round_inc(double x, double inc, int mode) {
    if (!(inc > 0)) inc = 1;
    double q = x / inc, r;
    double fl = floor(q), frac = q - fl;
    const double eps = 1e-12;
    if (frac < eps) frac = 0; else if (frac > 1.0 - eps) { fl += 1; frac = 0; }
    switch (mode) {
        case 1: r = (frac > 0) ? fl + 1 : fl; break;               /* ceil */
        case 2: r = fl; break;                                      /* floor */
        case 3: r = (x >= 0) ? floor(q + eps) : ceil(q - eps); break; /* trunc */
        case 4: /* halfEven */
            if (frac > 0.5) r = fl + 1;
            else if (frac < 0.5) r = fl;
            else { double a = fabs(fmod(fl, 2.0)), b = fabs(fmod(fl + 1, 2.0)); r = (a < eps) ? fl : (b < eps ? fl + 1 : fl); }
            break;
        case 5: /* halfTrunc */
            if (frac > 0.5) r = fl + 1; else if (frac < 0.5) r = fl; else r = (x >= 0) ? fl : fl + 1; break;
        case 6: /* halfCeil */
            if (frac > 0.5) r = fl + 1; else if (frac < 0.5) r = fl; else r = fl + 1; break;
        case 7: /* halfFloor */
            if (frac > 0.5) r = fl + 1; else if (frac < 0.5) r = fl; else r = fl; break;
        default: /* halfExpand */
            if (frac > 0.5) r = fl + 1; else if (frac < 0.5) r = fl; else r = (x >= 0) ? fl + 1 : fl; break;
    }
    double out = r * inc;
    if (out == 0) out = 0;
    return out;
}
static int t_parse_round_opts(VM *vm, Value opts, int *smallest, int *largest, double *inc, int *mode, int require_smallest) {
    *smallest = -1; *largest = -1; *inc = 1; *mode = 0;
    if (opts.t == V_UNDEF || opts.t == V_NULL) {
        if (require_smallest) { vm_throw_named(vm, "TypeError", "options is undefined"); return 0; }
        return 1;
    }
    if (opts.t == V_STR) {
        char *cs = value_to_cstring(vm, opts);
        int r = t_unit_rank_str(cs); free(cs);
        if (r < 0) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
        *smallest = r; return 1;
    }
    if (opts.t != V_OBJ) { if (require_smallest) { vm_throw_named(vm, "TypeError", "options must be an object"); return 0; } return 1; }
    Value sv = get_property(vm, opts, "smallestUnit");
    if (sv.t != V_UNDEF) {
        char *cs = value_to_cstring(vm, sv);
        int r = t_unit_rank_str(cs); free(cs);
        if (r < 0) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
        *smallest = r;
    }
    Value lv = get_property(vm, opts, "largestUnit");
    if (lv.t != V_UNDEF) {
        char *cs = value_to_cstring(vm, lv);
        int r = (!strcmp(cs, "auto")) ? -1 : t_unit_rank_str(cs); free(cs);
        if (r < -1) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
        *largest = r;
    }
    Value iv = get_property(vm, opts, "roundingIncrement");
    if (iv.t != V_UNDEF) {
        double d = value_to_number(iv);
        if (!(d >= 1) || d > 1e9 || floor(d) != d) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; }
        *inc = d;
    }
    Value mv = get_property(vm, opts, "roundingMode");
    if (mv.t != V_UNDEF) {
        char *cs = value_to_cstring(vm, mv);
        int r = t_round_mode_id(cs); free(cs);
        if (r < 0) { vm_throw_named(vm, "RangeError", "Invalid roundingMode"); return 0; }
        *mode = r;
    }
    if (require_smallest && *smallest < 0) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
    return 1;
}
static int t_round_inc_valid(VM *vm, int s, double inc, int round_strict) {
    if (inc <= 1) return 1;
    if (s <= 2) { if (round_strict) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; } return 1; }
    if (s == 3) { if (round_strict && inc != 1) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; } return 1; }
    if (s == 4) { if (inc >= 24.0 || fmod(24.0, inc) != 0) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; } return 1; }
    if (s == 5 || s == 6) { if (inc >= 60.0 || fmod(60.0, inc) != 0) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; } return 1; }
    if (inc >= 1000.0 || fmod(1000.0, inc) != 0) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; }
    return 1;
}
static int t_overflow_reject(VM *vm, Value opts) {
    if (opts.t == V_OBJ) {
        Value ov = get_property(vm, opts, "overflow");
        if (ov.t != V_UNDEF) {
            char *cs = value_to_cstring(vm, ov);
            int r = 0;
            if (!strcmp(cs, "reject")) r = 1;
            else if (!strcmp(cs, "constrain")) r = 0;
            else { free(cs); vm_throw_named(vm, "RangeError", "Invalid overflow"); return 0; }
            free(cs); return r;
        }
    }
    return 0;
}
static int t_validate_date(VM *vm, int *py, int *pm, int *pd, int reject) {
    int y = *py, m = *pm, d = *pd;
    if (reject) {
        if (m < 1 || m > 12 || d < 1 || d > t_days_in_month(y, m)) { vm_throw_named(vm, "RangeError", "Invalid date"); return 0; }
        return 1;
    }
    if (m < 1) m = 1; if (m > 12) m = 12;
    int dim = t_days_in_month(y, m); if (d < 1) d = 1; if (d > dim) d = dim;
    *pm = m; *pd = d; return 1;
}
static int t_validate_time(VM *vm, double *tv, int reject) {
    if (reject) {
        if (tv[0] < 0 || tv[0] > 23 || tv[1] < 0 || tv[1] > 59 || tv[2] < 0 || tv[2] > 59 ||
            tv[3] < 0 || tv[3] > 999 || tv[4] < 0 || tv[4] > 999 || tv[5] < 0 || tv[5] > 999) {
            vm_throw_named(vm, "RangeError", "Invalid time"); return 0;
        }
        return 1;
    }
    for (int i = 0; i < 6; i++) if (!(tv[i] >= 0) || fmod(tv[i], 1.0) != 0) tv[i] = 0;
    tv[0] = fmod(tv[0], 24.0);
    if (tv[1] > 59) tv[1] = 59; if (tv[2] > 59) tv[2] = 59;
    if (tv[3] > 999) tv[3] = 999; if (tv[4] > 999) tv[4] = 999; if (tv[5] > 999) tv[5] = 999;
    return 1;
}
static Obj *t_parse_date_ov(VM *vm, Value v, int reject) {
    int y = 1970, m = 1, d = 1;
    if (v.t == V_STR) {
        char *cs = value_to_cstring(vm, v); int n = sscanf(cs, "%d-%d-%d", &y, &m, &d); if (n < 3) { y = 1970; m = 1; d = 1; }
        free(cs);
    } else if (v.t == V_OBJ) {
        y = (int)value_to_number(get_property(vm, v, "year"));
        Value mv = get_property(vm, v, "month");
        if (mv.t == V_UNDEF) { Value mcv = get_property(vm, v, "monthCode"); if (mcv.t == V_STR && mcv.u.s && mcv.u.s[0] == 'M') m = atoi(mcv.u.s + 1); else m = 1; }
        else m = (int)value_to_number(mv);
        Value dv = get_property(vm, v, "day"); d = (dv.t == V_UNDEF) ? 1 : (int)value_to_number(dv);
    }
    if (vm_stopped(vm)) return t_make_pdate(1970, 1, 1);
    if (!t_validate_date(vm, &y, &m, &d, reject)) return t_make_pdate(1970, 1, 1);
    return t_make_pdate(y, m, d);
}
static Obj *t_parse_pdt_ov(VM *vm, Value v, int reject) {
    int y = 1970, m = 1, d = 1; double tv[6] = {0,0,0,0,0,0};
    if (v.t == V_STR) {
        char *cs = value_to_cstring(vm, v); int n = sscanf(cs, "%d-%d-%d", &y, &m, &d); if (n < 3) { y = 1970; m = 1; d = 1; }
        t_parse_time_str(cs, tv); free(cs);
    } else if (v.t == V_OBJ) {
        y = (int)value_to_number(get_property(vm, v, "year"));
        Value mv = get_property(vm, v, "month");
        if (mv.t == V_UNDEF) { Value mcv = get_property(vm, v, "monthCode"); if (mcv.t == V_STR && mcv.u.s && mcv.u.s[0] == 'M') m = atoi(mcv.u.s + 1); else m = 1; }
        else m = (int)value_to_number(mv);
        Value dv = get_property(vm, v, "day"); d = (dv.t == V_UNDEF) ? 1 : (int)value_to_number(dv);
        for (int i = 0; i < 6; i++) { Value x = get_property(vm, v, t_unit_names[4 + i]); if (x.t != V_UNDEF) tv[i] = value_to_number(x); }
    }
    if (vm_stopped(vm)) return t_make_pdt(1970, 1, 1, tv);
    if (!t_validate_date(vm, &y, &m, &d, reject) || !t_validate_time(vm, tv, reject)) return t_make_pdt(1970, 1, 1, tv);
    return t_make_pdt(y, m, d, tv);
}
static Obj *t_parse_time_ov(VM *vm, Value v, int reject) {
    double tv[6] = {0,0,0,0,0,0};
    t_obj_time(vm, v, tv);
    if (vm_stopped(vm)) return t_make_ptime(tv);
    if (!t_validate_time(vm, tv, reject)) return t_make_ptime(tv);
    return t_make_ptime(tv);
}
static Obj *t_parse_ym_ov(VM *vm, Value v, int reject) {
    int y = 1970, m = 1, d = 1;
    if (v.t == V_STR) {
        char *cs = value_to_cstring(vm, v); int n = sscanf(cs, "%d-%d", &y, &m); if (n < 2) { y = 1970; m = 1; }
        Value dv = v_undef(); (void)dv; free(cs);
    } else if (v.t == V_OBJ) {
        Value yv = get_property(vm, v, "year"); y = (yv.t == V_UNDEF) ? 1970 : (int)value_to_number(yv);
        Value mv = get_property(vm, v, "month");
        if (mv.t == V_UNDEF) { Value mcv = get_property(vm, v, "monthCode"); if (mcv.t == V_STR && mcv.u.s && mcv.u.s[0] == 'M') m = atoi(mcv.u.s + 1); else m = 1; }
        else m = (int)value_to_number(mv);
    }
    if (vm_stopped(vm)) return t_make_ym(1970, 1);
    if (reject && (m < 1 || m > 12)) { vm_throw_named(vm, "RangeError", "Invalid month"); return t_make_ym(1970, 1); }
    if (m < 1) m = 1; if (m > 12) m = 12;
    (void)d;
    return t_make_ym(y, m);
}
static Obj *t_parse_md_ov(VM *vm, Value v, int reject) {
    int y = 1972, m = 1, d = 1;
    if (v.t == V_STR) {
        char *cs = value_to_cstring(vm, v); int dashes = 0; for (char *q = cs; *q; q++) if (*q == '-') dashes++;
        const char *p = cs; while (*p == '-') p++;
        if (cs[0] == '-' && cs[1] == '-') { int mm = 1, dd = 1; if (sscanf(cs + 2, "%d-%d", &mm, &dd) == 2) { m = mm; d = dd; } }
        else if (dashes == 1) { int mm = 1, dd = 1; if (sscanf(p, "%d-%d", &mm, &dd) == 2) { m = mm; d = dd; } }
        else t_parse_date_str(cs, &y, &m, &d);
        free(cs);
    } else if (v.t == V_OBJ) {
        Value mv = get_property(vm, v, "month");
        if (mv.t == V_UNDEF) { Value mcv = get_property(vm, v, "monthCode"); if (mcv.t == V_STR && mcv.u.s && mcv.u.s[0] == 'M') m = atoi(mcv.u.s + 1); else m = 1; }
        else m = (int)value_to_number(mv);
        Value dv = get_property(vm, v, "day"); d = (dv.t == V_UNDEF) ? 1 : (int)value_to_number(dv);
    }
    if (vm_stopped(vm)) return t_make_md(1, 1);
    int dd = d, mm = m;
    if (reject) { if (m < 1 || m > 12 || d < 1 || d > t_days_in_month(1972, m)) { vm_throw_named(vm, "RangeError", "Invalid date"); return t_make_md(1, 1); } }
    else { if (m < 1) m = 1; if (m > 12) m = 12; if (d < 1) d = 1; if (d > t_days_in_month(1972, m)) d = t_days_in_month(1972, m); }
    (void)dd; (void)mm; (void)y;
    return t_make_md(m, d);
}
static void t_time_vals_from_ns(double ns, double *tv) {
    const double DAY = 86400000000000.0;
    ns = fmod(ns, DAY); if (ns < 0) ns += DAY;
    double h = floor(ns / 3600000000000.0); ns -= h * 3600000000000.0;
    double mi = floor(ns / 60000000000.0); ns -= mi * 60000000000.0;
    double se = floor(ns / 1000000000.0); ns -= se * 1000000000.0;
    double ms = floor(ns / 1000000.0); ns -= ms * 1000000.0;
    double us = floor(ns / 1000.0); ns -= us * 1000.0;
    tv[0]=h; tv[1]=mi; tv[2]=se; tv[3]=ms; tv[4]=us; tv[5]=ns;
}
static double t_time_vals_ns(double *tv) {
    return ((tv[0]*3600.0 + tv[1]*60.0 + tv[2])*1000.0 + tv[3])*1000000.0 + tv[4]*1000.0 + tv[5];
}
static double t_dur_total_ns(VM *vm, Value self, Value rel) {
    double f[10]; const char *names[10]={"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
    for (int i = 0; i < 10; i++) f[i] = value_to_number(get_property(vm, self, names[i]));
    double cal_days = 0, time_ns = 0;
    if (f[0] != 0 || f[1] != 0 || f[2] != 0 || f[3] != 0) {
        int ry = 1970, rm = 1, rd = 1;
        if (rel.t == V_STR || rel.t == V_OBJ) { int ty=1970,tm=1,td=1; if (rel.t == V_STR) { char *cs=value_to_cstring(vm,rel); t_parse_date_str(cs,&ty,&tm,&td); free(cs); } else { ty=(int)value_to_number(get_property(vm,rel,"year")); Value mv=get_property(vm,rel,"month"); tm=(mv.t!=V_UNDEF)?(int)value_to_number(mv):1; Value dv=get_property(vm,rel,"day"); td=(dv.t!=V_UNDEF)?(int)value_to_number(dv):1; } ry=ty; rm=tm; rd=td; }
        long long start = t_days_from_civil(ry, (unsigned)rm, (unsigned)rd);
        long long totalm = (long long)ry * 12 + (rm - 1) + (long long)floor(f[0] * 12.0 + f[1]);
        int ny = (int)floor((double)totalm / 12.0); int nm = (int)(totalm - (long long)ny * 12) + 1;
        int nd = rd; int dim = t_days_in_month(ny, nm); if (nd > dim) nd = dim;
        long long mid = t_days_from_civil(ny, (unsigned)nm, (unsigned)nd);
        long long end = mid + (long long)floor(f[2] * 7.0 + f[3]);
        cal_days = (double)(end - start);
        time_ns = f[4]*3600000000000.0 + f[5]*60000000000.0 + f[6]*1000000000.0 + f[7]*1000000.0 + f[8]*1000.0 + f[9];
    } else {
        time_ns = f[4]*3600000000000.0 + f[5]*60000000000.0 + f[6]*1000000000.0 + f[7]*1000000.0 + f[8]*1000.0 + f[9];
    }
    return cal_days * 86400000000000.0 + time_ns;
}
static double t_pdt_ms(int y, int m, int d, double *tv);
static Obj *t_add_obj(VM *vm, Value self, Value dur, int sign, int kind);
static void t_add_months_ymd(int y, int m, int d, int months, int *oy, int *om, int *od);
static void t_decomp_ms_into(double diff_ms, int largest, int smallest, double inc, int mode, double *f);
static double t_temporal_obj_ms(VM *vm, Value v, int kind);
static int t_rel_anchor(VM *vm, Value rel, int *y, int *m, int *d, double *tv);
static int t_parse_dur_round_opts(VM *vm, Value opts, int *smallest, int *largest, double *inc, int *mode) {
    *smallest = -1; *largest = -1; *inc = 1; *mode = 0;
    if (opts.t == V_UNDEF || opts.t == V_NULL) return 1;
    if (opts.t == V_STR) {
        char *cs = value_to_cstring(vm, opts);
        int r = t_unit_rank_str(cs); free(cs);
        if (r < 0) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
        *smallest = r; return 1;
    }
    if (opts.t != V_OBJ) return 1;
    Value sv = get_property(vm, opts, "smallestUnit");
    if (sv.t != V_UNDEF) {
        char *cs = value_to_cstring(vm, sv);
        int r = t_unit_rank_str(cs); free(cs);
        if (r < 0) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
        *smallest = r;
    }
    Value lv = get_property(vm, opts, "largestUnit");
    if (lv.t != V_UNDEF) {
        char *cs = value_to_cstring(vm, lv);
        int r = (!strcmp(cs, "auto")) ? -1 : t_unit_rank_str(cs); free(cs);
        if (r < -1) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
        *largest = r;
    }
    Value iv = get_property(vm, opts, "roundingIncrement");
    if (iv.t != V_UNDEF) {
        double d = value_to_number(iv);
        if (!(d >= 1) || d > 1e9 || floor(d) != d) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; }
        *inc = d;
    }
    Value mv = get_property(vm, opts, "roundingMode");
    if (mv.t != V_UNDEF) {
        char *cs = value_to_cstring(vm, mv);
        int r = t_round_mode_id(cs); free(cs);
        if (r < 0) { vm_throw_named(vm, "RangeError", "Invalid roundingMode"); return 0; }
        *mode = r;
    }
    if (*smallest >= 0 && *inc > 1) {
        int s = *smallest;
        if (s == 4) { if (*inc >= 24.0 || fmod(24.0, *inc) != 0) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; } }
        else if (s == 5 || s == 6) { if (*inc >= 60.0 || fmod(60.0, *inc) != 0) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; } }
        else if (s >= 7) { if (*inc >= 1000.0 || fmod(1000.0, *inc) != 0) { vm_throw_named(vm, "RangeError", "Invalid roundingIncrement"); return 0; } }
    }
    return 1;
}
static const double t_unit_ms[10];
static Value t_dur_round(VM *vm, Value self, Value optsv, int argc) {
    int smallest = -1, largest = -1, mode = 0; double inc = 1;
    if (argc < 1) { vm_throw_named(vm, "TypeError", "options is undefined"); return v_undef(); }
    if (!t_parse_dur_round_opts(vm, optsv, &smallest, &largest, &inc, &mode)) return v_undef();
    if (vm_stopped(vm)) return v_undef();
    const char *names[10]={"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
    double f[10]; for (int i = 0; i < 10; i++) f[i] = value_to_number(get_property(vm, self, names[i]));
    if (vm_stopped(vm)) return v_undef();
    if (smallest < 0) smallest = 9;
    if (largest < 0) {
        largest = 9;
        for (int i = 0; i < 10; i++) if (f[i] != 0) { largest = i; break; }
        if (largest > smallest) largest = smallest;
    }
    if (largest > smallest) {
        vm_throw_named(vm, "RangeError", "smallestUnit was larger than largestUnit");
        return v_undef();
    }
    if (inc > 1 && smallest <= 3 && largest != smallest) {
        vm_throw_named(vm, "RangeError", "Invalid roundingIncrement");
        return v_undef();
    }
    Value rel = v_undef();
    if (optsv.t == V_OBJ) rel = get_property(vm, optsv, "relativeTo");
    if (vm_stopped(vm)) return v_undef();
    int has_cal = (f[0] != 0 || f[1] != 0 || f[2] != 0);
    int has_rel = (rel.t != V_UNDEF && rel.t != V_NULL);
    if ((has_cal || smallest <= 2 || largest <= 2) && !has_rel) {
        vm_throw_named(vm, "RangeError", "relativeTo is required");
        return v_undef();
    }
    double nf[10] = {0};
    if (largest >= 3) {
        double total = t_dur_total_ns(vm, self, rel);
        if (vm_stopped(vm)) return v_undef();
        double quantum = inc * t_unit_ns[smallest];
        double rounded = t_round_inc(total, quantum, mode);
        double sign = rounded < 0 ? -1 : 1; double rem = fabs(rounded);
        for (int r = largest; r <= smallest; r++) {
            double u = t_unit_ns[r];
            if (r == smallest) { nf[r] = rem / u; rem = 0; }
            else { double q = floor(rem / u + 1e-12); nf[r] = q; rem -= q * u; if (rem < 0) rem = 0; }
            nf[r] *= sign;
        }
        if (rounded == 0) for (int i = 0; i < 10; i++) nf[i] = 0;
        return v_obj(t_make_dur(nf));
    }
    /* largest <= 2: calendar-aware rounding anchored at relativeTo */
    int ay, am, ad; double atv[6];
    if (!t_rel_anchor(vm, rel, &ay, &am, &ad, atv)) { vm_throw_named(vm, "RangeError", "Invalid relativeTo"); return v_undef(); }
    Obj *anchor = t_make_pdt(ay, am, ad, atv);
    Obj *end = t_add_obj(vm, v_obj(anchor), self, 1, 4);
    if (vm_stopped(vm)) return v_undef();
    double start_ms = t_pdt_ms(ay, am, ad, atv);
    double end_ms = t_temporal_obj_ms(vm, v_obj(end), 4);
    double diff = end_ms - start_ms;
    if (diff == 0) return v_obj(t_make_dur(nf));
    int sign = diff < 0 ? -1 : 1;
    if (largest == 2) {
        t_decomp_ms_into(diff, 2, smallest, inc, mode, nf);
        return v_obj(t_make_dur(nf));
    }
    const double day_ms = 86400000.0;
    const char *tn[6] = {"hour","minute","second","millisecond","microsecond","nanosecond"};
    int sy = ay, sm = am, sd = ad;
    double stv[6]; for (int i = 0; i < 6; i++) stv[i] = atv[i];
    int ey = (int)value_to_number(get_property(vm, v_obj(end), "year")), em = (int)value_to_number(get_property(vm, v_obj(end), "month")), ed = (int)value_to_number(get_property(vm, v_obj(end), "day"));
    double etv[6]; for (int i = 0; i < 6; i++) etv[i] = value_to_number(get_property(vm, v_obj(end), tn[i]));
    double end_abs = t_pdt_ms(ey, em, ed, etv);
    int M = 0; int my = sy, mm = sm, md = sd; double anchor_m_ms = start_ms; double rem_ms = 0; double len_ms = 30.0 * day_ms;
    if (sign > 0) {
        M = (ey - sy) * 12 + (em - sm); if (ed < sd) M--;
        if (M < 0) M = 0;
        t_add_months_ymd(sy, sm, sd, M, &my, &mm, &md);
        anchor_m_ms = t_pdt_ms(my, mm, md, stv);
        rem_ms = end_abs - anchor_m_ms; if (rem_ms < 0) rem_ms = 0;
        if (smallest == 0) {
            int Y = M / 12;
            int yy, ym, yd; t_add_months_ymd(sy, sm, sd, Y * 12, &yy, &ym, &yd);
            double y0 = t_pdt_ms(yy, ym, yd, stv);
            int ny2, nm2, nd2; t_add_months_ymd(yy, ym, yd, 12, &ny2, &nm2, &nd2);
            double y1 = t_pdt_ms(ny2, nm2, nd2, stv);
            len_ms = y1 - y0; if (len_ms <= 0) len_ms = 365.0 * day_ms;
            double rem = end_abs - y0; if (rem < 0) rem = 0;
            nf[0] = t_round_inc((double)Y + rem / len_ms, inc, mode);
        } else if (smallest == 1) {
            int ny2, nm2, nd2; t_add_months_ymd(my, mm, md, 1, &ny2, &nm2, &nd2);
            len_ms = t_pdt_ms(ny2, nm2, nd2, stv) - anchor_m_ms; if (len_ms <= 0) len_ms = 30.0 * day_ms;
            double rm = t_round_inc((double)M + rem_ms / len_ms, inc, mode);
            if (largest == 0) { double yy = floor(rm / 12.0 + 1e-9); nf[0] = yy; nf[1] = rm - yy * 12.0; }
            else nf[1] = rm;
        } else if (smallest == 2) {
            if (largest == 0) { nf[0] = floor(M / 12.0); nf[1] = (double)(M % 12); } else nf[1] = M;
            nf[2] = t_round_inc(rem_ms / (7.0 * day_ms), inc, mode);
        } else {
            if (largest == 0) { nf[0] = floor(M / 12.0); nf[1] = (double)(M % 12); } else nf[1] = M;
            double rr = t_round_inc(rem_ms, inc * t_unit_ms[smallest], mode);
            if (rr != 0) {
                double rem = rr;
                for (int k = 3; k <= smallest; k++) {
                    double u = t_unit_ms[k];
                    if (k == smallest) { nf[k] = rem / u; rem = 0; }
                    else { double q = floor(rem / u + 1e-9); nf[k] = q; rem -= q * u; if (rem < 0) rem = 0; }
                }
            }
        }
        return v_obj(t_make_dur(nf));
    }
    /* negative direction: step backwards from original anchor */
    M = (sy - ey) * 12 + (sm - em); if (M < 0) M = 0;
    for (;;) {
        int ty, tm, td; t_add_months_ymd(sy, sm, sd, -M, &ty, &tm, &td);
        double tms = t_pdt_ms(ty, tm, td, stv);
        if (tms < end_abs && M > 0) { M--; continue; }
        my = ty; mm = tm; md = td; anchor_m_ms = tms; break;
    }
    for (;;) {
        int ty, tm, td; t_add_months_ymd(sy, sm, sd, -(M + 1), &ty, &tm, &td);
        double tms = t_pdt_ms(ty, tm, td, stv);
        if (tms >= end_abs) { M++; my = ty; mm = tm; md = td; anchor_m_ms = tms; continue; }
        break;
    }
    rem_ms = anchor_m_ms - end_abs; if (rem_ms < 0) rem_ms = 0;
    if (smallest == 0) {
        int Y = M / 12;
        int yy, ym, yd; t_add_months_ymd(sy, sm, sd, -Y * 12, &yy, &ym, &yd);
        double y0 = t_pdt_ms(yy, ym, yd, stv);
        int py2, pm2, pd2; t_add_months_ymd(yy, ym, yd, -12, &py2, &pm2, &pd2);
        double y1 = t_pdt_ms(py2, pm2, pd2, stv);
        len_ms = y0 - y1; if (len_ms <= 0) len_ms = 365.0 * day_ms;
        double rem = y0 - end_abs; if (rem < 0) rem = 0;
        double years_f = (double)Y + rem / len_ms;
        nf[0] = t_round_inc(-years_f, inc, mode);
    } else if (smallest == 1) {
        int py2, pm2, pd2; t_add_months_ymd(my, mm, md, -1, &py2, &pm2, &pd2);
        len_ms = anchor_m_ms - t_pdt_ms(py2, pm2, pd2, stv); if (len_ms <= 0) len_ms = 30.0 * day_ms;
        double months_f = (double)M + rem_ms / len_ms;
        double rm = t_round_inc(-months_f, inc, mode);
        if (largest == 0) {
            double sg = rm < 0 ? -1 : 1; double mag = fabs(rm);
            double yy = floor(mag / 12.0 + 1e-9);
            nf[0] = sg * yy; nf[1] = sg * (mag - yy * 12.0);
        } else nf[1] = rm;
    } else {
        if (largest == 0) { nf[0] = -(double)(M / 12); nf[1] = -(double)(M % 12); } else nf[1] = -M;
        if (smallest == 2) {
            nf[2] = t_round_inc(-rem_ms / (7.0 * day_ms), inc, mode);
        } else {
            double rr = t_round_inc(-rem_ms, inc * t_unit_ms[smallest], mode);
            if (rr != 0) {
                double sg = rr < 0 ? -1 : 1; double rem = fabs(rr);
                for (int k = 3; k <= smallest; k++) {
                    double u = t_unit_ms[k];
                    if (k == smallest) { nf[k] = sg * (rem / u); rem = 0; }
                    else { double q = floor(rem / u + 1e-9); nf[k] = sg * q; rem -= q * u; if (rem < 0) rem = 0; }
                }
            }
        }
    }
    return v_obj(t_make_dur(nf));
}

static double t_tz_offset_ns_of_id(const char *id) {
    if (!id || !*id) return 0;
    if (!strcmp(id, "UTC") || !strcmp(id, "Z")) return 0;
    if (id[0] == '+' || id[0] == '-') {
        int sg = id[0] == '-' ? -1 : 1; int h = 0, m = 0, se = 0;
        if (sscanf(id + 1, "%d:%d:%d", &h, &m, &se) >= 2 || sscanf(id + 1, "%2d%2d%2d", &h, &m, &se) >= 2)
            return sg * ((double)h * 3600000000000.0 + (double)m * 60000000000.0 + (double)se * 1000000000.0);
    }
    return 0;
}
static void t_tz_offset_fmt(double ns, char *buf, size_t cap) {
    int sg = ns < 0 ? -1 : 1; double a = fabs(ns);
    int h = (int)floor(a / 3600000000000.0); a -= h * 3600000000000.0;
    int m = (int)floor(a / 60000000000.0); a -= m * 60000000000.0;
    int s = (int)floor(a / 1000000000.0);
    if (s) snprintf(buf, cap, "%c%02d:%02d:%02d", sg < 0 ? '-' : '+', h, m, s);
    else snprintf(buf, cap, "%c%02d:%02d", sg < 0 ? '-' : '+', h, m);
}
static Obj *t_make_tz(VM *vm, const char *id) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "TimeZone"); obj_set(o, "__t", v_str("tz"));
    obj_set(o, "id", v_str(id && *id ? id : "UTC"));
    obj_set(o, "offsetNanoseconds", v_num(t_tz_offset_ns_of_id(id)));
    char buf[32]; t_tz_offset_fmt(t_tz_offset_ns_of_id(id), buf, sizeof(buf)); obj_set(o, "offset", v_str(buf));
    return o;
}
static Obj *t_make_cal(VM *vm, const char *id) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "Calendar"); obj_set(o, "__t", v_str("cal"));
    obj_set(o, "id", v_str((id && *id) ? id : "iso8601"));
    return o;
}
static Obj *t_make_zdt_off(VM *vm, double ms, const char *tz, double offns) {
    Obj *o = obj_new(OBJ_OBJECT); t_set_proto(o, "ZonedDateTime"); obj_set(o, "__t", v_str("zdt"));
    char obuf[32]; t_tz_offset_fmt(offns, obuf, sizeof(obuf));
    double locms = ms + offns / 1000000.0;
    obj_set(o, "epochMilliseconds", v_num(ms)); obj_set(o, "epochMicroseconds", v_num(ms * 1000.0)); obj_set(o, "epochSeconds", v_num(ms / 1000.0)); obj_set(o, "epochNanoseconds", v_num(ms * 1000000.0));
    obj_set(o, "timeZoneId", v_str(tz && *tz ? tz : "UTC")); obj_set(o, "calendarId", v_str("iso8601"));
    obj_set(o, "offset", v_str(obuf)); obj_set(o, "offsetNanoseconds", v_num(offns)); obj_set(o, "hoursInDay", v_num(24));
    long long days = (long long)floor(locms / 86400000.0); double rem = locms - (double)days * 86400000.0; if (rem < 0) { rem += 86400000.0; days--; }
    int y, m, d; t_civil_from_days(days, &y, &m, &d); double tv[6]; t_time_from_ms(rem, tv);
    obj_set(o, "year", v_num(y)); obj_set(o, "month", v_num(m)); obj_set(o, "day", v_num(d)); obj_set(o, "hour", v_num(tv[0])); obj_set(o, "minute", v_num(tv[1])); obj_set(o, "second", v_num(tv[2])); obj_set(o, "millisecond", v_num(tv[3])); obj_set(o, "microsecond", v_num(0)); obj_set(o, "nanosecond", v_num(0)); t_fill_date_fields(o, y, m, d);
    return o;
}

static double t_pdt_ms(int y, int m, int d, double *tv);
static Obj *t_parse_zdt(VM *vm, Value v) {
    if (v.t == V_STR) {
        char *cs = value_to_cstring(vm, v);
        char tz[64] = "UTC"; char *br = strchr(cs, '[');
        if (br) { char *e = strchr(br, ']'); if (e) { size_t n = (size_t)(e - br - 1); if (n >= sizeof(tz)) n = sizeof(tz) - 1; memcpy(tz, br + 1, n); tz[n] = 0; } *br = 0; }
        double offns = t_tz_offset_ns_of_id(tz);
        char *p = cs; if (p[0] == '+' || p[0] == '-') p++;
        char *op = NULL; for (char *q = p; *q; q++) { if ((*q == '+' || *q == '-') && q - cs > 8) { op = q; break; } }
        int hasz = 0; size_t len = strlen(cs);
        if (!op && len > 0 && (cs[len-1] == 'Z' || cs[len-1] == 'z')) { hasz = 1; cs[len-1] = 0; }
        if (op) { offns = t_tz_offset_ns_of_id(op); *op = 0; }
        (void)hasz;
        int y = 1970, m = 1, d = 1; double tv[6] = {0,0,0,0,0,0};
        t_parse_date_str(cs, &y, &m, &d); t_parse_time_str(cs, tv);
        double ms = t_pdt_ms(y, m, d, tv) - offns / 1000000.0;
        Obj *r = t_make_zdt_off(vm, ms, tz, offns);
        free(cs); return r;
    }
    if (v.t == V_OBJ) {
        int y = (int)value_to_number(get_property(vm, v, "year")), m = (int)value_to_number(get_property(vm, v, "month")), d = (int)value_to_number(get_property(vm, v, "day"));
        double tv[6] = {0,0,0,0,0,0}; const char *tn[6] = {"hour","minute","second","millisecond","microsecond","nanosecond"};
        for (int i = 0; i < 6; i++) { Value x = get_property(vm, v, tn[i]); if (x.t != V_UNDEF) tv[i] = value_to_number(x); }
        char *tz = NULL; Value tzv = get_property(vm, v, "timeZone"); if (tzv.t == V_UNDEF) tzv = get_property(vm, v, "timeZoneId");
        if (tzv.t == V_STR) tz = value_to_cstring(vm, tzv); else if (tzv.t == V_OBJ) { Value idv = get_property(vm, tzv, "id"); if (idv.t == V_STR) tz = value_to_cstring(vm, idv); }
        if (!tz) tz = xstrdup("UTC");
        double offns = t_tz_offset_ns_of_id(tz);
        Value ov = get_property(vm, v, "offset"); if (ov.t == V_STR) { char *os = value_to_cstring(vm, ov); offns = t_tz_offset_ns_of_id(os); free(os); }
        if (vm_stopped(vm)) { free(tz); return t_make_zdt_off(vm, 0, "UTC", 0); }
        Obj *r = t_make_zdt_off(vm, t_pdt_ms(y, m, d, tv) - offns / 1000000.0, tz, offns); free(tz); return r;
    }
    return t_make_zdt_off(vm, 0, "UTC", 0);
}

static int t_ym_months(Obj *o) { return (int)t_prop_num(o, "year") * 12 + ((int)t_prop_num(o, "month") - 1); }
static double t_pdt_ms(int y, int m, int d, double *tv) { return (double)t_days_from_civil(y, (unsigned)m, (unsigned)d) * 86400000.0 + t_time_ms(tv); }
static void t_add_pdate_fields(Obj *o, double years, double months, double days) {
    int y = (int)t_prop_num(o, "year");
    int m = (int)t_prop_num(o, "month");
    int d = (int)t_prop_num(o, "day");
    long long totalm = (long long)y * 12 + (m - 1) + (long long)floor(months + years * 12.0);
    int ny = (int)floor((double)totalm / 12.0), nm = (int)(totalm - (long long)ny * 12) + 1;
    int nd = d; int dim = t_days_in_month(ny, nm); if (nd > dim) nd = dim;
    long long dd = t_days_from_civil(ny, (unsigned)nm, (unsigned)nd) + (long long)floor(days);
    t_civil_from_days(dd, &ny, &nm, &nd);
    obj_set(o, "year", v_num(ny)); obj_set(o, "month", v_num(nm)); obj_set(o, "day", v_num(nd));
}
static Obj *t_add_obj(VM *vm, Value self, Value dur, int sign, int kind) {
    double f[10]; t_get_dur(vm, dur, f); for (int i = 0; i < 10; i++) f[i] *= sign;
    Value sv = self; 
    if (kind == 1) { /* instant */
        double ms = value_to_number(get_property(vm, sv, "epochMilliseconds")) + t_dur_ms(vm, dur) * sign; return t_make_instant(vm, ms);
    }
    if (kind == 2 || kind == 4 || kind == 5) {
        int y = (int)value_to_number(get_property(vm, sv, "year")), m = (int)value_to_number(get_property(vm, sv, "month")), d = (int)value_to_number(get_property(vm, sv, "day"));
        double tv[6] = { value_to_number(get_property(vm,sv,"hour")), value_to_number(get_property(vm,sv,"minute")), value_to_number(get_property(vm,sv,"second")), value_to_number(get_property(vm,sv,"millisecond")), 0, 0 };
        if (kind == 2) { for (int i=0;i<6;i++) tv[i]=0; }
        if (kind == 5) { double ms = value_to_number(get_property(vm, sv, "epochMilliseconds")) + t_dur_ms(vm, dur) * sign; char *tz = value_to_cstring(vm, get_property(vm, sv, "timeZoneId")); double off = value_to_number(get_property(vm, sv, "offsetNanoseconds")); Obj *r = t_make_zdt_off(vm, ms, tz, off); free(tz); return r; }
        Obj *pd = t_make_pdate(y, m, d); t_add_pdate_fields(pd, f[0], f[1], f[2]*7.0 + f[3]);
        y = (int)value_to_number(get_property(vm, v_obj(pd), "year")); m = (int)value_to_number(get_property(vm, v_obj(pd), "month")); d = (int)value_to_number(get_property(vm, v_obj(pd), "day"));
        if (kind == 2) return t_make_pdate(y, m, d);
        double tms = t_time_ms(tv) + f[4]*3600000.0 + f[5]*60000.0 + f[6]*1000.0 + f[7] + f[8]/1000.0 + f[9]/1e6;
        double dayq = floor(tms / 86400000.0);
        long long days = t_days_from_civil(y, (unsigned)m, (unsigned)d) + (long long)dayq; tms -= dayq * 86400000.0; if (tms < 0) tms = 0; if (tms >= 86400000.0) tms = 0;
        t_civil_from_days(days, &y, &m, &d); t_time_from_ms(tms, tv);
        return t_make_pdt(y, m, d, tv);
    }
    if (kind == 3) { /* time */
        double tv[6] = { value_to_number(get_property(vm,sv,"hour")), value_to_number(get_property(vm,sv,"minute")), value_to_number(get_property(vm,sv,"second")), value_to_number(get_property(vm,sv,"millisecond")), value_to_number(get_property(vm,sv,"microsecond")), value_to_number(get_property(vm,sv,"nanosecond")) };
        double tms = t_time_ms(tv) + f[4]*3600000.0 + f[5]*60000.0 + f[6]*1000.0 + f[7] + f[8]/1000.0 + f[9]/1e6;
        t_time_from_ms(tms, tv); return t_make_ptime(tv);
    }
    return t_make_pdate(1970, 1, 1);
}
static Value t_coerce_t(VM *vm, Value v, int kind) {
    if (v.t != V_STR) return v;
    if (kind == 1) { char *cs = value_to_cstring(vm, v); double ms = 0; parse_iso_date(cs, &ms); free(cs); return v_obj(t_make_instant(vm, ms)); }
    if (kind == 2) return v_obj(t_parse_date(vm, v));
    if (kind == 3) return v_obj(t_parse_time(vm, v));
    if (kind == 4) return v_obj(t_parse_pdt(vm, v));
    if (kind == 5) return v_obj(t_parse_zdt(vm, v));
    return v;
}
static Value t_diff_obj(VM *vm, Value a, Value b, int kind, int negate) {
    a = t_coerce_t(vm, a, kind); b = t_coerce_t(vm, b, kind);
    double diffms = 0;
    if (kind == 1) diffms = value_to_number(get_property(vm, a, "epochMilliseconds")) - value_to_number(get_property(vm, b, "epochMilliseconds"));
    else if (kind == 4) { double tva[6]={value_to_number(get_property(vm,a,"hour")),value_to_number(get_property(vm,a,"minute")),value_to_number(get_property(vm,a,"second")),value_to_number(get_property(vm,a,"millisecond")),0,0}; double tvb[6]={value_to_number(get_property(vm,b,"hour")),value_to_number(get_property(vm,b,"minute")),value_to_number(get_property(vm,b,"second")),value_to_number(get_property(vm,b,"millisecond")),0,0}; int ya=(int)value_to_number(get_property(vm,a,"year")),ma=(int)value_to_number(get_property(vm,a,"month")),da=(int)value_to_number(get_property(vm,a,"day")); int yb=(int)value_to_number(get_property(vm,b,"year")),mb=(int)value_to_number(get_property(vm,b,"month")),db=(int)value_to_number(get_property(vm,b,"day")); diffms = t_pdt_ms(ya,ma,da,tva) - t_pdt_ms(yb,mb,db,tvb); }
    else if (kind == 3) { double tva[6]={value_to_number(get_property(vm,a,"hour")),value_to_number(get_property(vm,a,"minute")),value_to_number(get_property(vm,a,"second")),value_to_number(get_property(vm,a,"millisecond")),0,0}; double tvb[6]={value_to_number(get_property(vm,b,"hour")),value_to_number(get_property(vm,b,"minute")),value_to_number(get_property(vm,b,"second")),value_to_number(get_property(vm,b,"millisecond")),0,0}; diffms = t_time_ms(tva) - t_time_ms(tvb); }
    else if (kind == 2) { int ya=(int)value_to_number(get_property(vm,a,"year")),ma=(int)value_to_number(get_property(vm,a,"month")),da=(int)value_to_number(get_property(vm,a,"day")); int yb=(int)value_to_number(get_property(vm,b,"year")),mb=(int)value_to_number(get_property(vm,b,"month")),db=(int)value_to_number(get_property(vm,b,"day")); diffms = (double)(t_days_from_civil(ya,(unsigned)ma,(unsigned)da)-t_days_from_civil(yb,(unsigned)mb,(unsigned)db))*86400000.0; }
    else if (kind == 5) diffms = value_to_number(get_property(vm, a, "epochMilliseconds")) - value_to_number(get_property(vm, b, "epochMilliseconds"));
    if (negate) diffms = -diffms;
    double f[10] = {0}; int neg = diffms < 0; double ad = fabs(diffms);
    /* decompose into days/time for instant/time/pdt; pdate into days only */
    if (kind == 2) f[3] = neg ? -floor(ad/86400000.0 + 0.5) : floor(ad/86400000.0 + 0.5);
    else { double days = floor(ad / 86400000.0); if (neg) days = -days; double rem = ad - fabs(days)*86400000.0; f[3] = days; f[4] = floor(rem/3600000.0); rem -= f[4]*3600000.0; f[5] = floor(rem/60000.0); rem -= f[5]*60000.0; f[6] = floor(rem/1000.0); rem -= f[6]*1000.0; f[7] = floor(rem); if (neg) { f[4] = -f[4]; f[5] = -f[5]; f[6] = -f[6]; f[7] = -f[7]; } }
    return v_obj(t_make_dur(f));
}
static Value t_diff_pdate_units(VM *vm, Value a, Value b, int negate, int largest) {
    a = t_coerce_t(vm, a, 2); b = t_coerce_t(vm, b, 2);
    if (vm_stopped(vm)) return v_undef();
    int ya = (int)value_to_number(get_property(vm, a, "year")), ma = (int)value_to_number(get_property(vm, a, "month")), da = (int)value_to_number(get_property(vm, a, "day"));
    int yb = (int)value_to_number(get_property(vm, b, "year")), mb = (int)value_to_number(get_property(vm, b, "month")), db = (int)value_to_number(get_property(vm, b, "day"));
    long long ja = t_days_from_civil(ya, (unsigned)ma, (unsigned)da), jb = t_days_from_civil(yb, (unsigned)mb, (unsigned)db);
    long long diff = jb - ja;
    if (!negate) diff = -diff;
    int sign = diff < 0 ? -1 : 1;
    if (diff < 0) { int ty=ya; ya=yb; yb=ty; ty=ma; ma=mb; mb=ty; ty=da; da=db; db=ty; }
    if (t_days_from_civil(ya,(unsigned)ma,(unsigned)da) > t_days_from_civil(yb,(unsigned)mb,(unsigned)db)) { /* after swap ensure start <= end */ }
    double f[10] = {0};
    if (largest <= 1) {
        long long start = t_days_from_civil(ya,(unsigned)ma,(unsigned)da), end = t_days_from_civil(yb,(unsigned)mb,(unsigned)db);
        if (start > end) { int ty=ya; ya=yb; yb=ty; ty=ma; ma=mb; mb=ty; ty=da; da=db; db=ty; start = t_days_from_civil(ya,(unsigned)ma,(unsigned)da); end = t_days_from_civil(yb,(unsigned)mb,(unsigned)db); }
        long long totalm = (long long)(yb - ya) * 12 + (mb - ma);
        if (t_days_from_civil(yb,(unsigned)mb,(unsigned)db) < start) totalm--;
        /* adjust so add(start,totalm) <= end */
        for (int guard = 0; guard < 4; guard++) {
            long long tm = totalm;
            int ny = (int)floor((double)((long long)ya * 12 + (ma - 1) + tm) / 12.0);
            int nm = (int)(((long long)ya * 12 + (ma - 1) + tm) - (long long)ny * 12) + 1;
            int nd = da; int dim = t_days_in_month(ny, nm); if (nd > dim) nd = dim;
            long long mid = t_days_from_civil(ny, (unsigned)nm, (unsigned)nd);
            if (mid > end) { totalm--; continue; }
            if (mid + 1 <= end) { /* see if adding one more month still <= end */
                int ny2 = (int)floor((double)((long long)ya * 12 + (ma - 1) + totalm + 1) / 12.0);
                int nm2 = (int)(((long long)ya * 12 + (ma - 1) + totalm + 1) - (long long)ny2 * 12) + 1;
                int nd2 = da; int dim2 = t_days_in_month(ny2, nm2); if (nd2 > dim2) nd2 = dim2;
                long long mid2 = t_days_from_civil(ny2, (unsigned)nm2, (unsigned)nd2);
                if (mid2 <= end) { totalm++; continue; }
            }
            f[3] = (double)(end - mid);
            break;
        }
        if (largest == 0) { f[0] = floor(totalm / 12.0); f[1] = totalm - (long long)f[0] * 12; }
        else { f[1] = (double)totalm; }
    } else if (largest == 2) {
        long long d = llabs(diff); f[2] = floor(d / 7.0); f[3] = (double)(d % 7);
    } else {
        f[3] = (double)llabs(diff);
    }
    if (sign < 0) for (int i = 0; i < 10; i++) f[i] = -f[i];
    return v_obj(t_make_dur(f));
}

/* ---------------- Temporal difference options / with-methods helpers (w236) ---------------- */
static const double t_unit_ms[10] = {
    365.0*86400000.0, 30.0*86400000.0, 7.0*86400000.0, 86400000.0,
    3600000.0, 60000.0, 1000.0, 1.0, 0.001, 0.000001
};
static void t_add_months_ymd(int y, int m, int d, int months, int *oy, int *om, int *od) {
    long long total = (long long)y * 12 + (m - 1) + months;
    long long ny = total / 12; int rem = (int)(total - ny * 12); if (rem < 0) { rem += 12; ny--; }
    *oy = (int)ny; *om = rem + 1; *od = d;
    int dim = t_days_in_month(*oy, *om); if (*od > dim) *od = dim; if (*od < 1) *od = 1;
}
static int t_parse_diff_opts(VM *vm, Value opts, int def_largest, int min_rank, int max_rank, int date_group, int *largest, int *smallest, double *inc, int *mode) {
    *largest = -1; *smallest = -1; *inc = 1; *mode = 0;
    if (opts.t != V_UNDEF && opts.t != V_NULL && opts.t != V_OBJ && opts.t != V_STR) { vm_throw_named(vm, "TypeError", "options must be an object"); return 0; }
    if (!t_parse_round_opts(vm, opts, smallest, largest, inc, mode, 0)) return 0;
    if (vm_stopped(vm)) return 0;
    int explicit_largest = *largest >= 0;
    if (*largest < 0) *largest = def_largest;
    if (*smallest < 0) *smallest = date_group ? 3 : 9;
    if (!explicit_largest && *largest > *smallest) *largest = *smallest;
    if (*largest < min_rank || *largest > max_rank) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
    if (*smallest < min_rank || *smallest > max_rank) { vm_throw_named(vm, "RangeError", "Invalid unit"); return 0; }
    if (*smallest < *largest) { vm_throw_named(vm, "RangeError", "smallestUnit was larger than largestUnit"); return 0; }
    if (!t_round_inc_valid(vm, *smallest, *inc, 0)) return 0;
    return 1;
}
/* Decompose signed ms difference from rank largest..smallest with rounding at smallest. */
static void t_decomp_ms_into(double diff_ms, int largest, int smallest, double inc, int mode, double *f) {
    for (int i = 0; i < 10; i++) f[i] = 0;
    if (diff_ms == 0) return;
    double quantum = inc * t_unit_ms[smallest];
    double r = t_round_inc(diff_ms, quantum, mode);
    if (r == 0) return;
    int sign = r < 0 ? -1 : 1; double rem = fabs(r);
    for (int k = largest; k <= smallest; k++) {
        double u = t_unit_ms[k];
        if (k == smallest) { f[k] = sign * (rem / u); rem = 0; }
        else { double q = floor(rem / u + 1e-9); f[k] = sign * q; rem -= q * u; if (rem < 0) rem = 0; }
    }
    if (smallest < 9) { /* clear below-smallest always; nothing */ }
}
static double t_temporal_obj_ms(VM *vm, Value v, int kind) {
    if (kind == 4) {
        int y = (int)value_to_number(get_property(vm, v, "year")), m = (int)value_to_number(get_property(vm, v, "month")), d = (int)value_to_number(get_property(vm, v, "day"));
        double tv[6] = { value_to_number(get_property(vm, v, "hour")), value_to_number(get_property(vm, v, "minute")), value_to_number(get_property(vm, v, "second")), value_to_number(get_property(vm, v, "millisecond")), value_to_number(get_property(vm, v, "microsecond")), value_to_number(get_property(vm, v, "nanosecond")) };
        return t_pdt_ms(y, m, d, tv);
    }
    return value_to_number(get_property(vm, v, "epochMilliseconds"));
}
static Value t_diff_pdate_opt(VM *vm, Value a, Value b, int negate, Value opts) {
    int largest, smallest, mode; double inc;
    if (!t_parse_diff_opts(vm, opts, 3, 0, 3, 1, &largest, &smallest, &inc, &mode)) return v_undef();
    a = t_coerce_t(vm, a, 2); b = t_coerce_t(vm, b, 2);
    if (vm_stopped(vm)) return v_undef();
    int ya = (int)value_to_number(get_property(vm, a, "year")), ma = (int)value_to_number(get_property(vm, a, "month")), da = (int)value_to_number(get_property(vm, a, "day"));
    int yb = (int)value_to_number(get_property(vm, b, "year")), mb = (int)value_to_number(get_property(vm, b, "month")), db = (int)value_to_number(get_property(vm, b, "day"));
    long long ja = t_days_from_civil(ya, (unsigned)ma, (unsigned)da), jb = t_days_from_civil(yb, (unsigned)mb, (unsigned)db);
    long long target = ja - jb; if (negate) target = -target;
    int sign = target < 0 ? -1 : 1;
    int sy = ya, sm = ma, sd = da, ey = yb, em = mb, ed = db;
    if (target >= 0) { if (negate) { sy=ya; sm=ma; sd=da; ey=yb; em=mb; ed=db; } else { sy=yb; sm=mb; sd=db; ey=ya; em=ma; ed=da; } }
    else { if (negate) { sy=yb; sm=mb; sd=db; ey=ya; em=ma; ed=da; } else { sy=ya; sm=ma; sd=da; ey=yb; em=mb; ed=db; } }
    long long D = t_days_from_civil(ey, (unsigned)em, (unsigned)ed) - t_days_from_civil(sy, (unsigned)sm, (unsigned)sd);
    if (D < 0) D = 0;
    double f[10] = {0};
    if (largest == 3) {
        double rd = t_round_inc((double)D, inc, mode);
        f[3] = rd;
        if (smallest == 2) { /* impossible: smallest >= largest */ f[2] = floor(rd / 7.0); f[3] = rd - f[2] * 7.0; }
    } else if (largest == 2) {
        if (smallest == 3) { double rd = t_round_inc((double)D, inc, mode); f[2] = floor(rd / 7.0 + 1e-9); f[3] = rd - f[2] * 7.0; }
        else { double rw = t_round_inc((double)D / 7.0, inc, mode); f[2] = rw; }
    } else {
        int M = (ey - sy) * 12 + (em - sm);
        if (ed < sd) M--;
        if (M < 0) M = 0;
        int ay, am, ad; t_add_months_ymd(sy, sm, sd, M, &ay, &am, &ad);
        long long drem = t_days_from_civil(ey, (unsigned)em, (unsigned)ed) - t_days_from_civil(ay, (unsigned)am, (unsigned)ad);
        if (drem < 0) drem = 0;
        if (smallest == 3) {
            double rd = t_round_inc((double)drem, inc, mode);
            if (largest == 0) { f[0] = floor(M / 12.0); f[1] = M - (long long)f[0] * 12; } else f[1] = M;
            f[3] = rd;
        } else if (smallest == 2) {
            double Dd = (double)D;
            double rw = t_round_inc(Dd / 7.0, inc, mode);
            f[2] = rw;
        } else if (smallest == 1) {
            int dim = t_days_in_month(ay, am); if (dim < 1) dim = 30;
            double months_f = (double)M + (double)drem / (double)dim;
            double rm = t_round_inc(months_f, inc, mode);
            if (largest == 0) { double yy = floor(rm / 12.0); f[0] = yy; f[1] = rm - yy * 12.0; } else f[1] = rm;
        } else {
            int dim = t_days_in_month(ay, am); if (dim < 1) dim = 30;
            double years_f = ((double)M + (double)drem / (double)dim) / 12.0;
            f[0] = t_round_inc(years_f, inc, mode);
        }
    }
    if (sign < 0) for (int i = 0; i < 10; i++) f[i] = -f[i];
    return v_obj(t_make_dur(f));
}
static Value t_diff_ptime_opt(VM *vm, Value a, Value b, int negate, Value opts) {
    int largest, smallest, mode; double inc;
    if (!t_parse_diff_opts(vm, opts, 4, 4, 9, 0, &largest, &smallest, &inc, &mode)) return v_undef();
    a = t_coerce_t(vm, a, 3); b = t_coerce_t(vm, b, 3);
    if (vm_stopped(vm)) return v_undef();
    const char *tn[6] = {"hour","minute","second","millisecond","microsecond","nanosecond"};
    double tva[6], tvb[6];
    for (int i = 0; i < 6; i++) { tva[i] = value_to_number(get_property(vm, a, tn[i])); tvb[i] = value_to_number(get_property(vm, b, tn[i])); }
    double diff = t_time_ms(tva) - t_time_ms(tvb); if (negate) diff = -diff;
    double f[10]; t_decomp_ms_into(diff, largest, smallest, inc, mode, f);
    return v_obj(t_make_dur(f));
}
static Value t_diff_instant_opt(VM *vm, Value a, Value b, int negate, Value opts) {
    int largest, smallest, mode; double inc;
    if (!t_parse_diff_opts(vm, opts, 6, 4, 9, 0, &largest, &smallest, &inc, &mode)) return v_undef();
    a = t_coerce_t(vm, a, 1); b = t_coerce_t(vm, b, 1);
    if (vm_stopped(vm)) return v_undef();
    double diff = value_to_number(get_property(vm, a, "epochMilliseconds")) - value_to_number(get_property(vm, b, "epochMilliseconds"));
    if (negate) diff = -diff;
    double f[10]; t_decomp_ms_into(diff, largest, smallest, inc, mode, f);
    return v_obj(t_make_dur(f));
}
static Value t_diff_pdt_opt(VM *vm, Value a, Value b, int negate, Value opts, int kind) {
    int largest, smallest, mode; double inc;
    if (!t_parse_diff_opts(vm, opts, kind == 5 ? 4 : 3, 0, 9, 0, &largest, &smallest, &inc, &mode)) return v_undef();
    a = t_coerce_t(vm, a, kind); b = t_coerce_t(vm, b, kind);
    if (vm_stopped(vm)) return v_undef();
    double msa = t_temporal_obj_ms(vm, a, kind), msb = t_temporal_obj_ms(vm, b, kind);
    double target = msa - msb; if (negate) target = -target;
    double f[10] = {0};
    if (largest >= 2) {
        t_decomp_ms_into(target, largest, smallest, inc, mode, f);
        return v_obj(t_make_dur(f));
    }
    int sign = target < 0 ? -1 : 1;
    Value sv, ev;
    if (target >= 0) { if (negate) { sv = a; ev = b; } else { sv = b; ev = a; } }
    else { if (negate) { sv = b; ev = a; } else { sv = a; ev = b; } }
    int sy = (int)value_to_number(get_property(vm, sv, "year")), sm = (int)value_to_number(get_property(vm, sv, "month")), sd = (int)value_to_number(get_property(vm, sv, "day"));
    int ey = (int)value_to_number(get_property(vm, ev, "year")), em = (int)value_to_number(get_property(vm, ev, "month")), ed = (int)value_to_number(get_property(vm, ev, "day"));
    const char *tn[6] = {"hour","minute","second","millisecond","microsecond","nanosecond"};
    double tva[6], tvb[6];
    for (int i = 0; i < 6; i++) { tva[i] = value_to_number(get_property(vm, sv, tn[i])); tvb[i] = value_to_number(get_property(vm, ev, tn[i])); }
    double time_start = t_time_ms(tva), time_end = t_time_ms(tvb);
    double time_diff = time_end - time_start;
    if (time_diff < 0) {
        time_diff += 86400000.0;
        long long edays = t_days_from_civil(ey, (unsigned)em, (unsigned)ed) - 1;
        t_civil_from_days(edays, &ey, &em, &ed);
    }
    int M = (ey - sy) * 12 + (em - sm);
    if (ed < sd) M--;
    if (M < 0) M = 0;
    int ay, am, ad; t_add_months_ymd(sy, sm, sd, M, &ay, &am, &ad);
    long long drem = t_days_from_civil(ey, (unsigned)em, (unsigned)ed) - t_days_from_civil(ay, (unsigned)am, (unsigned)ad);
    if (drem < 0) drem = 0;
    double rem_ms = (double)drem * 86400000.0 + time_diff;
    if (smallest >= 3) {
        double rr = t_round_inc(rem_ms, inc * t_unit_ms[smallest], mode);
        if (largest == 0) { f[0] = floor(M / 12.0); f[1] = M - (long long)f[0] * 12; } else f[1] = M;
        if (rr != 0) {
            double rem = rr; int sg = rem < 0 ? -1 : 1; rem = fabs(rem);
            for (int k = 3; k <= smallest; k++) {
                double u = t_unit_ms[k];
                if (k == smallest) { f[k] = sg * (rem / u); rem = 0; }
                else { double q = floor(rem / u + 1e-9); f[k] = sg * q; rem -= q * u; if (rem < 0) rem = 0; }
            }
        }
    } else if (smallest == 2) {
        double total_days = (double)(t_days_from_civil(ey, (unsigned)em, (unsigned)ed) - t_days_from_civil(sy, (unsigned)sm, (unsigned)sd)) + time_diff / 86400000.0;
        /* use full epoch span including adjusted date/time */
        double span_ms = (t_pdt_ms(ey, em, ed, tvb) - t_pdt_ms(sy, sm, sd, tva));
        if (span_ms < 0) span_ms += 0;
        total_days = fabs(span_ms) / 86400000.0;
        f[2] = t_round_inc(total_days / 7.0, inc, mode);
    } else if (smallest == 1) {
        int dim = t_days_in_month(ay, am); if (dim < 1) dim = 30;
        double months_f = (double)M + rem_ms / ((double)dim * 86400000.0);
        double rm = t_round_inc(months_f, inc, mode);
        if (largest == 0) { double yy = floor(rm / 12.0); f[0] = yy; f[1] = rm - yy * 12.0; } else f[1] = rm;
    } else {
        /* smallest year: whole years fraction using year length after whole years */
        int Y = ey - sy; if (ed < sd) Y--; if (Y < 0) Y = 0;
        int yy2, mm2, dd2; t_add_months_ymd(sy, sm, sd, Y * 12, &yy2, &mm2, &dd2);
        long long anchor_days = t_days_from_civil(yy2, (unsigned)mm2, (unsigned)dd2);
        long long end_days = t_days_from_civil(ey, (unsigned)em, (unsigned)ed);
        long long rem_days = end_days - anchor_days; if (rem_days < 0) rem_days = 0;
        double rem2 = (double)rem_days * 86400000.0 + time_diff;
        int y3, m3, d3; t_add_months_ymd(yy2, mm2, dd2, 12, &y3, &m3, &d3);
        long long len_days = t_days_from_civil(y3, (unsigned)m3, (unsigned)d3) - anchor_days; if (len_days < 1) len_days = 365;
        double years_f = (double)Y + rem2 / ((double)len_days * 86400000.0);
        f[0] = t_round_inc(years_f, inc, mode);
    }
    if (sign < 0) for (int i = 0; i < 10; i++) f[i] = -f[i];
    return v_obj(t_make_dur(f));
}
static int t_rel_anchor(VM *vm, Value rel, int *y, int *m, int *d, double *tv) {
    *y = 1970; *m = 1; *d = 1; for (int i = 0; i < 6; i++) tv[i] = 0;
    if (rel.t == V_STR) {
        char *cs = value_to_cstring(vm, rel);
        char *z = strchr(cs, 'Z');
        if (z && !strchr(z, '[')) { free(cs); return 0; }
        t_parse_date_str(cs, y, m, d); t_parse_time_str(cs, tv); free(cs); return 1;
    }
    if (rel.t == V_OBJ) {
        Value yv = get_property(vm, rel, "year"); if (yv.t != V_UNDEF) *y = (int)value_to_number(yv);
        Value mv = get_property(vm, rel, "month"); if (mv.t != V_UNDEF) *m = (int)value_to_number(mv);
        else { Value mcv = get_property(vm, rel, "monthCode"); if (mcv.t == V_STR && mcv.u.s && mcv.u.s[0] == 'M') *m = atoi(mcv.u.s + 1); }
        Value dv = get_property(vm, rel, "day"); if (dv.t != V_UNDEF) *d = (int)value_to_number(dv);
        const char *tn[6] = {"hour","minute","second","millisecond","microsecond","nanosecond"};
        for (int i = 0; i < 6; i++) { Value x = get_property(vm, rel, tn[i]); if (x.t != V_UNDEF) tv[i] = value_to_number(x); }
        if (*m < 1) *m = 1; if (*d < 1) *d = 1;
        int dim = t_days_in_month(*y, *m); if (*d > dim) *d = dim;
        return 1;
    }
    return 0;
}
static Value t_dur_total_fn(VM *vm, Value self, Value optsv) {
    Value uv = v_undef(), rel = v_undef();
    if (optsv.t == V_STR) uv = optsv;
    else if (optsv.t == V_OBJ) { uv = get_property(vm, optsv, "unit"); rel = get_property(vm, optsv, "relativeTo"); }
    if (uv.t != V_STR) { vm_throw_named(vm, "RangeError", "Invalid unit"); return v_undef(); }
    char *us = value_to_cstring(vm, uv); int unit = t_unit_rank_str(us); free(us);
    if (unit < 0) { vm_throw_named(vm, "RangeError", "Invalid unit"); return v_undef(); }
    double f[10]; const char *names[10] = {"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
    for (int i = 0; i < 10; i++) f[i] = value_to_number(get_property(vm, self, names[i]));
    if (unit <= 1) {
        if (rel.t == V_UNDEF || rel.t == V_NULL) { vm_throw_named(vm, "RangeError", "relativeTo is required"); return v_undef(); }
        int ay, am, ad; double tv[6]; if (!t_rel_anchor(vm, rel, &ay, &am, &ad, tv)) { vm_throw_named(vm, "RangeError", "Invalid relativeTo"); return v_undef(); }
        Obj *anchor = t_make_pdt(ay, am, ad, tv);
        Obj *end = t_add_obj(vm, v_obj(anchor), self, 1, 4);
        double ams = t_pdt_ms(ay, am, ad, tv);
        double ems = t_temporal_obj_ms(vm, v_obj(end), 4);
        double diff = ems - ams;
        if (diff == 0) return v_num(0);
        int sign = diff < 0 ? -1 : 1;
        Value sv = v_obj(anchor), ev = v_obj(end);
        if (diff < 0) { Value t = sv; sv = ev; ev = t; }
        int sy = (int)value_to_number(get_property(vm, sv, "year")), sm = (int)value_to_number(get_property(vm, sv, "month")), sd = (int)value_to_number(get_property(vm, sv, "day"));
        int ey = (int)value_to_number(get_property(vm, ev, "year")), em = (int)value_to_number(get_property(vm, ev, "month")), ed = (int)value_to_number(get_property(vm, ev, "day"));
        const char *tn[6] = {"hour","minute","second","millisecond","microsecond","nanosecond"};
        double tva[6], tvb[6]; for (int i = 0; i < 6; i++) { tva[i] = value_to_number(get_property(vm, sv, tn[i])); tvb[i] = value_to_number(get_property(vm, ev, tn[i])); }
        double stime = t_time_ms(tva), etime = t_time_ms(tvb);
        double tdiff = etime - stime;
        if (tdiff < 0) { tdiff += 86400000.0; long long edays = t_days_from_civil(ey, (unsigned)em, (unsigned)ed) - 1; t_civil_from_days(edays, &ey, &em, &ed); }
        if (unit == 1) {
            int M = (ey - sy) * 12 + (em - sm); if (ed < sd) M--;
            if (M < 0) M = 0;
            int yy, mm, dd; t_add_months_ymd(sy, sm, sd, M, &yy, &mm, &dd);
            long long drem = t_days_from_civil(ey, (unsigned)em, (unsigned)ed) - t_days_from_civil(yy, (unsigned)mm, (unsigned)dd);
            if (drem < 0) drem = 0;
            int dim = t_days_in_month(yy, mm); if (dim < 1) dim = 30;
            double months_f = (double)M + ((double)drem * 86400000.0 + tdiff) / ((double)dim * 86400000.0);
            return v_num(sign * months_f);
        }
        int Y = ey - sy; if (ed < sd) Y--; if (Y < 0) Y = 0;
        int yy, mm, dd; t_add_months_ymd(sy, sm, sd, Y * 12, &yy, &mm, &dd);
        long long anchor_days = t_days_from_civil(yy, (unsigned)mm, (unsigned)dd);
        long long end_days = t_days_from_civil(ey, (unsigned)em, (unsigned)ed);
        long long drem = end_days - anchor_days; if (drem < 0) drem = 0;
        int y2, m2, d2; t_add_months_ymd(yy, mm, dd, 12, &y2, &m2, &d2);
        long long len_days = t_days_from_civil(y2, (unsigned)m2, (unsigned)d2) - anchor_days; if (len_days < 1) len_days = 365;
        double years_f = (double)Y + ((double)drem * 86400000.0 + tdiff) / ((double)len_days * 86400000.0);
        return v_num(sign * years_f);
    }
    if ((f[0] != 0 || f[1] != 0 || f[2] != 0 || (unit == 2 && f[3] != 0)) && (rel.t == V_UNDEF || rel.t == V_NULL)) { vm_throw_named(vm, "RangeError", "relativeTo is required"); return v_undef(); }
    double total_ns = t_dur_total_ns(vm, self, rel);
    return v_num(total_ns / t_unit_ns[unit]);
}

static Value t_obj_str(VM *vm, Value self, int kind) {
    if (self.t != V_OBJ) return v_str("");
    char buf[128];
    if (kind == 1) { double ms = value_to_number(get_property(vm,self,"epochMilliseconds")); time_t tt=(time_t)floor(ms/1000.0); int milli=(int)(ms-floor(ms/1000.0)*1000.0); if (milli<0) milli+=1000; struct tm tm; gmtime_r(&tt,&tm); snprintf(buf,sizeof(buf),"%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",tm.tm_year+1900,tm.tm_mon+1,tm.tm_mday,tm.tm_hour,tm.tm_min,tm.tm_sec,milli); return v_str(buf); }
    if (kind == 2) { snprintf(buf,sizeof(buf),"%04d-%02d-%02d",(int)value_to_number(get_property(vm,self,"year")),(int)value_to_number(get_property(vm,self,"month")),(int)value_to_number(get_property(vm,self,"day"))); return v_str(buf); }
    if (kind == 3) { int h=(int)value_to_number(get_property(vm,self,"hour")),m=(int)value_to_number(get_property(vm,self,"minute")),s=(int)value_to_number(get_property(vm,self,"second")); int ms=(int)value_to_number(get_property(vm,self,"millisecond")); if (ms) snprintf(buf,sizeof(buf),"%02d:%02d:%02d.%03d",h,m,s,ms); else snprintf(buf,sizeof(buf),"%02d:%02d:%02d",h,m,s); return v_str(buf); }
    if (kind == 4) { int y=(int)value_to_number(get_property(vm,self,"year")),m=(int)value_to_number(get_property(vm,self,"month")),d=(int)value_to_number(get_property(vm,self,"day")),h=(int)value_to_number(get_property(vm,self,"hour")),mi=(int)value_to_number(get_property(vm,self,"minute")),s=(int)value_to_number(get_property(vm,self,"second")),ms=(int)value_to_number(get_property(vm,self,"millisecond")); if (ms) snprintf(buf,sizeof(buf),"%04d-%02d-%02dT%02d:%02d:%02d.%03d",y,m,d,h,mi,s,ms); else snprintf(buf,sizeof(buf),"%04d-%02d-%02dT%02d:%02d:%02d",y,m,d,h,mi,s); return v_str(buf); }
    if (kind == 5) { int y=(int)value_to_number(get_property(vm,self,"year")),mo=(int)value_to_number(get_property(vm,self,"month")),d=(int)value_to_number(get_property(vm,self,"day")),h=(int)value_to_number(get_property(vm,self,"hour")),mi=(int)value_to_number(get_property(vm,self,"minute")),se=(int)value_to_number(get_property(vm,self,"second")),msv=(int)value_to_number(get_property(vm,self,"millisecond")); char *tz = value_to_cstring(vm, get_property(vm,self,"timeZoneId")); char *off = value_to_cstring(vm, get_property(vm,self,"offset")); if (msv) snprintf(buf,sizeof(buf),"%04d-%02d-%02dT%02d:%02d:%02d.%03d%s[%s]",y,mo,d,h,mi,se,msv,off,tz); else snprintf(buf,sizeof(buf),"%04d-%02d-%02dT%02d:%02d:%02d%s[%s]",y,mo,d,h,mi,se,off,tz); free(tz); free(off); return v_str(buf); }
    if (kind == 6) { double f[10]; const char *names[10]={"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"}; for(int i=0;i<10;i++) f[i]=value_to_number(get_property(vm,self,names[i])); int neg=0; for(int i=0;i<10;i++) if(f[i]<0){neg=1;break;} Buf b; buf_init(&b); if(neg) buf_putc(&b,'-'); buf_putc(&b,'P'); if(f[0]){char t[32];snprintf(t,sizeof(t),"%gY",fabs(f[0]));buf_append(&b,t);} if(f[1]){char t[32];snprintf(t,sizeof(t),"%gM",fabs(f[1]));buf_append(&b,t);} if(f[2]){char t[32];snprintf(t,sizeof(t),"%gW",fabs(f[2]));buf_append(&b,t);} if(f[3]){char t[32];snprintf(t,sizeof(t),"%gD",fabs(f[3]));buf_append(&b,t);} if(f[4]||f[5]||f[6]||f[7]||f[8]||f[9]){ buf_putc(&b,'T'); if(f[4]){char t[32];snprintf(t,sizeof(t),"%gH",fabs(f[4]));buf_append(&b,t);} if(f[5]){char t[32];snprintf(t,sizeof(t),"%gM",fabs(f[5]));buf_append(&b,t);} double secs=fabs(f[6])+fabs(f[7])/1000.0+fabs(f[8])/1e6+fabs(f[9])/1e9; if(secs!=0){char t[48];snprintf(t,sizeof(t),"%gS",secs);buf_append(&b,t);} } if(f[0]==0&&f[1]==0&&f[2]==0&&f[3]==0&&f[4]==0&&f[5]==0&&f[6]==0&&f[7]==0&&f[8]==0&&f[9]==0){ buf_init(&b); buf_append(&b, "PT0S"); return v_str_take(buf_take(&b)); } return v_str_take(buf_take(&b)); }
    return v_str("");
}

static void dom_norm_rec(VM *vm, Value n) {
    if (n.t != V_OBJ) return;
    Value ch = get_property(vm, n, "childNodes"); if (ch.t != V_OBJ || ch.u.o->type != OBJ_ARRAY) return;
    Obj *arr = ch.u.o; int i = 0;
    while (i < arr->len) {
        Value c = arr->items[i];
        if (c.t == V_OBJ) { Value nt = get_property(vm, c, "nodeType"); if (nt.t == V_NUM && value_to_number(nt) == 3) {
            char *d = value_to_cstring(vm, get_property(vm, c, "data")); size_t dl = strlen(d);
            if (dl == 0) { free(d); obj_set(c.u.o, "parentNode", v_null()); for (int j = i; j + 1 < arr->len; j++) arr->items[j] = arr->items[j + 1]; arr->len--; continue; }
            if (i + 1 < arr->len) { Value nx = arr->items[i + 1]; Value nnt = get_property(vm, nx, "nodeType"); if (nx.t == V_OBJ && nnt.t == V_NUM && value_to_number(nnt) == 3) {
                char *nd = value_to_cstring(vm, get_property(vm, nx, "data")); char *merged = malloc(dl + strlen(nd) + 1); memcpy(merged, d, dl); strcpy(merged + dl, nd); obj_set(c.u.o, "data", v_str(merged)); obj_set(c.u.o, "textContent", v_str(merged)); free(merged); free(nd); obj_set(nx.u.o, "parentNode", v_null()); for (int j = i + 1; j + 1 < arr->len; j++) arr->items[j] = arr->items[j + 1]; arr->len--; free(d); continue;
            } }
            free(d); i++; continue;
        } dom_norm_rec(vm, c); }
        i++;
    }
}
static Value opfs_dir_new(VM *vm, const char *path);
static Value opfs_file_new(VM *vm, const char *path) {
    Obj *h = obj_new(OBJ_OBJECT); const char *nm = strrchr(path, '/'); nm = nm ? nm + 1 : path; obj_set(h, "kind", v_str("file")); obj_set(h, "name", v_str(nm)); obj_set(h, "__path", v_str(path));
    def_native(h, "getFile", B_OPFS_GETFILEOBJ); def_native(h, "createWritable", B_OPFS_CREATEWRITABLE); def_native(h, "isSameEntry", B_OPFS_QUERY); def_native(h, "queryPermission", B_OPFS_QUERY); def_native(h, "requestPermission", B_OPFS_QUERY); def_native(h, "remove", B_OPFS_REMOVE); return v_obj(h);
}
static Value opfs_dir_new(VM *vm, const char *path) {
    Obj *h = obj_new(OBJ_OBJECT); const char *nm = strrchr(path, '/'); nm = nm ? nm + 1 : path; obj_set(h, "kind", v_str("directory")); obj_set(h, "name", v_str(nm)); obj_set(h, "__path", v_str(path));
    def_native(h, "getDirectoryHandle", B_OPFS_DIR_GET); def_native(h, "getFileHandle", B_OPFS_FILE_GET); def_native(h, "removeEntry", B_OPFS_REMOVE); def_native(h, "isSameEntry", B_OPFS_QUERY); def_native(h, "queryPermission", B_OPFS_QUERY); def_native(h, "requestPermission", B_OPFS_QUERY); return v_obj(h);
}
static Value opfs_file_object(VM *vm, const char *path) {
    Value map = env_get(vm->global, "__opfs_files"); Value data = map.t == V_OBJ ? get_property(vm, map, path) : v_undef(); const char *ds = data.t == V_STR ? data.u.s : ""; const char *nm = strrchr(path, '/'); nm = nm ? nm + 1 : path; Value fv = blob_new_from_bytes(vm, (const unsigned char *)ds, strlen(ds), ""); Obj *b = fv.u.o; b->is_file = 1; b->proto = vm->file_proto ? vm->file_proto : b->proto; b->blob_name = xstrdup(nm); struct timespec tw; clock_gettime(CLOCK_REALTIME, &tw); b->blob_last_modified = (double)tw.tv_sec * 1000.0 + tw.tv_nsec / 1000000.0; return fv;
}
static Value matrix_new_vals(VM *vm, double a, double b, double c, double d, double e, double f) {
    Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "a", v_num(a)); obj_set(o, "b", v_num(b)); obj_set(o, "c", v_num(c)); obj_set(o, "d", v_num(d)); obj_set(o, "e", v_num(e)); obj_set(o, "f", v_num(f));
    obj_set(o, "m11", v_num(a)); obj_set(o, "m12", v_num(b)); obj_set(o, "m21", v_num(c)); obj_set(o, "m22", v_num(d)); obj_set(o, "m41", v_num(e)); obj_set(o, "m42", v_num(f)); obj_set(o, "m13", v_num(0)); obj_set(o, "m14", v_num(0)); obj_set(o, "m23", v_num(0)); obj_set(o, "m24", v_num(0)); obj_set(o, "m31", v_num(0)); obj_set(o, "m32", v_num(0)); obj_set(o, "m33", v_num(1)); obj_set(o, "m34", v_num(0)); obj_set(o, "m43", v_num(0)); obj_set(o, "m44", v_num(1));
    obj_set(o, "is2D", v_bool(1)); obj_set(o, "isIdentity", v_bool(a == 1 && b == 0 && c == 0 && d == 1 && e == 0 && f == 0));
    def_native(o, "multiply", B_MATRIX_MULTIPLY); def_native(o, "inverse", B_MATRIX_INVERT); def_native(o, "invertSelf", B_MATRIX_INVERTSELF); def_native(o, "invert", B_MATRIX_INVERT); def_native(o, "translate", B_MATRIX_TRANSLATE); def_native(o, "translateSelf", B_MATRIX_TRANSLATESELF); def_native(o, "scale", B_MATRIX_SCALE); def_native(o, "scaleSelf", B_MATRIX_SCALESELF); def_native(o, "rotate", B_MATRIX_ROTATE); def_native(o, "rotateSelf", B_MATRIX_ROTATESELF); def_native(o, "multiplySelf", B_MATRIX_MULTIPLY); def_native(o, "rotateAxisAngleSelf", B_MATRIX_ROTATESELF); def_native(o, "skewXSelf", B_MATRIX_ROTATESELF); def_native(o, "skewYSelf", B_MATRIX_ROTATESELF); def_native(o, "rotateAxisAngle", B_MATRIX_ROTATE); def_native(o, "skewX", B_MATRIX_ROTATE); def_native(o, "skewY", B_MATRIX_ROTATE); def_native(o, "transformPoint", B_MATRIX_TRANSFORMPOINT); def_native(o, "toString", B_MATRIX_TOSTRING); def_native(o, "toFloat32Array", B_MATRIX_TOARR); def_native(o, "toFloat64Array", B_MATRIX_TOARR); def_native(o, "toJSON", B_MATRIX_TOJSON);
    return v_obj(o);
}
static double matrix_get(VM *vm, Value v, const char *k) { if (v.t != V_OBJ) return 0; return value_to_number(get_property(vm, v, k)); }
static void matrix_set_self(Value dst, double a, double b, double c, double d, double e, double f) {
    if (dst.t != V_OBJ) return; obj_set(dst.u.o, "a", v_num(a)); obj_set(dst.u.o, "b", v_num(b)); obj_set(dst.u.o, "c", v_num(c)); obj_set(dst.u.o, "d", v_num(d)); obj_set(dst.u.o, "e", v_num(e)); obj_set(dst.u.o, "f", v_num(f));
    obj_set(dst.u.o, "m11", v_num(a)); obj_set(dst.u.o, "m12", v_num(b)); obj_set(dst.u.o, "m21", v_num(c)); obj_set(dst.u.o, "m22", v_num(d)); obj_set(dst.u.o, "m41", v_num(e)); obj_set(dst.u.o, "m42", v_num(f)); obj_set(dst.u.o, "is2D", v_bool(1)); obj_set(dst.u.o, "isIdentity", v_bool(a == 1 && b == 0 && c == 0 && d == 1 && e == 0 && f == 0));
}

#include "webapi_eventsource.inc.c"
