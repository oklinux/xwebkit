/* c-JSC Node _stream_wrap builtin: JSStreamSocket wrapper around a
 * stream-like handle, delegating readStart/readStop/write/shutdown/close.
 * Pure C99/libc. */
static Obj *msw_proto(VM *vm);
static Value msw_ctor_value(VM *vm);
static Value msw_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);

static Value msw_handle_fn(VM *vm, Value h, const char *name, int argc, Value *argv) {
    if (h.t != V_OBJ || !h.u.o) return v_undef();
    Value f = get_property(vm, h, name);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (value_is_callable_value(f)) return call_value(vm, f, h, argc, argv);
    return v_undef();
}
static int msw_prop_truthy(VM *vm, Value h, const char *name) {
    if (h.t != V_OBJ || !h.u.o) return 0;
    Value v = get_property(vm, h, name);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    return value_to_bool(v);
}
static Obj *msw_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Value ev = mod_node_builtin_exports(vm, "events");
    Obj *eep = vm->object_proto;
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = get_property(vm, ev, "EventEmitter");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (ee.t == V_OBJ && ee.u.o) {
            Value p = get_property(vm, ee, "prototype");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (p.t == V_OBJ && p.u.o) eep = p.u.o;
        }
    }
    proto = obj_new(OBJ_OBJECT); proto->proto = eep;
    Value ctor = msw_ctor_value(vm);
    obj_define_data(proto, "constructor", ctor, 1, 0, 1);
    { Prop *cp = obj_find_prop(proto, "constructor"); if (cp) cp->enumerable = 0; }
    const char *ms[] = {"isClosing","readStart","readStop","doShutdown","finishShutdown","doWrite","finishWrite","doClose",NULL};
    for (int i = 0; ms[i]; i++) {
        Value f = modx_fn(vm, ms[i], 14702, v_undef());
        obj_set(proto, ms[i], f);
        Prop *p = obj_find_prop(proto, ms[i]);
        if (p) { p->enumerable = 0; p->configurable = 1; p->writable = 1; }
    }
    obj_define_data(proto, "undefined", v_undef(), 0, 0, 1);
    return proto;
}
static Value msw_ctor_value(VM *vm) {
    Value v = env_get(vm->global, "\001msw_ctor");
    if (v.t == V_OBJ && v.u.o) return v;
    Obj *fn = obj_new(OBJ_NATIVE);
    fn->native_id = B_NODE_BUILTIN; fn->name = xstrdup("JSStreamSocket");
    fn->proto = vm->function_proto; fn->helper_items = v_num(14701);
    v = v_obj(fn);
    obj_define_data(fn, "length", v_num(1), 0, 0, 1);
    obj_define_data(fn, "name", v_str("JSStreamSocket"), 0, 0, 1);
    env_define(vm->global, "\001msw_ctor", v);
    Obj *proto = msw_proto(vm);
    obj_define_data(fn, "prototype", v_obj(proto), 0, 0, 1);
    obj_define_data(fn, "StreamWrap", v, 1, 0, 1);
    return v;
}
static Value msw_make_instance(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = msw_proto(vm);
    Obj *evs = obj_new(OBJ_OBJECT); evs->proto = NULL; evs->proto_is_null_explicit = 1;
    obj_set(o, "_events", v_obj(evs));
    obj_set(o, "_eventsCount", v_num(0));
    obj_set(o, "_maxListeners", v_undef());
    if (argc < 1 || argv[0].t == V_UNDEF) {
        vm_throw_type(vm, "Cannot read properties of undefined (reading 'pause')");
        return v_undef();
    }
    if (argv[0].t == V_NULL) {
        vm_throw_type(vm, "Cannot read properties of null (reading 'pause')");
        return v_undef();
    }
    Value h = argv[0];
    if (h.t != V_OBJ || !h.u.o) { vm_throw_type(vm, "stream.pause is not a function"); return v_undef(); }
    Value pause = get_property(vm, h, "pause");
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable_value(pause)) { vm_throw_type(vm, "stream.pause is not a function"); return v_undef(); }
    call_value(vm, pause, h, 0, NULL);
    if (vm_stopped(vm)) return v_undef();
    Value on = get_property(vm, h, "on");
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable_value(on)) { vm_throw_type(vm, "stream.on is not a function"); return v_undef(); }
    Value once = get_property(vm, h, "once");
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable_value(once)) { vm_throw_type(vm, "stream.once is not a function"); return v_undef(); }
    obj_set(o, "_handle", h);
    obj_set(o, "reading", v_bool(0));
    obj_set(o, "destroyed", v_bool(0));
    obj_set(o, "_closing", v_bool(0));
    return v_obj(o);
}
static Value msw_method(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Value h = get_property(vm, thisv, "_handle");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (!strcmp(nm, "isClosing")) {
        if (msw_prop_truthy(vm, thisv, "_closing") || msw_prop_truthy(vm, thisv, "destroyed") || msw_prop_truthy(vm, h, "closing")) return v_bool(1);
        return v_bool(0);
    }
    if (!strcmp(nm, "readStart")) {
        obj_set(thisv.u.o, "reading", v_bool(1));
        msw_handle_fn(vm, h, "readStart", 0, NULL);
        return v_undef();
    }
    if (!strcmp(nm, "readStop")) {
        obj_set(thisv.u.o, "reading", v_bool(0));
        msw_handle_fn(vm, h, "readStop", 0, NULL);
        return v_undef();
    }
    if (!strcmp(nm, "doShutdown")) {
        Value cb = v_undef();
        for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) cb = argv[i];
        obj_set(thisv.u.o, "_closing", v_bool(1));
        if (cb.t == V_OBJ) {
            Value a[3]; a[0] = cb; a[1] = v_undef(); a[2] = v_bool(1);
            if (h.t == V_OBJ && h.u.o) {
                Value sh = get_property(vm, h, "shutdown");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else if (value_is_callable_value(sh)) {
                    call_value(vm, sh, h, 1, &cb);
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                    else return v_bool(1);
                }
            }
            call_value(vm, cb, v_undef(), 2, a + 1);
        }
        return v_bool(1);
    }
    if (!strcmp(nm, "finishShutdown")) {
        for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) {
            Value a[2] = { v_undef(), v_bool(1) };
            call_value(vm, argv[i], v_undef(), 2, a);
            return v_undef();
        }
        return v_undef();
    }
    if (!strcmp(nm, "doWrite")) {
        Value data = argc > 0 ? argv[0] : v_undef(), cb = v_undef();
        for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) cb = argv[i];
        if (h.t == V_OBJ && h.u.o) {
            Value wb = get_property(vm, h, "writeBuffer");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (value_is_callable_value(wb)) {
                Value a[2] = { data, cb };
                return call_value(vm, wb, h, cb.t == V_OBJ ? 2 : 1, a);
            }
            Value wr = get_property(vm, h, "write");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (value_is_callable_value(wr)) {
                Value a[2] = { data, cb };
                Value r = call_value(vm, wr, h, cb.t == V_OBJ ? 2 : 1, a);
                if (cb.t == V_OBJ) return cb;
                return r;
            }
        }
        if (cb.t == V_OBJ) return cb;
        return v_bool(1);
    }
    if (!strcmp(nm, "finishWrite")) {
        for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) {
            Value a[2] = { v_undef(), v_bool(1) };
            return call_value(vm, argv[i], v_undef(), 2, a);
        }
        return v_undef();
    }
    if (!strcmp(nm, "doClose")) {
        obj_set(thisv.u.o, "_closing", v_bool(1));
        obj_set(thisv.u.o, "destroyed", v_bool(1));
        msw_handle_fn(vm, h, "close", 0, NULL);
        for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) {
            call_value(vm, argv[i], v_undef(), 0, NULL);
        }
        return v_undef();
    }
    return v_undef();
}
static Value msw_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn;
    if (mode >= 14701 && mode < 14702) return msw_make_instance(vm, argc, argv);
    if (mode >= 14700 && mode < 14701) return msw_ctor_value(vm);
    if (mode >= 14702 && mode < 14703) return msw_method(vm, thisv, argc, argv, name ? name : "");
    return v_undef();
}
