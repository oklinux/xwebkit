/* c-JSC node:stream extra utilities: state queries, duplexPair, destroy,
 * default highWaterMark and internal typed-array helpers. Modes 15500-15599. */
static int msx_hwm_byte = 65536;
static int msx_hwm_object = 16;

static Obj *mods_state(VM *vm, Value self);
static int mods_geti(VM *vm, Obj *st, const char *k, int def);
static Value mods_destroy_impl(VM *vm, Value self, int argc, Value *argv);
static Value mods_push_method(VM *vm, Value self, int argc, Value *argv);
static Value mods_end_impl(VM *vm, Value self, int argc, Value *argv);
static void mods_sync_props(VM *vm, Value self, Obj *st);
static Obj *mods_state_new(VM *vm, Value self, int kind);
static Value mods_ctor_value(VM *vm, Value thisv, int kind, int argc, Value *argv);

static Obj *msx_stream_proto(VM *vm, Obj *stream_fn, Obj *ee_proto) {
    (void)vm;
    Obj *sp = obj_new(OBJ_OBJECT);
    sp->proto = ee_proto;
    obj_define_data(sp, "constructor", v_obj(stream_fn), 1, 0, 1);
    return sp;
}
static void msx_stream_init_ee(VM *vm, Obj *self) {
    (void)vm;
    Obj *evs = obj_new(OBJ_OBJECT);
    evs->proto = NULL;
    evs->proto_is_null_explicit = 1;
    obj_define_data(self, "\001events", v_obj(evs), 1, 0, 1);
    obj_define_data(self, "_events", v_obj(evs), 1, 1, 1);
    obj_define_data(self, "_eventsCount", v_num(0), 1, 1, 1);
    obj_define_data(self, "_maxListeners", v_undef(), 1, 1, 1);
}
static Value msx_is_readable(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return v_bool(0);
    Obj *st = mods_state(vm, v);
    if (!st) return v_bool(get_property(vm, v, "readable").t == V_BOOL ? get_property(vm, v, "readable").u.b : 0);
    int kind = mods_geti(vm, st, "\001kind", 0);
    int isR = kind == MODS_K_READABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH;
    if (!isR) return v_bool(0);
    if (mods_geti(vm, st, "\001destroyed", 0)) return v_bool(0);
    if (mods_geti(vm, st, "\001endedOut", 0)) return v_bool(0);
    return v_bool(1);
}
static Value msx_is_writable(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return v_bool(0);
    Obj *st = mods_state(vm, v);
    if (!st) return v_bool(0);
    int kind = mods_geti(vm, st, "\001kind", 0);
    int isW = kind == MODS_K_WRITABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH;
    if (!isW) return v_bool(0);
    if (mods_geti(vm, st, "\001destroyed", 0)) return v_bool(0);
    if (mods_geti(vm, st, "\001endedIn", 0)) return v_bool(0);
    if (mods_geti(vm, st, "\001finished", 0)) return v_bool(0);
    return v_bool(1);
}
static Value msx_is_destroyed(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return v_bool(0);
    Obj *st = mods_state(vm, v);
    if (st) return v_bool(mods_geti(vm, st, "\001destroyed", 0));
    Value dv = get_property(vm, v, "destroyed");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_bool(0); }
    return v_bool(dv.t == V_BOOL ? dv.u.b : 0);
}
static Value msx_is_disturbed(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return v_bool(0);
    Obj *st = mods_state(vm, v);
    if (!st) return v_bool(0);
    if (mods_geti(vm, st, "\001disturbed", 0)) return v_bool(1);
    if (mods_geti(vm, st, "\001endedOut", 0) || mods_geti(vm, st, "\001destroyed", 0)) return v_bool(1);
    return v_bool(0);
}
static Value msx_is_errored(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return v_bool(0);
    Value er = get_property(vm, v, "errored");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_bool(0); }
    return v_bool(er.t != V_UNDEF && er.t != V_NULL);
}
static Value msx_is_arraybuffer_view(VM *vm, int argc, Value *argv) {
    (void)vm;
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) return v_bool(0);
    Obj *o = argv[0].u.o;
    int isTA = o->ta_kind >= 1 && o->ta_kind <= 9;
    int isDV = o->is_dataview != 0;
    return v_bool(isTA || isDV);
}
static Value msx_is_uint8array(VM *vm, int argc, Value *argv) {
    (void)vm;
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) return v_bool(0);
    return v_bool(argv[0].u.o->ta_kind == 1);
}
static Value msx_uint8array_to_buffer(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->ta_kind != 1) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"uint8Array\" argument must be an instance of Uint8Array.");
        return v_undef();
    }
    Obj *src = argv[0].u.o;
    int n = src->ta_length;
    Value out = modb_alloc_raw(vm, n);
    Obj *bo = out.t == V_OBJ ? out.u.o : NULL;
    for (int i = 0; i < n && bo; i++) {
        double d = 0;
        if (!ta_view_get_num(src, i, &d)) d = 0;
        modb_byte_set(bo, i, (unsigned char)(((long long)d) & 0xff));
    }
    return out;
}
static Obj *msx_make_duplex_side(VM *vm, Obj *duplex_proto, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT);
    if (duplex_proto) o->proto = duplex_proto;
    Value sv = v_obj(o);
    Obj *st = mods_state_new(vm, sv, MODS_K_DUPLEX);
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value om = get_property(vm, argv[0], "objectMode");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (om.t == V_BOOL ? om.u.b : (om.t != V_UNDEF && om.t != V_NULL)) obj_set(st, "\001objMode", v_bool(1));
        Value hw = get_property(vm, argv[0], "highWaterMark");
        if (!vm_stopped(vm) && hw.t == V_NUM && hw.u.n > 0) obj_set(st, "\001highWaterMark", hw);
    }
    mods_sync_props(vm, sv, st);
    return o;
}
static Value msx_pair_write(VM *vm, Value thisv, int argc, Value *argv, Obj *fn) {
    (void)thisv;
    Value data = modx_fn_data(vm, fn);
    Value dest = (data.t == V_OBJ && data.u.o) ? get_property(vm, data, "dest") : v_undef();
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (dest.t == V_OBJ && argc > 0) mods_push_method(vm, dest, 1, argv);
    Value cb = argc > 2 ? argv[2] : (argc > 1 ? argv[1] : v_undef());
    if (value_is_callable_value(cb) && !vm_stopped(vm)) {
        Value a = v_null();
        call_value(vm, cb, v_undef(), 1, &a);
    }
    return v_bool(1);
}
static Value msx_pair_final(VM *vm, Value thisv, int argc, Value *argv, Obj *fn) {
    (void)thisv;
    Value data = modx_fn_data(vm, fn);
    Value dest = (data.t == V_OBJ && data.u.o) ? get_property(vm, data, "dest") : v_undef();
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (dest.t == V_OBJ) mods_end_impl(vm, dest, 0, NULL);
    Value cb = argc > 0 ? argv[0] : v_undef();
    if (value_is_callable_value(cb) && !vm_stopped(vm)) {
        Value a = v_null();
        call_value(vm, cb, v_undef(), 1, &a);
    }
    return v_undef();
}
static Value msx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    if (mode == 15500) return msx_is_destroyed(vm, argc > 0 ? argv[0] : v_undef());
    if (mode == 15501) return msx_is_disturbed(vm, argc > 0 ? argv[0] : v_undef());
    if (mode == 15502) return msx_is_errored(vm, argc > 0 ? argv[0] : v_undef());
    if (mode == 15503) return msx_is_readable(vm, argc > 0 ? argv[0] : v_undef());
    if (mode == 15504) return msx_is_writable(vm, argc > 0 ? argv[0] : v_undef());
    if (mode == 15505) { /* duplexPair */
        Value ev = mod_node_builtin_exports(vm, "stream");
        Obj *dp = NULL;
        if (ev.t == V_OBJ && ev.u.o) {
            Value dv = get_property(vm, ev, "Duplex");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (dv.t == V_OBJ && dv.u.o) {
                Value pv = get_property(vm, dv, "prototype");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else if (pv.t == V_OBJ && pv.u.o) dp = pv.u.o;
            }
        }
        Obj *a = msx_make_duplex_side(vm, dp, argc, argv);
        Obj *b = msx_make_duplex_side(vm, dp, argc, argv);
        Value sv = v_obj(a), tv = v_obj(b);
        Obj *h1 = obj_new(OBJ_OBJECT); obj_set(h1, "dest", tv);
        obj_set(a, "_write", modx_fn(vm, "_write", 15510, v_obj(h1)));
        Obj *h2 = obj_new(OBJ_OBJECT); obj_set(h2, "dest", sv);
        obj_set(a, "_final", modx_fn(vm, "_final", 15511, v_obj(h2)));
        Obj *h3 = obj_new(OBJ_OBJECT); obj_set(h3, "dest", sv);
        obj_set(b, "_write", modx_fn(vm, "_write", 15510, v_obj(h3)));
        Obj *h4 = obj_new(OBJ_OBJECT); obj_set(h4, "dest", tv);
        obj_set(b, "_final", modx_fn(vm, "_final", 15511, v_obj(h4)));
        Obj *arr = obj_new(OBJ_ARRAY);
        array_push_raw(arr, sv); array_push_raw(arr, tv);
        return v_obj(arr);
    }
    if (mode == 15506) { /* destroy(stream, error) */
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) {
            vm_throw_type(vm, "The \"stream\" argument must be an object");
            return v_undef();
        }
        return mods_destroy_impl(vm, argv[0], argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
    }
    if (mode == 15507) { /* setDefaultHighWaterMark(isObjectMode, value) */
        if (argc < 2 || argv[0].t != V_BOOL) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"isObjectMode\" argument must be of type boolean.");
            return v_undef();
        }
        if (argv[1].t != V_NUM) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"value\" argument must be of type number.");
            return v_undef();
        }
        double d = argv[1].u.n;
        if (!(d >= 0 && d <= 9007199254740991.0) || d != (double)(long long)d) {
            char msg[200];
            snprintf(msg, sizeof(msg), "The value of \"value\" is out of range. It must be >= 0 && <= 9007199254740991. Received %g", d);
            modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
            return v_undef();
        }
        if (argv[0].u.b) msx_hwm_object = (int)d; else msx_hwm_byte = (int)d;
        return v_undef();
    }
    if (mode == 15508) { /* getDefaultHighWaterMark(isObjectMode) */
        int om = (argc > 0 && argv[0].t == V_BOOL) ? (argv[0].u.b ? 1 : 0) : 0;
        return v_num(om ? msx_hwm_object : msx_hwm_byte);
    }
    if (mode == 15509) { /* Stream base constructor (EventEmitter init) */
        if (vm->native_constructing && thisv.t == V_OBJ && thisv.u.o) {
            msx_stream_init_ee(vm, thisv.u.o);
            return thisv;
        }
        if (thisv.t == V_OBJ && thisv.u.o) {
            msx_stream_init_ee(vm, thisv.u.o);
            return v_undef();
        }
        vm_throw_type(vm, "Cannot read properties of undefined (reading '_events')");
        return v_undef();
    }
    if (mode == 15510) return msx_pair_write(vm, thisv, argc, argv, fn);
    if (mode == 15511) return msx_pair_final(vm, thisv, argc, argv, fn);
    if (mode == 15512) return msx_is_arraybuffer_view(vm, argc, argv);
    if (mode == 15513) return msx_is_uint8array(vm, argc, argv);
    if (mode == 15514) return msx_uint8array_to_buffer(vm, argc, argv);
    return v_undef();
}
