/* c-JSC Node compatibility: real diagnostics_channel module (Channel with
 * subscribers/stores/publish, cached channel(), module subscribe helpers,
 * TracingChannel traceSync/tracePromise/traceCallback with ALS integration).
 * Pure C99/libc. Native mode 16300-16399. */
static void mdce_meta(Obj *o, const char *name, int len) {
    if (!o) return;
    int hl = 0, hn = 0;
    for (Prop *p = o->props; p; p = p->next) {
        if (!strcmp(p->key, "length")) { p->val = v_num(len); p->enumerable = 0; p->writable = 0; p->configurable = 1; p->accessor = 0; hl = 1; }
        else if (!strcmp(p->key, "name")) { p->val = v_str(name); p->enumerable = 0; p->writable = 0; p->configurable = 1; p->accessor = 0; hn = 1; }
    }
    if (!hl) obj_define_data(o, "length", v_num(len), 0, 0, 1);
    if (!hn) obj_define_data(o, "name", v_str(name), 0, 0, 1);
    free(o->name); o->name = xstrdup(name);
}
static Value mdce_fn(VM *vm, const char *name, double mode, int len, Value data) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) {
        fv.u.o->helper_items = modx_holder(vm, mode, data);
        mdce_meta(fv.u.o, name, len);
    }
    return fv;
}
static void mdce_def_method(VM *vm, Obj *o, const char *name, double mode, int len) {
    obj_set(o, name, mdce_fn(vm, name, mode, len, v_undef()));
    Prop *p = obj_find_prop(o, name); if (p) { p->enumerable = 0; p->writable = 1; p->configurable = 1; }
}
static void mdce_def_getter(VM *vm, Obj *o, const char *prop, const char *fname, double mode) {
    char gn[64]; snprintf(gn, sizeof(gn), "get %s", fname);
    Value g = mdce_fn(vm, gn, mode, 0, v_undef());
    obj_define_accessor(o, prop, g, v_undef());
    Prop *p = obj_find_prop(o, prop); if (p) { p->enumerable = 0; p->configurable = 1; }
}
static Value mdce_gget(VM *vm, const char *key) { return env_get(vm->global, key); }
static void mdce_gset(VM *vm, const char *key, Value v) {
    Obj *g = vm->global_object;
    if (!g) return;
    for (Prop *p = g->props; p; p = p->next) if (!strcmp(p->key, key)) { p->val = v; return; }
    obj_define_data(g, key, v, 1, 0, 1);
}
static int mdce_is_symbol(Value v) { return v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_SYMBOL; }
static int mdce_is_name(Value v) { return v.t == V_STR || mdce_is_symbol(v); }
static void mdce_type_desc(Value v, char *out, size_t n) {
    if (v.t == V_UNDEF) { snprintf(out, n, "undefined"); return; }
    if (v.t == V_NULL) { snprintf(out, n, "null"); return; }
    if (v.t == V_BOOL) { snprintf(out, n, "type boolean (%s)", v.u.b ? "true" : "false"); return; }
    if (v.t == V_NUM) {
        char buf[64]; double d = v.u.n;
        if (isnan(d)) snprintf(buf, sizeof(buf), "NaN");
        else if (isinf(d)) snprintf(buf, sizeof(buf), d < 0 ? "-Infinity" : "Infinity");
        else if (d == (double)(long long)d) snprintf(buf, sizeof(buf), "%lld", (long long)d);
        else snprintf(buf, sizeof(buf), "%.17g", d);
        snprintf(out, n, "type number (%s)", buf); return;
    }
    if (v.t == V_STR) { snprintf(out, n, "type string ('%s')", v.u.s ? v.u.s : ""); return; }
    if (mdce_is_symbol(v)) { snprintf(out, n, "type symbol (%s)", v.u.o->name ? v.u.o->name : "Symbol()"); return; }
    if (v.t == V_OBJ && v.u.o) {
        if (v.u.o->type == OBJ_FUNC || v.u.o->type == OBJ_NATIVE) { snprintf(out, n, "function"); return; }
        if (v.u.o->type == OBJ_ARRAY) { snprintf(out, n, "an instance of Array"); return; }
        snprintf(out, n, "an instance of Object"); return;
    }
    snprintf(out, n, "type unknown");
}
static void mdce_throw_invalid(VM *vm, const char *argname, const char *expected, Value v) {
    char desc[160], msg[512];
    mdce_type_desc(v, desc, sizeof(desc));
    if (v.t == V_UNDEF) snprintf(msg, sizeof(msg), "The \"%s\" argument must be %s. Received undefined", argname, expected);
    else snprintf(msg, sizeof(msg), "The \"%s\" argument must be %s. Received %s", argname, expected, desc);
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
}
static void mdce_arg_channel(VM *vm, Value v) {
    if (!mdce_is_name(v)) mdce_throw_invalid(vm, "channel", "one of type string or symbol", v);
}
static void mdce_arg_fn(VM *vm, const char *argname, Value v) {
    if (!value_is_callable_value(v)) mdce_throw_invalid(vm, argname, "of type function", v);
}
static Obj *mdce_cache(VM *vm) {
    Value cv = mdce_gget(vm, "\001mdce_cache");
    if (cv.t == V_OBJ && cv.u.o && cv.u.o->type == OBJ_ARRAY) return cv.u.o;
    Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
    mdce_gset(vm, "\001mdce_cache", v_obj(a));
    return a;
}
static Obj *mdce_ch_proto(VM *vm) {
    Value pv = mdce_gget(vm, "\001mdce_ch_proto");
    return (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
}
static Obj *mdce_tc_proto(VM *vm) {
    Value pv = mdce_gget(vm, "\001mdce_tc_proto");
    return (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
}
static int mdce_is_channel(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Value m = obj_get(v.u.o, "\001mdce_ch"); return m.t == V_BOOL && m.u.b;
}
static int mdce_is_tc(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Value m = obj_get(v.u.o, "\001mdce_tc"); return m.t == V_BOOL && m.u.b;
}
static Value mdce_channel_new(VM *vm, Value name) {
    Obj *ch = obj_new(OBJ_OBJECT);
    Obj *p = mdce_ch_proto(vm); ch->proto = p ? p : vm->object_proto;
    obj_set(ch, "_subscribers", v_undef());
    obj_set(ch, "_stores", v_undef());
    obj_set(ch, "name", name);
    obj_define_data(ch, "\001mdce_ch", v_bool(1), 1, 0, 1);
    Value cv = v_obj(ch);
    Obj *cache = mdce_cache(vm);
    int replaced = 0;
    for (int i = 0; i < cache->len; i++) {
        Value chv = cache->items[i];
        if (chv.t == V_OBJ && chv.u.o) {
            Value nm = obj_get(chv.u.o, "name");
            if (strict_eq(nm, name)) { cache->items[i] = cv; replaced = 1; break; }
        }
    }
    if (!replaced) array_push_raw(cache, cv);
    return cv;
}
static Value mdce_channel_get(VM *vm, Value name) {
    Obj *cache = mdce_cache(vm);
    for (int i = 0; i < cache->len; i++) {
        Value chv = cache->items[i];
        if (chv.t == V_OBJ && chv.u.o) {
            Value nm = obj_get(chv.u.o, "name");
            if (strict_eq(nm, name)) return chv;
        }
    }
    return mdce_channel_new(vm, name);
}
static void mdce_ch_publish(VM *vm, Value thisv, Value msg) {
    if (!mdce_is_channel(thisv)) return;
    Value sv = obj_get(thisv.u.o, "_subscribers");
    if (sv.t != V_OBJ || !sv.u.o || sv.u.o->type != OBJ_ARRAY || sv.u.o->len <= 0) return;
    Obj *subs = sv.u.o;
    int n = subs->len;
    Value *copy = (Value *)xmalloc(sizeof(Value) * (size_t)(n > 0 ? n : 1));
    for (int i = 0; i < n; i++) copy[i] = subs->items[i];
    Value namev = obj_get(thisv.u.o, "name");
    for (int i = 0; i < n; i++) {
        if (!value_is_callable_value(copy[i])) continue;
        Value a[2] = { msg, namev };
        call_value(vm, copy[i], thisv, 2, a);
        if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (vm->failed) break;
    }
    free(copy);
}
static Obj *mdce_als_array(VM *vm, Obj *store) {
    if (!store) return NULL;
    Value av = obj_get(store, "\001als");
    if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) return av.u.o;
    Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
    obj_define_data(store, "\001als", v_obj(a), 1, 0, 1);
    return a;
}
static Value mdce_channel_subscribe(VM *vm, Value thisv, int argc, Value *argv) {
    if (!mdce_is_channel(thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Value sub = argc > 0 ? argv[0] : v_undef();
    mdce_arg_fn(vm, "subscription", sub);
    if (vm_stopped(vm)) return v_undef();
    Value sv = obj_get(thisv.u.o, "_subscribers");
    Obj *subs = NULL;
    if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY) subs = sv.u.o;
    if (!subs) {
        subs = obj_new(OBJ_ARRAY); if (vm->array_proto) subs->proto = vm->array_proto;
        obj_set(thisv.u.o, "_subscribers", v_obj(subs));
    }
    array_push_raw(subs, sub);
    return v_undef();
}
static Value mdce_channel_unsubscribe(VM *vm, Value thisv, int argc, Value *argv) {
    if (!mdce_is_channel(thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Value sub = argc > 0 ? argv[0] : v_undef();
    mdce_arg_fn(vm, "subscription", sub);
    if (vm_stopped(vm)) return v_undef();
    Value sv = obj_get(thisv.u.o, "_subscribers");
    if (sv.t != V_OBJ || !sv.u.o || sv.u.o->type != OBJ_ARRAY) return v_bool(0);
    Obj *subs = sv.u.o;
    for (int i = 0; i < subs->len; i++) {
        if (strict_eq(subs->items[i], sub)) {
            for (int j = i + 1; j < subs->len; j++) subs->items[j - 1] = subs->items[j];
            subs->len--;
            if (subs->len == 0) obj_set(thisv.u.o, "_subscribers", v_undef());
            return v_bool(1);
        }
    }
    return v_bool(0);
}
static void mdce_channel_bind_store(VM *vm, Value thisv, int argc, Value *argv) {
    if (!mdce_is_channel(thisv)) return;
    Value store = argc > 0 ? argv[0] : v_undef();
    if (store.t != V_OBJ || !store.u.o) return;
    if (argc > 1 && argv[1].t != V_UNDEF && !value_is_callable_value(argv[1])) return;
    Value transform = (argc > 1) ? argv[1] : v_undef();
    Value sv = obj_get(thisv.u.o, "_stores");
    Obj *arr = NULL;
    if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY) arr = sv.u.o;
    if (!arr) {
        arr = obj_new(OBJ_ARRAY); if (vm->array_proto) arr->proto = vm->array_proto;
        obj_set(thisv.u.o, "_stores", v_obj(arr));
    }
    for (int i = 0; i < arr->len; i++) {
        Value e = arr->items[i];
        if (e.t == V_OBJ && e.u.o && e.u.o->type == OBJ_ARRAY && e.u.o->len >= 1 && strict_eq(e.u.o->items[0], store)) {
            if (e.u.o->len < 2) array_push_raw(e.u.o, transform);
            else e.u.o->items[1] = transform;
            return;
        }
    }
    Obj *e = obj_new(OBJ_ARRAY); if (vm->array_proto) e->proto = vm->array_proto;
    array_push_raw(e, store); array_push_raw(e, transform);
    array_push_raw(arr, v_obj(e));
}
static Value mdce_channel_unbind_store(VM *vm, Value thisv, int argc, Value *argv) {
    if (!mdce_is_channel(thisv)) return v_bool(0);
    Value store = argc > 0 ? argv[0] : v_undef();
    Value sv = obj_get(thisv.u.o, "_stores");
    if (sv.t != V_OBJ || !sv.u.o || sv.u.o->type != OBJ_ARRAY) return v_bool(0);
    Obj *arr = sv.u.o;
    for (int i = 0; i < arr->len; i++) {
        Value e = arr->items[i];
        if (e.t == V_OBJ && e.u.o && e.u.o->type == OBJ_ARRAY && e.u.o->len >= 1 && strict_eq(e.u.o->items[0], store)) {
            for (int j = i + 1; j < arr->len; j++) arr->items[j - 1] = arr->items[j];
            arr->len--;
            if (arr->len == 0) obj_set(thisv.u.o, "_stores", v_undef());
            return v_bool(1);
        }
    }
    return v_bool(0);
}
static Value mdce_channel_run_stores(VM *vm, Value thisv, int argc, Value *argv) {
    if (!mdce_is_channel(thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Value ctx = argc > 0 ? argv[0] : v_undef();
    Value fn = argc > 1 ? argv[1] : v_undef();
    if (!value_is_callable_value(fn)) { vm_throw_type(vm, "Function.prototype.apply was called on a non-function"); return v_undef(); }
    Value thisArg = argc > 2 ? argv[2] : v_undef();
    int restc = argc > 3 ? argc - 3 : 0;
    Value *restv = argc > 3 ? argv + 3 : NULL;
    Value sv = obj_get(thisv.u.o, "_stores");
    Obj *arr = (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY) ? sv.u.o : NULL;
    Obj **pushed = NULL; int np = 0;
    if (arr && arr->len > 0) {
        pushed = (Obj **)xmalloc(sizeof(Obj *) * (size_t)arr->len);
        int nbind = arr->len;
        for (int i = 0; i < nbind; i++) {
            Value e = arr->items[i];
            if (e.t != V_OBJ || !e.u.o || e.u.o->type != OBJ_ARRAY || e.u.o->len < 1) continue;
            Value storev = e.u.o->items[0];
            if (storev.t != V_OBJ || !storev.u.o) continue;
            Value val = ctx;
            if (e.u.o->len >= 2 && value_is_callable_value(e.u.o->items[1])) {
                Value a[1] = { ctx };
                val = call_value(vm, e.u.o->items[1], v_undef(), 1, a);
                if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            }
            Obj *als = mdce_als_array(vm, storev.u.o);
            if (!als) continue;
            array_push_raw(als, val);
            pushed[np++] = als;
        }
    }
    Value res = v_undef();
    if (!vm->throwing) res = call_value(vm, fn, thisArg, restc, restv);
    for (int i = np - 1; i >= 0; i--) if (pushed[i]->len > 0) pushed[i]->len--;
    if (pushed) free(pushed);
    return res;
}
static int mdce_ctx_primitive(Value c) {
    if (c.t == V_UNDEF) return 0;
    if (c.t == V_OBJ && c.u.o && c.u.o->type != OBJ_SYMBOL) return 0;
    return 1;
}
static void mdce_throw_ctx_err(VM *vm, Value c) {
    char d[128], msg[256];
    if (c.t == V_NUM) {
        double x = c.u.n; char nb[64];
        if (x == (double)(long long)x) snprintf(nb, sizeof(nb), "%lld", (long long)x); else snprintf(nb, sizeof(nb), "%.17g", x);
        snprintf(d, sizeof(d), "number '%s'", nb);
    } else if (c.t == V_STR) snprintf(d, sizeof(d), "string '%s'", c.u.s ? c.u.s : "");
    else if (c.t == V_BOOL) snprintf(d, sizeof(d), "boolean '%s'", c.u.b ? "true" : "false");
    else if (c.t == V_NULL) snprintf(d, sizeof(d), "null");
    else snprintf(d, sizeof(d), "%s", mdce_is_symbol(c) ? "symbol" : "undefined");
    snprintf(msg, sizeof(msg), "Cannot create property 'error' on %s", d);
    vm_throw_type(vm, msg);
}
static Value mdce_ctx_obj(VM *vm, int argc, Value *argv, int idx) {
    Value c = argc > idx ? argv[idx] : v_undef();
    if (c.t == V_OBJ && c.u.o && c.u.o->type != OBJ_SYMBOL) return c;
    Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
    return v_obj(o);
}
static Value mdce_tc_ch(Value tcv, const char *key) {
    if (tcv.t != V_OBJ || !tcv.u.o) return v_undef();
    return obj_get(tcv.u.o, key);
}
static void mdce_tc_pub(VM *vm, Value tcv, const char *key, Value msg) {
    Value ch = mdce_tc_ch(tcv, key);
    if (ch.t == V_OBJ && ch.u.o && mdce_is_channel(ch)) mdce_ch_publish(vm, ch, msg);
}
static Value mdce_trace_sync(VM *vm, Value tcv, int argc, Value *argv) {
    Value fn = argc > 0 ? argv[0] : v_undef();
    if (!value_is_callable_value(fn)) { mdce_arg_fn(vm, "fn", fn); return v_undef(); }
    Value rawctx = argc > 1 ? argv[1] : v_undef();
    Value thisArg = argc > 2 ? argv[2] : v_undef();
    int restc = argc > 3 ? argc - 3 : 0;
    Value *restv = argc > 3 ? argv + 3 : NULL;
    if (mdce_ctx_primitive(rawctx)) {
        mdce_tc_pub(vm, tcv, "start", rawctx);
        (void)call_value(vm, fn, thisArg, restc, restv);
        if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
        mdce_tc_pub(vm, tcv, "end", rawctx);
        mdce_throw_ctx_err(vm, rawctx);
        return v_undef();
    }
    Value ctx = mdce_ctx_obj(vm, argc, argv, 1);
    mdce_tc_pub(vm, tcv, "start", ctx);
    Value res = call_value(vm, fn, thisArg, restc, restv);
    if (vm->throwing) {
        Value err = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
        obj_set(ctx.u.o, "error", err);
        mdce_tc_pub(vm, tcv, "error", ctx);
        mdce_tc_pub(vm, tcv, "end", ctx);
        vm->throwing = 1; vm->thrown = err;
        return v_undef();
    }
    obj_set(ctx.u.o, "result", res);
    mdce_tc_pub(vm, tcv, "end", ctx);
    return res;
}
static Value mdce_promise_cb(VM *vm, Value thisv, int argc, Value *argv, int reject) {
    (void)thisv;
    Obj *fn = vm->active_native;
    Value datav = modx_fn_data(vm, fn);
    if (datav.t != V_OBJ || !datav.u.o) return v_undef();
    Obj *d = datav.u.o;
    Value tcv = obj_get(d, "\001tc");
    Value ctx = obj_get(d, "\001ctx");
    Value val = argc > 0 ? argv[0] : v_undef();
    if (reject) {
        if (ctx.t == V_OBJ && ctx.u.o) obj_set(ctx.u.o, "error", val);
        mdce_tc_pub(vm, tcv, "error", ctx);
        mdce_tc_pub(vm, tcv, "asyncStart", ctx);
        mdce_tc_pub(vm, tcv, "asyncEnd", ctx);
        vm->throwing = 1; vm->thrown = val;
        return v_undef();
    }
    if (ctx.t == V_OBJ && ctx.u.o) obj_set(ctx.u.o, "result", val);
    mdce_tc_pub(vm, tcv, "asyncStart", ctx);
    mdce_tc_pub(vm, tcv, "asyncEnd", ctx);
    return val;
}
static Value mdce_trace_promise(VM *vm, Value tcv, int argc, Value *argv) {
    Value fn = argc > 0 ? argv[0] : v_undef();
    if (!value_is_callable_value(fn)) { mdce_arg_fn(vm, "fn", fn); return v_undef(); }
    Value rawctx = argc > 1 ? argv[1] : v_undef();
    Value thisArg = argc > 2 ? argv[2] : v_undef();
    int restc = argc > 3 ? argc - 3 : 0;
    Value *restv = argc > 3 ? argv + 3 : NULL;
    if (mdce_ctx_primitive(rawctx)) {
        mdce_tc_pub(vm, tcv, "start", rawctx);
        (void)call_value(vm, fn, thisArg, restc, restv);
        if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
        mdce_tc_pub(vm, tcv, "end", rawctx);
        mdce_throw_ctx_err(vm, rawctx);
        return v_undef();
    }
    Value ctx = mdce_ctx_obj(vm, argc, argv, 1);
    mdce_tc_pub(vm, tcv, "start", ctx);
    Value res = call_value(vm, fn, thisArg, restc, restv);
    if (vm->throwing) {
        Value err = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
        obj_set(ctx.u.o, "error", err);
        mdce_tc_pub(vm, tcv, "error", ctx);
        mdce_tc_pub(vm, tcv, "end", ctx);
        vm->throwing = 1; vm->thrown = err;
        return v_undef();
    }
    mdce_tc_pub(vm, tcv, "end", ctx);
    Obj *p = NULL;
    if (res.t == V_OBJ && res.u.o && res.u.o->type == OBJ_PROMISE) p = res.u.o;
    else {
        p = promise_new(vm); promise_settle(vm, p, 1, res);
    }
    Obj *d = obj_new(OBJ_OBJECT);
    obj_set(d, "\001tc", tcv); obj_set(d, "\001ctx", ctx);
    Value onF = mdce_fn(vm, "", 16340, 1, v_obj(d));
    Value onR = mdce_fn(vm, "", 16341, 1, v_obj(d));
    Obj *out = promise_attach(vm, p, onF, onR);
    return v_obj(out);
}
static Value mdce_trace_cb_invoke(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    Obj *fn = vm->active_native;
    Value datav = modx_fn_data(vm, fn);
    if (datav.t != V_OBJ || !datav.u.o) return v_undef();
    Obj *d = datav.u.o;
    Value tcv = obj_get(d, "\001tc");
    Value ctx = obj_get(d, "\001ctx");
    Value cb = obj_get(d, "\001cb");
    int is_err = argc > 0 && argv[0].t != V_NULL && argv[0].t != V_UNDEF;
    if (is_err) {
        if (ctx.t == V_OBJ && ctx.u.o) obj_set(ctx.u.o, "error", argv[0]);
        mdce_tc_pub(vm, tcv, "error", ctx);
        mdce_tc_pub(vm, tcv, "asyncStart", ctx);
        if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), argc, argv);
        mdce_tc_pub(vm, tcv, "asyncEnd", ctx);
        return v_undef();
    }
    Value rv = argc > 1 ? argv[1] : v_undef();
    if (ctx.t == V_OBJ && ctx.u.o) obj_set(ctx.u.o, "result", rv);
    mdce_tc_pub(vm, tcv, "asyncStart", ctx);
    if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), argc, argv);
    mdce_tc_pub(vm, tcv, "asyncEnd", ctx);
    return v_undef();
}
static Value mdce_trace_callback(VM *vm, Value tcv, int argc, Value *argv) {
    Value fn = argc > 0 ? argv[0] : v_undef();
    if (!value_is_callable_value(fn)) { mdce_arg_fn(vm, "fn", fn); return v_undef(); }
    double pd = argc > 1 ? value_to_number(argv[1]) : 0;
    if (vm_stopped(vm)) return v_undef();
    int pos = (int)pd;
    if (pos < 0) pos = 0;
    Value thisArg = argc > 3 ? argv[3] : v_undef();
    int restc = argc > 4 ? argc - 4 : 0;
    Value *restv = argc > 4 ? argv + 4 : NULL;
    if (pos < 0 || pos >= restc) {
        char desc[160], msg[512];
        mdce_type_desc(v_undef(), desc, sizeof(desc));
        snprintf(msg, sizeof(msg), "The \"callback\" argument must be of type function. Received %s", restc > pos && restv ? desc : "undefined");
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Value cb = restv[pos];
    if (!value_is_callable_value(cb)) { mdce_arg_fn(vm, "callback", cb); return v_undef(); }
    Value rawctx = argc > 2 ? argv[2] : v_undef();
    if (mdce_ctx_primitive(rawctx)) {
        mdce_tc_pub(vm, tcv, "start", rawctx);
        (void)call_value(vm, fn, thisArg, restc, restv);
        if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
        mdce_tc_pub(vm, tcv, "end", rawctx);
        mdce_throw_ctx_err(vm, rawctx);
        return v_undef();
    }
    Value ctx = mdce_ctx_obj(vm, argc, argv, 2);
    Obj *d = obj_new(OBJ_OBJECT);
    obj_set(d, "\001tc", tcv); obj_set(d, "\001ctx", ctx); obj_set(d, "\001cb", cb);
    Value wrap = mdce_fn(vm, "", 16342, 1, v_obj(d));
    Value *args = (Value *)xmalloc(sizeof(Value) * (size_t)(restc > 0 ? restc : 1));
    for (int i = 0; i < restc; i++) args[i] = restv[i];
    args[pos] = wrap;
    mdce_tc_pub(vm, tcv, "start", ctx);
    Value res = call_value(vm, fn, thisArg, restc, args);
    free(args);
    if (vm->throwing) {
        Value err = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
        obj_set(ctx.u.o, "error", err);
        mdce_tc_pub(vm, tcv, "error", ctx);
        mdce_tc_pub(vm, tcv, "end", ctx);
        vm->throwing = 1; vm->thrown = err;
        return v_undef();
    }
    mdce_tc_pub(vm, tcv, "end", ctx);
    return res;
}
static Value mdce_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode >= 16300 && mode < 16301) { /* channel(name) */
        Value nv = argc > 0 ? argv[0] : v_undef();
        mdce_arg_channel(vm, nv);
        if (vm_stopped(vm)) return v_undef();
        return mdce_channel_get(vm, nv);
    }
    if (mode >= 16302 && mode < 16303) { /* hasSubscribers(name) */
        Value nv = argc > 0 ? argv[0] : v_undef();
        mdce_arg_channel(vm, nv);
        if (vm_stopped(vm)) return v_undef();
        Value ch = mdce_channel_get(vm, nv);
        Value sv = obj_get(ch.u.o, "_subscribers");
        return v_bool(sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY && sv.u.o->len > 0);
    }
    if (mode >= 16303 && mode < 16304) { /* subscribe(name, fn) */
        Value nv = argc > 0 ? argv[0] : v_undef();
        mdce_arg_channel(vm, nv);
        if (vm_stopped(vm)) return v_undef();
        Value sub = argc > 1 ? argv[1] : v_undef();
        mdce_arg_fn(vm, "subscription", sub);
        if (vm_stopped(vm)) return v_undef();
        Value ch = mdce_channel_get(vm, nv);
        Value a[1] = { sub };
        return mdce_channel_subscribe(vm, ch, 1, a);
    }
    if (mode >= 16305 && mode < 16306) { /* unsubscribe(name, fn) */
        Value nv = argc > 0 ? argv[0] : v_undef();
        mdce_arg_channel(vm, nv);
        if (vm_stopped(vm)) return v_bool(0);
        Value sub = argc > 1 ? argv[1] : v_undef();
        Obj *cache = mdce_cache(vm);
        Value chv = v_undef();
        for (int i = 0; i < cache->len; i++) {
            Value cv = cache->items[i];
            if (cv.t == V_OBJ && cv.u.o && strict_eq(obj_get(cv.u.o, "name"), nv)) { chv = cv; break; }
        }
        if (chv.t != V_OBJ || !chv.u.o) return v_bool(0);
        Value sv = obj_get(chv.u.o, "_subscribers");
        if (sv.t != V_OBJ || !sv.u.o || sv.u.o->type != OBJ_ARRAY) return v_bool(0);
        Obj *subs = sv.u.o;
        for (int i = 0; i < subs->len; i++) {
            if (strict_eq(subs->items[i], sub)) {
                for (int j = i + 1; j < subs->len; j++) subs->items[j - 1] = subs->items[j];
                subs->len--;
                if (subs->len == 0) obj_set(chv.u.o, "_subscribers", v_undef());
                return v_bool(1);
            }
        }
        return v_bool(0);
    }
    if (mode >= 16304 && mode < 16305) { /* tracingChannel(nameOrChannels) */
        Value nv = argc > 0 ? argv[0] : v_undef();
        const char *ks[] = {"start","end","asyncStart","asyncEnd","error",NULL};
        if (nv.t == V_OBJ && nv.u.o && nv.u.o->type != OBJ_SYMBOL) {
            if (mdce_is_tc(nv)) return nv;
            Obj *t = obj_new(OBJ_OBJECT);
            Obj *p = mdce_tc_proto(vm); t->proto = p ? p : vm->object_proto;
            for (int i = 0; ks[i]; i++) {
                Value ch = get_property(vm, nv, ks[i]);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ch = v_undef(); }
                obj_define_data(t, ks[i], ch, 0, 0, 0);
            }
            obj_define_data(t, "\001mdce_tc", v_bool(1), 1, 0, 1);
            return v_obj(t);
        }
        if (!mdce_is_name(nv)) {
            char desc[160], msg[512];
            mdce_type_desc(nv, desc, sizeof(desc));
            if (nv.t == V_UNDEF) snprintf(msg, sizeof(msg), "The \"nameOrChannels\" argument must be of type string or an instance of TracingChannel or Object. Received undefined");
            else snprintf(msg, sizeof(msg), "The \"nameOrChannels\" argument must be of type string or an instance of TracingChannel or Object. Received %s", desc);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
        char *base = mdce_is_symbol(nv) ? xstrdup(nv.u.o->name ? nv.u.o->name : "") : xstrdup(nv.u.s ? nv.u.s : "");
        Obj *t = obj_new(OBJ_OBJECT);
        Obj *p = mdce_tc_proto(vm); t->proto = p ? p : vm->object_proto;
        const char *suf[] = {"start","end","asyncStart","asyncEnd","error"};
        for (int i = 0; ks[i]; i++) {
            char nm[512]; snprintf(nm, sizeof(nm), "tracing:%s:%s", base, suf[i]);
            Value ch = mdce_channel_get(vm, v_str(nm));
            obj_define_data(t, ks[i], ch, 0, 0, 0);
        }
        free(base);
        obj_define_data(t, "\001mdce_tc", v_bool(1), 1, 0, 1);
        return v_obj(t);
    }
    if (mode >= 16310 && mode < 16311) { /* Channel ctor */
        if (!vm->native_constructing) {
            vm_throw_type(vm, "Class constructor Channel cannot be invoked without 'new'");
            return v_undef();
        }
        Value nv = argc > 0 ? argv[0] : v_undef();
        return mdce_channel_new(vm, nv);
    }
    if (mode >= 16311 && mode < 16312) { /* TracingChannel ctor (internal) */
        Obj *t = obj_new(OBJ_OBJECT);
        Obj *p = mdce_tc_proto(vm); t->proto = p ? p : vm->object_proto;
        obj_define_data(t, "\001mdce_tc", v_bool(1), 1, 0, 1);
        return v_obj(t);
    }
    if (mode >= 16320 && mode < 16331) { /* Channel prototype methods */
        if (mode >= 16320 && mode < 16321) return mdce_channel_subscribe(vm, thisv, argc, argv);
        if (mode >= 16321 && mode < 16322) {
            if (mdce_is_tc(thisv)) { /* TracingChannel subscribe(object of listeners) */
                Value sub = argc > 0 ? argv[0] : v_undef();
                const char *ks[] = {"start","end","asyncStart","asyncEnd","error",NULL};
                if (sub.t == V_OBJ && sub.u.o && sub.u.o->type != OBJ_SYMBOL) {
                    for (int i = 0; ks[i]; i++) {
                        Value listener = get_property(vm, sub, ks[i]);
                        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); listener = v_undef(); }
                        if (!value_is_callable_value(listener)) continue;
                        Value ch = mdce_tc_ch(thisv, ks[i]);
                        Value a[1] = { listener };
                        if (ch.t == V_OBJ) mdce_channel_subscribe(vm, ch, 1, a);
                    }
                }
                return v_undef();
            }
            return mdce_channel_unsubscribe(vm, thisv, argc, argv);
        }
        if (mode >= 16322 && mode < 16323) {
            if (mdce_is_tc(thisv)) { /* TracingChannel unsubscribe(object) */
                Value sub = argc > 0 ? argv[0] : v_undef();
                const char *ks[] = {"start","end","asyncStart","asyncEnd","error",NULL};
                if (sub.t == V_OBJ && sub.u.o && sub.u.o->type != OBJ_SYMBOL) {
                    for (int i = 0; ks[i]; i++) {
                        Value listener = get_property(vm, sub, ks[i]);
                        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); listener = v_undef(); }
                        if (!value_is_callable_value(listener)) continue;
                        Value ch = mdce_tc_ch(thisv, ks[i]);
                        Value a[1] = { listener };
                        if (ch.t == V_OBJ) mdce_channel_unsubscribe(vm, ch, 1, a);
                    }
                }
                return v_bool(1);
            }
        }
        if (mode >= 16323 && mode < 16324) { /* hasSubscribers getter */
            if (mdce_is_tc(thisv)) {
                const char *ks[] = {"start","end","asyncStart","asyncEnd","error",NULL};
                for (int i = 0; ks[i]; i++) {
                    Value ch = mdce_tc_ch(thisv, ks[i]);
                    if (ch.t == V_OBJ && ch.u.o) {
                        Value sv = obj_get(ch.u.o, "_subscribers");
                        if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY && sv.u.o->len > 0) return v_bool(1);
                    }
                }
                return v_bool(0);
            }
            if (!mdce_is_channel(thisv)) return v_bool(0);
            Value sv = obj_get(thisv.u.o, "_subscribers");
            return v_bool(sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY && sv.u.o->len > 0);
        }
        if (mode >= 16324 && mode < 16325) { mdce_channel_bind_store(vm, thisv, argc, argv); return v_undef(); }
        if (mode >= 16325 && mode < 16326) return mdce_channel_unbind_store(vm, thisv, argc, argv);
        if (mode >= 16326 && mode < 16327) { mdce_ch_publish(vm, thisv, argc > 0 ? argv[0] : v_undef()); return v_undef(); }
        if (mode >= 16327 && mode < 16328) return mdce_channel_run_stores(vm, thisv, argc, argv);
    }
    if (mode >= 16331 && mode < 16334) { /* TracingChannel trace methods */
        if (!mdce_is_tc(thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (mode >= 16331 && mode < 16332) return mdce_trace_sync(vm, thisv, argc, argv);
        if (mode >= 16332 && mode < 16333) return mdce_trace_promise(vm, thisv, argc, argv);
        if (mode >= 16333 && mode < 16334) return mdce_trace_callback(vm, thisv, argc, argv);
    }
    if (mode >= 16340 && mode < 16342) return mdce_promise_cb(vm, thisv, argc, argv, mode >= 16341);
    if (mode >= 16342 && mode < 16343) return mdce_trace_cb_invoke(vm, thisv, argc, argv);
    return v_undef();
}
static Obj *mdce_make_module(VM *vm) {
    Obj *chp = mdce_ch_proto(vm);
    Value chctorv = mdce_gget(vm, "\001mdce_ch_ctor");
    if (!chp || chctorv.t != V_OBJ || !chctorv.u.o) {
        Value ctor = mdce_fn(vm, "Channel", 16310, 1, v_undef());
        chp = obj_new(OBJ_OBJECT); chp->proto = vm->object_proto;
        obj_set(chp, "constructor", ctor);
        mdce_def_method(vm, chp, "subscribe", 16320, 1);
        mdce_def_method(vm, chp, "unsubscribe", 16321, 0);
        mdce_def_method(vm, chp, "bindStore", 16324, 2);
        mdce_def_method(vm, chp, "unbindStore", 16325, 0);
        mdce_def_getter(vm, chp, "hasSubscribers", "hasSubscribers", 16323);
        mdce_def_method(vm, chp, "publish", 16326, 0);
        mdce_def_method(vm, chp, "runStores", 16327, 3);
        obj_set(ctor.u.o, "prototype", v_obj(chp));
        mdce_gset(vm, "\001mdce_ch_proto", v_obj(chp));
        mdce_gset(vm, "\001mdce_ch_ctor", ctor);
        chctorv = ctor;

        Value tctor = mdce_fn(vm, "TracingChannel", 16311, 1, v_undef());
        Obj *tp = obj_new(OBJ_OBJECT); tp->proto = vm->object_proto;
        obj_set(tp, "constructor", tctor);
        mdce_def_getter(vm, tp, "hasSubscribers", "hasSubscribers", 16323);
        mdce_def_method(vm, tp, "subscribe", 16321, 1);
        mdce_def_method(vm, tp, "unsubscribe", 16322, 1);
        mdce_def_method(vm, tp, "traceSync", 16331, 1);
        mdce_def_method(vm, tp, "tracePromise", 16332, 1);
        mdce_def_method(vm, tp, "traceCallback", 16333, 1);
        obj_set(tctor.u.o, "prototype", v_obj(tp));
        mdce_gset(vm, "\001mdce_tc_proto", v_obj(tp));
        mdce_gset(vm, "\001mdce_tc_ctor", tctor);
    }
    Obj *m = obj_new(OBJ_OBJECT); if (vm->object_proto) m->proto = vm->object_proto;
    obj_set(m, "channel", mdce_fn(vm, "channel", 16300, 1, v_undef()));
    obj_set(m, "hasSubscribers", mdce_fn(vm, "hasSubscribers", 16302, 1, v_undef()));
    obj_set(m, "subscribe", mdce_fn(vm, "subscribe", 16303, 2, v_undef()));
    obj_set(m, "tracingChannel", mdce_fn(vm, "tracingChannel", 16304, 1, v_undef()));
    obj_set(m, "unsubscribe", mdce_fn(vm, "unsubscribe", 16305, 2, v_undef()));
    obj_set(m, "Channel", chctorv);
    return m;
}
