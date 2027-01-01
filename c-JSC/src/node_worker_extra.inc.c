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
    if (mode >= 14270 && mode < 14271) { /* Worker constructor: explicit unsupported */
        if (!vm->native_constructing) {
            vm_throw_type(vm, "Class constructor Worker cannot be invoked without 'new'");
            return v_undef();
        }
        if (argc < 1 || argv[0].t == V_UNDEF) {
            modn_throw_code(vm, "TypeError", "ERR_MISSING_ARGS", "The \"filename\" argument must be specified");
            return v_undef();
        }
        Value err = modx_make_error(vm, "Error", "Worker threads are not supported in c-JSC", "ERR_WORKER_NOT_SUPPORTED");
        vm->throwing = 1; vm->thrown = err;
        return v_undef();
    }
    if (mode >= 14271 && mode < 14272) { /* Worker.prototype.postMessage no-op/throw */
        Value err = modx_make_error(vm, "Error", "Worker threads are not supported in c-JSC", "ERR_WORKER_NOT_SUPPORTED");
        vm->throwing = 1; vm->thrown = err;
        return v_undef();
    }
    if (mode >= 14272 && mode < 14273) { /* terminate() resolved promise */
        Obj *p = promise_new(vm);
        promise_settle(vm, p, 1, v_num(0));
        return v_obj(p);
    }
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
    env_define(vm->global, "\001wt_port_proto", v_obj(proto));
    return proto;
}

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
    if (vm->object_proto) wproto->proto = vm->object_proto;
    obj_define_data(wproto, "constructor", worker_ctor, 1, 0, 1);
    static const struct { const char *name; int mode; } wm[] = {
        {"postMessage", 14271}, {"terminate", 14272}, {NULL, 0}
    };
    for (int i = 0; wm[i].name; i++) obj_define_data(wproto, wm[i].name, modn_new_fn(wm[i].name, (double)wm[i].mode), 1, 0, 1);
    if (worker_ctor.t == V_OBJ && worker_ctor.u.o) obj_define_data(worker_ctor.u.o, "prototype", v_obj(wproto), 0, 0, 0);

    Obj *share_env = obj_new(OBJ_SYMBOL);
    share_env->name = xstrdup("nodejs.worker_threads.SHARE_ENV");
    share_env->symbol_has_desc = 1;
    share_env->proto = vm->symbol_proto;
    symbol_assign_key(vm, share_env);

    obj_set(m, "isInternalThread", v_bool(0));
    obj_set(m, "isMainThread", v_bool(1));
    obj_set(m, "MessagePort", port_ctor);
    obj_set(m, "MessageChannel", mc_ctor);
    obj_set(m, "markAsUncloneable", modn_new_fn("markAsUncloneable", 14253));
    obj_set(m, "markAsUntransferable", modn_new_fn("markAsUntransferable", 14251));
    obj_set(m, "isMarkedAsUntransferable", modn_new_fn("isMarkedAsUntransferable", 14252));
    obj_set(m, "moveMessagePortToContext", modn_new_fn("moveMessagePortToContext", 14254));
    obj_set(m, "receiveMessageOnPort", modn_new_fn("receiveMessageOnPort", 14250));
    obj_set(m, "resourceLimits", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(m, "postMessageToThread", modn_new_fn("postMessageToThread", 14257));
    obj_set(m, "threadId", v_num(0));
    obj_set(m, "threadName", v_str(""));
    obj_set(m, "SHARE_ENV", v_obj(share_env));
    obj_set(m, "Worker", worker_ctor);
    obj_set(m, "parentPort", v_null());
    obj_set(m, "workerData", v_null());
    obj_set(m, "BroadcastChannel", bc_ctor);
    obj_set(m, "setEnvironmentData", modn_new_fn("setEnvironmentData", 14255));
    obj_set(m, "getEnvironmentData", modn_new_fn("getEnvironmentData", 14256));

    /* Expose Node's global MessageChannel/BroadcastChannel backed by the real
     * worker_threads implementations. */
    env_define(vm->global, "MessageChannel", mc_ctor);
    env_define(vm->global, "BroadcastChannel", bc_ctor);
    if (vm->global_object) {
        obj_set(vm->global_object, "MessageChannel", mc_ctor);
        obj_set(vm->global_object, "BroadcastChannel", bc_ctor);
    }
    return m;
}
