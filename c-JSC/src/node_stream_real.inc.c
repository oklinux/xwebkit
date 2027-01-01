/* c-JSC Node compatibility: real stream functional/iterator layer on top of
 * the stream core. Adds Readable.from (iterables + async iterables, lazy
 * async pull), async iterator (next/return/throw + inherited async iterator
 * helper methods), Readable.prototype iterator helpers, PassThrough/Transform
 * prototype methods, real addAbortSignal and stream/promises ordering.
 * Pure C99. Native mode 16700-16799. */
static Value msr_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value msr_static_wrap(VM *vm, int argc, Value *argv);
static Value msr_from_web(VM *vm, int argc, Value *argv);
static Value msr_to_web(VM *vm, int argc, Value *argv);
static Value msr_to_web_start(VM *vm, Obj *h, int argc, Value *argv);
static Value msr_to_web_ctrl(VM *vm, Obj *h, const char *meth, int argc, Value *argv);
static Value msr_writable_from_web(VM *vm, int argc, Value *argv);
static Value msr_writable_to_web(VM *vm, int argc, Value *argv);
static Value msr_write_cb_call(VM *vm, Obj *h, int is_err, int argc, Value *argv);
static void msr_attach_promise_cb(VM *vm, Value raw, Value cb);

static void msr_define_meta(Obj *o, const char *name, int len) {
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
static Value msr_fn(VM *vm, const char *name, double mode, int len) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) {
        fv.u.o->helper_items = modx_holder(vm, mode, v_undef());
        msr_define_meta(fv.u.o, name, len);
    }
    return fv;
}
static Obj *msr_ctx_of(Obj *fn) {
    if (!fn || fn->helper_items.t != V_OBJ || !fn->helper_items.u.o) return NULL;
    return fn->helper_items.u.o;
}
static Value msr_ctx_get(VM *vm, Obj *h, const char *k) {
    if (!h) return v_undef();
    Value v = get_property(vm, v_obj(h), k);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return v;
}
static Value msr_helper_fn(VM *vm, const char *fname, double mode, int len, const char *k1, Value v1, const char *k2, Value v2) {
    Value fv = msr_fn(vm, fname, mode, len);
    Obj *h = msr_ctx_of(fv.t == V_OBJ ? fv.u.o : NULL);
    if (h) {
        if (k1) obj_set(h, k1, v1);
        if (k2) obj_set(h, k2, v2);
    }
    return fv;
}
static void msr_def(Obj *o, const char *name, Value fv) {
    if (!o) return;
    obj_define_data(o, name, fv, 1, 0, 1);
}
static Value msr_result_value(VM *vm, Value val, int done) {
    Obj *r = obj_new(OBJ_OBJECT);
    if (vm->object_proto) r->proto = vm->object_proto;
    obj_set(r, "value", done ? v_undef() : val);
    obj_set(r, "done", v_bool(done));
    return v_obj(r);
}
static Value msr_promise_result(VM *vm, Value val, int done) {
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 1, msr_result_value(vm, val, done));
    return v_obj(p);
}
static Value msr_promise_error(VM *vm, Value err) {
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 2, err);
    return v_obj(p);
}
static Value msr_arr_shift(Obj *a) {
    if (!a || a->len <= 0) return v_undef();
    Value out = a->items[0];
    for (int i = 0; i + 1 < a->len; i++) {
        a->items[i] = a->items[i + 1];
        if (a->present) a->present[i] = a->present[i + 1];
    }
    a->len--;
    return out;
}
static int msr_stream_op(VM *vm, Value stream, const char *meth, int argc, Value *argv, Value *out) {
    if (stream.t != V_OBJ || !stream.u.o) return 0;
    Value m = get_property(vm, stream, meth);
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return 0; }
    if (!value_is_callable_value(m)) return 0;
    Value r = call_value(vm, m, stream, argc, argv);
    if (out) *out = r;
    return !vm_stopped(vm);
}
static void msr_listen(VM *vm, Value stream, const char *ev, Value cb, int add) {
    Value args[2]; args[0] = v_str(ev); args[1] = cb;
    msr_stream_op(vm, stream, add ? "on" : "removeListener", 2, args, NULL);
}

/* ---------------- stream async iterator ---------------- */
static Obj *msr_garr(VM *vm, Obj *o, const char *key) {
    Value v = get_property(vm, v_obj(o), key);
    if (!vm_stopped(vm) && v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY) return v.u.o;
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    Obj *a = obj_new(OBJ_ARRAY);
    obj_set(o, key, v_obj(a));
    return a;
}
static void msr_iter_detach(VM *vm, Obj *it) {
    Value sv = get_property(vm, v_obj(it), "\001msr_stream");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return; }
    if (sv.t != V_OBJ || !sv.u.o) return;
    const char *evs[4] = {"data", "end", "error", "close"};
    const char *keys[4] = {"\001msr_ld", "\001msr_le", "\001msr_lerr", "\001msr_lc"};
    for (int i = 0; i < 4; i++) {
        Value f = get_property(vm, v_obj(it), keys[i]);
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } continue; }
        if (f.t == V_OBJ) { msr_listen(vm, sv, evs[i], f, 0); obj_set(it, keys[i], v_undef()); }
    }
}
static void msr_iter_settle_waiters(VM *vm, Obj *it, int reject, Value val) {
    Obj *w = msr_garr(vm, it, "\001msr_w");
    for (int i = 0; i < w->len; i++) {
        Value pv = w->items[i];
        if (reject) {
            if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) promise_settle(vm, pv.u.o, 2, val);
        } else {
            Value r = msr_result_value(vm, val, 1);
            if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) promise_settle(vm, pv.u.o, 1, r);
        }
    }
    w->len = 0;
}
static void msr_iter_start(VM *vm, Obj *it) {
    Value stv = get_property(vm, v_obj(it), "\001msr_started");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return; }
    if (stv.t == V_BOOL && stv.u.b) return;
    obj_define_data(it, "\001msr_started", v_bool(1), 1, 0, 1);
    Value sv = get_property(vm, v_obj(it), "\001msr_stream");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return; }
    if (sv.t != V_OBJ || !sv.u.o) return;
    Value itv = v_obj(it);
    const char *modes[4] = {"", "", "", ""};
    (void)modes;
    double md[4] = {16720, 16721, 16722, 16723};
    const char *names[4] = {"onData", "onEnd", "onError", "onClose"};
    const char *evs[4] = {"data", "end", "error", "close"};
    const char *keys[4] = {"\001msr_ld", "\001msr_le", "\001msr_lerr", "\001msr_lc"};
    for (int i = 0; i < 4; i++) {
        Value f = msr_helper_fn(vm, names[i], md[i], 1, "\001it", itv, NULL, v_undef());
        obj_set(it, keys[i], f);
        msr_listen(vm, sv, evs[i], f, 1);
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return; }
    }
}
static Value msr_iter_self(VM *vm, Value thisv) { (void)vm; return thisv; }
static Obj *msr_iter_proto_get(VM *vm) {
    Value pv = mdmn_gget(vm, "\001msr_iter_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    msr_def(p, "constructor", msr_fn(vm, "AsyncIterator", 16773, 0));
    msr_def(p, "next", msr_fn(vm, "next", 16714, 0));
    msr_def(p, "return", msr_fn(vm, "return", 16715, 0));
    msr_def(p, "throw", msr_fn(vm, "throw", 16716, 1));
    msr_def(p, "Symbol.\037asyncIterator", msr_fn(vm, "[Symbol.asyncIterator]", 16773, 0));
    obj_set(p, "Symbol.\037toStringTag", v_str("Async Iterator"));
    { Prop *tp = obj_find_prop(p, "Symbol.\037toStringTag"); if (tp) { tp->enumerable = 0; tp->configurable = 1; tp->writable = 0; } }
    mdmn_gset(vm, "\001msr_iter_proto", v_obj(p));
    return p;
}
static Value msr_iter_new(VM *vm, Value stream, int destroy_on_return) {
    if (stream.t != V_OBJ || !stream.u.o) {
        vm_throw_type(vm, "The \"stream\" argument must be an object");
        return v_undef();
    }
    Obj *it = obj_new(OBJ_OBJECT);
    it->proto = msr_iter_proto_get(vm);
    obj_define_data(it, "stream", stream, 1, 0, 1);
    obj_define_data(it, "\001msr_stream", stream, 1, 0, 1);
    obj_define_data(it, "\001msr_q", v_obj(obj_new(OBJ_ARRAY)), 1, 0, 1);
    obj_define_data(it, "\001msr_w", v_obj(obj_new(OBJ_ARRAY)), 1, 0, 1);
    obj_define_data(it, "\001msr_done", v_bool(0), 1, 0, 1);
    obj_define_data(it, "\001msr_err", v_undef(), 1, 0, 1);
    obj_define_data(it, "\001msr_started", v_bool(0), 1, 0, 1);
    obj_define_data(it, "\001msr_destroy", v_bool(destroy_on_return ? 1 : 0), 1, 0, 1);
    return v_obj(it);
}
static Value msr_iter_next(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return msr_promise_error(vm, v_str("Illegal invocation"));
    Obj *it = thisv.u.o;
    Value sv = get_property(vm, thisv, "\001msr_stream");
    if (vm_stopped(vm)) { Value e = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; return msr_promise_error(vm, e); }
    if (sv.t != V_OBJ || !sv.u.o) return msr_promise_error(vm, v_str("Illegal invocation"));
    Value err = get_property(vm, thisv, "\001msr_err");
    if (!vm_stopped(vm) && err.t != V_UNDEF) return msr_promise_error(vm, err);
    Obj *q = msr_garr(vm, it, "\001msr_q");
    if (q->len > 0) {
        Value c = msr_arr_shift(q);
        return msr_promise_result(vm, c, 0);
    }
    Value donev = get_property(vm, thisv, "\001msr_done");
    if (!vm_stopped(vm) && donev.t == V_BOOL && donev.u.b) return msr_promise_result(vm, v_undef(), 1);
    Obj *p = promise_new(vm);
    Obj *w = msr_garr(vm, it, "\001msr_w");
    array_push_raw(w, v_obj(p));
    msr_iter_start(vm, it);
    return v_obj(p);
}
static Value msr_iter_return(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return msr_promise_error(vm, v_str("Illegal invocation"));
    Obj *it = thisv.u.o;
    Value dv = get_property(vm, thisv, "\001msr_destroy");
    if (!vm_stopped(vm) && dv.t == V_BOOL && dv.u.b) {
        Value sv = get_property(vm, thisv, "\001msr_stream");
        if (!vm_stopped(vm) && sv.t == V_OBJ && sv.u.o) msr_stream_op(vm, sv, "destroy", 0, NULL, NULL);
    }
    msr_iter_detach(vm, it);
    Obj *q = msr_garr(vm, it, "\001msr_q"); q->len = 0;
    obj_set(it, "\001msr_done", v_bool(1));
    msr_iter_settle_waiters(vm, it, 0, v_undef());
    return msr_promise_result(vm, v_undef(), 1);
}
static Value msr_iter_throw(VM *vm, Value thisv, int argc, Value *argv) {
    Value err = argc > 0 ? argv[0] : v_undef();
    if (err.t == V_UNDEF) { vm_throw_type(vm, "undefined is not an object"); return v_undef(); }
    if (thisv.t == V_OBJ && thisv.u.o) {
        Obj *it = thisv.u.o;
        Value dv = get_property(vm, thisv, "\001msr_destroy");
        if (!vm_stopped(vm) && dv.t == V_BOOL && dv.u.b) {
            Value sv = get_property(vm, thisv, "\001msr_stream");
            if (!vm_stopped(vm) && sv.t == V_OBJ && sv.u.o) {
                Value a = err;
                msr_stream_op(vm, sv, "destroy", 1, &a, NULL);
            }
        }
        msr_iter_detach(vm, it);
        Obj *q = msr_garr(vm, it, "\001msr_q"); q->len = 0;
        obj_set(it, "\001msr_done", v_bool(1));
        msr_iter_settle_waiters(vm, it, 1, err);
    }
    return msr_promise_error(vm, err);
}
static Value msr_iter_data(VM *vm, Obj *h, int argc, Value *argv) {
    Value itv = msr_ctx_get(vm, h, "\001it");
    if (itv.t != V_OBJ || !itv.u.o || argc < 1) return v_undef();
    Obj *it = itv.u.o;
    Value statev = get_property(vm, itv, "\001msr_done");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
    if (statev.t == V_BOOL && statev.u.b) return v_undef();
    Obj *w = msr_garr(vm, it, "\001msr_w");
    if (w->len > 0) {
        Value p = msr_arr_shift(w);
        Value r = msr_result_value(vm, argv[0], 0);
        if (p.t == V_OBJ && p.u.o && p.u.o->type == OBJ_PROMISE) promise_settle(vm, p.u.o, 1, r);
    } else {
        Obj *q = msr_garr(vm, it, "\001msr_q");
        array_push_raw(q, argv[0]);
    }
    return v_undef();
}
static Value msr_iter_end(VM *vm, Obj *h, int detail) {
    Value itv = msr_ctx_get(vm, h, "\001it");
    if (itv.t != V_OBJ || !itv.u.o) return v_undef();
    Obj *it = itv.u.o;
    msr_iter_detach(vm, it);
    obj_set(it, "\001msr_done", v_bool(1));
    Value err = detail ? get_property(vm, itv, "\001msr_err") : v_undef();
    if (detail) {
        Obj *w = msr_garr(vm, it, "\001msr_w");
        for (int i = 0; i < w->len; i++) {
            Value p = w->items[i];
            if (p.t == V_OBJ && p.u.o && p.u.o->type == OBJ_PROMISE) promise_settle(vm, p.u.o, 2, err.t == V_UNDEF ? v_str("stream error") : err);
        }
        w->len = 0;
    } else {
        msr_iter_settle_waiters(vm, it, 0, v_undef());
    }
    return v_undef();
}

/* ---------------- Readable.from ---------------- */
static Value msr_type_error_iterable(VM *vm, Value src) {
    char msg[256];
    if (src.t == V_NUM) {
        char nb[64]; snprintf(nb, sizeof(nb), "%.15g", src.u.n);
        snprintf(msg, sizeof(msg), "The \"iterable\" argument must be an instance of Iterable. Received type number (%s)", nb);
    } else if (src.t == V_NULL) snprintf(msg, sizeof(msg), "The \"iterable\" argument must be an instance of Iterable. Received null");
    else if (src.t == V_UNDEF) snprintf(msg, sizeof(msg), "The \"iterable\" argument must be an instance of Iterable. Received undefined");
    else if (src.t == V_OBJ) snprintf(msg, sizeof(msg), "The \"iterable\" argument must be an instance of Iterable. Received an instance of Object");
    else snprintf(msg, sizeof(msg), "The \"iterable\" argument must be an instance of Iterable");
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
    return v_undef();
}
static Value msr_from_read(VM *vm, Value self);
static Value msr_from_result(VM *vm, Obj *h, int reject, Value val) {
    Value selfv = msr_ctx_get(vm, h, "\001self");
    if (selfv.t != V_OBJ || !selfv.u.o) return v_undef();
    obj_set(selfv.u.o, "\001msr_pulling", v_bool(0));
    Obj *st = mods_state(vm, selfv);
    if (!st) return v_undef();
    if (reject) {
        Value a = val;
        obj_set(st, "\001errored", val);
        mods_destroy_impl(vm, selfv, 1, &a);
        return v_undef();
    }
    if (val.t != V_OBJ || !val.u.o) {
        Value err = modx_make_error(vm, "TypeError", "iterator result is not an object", NULL);
        obj_set(st, "\001errored", err);
        mods_destroy_impl(vm, selfv, 1, &err);
        return v_undef();
    }
    Value dv = get_property(vm, val, "done");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
    int done = value_to_bool(dv);
    if (done) {
        mods_push_value(vm, selfv, st, v_null());
        return v_undef();
    }
    Value vv = get_property(vm, val, "value");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
    mods_push_value(vm, selfv, st, vv);
    return v_undef();
}
static Value msr_from_read(VM *vm, Value self) {
    if (self.t != V_OBJ || !self.u.o) return v_undef();
    Obj *o = self.u.o;
    Obj *st = mods_state(vm, self);
    if (!st) return v_undef();
    Value single = get_property(vm, self, "\001msr_single");
    if (!vm_stopped(vm) && single.t == V_BOOL && single.u.b) {
        Value sent = get_property(vm, self, "\001msr_sent");
        if (!vm_stopped(vm) && !(sent.t == V_BOOL && sent.u.b)) {
            obj_define_data(o, "\001msr_sent", v_bool(1), 1, 0, 1);
            Value v = get_property(vm, self, "\001msr_value");
            if (!vm_stopped(vm)) {
                mods_push_value(vm, self, st, v);
                if (!vm_stopped(vm)) mods_push_value(vm, self, st, v_null());
            }
        }
        return v_undef();
    }
    Value pv = get_property(vm, self, "\001msr_pulling");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
    if (pv.t == V_BOOL && pv.u.b) return v_undef();
    if (mods_geti(vm, st, "\001eof", 0)) return v_undef();
    Value nextf = get_property(vm, self, "\001msr_next");
    Value iterv = get_property(vm, self, "\001msr_iter");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
    if (!value_is_callable_value(nextf) || iterv.t != V_OBJ || !iterv.u.o) {
        mods_push_value(vm, self, st, v_null());
        return v_undef();
    }
    obj_set(o, "\001msr_pulling", v_bool(1));
    Value raw = call_value(vm, nextf, iterv, 0, NULL);
    if (vm_stopped(vm) || vm->throwing) {
        Value err = vm_stopped(vm) && vm->thrown.t != V_UNDEF ? vm->thrown : modx_make_error(vm, "Error", "iterator next failed", NULL);
        vm->throwing = 0; vm->thrown = v_undef();
        obj_set(o, "\001msr_pulling", v_bool(0));
        obj_set(st, "\001errored", err);
        mods_destroy_impl(vm, self, 1, &err);
        return v_undef();
    }
    Obj *p = (raw.t == V_OBJ && raw.u.o && raw.u.o->type == OBJ_PROMISE) ? raw.u.o : NULL;
    if (!p) { p = promise_new(vm); promise_resolve_value(vm, p, raw); }
    Value onF = msr_helper_fn(vm, "fromFulfilled", 16741, 1, "\001self", self, NULL, v_undef());
    Value onR = msr_helper_fn(vm, "fromRejected", 16742, 1, "\001self", self, NULL, v_undef());
    Obj *chain = promise_attach_ex(vm, p, onF, onR, 0);
    (void)chain;
    return v_undef();
}
static Value msr_from_ctor(VM *vm, int argc, Value *argv) {
    Value src = argc > 0 ? argv[0] : v_undef();
    Value cv = env_get(vm->global, "\001stream_Readable");
    Obj *rp = NULL;
    if (cv.t == V_OBJ && cv.u.o) {
        Value pv = get_property(vm, cv, "prototype");
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (pv.t == V_OBJ && pv.u.o) rp = pv.u.o;
    }
    int is_single = 0;
    if (src.t == V_STR) is_single = 1;
    else if (src.t == V_OBJ && src.u.o && (modb_is_buf_value(src) || src.u.o->ta_kind > 0 || src.u.o->is_arraybuffer || src.u.o->is_dataview)) is_single = 1;
    Value am = v_undef(), sm = v_undef();
    int use_async = 0;
    if (!is_single) {
        if (src.t != V_OBJ || !src.u.o) return msr_type_error_iterable(vm, src);
        am = get_property(vm, src, "Symbol.\037asyncIterator");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; am = v_undef(); }
        if (value_is_callable_value(am)) use_async = 1;
        else {
            sm = get_property(vm, src, "Symbol.\037iterator");
            if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; sm = v_undef(); }
            if (!value_is_callable_value(sm)) return msr_type_error_iterable(vm, src);
        }
    }
    int objmode = 1;
    double hwm = is_single ? 16 : 1;
    Value encv = v_undef();
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value om = get_property(vm, argv[1], "objectMode");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (om.t == V_BOOL) objmode = om.u.b ? 1 : 0;
        else if (om.t != V_UNDEF && om.t != V_NULL) objmode = 1;
        Value hv = get_property(vm, argv[1], "highWaterMark");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (hv.t == V_NUM && hv.u.n >= 0) hwm = hv.u.n;
        Value ev = get_property(vm, argv[1], "encoding");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (ev.t == V_STR) encv = ev;
    }
    Value itv = v_undef(), nf = v_undef();
    if (!is_single) {
        Value meth = use_async ? am : sm;
        itv = call_value(vm, meth, src, 0, NULL);
        if (vm_stopped(vm) || vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        if (itv.t != V_OBJ || !itv.u.o) { vm_throw_type(vm, "iterator is not an object"); return v_undef(); }
        nf = get_property(vm, itv, "next");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        if (!value_is_callable_value(nf)) { vm_throw_type(vm, "iterator next is not a function"); return v_undef(); }
    }
    Obj *self = obj_new(OBJ_OBJECT);
    if (rp) self->proto = rp;
    else if (vm->object_proto) self->proto = vm->object_proto;
    Value selfv = v_obj(self);
    Obj *st = mods_state_new(vm, selfv, MODS_K_READABLE);
    mods_seti(vm, st, "\001objMode", objmode);
    obj_set(st, "\001highWaterMark", v_num(hwm));
    if (encv.t == V_STR && encv.u.s && encv.u.s[0]) {
        int eid = modb_enc_id(encv.u.s);
        if (eid) { obj_set(st, "\001encId", v_num(eid)); obj_set(st, "\001encoding", encv); }
    }
    mods_sync_props(vm, selfv, st);
    obj_define_data(self, "\001msr_single", v_bool(is_single), 1, 0, 1);
    obj_define_data(self, "\001msr_pulling", v_bool(0), 1, 0, 1);
    if (is_single) {
        obj_define_data(self, "\001msr_value", src, 1, 0, 1);
    } else {
        obj_define_data(self, "\001msr_iter", itv, 1, 0, 1);
        obj_define_data(self, "\001msr_next", nf, 1, 0, 1);
    }
    Value readfn = msr_helper_fn(vm, "_read", 16740, 1, "\001self", selfv, NULL, v_undef());
    obj_define_data(self, "_read", readfn, 1, 0, 1);
    Value endfn = msr_helper_fn(vm, "fromEnd", 16772, 0, "\001self", selfv, NULL, v_undef());
    Value eargs[2]; eargs[0] = v_str("end"); eargs[1] = endfn;
    msr_stream_op(vm, selfv, "on", 2, eargs, NULL);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o && !vm_stopped(vm)) {
        selfv = msp_attach_from_signal(vm, selfv, argv[1].u.o);
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    }
    return selfv;
}

/* ---------------- abort support ---------------- */
static Value msr_abort_signal(VM *vm, int argc, Value *argv) {
    Value sig = argc > 0 ? argv[0] : v_undef();
    Value stream = argc > 1 ? argv[1] : v_undef();
    if (sig.t != V_OBJ || !sig.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"signal\" argument must be an instance of AbortSignal");
        return v_undef();
    }
    if (stream.t != V_OBJ || !stream.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an object");
        return v_undef();
    }
    Value av = get_property(vm, sig, "aborted");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } av = v_undef(); }
    if (av.t == V_BOOL && av.u.b) {
        Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
        Value a = err;
        Obj *st = mods_state(vm, stream);
        if (st) obj_set(st, "\001errored", err);
        mods_destroy_impl(vm, stream, 1, &a);
        return stream;
    }
    Value add = get_property(vm, sig, "addEventListener");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
    if (!value_is_callable_value(add)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"signal\" argument must be an instance of AbortSignal");
        return v_undef();
    }
    Value handler = msr_helper_fn(vm, "abortListener", 16731, 0, "\001self", stream, NULL, v_undef());
    Value args[2]; args[0] = v_str("abort"); args[1] = handler;
    call_value(vm, add, sig, 2, args);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return stream;
}

/* ---------------- prototype helpers ---------------- */
static Value msr_proto_compose(VM *vm, Value thisv, int argc, Value *argv);
static Value msr_proto_helper(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    if (thisv.t != V_OBJ || !thisv.u.o) {
        vm_throw_type(vm, "The \"this\" value must be a Readable stream");
        return v_undef();
    }
    Value itv = msr_iter_new(vm, thisv, 1);
    if (vm_stopped(vm) || itv.t != V_OBJ) return v_undef();
    if (!strcmp(name, "map")) return async_iterator_method_create(vm, B_AITER_MAP, itv, argc, argv);
    if (!strcmp(name, "filter")) return async_iterator_method_create(vm, B_AITER_FILTER, itv, argc, argv);
    if (!strcmp(name, "flatMap")) return async_iterator_method_create(vm, B_AITER_FLATMAP, itv, argc, argv);
    if (!strcmp(name, "take")) return async_iterator_method_create(vm, B_AITER_TAKE, itv, argc, argv);
    if (!strcmp(name, "drop")) return async_iterator_method_create(vm, B_AITER_DROP, itv, argc, argv);
    if (!strcmp(name, "toArray")) return async_iterator_eager(vm, B_AITER_TOARRAY, itv, argc, argv);
    if (!strcmp(name, "forEach")) return async_iterator_eager(vm, B_AITER_FOREACH, itv, argc, argv);
    if (!strcmp(name, "every")) return async_iterator_eager(vm, B_AITER_EVERY, itv, argc, argv);
    if (!strcmp(name, "some")) return async_iterator_eager(vm, B_AITER_SOME, itv, argc, argv);
    if (!strcmp(name, "find")) return async_iterator_eager(vm, B_AITER_FIND, itv, argc, argv);
    if (!strcmp(name, "reduce")) return async_iterator_eager(vm, B_AITER_REDUCE, itv, argc, argv);
    if (!strcmp(name, "compose")) return msr_proto_compose(vm, thisv, argc, argv);
    vm_throw_type(vm, "Unknown Readable helper");
    return v_undef();
}
static Value msr_proto_wrap(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return thisv;
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an object");
        return v_undef();
    }
    Value src = argv[0];
    Value itv = msr_iter_new(vm, src, 0);
    if (vm_stopped(vm) || itv.t != V_OBJ) return v_undef();
    Value selfv = thisv;
    Value onD = msr_helper_fn(vm, "wrapData", 16770, 1, "\001self", selfv, NULL, v_undef());
    obj_set(onD.u.o, "\001it", itv);
    msr_listen(vm, src, "data", onD, 1);
    msr_stream_op(vm, src, "resume", 0, NULL, NULL);
    return thisv;
}
static Value msr_proto_compose(VM *vm, Value thisv, int argc, Value *argv) {
    Value prev = thisv;
    for (int i = 0; i < argc; i++) {
        if (argv[i].t != V_OBJ || !argv[i].u.o) continue;
        msr_stream_op(vm, prev, "pipe", 1, &argv[i], NULL);
        prev = argv[i];
    }
    return prev;
}

/* ---------------- native dispatch ---------------- */
static Value msr_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    Obj *h = msr_ctx_of(fn);
    if (mode == 16710) return msr_from_ctor(vm, argc, argv);
    if (mode == 16711) { /* iterator / Symbol.asyncIterator */
        int destroy = 1;
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            Value dv = get_property(vm, argv[0], "destroyOnReturn");
            if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
            else if (dv.t == V_BOOL) destroy = dv.u.b ? 1 : 0;
        }
        return msr_iter_new(vm, thisv, destroy);
    }
    if (mode == 16712) {
        const char *nm = name ? name : "";
        return msr_proto_helper(vm, thisv, argc, argv, nm);
    }
    if (mode == 16713) return msr_proto_wrap(vm, thisv, argc, argv);
    if (mode == 16773) return thisv;
    if (mode == 16774) return msr_iter_self(vm, thisv);
    if (mode == 16714) return msr_iter_next(vm, thisv);
    if (mode == 16715) return msr_iter_return(vm, thisv);
    if (mode == 16716) return msr_iter_throw(vm, thisv, argc, argv);
    if (mode == 16717) { /* readable _read noop */
        return v_undef();
    }
    if (mode == 16718) {
        modn_throw_code(vm, "Error", "ERR_STREAM_CANNOT_PIPE", "Cannot pipe, not readable");
        return v_undef();
    }
    if (mode == 16719) { /* _destroy/undestroy compat */
        if (argc > 0 && value_is_callable_value(argv[0])) {
            Value a = argc > 1 ? argv[1] : v_undef();
            Value args[2]; args[0] = a; args[1] = v_undef();
            call_value(vm, argv[0], thisv, 2, args);
        }
        return v_undef();
    }
    if (mode == 16720) return msr_iter_data(vm, h, argc, argv);
    if (mode == 16721) return msr_iter_end(vm, h, 0);
    if (mode == 16722) {
        Value ev = argc > 0 ? argv[0] : v_str("stream error");
        if (h && argc > 0) obj_set(h, "\001msr_err", ev);
        /* extract iterator from context for error propagation */
        Value itv = h ? msr_ctx_get(vm, h, "\001it") : v_undef();
        if (itv.t == V_OBJ && itv.u.o) {
            Obj *it = itv.u.o;
            msr_iter_detach(vm, it);
            { Obj *qq = msr_garr(vm, it, "\001msr_q"); qq->len = 0; }
            obj_set(it, "\001msr_err", ev);
            obj_set(it, "\001msr_done", v_bool(1));
            msr_iter_settle_waiters(vm, it, 1, ev);
        }
        return v_undef();
    }
    if (mode == 16723) return msr_iter_end(vm, h, 0);
    if (mode == 16730) return msr_abort_signal(vm, argc, argv);
    if (mode == 16731) {
        Value selfv = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
        if (selfv.t == V_OBJ && selfv.u.o) {
            Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
            Value a = err;
            Obj *st = mods_state(vm, selfv);
            if (st) obj_set(st, "\001errored", err);
            mods_destroy_impl(vm, selfv, 1, &a);
        }
        return v_undef();
    }
    if (mode == 16740) {
        Value selfv = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
        if (selfv.t != V_OBJ || !selfv.u.o) return v_undef();
        return msr_from_read(vm, selfv);
    }
    if (mode == 16741) return msr_from_result(vm, h, 0, argc > 0 ? argv[0] : v_undef());
    if (mode == 16742) return msr_from_result(vm, h, 1, argc > 0 ? argv[0] : v_str("stream source error"));
    if (mode == 16751) { /* Transform/PassThrough _transform copy-through */
        Obj *st = mods_state(vm, thisv);
        if (st && argc > 0) mods_push_value(vm, thisv, st, argv[0]);
        Value cb = (argc > 2 && value_is_callable_value(argv[2])) ? argv[2] : v_undef();
        if (value_is_callable_value(cb)) {
            Value a = v_null();
            call_value(vm, cb, thisv, 1, &a);
        }
        return v_undef();
    }
    if (mode == 16752) { /* _final cb */
        Value cb = (argc > 0 && value_is_callable_value(argv[0])) ? argv[0] : v_undef();
        if (value_is_callable_value(cb)) {
            Value a = v_null();
            call_value(vm, cb, thisv, 1, &a);
        }
        return v_undef();
    }
    if (mode == 16753) { /* _write compat: copy-through */
        Obj *st = mods_state(vm, thisv);
        if (st && argc > 0) mods_push_value(vm, thisv, st, argv[0]);
        Value cb = (argc > 2 && value_is_callable_value(argv[2])) ? argv[2] : v_undef();
        if (value_is_callable_value(cb)) {
            Value a = v_null();
            call_value(vm, cb, thisv, 1, &a);
        }
        return v_undef();
    }
    if (mode == 16760) return msr_proto_compose(vm, thisv, argc, argv);
    if (mode == 16780) return msr_from_web(vm, argc, argv);
    if (mode == 16781) return msr_to_web(vm, argc, argv);
    if (mode == 16782) return msr_to_web_start(vm, h, argc, argv);
    if (mode == 16783) { Value s = h ? msr_ctx_get(vm, h, "\001stream") : v_undef(); if (s.t == V_OBJ && s.u.o) { mods_destroy_impl(vm, s, 0, NULL); } return v_undef(); }
    if (mode == 16784) { Value c = argv[0]; return msr_to_web_ctrl(vm, h, "enqueue", 1, &c); }
    if (mode == 16785) return msr_to_web_ctrl(vm, h, "close", 0, NULL);
    if (mode == 16786) { Value e = argc > 0 ? argv[0] : v_str("stream error"); return msr_to_web_ctrl(vm, h, "error", 1, &e); }
    if (mode == 16788) { Value w = h ? msr_ctx_get(vm, h, "\001writer") : v_undef(); if (w.t == V_OBJ && w.u.o) msr_stream_op(vm, w, "abort", argc > 0 ? 1 : 0, argv, NULL); Value cb = argc > 1 ? argv[1] : v_undef(); if (value_is_callable_value(cb)) { Value a = argc > 0 ? argv[0] : v_undef(); call_value(vm, cb, v_undef(), 1, &a); } return v_undef(); }
    if (mode == 16789) { Value st = h ? msr_ctx_get(vm, h, "\001stream") : v_undef(); if (st.t == V_OBJ && st.u.o) mods_destroy_impl(vm, st, argc > 0 ? 1 : 0, argv); return v_undef(); }
    if (mode == 16790) return msr_writable_from_web(vm, argc, argv);
    if (mode == 16791) return msr_writable_to_web(vm, argc, argv);
    if (mode == 16792) return msr_write_cb_call(vm, h, 0, argc, argv);
    if (mode == 16793) return msr_write_cb_call(vm, h, 1, argc, argv);
    if (mode == 16794) { Value w = h ? msr_ctx_get(vm, h, "\001writer") : v_undef(); Value wm = (w.t == V_OBJ && w.u.o) ? get_property(vm, w, "write") : v_undef(); Value cb = argc > 2 ? argv[2] : v_undef(); if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } if (!value_is_callable_value(wm)) { if (value_is_callable_value(cb)) { Value a = v_str("writer.write is not a function"); call_value(vm, cb, v_undef(), 1, &a); } return v_undef(); } Value chunk = argc > 0 ? argv[0] : v_undef(); Value raw = call_value(vm, wm, w, 1, &chunk); if (vm_stopped(vm) && vm->throwing) { Value e = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 1, &e); return v_undef(); } msr_attach_promise_cb(vm, raw, cb); return v_undef(); }
    if (mode == 16795) { Value w = h ? msr_ctx_get(vm, h, "\001writer") : v_undef(); Value cm = (w.t == V_OBJ && w.u.o) ? get_property(vm, w, "close") : v_undef(); Value cb = argc > 0 ? argv[0] : v_undef(); if (!value_is_callable_value(cm)) { Value a = v_str("writer.close is not a function"); if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 1, &a); return v_undef(); } Value raw = call_value(vm, cm, w, 0, NULL); msr_attach_promise_cb(vm, raw, cb); return v_undef(); }
    if (mode == 16797) { Value st = h ? msr_ctx_get(vm, h, "\001stream") : v_undef(); Obj *p = promise_new(vm); if (st.t != V_OBJ || !st.u.o) { promise_settle(vm, p, 2, v_str("stream error")); return v_obj(p); } Value cbfn = msr_helper_fn(vm, "writeCb", 16798, 1, "\001promise", v_obj(p), NULL, v_undef()); Value wm = get_property(vm, st, "write"); if (vm_stopped(vm) && vm->throwing) { Value e = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; promise_settle(vm, p, 2, e); return v_obj(p); } if (!value_is_callable_value(wm)) { promise_settle(vm, p, 2, v_str("write is not a function")); return v_obj(p); } Value args[2]; args[0] = argc > 0 ? argv[0] : v_undef(); args[1] = cbfn; Value r = call_value(vm, wm, st, 2, args); if (vm_stopped(vm) && vm->throwing) { Value e = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; promise_settle(vm, p, 2, e); } else if (r.t == V_BOOL && !r.u.b) promise_settle(vm, p, 0, v_undef()); return v_obj(p); }
    if (mode == 16798) { Value pv = h ? msr_ctx_get(vm, h, "\001promise") : v_undef(); if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) { if (argc > 0 && argv[0].t != V_NULL && argv[0].t != V_UNDEF) promise_settle(vm, pv.u.o, 2, argv[0]); else promise_settle(vm, pv.u.o, 1, v_undef()); } return v_undef(); }
    if (mode == 16799) { Value st = h ? msr_ctx_get(vm, h, "\001stream") : v_undef(); Obj *p = promise_new(vm); if (st.t != V_OBJ || !st.u.o) { promise_settle(vm, p, 2, v_str("stream error")); return v_obj(p); } Value cbfn = msr_helper_fn(vm, "endCb", 16798, 1, "\001promise", v_obj(p), NULL, v_undef()); Value em = get_property(vm, st, "end"); if (!value_is_callable_value(em)) { promise_settle(vm, p, 1, v_undef()); return v_obj(p); } Value arg = cbfn; Value r = call_value(vm, em, st, 1, &arg); (void)r; if (vm_stopped(vm) && vm->throwing) { Value e = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; promise_settle(vm, p, 2, e); } return v_obj(p); }
    if (mode == 16771) return msr_static_wrap(vm, argc, argv);
    if (mode == 16772) {
        Value selfv = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
        if (selfv.t == V_OBJ && selfv.u.o) {
            Obj *st = mods_state(vm, selfv);
            if (st) { mods_seti(vm, st, "\001destroyed", 1); mods_sync_props(vm, selfv, st); }
        }
        return v_undef();
    }
    if (mode == 16770) { /* wrap data */
        Value selfv = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
        Value itv = h ? msr_ctx_get(vm, h, "\001it") : v_undef();
        if (selfv.t == V_OBJ && selfv.u.o && itv.t == V_OBJ && itv.u.o) {
            Value ev = msr_ctx_get(vm, h, "\001ev");
            (void)ev;
            /* find owning iterator's listener helper chain: listeners are
             * closures with \001it context, so forward through the iterator
             * queue by invoking its onData helper. */
            Value ld = get_property(vm, itv, "\001msr_ld");
            if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
            if (value_is_callable_value(ld)) call_value(vm, ld, v_undef(), argc, argv);
        }
        return v_undef();
    }
    return v_undef();
}


/* ---------------- Web Streams adapters ---------------- */
static Value msr_from_web(VM *vm, int argc, Value *argv) {
    Value web = argc > 0 ? argv[0] : v_undef();
    if (web.t != V_OBJ || !web.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"webStream\" argument must be an instance of ReadableStream");
        return v_undef();
    }
    Value gr = get_property(vm, web, "getReader");
    if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; return v_undef(); }
    if (!value_is_callable_value(gr)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"webStream\" argument must be an instance of ReadableStream");
        return v_undef();
    }
    Value reader = call_value(vm, gr, web, 0, NULL);
    if (vm_stopped(vm)) return v_undef();
    if (reader.t != V_OBJ || !reader.u.o) { vm_throw_type(vm, "reader is not an object"); return v_undef(); }
    Value rdf = get_property(vm, reader, "read");
    if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; return v_undef(); }
    if (!value_is_callable_value(rdf)) { vm_throw_type(vm, "reader.read is not a function"); return v_undef(); }
    int objmode = 0;
    int has_hwm = 0;
    double hwm = 65536;
    Value encv = v_undef();
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value om = get_property(vm, argv[1], "objectMode");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (om.t == V_BOOL) objmode = om.u.b ? 1 : 0;
        Value hv = get_property(vm, argv[1], "highWaterMark");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (hv.t == V_NUM && hv.u.n >= 0) { hwm = hv.u.n; has_hwm = 1; }
        Value ev = get_property(vm, argv[1], "encoding");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (ev.t == V_STR) encv = ev;
    }
    if (objmode && !has_hwm) hwm = 16;
    Value cv = env_get(vm->global, "\001stream_Readable");
    Obj *rp = NULL;
    if (cv.t == V_OBJ && cv.u.o) {
        Value pv = get_property(vm, cv, "prototype");
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (pv.t == V_OBJ && pv.u.o) rp = pv.u.o;
    }
    Obj *self = obj_new(OBJ_OBJECT);
    if (rp) self->proto = rp;
    else if (vm->object_proto) self->proto = vm->object_proto;
    Value selfv = v_obj(self);
    Obj *st = mods_state_new(vm, selfv, MODS_K_READABLE);
    mods_seti(vm, st, "\001objMode", objmode);
    obj_set(st, "\001highWaterMark", v_num(hwm));
    if (encv.t == V_STR && encv.u.s && encv.u.s[0]) {
        int eid = modb_enc_id(encv.u.s);
        if (eid) { obj_set(st, "\001encId", v_num(eid)); obj_set(st, "\001encoding", encv); }
    }
    mods_sync_props(vm, selfv, st);
    obj_define_data(self, "\001msr_single", v_bool(0), 1, 0, 1);
    obj_define_data(self, "\001msr_pulling", v_bool(0), 1, 0, 1);
    obj_define_data(self, "\001msr_iter", reader, 1, 0, 1);
    obj_define_data(self, "\001msr_next", rdf, 1, 0, 1);
    obj_define_data(self, "_read", msr_helper_fn(vm, "_read", 16740, 1, "\001self", selfv, NULL, v_undef()), 1, 0, 1);
    Value endfn = msr_helper_fn(vm, "fromEnd", 16772, 0, "\001self", selfv, NULL, v_undef());
    Value eargs[2]; eargs[0] = v_str("end"); eargs[1] = endfn;
    msr_stream_op(vm, selfv, "on", 2, eargs, NULL);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o && !vm_stopped(vm)) {
        selfv = msp_attach_from_signal(vm, selfv, argv[1].u.o);
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    }
    return selfv;
}
static Value msr_to_web(VM *vm, int argc, Value *argv) {
    Value stream = argc > 0 ? argv[0] : v_undef();
    if (stream.t != V_OBJ || !stream.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an object");
        return v_undef();
    }
    Value ctor = env_get(vm->global, "ReadableStream");
    if (!value_is_callable_value(ctor)) {
        vm_throw_type(vm, "ReadableStream is not available");
        return v_undef();
    }
    Obj *src = obj_new(OBJ_OBJECT);
    if (vm->object_proto) src->proto = vm->object_proto;
    obj_set(src, "start", msr_helper_fn(vm, "start", 16782, 1, "\001stream", stream, NULL, v_undef()));
    obj_set(src, "cancel", msr_helper_fn(vm, "cancel", 16783, 1, "\001stream", stream, NULL, v_undef()));
    Value srcv = v_obj(src);
    return construct_value(vm, ctor, 1, &srcv, ctor);
}
static Value msr_to_web_start(VM *vm, Obj *h, int argc, Value *argv) {
    Value stream = h ? msr_ctx_get(vm, h, "\001stream") : v_undef();
    Value ctrl = argc > 0 ? argv[0] : v_undef();
    if (stream.t != V_OBJ || !stream.u.o || ctrl.t != V_OBJ || !ctrl.u.o) return v_undef();
    Value onD = msr_helper_fn(vm, "onData", 16784, 1, "\001self", ctrl, NULL, v_undef());
    Value onE = msr_helper_fn(vm, "onEnd", 16785, 0, "\001self", ctrl, NULL, v_undef());
    Value onErr = msr_helper_fn(vm, "onError", 16786, 1, "\001self", ctrl, NULL, v_undef());
    Value a[2];
    a[0] = v_str("data"); a[1] = onD; msr_stream_op(vm, stream, "on", 2, a, NULL);
    a[0] = v_str("end"); a[1] = onE; msr_stream_op(vm, stream, "on", 2, a, NULL);
    a[0] = v_str("error"); a[1] = onErr; msr_stream_op(vm, stream, "on", 2, a, NULL);
    return v_undef();
}
static Value msr_to_web_ctrl(VM *vm, Obj *h, const char *meth, int argc, Value *argv) {
    Value ctrl = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
    if (ctrl.t != V_OBJ || !ctrl.u.o) return v_undef();
    msr_stream_op(vm, ctrl, meth, argc, argv, NULL);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return v_undef();
}
static Value msr_writable_from_web(VM *vm, int argc, Value *argv) {
    Value web = argc > 0 ? argv[0] : v_undef();
    if (web.t != V_OBJ || !web.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"webStream\" argument must be an instance of WritableStream");
        return v_undef();
    }
    Value gw = get_property(vm, web, "getWriter");
    if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; return v_undef(); }
    if (!value_is_callable_value(gw)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"webStream\" argument must be an instance of WritableStream");
        return v_undef();
    }
    Value writer = call_value(vm, gw, web, 0, NULL);
    if (vm_stopped(vm)) return v_undef();
    if (writer.t != V_OBJ || !writer.u.o) { vm_throw_type(vm, "writer is not an object"); return v_undef(); }
    Value wc = env_get(vm->global, "\001stream_Writable");
    if (wc.t != V_OBJ || !value_is_callable_value(wc)) { vm_throw_type(vm, "Writable is not available"); return v_undef(); }
    Value wv = construct_value(vm, wc, 0, NULL, wc);
    if (vm_stopped(vm)) return v_undef();
    if (wv.t != V_OBJ || !wv.u.o) { vm_throw_type(vm, "Writable construction failed"); return v_undef(); }
    obj_define_data(wv.u.o, "_write", msr_helper_fn(vm, "_write", 16794, 3, "\001writer", writer, NULL, v_undef()), 1, 0, 1);
    obj_define_data(wv.u.o, "_final", msr_helper_fn(vm, "_final", 16795, 1, "\001writer", writer, NULL, v_undef()), 1, 0, 1);
    obj_define_data(wv.u.o, "_destroy", msr_helper_fn(vm, "_destroy", 16788, 2, "\001writer", writer, NULL, v_undef()), 1, 0, 1);
    return wv;
}
static Value msr_writable_to_web(VM *vm, int argc, Value *argv) {
    Value stream = argc > 0 ? argv[0] : v_undef();
    if (stream.t != V_OBJ || !stream.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an object");
        return v_undef();
    }
    Value ctor = env_get(vm->global, "WritableStream");
    if (!value_is_callable_value(ctor)) {
        vm_throw_type(vm, "WritableStream is not available");
        return v_undef();
    }
    Obj *sink = obj_new(OBJ_OBJECT);
    if (vm->object_proto) sink->proto = vm->object_proto;
    obj_set(sink, "write", msr_helper_fn(vm, "write", 16797, 1, "\001stream", stream, NULL, v_undef()));
    obj_set(sink, "close", msr_helper_fn(vm, "close", 16799, 0, "\001stream", stream, NULL, v_undef()));
    obj_set(sink, "abort", msr_helper_fn(vm, "abort", 16789, 1, "\001stream", stream, NULL, v_undef()));
    Value sinkv = v_obj(sink);
    return construct_value(vm, ctor, 1, &sinkv, ctor);
}
static void msr_attach_promise_cb(VM *vm, Value raw, Value cb) {
    Obj *p = (raw.t == V_OBJ && raw.u.o && raw.u.o->type == OBJ_PROMISE) ? raw.u.o : NULL;
    if (!p) { p = promise_new(vm); promise_resolve_value(vm, p, raw); }
    Value onF = msr_helper_fn(vm, "writeOk", 16792, 1, "\001cb", cb, NULL, v_undef());
    Value onR = msr_helper_fn(vm, "writeErr", 16793, 1, "\001cb", cb, NULL, v_undef());
    promise_attach_ex(vm, p, onF, onR, 0);
}
static Value msr_write_cb_call(VM *vm, Obj *h, int is_err, int argc, Value *argv) {
    Value cb = h ? msr_ctx_get(vm, h, "\001cb") : v_undef();
    if (!value_is_callable_value(cb)) return v_undef();
    Value a = is_err ? (argc > 0 ? argv[0] : v_str("write failed")) : v_null();
    call_value(vm, cb, v_undef(), 1, &a);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return v_undef();
}

/* ---------------- module augmentation ---------------- */
static void msr_add_method(VM *vm, Obj *proto, const char *key, const char *fname, double mode, int len) {
    if (!proto) return;
    if (obj_find_prop(proto, key)) return;
    msr_def(proto, key, msr_fn(vm, fname, mode, len));
}
static void msr_augment_stream(VM *vm, Obj *mod) {
    if (!mod) return;
    Value rv = get_property(vm, v_obj(mod), "Readable");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
    Obj *rc = (rv.t == V_OBJ && rv.u.o) ? rv.u.o : NULL;
    Obj *rp = NULL, *wp = NULL, *dp = NULL, *tp = NULL, *pp = NULL;
    if (rc) {
        Value pv = get_property(vm, v_obj(rc), "prototype");
        if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) rp = pv.u.o;
        Value fromv = msr_fn(vm, "", 16710, 2);
        obj_define_data(rc, "from", fromv, 1, 1, 1);
        msr_add_method(vm, rc, "wrap", "wrap", 16771, 2);
        obj_define_data(rc, "fromWeb", msr_fn(vm, "fromWeb", 16780, 2), 1, 1, 1);
        obj_define_data(rc, "toWeb", msr_fn(vm, "toWeb", 16781, 2), 1, 1, 1);
    }
    Value wv = get_property(vm, v_obj(mod), "Writable");
    if (!vm_stopped(vm) && wv.t == V_OBJ && wv.u.o) {
        Value wpv = get_property(vm, wv, "prototype");
        if (!vm_stopped(vm) && wpv.t == V_OBJ && wpv.u.o) wp = wpv.u.o;
        obj_define_data(wv.u.o, "fromWeb", msr_fn(vm, "fromWeb", 16790, 2), 1, 1, 1);
        obj_define_data(wv.u.o, "toWeb", msr_fn(vm, "toWeb", 16791, 1), 1, 1, 1);
        mdmn_gset(vm, "\001stream_Writable", wv);
    }
    Value dv = get_property(vm, v_obj(mod), "Duplex");
    if (!vm_stopped(vm) && dv.t == V_OBJ && dv.u.o) {
        dp = dv.u.o;
        Value fromv = get_property(vm, v_obj(rc), "from");
        if (!vm_stopped(vm) && fromv.t == V_OBJ) obj_define_data(dp, "from", fromv, 1, 1, 1);
        obj_define_data(dp, "fromWeb", msr_fn(vm, "fromWeb", 16780, 2), 1, 1, 1);
        obj_define_data(dp, "toWeb", msr_fn(vm, "toWeb", 16781, 1), 1, 1, 1);
    }
    Value tv = get_property(vm, v_obj(mod), "Transform");
    if (!vm_stopped(vm) && tv.t == V_OBJ && tv.u.o) {
        tp = tv.u.o;
        Value fromv = get_property(vm, v_obj(rc), "from");
        if (!vm_stopped(vm) && fromv.t == V_OBJ) obj_define_data(tp, "from", fromv, 1, 1, 1);
        Value pv = get_property(vm, v_obj(tp), "prototype");
        if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) {
            Obj *tpp = pv.u.o;
            if (!obj_find_prop(tpp, "_final")) msr_def(tpp, "_final", msr_fn(vm, "_final", 16752, 1));
            if (!obj_find_prop(tpp, "_transform")) msr_def(tpp, "_transform", msr_fn(vm, "_transform", 16751, 3));
            if (!obj_find_prop(tpp, "_write")) msr_def(tpp, "_write", msr_fn(vm, "_write", 16753, 3));
            if (!obj_find_prop(tpp, "_read")) msr_def(tpp, "_read", msr_fn(vm, "_read", 16717, 1));
        }
    }
    Value pv = get_property(vm, v_obj(mod), "PassThrough");
    if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) {
        pp = pv.u.o;
        Value pr = get_property(vm, v_obj(pp), "prototype");
        if (!vm_stopped(vm) && pr.t == V_OBJ && pr.u.o) {
            Obj *ppp = pr.u.o;
            if (!obj_find_prop(ppp, "_transform")) msr_def(ppp, "_transform", msr_fn(vm, "_transform", 16751, 3));
        }
    }
    if (rp) {
        if (!obj_find_prop(rp, "_undestroy")) msr_def(rp, "_undestroy", msr_fn(vm, "_undestroy", 16717, 0));
        if (!obj_find_prop(rp, "_destroy")) msr_def(rp, "_destroy", msr_fn(vm, "_destroy", 16719, 2));
        if (!obj_find_prop(rp, "_read")) msr_def(rp, "_read", msr_fn(vm, "_read", 16717, 1));
        msr_def(rp, "wrap", msr_fn(vm, "wrap", 16713, 1));
        msr_def(rp, "iterator", msr_fn(vm, "", 16711, 1));
        static const char *helper_names[] = {"drop","filter","flatMap","map","take","compose","every","forEach","reduce","toArray","some","find",NULL};
        static const int helper_lens[] = {1,2,2,2,1,2,1,2,3,1,1,2};
        for (int i = 0; helper_names[i]; i++)
            msr_def(rp, helper_names[i], msr_fn(vm, helper_names[i], 16712, helper_lens[i]));
        msr_def(rp, "Symbol.\037asyncIterator", msr_fn(vm, "[Symbol.asyncIterator]", 16711, 0));
    }
    if (wp && !obj_find_prop(wp, "pipe")) msr_def(wp, "pipe", msr_fn(vm, "pipe", 16718, 1));
    /* replace addAbortSignal with real implementation */
    obj_define_data(mod, "addAbortSignal", msr_fn(vm, "addAbortSignal", 16730, 2), 1, 1, 1);
    /* stream.promises: Node key order finished, pipeline */
    Value objs = get_property(vm, v_obj(mod), "promises");
    if (!vm_stopped(vm) && objs.t == V_OBJ && objs.u.o) {
        Obj *oldp = objs.u.o;
        Value fin = get_property(vm, v_obj(oldp), "finished");
        Value pip = get_property(vm, v_obj(oldp), "pipeline");
        if (!vm_stopped(vm) && fin.t == V_OBJ && pip.t == V_OBJ) {
            Obj *np = obj_new(OBJ_OBJECT);
            if (vm->object_proto) np->proto = vm->object_proto;
            obj_set(np, "finished", fin);
            obj_set(np, "pipeline", pip);
            obj_set(mod, "promises", v_obj(np));
        }
    }
}
static Value msr_static_wrap(VM *vm, int argc, Value *argv) {
    Value cv = env_get(vm->global, "\001stream_Readable");
    if (cv.t != V_OBJ || !value_is_callable_value(cv)) return v_undef();
    Value objv = call_value(vm, cv, v_undef(), 0, NULL);
    if (vm_stopped(vm) || objv.t != V_OBJ) return v_undef();
    return msr_proto_wrap(vm, objv, argc, argv);
}
