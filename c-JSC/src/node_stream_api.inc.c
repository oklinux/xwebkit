/* c-JSC Node compatibility: stream API surface layer (stream statics,
 * prototype getters/descriptors/key order, ReadableState/WritableState,
 * Stream prototype chain, Readable.from options.signal, finished validation,
 * stream.destroy/compose). Pure C99. Native mode 16800-16899. */
static Value msp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void msp_augment_stream(VM *vm, Obj *mod);
static Value msp_attach_from_signal(VM *vm, Value selfv, Obj *opts);

static int msp_remove_prop(Obj *o, const char *key) {
    if (!o) return 0;
    Prop **pp = &o->props;
    while (*pp) {
        Prop *p = *pp;
        if (!strcmp(p->key, key)) {
            *pp = p->next;
            free(p->key);
            free(p);
            return 1;
        }
        pp = &p->next;
    }
    return 0;
}
static void msp_reorder_props(Obj *o, const char *const *order) {
    if (!o) return;
    Prop *remain = o->props;
    o->props = NULL;
    Prop *tail = NULL;
    for (int i = 0; order && order[i]; i++) {
        Prop **pp = &remain;
        while (*pp && strcmp((*pp)->key, order[i])) pp = &(*pp)->next;
        if (!*pp) continue;
        Prop *p = *pp;
        *pp = p->next;
        p->next = NULL;
        if (tail) tail->next = p;
        else o->props = p;
        tail = p;
    }
    if (remain) {
        if (tail) tail->next = remain;
        else o->props = remain;
    }
}
static void msp_meta(Obj *f, const char *name, int len) {
    if (!f) return;
    msr_define_meta(f, name, len);
}
static void msp_display_meta(Obj *f, const char *name, int len) {
    if (!f) return;
    int hl = 0, hn = 0;
    for (Prop *p = f->props; p; p = p->next) {
        if (!strcmp(p->key, "length")) { p->val = v_num(len); p->enumerable = 0; p->accessor = 0; hl = 1; }
        else if (!strcmp(p->key, "name")) { p->val = v_str(name); p->enumerable = 0; p->accessor = 0; hn = 1; }
    }
    if (!hl) obj_define_data(f, "length", v_num(len), 0, 0, 1);
    if (!hn) obj_define_data(f, "name", v_str(name), 0, 0, 1);
}
static void msp_meth_meta(VM *vm, Obj *proto, const char *key, const char *name, int len) {
    if (!proto) return;
    Value v = get_property(vm, v_obj(proto), key);
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return; }
    if (v.t == V_OBJ && v.u.o) msp_display_meta(v.u.o, name, len);
}
static int msp_truthy(Value v) {
    if (v.t == V_BOOL) return v.u.b;
    if (v.t == V_NUM) return v.u.n != 0 && !isnan(v.u.n);
    if (v.t == V_STR) return v.u.s && v.u.s[0];
    if (v.t == V_NULL || v.t == V_UNDEF) return 0;
    return 1;
}
static Value msp_state_err(VM *vm, Obj *st) {
    Value e = v_undef();
    if (st) {
        e = get_property(vm, v_obj(st), "\001errored");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } e = v_undef(); }
    }
    if (e.t == V_UNDEF || e.t == V_NULL) return v_null();
    return e;
}
static Value msp_read_get(VM *vm, Value selfv, const char *key) {
    Obj *st = mods_state(vm, selfv);
    if (!st) return v_undef();
    int kind = mods_geti(vm, st, "\001kind", 0);
    int isR = kind == MODS_K_READABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH;
    int destroyed = mods_geti(vm, st, "\001destroyed", 0);
    int endedOut = mods_geti(vm, st, "\001endedOut", 0);
    if (!strcmp(key, "readable")) return v_bool(isR && !destroyed && !endedOut);
    if (!strcmp(key, "readableDidRead")) return v_bool(mods_geti(vm, st, "\001didRead", 0));
    if (!strcmp(key, "readableAborted")) return v_bool(destroyed && !endedOut);
    if (!strcmp(key, "readableHighWaterMark")) return v_num(mods_getn(vm, st, "\001highWaterMark", 65536));
    if (!strcmp(key, "readableBuffer")) {
        Obj *src = mods_chunks(vm, st);
        Obj *out = obj_new(OBJ_ARRAY);
        for (int i = 0; i < src->len; i++) array_push_raw(out, src->items[i]);
        return v_obj(out);
    }
    if (!strcmp(key, "readableFlowing")) {
        Value f = get_property(vm, v_obj(st), "\001flowing");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } f = v_undef(); }
        if (f.t == V_BOOL) return f;
        if (f.t == V_NUM) return v_bool(f.u.n != 0);
        return v_null();
    }
    if (!strcmp(key, "readableLength")) return v_num(mods_pending_bytes(vm, st));
    if (!strcmp(key, "readableObjectMode")) return v_bool(mods_geti(vm, st, "\001objMode", 0));
    if (!strcmp(key, "readableEncoding")) {
        Value enc = get_property(vm, v_obj(st), "\001encoding");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } enc = v_undef(); }
        if (enc.t == V_STR && enc.u.s && enc.u.s[0]) return enc;
        return v_null();
    }
    if (!strcmp(key, "errored")) return msp_state_err(vm, st);
    if (!strcmp(key, "closed")) return v_bool(mods_geti(vm, st, "\001closed", 0));
    if (!strcmp(key, "destroyed")) return v_bool(destroyed);
    if (!strcmp(key, "readableEnded")) return v_bool(endedOut);
    return v_undef();
}
static Value msp_write_get(VM *vm, Value selfv, const char *key) {
    Obj *st = mods_state(vm, selfv);
    if (!st) return v_undef();
    int kind = mods_geti(vm, st, "\001kind", 0);
    int isW = kind == MODS_K_WRITABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH;
    int destroyed = mods_geti(vm, st, "\001destroyed", 0);
    int endedIn = mods_geti(vm, st, "\001endedIn", 0);
    int finished = mods_geti(vm, st, "\001finished", 0);
    if (!strcmp(key, "writable")) return v_bool(isW && !destroyed && !endedIn && !finished);
    if (!strcmp(key, "writableFinished")) return v_bool(finished);
    if (!strcmp(key, "writableObjectMode")) return v_bool(mods_geti(vm, st, "\001objMode", 0));
    if (!strcmp(key, "writableBuffer")) return v_obj(obj_new(OBJ_ARRAY));
    if (!strcmp(key, "writableEnded")) return v_bool(endedIn);
    if (!strcmp(key, "writableNeedDrain")) return v_bool(0);
    if (!strcmp(key, "writableHighWaterMark")) return v_num(mods_getn(vm, st, "\001highWaterMark", 65536));
    if (!strcmp(key, "writableCorked")) return v_num(0);
    if (!strcmp(key, "writableLength")) return v_num(0);
    if (!strcmp(key, "writableAborted")) return v_bool(destroyed && !finished);
    if (!strcmp(key, "errored")) return msp_state_err(vm, st);
    if (!strcmp(key, "closed")) return v_bool(mods_geti(vm, st, "\001closed", 0));
    if (!strcmp(key, "destroyed")) return v_bool(destroyed);
    return v_undef();
}
static Value msp_access_get(VM *vm, Value selfv, Obj *fn, int is_w) {
    Obj *h = msr_ctx_of(fn);
    Value kv = msr_ctx_get(vm, h, "\001key");
    if (kv.t != V_STR || !kv.u.s) return v_undef();
    return is_w ? msp_write_get(vm, selfv, kv.u.s) : msp_read_get(vm, selfv, kv.u.s);
}
static Value msp_access_set(VM *vm, Value selfv, Obj *fn, int argc, Value *argv) {
    Obj *h = msr_ctx_of(fn);
    Value kv = msr_ctx_get(vm, h, "\001key");
    if (kv.t != V_STR || !kv.u.s) return v_undef();
    Obj *st = mods_state(vm, selfv);
    if (!st) return v_undef();
    Value val = argc > 0 ? argv[0] : v_undef();
    if (!strcmp(kv.u.s, "destroyed")) mods_seti(vm, st, "\001destroyed", msp_truthy(val));
    else if (!strcmp(kv.u.s, "readableFlowing")) {
        if (val.t == V_NULL || val.t == V_BOOL) obj_set(st, "\001flowing", val);
        else obj_set(st, "\001flowing", v_bool(msp_truthy(val)));
    }
    return v_undef();
}
static void msp_def_getter(VM *vm, Obj *proto, const char *key, double mode, int with_setter) {
    if (!proto || obj_find_prop(proto, key)) return;
    Value g = msr_helper_fn(vm, "get", mode, 0, "\001key", v_str(key), NULL, v_undef());
    Value s = with_setter ? msr_helper_fn(vm, "set", mode + 1, 1, "\001key", v_str(key), NULL, v_undef()) : v_undef();
    obj_define_accessor(proto, key, g, s);
    Prop *p = obj_find_prop(proto, key);
    if (p) { p->enumerable = 0; p->configurable = 0; p->accessor = 1; p->writable = 0; }
}

/* ---------------- ReadableState / WritableState ---------------- */
static Value msp_readable_state_ctor(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    Obj *o = obj_new(OBJ_OBJECT);
    Value cv = env_get(vm->global, "\001msp_rstate_proto");
    if (cv.t == V_OBJ && cv.u.o) o->proto = cv.u.o;
    double hwm = 65536;
    int objmode = 0;
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value om = get_property(vm, argv[0], "objectMode");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (msp_truthy(om)) objmode = 1;
        Value hw = get_property(vm, argv[0], "highWaterMark");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (hw.t == V_NUM && hw.u.n > 0) hwm = hw.u.n;
        else hwm = objmode ? 16 : 65536;
    } else hwm = objmode ? 16 : 65536;
    obj_set(o, "highWaterMark", v_num(hwm));
    obj_set(o, "buffer", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(o, "bufferIndex", v_num(0));
    obj_set(o, "length", v_num(0));
    obj_set(o, "pipes", v_null());
    obj_set(o, "awaitDrainWriters", v_null());
    obj_define_data(o, "\001objMode", v_bool(objmode), 1, 0, 1);
    return v_obj(o);
}
static Value msp_writable_state_ctor(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    Obj *o = obj_new(OBJ_OBJECT);
    Value cv = env_get(vm->global, "\001msp_wstate_proto");
    if (cv.t == V_OBJ && cv.u.o) o->proto = cv.u.o;
    double hwm = 65536;
    int objmode = 0;
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value om = get_property(vm, argv[0], "objectMode");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (msp_truthy(om)) objmode = 1;
        Value hw = get_property(vm, argv[0], "highWaterMark");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (hw.t == V_NUM && hw.u.n > 0) hwm = hw.u.n;
        else hwm = objmode ? 16 : 65536;
    } else hwm = objmode ? 16 : 65536;
    obj_set(o, "highWaterMark", v_num(hwm));
    obj_set(o, "buffer", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(o, "bufferIndex", v_num(0));
    obj_set(o, "length", v_num(0));
    return v_obj(o);
}

/* ---------------- Readable.prototype.push/read wrappers ---------------- */
static Value msp_push_wrap(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *st = mods_state(vm, thisv);
    if (st && mods_geti(vm, st, "\001flowing", 0)) obj_set(st, "\001didRead", v_bool(1));
    return mods_push_method(vm, thisv, argc, argv);
}
static Value msp_read_wrap(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *st = mods_state(vm, thisv);
    if (st) obj_set(st, "\001didRead", v_bool(1));
    return mods_read_impl(vm, thisv, argc, argv);
}

/* ---------------- finished ---------------- */
static void msp_throw_invalid_type(VM *vm, const char *argname, Value v) {
    char recv[160];
    if (v.t == V_UNDEF) snprintf(recv, sizeof(recv), "undefined");
    else if (v.t == V_NULL) snprintf(recv, sizeof(recv), "null");
    else if (v.t == V_BOOL) snprintf(recv, sizeof(recv), "type boolean (%s)", v.u.b ? "true" : "false");
    else if (v.t == V_NUM) {
        char nb[64]; snprintf(nb, sizeof(nb), "%.15g", v.u.n);
        snprintf(recv, sizeof(recv), "type number (%s)", nb);
    } else if (v.t == V_STR) snprintf(recv, sizeof(recv), "type string ('%s')", v.u.s ? v.u.s : "");
    else if (v.t == V_OBJ && v.u.o && (v.u.o->type == OBJ_FUNC || v.u.o->type == OBJ_NATIVE)) snprintf(recv, sizeof(recv), "function ");
    else if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY) snprintf(recv, sizeof(recv), "an instance of Array");
    else snprintf(recv, sizeof(recv), "an instance of Object");
    char msg[300];
    snprintf(msg, sizeof(msg), "The \"%s\" argument must be %s. Received %s", argname,
        (!strcmp(argname, "options") ? "of type object" : "of type function"), recv);
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
}
static void msp_finished_detach(VM *vm, Obj *h) {
    if (!h) return;
    Value stream = msr_ctx_get(vm, h, "\001stream");
    const char *evs[4] = {"end", "finish", "close", "error"};
    const char *keys[4] = {"\001l_end", "\001l_finish", "\001l_close", "\001l_error"};
    for (int i = 0; i < 4; i++) {
        Value f = msr_ctx_get(vm, h, keys[i]);
        if (f.t == V_OBJ) { msr_listen(vm, stream, evs[i], f, 0); obj_set(h, keys[i], v_undef()); }
    }
    Value sig = msr_ctx_get(vm, h, "\001signal");
    Value l = msr_ctx_get(vm, h, "\001l_abort");
    if (sig.t == V_OBJ && sig.u.o && l.t == V_OBJ && l.u.o) {
        Value rem = get_property(vm, sig, "removeEventListener");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (value_is_callable_value(rem)) {
            Value args[2]; args[0] = v_str("abort"); args[1] = l;
            call_value(vm, rem, sig, 2, args);
            if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        obj_set(h, "\001l_abort", v_undef());
    }
}
static Value msp_finished_invoke(VM *vm, Obj *h, int is_err, Value err) {
    if (!h) return v_undef();
    Value done = msr_ctx_get(vm, h, "\001done");
    if (done.t == V_OBJ && done.u.o) {
        Value called = get_property(vm, done, "called");
        if (!vm_stopped(vm) && called.t == V_BOOL && called.u.b) return v_undef();
        obj_set(done.u.o, "called", v_bool(1));
    }
    msp_finished_detach(vm, h);
    Value cb = msr_ctx_get(vm, h, "\001cb");
    if (!value_is_callable_value(cb) || vm_stopped(vm)) return v_undef();
    Value a = is_err ? err : v_undef();
    call_value(vm, cb, v_undef(), 1, &a);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return v_undef();
}
static Value msp_finished_impl(VM *vm, int argc, Value *argv) {
    Value stream = argc > 0 ? argv[0] : v_undef();
    Value cb = argc > 1 ? argv[1] : v_undef();
    Value opts = argc > 2 ? argv[2] : v_undef();
    if (!value_is_callable_value(cb)) { msp_throw_invalid_type(vm, "callback", cb); return v_undef(); }
    if (opts.t != V_UNDEF && opts.t != V_NULL && (opts.t != V_OBJ || !opts.u.o)) {
        msp_throw_invalid_type(vm, "options", opts); return v_undef();
    }
    if (stream.t != V_OBJ || !stream.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an instance of Stream.");
        return v_undef();
    }
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "\001cb", cb);
    obj_set(h, "\001stream", stream);
    Obj *done = obj_new(OBJ_OBJECT);
    obj_set(done, "called", v_bool(0));
    obj_set(h, "\001done", v_obj(done));
    Value ev_end = msr_helper_fn(vm, "eosEnd", 16860, 0, "\001h", v_obj(h), NULL, v_undef());
    Value ev_err = msr_helper_fn(vm, "eosError", 16861, 1, "\001h", v_obj(h), NULL, v_undef());
    obj_set(h, "\001l_end", ev_end);
    obj_set(h, "\001l_finish", ev_end);
    obj_set(h, "\001l_close", ev_end);
    obj_set(h, "\001l_error", ev_err);
    msr_listen(vm, stream, "end", ev_end, 1);
    msr_listen(vm, stream, "finish", ev_end, 1);
    msr_listen(vm, stream, "close", ev_end, 1);
    msr_listen(vm, stream, "error", ev_err, 1);
    if (opts.t == V_OBJ && opts.u.o) {
        Value sig = get_property(vm, opts, "signal");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } sig = v_undef(); }
        if (sig.t != V_UNDEF && sig.t != V_NULL) {
            if (sig.t != V_OBJ || !sig.u.o) {
                msp_throw_invalid_type(vm, "signal", sig); return v_undef();
            }
            obj_set(h, "\001signal", sig);
            Value aborted = get_property(vm, sig, "aborted");
            if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } aborted = v_undef(); }
            if (aborted.t == V_BOOL && aborted.u.b) {
                Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
                return msp_finished_invoke(vm, h, 1, err);
            }
            Value add = get_property(vm, sig, "addEventListener");
            if (!vm_stopped(vm) && value_is_callable_value(add)) {
                Value ab = msr_helper_fn(vm, "eosAbort", 16862, 0, "\001h", v_obj(h), NULL, v_undef());
                obj_set(h, "\001l_abort", ab);
                Value args[2]; args[0] = v_str("abort"); args[1] = ab;
                call_value(vm, add, sig, 2, args);
                if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
            }
        }
    }
    return msr_helper_fn(vm, "cleanup", 16863, 0, "\001h", v_obj(h), NULL, v_undef());
}
/* ---------------- stream.compose ---------------- */
static Obj *msp_get_proto(VM *vm, const char *global_key) {
    Value v = env_get(vm->global, global_key);
    if (v.t == V_OBJ && v.u.o) return v.u.o;
    return NULL;
}
static Value msp_compose_impl(VM *vm, int argc, Value *argv, int with_this, Value thisv) {
    Obj *streams = obj_new(OBJ_ARRAY);
    if (with_this) {
        if (thisv.t != V_OBJ || !thisv.u.o) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an object");
            return v_undef();
        }
        array_push_raw(streams, thisv);
    }
    for (int i = 0; i < argc; i++) {
        if (argv[i].t == V_OBJ && argv[i].u.o && argv[i].u.o->type == OBJ_ARRAY) {
            for (int j = 0; j < argv[i].u.o->len; j++) {
                if (argv[i].u.o->items[j].t == V_OBJ && argv[i].u.o->items[j].u.o) array_push_raw(streams, argv[i].u.o->items[j]);
                else { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"streams\" argument must contain stream objects"); return v_undef(); }
            }
        } else if (argv[i].t == V_OBJ && argv[i].u.o) array_push_raw(streams, argv[i]);
        else {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an object");
            return v_undef();
        }
    }
    if (streams->len == 0) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"streams\" argument must contain at least one stream");
        return v_undef();
    }
    if (streams->len == 1) return streams->items[0];
    /* chain: streams[0] .. streams[n-1] via pipe; wrapper Duplex forwards
     * writes to first and exposes last as its readable side. */
    Value first = streams->items[0];
    Value last = streams->items[streams->len - 1];
    Obj *dp = msp_get_proto(vm, "\001stream_Duplex_proto");
    Obj *self = obj_new(OBJ_OBJECT);
    if (dp) self->proto = dp;
    else if (vm->object_proto) self->proto = vm->object_proto;
    Value selfv = v_obj(self);
    Obj *st = mods_state_new(vm, selfv, MODS_K_DUPLEX);
    Obj *lst = mods_state(vm, last);
    int om = lst ? mods_geti(vm, lst, "\001objMode", 0) : 0;
    Obj *fst = mods_state(vm, first);
    if (!om && fst) om = mods_geti(vm, fst, "\001objMode", 0);
    mods_seti(vm, st, "\001objMode", om);
    if (lst) obj_set(st, "\001highWaterMark", v_num(mods_getn(vm, lst, "\001highWaterMark", 16384)));
    Value hw = msr_helper_fn(vm, "_write", 16870, 3, "\001self", selfv, "\001streams", v_obj(streams));
    obj_set(msr_ctx_of(hw.t == V_OBJ ? hw.u.o : NULL), "\001first", first);
    obj_set(self, "_write", hw);
    Value hf = msr_helper_fn(vm, "_final", 16871, 1, "\001first", first, NULL, v_undef());
    obj_set(self, "_final", hf);
    Value hd = msr_helper_fn(vm, "_destroy", 16872, 2, "\001streams", v_obj(streams), NULL, v_undef());
    obj_set(self, "_destroy", hd);
    Value hr = msr_helper_fn(vm, "_read", 16877, 1, "\001self", selfv, NULL, v_undef());
    obj_set(self, "_read", hr);
    Value onData = msr_helper_fn(vm, "composeData", 16873, 1, "\001self", selfv, NULL, v_undef());
    Value onEnd = msr_helper_fn(vm, "composeEnd", 16874, 0, "\001self", selfv, NULL, v_undef());
    Value onErr = msr_helper_fn(vm, "composeError", 16875, 1, "\001self", selfv, NULL, v_undef());
    msr_listen(vm, last, "data", onData, 1);
    msr_listen(vm, last, "end", onEnd, 1);
    for (int i = 0; i < streams->len; i++) {
        Value sv = streams->items[i];
        if (sv.t != V_OBJ) continue;
        msr_listen(vm, sv, "error", onErr, 1);
        if (i + 1 < streams->len) {
            Value dst = streams->items[i + 1];
            msr_stream_op(vm, sv, "pipe", 1, &dst, NULL);
            if (vm_stopped(vm)) return v_undef();
        }
    }
    return selfv;
}
static Value msp_compose_module(VM *vm, int argc, Value *argv) {
    return msp_compose_impl(vm, argc, argv, 0, v_undef());
}
static Value msp_compose_proto(VM *vm, Value thisv, int argc, Value *argv) {
    /* Readable.prototype.compose(stream, options?) equivalent to compose(this, stream) */
    return msp_compose_impl(vm, argc > 0 ? 1 : 0, argv, 1, thisv);
}

/* ---------------- from options.signal ---------------- */
static Value msp_attach_from_signal(VM *vm, Value selfv, Obj *opts) {
    if (!opts) return selfv;
    Value sv = get_property(vm, v_obj(opts), "signal");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return selfv; }
    if (sv.t == V_UNDEF || sv.t == V_NULL) return selfv;
    if (sv.t != V_OBJ || !sv.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"signal\" argument must be an instance of AbortSignal.");
        return v_undef();
    }
    Value av = get_property(vm, sv, "aborted");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } av = v_undef(); }
    if (av.t == V_BOOL && av.u.b) {
        Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
        Obj *st = mods_state(vm, selfv);
        if (st) obj_set(st, "\001errored", err);
        Value a = err;
        mods_destroy_impl(vm, selfv, 1, &a);
        return selfv;
    }
    Value add = get_property(vm, sv, "addEventListener");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } add = v_undef(); }
    if (value_is_callable_value(add)) {
        Value h = msr_helper_fn(vm, "fromAbort", 16865, 0, "\001self", selfv, NULL, v_undef());
        Value args[2]; args[0] = v_str("abort"); args[1] = h;
        call_value(vm, add, sv, 2, args);
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    }
    return selfv;
}

/* ---------------- native dispatch ---------------- */
static Value msp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    Obj *h = msr_ctx_of(fn);
    if (mode == 16801) return msp_access_get(vm, thisv, fn, 0);
    if (mode == 16802) return msp_access_set(vm, thisv, fn, argc, argv);
    if (mode == 16803) return msp_access_get(vm, thisv, fn, 1);
    if (mode == 16804) return msp_access_set(vm, thisv, fn, argc, argv);
    if (mode == 16810) return msp_push_wrap(vm, thisv, argc, argv);
    if (mode == 16811) return msp_read_wrap(vm, thisv, argc, argv);
    if (mode == 16812) return v_undef();
    if (mode == 16813) {
        if (argc > 2 && value_is_callable_value(argv[2])) {
            Value err = modx_make_error(vm, "Error", "The _write() method is not implemented", "ERR_METHOD_NOT_IMPLEMENTED");
            Value a = err;
            call_value(vm, argv[2], v_undef(), 1, &a);
            if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        return v_undef();
    }
    if (mode == 16814) {
        if (argc > 1 && value_is_callable_value(argv[1])) {
            Value a = v_null();
            call_value(vm, argv[1], v_undef(), 1, &a);
            if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        return v_undef();
    }
    if (mode == 16815) {
        Value err = argc > 0 ? argv[0] : v_undef();
        if (argc > 1 && value_is_callable_value(argv[1])) {
            Value a = (err.t == V_UNDEF || err.t == V_NULL) ? v_null() : err;
            call_value(vm, argv[1], v_undef(), 1, &a);
            if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        return v_undef();
    }
    if (mode == 16820) { /* stream.destroy(stream, error) */
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) {
            char msg[160];
            if (argc < 1) snprintf(msg, sizeof(msg), "Cannot create property 'Symbol(nodejs.stream.destroyed)' on undefined");
            else {
                char *s = value_to_cstring(vm, value_to_string(vm, argv[0]));
                if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; s = NULL; }
                snprintf(msg, sizeof(msg), "Cannot create property 'Symbol(nodejs.stream.destroyed)' on %s '%s'",
                    argv[0].t == V_NUM ? "number" : argv[0].t == V_STR ? "string" : "value", s ? s : "");
                free(s);
            }
            vm_throw_type(vm, msg);
            return v_undef();
        }
        Value stream = argv[0];
        Value err = argc > 1 ? argv[1] : v_undef();
        if (err.t == V_UNDEF || err.t == V_NULL) {
            err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
        }
        Obj *st = mods_state(vm, stream);
        if (st) obj_set(st, "\001errored", err);
        Value a = err;
        mods_destroy_impl(vm, stream, 1, &a);
        return v_undef();
    }
    if (mode == 16821) return msp_compose_module(vm, argc, argv);
    if (mode == 16830) return msp_readable_state_ctor(vm, thisv, argc, argv);
    if (mode == 16831) return msp_writable_state_ctor(vm, thisv, argc, argv);
    if (mode == 16832) {
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_ARRAY && argv[0].u.o->len > 0) return argv[0].u.o->items[0];
        return v_undef();
    }
    if (mode == 16833) { /* setDefaultHighWaterMark(isObjectMode, value) */
        int is_obj = (argc > 0 && msp_truthy(argv[0])) ? 1 : 0;
        if (argc < 2 || argv[1].t != V_NUM) {
            char msg[300]; char recv[120];
            if (argc < 2) snprintf(recv, sizeof(recv), "undefined");
            else if (argv[1].t == V_STR) snprintf(recv, sizeof(recv), "type string ('%s')", argv[1].u.s ? argv[1].u.s : "");
            else if (argv[1].t == V_BOOL) snprintf(recv, sizeof(recv), "type boolean (%s)", argv[1].u.b ? "true" : "false");
            else if (argv[1].t == V_NULL) snprintf(recv, sizeof(recv), "null");
            else snprintf(recv, sizeof(recv), "an instance of Object");
            snprintf(msg, sizeof(msg), "The \"value\" argument must be of type number. Received %s", recv);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
        double d = argv[1].u.n;
        if (!(d >= 0 && d <= 9007199254740991.0) || d != (double)(long long)d) {
            char msg[220];
            snprintf(msg, sizeof(msg), "The value of \"value\" is out of range. It must be >= 0 && <= 9007199254740991. Received %.15g", d);
            modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
            return v_undef();
        }
        if (is_obj) msx_hwm_object = (int)d; else msx_hwm_byte = (int)d;
        return v_undef();
    }
    if (mode == 16834) {
        int om = (argc > 0 && argv[0].t == V_BOOL) ? (argv[0].u.b ? 1 : 0) : 0;
        return v_num(om ? msx_hwm_object : msx_hwm_byte);
    }
    if (mode == 16835) return msp_finished_impl(vm, argc, argv);
    if (mode == 16842) return msp_compose_proto(vm, thisv, argc, argv);
    if (mode == 16844) {
        Value om = (thisv.t == V_OBJ && thisv.u.o) ? get_property(vm, thisv, "\001objMode") : v_undef();
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_bool(0); }
        if (om.t == V_BOOL) return om;
        if (om.t == V_NUM) return v_bool(om.u.n != 0);
        return v_bool(0);
    }
    if (mode == 16845) {
        if (thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "\001objMode", v_bool(argc > 0 ? msp_truthy(argv[0]) : 0));
        return v_undef();
    }
    if (mode == 16825) {
        Value fr = env_get(vm->global, "\001msp_readable_from");
        if (fr.t == V_OBJ && value_is_callable_value(fr)) {
            Value a = argc > 0 ? argv[0] : v_undef();
            return call_value(vm, fr, v_undef(), 1, &a);
        }
        return v_undef();
    }
    if (mode >= 16860 && mode <= 16863) {
        if (mode == 16860) {
            Value hv = msr_ctx_get(vm, h, "\001h");
            return (hv.t == V_OBJ && hv.u.o) ? msp_finished_invoke(vm, hv.u.o, 0, v_undef()) : v_undef();
        }
        if (mode == 16861) {
            Value hv = msr_ctx_get(vm, h, "\001h");
            return (hv.t == V_OBJ && hv.u.o) ? msp_finished_invoke(vm, hv.u.o, 1, argc > 0 ? argv[0] : v_str("error")) : v_undef();
        }
        if (mode == 16862) {
            Value hv = msr_ctx_get(vm, h, "\001h");
            if (hv.t == V_OBJ && hv.u.o) {
                Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
                msp_finished_invoke(vm, hv.u.o, 1, err);
            }
            return v_undef();
        }
        if (mode == 16863) {
            Value hv = msr_ctx_get(vm, h, "\001h");
            if (hv.t == V_OBJ && hv.u.o) {
                Value done = msr_ctx_get(vm, hv.u.o, "\001done");
                if (done.t == V_OBJ && done.u.o) obj_set(done.u.o, "called", v_bool(1));
                msp_finished_detach(vm, hv.u.o);
            }
            return v_undef();
        }
    }
    if (mode == 16865) {
        Value selfv = msr_ctx_get(vm, h, "\001self");
        if (selfv.t == V_OBJ && selfv.u.o) {
            Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
            Obj *st = mods_state(vm, selfv);
            if (st) obj_set(st, "\001errored", err);
            Value a = err;
            mods_destroy_impl(vm, selfv, 1, &a);
        }
        return v_undef();
    }
    if (mode == 16870) { /* compose _write */
        Value first = h ? msr_ctx_get(vm, h, "\001first") : v_undef();
        if (first.t != V_OBJ) return v_bool(0);
        Value chunk = argc > 0 ? argv[0] : v_undef();
        Value cb = v_undef();
        for (int i = argc - 1; i >= 1; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
        Value wr = get_property(vm, first, "write");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (value_is_callable_value(wr)) {
            Value wargs[2]; wargs[0] = chunk; wargs[1] = cb;
            int wn = value_is_callable_value(cb) ? 2 : 1;
            return call_value(vm, wr, first, wn, wargs);
        }
        return v_bool(0);
    }
    if (mode == 16871) { /* compose _final */
        Value first = h ? msr_ctx_get(vm, h, "\001first") : v_undef();
        if (first.t == V_OBJ) {
            Value en = get_property(vm, first, "end");
            if (!vm_stopped(vm) && value_is_callable_value(en)) call_value(vm, en, first, 0, NULL);
            if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        if (argc > 0 && value_is_callable_value(argv[0])) {
            Value a = v_null();
            call_value(vm, argv[0], v_undef(), 1, &a);
            if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        return v_undef();
    }
    if (mode == 16872) { /* compose _destroy */
        Value sv = h ? msr_ctx_get(vm, h, "\001streams") : v_undef();
        if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < sv.u.o->len; i++) {
                Value s = sv.u.o->items[i];
                if (s.t != V_OBJ || !s.u.o) continue;
                Value d = get_property(vm, s, "destroy");
                if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } continue; }
                if (value_is_callable_value(d)) call_value(vm, d, s, 0, NULL);
                if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
            }
        }
        if (argc > 1 && value_is_callable_value(argv[1])) {
            Value a = v_null();
            call_value(vm, argv[1], v_undef(), 1, &a);
            if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        return v_undef();
    }
    if (mode == 16873) { /* compose last data */
        Value selfv = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
        if (selfv.t == V_OBJ && selfv.u.o && argc > 0) {
            mods_push_method(vm, selfv, 1, &argv[0]);
            Obj *st = mods_state(vm, selfv);
            if (st) obj_set(st, "\001didRead", v_bool(1));
        }
        return v_undef();
    }
    if (mode == 16874) {
        Value selfv = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
        if (selfv.t == V_OBJ && selfv.u.o) {
            Value n = v_null();
            mods_push_method(vm, selfv, 1, &n);
        }
        return v_undef();
    }
    if (mode == 16875) {
        Value selfv = h ? msr_ctx_get(vm, h, "\001self") : v_undef();
        if (selfv.t == V_OBJ && selfv.u.o) {
            Value err = argc > 0 ? argv[0] : v_str("compose error");
            Obj *st = mods_state(vm, selfv);
            if (st) obj_set(st, "\001errored", err);
            Value a = err;
            mods_destroy_impl(vm, selfv, 1, &a);
        }
        return v_undef();
    }
    if (mode == 16877) return v_undef();
    if (mode == 16882) { /* stream.promises getter */
        Value pv = env_get(vm->global, "\001msp_promises");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return v_undef(); }
        return pv;
    }
    if (mode == 16880) { /* Stream.prototype.pipe */
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            Value dest = argv[0];
            Value datafn = msr_helper_fn(vm, "pipeData", 4302, 1, "\001dest", dest, NULL, v_undef());
            Value endfn = msr_helper_fn(vm, "pipeEnd", 4303, 0, "\001dest", dest, NULL, v_undef());
            msr_listen(vm, thisv, "data", datafn, 1);
            msr_listen(vm, thisv, "end", endfn, 1);
            return dest;
        }
        return v_undef();
    }
    if (mode == 16881) {
        return modn_events_method(vm, thisv, argc, argv, 4001, "eventNames");
    }
    return v_undef();
}

static void msp_reexport(VM *vm, Obj *proto, const char *key, const char *fname, double mode, int len) {
    if (!proto) return;
    Value f = msr_fn(vm, fname, mode, len);
    obj_set(proto, key, f);
    Prop *p = obj_find_prop(proto, key);
    if (p) { p->enumerable = 1; p->writable = 1; p->configurable = 1; p->accessor = 0; }
}

static void msp_augment_stream(VM *vm, Obj *mod) {
    if (!mod) return;
    Value rv = get_property(vm, v_obj(mod), "Readable");
    Value wv = get_property(vm, v_obj(mod), "Writable");
    Value dv = get_property(vm, v_obj(mod), "Duplex");
    Value tv = get_property(vm, v_obj(mod), "Transform");
    Value stv = get_property(vm, v_obj(mod), "Stream");
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return; }
    Obj *rc = (rv.t == V_OBJ && rv.u.o) ? rv.u.o : NULL;
    Obj *wc = (wv.t == V_OBJ && wv.u.o) ? wv.u.o : NULL;
    Obj *dc = (dv.t == V_OBJ && dv.u.o) ? dv.u.o : NULL;
    Obj *tc = (tv.t == V_OBJ && tv.u.o) ? tv.u.o : NULL;
    Obj *sc = (stv.t == V_OBJ && stv.u.o) ? stv.u.o : NULL;
    Obj *rp = NULL, *wp = NULL, *dp = NULL, *tp = NULL, *pp = NULL, *sp = NULL;
    if (rc) { Value p = get_property(vm, v_obj(rc), "prototype"); if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) rp = p.u.o; }
    if (wc) { Value p = get_property(vm, v_obj(wc), "prototype"); if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) wp = p.u.o; }
    if (dc) { Value p = get_property(vm, v_obj(dc), "prototype"); if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) dp = p.u.o; }
    if (tc) { Value p = get_property(vm, v_obj(tc), "prototype"); if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) tp = p.u.o; }
    if (sc) { Value p = get_property(vm, v_obj(sc), "prototype"); if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) sp = p.u.o; }
    Value ppv = get_property(vm, v_obj(mod), "PassThrough");
    if (!vm_stopped(vm) && ppv.t == V_OBJ && ppv.u.o) {
        Value p = get_property(vm, ppv, "prototype");
        if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) pp = p.u.o;
    }
    if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } return; }
    if (dp) env_define(vm->global, "\001stream_Duplex_proto", v_obj(dp));

    /* --- Stream base prototype chain: Readable/Writable -> Stream -> EventEmitter --- */
    if (sp && rp) {
        Obj *ee_proto = rp->proto;
        sp->proto = ee_proto;
        rp->proto = sp;
        if (wp) wp->proto = sp;
        if (!obj_find_prop(sp, "pipe")) msp_reexport(vm, sp, "pipe", "", 16880, 2);
        if (!obj_find_prop(sp, "eventNames")) msp_reexport(vm, sp, "eventNames", "eventNames", 16881, 0);
        {
            Prop *cp = obj_find_prop(sp, "constructor");
            if (cp) { cp->enumerable = 0; cp->writable = 1; cp->configurable = 1; cp->accessor = 0; }
        }
        static const char *const sp_order[] = {"constructor", "pipe", "eventNames", NULL};
        msp_reorder_props(sp, sp_order);
    }

    /* --- statics --- */
    if (rc) {
        Value rs = msr_fn(vm, "ReadableState", 16830, 3);
        Obj *rsp = obj_new(OBJ_OBJECT);
        if (vm->object_proto) rsp->proto = vm->object_proto;
        obj_set(rsp, "constructor", rs);
        Prop *cp = obj_find_prop(rsp, "constructor");
        if (cp) cp->enumerable = 0;
        static const char *const rs_keys[] = {"objectMode", "ended", "endEmitted", "reading", "constructed", "sync", "needReadable", "emittedReadable",
            "readableListening", "resumeScheduled", "errorEmitted", "emitClose", "autoDestroy", "destroyed", "closed", "closeEmitted",
            "multiAwaitDrain", "readingMore", "dataEmitted", "errored", "defaultEncoding", "decoder", "encoding", "flowing", "pipesCount", "paused", NULL};
        for (int i = 0; rs_keys[i]; i++) obj_set(rsp, rs_keys[i], v_undef());
        obj_set(rsp, "defaultEncoding", v_str("utf8"));
        {
            Value g = msr_fn(vm, "get", 16844, 0);
            Value stn = msr_fn(vm, "set", 16845, 1);
            obj_define_accessor(rsp, "objectMode", g, stn);
            Prop *op = obj_find_prop(rsp, "objectMode");
            if (op) { op->enumerable = 0; op->configurable = 0; }
        }
        env_define(vm->global, "\001msp_rstate_proto", v_obj(rsp));
        if (rs.t == V_OBJ && rs.u.o) obj_set(rs.u.o, "prototype", v_obj(rsp));
        if (rs.t == V_OBJ && rs.u.o) {
            Prop *pp2 = obj_find_prop(rs.u.o, "prototype");
            if (pp2) { pp2->enumerable = 0; pp2->writable = 0; pp2->configurable = 0; }
        }
        obj_set(rc, "ReadableState", rs);
        Value fl = msr_fn(vm, "fromList", 16832, 2);
        obj_set(rc, "_fromList", fl);
        Value fv = get_property(vm, v_obj(rc), "from");
        if (fv.t == V_OBJ && fv.u.o) {
            msp_meta(fv.u.o, "", 2);
            env_define(vm->global, "\001msp_readable_from", fv);
        }
        Value fw = get_property(vm, v_obj(rc), "fromWeb");
        if (fw.t == V_OBJ && fw.u.o) msp_meta(fw.u.o, "", 2);
        Value tw = get_property(vm, v_obj(rc), "toWeb");
        if (tw.t == V_OBJ && tw.u.o) msp_meta(tw.u.o, "", 2);
        Value wrpv = get_property(vm, v_obj(rc), "wrap");
        if (wrpv.t == V_OBJ && wrpv.u.o) msp_meta(wrpv.u.o, "", 2);
        static const char *const rc_order[] = {"length", "name", "prototype", "ReadableState", "_fromList", "from", "fromWeb", "toWeb", "wrap", NULL};
        msp_reorder_props(rc, rc_order);
    }
    if (wc) {
        Value ws = msr_fn(vm, "WritableState", 16831, 3);
        Obj *wsp = obj_new(OBJ_OBJECT);
        if (vm->object_proto) wsp->proto = vm->object_proto;
        obj_set(wsp, "constructor", ws);
        Prop *cp = obj_find_prop(wsp, "constructor");
        if (cp) cp->enumerable = 0;
        static const char *const ws_keys[] = {"objectMode", "finalCalled", "needDrain", "ending", "ended", "finished", "destroyed", "decodeStrings",
            "writing", "sync", "bufferProcessing", "constructed", "prefinished", "errorEmitted", "emitClose", "autoDestroy", "closed",
            "closeEmitted", "allBuffers", "allNoop", "errored", "writable", "defaultEncoding", "writecb", "afterWriteTickInfo", "buffered",
            "getBuffer", "bufferedRequestCount", NULL};
        for (int i = 0; ws_keys[i]; i++) obj_set(wsp, ws_keys[i], v_undef());
        obj_set(wsp, "decodeStrings", v_bool(1));
        obj_set(wsp, "defaultEncoding", v_str("utf8"));
        obj_set(wsp, "allBuffers", v_bool(1));
        obj_set(wsp, "allNoop", v_bool(1));
        obj_set(wsp, "writable", v_bool(1));
        {
            Value g = msr_fn(vm, "get", 16844, 0);
            Value stn = msr_fn(vm, "set", 16845, 1);
            obj_define_accessor(wsp, "objectMode", g, stn);
            Prop *op = obj_find_prop(wsp, "objectMode");
            if (op) { op->enumerable = 0; op->configurable = 0; }
        }
        env_define(vm->global, "\001msp_wstate_proto", v_obj(wsp));
        if (ws.t == V_OBJ && ws.u.o) obj_set(ws.u.o, "prototype", v_obj(wsp));
        if (ws.t == V_OBJ && ws.u.o) {
            Prop *pp2 = obj_find_prop(ws.u.o, "prototype");
            if (pp2) { pp2->enumerable = 0; pp2->writable = 0; pp2->configurable = 0; }
        }
        obj_set(wc, "WritableState", ws);
        Value fw = get_property(vm, v_obj(wc), "fromWeb");
        if (fw.t == V_OBJ && fw.u.o) msp_meta(fw.u.o, "", 2);
        Value tw = get_property(vm, v_obj(wc), "toWeb");
        if (tw.t == V_OBJ && tw.u.o) msp_meta(tw.u.o, "", 1);
        static const char *const wc_order[] = {"length", "name", "prototype", "WritableState", "fromWeb", "toWeb", NULL};
        msp_reorder_props(wc, wc_order);
    }
    if (dc && rc && wc) {
        Value fv = msr_fn(vm, "", 16825, 1);
        obj_set(dc, "from", fv);
        Value fw = get_property(vm, v_obj(dc), "fromWeb");
        if (fw.t == V_OBJ && fw.u.o) msp_meta(fw.u.o, "", 2);
        Value tw = get_property(vm, v_obj(dc), "toWeb");
        if (tw.t == V_OBJ && tw.u.o) msp_meta(tw.u.o, "", 1);
        static const char *const dc_order[] = {"length", "name", "prototype", "fromWeb", "toWeb", "from", NULL};
        msp_reorder_props(dc, dc_order);
    }
    if (tc && rc) {
        /* preserve previously exposed Transform.from (w286) even though Node
         * does not list it as an own static; keep interface non-regressing. */
        Value f = get_property(vm, v_obj(rc), "from");
        if (!vm_stopped(vm) && f.t == V_OBJ) {
            obj_set(tc, "from", f);
            static const char *const tc_order[] = {"length", "name", "prototype", "from", NULL};
            msp_reorder_props(tc, tc_order);
        }
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    }
    /* module statics/methods names & lengths */
    /* fix static functions in module */
    {
        Value v;
        v = get_property(vm, v_obj(mod), "destroy");
        if (v.t == V_OBJ && v.u.o) msp_meta(v.u.o, "destroyer", 2);
        v = get_property(vm, v_obj(mod), "compose");
        if (v.t == V_OBJ && v.u.o) msp_meta(v.u.o, "compose", 0);
        v = get_property(vm, v_obj(mod), "setDefaultHighWaterMark");
        if (v.t == V_OBJ && v.u.o) msp_meta(v.u.o, "setDefaultHighWaterMark", 2);
        v = get_property(vm, v_obj(mod), "finished");
        if (v.t == V_OBJ && v.u.o) msp_meta(v.u.o, "eos", 3);
        v = get_property(vm, v_obj(mod), "pipeline");
        if (v.t == V_OBJ && v.u.o) msp_meta(v.u.o, "pipeline", 0);
        Value objs = get_property(vm, v_obj(mod), "promises");
        if (!vm_stopped(vm) && objs.t == V_OBJ && objs.u.o) {
            Value pv = get_property(vm, objs, "pipeline");
            if (pv.t == V_OBJ && pv.u.o) msp_meta(pv.u.o, "pipeline", 0);
        }
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        v = get_property(vm, v_obj(mod), "_isArrayBufferView");
        if (!vm_stopped(vm) && v.t == V_OBJ && v.u.o) msp_display_meta(v.u.o, "isView", 1);
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        v = get_property(vm, v_obj(mod), "_isUint8Array");
        if (!vm_stopped(vm) && v.t == V_OBJ && v.u.o) msp_display_meta(v.u.o, "isUint8Array", 1);
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    }
    /* promises is a getter on the Stream module object in Node */
    {
        Value promv = get_property(vm, v_obj(mod), "promises");
        if (!vm_stopped(vm) && promv.t == V_OBJ && promv.u.o) {
            env_define(vm->global, "\001msp_promises", promv);
            Value pg = modn_new_fn("get", 16882);
            if (pg.t == V_OBJ && pg.u.o) msp_display_meta(pg.u.o, "get", 0);
            obj_define_accessor(mod, "promises", pg, v_undef());
            Prop *pp = obj_find_prop(mod, "promises");
            if (pp) { pp->enumerable = 1; pp->configurable = 1; }
        }
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    }
    /* replace module helpers with richer implementations while keeping key order */
    obj_set(mod, "destroy", msr_fn(vm, "destroyer", 16820, 2));
    obj_set(mod, "compose", msr_fn(vm, "compose", 16821, 0));
    obj_set(mod, "setDefaultHighWaterMark", msr_fn(vm, "setDefaultHighWaterMark", 16833, 2));
    obj_set(mod, "getDefaultHighWaterMark", msr_fn(vm, "getDefaultHighWaterMark", 16834, 1));
    obj_set(mod, "finished", msr_fn(vm, "eos", 16835, 3));

    /* --- getters on prototypes --- */
    if (rp) {
        static const char *const rget[] = {"readable", "readableDidRead", "readableAborted", "readableHighWaterMark", "readableBuffer",
            "readableFlowing", "readableLength", "readableObjectMode", "readableEncoding", "errored", "closed", "destroyed", "readableEnded", NULL};
        for (int i = 0; rget[i]; i++) {
            int setter = (!strcmp(rget[i], "readable") || !strcmp(rget[i], "readableFlowing") || !strcmp(rget[i], "destroyed"));
            msp_def_getter(vm, rp, rget[i], 16801, setter);
        }
        /* replace push/read with didRead-aware wrappers */
        msp_reexport(vm, rp, "push", "", 16810, 2);
        msp_reexport(vm, rp, "read", "", 16811, 1);
        msp_reexport(vm, rp, "compose", "compose", 16842, 2);
        /* remove EventEmitter own copies that Node inherits from EventEmitter.prototype */
        static const char *const drop_r_ee[] = {"once", "prependListener", "prependOnceListener", "emit", "listeners", "rawListeners",
            "listenerCount", "eventNames", "setMaxListeners", "getMaxListeners", "hasListeners", NULL};
        for (int i = 0; drop_r_ee[i]; i++) msp_remove_prop(rp, drop_r_ee[i]);
        /* method metadata (Node uses empty function names and specific line counts) */
        static const char *const rmeta[][2] = {
            {"destroy", "destroy"}, {"_undestroy", "undestroy"}, {"_destroy", ""}, {"unshift", ""}, {"isPaused", ""},
            {"setEncoding", ""}, {"_read", ""}, {"pipe", ""}, {"unpipe", ""}, {"on", ""}, {"addListener", ""},
            {"removeListener", ""}, {"off", ""}, {"removeAllListeners", ""}, {"resume", ""}, {"pause", ""},
            {"wrap", ""}, {"iterator", ""}, {NULL, NULL}
        };
        static const int rlen[] = {2, 0, 2, 2, 0, 1, 1, 2, 1, 2, 2, 2, 2, 1, 0, 0, 1, 1};
        for (int i = 0; rmeta[i][0]; i++) msp_meth_meta(vm, rp, rmeta[i][0], rmeta[i][1], rlen[i]);
        if (rp) {
            Value comp = get_property(vm, v_obj(rp), "compose");
            if (comp.t == V_OBJ && comp.u.o) msp_meta(comp.u.o, "compose", 2);
        }
        static const char *const rp_order[] = {"constructor", "destroy", "_undestroy", "_destroy", "push", "unshift", "isPaused", "setEncoding",
            "read", "_read", "pipe", "unpipe", "on", "addListener", "removeListener", "off", "removeAllListeners", "resume", "pause", "wrap",
            "iterator", "readable", "readableDidRead", "readableAborted", "readableHighWaterMark", "readableBuffer", "readableFlowing",
            "readableLength", "readableObjectMode", "readableEncoding", "errored", "closed", "destroyed", "readableEnded", "drop", "filter",
            "flatMap", "map", "take", "compose", "every", "forEach", "reduce", "toArray", "some", "find", NULL};
        msp_reorder_props(rp, rp_order);
    }
    if (wp) {
        static const char *const wget[] = {"closed", "destroyed", "writable", "writableFinished", "writableObjectMode", "writableBuffer",
            "writableEnded", "writableNeedDrain", "writableHighWaterMark", "writableCorked", "writableLength", "errored", "writableAborted", NULL};
        for (int i = 0; wget[i]; i++) {
            int setter = (!strcmp(wget[i], "destroyed") || !strcmp(wget[i], "writable"));
            msp_def_getter(vm, wp, wget[i], 16803, setter);
        }
        if (!obj_find_prop(wp, "_write")) msp_reexport(vm, wp, "_write", "", 16813, 3);
        if (!obj_find_prop(wp, "_writev")) msp_reexport(vm, wp, "_writev", "", 16814, 2);
        if (!obj_find_prop(wp, "_undestroy")) msp_reexport(vm, wp, "_undestroy", "undestroy", 16812, 0);
        if (!obj_find_prop(wp, "_destroy")) msp_reexport(vm, wp, "_destroy", "", 16815, 2);
        static const char *const wmeta[][2] = {
            {"pipe", ""}, {"write", ""}, {"cork", ""}, {"uncork", ""}, {"setDefaultEncoding", ""}, {"_write", ""}, {"_writev", ""},
            {"end", ""}, {"destroy", ""}, {"_undestroy", "undestroy"}, {"_destroy", ""}, {"destroySoon", ""}, {NULL, NULL}
        };
        static const int wlens[] = {0, 3, 0, 0, 1, 3, 2, 3, 2, 0, 2, 1};
        for (int i = 0; wmeta[i][0]; i++) msp_meth_meta(vm, wp, wmeta[i][0], wmeta[i][1], wlens[i]);
        static const char *const wp_order[] = {"constructor", "pipe", "write", "cork", "uncork", "setDefaultEncoding", "_write", "_writev", "end",
            "closed", "destroyed", "writable", "writableFinished", "writableObjectMode", "writableBuffer", "writableEnded", "writableNeedDrain",
            "writableHighWaterMark", "writableCorked", "writableLength", "errored", "writableAborted", "destroy", "_undestroy", "_destroy",
            "destroySoon", NULL};
        msp_reorder_props(wp, wp_order);
    }
    if (dp) {
        /* Duplex owns only the writable-side copies + writable getters, inherits Readable/Stream */
        static const char *const drop_d[] = {"on", "addListener", "removeListener", "off", "removeAllListeners", "once", "prependListener",
            "prependOnceListener", "emit", "listeners", "rawListeners", "listenerCount", "eventNames", "setMaxListeners", "getMaxListeners",
            "hasListeners", "push", "read", "unshift", "setEncoding", "resume", "pause", "isPaused", "pipe", "unpipe", "wrap", "iterator",
            "drop", "filter", "flatMap", "map", "take", "compose", "every", "forEach", "reduce", "toArray", "some", "find", NULL};
        for (int i = 0; drop_d[i]; i++) msp_remove_prop(dp, drop_d[i]);
        if (!obj_find_prop(dp, "_write")) msp_reexport(vm, dp, "_write", "", 16813, 3);
        if (!obj_find_prop(dp, "_writev")) msp_reexport(vm, dp, "_writev", "", 16814, 2);
        static const char *const dget[] = {"writable", "writableHighWaterMark", "writableObjectMode", "writableBuffer", "writableLength",
            "writableFinished", "writableCorked", "writableEnded", "writableNeedDrain", "destroyed", NULL};
        for (int i = 0; dget[i]; i++) {
            int setter = (!strcmp(dget[i], "destroyed") || !strcmp(dget[i], "writable"));
            msp_def_getter(vm, dp, dget[i], 16803, setter);
        }
        msp_meth_meta(vm, dp, "write", "", 3);
        msp_meth_meta(vm, dp, "cork", "", 0);
        msp_meth_meta(vm, dp, "uncork", "", 0);
        msp_meth_meta(vm, dp, "setDefaultEncoding", "", 1);
        msp_meth_meta(vm, dp, "_write", "", 3);
        msp_meth_meta(vm, dp, "_writev", "", 2);
        msp_meth_meta(vm, dp, "end", "", 3);
        msp_meth_meta(vm, dp, "destroy", "destroy", 2);
        static const char *const dp_order[] = {"constructor", "write", "cork", "uncork", "setDefaultEncoding", "_write", "_writev", "end",
            "destroy", "writable", "writableHighWaterMark", "writableObjectMode", "writableBuffer", "writableLength", "writableFinished",
            "writableCorked", "writableEnded", "writableNeedDrain", "destroyed", "destroySoon", NULL};
        msp_reorder_props(dp, dp_order);
    }
    if (tp) {
        msp_meth_meta(vm, tp, "_final", "", 1);
        msp_meth_meta(vm, tp, "_transform", "", 3);
        msp_meth_meta(vm, tp, "_write", "", 3);
        msp_meth_meta(vm, tp, "_read", "", 1);
    }
    if (pp) msp_meth_meta(vm, pp, "_transform", "", 3);
    /* stream module / promises promises object key order already aligned in w286 */
}
