/* c-JSC node:test extras: exact export/static shape, MockTracker API,
 * TestContext prototype surface, snapshot helpers. Pure C99. */

static Value mte2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void mte2_clear_key(Obj *o, const char *k);

static void mte2_set_prop(Obj *o, const char *k, Value v, int en) {
    Prop *p = obj_find_prop(o, k);
    if (!p) {
        obj_define_data(o, k, v, 1, en, 1);
        return;
    }
    p->val = v; p->accessor = 0; p->getter = v_undef(); p->setter = v_undef();
    p->writable = 1; p->enumerable = en; p->configurable = 1;
}
/* ---- mocked function context ---- */
static Obj *mte2_mockfn_proto(VM *vm) {
    Value pv = mctr_hidden(vm, "\001mte2_mockfn_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    Value ctor = modx_fn(vm, "MockFunctionContext", 16099, v_undef());
    function_define_meta(ctor.u.o, "MockFunctionContext", 0);
    obj_define_data(p, "constructor", ctor, 1, 0, 1);
    Value g_calls = modx_fn(vm, "calls", 16015, v_undef());
    obj_define_accessor(p, "calls", g_calls, v_undef());
    Prop *cp = obj_find_prop(p, "calls"); if (cp) { cp->enumerable = 0; cp->configurable = 1; }
    Value fc = modx_fn(vm, "callCount", 16015, v_undef()); function_define_meta(fc.u.o, "callCount", 0);
    obj_define_data(p, "callCount", fc, 1, 0, 1);
    Value fmi = modx_fn(vm, "mockImplementation", 16012, v_undef()); function_define_meta(fmi.u.o, "mockImplementation", 1);
    obj_define_data(p, "mockImplementation", fmi, 1, 0, 1);
    Value fmio = modx_fn(vm, "mockImplementationOnce", 16013, v_undef()); function_define_meta(fmio.u.o, "mockImplementationOnce", 1);
    obj_define_data(p, "mockImplementationOnce", fmio, 1, 0, 1);
    Value fr = modx_fn(vm, "restore", 16014, v_undef()); function_define_meta(fr.u.o, "restore", 0);
    obj_define_data(p, "restore", fr, 1, 0, 1);
    Value frc = modx_fn(vm, "resetCalls", 16014, v_undef()); function_define_meta(frc.u.o, "resetCalls", 0);
    obj_define_data(p, "resetCalls", frc, 1, 0, 1);
    mctr_set_hidden(vm, "\001mte2_mockfn_proto", v_obj(p));
    return p;
}

static Value mte2_make_mock_fn(VM *vm, Value impl, const char *name, int has_name);

/* state struct stored as hidden object:
 * \001calls array, \001results array, \001impl, \001queue array, \001count num,
 * \001target function, \001restore value, \001name str, \001len num */
static Value mte2_mockobj_for_state(VM *vm, Obj *state) {
    Obj *mo = obj_new(OBJ_OBJECT);
    mo->proto = mte2_mockfn_proto(vm);
    /* bind state into each method's helper data via closures */
    Value f_calls = modx_fn(vm, "calls", 16015, v_obj(state));
    Value f_cc = modx_fn(vm, "callCount", 16015, v_obj(state)); function_define_meta(f_cc.u.o, "callCount", 0);
    Value f_mi = modx_fn(vm, "mockImplementation", 16012, v_obj(state)); function_define_meta(f_mi.u.o, "mockImplementation", 1);
    Value f_mio = modx_fn(vm, "mockImplementationOnce", 16013, v_obj(state)); function_define_meta(f_mio.u.o, "mockImplementationOnce", 1);
    Value f_rs = modx_fn(vm, "restore", 16014, v_obj(state)); function_define_meta(f_rs.u.o, "restore", 0);
    Value f_rc = modx_fn(vm, "resetCalls", 16014, v_obj(state)); function_define_meta(f_rc.u.o, "resetCalls", 0);
    (void)mo->proto; (void)f_calls;
    /* instance-level non-enumerable data props shadow prototype; own props hidden from Object.keys */
    obj_define_data(mo, "calls", get_property(vm, v_obj(state), "\001calls"), 1, 0, 1);
    obj_define_data(mo, "callCount", f_cc, 1, 0, 1);
    obj_define_data(mo, "mockImplementation", f_mi, 1, 0, 1);
    obj_define_data(mo, "mockImplementationOnce", f_mio, 1, 0, 1);
    obj_define_data(mo, "restore", f_rs, 1, 0, 1);
    obj_define_data(mo, "resetCalls", f_rc, 1, 0, 1);
    return v_obj(mo);
}

static Value mte2_make_mock_fn_state(VM *vm, Value impl, const char *name, int has_name) {
    Obj *state = obj_new(OBJ_OBJECT);
    obj_set(state, "\001calls", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(state, "\001results", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(state, "\001impl", impl);
    obj_set(state, "\001queue", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(state, "\001count", v_num(0));
    Value fv = modx_fn(vm, "", 16010, v_obj(state));
    Obj *f = fv.u.o;
    int len = 0;
    if (impl.t == V_OBJ && impl.u.o) {
        Value lv = get_property(vm, impl, "length");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); lv = v_num(0); }
        if (lv.t == V_NUM && lv.u.n > 0) len = (int)lv.u.n;
    }
    function_define_meta(f, (has_name && name) ? name : "", len);
    obj_set(state, "\001target", fv);
    Value mo = mte2_mockobj_for_state(vm, state);
    obj_define_data(f, "mock", mo, 1, 0, 1);
    return fv;
}
static Value mte2_make_mock_fn(VM *vm, Value impl, const char *name, int has_name) {
    return mte2_make_mock_fn_state(vm, impl, name, has_name);
}

static Value mte2_mock_track(VM *vm) {
    Value arr = mctr_hidden(vm, "\001mte2_mock_fns");
    if (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) return arr;
    arr = v_obj(obj_new(OBJ_ARRAY));
    mctr_set_hidden(vm, "\001mte2_mock_fns", arr);
    return arr;
}
static Value mte2_restore_list(VM *vm) {
    Value arr = mctr_hidden(vm, "\001mte2_restores");
    if (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) return arr;
    arr = v_obj(obj_new(OBJ_ARRAY));
    mctr_set_hidden(vm, "\001mte2_restores", arr);
    return arr;
}

static Prop *mte2_find_raw(Obj *o, const char *key) {
    if (!o || !key) return NULL;
    return obj_find_prop(o, key);
}
static void mte2_restore_record(VM *vm, Value rec) {
    if (rec.t != V_OBJ || !rec.u.o) return;
    Value ob = get_property(vm, rec, "obj");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    Value nm = get_property(vm, rec, "key");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    Value had = get_property(vm, rec, "had");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (ob.t != V_OBJ || !ob.u.o || nm.t != V_STR || !nm.u.s) return;
    Obj *o = ob.u.o; const char *k = nm.u.s;
    int hadp = (had.t == V_BOOL && had.u.b);
    if (!hadp) { delete_property_value(vm, ob, k); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } return; }
    Value isacc = get_property(vm, rec, "accessor");
    Value oval = get_property(vm, rec, "val");
    Value og = get_property(vm, rec, "getter");
    Value os = get_property(vm, rec, "setter");
    Value oen = get_property(vm, rec, "enumerable");
    Value owr = get_property(vm, rec, "writable");
    Value ocf = get_property(vm, rec, "configurable");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    Prop *p = obj_find_prop(o, k);
    if (!p) {
        p = xmalloc(sizeof(Prop)); memset(p, 0, sizeof(*p));
        p->key = xstrdup(k); p->val = v_undef(); p->getter = v_undef(); p->setter = v_undef();
        p->next = NULL; prop_insert_ordered(o, p);
    }
    int acc = (isacc.t == V_BOOL && isacc.u.b);
    p->accessor = acc;
    p->val = acc ? v_undef() : oval;
    p->getter = og; p->setter = os;
    p->enumerable = (oen.t == V_BOOL) ? oen.u.b : 1;
    p->writable = (owr.t == V_BOOL) ? owr.u.b : 1;
    p->configurable = (ocf.t == V_BOOL) ? ocf.u.b : 1;
}
static Value mte2_record_for(VM *vm, Value obj, const char *key) {
    Value arr = mte2_restore_list(vm);
    if (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) {
        for (int i = arr.u.o->len - 1; i >= 0; i--) {
            Value r = arr.u.o->items[i];
            if (r.t != V_OBJ || !r.u.o) continue;
            Value ro = get_property(vm, r, "obj"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            Value rk = get_property(vm, r, "key"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            if (ro.t == V_OBJ && ro.u.o == obj.u.o && rk.t == V_STR && rk.u.s && !strcmp(rk.u.s, key)) return r;
        }
    }
    return v_undef();
}
static Value mte2_save_record(VM *vm, Value obj, const char *key) {
    Value existing = mte2_record_for(vm, obj, key);
    if (existing.t == V_OBJ) return existing;
    Obj *rec = obj_new(OBJ_OBJECT);
    obj_set(rec, "obj", obj);
    obj_set(rec, "key", v_str(key));
    Prop *p = mte2_find_raw(obj.u.o, key);
    obj_set(rec, "had", v_bool(p != NULL));
    if (p) {
        obj_set(rec, "accessor", v_bool(p->accessor));
        obj_set(rec, "val", p->val);
        obj_set(rec, "getter", p->getter);
        obj_set(rec, "setter", p->setter);
        obj_set(rec, "enumerable", v_bool(p->enumerable));
        obj_set(rec, "writable", v_bool(p->writable));
        obj_set(rec, "configurable", v_bool(p->configurable));
    } else {
        obj_set(rec, "accessor", v_bool(0));
        obj_set(rec, "val", v_undef());
        obj_set(rec, "getter", v_undef());
        obj_set(rec, "setter", v_undef());
        obj_set(rec, "enumerable", v_bool(1));
        obj_set(rec, "writable", v_bool(1));
        obj_set(rec, "configurable", v_bool(1));
    }
    Value arr = mte2_restore_list(vm);
    array_push_raw(arr.u.o, v_obj(rec));
    return v_obj(rec);
}
static void mte2_prop_define_like(Obj *o, const char *key, Value val, Prop *like) {
    int w = like ? like->writable : 1;
    int e = like ? like->enumerable : 1;
    int c = like ? like->configurable : 1;
    Prop *p = obj_find_prop(o, key);
    if (!p) {
        p = xmalloc(sizeof(Prop)); memset(p, 0, sizeof(*p));
        p->key = xstrdup(key); p->val = v_undef(); p->getter = v_undef(); p->setter = v_undef();
        p->next = NULL; prop_insert_ordered(o, p);
    }
    p->accessor = 0; p->val = val; p->writable = w; p->enumerable = e; p->configurable = c;
}
static void mte2_acc_define_like(Obj *o, const char *key, Value getter, Value setter, Prop *like) {
    int e = like ? like->enumerable : 1;
    int c = like ? like->configurable : 1;
    Prop *p = obj_find_prop(o, key);
    if (!p) {
        p = xmalloc(sizeof(Prop)); memset(p, 0, sizeof(*p));
        p->key = xstrdup(key); p->val = v_undef(); p->getter = v_undef(); p->setter = v_undef();
        p->next = NULL; prop_insert_ordered(o, p);
    }
    p->accessor = 1; p->val = v_undef(); p->getter = getter; p->setter = setter;
    p->writable = 0; p->enumerable = e; p->configurable = c;
}

static Value mte2_mock_timers_proto(VM *vm) {
    Value pv = mctr_hidden(vm, "\001mte2_mock_timers_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    Value ctor = modx_fn(vm, "MockTimers", 16099, v_undef()); function_define_meta(ctor.u.o, "MockTimers", 0);
    obj_define_data(p, "constructor", ctor, 1, 0, 1);
    const char *names[] = {"tick","enable","setTime","reset","runAll",NULL};
    const int lens[] = {1,1,1,0,0};
    for (int i = 0; names[i]; i++) {
        Value f = modx_fn(vm, names[i], 16027, v_undef());
        function_define_meta(f.u.o, names[i], lens[i]);
        obj_define_data(p, names[i], f, 1, 0, 1);
    }
    mctr_set_hidden(vm, "\001mte2_mock_timers_proto", v_obj(p));
    return v_obj(p);
}
static Value mte2_make_mock_tracker(VM *vm) {
    Value pv = mctr_hidden(vm, "\001mte2_mock_tracker_proto");
    Obj *p;
    if (pv.t == V_OBJ && pv.u.o) p = pv.u.o;
    else {
        p = obj_new(OBJ_OBJECT);
        if (vm->object_proto) p->proto = vm->object_proto;
        Value ctor = modx_fn(vm, "MockTracker", 16099, v_undef()); function_define_meta(ctor.u.o, "MockTracker", 0);
        obj_define_data(p, "constructor", ctor, 1, 0, 1);
        struct { const char *n; int len; double mode; } ms[] = {
            {"timers",0,16027},{"fn",0,16020},{"method",2,16021},{"getter",2,16022},
            {"setter",2,16023},{"property",3,16024},{"reset",0,16025},{"restoreAll",0,16026}
        };
        for (int i = 0; i < 8; i++) {
            Value f = modx_fn(vm, ms[i].n, ms[i].mode, v_undef());
            function_define_meta(f.u.o, ms[i].n, ms[i].len);
            obj_define_data(p, ms[i].n, f, 1, 0, 1);
        }
        mctr_set_hidden(vm, "\001mte2_mock_tracker_proto", v_obj(p));
    }
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = p;
    /* timers object with prototype methods */
    Obj *t = obj_new(OBJ_OBJECT);
    Value tp = mte2_mock_timers_proto(vm);
    if (tp.t == V_OBJ && tp.u.o) t->proto = tp.u.o;
    obj_define_data(o, "timers", v_obj(t), 1, 0, 1);
    return v_obj(o);
}

static Value mte2_impl_forward_task(VM *vm, Value thisv, int argc, Value *argv, Value orig, int kind) {
    /* kind 0=getter 1=setter */
    if (kind == 0) {
        if (!value_is_callable_value(orig)) return v_undef();
        return call_value(vm, orig, thisv, argc, argv);
    } else if (kind == 1) {
        if (!value_is_callable_value(orig)) return v_undef();
        return call_value(vm, orig, thisv, argc, argv);
    }
    return v_undef();
}

static Value mte2_mock_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    if (mode == 16010) {
        /* mocked function invocation */
        Value state = modx_fn_data(vm, fn);
        if (state.t != V_OBJ || !state.u.o) return v_undef();
        Value impl = get_property(vm, state, "\001impl");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); impl = v_undef(); }
        Value q = get_property(vm, state, "\001queue");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); q = v_undef(); }
        if (q.t == V_OBJ && q.u.o && q.u.o->type == OBJ_ARRAY && q.u.o->len > 0) {
            impl = q.u.o->items[0];
            for (int i = 1; i < q.u.o->len; i++) q.u.o->items[i-1] = q.u.o->items[i];
            q.u.o->len--;
        }
        Value cnt = get_property(vm, state, "\001count");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); cnt = v_num(0); }
        obj_set(state.u.o, "\001count", v_num((cnt.t == V_NUM ? cnt.u.n : 0) + 1));
        Obj *call = obj_new(OBJ_OBJECT);
        Obj *aa = obj_new(OBJ_ARRAY);
        for (int i = 0; i < argc; i++) array_push_raw(aa, argv[i]);
        obj_set(call, "arguments", v_obj(aa));
        obj_set(call, "error", v_undef());
        obj_set(call, "result", v_undef());
        Value stackv = v_undef();
        if (vm->global_object) {
            Value ev = env_get(vm->global, "Error");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ev = v_undef(); }
            if (value_is_callable_value(ev)) {
                Value se = call_value(vm, ev, v_undef(), 0, NULL);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else {
                    stackv = get_property(vm, se, "stack");
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); stackv = v_undef(); }
                }
            }
        }
        obj_set(call, "stack", stackv);
        Value target = get_property(vm, state, "\001target");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); target = v_undef(); }
        obj_set(call, "target", target);
        obj_set(call, "this", thisv);
        Value calls = get_property(vm, state, "\001calls");
        if (calls.t == V_OBJ && calls.u.o && calls.u.o->type == OBJ_ARRAY) array_push_raw(calls.u.o, v_obj(call));
        Value results = get_property(vm, state, "\001results");
        if (!value_is_callable_value(impl)) {
            Obj *rr = obj_new(OBJ_OBJECT); obj_set(rr, "type", v_str("return")); obj_set(rr, "value", v_undef());
            if (results.t == V_OBJ && results.u.o && results.u.o->type == OBJ_ARRAY) array_push_raw(results.u.o, v_obj(rr));
            return v_undef();
        }
        Value res = call_value(vm, impl, thisv, argc, argv);
        if (vm_stopped(vm)) {
            Value ex = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
            obj_set(call, "error", ex);
            Obj *rr = obj_new(OBJ_OBJECT); obj_set(rr, "type", v_str("throw")); obj_set(rr, "error", ex);
            if (results.t == V_OBJ && results.u.o && results.u.o->type == OBJ_ARRAY) array_push_raw(results.u.o, v_obj(rr));
            vm->throwing = 1; vm->thrown = ex;
            return v_undef();
        }
        obj_set(call, "result", res);
        Obj *rr = obj_new(OBJ_OBJECT); obj_set(rr, "type", v_str("return")); obj_set(rr, "value", res);
        if (results.t == V_OBJ && results.u.o && results.u.o->type == OBJ_ARRAY) array_push_raw(results.u.o, v_obj(rr));
        return res;
    }
    if (mode == 16015) {
        Value state = modx_fn_data(vm, fn);
        if (state.t != V_OBJ || !state.u.o) return v_undef();
        if (!strcmp(name, "calls")) return get_property(vm, state, "\001calls");
        Value cnt = get_property(vm, state, "\001count");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); cnt = v_num(0); }
        return v_num(cnt.t == V_NUM ? cnt.u.n : 0);
    }
    if (mode == 16012 || mode == 16013) {
        Value state = modx_fn_data(vm, fn);
        if (state.t == V_OBJ && state.u.o) {
            Value impl = argc > 0 ? argv[0] : v_undef();
            if (mode == 16012) obj_set(state.u.o, "\001impl", impl);
            else {
                Value q = get_property(vm, state, "\001queue");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); q = v_undef(); }
                if (q.t == V_OBJ && q.u.o && q.u.o->type == OBJ_ARRAY) array_push_raw(q.u.o, impl);
            }
        }
        return v_undef();
    }
    if (mode == 16014) {
        Value state = modx_fn_data(vm, fn);
        if (state.t == V_OBJ && state.u.o) {
            if (!strcmp(name, "resetCalls")) {
                Value calls = get_property(vm, state, "\001calls");
                if (calls.t == V_OBJ && calls.u.o && calls.u.o->type == OBJ_ARRAY) calls.u.o->len = 0;
                Value results = get_property(vm, state, "\001results");
                if (results.t == V_OBJ && results.u.o && results.u.o->type == OBJ_ARRAY) results.u.o->len = 0;
                obj_set(state.u.o, "\001count", v_num(0));
            } else {
                Value rest = get_property(vm, state, "\001restore");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); rest = v_undef(); }
                if (rest.t == V_OBJ && rest.u.o) mte2_restore_record(vm, rest);
            }
        }
        return v_undef();
    }
    if (mode == 16020) {
        Value impl = (argc > 0 && value_is_callable_value(argv[0])) ? argv[0] : v_undef();
        const char *nm = NULL; int has_name = 0;
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value nv = get_property(vm, argv[1], "name");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (nv.t == V_STR && nv.u.s) { nm = nv.u.s; has_name = 1; }
        }
        Value mf = mte2_make_mock_fn(vm, impl, nm, has_name);
        array_push_raw(mte2_mock_track(vm).u.o, mf);
        return mf;
    }
    if (mode == 16021) {
        if (argc < 2 || argv[0].t != V_OBJ || !argv[0].u.o || argv[1].t != V_STR) {
            vm_throw_type(vm, "The \"object\" and \"methodName\" arguments are required");
            return v_undef();
        }
        Obj *o = argv[0].u.o; const char *key = argv[1].u.s ? argv[1].u.s : "";
        Prop *p = mte2_find_raw(o, key);
        Value orig = p ? (p->accessor ? v_undef() : p->val) : v_undef();
        Value impl = (argc > 2) ? argv[2] : (value_is_callable_value(orig) ? orig : v_undef());
        Value rec = mte2_save_record(vm, argv[0], key);
        Value mf = mte2_make_mock_fn(vm, impl, NULL, 0);
        Value st = modx_fn_data(vm, mf.u.o);
        if (st.t == V_OBJ && st.u.o) obj_set(st.u.o, "\001restore", rec);
        mte2_prop_define_like(o, key, mf, p);
        array_push_raw(mte2_mock_track(vm).u.o, mf);
        return mf;
    }
    if (mode == 16022 || mode == 16023) {
        if (argc < 2 || argv[0].t != V_OBJ || !argv[0].u.o || argv[1].t != V_STR) {
            vm_throw_type(vm, "The \"object\" and \"methodName\" arguments are required");
            return v_undef();
        }
        Obj *o = argv[0].u.o; const char *key = argv[1].u.s ? argv[1].u.s : "";
        Prop *p = mte2_find_raw(o, key);
        int isget = (mode == 16022);
        Value orig = p ? (isget ? p->getter : p->setter) : v_undef();
        Value supplied = (argc > 2) ? argv[2] : v_undef();
        Value impl = supplied;
        if (!value_is_callable_value(impl)) {
            /* build forwarding function */
            Obj *h = obj_new(OBJ_OBJECT);
            obj_set(h, "\001orig", orig);
            obj_set(h, "\001kind", v_num(isget ? 0 : 1));
            impl = modx_fn(vm, isget ? "getter" : "setter", 16018, v_obj(h));
        }
        Value rec = mte2_save_record(vm, argv[0], key);
        Value mf = mte2_make_mock_fn(vm, impl, NULL, 0);
        Value st = modx_fn_data(vm, mf.u.o);
        if (st.t == V_OBJ && st.u.o) obj_set(st.u.o, "\001restore", rec);
        Value getter = isget ? mf : (p ? p->getter : v_undef());
        Value setter = isget ? (p ? p->setter : v_undef()) : mf;
        if (getter.t == V_UNDEF && !isget) getter = p ? p->getter : v_undef();
        mte2_acc_define_like(o, key, getter, setter, p);
        array_push_raw(mte2_mock_track(vm).u.o, mf);
        return mf;
    }
    if (mode == 16018) {
        Value h = modx_fn_data(vm, fn);
        if (h.t != V_OBJ || !h.u.o) return v_undef();
        Value orig = get_property(vm, h, "\001orig");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); orig = v_undef(); }
        if (!value_is_callable_value(orig)) return v_undef();
        return call_value(vm, orig, thisv, argc, argv);
    }
    if (mode == 16024) {
        if (argc < 2 || argv[0].t != V_OBJ || !argv[0].u.o || argv[1].t != V_STR) {
            vm_throw_type(vm, "The \"object\" and \"propertyName\" arguments are required");
            return v_undef();
        }
        Obj *o = argv[0].u.o; const char *key = argv[1].u.s ? argv[1].u.s : "";
        Prop *p = mte2_find_raw(o, key);
        if (!p) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The argument 'propertyName' is not a property of the object."); return v_undef(); }
        Value rec = mte2_save_record(vm, argv[0], key);
        Value val = argc > 2 ? argv[2] : v_undef();
        Obj *pst = obj_new(OBJ_OBJECT);
        obj_set(pst, "\001propval", val);
        Value gimpl = modx_fn(vm, "get", 16019, v_obj(pst)); function_define_meta(gimpl.u.o, "get", 0);
        Value simpl = modx_fn(vm, "set", 16019, v_obj(pst)); function_define_meta(simpl.u.o, "set", 1);
        Value gf = mte2_make_mock_fn(vm, gimpl, NULL, 0);
        Value sf = mte2_make_mock_fn(vm, simpl, NULL, 0);
        Value gst = modx_fn_data(vm, gf.u.o); if (gst.t == V_OBJ && gst.u.o) obj_set(gst.u.o, "\001restore", rec);
        Value sst = modx_fn_data(vm, sf.u.o); if (sst.t == V_OBJ && sst.u.o) obj_set(sst.u.o, "\001restore", rec);
        mte2_acc_define_like(o, key, gf, sf, p);
        Obj *ret = obj_new(OBJ_OBJECT);
        obj_set(ret, key, val);
        array_push_raw(mte2_mock_track(vm).u.o, gf);
        array_push_raw(mte2_mock_track(vm).u.o, sf);
        return v_obj(ret);
    }
    if (mode == 16019) {
        Value pst = modx_fn_data(vm, fn);
        if (pst.t != V_OBJ || !pst.u.o) return v_undef();
        if (argc >= 1 && !strncmp(name, "set", 3)) { obj_set(pst.u.o, "\001propval", argv[0]); return v_undef(); }
        return get_property(vm, pst, "\001propval");
    }
    if (mode == 16025 || mode == 16026) {
        Value arr = mte2_restore_list(vm);
        if (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) {
            for (int i = arr.u.o->len - 1; i >= 0; i--) mte2_restore_record(vm, arr.u.o->items[i]);
            arr.u.o->len = 0;
        }
        if (mode == 16025) {
            Value fns = mte2_mock_track(vm);
            if (fns.t == V_OBJ && fns.u.o && fns.u.o->type == OBJ_ARRAY) {
                for (int i = 0; i < fns.u.o->len; i++) {
                    Value mf = fns.u.o->items[i];
                    if (mf.t != V_OBJ || !mf.u.o) continue;
                    Value st = modx_fn_data(vm, mf.u.o);
                    if (st.t != V_OBJ || !st.u.o) continue;
                    Value calls = get_property(vm, st, "\001calls");
                    if (calls.t == V_OBJ && calls.u.o && calls.u.o->type == OBJ_ARRAY) calls.u.o->len = 0;
                    Value results = get_property(vm, st, "\001results");
                    if (results.t == V_OBJ && results.u.o && results.u.o->type == OBJ_ARRAY) results.u.o->len = 0;
                    Value q = get_property(vm, st, "\001queue");
                    if (q.t == V_OBJ && q.u.o && q.u.o->type == OBJ_ARRAY) q.u.o->len = 0;
                    obj_set(st.u.o, "\001count", v_num(0));
                }
            }
        }
        return v_undef();
    }
    if (mode == 16027) {
        Value cur = mctr_hidden(vm, "\001mte2_timers_state");
        if (cur.t != V_OBJ || !cur.u.o) {
            Obj *ts = obj_new(OBJ_OBJECT);
            obj_set(ts, "enabled", v_bool(0));
            obj_set(ts, "now", v_num(0));
            cur = v_obj(ts);
            mctr_set_hidden(vm, "\001mte2_timers_state", cur);
        }
        if (!strcmp(name, "enable")) { obj_set(cur.u.o, "enabled", v_bool(1)); return v_obj(cur.u.o); }
        if (!strcmp(name, "tick") || !strcmp(name, "setTime")) {
            double d = (argc > 0 && argv[0].t == V_NUM) ? argv[0].u.n : 0;
            Value now = get_property(vm, cur, "now");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); now = v_num(0); }
            if (!strcmp(name, "setTime")) d = d - (now.t == V_NUM ? now.u.n : 0);
            obj_set(cur.u.o, "now", v_num((now.t == V_NUM ? now.u.n : 0) + d));
            return v_undef();
        }
        if (!strcmp(name, "reset")) { obj_set(cur.u.o, "now", v_num(0)); obj_set(cur.u.o, "enabled", v_bool(0)); return v_undef(); }
        if (!strcmp(name, "runAll")) return v_undef();
        return v_undef();
    }
    return v_undef();
}

/* ---- TestContext prototype augment ---- */
static Value mte2_ctx_getter_native(VM *vm, Value thisv, int argc, Value *argv, const char *name, Obj *fn) {
    (void)argc; (void)argv;
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    (void)fn;
    if (!strcmp(name, "name")) {
        Value v = get_property(vm, thisv, "\001name");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); v = v_undef(); }
        return v.t == V_STR ? v : v_str("");
    }
    if (!strcmp(name, "fullName")) {
        Value v = get_property(vm, thisv, "\001fullName");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); v = v_undef(); }
        return v.t == V_STR ? v : v_str("");
    }
    if (!strcmp(name, "filePath")) {
        Value pv = env_get(vm->global, "process");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_str(""); }
        if (pv.t == V_OBJ && pv.u.o) {
            Value av = get_property(vm, pv, "argv");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 1 && av.u.o->items[1].t == V_STR)
                return av.u.o->items[1];
        }
        return v_str("");
    }
    if (!strcmp(name, "signal")) {
        Value sig = get_property(vm, thisv, "\001signal");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sig = v_undef(); }
        return sig;
    }
    if (!strcmp(name, "error")) {
        Value ev = get_property(vm, thisv, "\001error");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ev = v_undef(); }
        return ev;
    }
    if (!strcmp(name, "passed")) {
        Value fin = get_property(vm, thisv, "\001finished");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); fin = v_bool(0); }
        Value ev = get_property(vm, thisv, "\001error");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ev = v_undef(); }
        return v_bool(fin.t == V_BOOL && fin.u.b && (ev.t == V_UNDEF || ev.t == V_NULL));
    }
    if (!strcmp(name, "diagnostic")) {
        return modx_fn(vm, "diagnostic", 16040, thisv);
    }
    return v_undef();
}
static Value mte2_ctx_assert_getter(VM *vm, Value thisv) {
    if (thisv.t == V_OBJ && thisv.u.o) {
        Value av = get_property(vm, thisv, "\001assert");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); av = v_undef(); }
        return av;
    }
    return v_undef();
}
static Value mte2_ctx_mock_getter(VM *vm, Value thisv) {
    if (thisv.t == V_OBJ && thisv.u.o) {
        Value av = get_property(vm, thisv, "\001mock");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); av = v_undef(); }
        return av;
    }
    return v_undef();
}

static Value mte2_ctx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)mode; (void)fn;
    if (!strcmp(name, "constructor")) return v_undef();
    if (!strcmp(name, "assert")) return mte2_ctx_assert_getter(vm, thisv);
    if (!strcmp(name, "mock")) return mte2_ctx_mock_getter(vm, thisv);
    if (!strcmp(name, "signal") || !strcmp(name, "name") || !strcmp(name, "fullName") || !strcmp(name, "filePath") ||
        !strcmp(name, "error") || !strcmp(name, "passed") || !strcmp(name, "failed"))
        return mte2_ctx_getter_native(vm, thisv, argc, argv, name, fn);
    if (!strcmp(name, "runOnly")) {
        if (thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "\001runonly", v_bool(1));
        return v_undef();
    }
    if (!strcmp(name, "before") || !strcmp(name, "after") || !strcmp(name, "beforeEach") || !strcmp(name, "afterEach")) {
        if (argc > 0 && value_is_callable_value(argv[0]) && thisv.t == V_OBJ && thisv.u.o) {
            Value hooks = get_property(vm, thisv, "\001t_hooks");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); hooks = v_undef(); }
            if (hooks.t != V_OBJ || !hooks.u.o) { hooks = v_obj(obj_new(OBJ_OBJECT)); obj_set(thisv.u.o, "\001t_hooks", hooks); }
            Value arr = get_property(vm, hooks, name);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); arr = v_undef(); }
            if (arr.t != V_OBJ || !arr.u.o || arr.u.o->type != OBJ_ARRAY) { arr = v_obj(obj_new(OBJ_ARRAY)); obj_set(hooks.u.o, name, arr); }
            array_push_raw(arr.u.o, argv[0]);
        }
        return v_undef();
    }
    if (!strcmp(name, "waitFor")) {
        Value cond = argc > 0 ? argv[0] : v_undef();
        Obj *p = promise_new(vm);
        if (!value_is_callable_value(cond)) {
            promise_settle(vm, p, 2, v_str("The \"condition\" argument must be of type function"));
            return v_obj(p);
        }
        Value res = call_value(vm, cond, v_undef(), 0, NULL);
        if (vm_stopped(vm)) {
            Value ex = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
            promise_settle(vm, p, 2, ex);
            return v_obj(p);
        }
        promise_settle(vm, p, 1, res);
        return v_obj(p);
    }
    /* remaining methods delegate to existing context implementation */
    return mctr_test_ctx_native(vm, thisv, argc, argv, 12871, name, fn);
}

static void mte2_augment_ctx(VM *vm, Obj *ctx) {
    /* make all own props non-enumerable to match Node context instance */
    for (Prop *pp = ctx->props; pp; pp = pp->next) pp->enumerable = 0;
    Value sig = v_undef();
    Value ac_ctor = env_get(vm->global, "AbortController");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ac_ctor = v_undef(); }
    if (value_is_callable_value(ac_ctor)) {
        Value ac = construct_value(vm, ac_ctor, 0, NULL, ac_ctor);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ac = v_undef(); }
        if (ac.t == V_OBJ && ac.u.o) {
            sig = get_property(vm, ac, "signal");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sig = v_undef(); }
        }
    }
    if (sig.t == V_UNDEF) {
        Obj *so = obj_new(OBJ_OBJECT);
        obj_set(so, "aborted", v_bool(0));
        obj_set(so, "reason", v_undef());
        sig = v_obj(so);
    }
    obj_set(ctx, "\001signal", sig);
    obj_set(ctx, "\001error", v_null());
    obj_set(ctx, "\001t_hooks", v_obj(obj_new(OBJ_OBJECT)));
    Value pv = mctr_test_proto(vm);
    if (pv.t != V_OBJ || !pv.u.o) return;
    Obj *p = pv.u.o;
    /* preserve old prototype functions for delegation? we recreate all via mode 16040 */
    while (p->props) {
        Prop *nx = p->props->next;
        free(p->props->key); free(p->props);
        p->props = nx;
    }
    Value ctor = modx_fn(vm, "TestContext", 16040, v_undef());
    function_define_meta(ctor.u.o, "TestContext", 0);
    obj_define_data(p, "constructor", ctor, 1, 0, 1);
    /* move own data props to hidden fields; Node ctx has no own property names */
    Value own_n = get_property(vm, v_obj(ctx), "name");
    Value own_fn = get_property(vm, v_obj(ctx), "fullName");
    Value own_a = get_property(vm, v_obj(ctx), "assert");
    Value own_m = get_property(vm, v_obj(ctx), "mock");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    obj_set(ctx, "\001name", own_n.t == V_STR ? own_n : v_str(""));
    obj_set(ctx, "\001fullName", own_fn.t == V_STR ? own_fn : (own_n.t == V_STR ? own_n : v_str("")));
    /* rebuild assert wrapper with Node key order */
    Obj *oldta = (own_a.t == V_OBJ && own_a.u.o) ? own_a.u.o : NULL;
    Value am = mod_node_builtin_exports(vm, "assert");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); am = v_undef(); }
    Obj *ta = obj_new(OBJ_OBJECT);
    if (am.t == V_OBJ && am.u.o) ta->proto = am.u.o;
    const char *akeys[] = {"deepEqual","deepStrictEqual","doesNotMatch","doesNotReject","doesNotThrow","equal","fail","ifError","match","notDeepEqual","notDeepStrictEqual","notEqual","notStrictEqual","partialDeepStrictEqual","rejects","strictEqual","throws","snapshot","fileSnapshot","ok",NULL};
    for (int i = 0; akeys[i]; i++) {
        Value w = oldta ? get_property(vm, v_obj(oldta), akeys[i]) : v_undef();
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); w = v_undef(); }
        if (w.t == V_UNDEF) {
            Value orig = am.t == V_OBJ && am.u.o ? get_property(vm, am, akeys[i]) : v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); orig = v_undef(); }
            w = modx_fn(vm, akeys[i], 12875, v_obj(ctx));
            Obj *h = w.t == V_OBJ && w.u.o && w.u.o->helper_items.t == V_OBJ ? w.u.o->helper_items.u.o : NULL;
            if (h) { obj_set(h, "\001orig", orig); obj_set(h, "\001origthis", am); }
        }
        obj_set(ta, akeys[i], w);
    }
    obj_set(ctx, "\001assert", v_obj(ta));
    mte2_clear_key(ctx, "name");
    mte2_clear_key(ctx, "fullName");
    mte2_clear_key(ctx, "assert");
    mte2_clear_key(ctx, "mock");
    /* mock tracker for this test */
    Value ctxmock = mte2_make_mock_tracker(vm);
    obj_set(ctx, "\001mock", ctxmock);
    {
        Value arr = mte2_restore_list(vm);
        int n = (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) ? arr.u.o->len : 0;
        obj_set(ctx, "\001mock_n", v_num(n));
    }
    const char *getters[] = {"signal","name","filePath","fullName","error","passed",NULL};
    for (int i = 0; getters[i]; i++) {
        Value g = modx_fn(vm, getters[i], 16041, v_str(getters[i]));
        function_define_meta(g.u.o, getters[i], 0);
        obj_define_accessor(p, getters[i], g, v_undef());
        Prop *ap = obj_find_prop(p, getters[i]);
        if (ap) { ap->enumerable = 0; ap->configurable = 1; }
    }
    Value gdiag = modx_fn(vm, "diagnostic", 16040, v_undef()); function_define_meta(gdiag.u.o, "diagnostic", 1);
    obj_define_data(p, "diagnostic", gdiag, 1, 0, 1);
    Value gplan = modx_fn(vm, "plan", 16040, v_undef()); function_define_meta(gplan.u.o, "plan", 1);
    obj_define_data(p, "plan", gplan, 1, 0, 1);
    Value ga = modx_fn(vm, "assert", 16041, v_str("assert"));
    obj_define_accessor(p, "assert", ga, v_undef());
    Prop *ap = obj_find_prop(p, "assert"); if (ap) { ap->enumerable = 0; ap->configurable = 1; }
    Value gm = modx_fn(vm, "mock", 16041, v_str("mock"));
    obj_define_accessor(p, "mock", gm, v_undef());
    Prop *mp = obj_find_prop(p, "mock"); if (mp) { mp->enumerable = 0; mp->configurable = 1; }
    const char *methods[] = {"runOnly","skip","todo","test","before","after","beforeEach","afterEach","waitFor",NULL};
    const int lens[] = {1,1,1,3,2,2,2,2,1};
    for (int i = 0; methods[i]; i++) {
        Value f = modx_fn(vm, methods[i], 16040, v_undef());
        function_define_meta(f.u.o, methods[i], lens[i]);
        obj_define_data(p, methods[i], f, 1, 0, 1);
    }
    (void)mte2_ctx_native;
}
static void mte2_on_finish_ctx(VM *vm, Value ctx, Value err) {
    if (ctx.t == V_OBJ && ctx.u.o) {
        obj_set(ctx.u.o, "\001error", err.t == V_UNDEF ? v_null() : err);
        obj_set(ctx.u.o, "\001finished", v_bool(1));
        Value snap = get_property(vm, ctx, "\001mock_n");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); snap = v_undef(); }
        int n = (snap.t == V_NUM) ? (int)snap.u.n : 0;
        Value arr = mte2_restore_list(vm);
        if (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) {
            for (int i = arr.u.o->len - 1; i >= n; i--) mte2_restore_record(vm, arr.u.o->items[i]);
            if (arr.u.o->len > n) arr.u.o->len = n;
        }
    }
    (void)vm;
}

/* ---- module finalizer ---- */
static Value mte2_snapshot_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name; (void)fn;
    if (mode == 16030) {
        Value st = mctr_hidden(vm, "\001mte2_snap_serializers");
        if (st.t != V_OBJ || !st.u.o) { st = v_obj(obj_new(OBJ_OBJECT)); mctr_set_hidden(vm, "\001mte2_snap_serializers", st); }
        if (argc > 0) obj_set(st.u.o, "\001value", argv[0]);
        return v_undef();
    }
    if (mode == 16031) {
        Value p = argc > 0 ? argv[0] : v_undef();
        if (p.t == V_OBJ || p.t == V_NULL) { vm_throw_type(vm, "The \"path\" argument must be of type string"); return v_undef(); }
        if (p.t != V_STR) { vm_throw_type(vm, "The \"path\" argument must be of type string"); return v_undef(); }
        mctr_set_hidden(vm, "\001mte2_snap_path", p);
        return v_undef();
    }
    return v_undef();
}
static Value mte2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 16010 && mode < 16028) return mte2_mock_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16040 && mode < 16042) return mte2_ctx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16030 && mode < 16032) return mte2_snapshot_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode == 16099) return v_undef();
    return v_undef();
}
static void mte2_clear_key(Obj *o, const char *k) {
    for (Prop *p = o->props, *prev = NULL; p; ) {
        Prop *nx = p->next;
        if (!strcmp(p->key, k)) {
            if (prev) prev->next = nx; else o->props = nx;
            free(p->key); free(p);
            p = nx; continue;
        }
        prev = p; p = nx;
    }
}
static void mte2_rebuild_fn_meta(Obj *o, const char *name, int len) {
    int has_len = 0, has_name = 0;
    for (Prop *p = o->props; p; p = p->next) {
        if (!strcmp(p->key, "length")) { has_len = 1; p->val = v_num(len); p->enumerable = 0; p->writable = 0; p->configurable = 1; p->accessor = 0; }
        else if (!strcmp(p->key, "name")) { has_name = 1; p->val = v_str(name); p->enumerable = 0; p->writable = 0; p->configurable = 1; p->accessor = 0; }
    }
    if (!has_len) obj_define_data(o, "length", v_num(len), 0, 0, 1);
    if (!has_name) obj_define_data(o, "name", v_str(name), 0, 0, 1);
    free(o->name); o->name = xstrdup(name);
}
static Obj *mte2_finalize_test_module(VM *vm, Obj *exp) {
    /* capture existing functions before clearing static props */
    Value testv = v_obj(exp);
    Value itv = get_property(vm, testv, "it");
    Value describe = get_property(vm, testv, "describe");
    Value suite = get_property(vm, testv, "suite");
    Value only = get_property(vm, testv, "only");
    Value skip = get_property(vm, testv, "skip");
    Value todo = get_property(vm, testv, "todo");
    Value before = get_property(vm, testv, "before");
    Value after = get_property(vm, testv, "after");
    Value beforeEach = get_property(vm, testv, "beforeEach");
    Value afterEach = get_property(vm, testv, "afterEach");
    Value run = get_property(vm, testv, "run");
    Value assertm = mod_node_builtin_exports(vm, "assert");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (testv.t != V_OBJ || !testv.u.o) return exp;
    /* remove all props except function core meta/prototype */
    for (Prop *p = exp->props, *prev = NULL; p; ) {
        Prop *nx = p->next;
        int keep = !strcmp(p->key, "length") || !strcmp(p->key, "name") || !strcmp(p->key, "prototype") || !strcmp(p->key, "arguments") || !strcmp(p->key, "caller");
        if (!keep) {
            if (prev) prev->next = nx; else exp->props = nx;
            free(p->key); free(p);
            p = nx; continue;
        }
        prev = p; p = nx;
    }
    /* ensure wrapper functions exist for statics */
    if (describe.t == V_UNDEF) describe = modn_new_fn("test", 12855);
    if (suite.t == V_UNDEF) suite = describe;
    if (before.t == V_UNDEF) before = modn_new_fn("", 12859);
    if (after.t == V_UNDEF) after = modn_new_fn("", 12859.2);
    if (beforeEach.t == V_UNDEF) beforeEach = modn_new_fn("", 12859.4);
    if (afterEach.t == V_UNDEF) afterEach = modn_new_fn("", 12859.6);
    if (run.t == V_UNDEF) run = modn_new_fn("run", 12895);
    mte2_rebuild_fn_meta(exp, "test", 3);
    /* Node exposes it === test and suite === describe */
    itv = testv;
    suite = describe;
    if (itv.t == V_OBJ) mte2_rebuild_fn_meta(itv.u.o, "test", 3);
    if (describe.t == V_OBJ) mte2_rebuild_fn_meta(describe.u.o, "test", 3);
    if (suite.t == V_OBJ) mte2_rebuild_fn_meta(suite.u.o, "test", 3);
    if (only.t == V_OBJ) mte2_rebuild_fn_meta(only.u.o, "", 3);
    if (skip.t == V_OBJ) mte2_rebuild_fn_meta(skip.u.o, "", 3);
    if (todo.t == V_OBJ) mte2_rebuild_fn_meta(todo.u.o, "", 3);
    if (before.t == V_OBJ) mte2_rebuild_fn_meta(before.u.o, "", 2);
    if (after.t == V_OBJ) mte2_rebuild_fn_meta(after.u.o, "", 2);
    if (beforeEach.t == V_OBJ) mte2_rebuild_fn_meta(beforeEach.u.o, "", 2);
    if (afterEach.t == V_OBJ) mte2_rebuild_fn_meta(afterEach.u.o, "", 2);
    if (run.t == V_OBJ) mte2_rebuild_fn_meta(run.u.o, "run", 0);
    /* statics for describe/suite and it */
    const char *suborders[] = {"skip","todo","only"};
    Value subvals[] = {skip, todo, only};
    Obj *dsc = (describe.t == V_OBJ) ? describe.u.o : NULL;
    Obj *sit = (suite.t == V_OBJ) ? suite.u.o : NULL;
    if (dsc) {
        mte2_clear_key(dsc, "skip"); mte2_clear_key(dsc, "todo"); mte2_clear_key(dsc, "only");
        mte2_clear_key(dsc, "only"); mte2_clear_key(dsc, "skip"); mte2_clear_key(dsc, "todo");
        obj_set(dsc, "skip", skip); obj_set(dsc, "todo", todo); obj_set(dsc, "only", only);
    }
    if (sit && sit != dsc) {
        mte2_clear_key(sit, "skip"); mte2_clear_key(sit, "todo"); mte2_clear_key(sit, "only");
        obj_set(sit, "skip", skip); obj_set(sit, "todo", todo); obj_set(sit, "only", only);
    }
    if (itv.t == V_OBJ && itv.u.o) {
        Obj *ito = itv.u.o;
        mte2_clear_key(ito, "skip"); mte2_clear_key(ito, "todo"); mte2_clear_key(ito, "only");
        obj_set(ito, "skip", skip); obj_set(ito, "todo", todo); obj_set(ito, "only", only);
    }
    /* reset hooks metadata */
    if (before.t == V_OBJ) { mte2_clear_key(before.u.o, "skip"); }
    /* mock tracker */
    Value mockv = mte2_make_mock_tracker(vm);
    /* snapshot */
    Obj *snap = obj_new(OBJ_OBJECT);
    if (vm->object_proto) snap->proto = vm->object_proto;
    Value ss1 = modx_fn(vm, "setDefaultSnapshotSerializers", 16030, v_undef()); function_define_meta(ss1.u.o, "setDefaultSnapshotSerializers", 1);
    Value ss2 = modx_fn(vm, "setResolveSnapshotPath", 16031, v_undef()); function_define_meta(ss2.u.o, "setResolveSnapshotPath", 1);
    obj_set(snap, "setDefaultSnapshotSerializers", ss1);
    obj_set(snap, "setResolveSnapshotPath", ss2);
    /* export / static order exactly as Node v22.24 */
    struct { const char *k; Value v; } order[] = {
        {"skip", skip}, {"todo", todo}, {"only", only},
        {"after", after}, {"afterEach", afterEach}, {"before", before}, {"beforeEach", beforeEach},
        {"describe", describe}, {"it", itv}, {"run", run}, {"suite", suite}, {"test", testv},
        {"mock", mockv}, {"snapshot", v_obj(snap)}, {"assert", assertm}
    };
    for (int i = 0; i < 15; i++) obj_set(exp, order[i].k, order[i].v);
    (void)suborders; (void)subvals;
    return exp;
}
