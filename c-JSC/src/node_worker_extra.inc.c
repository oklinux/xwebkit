static int mwt_write_all(int fd, const void *buf, size_t n);
static int mwt_send_frame(VM *vm, int fd, Value val);
static Value mwt_decode_frame(VM *vm, const char *data, size_t len);
static char *mwt_hex_enc(const unsigned char *p, int n);
static unsigned char *mwt_hex_dec(const char *s, int *outn);
static int mwt_write_frame(int fd, const char *data, size_t len);
static Obj *mwt_worker_list(VM *vm, int create);
static Value mwt_child_port_obj(VM *vm, int create);
static void mwt_rethrow_dom_clone(VM *vm) {
    char *msg = NULL;
    if (vm->throwing && vm->thrown.t == V_OBJ && vm->thrown.u.o) {
        Prop *mp = obj_find_prop(vm->thrown.u.o, "message");
        if (mp && !mp->accessor && mp->val.t == V_STR && mp->val.u.s) msg = xstrdup(mp->val.u.s);
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (!msg) msg = xstrdup("could not be cloned");
    vm_throw_dom_exception(vm, "DataCloneError", msg);
    free(msg);
}
static int mwt_flag(VM *vm, Obj *o, const char *key);
/* c-JSC Node worker_threads compatibility (MessageChannel/MessagePort,
 * BroadcastChannel, environment data, transferable markers).
 * Pure C99. Worker execution threads are not available; Worker constructor
 * reports an explicit unsupported error rather than pretending to run. */

static Value mwt_clone_arg(VM *vm, Value v, int argc, Value *argv) {
    Value tr = (argc > 1) ? argv[1] : v_undef();
    int has_transfer = (argc > 1 && tr.t != V_UNDEF && tr.t != V_NULL);
    int ok = 0;
    Value r = structured_clone_exec(vm, v, tr, has_transfer, &ok);
    if (!ok && !vm_stopped(vm)) vm_throw_dom_exception(vm, "DataCloneError", "could not be cloned");
    return ok ? r : v_undef();
}

static Value mwt_make_event(VM *vm, Value data, Value target) {
    Value ctor = env_get(vm->global, "MessageEvent");
    if (value_is_callable_value(ctor)) {
        Obj *opts = obj_new(OBJ_OBJECT);
        obj_set(opts, "data", data);
        Value ports = v_obj(obj_new(OBJ_ARRAY));
        obj_set(opts, "ports", ports);
        Value args[2]; args[0] = v_str("message"); args[1] = v_obj(opts);
        Value ev = construct_value(vm, ctor, 2, args, ctor);
        if (!vm_stopped(vm) && ev.t == V_OBJ && ev.u.o) {
            obj_set(ev.u.o, "target", target);
            obj_set(ev.u.o, "currentTarget", target);
            return ev;
        }
        if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    Obj *ev = obj_new(OBJ_OBJECT);
    obj_set(ev, "type", v_str("message"));
    obj_set(ev, "data", data);
    obj_set(ev, "target", target);
    obj_set(ev, "currentTarget", target);
    obj_set(ev, "origin", v_str(""));
    obj_set(ev, "ports", v_obj(obj_new(OBJ_ARRAY)));
    return v_obj(ev);
}

static int mwt_is_port(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Prop *pr = obj_find_prop(v.u.o, "\001wt_port");
    return pr && !pr->accessor && pr->val.t == V_BOOL && pr->val.u.b;
}

static Value mwt_hidden(VM *vm, Obj *o, const char *key) {
    return get_property(vm, v_obj(o), key);
}

static int mwt_flag(VM *vm, Obj *o, const char *key) {
    Value v = mwt_hidden(vm, o, key);
    return (v.t == V_BOOL && v.u.b) || (v.t == V_NUM && v.u.n != 0);
}

static void mwt_set_flag(VM *vm, Obj *o, const char *key, int on) {
    obj_define_data(o, key, v_bool(on), 1, 0, 1);
}

static void mwt_schedule_port(VM *vm, Obj *p) {
    if (!p) return;
    if (mwt_flag(vm, p, "\001wt_closed")) return;
    if (!mwt_flag(vm, p, "\001wt_started")) return;
    if (mwt_flag(vm, p, "\001wt_sched")) return;
    mwt_set_flag(vm, p, "\001wt_sched", 1);
    task_push_fn(vm, modx_fn(vm, "wtDeliverPort", 14260, v_obj(p)), 0, NULL);
}

static Obj *mwt_queue(VM *vm, Obj *p) {
    Value qv = get_property(vm, v_obj(p), "\001wt_q");
    if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY) return qv.u.o;
    Obj *q = obj_new(OBJ_ARRAY);
    obj_define_data(p, "\001wt_q", v_obj(q), 1, 0, 1);
    return q;
}

static Value mwt_port_new(VM *vm) {
    Value pv = env_get(vm->global, "\001wt_port_proto");
    Obj *proto = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : vm->object_proto;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = proto;
    obj_define_data(p, "\001wt_port", v_bool(1), 1, 0, 1);
    obj_define_data(p, "\001wt_q", v_obj(obj_new(OBJ_ARRAY)), 1, 0, 1);
    obj_define_data(p, "\001wt_started", v_bool(0), 1, 0, 1);
    obj_define_data(p, "\001wt_closed", v_bool(0), 1, 0, 1);
    obj_define_data(p, "\001wt_ref", v_bool(0), 1, 0, 1);
    obj_define_data(p, "\001wt_sched", v_bool(0), 1, 0, 1);
    obj_define_data(p, "\001wt_onmessage", v_null(), 1, 0, 1);
    obj_define_data(p, "\001wt_onmessageerror", v_null(), 1, 0, 1);
    return v_obj(p);
}

static void mwt_port_start_ref(VM *vm, Obj *p) {
    mwt_set_flag(vm, p, "\001wt_started", 1);
    mwt_set_flag(vm, p, "\001wt_ref", 1);
    Value ipc = mwt_hidden(vm, p, "\001wt_ipc_rd");
    if (ipc.t == V_NUM) return;
    mwt_schedule_port(vm, p);
}

static void mwt_emit_port_close(VM *vm, Obj *p) {
    Value args[1]; args[0] = v_str("close");
    modn_events_method(vm, v_obj(p), 1, args, 0, "emit");
}

static Value mwt_deliver_port(VM *vm, Value portv) {
    if (portv.t != V_OBJ || !portv.u.o) return v_undef();
    Obj *p = portv.u.o;
    mwt_set_flag(vm, p, "\001wt_sched", 0);
    if (mwt_flag(vm, p, "\001wt_closed")) return v_undef();
    Obj *q = mwt_queue(vm, p);
    int guard = 0;
    while (q->len > 0 && !mwt_flag(vm, p, "\001wt_closed") && !vm_stopped(vm) && guard++ < 10000) {
        Value msg = q->items[0];
        for (int i = 0; i + 1 < q->len; i++) q->items[i] = q->items[i + 1];
        q->len--;
        Value args[2]; args[0] = v_str("message"); args[1] = msg;
        modn_events_method(vm, portv, 2, args, 0, "emit");
        if (vm_stopped(vm)) break;
        Value cb = mwt_hidden(vm, p, "\001wt_onmessage");
        if (value_is_callable_value(cb)) {
            Value ev = mwt_make_event(vm, msg, portv);
            if (vm_stopped(vm)) break;
            call_value(vm, cb, portv, 1, &ev);
        }
    }
    if (!mwt_flag(vm, p, "\001wt_closed") && q->len > 0) mwt_schedule_port(vm, p);
    return v_undef();
}

static Value mwt_port_on(VM *vm, Value thisv, int argc, Value *argv, int once, int add) {
    if (!mwt_is_port(thisv)) { vm_throw_type(vm, "The \"this\" value must be a MessagePort"); return v_undef(); }
    if (add) {
        Value r = modn_events_add(vm, thisv, argc, argv, once, 0);
        if (!vm_stopped(vm)) mwt_port_start_ref(vm, thisv.u.o);
        return r;
    }
    return modn_events_method(vm, thisv, argc, argv, 0, "off");
}

static Value mwt_receive_message_on_port(VM *vm, int argc, Value *argv) {
    if (argc < 1 || !mwt_is_port(argv[0])) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"port\" argument must be a MessagePort instance");
        return v_undef();
    }
    Obj *p = argv[0].u.o;
    if (mwt_flag(vm, p, "\001wt_closed")) return v_undef();
    Obj *q = mwt_queue(vm, p);
    if (q->len == 0) return v_undef();
    Value msg = q->items[0];
    for (int i = 0; i + 1 < q->len; i++) q->items[i] = q->items[i + 1];
    q->len--;
    Obj *out = obj_new(OBJ_OBJECT);
    obj_set(out, "message", msg);
    return v_obj(out);
}

/* ---------- BroadcastChannel ---------- */
static Obj *mwt_bc_registry(VM *vm) {
    Value rv = get_property(vm, v_obj(vm->global_object), "\001wt_bc_list");
    if (rv.t == V_OBJ && rv.u.o && rv.u.o->type == OBJ_ARRAY) return rv.u.o;
    Obj *arr = obj_new(OBJ_ARRAY);
    obj_define_data(vm->global_object, "\001wt_bc_list", v_obj(arr), 1, 0, 1);
    return arr;
}

static int mwt_is_bc(Value v) {
    return v.t == V_OBJ && v.u.o && obj_has(v.u.o, "\001wt_bc") && obj_get(v.u.o, "\001wt_bc").t == V_BOOL && obj_get(v.u.o, "\001wt_bc").u.b;
}

static Value mwt_bc_new(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_type(vm, "Class constructor BroadcastChannel cannot be invoked without 'new'");
        return v_undef();
    }
    if (argc < 1 || argv[0].t == V_UNDEF) {
        modn_throw_code(vm, "TypeError", "ERR_MISSING_ARGS", "The \"name\" argument must be specified");
        return v_undef();
    }
    char *nm = modn_arg(vm, argc, argv, 0);
    if (vm_stopped(vm)) { free(nm); return v_undef(); }
    Value pv = env_get(vm->global, "\001wt_bc_proto");
    Obj *proto = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : vm->object_proto;
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = proto;
    obj_define_data(o, "\001wt_bc", v_bool(1), 1, 0, 1);
    obj_define_data(o, "\001wt_name", v_str(nm), 1, 0, 1);
    obj_define_data(o, "\001wt_closed", v_bool(0), 1, 0, 1);
    obj_define_data(o, "\001wt_ref", v_bool(1), 1, 0, 1);
    obj_define_data(o, "\001wt_onmessage", v_null(), 1, 0, 1);
    obj_define_data(o, "\001wt_onmessageerror", v_null(), 1, 0, 1);
    free(nm);
    Obj *reg = mwt_bc_registry(vm);
    array_push_raw(reg, v_obj(o));
    return v_obj(o);
}

static Value mwt_deliver_bc(VM *vm, Value data) {
    if (data.t != V_OBJ || !data.u.o) return v_undef();
    Value chv = get_property(vm, data, "ch");
    Value msg = get_property(vm, data, "msg");
    if (chv.t != V_OBJ || !chv.u.o) return v_undef();
    Obj *ch = chv.u.o;
    if (mwt_flag(vm, ch, "\001wt_closed")) return v_undef();
    Value cb = mwt_hidden(vm, ch, "\001wt_onmessage");
    if (value_is_callable_value(cb)) {
        Value ev = mwt_make_event(vm, msg, chv);
        if (vm_stopped(vm)) return v_undef();
        call_value(vm, cb, chv, 1, &ev);
    }
    return v_undef();
}

static Value mwt_env_store(VM *vm, int create) {
    Value sv = vm->global_object ? get_property(vm, v_obj(vm->global_object), "\001wt_env_store") : v_undef();
    if (sv.t == V_OBJ && sv.u.o) return sv;
    if (!create) return v_undef();
    Obj *map = obj_new(OBJ_OBJECT);
    if (vm->global_object) obj_define_data(vm->global_object, "\001wt_env_store", v_obj(map), 1, 0, 1);
    return v_obj(map);
}

static char *mwt_env_key(VM *vm, Value key) {
    char buf[256];
    if (key.t == V_STR) {
        char *s = value_to_cstring(vm, key);
        char *r = xmalloc(strlen(s ? s : "") + 5);
        sprintf(r, "s:%s", s ? s : "");
        free(s);
        return r;
    }
    if (key.t == V_NUM) { snprintf(buf, sizeof(buf), "n:%.17g", key.u.n); return xstrdup(buf); }
    if (key.t == V_BOOL) { snprintf(buf, sizeof(buf), "b:%d", key.u.b ? 1 : 0); return xstrdup(buf); }
    if (key.t == V_NULL) return xstrdup("null:");
    if (key.t == V_UNDEF) return xstrdup("undef:");
    snprintf(buf, sizeof(buf), "o:%p", (void *)key.u.o);
    return xstrdup(buf);
}

static Value mwt_set_environment_data(VM *vm, int argc, Value *argv) {
    Value key = argc > 0 ? argv[0] : v_undef();
    Value val = argc > 1 ? argv[1] : v_undef();
    Value store = mwt_env_store(vm, 1);
    char *k = mwt_env_key(vm, key);
    obj_set(store.u.o, k, val);
    free(k);
    return v_undef();
}

static Value mwt_get_environment_data(VM *vm, int argc, Value *argv) {
    Value key = argc > 0 ? argv[0] : v_undef();
    Value store = mwt_env_store(vm, 0);
    if (store.t != V_OBJ || !store.u.o) return v_undef();
    char *k = mwt_env_key(vm, key);
    Prop *pr = obj_find_prop(store.u.o, k);
    free(k);
    return pr ? pr->val : v_undef();
}

static Value mwt_post_message_to_thread(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_NUM) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"threadId\" argument must be of type number");
        return v_undef();
    }
    Value err = modx_make_error(vm, "Error", "Cannot find the destination thread or listener", "ERR_WORKER_MESSAGING_FAILED");
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 2, err);
    return v_obj(p);
}

static Value mwt_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 14295 && mode < 14296) {
        Value wv = modx_fn_data(vm, fn);
        Value ea[1]; (void)ea;
        Value args[1]; args[0] = v_str("online");
        modn_events_method(vm, wv, 1, args, 0, "emit");
        return v_undef();
    }
    if (mode >= 14260 && mode < 14261) return mwt_deliver_port(vm, modx_fn_data(vm, fn));
    if (mode >= 14261 && mode < 14262) return mwt_deliver_bc(vm, modx_fn_data(vm, fn));
    if (mode >= 14210 && mode < 14211) {
        modn_throw_code(vm, "TypeError", "ERR_CONSTRUCT_CALL_INVALID", "Constructor cannot be called");
        return v_undef();
    }
    if (mode >= 14211 && mode < 14212) {
        if (!vm->native_constructing) {
            modn_throw_code(vm, "TypeError", "ERR_CONSTRUCT_CALL_REQUIRED", "Cannot call constructor without `new`");
            return v_undef();
        }
        Value p1 = mwt_port_new(vm), p2 = mwt_port_new(vm);
        if (vm_stopped(vm)) return v_undef();
        obj_define_data(p1.u.o, "\001wt_peer", p2, 1, 0, 1);
        obj_define_data(p2.u.o, "\001wt_peer", p1, 1, 0, 1);
        Obj *ch = obj_new(OBJ_OBJECT);
        Value pv = env_get(vm->global, "\001wt_mc_proto");
        ch->proto = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : vm->object_proto;
        obj_set(ch, "port1", p1);
        obj_set(ch, "port2", p2);
        return v_obj(ch);
    }
    if (mode >= 14212 && mode < 14213) return mwt_bc_new(vm, argc, argv);
    if (mode >= 14220 && mode < 14221) {
        if (!mwt_is_port(thisv)) { vm_throw_type(vm, "The \"this\" value must be a MessagePort"); return v_undef(); }
        Obj *self = thisv.u.o;
        if (mwt_flag(vm, self, "\001wt_closed")) return v_undef();
        Value ipcw = mwt_hidden(vm, self, "\001wt_ipc_wr");
        if (ipcw.t == V_NUM) {
            Value val = argc > 0 ? argv[0] : v_undef();
            int src_rc = mwt_send_frame(vm, (int)ipcw.u.n, val);
            if (src_rc == -1) modn_throw_code(vm, "Error", "ERR_IPC_CHANNEL_CLOSED", "Channel closed");
            return v_undef();
        }
        Value peer = mwt_hidden(vm, self, "\001wt_peer");
        if (peer.t != V_OBJ || !peer.u.o || mwt_flag(vm, peer.u.o, "\001wt_closed")) return v_undef();
        Value val = argc > 0 ? argv[0] : v_undef();
        Value cloned = mwt_clone_arg(vm, val, argc, argv);
        if (vm_stopped(vm)) return v_undef();
        Obj *q = mwt_queue(vm, peer.u.o);
        array_push_raw(q, cloned);
        mwt_schedule_port(vm, peer.u.o);
        return v_undef();
    }
    if (mode >= 14221 && mode < 14222) {
        if (!mwt_is_port(thisv)) return v_undef();
        mwt_port_start_ref(vm, thisv.u.o);
        return v_undef();
    }
    if (mode >= 14222 && mode < 14223) {
        if (!mwt_is_port(thisv)) return v_null();
        Value cb = mwt_hidden(vm, thisv.u.o, "\001wt_onmessage");
        return cb.t == V_UNDEF ? v_null() : cb;
    }
    if (mode >= 14223 && mode < 14224) {
        if (!mwt_is_port(thisv)) return v_undef();
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (cb.t == V_NULL || cb.t == V_UNDEF) { obj_define_data(thisv.u.o, "\001wt_onmessage", v_null(), 1, 0, 1); return v_undef(); }
        if (!value_is_callable_value(cb)) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"onmessage\" argument must be of type function or null");
            return v_undef();
        }
        obj_define_data(thisv.u.o, "\001wt_onmessage", cb, 1, 0, 1);
        mwt_port_start_ref(vm, thisv.u.o);
        return v_undef();
    }
    if (mode >= 14224 && mode < 14225) { /* close */
        if (!mwt_is_port(thisv)) return v_undef();
        Obj *self = thisv.u.o;
        if (mwt_flag(vm, self, "\001wt_closed")) return v_undef();
        Value ipcwr = mwt_hidden(vm, self, "\001wt_ipc_wr");
        if (ipcwr.t == V_NUM && ipcwr.u.n >= 0) { close((int)ipcwr.u.n); obj_define_data(self, "\001wt_ipc_wr", v_num(-1), 1, 0, 1); }
        Value peer = mwt_hidden(vm, self, "\001wt_peer");
        mwt_set_flag(vm, self, "\001wt_closed", 1);
        mwt_emit_port_close(vm, self);
        if (peer.t == V_OBJ && peer.u.o && !mwt_flag(vm, peer.u.o, "\001wt_closed")) {
            mwt_set_flag(vm, peer.u.o, "\001wt_closed", 1);
            mwt_emit_port_close(vm, peer.u.o);
        }
        return v_undef();
    }
    if (mode >= 14225 && mode < 14226) return mwt_port_on(vm, thisv, argc, argv, 0, 1);
    if (mode >= 14226 && mode < 14227) return mwt_port_on(vm, thisv, argc, argv, 1, 1);
    if (mode >= 14227 && mode < 14228) return mwt_port_on(vm, thisv, argc, argv, 0, 0);
    if (mode >= 14228 && mode < 14229) {
        if (!mwt_is_port(thisv)) return v_bool(0);
        return modn_events_method(vm, thisv, argc, argv, 0, "emit");
    }
    if (mode >= 14229 && mode < 14230) {
        if (!mwt_is_port(thisv)) return v_num(0);
        return modn_events_method(vm, thisv, argc, argv, 0, "listenerCount");
    }
    if (mode >= 14230 && mode < 14231) {
        if (!mwt_is_port(thisv)) return thisv;
        return modn_events_method(vm, thisv, argc, argv, 0, "removeAllListeners");
    }
    if (mode >= 14231 && mode < 14232) { /* BC postMessage */
        if (!mwt_is_bc(thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Obj *self = thisv.u.o;
        if (mwt_flag(vm, self, "\001wt_closed")) {
            vm_throw_dom_exception(vm, "InvalidStateError", "BroadcastChannel is closed.");
            return v_undef();
        }
        Value val = argc > 0 ? argv[0] : v_undef();
        int ok = 0;
        Value first = structured_clone_exec(vm, val, v_undef(), 0, &ok);
        if (!ok) { if (!vm_stopped(vm)) vm_throw_dom_exception(vm, "DataCloneError", "could not be cloned"); return v_undef(); }
        Value nmv = mwt_hidden(vm, self, "\001wt_name");
        const char *nm = nmv.t == V_STR && nmv.u.s ? nmv.u.s : "";
        Obj *reg = mwt_bc_registry(vm);
        for (int i = 0; i < reg->len; i++) {
            Value cv = reg->items[i];
            if (cv.t != V_OBJ || !cv.u.o || cv.u.o == self) continue;
            if (mwt_flag(vm, cv.u.o, "\001wt_closed")) continue;
            Value cnm = mwt_hidden(vm, cv.u.o, "\001wt_name");
            if (!cnm.u.s || strcmp(cnm.u.s, nm)) continue;
            int ok2 = 0;
            Value cl = (i == 0) ? first : structured_clone_exec(vm, val, v_undef(), 0, &ok2);
            if (i != 0 && !ok2) { if (!vm_stopped(vm)) vm_throw_dom_exception(vm, "DataCloneError", "could not be cloned"); return v_undef(); }
            Obj *data = obj_new(OBJ_OBJECT);
            obj_set(data, "ch", cv);
            obj_set(data, "msg", cl);
            task_push_fn(vm, modx_fn(vm, "wtDeliverBC", 14261, v_obj(data)), 0, NULL);
        }
        return v_undef();
    }
    if (mode >= 14232 && mode < 14233) { /* BC close */
        if (!mwt_is_bc(thisv)) return v_undef();
        Obj *self = thisv.u.o;
        if (mwt_flag(vm, self, "\001wt_closed")) return v_undef();
        mwt_set_flag(vm, self, "\001wt_closed", 1);
        return v_undef();
    }
    if (mode >= 14233 && mode < 14234) { /* BC onmessage getter */
        if (!mwt_is_bc(thisv)) return v_null();
        Value cb = mwt_hidden(vm, thisv.u.o, "\001wt_onmessage");
        return cb.t == V_UNDEF ? v_null() : cb;
    }
    if (mode >= 14234 && mode < 14235) { /* BC onmessage setter */
        if (!mwt_is_bc(thisv)) return v_undef();
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (cb.t == V_NULL || cb.t == V_UNDEF) { obj_define_data(thisv.u.o, "\001wt_onmessage", v_null(), 1, 0, 1); return v_undef(); }
        if (!value_is_callable_value(cb)) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"onmessage\" argument must be of type function or null");
            return v_undef();
        }
        obj_define_data(thisv.u.o, "\001wt_onmessage", cb, 1, 0, 1);
        return v_undef();
    }
    if (mode >= 14235 && mode < 14236) { /* BC onmessageerror getter */
        if (!mwt_is_bc(thisv)) return v_null();
        Value cb = mwt_hidden(vm, thisv.u.o, "\001wt_onmessageerror");
        return cb.t == V_UNDEF ? v_null() : cb;
    }
    if (mode >= 14236 && mode < 14237) { /* BC onmessageerror setter */
        if (!mwt_is_bc(thisv)) return v_undef();
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (cb.t == V_NULL || cb.t == V_UNDEF) cb = v_null();
        else if (!value_is_callable_value(cb)) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"onmessageerror\" argument must be of type function or null"); return v_undef(); }
        obj_define_data(thisv.u.o, "\001wt_onmessageerror", cb, 1, 0, 1);
        return v_undef();
    }
    if (mode >= 14237 && mode < 14238) { /* BC name getter */
        if (!mwt_is_bc(thisv)) return v_undef();
        Value nmv = mwt_hidden(vm, thisv.u.o, "\001wt_name");
        return (nmv.t == V_STR) ? nmv : v_str("");
    }
    if (mode >= 14240 && mode < 14241) { /* port ref */
        if (thisv.t == V_OBJ && thisv.u.o) mwt_set_flag(vm, thisv.u.o, "\001wt_ref", 1);
        return thisv;
    }
    if (mode >= 14241 && mode < 14242) { /* port unref */
        if (thisv.t == V_OBJ && thisv.u.o) mwt_set_flag(vm, thisv.u.o, "\001wt_ref", 0);
        return thisv;
    }
    if (mode >= 14242 && mode < 14243) { /* port hasRef */
        if (thisv.t == V_OBJ && thisv.u.o) return v_bool(mwt_flag(vm, thisv.u.o, "\001wt_ref"));
        return v_bool(0);
    }
    if (mode >= 14243 && mode < 14244) { /* BC ref */
        if (mwt_is_bc(thisv)) mwt_set_flag(vm, thisv.u.o, "\001wt_ref", 1);
        return v_undef();
    }
    if (mode >= 14244 && mode < 14245) { /* BC unref */
        if (mwt_is_bc(thisv)) mwt_set_flag(vm, thisv.u.o, "\001wt_ref", 0);
        return v_undef();
    }
    if (mode >= 14250 && mode < 14251) return mwt_receive_message_on_port(vm, argc, argv);
    if (mode >= 14251 && mode < 14252) { /* markAsUntransferable */
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) mwt_set_flag(vm, argv[0].u.o, "\001wt_untransferable", 1);
        return v_undef();
    }
    if (mode >= 14252 && mode < 14253) { /* isMarkedAsUntransferable */
        if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_MISSING_ARGS", "The \"object\" argument must be specified"); return v_undef(); }
        if (argv[0].t != V_OBJ || !argv[0].u.o) return v_bool(0);
        return v_bool(mwt_flag(vm, argv[0].u.o, "\001wt_untransferable"));
    }
    if (mode >= 14253 && mode < 14254) { /* markAsUncloneable */
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) mwt_set_flag(vm, argv[0].u.o, "\001wt_uncloneable", 1);
        return v_undef();
    }
    if (mode >= 14254 && mode < 14255) { /* moveMessagePortToContext */
        if (argc < 2) { modn_throw_code(vm, "TypeError", "ERR_MISSING_ARGS", "The \"port\" and \"contextifiedObject\" arguments must be specified"); return v_undef(); }
        if (!mwt_is_port(argv[0])) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"port\" argument must be a MessagePort instance"); return v_undef(); }
        if (argv[1].t != V_OBJ || !argv[1].u.o) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "Invalid context argument"); return v_undef(); }
        return argv[0];
    }
    if (mode >= 14255 && mode < 14256) return mwt_set_environment_data(vm, argc, argv);
    if (mode >= 14256 && mode < 14257) return mwt_get_environment_data(vm, argc, argv);
    if (mode >= 14257 && mode < 14258) return mwt_post_message_to_thread(vm, argc, argv);
    if (mode >= 14270 && mode < 14271) { /* Worker constructor via fork+pipe */
        if (!vm->native_constructing) {
            vm_throw_type(vm, "Class constructor Worker cannot be invoked without 'new'");
            return v_undef();
        }
        if (argc < 1 || argv[0].t == V_UNDEF || argv[0].t == V_NULL) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"filename\" argument must be of type string or an instance of URL");
            return v_undef();
        }
        char *entry = NULL;
        if (argv[0].t == V_STR) entry = value_to_cstring(vm, argv[0]);
        else if (argv[0].t == V_OBJ && argv[0].u.o) {
            Value pn = get_property(vm, argv[0], "pathname");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pn = v_undef(); }
            if (pn.t == V_STR && pn.u.s) entry = xstrdup(pn.u.s);
            else {
                Value hf = get_property(vm, argv[0], "href");
                if (hf.t == V_STR && hf.u.s) {
                    const char *hp = hf.u.s;
                    if (!strncmp(hp, "file://", 7)) entry = xstrdup(hp + 7);
                    else entry = xstrdup(hp);
                }
            }
        }
        if (!entry) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"filename\" argument must be of type string or an instance of URL");
            return v_undef();
        }
        if (vm_stopped(vm)) { free(entry); return v_undef(); }
        if (!entry) entry = xstrdup("");
        Value opts = argc > 1 ? argv[1] : v_undef();
        int is_eval = 0, ref = 1;
        Value wd = v_undef();
        char *wname = NULL;
        char *wargv[64]; int wargc = 0;
        Value reslim = v_obj(obj_new(OBJ_OBJECT));
        if (opts.t == V_OBJ && opts.u.o) {
            Value av = get_property(vm, opts, "argv");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) {
                for (int ai = 0; ai < av.u.o->len && wargc < 63; ai++) {
                    char *as = value_to_cstring(vm, av.u.o->items[ai]);
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); free(as); break; }
                    wargv[wargc++] = as ? as : xstrdup("");
                }
            }
            Value rl = get_property(vm, opts, "resourceLimits");
            if (!vm_stopped(vm) && rl.t == V_OBJ && rl.u.o) reslim = rl;
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            Value ev = get_property(vm, opts, "eval");
            if (!vm_stopped(vm) && value_to_bool(ev)) is_eval = 1;
            Value wdv = get_property(vm, opts, "workerData");
            if (!vm_stopped(vm)) wd = wdv;
            Value nv = get_property(vm, opts, "name");
            if (!vm_stopped(vm) && nv.t == V_STR && nv.u.s) wname = xstrdup(nv.u.s);
            Value rfv = get_property(vm, opts, "ref");
            if (!vm_stopped(vm) && rfv.t == V_BOOL) ref = rfv.u.b;
        }
        if (vm_stopped(vm)) { free(entry); free(wname); return v_undef(); }
        char tmp_entry[PATH_MAX] = "", tmp_wrap[PATH_MAX] = "";
        if (is_eval) {
            snprintf(tmp_entry, sizeof(tmp_entry), "/tmp/cjsc-w-XXXXXX.cjs");
            int tfd = mkstemps(tmp_entry, 4);
            if (tfd < 0) { free(entry); free(wname); modn_throw_errno(vm, "mkstemps", tmp_entry, errno); return v_undef(); }
            mwt_write_all(tfd, entry, strlen(entry)); mwt_write_all(tfd, "\n", 1); close(tfd);
        } else {
            char cwd[PATH_MAX]; char joined[PATH_MAX * 2];
            if (entry[0] == '/') snprintf(joined, sizeof(joined), "%s", entry);
            else { if (!getcwd(cwd, sizeof(cwd))) cwd[0] = 0; snprintf(joined, sizeof(joined), "%s/%s", cwd, entry); }
            free(entry); entry = xstrdup(joined);
        }
        snprintf(tmp_wrap, sizeof(tmp_wrap), "/tmp/cjsc-ww-XXXXXX.cjs");
        int wfd = mkstemps(tmp_wrap, 4);
        if (wfd < 0) { free(entry); free(wname); modn_throw_errno(vm, "mkstemps", tmp_wrap, errno); return v_undef(); }
        {
            Buf wb; buf_init(&wb);
            buf_append(&wb, "const __cJSCwt = require('node:worker_threads');\n");
            buf_append(&wb, "require(\"");
            for (const char *q = tmp_entry[0] ? tmp_entry : entry; q && *q; q++) {
                if (*q == '"' || *q == '\\') buf_putc(&wb, '\\');
                buf_putc(&wb, *q);
            }
            buf_append(&wb, "\");\n");
            mwt_write_all(wfd, wb.data ? wb.data : "", wb.len); free(wb.data);
        }
        close(wfd);
        int p2c[2], c2p[2];
        if (pipe(p2c) != 0 || pipe(c2p) != 0) {
            free(entry); free(wname); unlink(tmp_wrap); if (tmp_entry[0]) unlink(tmp_entry);
            modn_throw_errno(vm, "pipe", "worker", errno); return v_undef();
        }
        char *wdstr = NULL;
        {
            int wdok = 0;
            Value wdb = mv8x_serialize_value(vm, wd, &wdok);
            if (!wdok) {
                mwt_rethrow_dom_clone(vm);
                free(entry); unlink(tmp_wrap); if (tmp_entry[0]) unlink(tmp_entry);
                close(p2c[0]); close(p2c[1]); close(c2p[0]); close(c2p[1]);
                return v_undef();
            }
            unsigned char *wp = NULL; int wn = 0;
            if (modb_get_ta_bytes(vm, wdb, &wp, &wn)) wdstr = mwt_hex_enc(wp, wn);
            else wdstr = xstrdup("");
            free(wp);
        }
        char exe[PATH_MAX]; ssize_t el = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (el < 0) { snprintf(exe, sizeof(exe), "/proc/self/exe"); el = (ssize_t)strlen(exe); } else exe[el] = 0;
        static int next_tid = 1; int tid = next_tid++;
        char **eargv = xmalloc(sizeof(char *) * (size_t)(wargc + 4));
        eargv[0] = xstrdup(exe); eargv[1] = xstrdup(tmp_wrap);
        for (int ai = 0; ai < wargc; ai++) eargv[2 + ai] = xstrdup(wargv[ai]);
        eargv[2 + wargc] = NULL;
        pid_t pid = fork();
        if (pid == 0) {
            dup2(p2c[0], p2c[0]); dup2(c2p[1], c2p[1]);
            close(p2c[1]); close(c2p[0]);
            char nbuf[64];
            setenv("CJSC_WORKER_CHILD", "1", 1);
            snprintf(nbuf, sizeof(nbuf), "%d", p2c[0]); setenv("CJSC_WORKER_RD", nbuf, 1);
            snprintf(nbuf, sizeof(nbuf), "%d", c2p[1]); setenv("CJSC_WORKER_WR", nbuf, 1);
            snprintf(nbuf, sizeof(nbuf), "%d", tid); setenv("CJSC_WORKER_ID", nbuf, 1);
            setenv("CJSC_WORKER_DATA", wdstr, 1);
            setenv("CJSC_WORKER_NAME", wname ? wname : "", 1);
            execv(exe, eargv);
            _exit(127);
        }
        for (int ai = 0; ai < wargc + 2; ai++) free(eargv[ai]);
        free(eargv);
        for (int ai = 0; ai < wargc; ai++) free(wargv[ai]);
        close(p2c[0]); close(c2p[1]);
        free(wdstr);
        if (pid < 0) { close(p2c[1]); close(c2p[0]); free(entry); unlink(tmp_wrap); if (tmp_entry[0]) unlink(tmp_entry); modn_throw_errno(vm, "fork", "worker", errno); return v_undef(); }
        Value proto = env_get(vm->global, "\001wt_worker_proto");
        Obj *w = obj_new(OBJ_OBJECT);
        w->proto = (proto.t == V_OBJ && proto.u.o) ? proto.u.o : vm->object_proto;
        obj_define_data(w, "\001wt_worker", v_bool(1), 1, 0, 1);
        obj_define_data(w, "\001wt_pid", v_num((double)pid), 1, 0, 1);
        obj_define_data(w, "\001wt_rd", v_num((double)c2p[0]), 1, 0, 1);
        obj_define_data(w, "\001wt_wr", v_num((double)p2c[1]), 1, 0, 1);
        obj_define_data(w, "\001wt_tid", v_num((double)tid), 1, 0, 1);
        obj_define_data(w, "\001wt_name", v_str(wname ? wname : ""), 1, 0, 1);
        obj_define_data(w, "\001wt_ref", v_bool(ref), 1, 0, 1);
        obj_define_data(w, "\001wt_reslim", reslim, 1, 0, 1);
        obj_define_data(w, "\001wt_exited", v_bool(0), 1, 0, 1);
        obj_define_data(w, "\001wt_terminating", v_bool(0), 1, 0, 1);
        obj_define_data(w, "\001wt_rd_closed", v_bool(0), 1, 0, 1);
        Obj *paths = obj_new(OBJ_ARRAY);
        array_push_raw(paths, v_str(tmp_wrap));
        if (tmp_entry[0]) array_push_raw(paths, v_str(tmp_entry));
        obj_define_data(w, "\001wt_tmpfiles", v_obj(paths), 1, 0, 1);
        modn_events_obj(vm, v_obj(w), 1);
        Obj *list = mwt_worker_list(vm, 1);
        if (list) array_push_raw(list, v_obj(w));
        task_push_fn(vm, modx_fn(vm, "wtOnline", 14295, v_obj(w)), 0, NULL);
        free(entry); free(wname);
        return v_obj(w);
    }
    if (mode >= 14271 && mode < 14272) { /* Worker.prototype.postMessage */
        if (thisv.t != V_OBJ || !thisv.u.o || !mwt_flag(vm, thisv.u.o, "\001wt_worker")) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (mwt_flag(vm, thisv.u.o, "\001wt_exited")) { modn_throw_code(vm, "Error", "ERR_WORKER_NOT_RUNNING", "Worker is not running"); return v_undef(); }
        Value wrv = obj_get(thisv.u.o, "\001wt_wr");
        if (wrv.t != V_NUM || wrv.u.n < 0) { modn_throw_code(vm, "Error", "ERR_WORKER_NOT_RUNNING", "Worker is not running"); return v_undef(); }
        Value val = argc > 0 ? argv[0] : v_undef();
        int src_rc = mwt_send_frame(vm, (int)wrv.u.n, val);
        if (src_rc == -1) modn_throw_code(vm, "Error", "ERR_IPC_CHANNEL_CLOSED", "Channel closed");
        return v_undef();
    }
    if (mode >= 14272 && mode < 14273) { /* Worker.prototype.terminate */
        if (thisv.t != V_OBJ || !thisv.u.o || !mwt_flag(vm, thisv.u.o, "\001wt_worker")) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Obj *w = thisv.u.o;
        Value pv = obj_get(w, "\001wt_term_promise");
        Obj *p = NULL;
        if (pv.t == V_OBJ && pv.u.o) p = pv.u.o;
        if (!p) { p = promise_new(vm); obj_define_data(w, "\001wt_term_promise", v_obj(p), 1, 0, 1); }
        if (mwt_flag(vm, w, "\001wt_exited")) {
            Value ec = obj_get(w, "\001wt_exit_code");
            promise_settle(vm, p, 1, ec.t == V_NUM ? ec : v_num(0));
            return v_obj(p);
        }
        mwt_set_flag(vm, w, "\001wt_terminating", 1);
        Value pidv = obj_get(w, "\001wt_pid");
        if (pidv.t == V_NUM && pidv.u.n > 0) kill((pid_t)pidv.u.n, SIGTERM);
        return v_obj(p);
    }
    if (mode >= 14273 && mode < 14274) { /* ref */
        if (thisv.t == V_OBJ && thisv.u.o) mwt_set_flag(vm, thisv.u.o, "\001wt_ref", 1);
        return thisv;
    }
    if (mode >= 14274 && mode < 14275) { /* unref */
        if (thisv.t == V_OBJ && thisv.u.o) mwt_set_flag(vm, thisv.u.o, "\001wt_ref", 0);
        return thisv;
    }
    if (mode >= 14275 && mode < 14276) { /* threadId getter */
        Value v = (thisv.t == V_OBJ && thisv.u.o) ? obj_get(thisv.u.o, "\001wt_tid") : v_undef();
        return v.t == V_NUM ? v : v_num(0);
    }
    if (mode >= 14276 && mode < 14277) { /* threadName getter */
        Value v = (thisv.t == V_OBJ && thisv.u.o) ? obj_get(thisv.u.o, "\001wt_name") : v_undef();
        return v.t == V_STR ? v : v_str("");
    }
    if (mode >= 14277 && mode < 14278) { /* resourceLimits getter */
        if (thisv.t == V_OBJ && thisv.u.o) {
            Value rl = obj_get(thisv.u.o, "\001wt_reslim");
            if (rl.t == V_OBJ && rl.u.o) return rl;
        }
        return v_obj(obj_new(OBJ_OBJECT));
    }
    if (mode >= 14278 && mode < 14281) { /* stdin/stdout/stderr minimal stream objects */
        Obj *s = obj_new(OBJ_OBJECT);
        if (vm->object_proto) s->proto = vm->object_proto;
        return v_obj(s);
    }
    if (mode >= 14290 && mode < 14291) { /* getHeapStatistics */
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "jsHeapTotalSize", v_num(0)); obj_set(o, "jsHeapUsedSize", v_num(0));
        obj_set(o, "total_heap_size", v_num(0)); obj_set(o, "used_heap_size", v_num(0)); obj_set(o, "heap_size_limit", v_num(0));
        return v_obj(o);
    }
    if (mode >= 14291 && mode < 14292) { /* cpuUsage */
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "user", v_num(0)); obj_set(o, "system", v_num(0));
        return v_obj(o);
    }
    if (mode >= 14292 && mode < 14294) return v_undef(); /* getHeapSnapshot / startCpuProfile stubs */
    (void)thisv; (void)name;
    return v_undef();
}

static Obj *mwt_port_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001wt_port_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *proto = obj_new(OBJ_OBJECT);
    if (vm->object_proto) proto->proto = vm->object_proto;
    Value ctor = modn_new_fn("MessagePort", 14210);
    obj_define_data(proto, "constructor", ctor, 1, 0, 1);
    static const struct { const char *name; int mode; } meths[] = {
        {"postMessage", 14220}, {"start", 14221}, {"close", 14224}, {"ref", 14240},
        {"unref", 14241}, {"hasRef", 14242}, {"on", 14225}, {"once", 14226},
        {"off", 14227}, {"addListener", 14225}, {"removeListener", 14227},
        {"emit", 14228}, {"listenerCount", 14229}, {"removeAllListeners", 14230}, {NULL, 0}
    };
    for (int i = 0; meths[i].name; i++) obj_define_data(proto, meths[i].name, modn_new_fn(meths[i].name, (double)meths[i].mode), 1, 0, 1);
    obj_define_accessor(proto, "onmessage", modn_new_fn("get onmessage", 14222), modn_new_fn("set onmessage", 14223));
    obj_define_accessor(proto, "onmessageerror", modn_new_fn("get onmessageerror", 14222), modn_new_fn("set onmessageerror", 14223));
    Prop *p;
    p = obj_find_prop(proto, "onmessage"); if (p) p->enumerable = 0;
    p = obj_find_prop(proto, "onmessageerror"); if (p) p->enumerable = 0;
    /* attach port prototype to constructor */
    if (ctor.t == V_OBJ && ctor.u.o) {
        obj_define_data(ctor.u.o, "prototype", v_obj(proto), 0, 0, 0);
        env_define(vm->global, "\001wt_port_ctor", ctor);
    }
    {
        static const char *const mp_order[] = {"postMessage", "start", "constructor", "ref", "unref", "hasRef", "onmessage", "onmessageerror", "close", "on", "once", "off", "addListener", "removeListener", "emit", "listenerCount", "removeAllListeners", NULL};
        builtins_reorder_own(proto, mp_order, 17);
    }
    env_define(vm->global, "\001wt_port_proto", v_obj(proto));
    return proto;
}


/* ---------- real worker processes via fork+pipe ---------- */
static int mwt_write_all(int fd, const void *buf, size_t n) {
    const unsigned char *p = (const unsigned char *)buf;
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) { if (errno == EINTR) continue; return -1; }
        if (w == 0) return -1;
        p += w; n -= (size_t)w;
    }
    return 0;
}
static int mwt_write_frame(int fd, const char *data, size_t len) {
    if (fd < 0) return -1;
    unsigned char h[4]; h[0] = (unsigned char)((len >> 24) & 255); h[1] = (unsigned char)((len >> 16) & 255);
    h[2] = (unsigned char)((len >> 8) & 255); h[3] = (unsigned char)(len & 255);
    if (mwt_write_all(fd, h, 4) != 0) return -1;
    return len ? mwt_write_all(fd, data, len) : 0;
}
static int mwt_read_full(int fd, void *buf, size_t n) {
    unsigned char *p = (unsigned char *)buf;
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, p + got, n - got);
        if (r < 0) { if (errno == EINTR) continue; return -1; }
        if (r == 0) return got == 0 ? 0 : -1;
        got += (size_t)r;
    }
    return 1;
}
static char *mwt_read_frame(int fd, size_t *outlen) {
    unsigned char h[4];
    int r = mwt_read_full(fd, h, 4);
    if (r <= 0) return NULL;
    size_t len = ((size_t)h[0] << 24) | ((size_t)h[1] << 16) | ((size_t)h[2] << 8) | (size_t)h[3];
    if (len > (64u << 20)) return NULL;
    char *buf = xmalloc(len + 1);
    if (len && mwt_read_full(fd, buf, len) <= 0) { free(buf); return NULL; }
    buf[len] = 0; *outlen = len; return buf;
}
static int mwt_send_frame(VM *vm, int fd, Value val) {
    int ok = 0;
    Value bv = mv8x_serialize_value(vm, val, &ok);
    if (!ok) { mwt_rethrow_dom_clone(vm); return -2; }
    unsigned char *p = NULL; int n = 0;
    if (!modb_get_ta_bytes(vm, bv, &p, &n)) { free(p); return -1; }
    int rc = mwt_write_frame(fd, p ? (const char *)p : "", (size_t)n);
    free(p);
    return rc == 0 ? 0 : -1;
}
static Value mwt_decode_frame(VM *vm, const char *data, size_t len) {
    int ok = 0;
    Value r = mv8x_deserialize_bytes(vm, (const unsigned char *)data, (int)len, &ok);
    if (!ok) { if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } return v_undef(); }
    return r;
}
static char *mwt_hex_enc(const unsigned char *p, int n) {
    static const char hx[] = "0123456789abcdef";
    char *s = xmalloc((size_t)n * 2 + 1);
    for (int i = 0; i < n; i++) { s[i*2] = hx[(p[i] >> 4) & 15]; s[i*2+1] = hx[p[i] & 15]; }
    s[(size_t)n * 2] = 0; return s;
}
static unsigned char *mwt_hex_dec(const char *s, int *outn) {
    size_t l = s ? strlen(s) : 0; if (l & 1) return NULL;
    int n = (int)(l / 2); unsigned char *out = xmalloc((size_t)(n > 0 ? n : 1));
    for (int i = 0; i < n; i++) {
        int hi = -1, lo = -1; char a = s[i*2], b = s[i*2+1];
        if (a >= '0' && a <= '9') hi = a - '0'; else if (a >= 'a' && a <= 'f') hi = a - 'a' + 10; else if (a >= 'A' && a <= 'F') hi = a - 'A' + 10;
        if (b >= '0' && b <= '9') lo = b - '0'; else if (b >= 'a' && b <= 'f') lo = b - 'a' + 10; else if (b >= 'A' && b <= 'F') lo = b - 'A' + 10;
        if (hi < 0 || lo < 0) { free(out); return NULL; }
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    *outn = n; return out;
}
static Obj *mwt_worker_list(VM *vm, int create) {
    if (!vm->global_object) return NULL;
    Value lv = get_property(vm, v_obj(vm->global_object), "\001wt_workers");
    if (!vm_stopped(vm) && lv.t == V_OBJ && lv.u.o && lv.u.o->type == OBJ_ARRAY) return lv.u.o;
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (!create) return NULL;
    Obj *arr = obj_new(OBJ_ARRAY);
    obj_define_data(vm->global_object, "\001wt_workers", v_obj(arr), 1, 0, 1);
    return arr;
}
static Value mwt_child_port_obj(VM *vm, int create) {
    Value pv = vm->global_object ? get_property(vm, v_obj(vm->global_object), "\001wt_child_port") : v_undef();
    if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) return pv;
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (!create) return v_undef();
    const char *rds = getenv("CJSC_WORKER_RD"), *wrs = getenv("CJSC_WORKER_WR");
    if (!rds || !wrs) return v_undef();
    Value p = mwt_port_new(vm);
    if (vm_stopped(vm) || p.t != V_OBJ || !p.u.o) return v_undef();
    obj_define_data(p.u.o, "\001wt_ipc_rd", v_num((double)atoi(rds)), 1, 0, 1);
    obj_define_data(p.u.o, "\001wt_ipc_wr", v_num((double)atoi(wrs)), 1, 0, 1);
    obj_define_data(p.u.o, "\001wt_child", v_bool(1), 1, 0, 1);
    if (vm->global_object) obj_define_data(vm->global_object, "\001wt_child_port", p, 1, 0, 1);
    return p;
}
static int mwt_worker_alive(Value wv) {
    if (wv.t != V_OBJ || !wv.u.o) return 0;
    Value ex = obj_get(wv.u.o, "\001wt_exited");
    return !(ex.t == V_BOOL && ex.u.b);
}
static int mwt_has_open(VM *vm) {
    Obj *l = mwt_worker_list(vm, 0);
    if (l) for (int i = 0; i < l->len; i++) if (mwt_worker_alive(l->items[i])) return 1;
    Value cp = mwt_child_port_obj(vm, 0);
    if (cp.t == V_OBJ && cp.u.o && !mwt_flag(vm, cp.u.o, "\001wt_closed") && mwt_flag(vm, cp.u.o, "\001wt_started")) return 1;
    return 0;
}
static void mwt_emit_worker_event(VM *vm, Value wv, const char *evname, int argc2, Value *args2) {
    Value args[4];
    args[0] = v_str(evname);
    for (int i = 0; i < argc2 && i < 3; i++) args[i + 1] = args2[i];
    modn_events_method(vm, wv, argc2 + 1, args, 0, "emit");
}
static int mwt_poll_worker(VM *vm, Value wv) {
    if (wv.t != V_OBJ || !wv.u.o) return 0;
    Obj *w = wv.u.o;
    if (!mwt_worker_alive(wv)) return 0;
    int did = 0, rd = -1, wr = -1, fd_exit = 0;
    Value rv = obj_get(w, "\001wt_rd"), wv2 = obj_get(w, "\001wt_wr"), pv = obj_get(w, "\001wt_pid");
    if (rv.t == V_NUM && rv.u.n >= 0) rd = (int)rv.u.n;
    if (wv2.t == V_NUM && wv2.u.n >= 0) wr = (int)wv2.u.n;
    if (!mwt_flag(vm, w, "\001wt_rd_closed") && rd >= 0) {
        struct pollfd pf; pf.fd = rd; pf.events = POLLIN | POLLHUP; pf.revents = 0;
        if (poll(&pf, 1, 0) > 0) {
            if (pf.revents & (POLLIN | POLLHUP)) {
                size_t len = 0; char *frame = mwt_read_frame(rd, &len);
                if (frame) {
                    Value msg = mwt_decode_frame(vm, frame, len);
                    free(frame);
                    if (!vm_stopped(vm)) { Value m = msg; mwt_emit_worker_event(vm, wv, "message", 1, &m); did = 1; }
                    else { vm->throwing = 0; vm->thrown = v_undef(); }
                } else {
                    close(rd); obj_define_data(w, "\001wt_rd", v_num(-1), 1, 0, 1); mwt_set_flag(vm, w, "\001wt_rd_closed", 1); did = 1;
                }
            }
        }
    }
    if (pv.t == V_NUM && pv.u.n > 0) {
        int status = 0; pid_t wp = waitpid((pid_t)pv.u.n, &status, WNOHANG);
        if (wp > 0 || (wp < 0 && errno == ECHILD)) {
            int code = 0;
            if (wp > 0 && WIFEXITED(status)) code = WEXITSTATUS(status);
            else if (wp > 0 && WIFSIGNALED(status)) code = 128 + WTERMSIG(status);
            if (mwt_flag(vm, w, "\001wt_terminating")) code = 1;
            if (wr >= 0) { close(wr); obj_define_data(w, "\001wt_wr", v_num(-1), 1, 0, 1); }
            if (rd >= 0 && !mwt_flag(vm, w, "\001wt_rd_closed")) { close(rd); obj_define_data(w, "\001wt_rd", v_num(-1), 1, 0, 1); mwt_set_flag(vm, w, "\001wt_rd_closed", 1); }
            mwt_set_flag(vm, w, "\001wt_exited", 1);
            obj_define_data(w, "\001wt_exit_code", v_num((double)code), 1, 0, 1);
            if (code != 0 && !mwt_flag(vm, w, "\001wt_terminating")) {
                char ebuf[64]; snprintf(ebuf, sizeof(ebuf), "Worker exited with code %d", code);
                Value err = modx_make_error(vm, "Error", ebuf, "ERR_WORKER_EXIT");
                Value ea[1] = { err }; mwt_emit_worker_event(vm, wv, "error", 1, ea);
            }
            Value ea[1] = { v_num((double)code) }; mwt_emit_worker_event(vm, wv, "exit", 1, ea);
            Value tp = obj_get(w, "\001wt_term_promise");
            if (tp.t == V_OBJ && tp.u.o) promise_settle(vm, tp.u.o, 1, v_num((double)code));
            Value paths = obj_get(w, "\001wt_tmpfiles");
            if (paths.t == V_OBJ && paths.u.o && paths.u.o->type == OBJ_ARRAY) {
                for (int i = 0; i < paths.u.o->len; i++) { Value p = paths.u.o->items[i]; if (p.t == V_STR && p.u.s) unlink(p.u.s); }
            }
            fd_exit = 1; did = 1;
        }
    }
    (void)fd_exit;
    return did;
}
static int mwt_poll_child(VM *vm) {
    Value cp = mwt_child_port_obj(vm, 0);
    if (cp.t != V_OBJ || !cp.u.o) return 0;
    Obj *p = cp.u.o;
    if (mwt_flag(vm, p, "\001wt_closed") || !mwt_flag(vm, p, "\001wt_started")) return 0;
    Value rdv = obj_get(p, "\001wt_ipc_rd");
    if (rdv.t != V_NUM || rdv.u.n < 0) return 0;
    int rd = (int)rdv.u.n, did = 0;
    struct pollfd pf; pf.fd = rd; pf.events = POLLIN | POLLHUP; pf.revents = 0;
    if (poll(&pf, 1, 0) > 0 && (pf.revents & (POLLIN | POLLHUP))) {
        size_t len = 0; char *frame = mwt_read_frame(rd, &len);
        if (!frame) { mwt_set_flag(vm, p, "\001wt_closed", 1); return 1; }
        Value msg = mwt_decode_frame(vm, frame, len); free(frame);
        if (!vm_stopped(vm)) {
            Value args[2]; args[0] = v_str("message"); args[1] = msg;
            modn_events_method(vm, cp, 2, args, 0, "emit");
            if (!vm_stopped(vm)) {
                Value cb = mwt_hidden(vm, p, "\001wt_onmessage");
                if (value_is_callable_value(cb)) { Value ev = mwt_make_event(vm, msg, cp); if (!vm_stopped(vm)) call_value(vm, cb, cp, 1, &ev); }
            }
        } else { vm->throwing = 0; vm->thrown = v_undef(); }
        did = 1;
    }
    return did;
}
static int mwt_wait(VM *vm) {
    int did = 0;
    Obj *l = mwt_worker_list(vm, 0);
    int any = 0;
    if (l) for (int i = 0; i < l->len; i++) if (mwt_worker_alive(l->items[i])) any = 1;
    Value cp = mwt_child_port_obj(vm, 0);
    if (cp.t == V_OBJ && cp.u.o && !mwt_flag(vm, cp.u.o, "\001wt_closed") && mwt_flag(vm, cp.u.o, "\001wt_started")) any = 1;
    if (!any) return 0;
    usleep(5000);
    if (l) for (int i = 0; i < l->len; i++) if (mwt_worker_alive(l->items[i])) { if (mwt_poll_worker(vm, l->items[i])) did = 1; }
    if (mwt_poll_child(vm)) did = 1;
    return did ? 1 : 1;
}
static void mwt_pump(VM *vm) { (void)vm; }

static Obj *mwt_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    mwt_port_proto(vm);
    Value port_ctor = env_get(vm->global, "\001wt_port_ctor");

    Value mc_ctor = modn_new_fn("MessageChannel", 14211);
    Obj *mc_proto = obj_new(OBJ_OBJECT);
    if (vm->object_proto) mc_proto->proto = vm->object_proto;
    obj_define_data(mc_proto, "constructor", mc_ctor, 1, 0, 1);
    if (mc_ctor.t == V_OBJ && mc_ctor.u.o) obj_define_data(mc_ctor.u.o, "prototype", v_obj(mc_proto), 0, 0, 0);
    env_define(vm->global, "\001wt_mc_proto", v_obj(mc_proto));

    Value bc_ctor = modn_new_fn("BroadcastChannel", 14212);
    Obj *bc_proto = obj_new(OBJ_OBJECT);
    if (vm->object_proto) bc_proto->proto = vm->object_proto;
    obj_define_data(bc_proto, "constructor", bc_ctor, 1, 0, 1);
    obj_define_accessor(bc_proto, "name", modn_new_fn("get name", 14237), v_undef());
    Prop *bp;
    bp = obj_find_prop(bc_proto, "name"); if (bp) bp->enumerable = 0;
    static const struct { const char *name; int mode; } bcm[] = {
        {"close", 14232}, {"postMessage", 14231}, {"ref", 14243}, {"unref", 14244}, {NULL, 0}
    };
    for (int i = 0; bcm[i].name; i++) obj_define_data(bc_proto, bcm[i].name, modn_new_fn(bcm[i].name, (double)bcm[i].mode), 1, 0, 1);
    obj_define_accessor(bc_proto, "onmessage", modn_new_fn("get onmessage", 14233), modn_new_fn("set onmessage", 14234));
    obj_define_accessor(bc_proto, "onmessageerror", modn_new_fn("get onmessageerror", 14235), modn_new_fn("set onmessageerror", 14236));
    bp = obj_find_prop(bc_proto, "onmessage"); if (bp) bp->enumerable = 0;
    bp = obj_find_prop(bc_proto, "onmessageerror"); if (bp) bp->enumerable = 0;
    if (bc_ctor.t == V_OBJ && bc_ctor.u.o) obj_define_data(bc_ctor.u.o, "prototype", v_obj(bc_proto), 0, 0, 0);
    env_define(vm->global, "\001wt_bc_proto", v_obj(bc_proto));

    Value worker_ctor = modn_new_fn("Worker", 14270);
    Obj *wproto = obj_new(OBJ_OBJECT);
    {
        Value em = mod_node_builtin_exports(vm, "events");
        Obj *ep = (em.t == V_OBJ && em.u.o) ? get_property(vm, em, "prototype").u.o : NULL;
        wproto->proto = (ep && ep->type == OBJ_OBJECT) ? ep : vm->object_proto;
    }
    obj_define_data(wproto, "constructor", worker_ctor, 1, 0, 1);
    {
        Prop *cp = obj_find_prop(wproto, "constructor"); if (cp) cp->enumerable = 0;
    }
    static const struct { const char *name; int mode; } wm1[] = {
        {"postMessage", 14271}, {"terminate", 14272}, {"ref", 14273}, {"unref", 14274}, {NULL, 0}
    };
    for (int i = 0; wm1[i].name; i++) obj_define_data(wproto, wm1[i].name, modn_new_fn(wm1[i].name, (double)wm1[i].mode), 1, 0, 1);
    obj_define_accessor(wproto, "threadId", modn_new_fn("get threadId", 14275), v_undef());
    obj_define_accessor(wproto, "threadName", modn_new_fn("get threadName", 14276), v_undef());
    obj_define_accessor(wproto, "stdin", modn_new_fn("get stdin", 14278), v_undef());
    obj_define_accessor(wproto, "stdout", modn_new_fn("get stdout", 14279), v_undef());
    obj_define_accessor(wproto, "stderr", modn_new_fn("get stderr", 14280), v_undef());
    obj_define_accessor(wproto, "resourceLimits", modn_new_fn("get resourceLimits", 14277), v_undef());
    static const struct { const char *name; int mode; } wm2[] = {
        {"getHeapSnapshot", 14292}, {"getHeapStatistics", 14290}, {"cpuUsage", 14291}, {"startCpuProfile", 14293}, {NULL, 0}
    };
    for (int i = 0; wm2[i].name; i++) obj_define_data(wproto, wm2[i].name, modn_new_fn(wm2[i].name, (double)wm2[i].mode), 1, 0, 1);
    { const char *aks[] = {"threadId","threadName","stdin","stdout","stderr","resourceLimits",NULL};
      for (int ai = 0; aks[ai]; ai++) { Prop *ap = obj_find_prop(wproto, aks[ai]); if (ap) ap->enumerable = 0; } }
    if (worker_ctor.t == V_OBJ && worker_ctor.u.o) {
        obj_define_data(worker_ctor.u.o, "prototype", v_obj(wproto), 0, 0, 0);
        env_define(vm->global, "\001wt_worker_proto", v_obj(wproto));
    }

    Obj *share_env = obj_new(OBJ_SYMBOL);
    share_env->name = xstrdup("nodejs.worker_threads.SHARE_ENV");
    share_env->symbol_has_desc = 1;
    share_env->proto = vm->symbol_proto;
    symbol_assign_key(vm, share_env);

    int is_child = getenv("CJSC_WORKER_CHILD") && !strcmp(getenv("CJSC_WORKER_CHILD"), "1");
    Value child_port = v_null(), child_data = v_null(); double child_tid = 0; char *child_name = NULL;
    if (is_child) {
        child_port = mwt_child_port_obj(vm, 1);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); child_port = v_null(); }
        const char *ds = getenv("CJSC_WORKER_DATA");
        if (ds && *ds) {
            int dn = 0; unsigned char *db = mwt_hex_dec(ds, &dn);
            if (db) {
                int dok = 0;
                child_data = mv8x_deserialize_bytes(vm, db, dn, &dok);
                free(db);
                if (!dok) child_data = v_undef();
            } else child_data = v_undef();
        } else child_data = v_undef();
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); child_data = v_undef(); }
        const char *ids = getenv("CJSC_WORKER_ID"); if (ids) child_tid = atof(ids);
        const char *nms = getenv("CJSC_WORKER_NAME"); child_name = (nms && *nms) ? xstrdup(nms) : xstrdup("");
    }
    obj_set(m, "isInternalThread", v_bool(0));
    obj_set(m, "isMainThread", v_bool(!is_child));
    obj_set(m, "MessagePort", port_ctor);
    obj_set(m, "MessageChannel", mc_ctor);
    obj_set(m, "markAsUncloneable", modn_new_fn("markAsUncloneable", 14253));
    obj_set(m, "markAsUntransferable", modn_new_fn("markAsUntransferable", 14251));
    obj_set(m, "isMarkedAsUntransferable", modn_new_fn("isMarkedAsUntransferable", 14252));
    obj_set(m, "moveMessagePortToContext", modn_new_fn("moveMessagePortToContext", 14254));
    obj_set(m, "receiveMessageOnPort", modn_new_fn("receiveMessageOnPort", 14250));
    obj_set(m, "resourceLimits", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(m, "postMessageToThread", modn_new_fn("postMessageToThread", 14257));
    obj_set(m, "threadId", v_num(child_tid));
    obj_set(m, "threadName", v_str(child_name ? child_name : ""));
    free(child_name);
    obj_set(m, "SHARE_ENV", v_obj(share_env));
    obj_set(m, "Worker", worker_ctor);
    obj_set(m, "parentPort", is_child ? child_port : v_null());
    obj_set(m, "workerData", is_child ? child_data : v_null());
    obj_set(m, "BroadcastChannel", bc_ctor);
    obj_set(m, "setEnvironmentData", modn_new_fn("setEnvironmentData", 14255));
    obj_set(m, "getEnvironmentData", modn_new_fn("getEnvironmentData", 14256));

    /* Expose Node's global MessagePort/MessageChannel/BroadcastChannel backed
     * by the real worker_threads implementations (same constructor identity). */
    env_define(vm->global, "MessagePort", port_ctor);
    env_define(vm->global, "MessageChannel", mc_ctor);
    env_define(vm->global, "BroadcastChannel", bc_ctor);
    if (vm->global_object) {
        obj_define_data(vm->global_object, "MessagePort", port_ctor, 1, 0, 1);
        obj_define_data(vm->global_object, "MessageChannel", mc_ctor, 1, 0, 1);
        obj_define_data(vm->global_object, "BroadcastChannel", bc_ctor, 1, 0, 1);
    }
    return m;
}
