/* c-JSC Node compatibility: real domain module (Domain extends EventEmitter,
 * enter/exit stack + active/process.domain, add/remove, run, intercept, bind,
 * _errorHandler, and EventEmitter domain capture/error routing).
 * Pure C99/libc. Native mode 16500-16599. */
static Value mdmn_fn(VM *vm, const char *name, double mode, int len);
static void mdmn_define_meta(Obj *o, const char *name, int len) {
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
static Value mdmn_fn(VM *vm, const char *name, double mode, int len) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) {
        fv.u.o->helper_items = modx_holder(vm, mode, v_undef());
        mdmn_define_meta(fv.u.o, name, len);
    }
    return fv;
}
static Value mdmn_fn_data(VM *vm, const char *name, double mode, int len, Value data) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) {
        fv.u.o->helper_items = modx_holder(vm, mode, data);
        mdmn_define_meta(fv.u.o, name, len);
    }
    return fv;
}
static Value mdmn_gget(VM *vm, const char *key) { return env_get(vm->global, key); }
static void mdmn_gset(VM *vm, const char *key, Value v) {
    Obj *g = vm->global_object;
    if (!g) return;
    for (Prop *p = g->props; p; p = p->next) if (!strcmp(p->key, key)) { p->val = v; return; }
    obj_define_data(g, key, v, 1, 0, 1);
}
static void mdmn_set_prop_attrs(Obj *o, const char *key, int en, int wr, int cf) {
    if (!o) return;
    for (Prop *p = o->props; p; p = p->next) if (!strcmp(p->key, key)) {
        p->enumerable = en; p->writable = wr; p->configurable = cf; return;
    }
}
static void mdmn_attach_default_proto(VM *vm, Value fnv, Value proto_override) {
    if (fnv.t != V_OBJ || !fnv.u.o) return;
    Obj *p;
    if (proto_override.t == V_OBJ && proto_override.u.o) p = proto_override.u.o;
    else {
        p = obj_new(OBJ_OBJECT);
        if (vm->object_proto) p->proto = vm->object_proto;
        obj_set(p, "constructor", fnv);
        Prop *cp = obj_find_prop(p, "constructor"); if (cp) cp->enumerable = 0;
    }
    obj_define_data(fnv.u.o, "prototype", v_obj(p), 0, 0, 0);
}
static int mdmn_truthy(Value v) {
    if (v.t == V_UNDEF || v.t == V_NULL) return 0;
    if (v.t == V_BOOL) return v.u.b != 0;
    if (v.t == V_NUM) return v.u.n != 0 && !isnan(v.u.n);
    if (v.t == V_STR) return v.u.s && v.u.s[0] != 0;
    return 1;
}
static Obj *mdmn_domain_proto_obj(VM *vm) {
    Value pv = mdmn_gget(vm, "\001dmn_proto");
    return (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
}
static Obj *mdmn_domain_module(VM *vm) {
    Value mv = mdmn_gget(vm, "\001dmn_module");
    return (mv.t == V_OBJ && mv.u.o) ? mv.u.o : NULL;
}
static Obj *mdmn_stack_array(VM *vm) {
    Value sv = mdmn_gget(vm, "\001dmn_stack");
    if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY) return sv.u.o;
    Obj *a = obj_new(OBJ_ARRAY);
    if (vm->array_proto) a->proto = vm->array_proto;
    mdmn_gset(vm, "\001dmn_stack", v_obj(a));
    return a;
}
static Value mdmn_active_get(VM *vm) {
    return mdmn_gget(vm, "\001dmn_active");
}
static void mdmn_active_set(VM *vm, Value v) {
    mdmn_gset(vm, "\001dmn_active", v);
    Obj *m = mdmn_domain_module(vm);
    if (m) obj_set(m, "active", v);
    Value pv = env_get(vm->global, "process");
    if (pv.t == V_OBJ && pv.u.o) {
        obj_set(pv.u.o, "domain", v);
    }
}
static int mdmn_is_domain(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    if (obj_find_prop(v.u.o, "\001dmn_brand")) return 1;
    Obj *dp = mdmn_domain_proto_obj(vm);
    if (!dp) return 0;
    for (Obj *p = v.u.o->proto; p; p = p->proto) if (p == dp) return 1;
    return 0;
}
static int mdmn_proto_has(Obj *o, Obj *target) {
    for (Obj *p = o ? o->proto : NULL; p; p = p->proto) if (p == target) return 1;
    return 0;
}
static int mdmn_error_listener_count(VM *vm, Value thisv) {
    Obj *evs = modn_events_obj(vm, thisv, 0);
    if (!evs) return 0;
    Value av = get_property(vm, v_obj(evs), "e:error");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) return av.u.o->len;
    return 0;
}
static void mdmn_enter_obj(VM *vm, Obj *d) {
    if (!d) return;
    Obj *stack = mdmn_stack_array(vm);
    array_push_raw(stack, v_obj(d));
    mdmn_active_set(vm, v_obj(d));
}
static void mdmn_exit_obj(VM *vm, Obj *d) {
    if (!d) return;
    Obj *stack = mdmn_stack_array(vm);
    int idx = -1;
    for (int i = stack->len - 1; i >= 0; i--) {
        if (stack->items[i].t == V_OBJ && stack->items[i].u.o == d) { idx = i; break; }
    }
    if (idx < 0) return;
    stack->len = idx;
    Value nv = stack->len > 0 ? stack->items[stack->len - 1] : v_undef();
    mdmn_active_set(vm, nv);
}
static void mdmn_clear_exceptions(VM *vm) {
    Obj *stack = mdmn_stack_array(vm);
    stack->len = 0;
    mdmn_active_set(vm, v_null());
}
/* EventEmitter.init hook: own non-enumerable domain prop, capture active domain. */
static void mdmn_ee_init(VM *vm, Obj *self) {
    if (!self) return;
    if (!mdmn_domain_module(vm)) return;
    obj_define_data(self, "domain", v_null(), 1, 0, 1);
    Value active = mdmn_active_get(vm);
    if (active.t == V_OBJ && active.u.o && mdmn_is_domain(vm, active)) {
        if (!mdmn_is_domain(vm, v_obj(self))) obj_set(self, "domain", active);
    }
}
/* Emit hook called before raw EventEmitter emit. Returns 1 if handled. */
static int mdmn_emit_hook(VM *vm, Value thisv, int argc, Value *argv, Value *out) {
    if (thisv.t != V_OBJ || !thisv.u.o) return 0;
    Value pv = env_get(vm->global, "process");
    if (pv.t == V_OBJ && pv.u.o == thisv.u.o) return 0;
    Value domv = get_property(vm, thisv, "domain");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (domv.t == V_NULL || domv.t == V_UNDEF || domv.t != V_OBJ || !domv.u.o) return 0;
    Obj *domain = domv.u.o;
    Value tv = argc > 0 ? argv[0] : v_undef();
    int iserr = tv.t == V_STR && tv.u.s && !strcmp(tv.u.s, "error");
    if (iserr) {
        if (mdmn_error_listener_count(vm, thisv) > 0) return 0;
        Value er = argc > 1 && mdmn_truthy(argv[1]) ? argv[1] : v_undef();
        if (er.t == V_UNDEF) {
            Obj *eo = obj_new(OBJ_ERROR);
            Value ect = env_get(vm->global, "Error");
            if (ect.t == V_OBJ && ect.u.o) {
                Value epv = get_property(vm, ect, "prototype");
                if (!vm_stopped(vm) && epv.t == V_OBJ && epv.u.o) eo->proto = epv.u.o;
                else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
            obj_set(eo, "name", v_str("Error"));
            obj_set(eo, "message", v_str("Unhandled error."));
            er = v_obj(eo);
        }
        if (er.t == V_OBJ && er.u.o) {
            obj_set(er.u.o, "domainEmitter", thisv);
            obj_define_data(er.u.o, "domain", domv, 1, 0, 1);
            obj_set(er.u.o, "domainThrown", v_bool(0));
        }
        Obj *stack = mdmn_stack_array(vm);
        int sl = stack->len;
        Value *saved = sl > 0 ? xmalloc(sizeof(Value) * (size_t)sl) : NULL;
        for (int i = 0; i < sl; i++) saved[i] = stack->items[i];
        Value origActive = mdmn_active_get(vm);
        int idx = stack->len - 1;
        while (idx > -1) {
            Value pdom = env_get(vm->global, "process");
            Value pd = v_null();
            if (pdom.t == V_OBJ && pdom.u.o) pd = get_property(vm, pdom, "domain");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            if (stack->items[idx].t != V_OBJ || pd.t != V_OBJ || stack->items[idx].u.o != pd.u.o) break;
            --idx;
        }
        if (idx < 0) stack->len = 0; else stack->len = idx + 1;
        Value nav = stack->len > 0 ? stack->items[stack->len - 1] : v_null();
        mdmn_gset(vm, "\001dmn_active", nav);
        { Obj *m = mdmn_domain_module(vm); if (m) obj_set(m, "active", nav); }
        { Value pr = env_get(vm->global, "process"); if (pr.t == V_OBJ && pr.u.o) obj_set(pr.u.o, "domain", nav); }
        Value av[2]; av[0] = v_str("error"); av[1] = er;
        Obj *evs = modn_events_obj(vm, domv, 0);
        if (!evs || mdmn_error_listener_count(vm, domv) <= 0) {
            /* no domain error listener: propagate like unhandled error event */
            if (saved) free(saved);
            if (!vm_stopped(vm)) vm_throw_named(vm, "Error", "Unhandled error event");
            *out = v_undef();
            return 1;
        }
        Value r = modn_events_emit_raw(vm, domv, 2, av);
        if (vm_stopped(vm)) {
            if (saved) free(saved);
            *out = v_undef();
            return 1;
        }
        if (saved) {
            Obj *st2 = mdmn_stack_array(vm);
            st2->len = 0;
            for (int i = 0; i < sl; i++) array_push_raw(st2, saved[i]);
            free(saved);
        }
        mdmn_gset(vm, "\001dmn_active", origActive);
        { Obj *m = mdmn_domain_module(vm); if (m) obj_set(m, "active", origActive); }
        { Value pr = env_get(vm->global, "process"); if (pr.t == V_OBJ && pr.u.o) obj_set(pr.u.o, "domain", origActive); }
        (void)r;
        *out = v_bool(0);
        return 1;
    }
    mdmn_enter_obj(vm, domain);
    Value ret = modn_events_emit_raw(vm, thisv, argc, argv);
    if (vm_stopped(vm)) { *out = v_undef(); return 1; }
    mdmn_exit_obj(vm, domain);
    *out = ret;
    return 1;
}
static Value mdmn_domain_ctor_native(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    (void)argc; (void)argv; (void)name;
    if (!vm->native_constructing) {
        vm_throw_type(vm, "Class constructor Domain cannot be invoked without 'new'");
        return v_undef();
    }
    Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
    Obj *dp = mdmn_domain_proto_obj(vm);
    if (dp && !mdmn_proto_has(self, dp)) self->proto = dp;
    obj_define_data(self, "domain", v_null(), 1, 0, 1);
    obj_define_data(self, "\001dmn_brand", v_bool(1), 0, 0, 0);
    modn_events_obj(vm, v_obj(self), 1);
    Value ev = get_property(vm, v_obj(self), "\001events");
    if (!vm_stopped(vm) && ev.t == V_OBJ && ev.u.o) {
        obj_define_data(self, "_events", ev, 1, 1, 1);
    }
    obj_set(self, "_eventsCount", v_num(0));
    obj_set(self, "_maxListeners", v_undef());
    Obj *members = obj_new(OBJ_ARRAY); if (vm->array_proto) members->proto = vm->array_proto;
    obj_set(self, "members", v_obj(members));
    /* Node Domain adds newListener/removeListener internal listeners. */
    Value noop = mdmn_fn(vm, "updateExceptionCapture", 16590, 0);
    Value av1[2]; av1[0] = v_str("newListener"); av1[1] = noop;
    modn_events_add(vm, v_obj(self), 2, av1, 0, 0);
    Value av2[2]; av2[0] = v_str("removeListener"); av2[1] = noop;
    modn_events_add(vm, v_obj(self), 2, av2, 0, 0);
    obj_set(self, "_eventsCount", v_num(2));
    return v_obj(self);
}
static Value mdmn_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)fn;
    if (mode >= 16510 && mode < 16511) return mdmn_domain_ctor_native(vm, thisv, argc, argv, name);
    if (mode >= 16520 && mode < 16530) {
        if (!mdmn_is_domain(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Obj *d = thisv.u.o;
        if (mode >= 16522 && mode < 16523) { mdmn_enter_obj(vm, d); return v_undef(); }
        if (mode >= 16523 && mode < 16524) { mdmn_exit_obj(vm, d); return v_undef(); }
        if (mode >= 16524 && mode < 16525) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) { vm_throw_type(vm, "The \"ee\" argument must be an object"); return v_undef(); }
            Value eev = argv[0]; Obj *ee = eev.u.o;
            Value cur = get_property(vm, eev, "domain");
            if (vm_stopped(vm)) return v_undef();
            if (cur.t == V_OBJ && cur.u.o == d) return v_undef();
            if (mdmn_truthy(cur)) {
                Value rmv = get_property(vm, cur, "remove");
                if (!vm_stopped(vm) && value_is_callable_value(rmv)) { Value a1[1] = { eev }; call_value(vm, rmv, cur, 1, a1); if (vm_stopped(vm)) return v_undef(); }
                else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
            /* circular Domain->Domain links */
            Value thisdom = get_property(vm, thisv, "domain");
            if (vm_stopped(vm)) return v_undef();
            if (thisdom.t == V_OBJ && thisdom.u.o && mdmn_is_domain(vm, eev)) {
                Value curd = thisdom;
                while (curd.t == V_OBJ && curd.u.o) {
                    if (curd.u.o == ee) return v_undef();
                    Value nx = get_property(vm, curd, "domain");
                    if (vm_stopped(vm)) return v_undef();
                    curd = nx;
                }
            }
            obj_define_data(ee, "domain", thisv, 1, 0, 1);
            Obj *members = NULL;
            Value mv = get_property(vm, thisv, "members");
            if (!vm_stopped(vm) && mv.t == V_OBJ && mv.u.o && mv.u.o->type == OBJ_ARRAY) members = mv.u.o;
            if (!members) { members = obj_new(OBJ_ARRAY); if (vm->array_proto) members->proto = vm->array_proto; obj_set(d, "members", v_obj(members)); }
            array_push_raw(members, eev);
            return v_undef();
        }
        if (mode >= 16525 && mode < 16526) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) { vm_throw_type(vm, "The \"ee\" argument must be an object"); return v_undef(); }
            Value eev = argv[0]; Obj *ee = eev.u.o;
            obj_set(ee, "domain", v_null());
            Value mv = get_property(vm, thisv, "members");
            if (!vm_stopped(vm) && mv.t == V_OBJ && mv.u.o && mv.u.o->type == OBJ_ARRAY) {
                Obj *a = mv.u.o;
                for (int i = 0; i < a->len; i++) if (a->items[i].t == V_OBJ && a->items[i].u.o == ee) {
                    for (int j = i; j + 1 < a->len; j++) a->items[j] = a->items[j + 1];
                    a->len--; break;
                }
            }
            return v_undef();
        }
        if (mode >= 16526 && mode < 16527) {
            if (argc < 1 || !value_is_callable_value(argv[0])) { vm_throw_type(vm, "fn is not a function"); return v_undef(); }
            mdmn_enter_obj(vm, d);
            Value r = call_value(vm, argv[0], thisv, argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
            if (vm_stopped(vm)) return v_undef();
            mdmn_exit_obj(vm, d);
            return r;
        }
        if (mode >= 16527 && mode < 16528) {
            Value cb = argc > 0 ? argv[0] : v_undef();
            if (!value_is_callable_value(cb)) { vm_throw_type(vm, "cb is not a function"); return v_undef(); }
            Obj *data = obj_new(OBJ_OBJECT);
            obj_set(data, "\001domain", thisv);
            obj_set(data, "\001cb", cb);
            Value w = mdmn_fn_data(vm, "runBound", 16540, 0, v_obj(data));
            mdmn_attach_default_proto(vm, w, v_undef());
            obj_define_data(w.u.o, "domain", thisv, 1, 0, 1);
            return w;
        }
        if (mode >= 16528 && mode < 16529) {
            Value cb = argc > 0 ? argv[0] : v_undef();
            if (!value_is_callable_value(cb)) { vm_throw_type(vm, "cb is not a function"); return v_undef(); }
            Obj *data = obj_new(OBJ_OBJECT);
            obj_set(data, "\001domain", thisv);
            obj_set(data, "\001cb", cb);
            Value w = mdmn_fn_data(vm, "runIntercepted", 16541, 0, v_obj(data));
            mdmn_attach_default_proto(vm, w, v_undef());
            return w;
        }
        if (mode >= 16521 && mode < 16522) {
            Value er = argc > 0 ? argv[0] : v_undef();
            if (er.t == V_OBJ && er.u.o) {
                obj_define_data(er.u.o, "domain", thisv, 1, 0, 1);
                obj_set(er.u.o, "domainThrown", v_bool(1));
            }
            while (1) {
                Value act = mdmn_active_get(vm);
                if (act.t == V_OBJ && act.u.o == d) mdmn_exit_obj(vm, d);
                else break;
            }
            Obj *stack = mdmn_stack_array(vm);
            int caught = 0;
            int listener = mdmn_error_listener_count(vm, thisv);
            if (stack->len == 0) {
                if (listener > 0) {
                    Value ev[2]; ev[0] = v_str("error"); ev[1] = er;
                    Value r = modn_events_emit_raw(vm, thisv, 2, ev);
                    if (!vm_stopped(vm)) caught = mdmn_truthy(r);
                    else return v_undef();
                }
            } else {
                Value ev[2]; ev[0] = v_str("error"); ev[1] = er;
                Value r = modn_events_emit_raw(vm, thisv, 2, ev);
                if (vm_stopped(vm)) {
                    Value er2 = vm->thrown;
                    vm->throwing = 0; vm->thrown = v_undef();
                    Obj *st2 = mdmn_stack_array(vm);
                    if (st2->len > 0 && st2->items[st2->len - 1].t == V_OBJ) {
                        Value parent = st2->items[st2->len - 1];
                        mdmn_active_set(vm, parent);
                        Value ah[1]; ah[0] = er2;
                        Value hf = get_property(vm, parent, "_errorHandler");
                        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); hf = v_undef(); }
                        if (value_is_callable_value(hf)) {
                            Value rr = call_value(vm, hf, parent, 1, ah);
                            if (vm_stopped(vm)) return v_undef();
                            caught = mdmn_truthy(rr);
                        } else { vm->throwing = 1; vm->thrown = er2; return v_undef(); }
                    } else {
                        vm->throwing = 1; vm->thrown = er2; return v_undef();
                    }
                } else caught = mdmn_truthy(r);
            }
            mdmn_clear_exceptions(vm);
            return v_bool(caught);
        }
        return v_undef();
    }
    if (mode >= 16540 && mode < 16542) {
        Value dv = modx_fn_data(vm, fn);
        if (dv.t != V_OBJ || !dv.u.o) return v_undef();
        Value domv = get_property(vm, dv, "\001domain");
        Value cb = get_property(vm, dv, "\001cb");
        if (vm_stopped(vm)) return v_undef();
        if (domv.t != V_OBJ || !domv.u.o || !value_is_callable_value(cb)) return v_undef();
        Obj *d = domv.u.o;
        if (mode >= 16541 && mode < 16542) {
            Value first = argc > 0 ? argv[0] : v_undef();
            int is_err = 0;
            if (first.t == V_OBJ && first.u.o) {
                Value ect = env_get(vm->global, "Error");
                Obj *ep = NULL;
                if (ect.t == V_OBJ && ect.u.o) {
                    Value epv = get_property(vm, ect, "prototype");
                    if (!vm_stopped(vm) && epv.t == V_OBJ && epv.u.o) ep = epv.u.o;
                    else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                }
                if (ep && first.u.o->proto && mdmn_proto_has(first.u.o, ep)) is_err = 1;
                if (ep && first.u.o->proto == ep) is_err = 1;
            }
            if (is_err) {
                obj_set(first.u.o, "domainBound", cb);
                obj_define_data(first.u.o, "domain", domv, 1, 0, 1);
                obj_set(first.u.o, "domainThrown", v_bool(0));
                Value ev[2]; ev[0] = v_str("error"); ev[1] = first;
                modn_events_emit_raw(vm, domv, 2, ev);
                return v_undef();
            }
            mdmn_enter_obj(vm, d);
            Value r = call_value(vm, cb, thisv, argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
            if (vm_stopped(vm)) return v_undef();
            mdmn_exit_obj(vm, d);
            return r;
        }
        mdmn_enter_obj(vm, d);
        Value r = call_value(vm, cb, thisv, argc, argv);
        if (vm_stopped(vm)) return v_undef();
        mdmn_exit_obj(vm, d);
        return r;
    }
    if (mode >= 16590 && mode < 16591) return v_undef();
    if (mode >= 16530 && mode < 16531) {
        if (!strcmp(name, "createDomain") || !strcmp(name, "create")) {
            Value ctor = mdmn_gget(vm, "\001dmn_ctor");
            if (!value_is_callable_value(ctor)) { vm_throw_type(vm, "Domain constructor missing"); return v_undef(); }
            return construct_value(vm, ctor, 0, NULL, ctor);
        }
        return v_undef();
    }
    return v_undef();
}
static Obj *mdmn_make_module(VM *vm) {
    Obj *existing = mdmn_domain_module(vm);
    if (existing) return existing;
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Obj *stack = obj_new(OBJ_ARRAY);
    if (vm->array_proto) stack->proto = vm->array_proto;
    mdmn_gset(vm, "\001dmn_stack", v_obj(stack));
    mdmn_gset(vm, "\001dmn_active", v_null());
    mdmn_gset(vm, "\001dmn_module", v_obj(m));

    /* Domain prototype inherits EventEmitter.prototype */
    Obj *ep = modmore_events_proto(vm);
    Obj *dp = obj_new(OBJ_OBJECT);
    dp->proto = ep ? ep : vm->object_proto;
    Value dctor = mdmn_fn(vm, "Domain", 16510, 0);
    if (dctor.t == V_OBJ && dctor.u.o) {
        mdmn_attach_default_proto(vm, dctor, v_obj(dp));
        mdmn_define_meta(dctor.u.o, "Domain", 0);
    }
    mdmn_gset(vm, "\001dmn_ctor", dctor);
    mdmn_gset(vm, "\001dmn_proto", v_obj(dp));
    obj_set(dp, "constructor", dctor);
    mdmn_set_prop_attrs(dp, "constructor", 0, 1, 1);
    obj_set(dp, "members", v_undef());
    mdmn_set_prop_attrs(dp, "members", 1, 1, 1);
    {
        Value eh = mdmn_fn(vm, "", 16521, 1);
        obj_set(dp, "_errorHandler", eh);
    }
    const char *mnames[] = {"enter","exit","add","remove","run","intercept","bind",NULL};
    const int mlens[] = {0,0,1,1,1,1,1};
    const double mmodes[] = {16522,16523,16524,16525,16526,16528,16527};
    for (int i = 0; mnames[i]; i++) {
        Value f = mdmn_fn(vm, "", mmodes[i], mlens[i]);
        obj_set(dp, mnames[i], f);
        mdmn_set_prop_attrs(dp, mnames[i], 1, 1, 1);
    }
    Value create = mdmn_fn(vm, "createDomain", 16530, 0);
    mdmn_attach_default_proto(vm, create, v_undef());
    mdmn_define_meta(create.t == V_OBJ ? create.u.o : NULL, "createDomain", 0);
    obj_set(m, "_stack", v_obj(stack));
    obj_set(m, "Domain", dctor);
    obj_set(m, "createDomain", create);
    obj_set(m, "create", create);
    obj_set(m, "active", v_null());
    Value pv = env_get(vm->global, "process");
    if (pv.t == V_OBJ && pv.u.o) obj_set(pv.u.o, "domain", v_null());
    {
        Value evm = mod_node_builtin_exports(vm, "events");
        if (evm.t == V_OBJ && evm.u.o) obj_set(evm.u.o, "usingDomains", v_bool(1));
    }
    return m;
}
