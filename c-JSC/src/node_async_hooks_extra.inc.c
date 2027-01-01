/* c-JSC Node compatibility: real async_hooks module (AsyncLocalStorage with
 * shared \001als stack, AsyncResource with runInAsyncScope/bind/ids,
 * createHook -> AsyncHook with symbol callback slots, asyncWrapProviders).
 * Pure C99/libc. Native mode 16400-16499. */
static void mahx_meta(Obj *o, const char *name, int len) {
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
static Value mahx_fn(VM *vm, const char *name, double mode, int len, Value data) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) {
        fv.u.o->helper_items = modx_holder(vm, mode, data);
        mahx_meta(fv.u.o, name, len);
    }
    return fv;
}
static void mahx_def_method(VM *vm, Obj *o, const char *name, double mode, int len) {
    obj_set(o, name, mahx_fn(vm, name, mode, len, v_undef()));
    Prop *p = obj_find_prop(o, name); if (p) { p->enumerable = 0; p->writable = 1; p->configurable = 1; }
}
static void mahx_def_static(VM *vm, Obj *o, const char *name, double mode, int len) {
    obj_set(o, name, mahx_fn(vm, name, mode, len, v_undef()));
    Prop *p = obj_find_prop(o, name); if (p) { p->enumerable = 0; p->writable = 1; p->configurable = 1; }
}
static Value mahx_gget(VM *vm, const char *key) { return env_get(vm->global, key); }
static void mahx_gset(VM *vm, const char *key, Value v) {
    Obj *g = vm->global_object;
    if (!g) return;
    for (Prop *p = g->props; p; p = p->next) if (!strcmp(p->key, key)) { p->val = v; return; }
    obj_define_data(g, key, v, 1, 0, 1);
}
static void mahx_type_desc(Value v, char *out, size_t n) {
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
    if (v.t == V_OBJ && v.u.o) {
        if (v.u.o->type == OBJ_FUNC || v.u.o->type == OBJ_NATIVE) { snprintf(out, n, "function"); return; }
        if (v.u.o->type == OBJ_ARRAY) { snprintf(out, n, "an instance of Array"); return; }
        if (v.u.o->type == OBJ_SYMBOL) { snprintf(out, n, "type symbol (%s)", v.u.o->name ? v.u.o->name : "Symbol()"); return; }
        snprintf(out, n, "an instance of Object"); return;
    }
    snprintf(out, n, "type unknown");
}
static void mahx_throw_type_arg(VM *vm, const char *arg, const char *expected, Value v) {
    char desc[160], msg[512];
    mahx_type_desc(v, desc, sizeof(desc));
    if (v.t == V_UNDEF) snprintf(msg, sizeof(msg), "The \"%s\" argument must be %s. Received undefined", arg, expected);
    else snprintf(msg, sizeof(msg), "The \"%s\" argument must be %s. Received %s", arg, expected, desc);
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
}
static void mahx_throw_apply(VM *vm, Value fn) {
    char msg[256];
    if (fn.t == V_UNDEF) snprintf(msg, sizeof(msg), "Function.prototype.apply was called on undefined, which is a undefined and not a function");
    else if (fn.t == V_NULL) snprintf(msg, sizeof(msg), "Function.prototype.apply was called on null, which is null and not a function");
    else if (fn.t == V_NUM) {
        char nb[64]; if (fn.u.n == (double)(long long)fn.u.n) snprintf(nb, sizeof(nb), "%lld", (long long)fn.u.n); else snprintf(nb, sizeof(nb), "%.17g", fn.u.n);
        snprintf(msg, sizeof(msg), "Function.prototype.apply was called on %s, which is a number and not a function", nb);
    } else snprintf(msg, sizeof(msg), "Function.prototype.apply was called on value, which is not a function");
    vm_throw_type(vm, msg);
}
static int mahx_callable(Value v) { return value_is_callable_value(v); }
static double mahx_fn_length(VM *vm, Value fv) {
    if (fv.t == V_OBJ && fv.u.o) {
        Prop *p = obj_find_prop(fv.u.o, "length");
        if (p && p->val.t == V_NUM && p->val.u.n >= 0) return p->val.u.n;
    }
    (void)vm;
    return 0;
}
static Value mahx_make_sym(VM *vm, const char *desc) {
    char nm[128]; snprintf(nm, sizeof(nm), "Symbol(%s)", desc);
    Obj *sym = obj_new(OBJ_SYMBOL);
    sym->name = xstrdup(nm);
    sym->proto = vm->symbol_proto;
    sym->symbol_has_desc = 1;
    symbol_assign_key(vm, sym);
    return v_obj(sym);
}
static void mahx_attach_default_proto(VM *vm, Value fnv) {
    if (fnv.t != V_OBJ || !fnv.u.o) return;
    if (obj_find_prop(fnv.u.o, "prototype")) return;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    obj_set(p, "constructor", fnv);
    Prop *cp = obj_find_prop(p, "constructor"); if (cp) cp->enumerable = 0;
    obj_define_data(fnv.u.o, "prototype", v_obj(p), 0, 0, 0);
}
static void mahx_attach_bound_meta(VM *vm, Value fnv, Value resv) {
    if (fnv.t != V_OBJ || !fnv.u.o) return;
    if (!obj_find_prop(fnv.u.o, "prototype")) {
        Obj *p = obj_new(OBJ_OBJECT);
        if (vm->object_proto) p->proto = vm->object_proto;
        obj_set(p, "constructor", fnv);
        Prop *cp = obj_find_prop(p, "constructor"); if (cp) cp->enumerable = 0;
        obj_define_data(fnv.u.o, "prototype", v_obj(p), 0, 0, 0);
    }
    if (resv.t != V_UNDEF) {
        obj_set(fnv.u.o, "asyncResource", resv);
        Prop *rp = obj_find_prop(fnv.u.o, "asyncResource");
        if (rp) { rp->enumerable = 0; rp->writable = 1; rp->configurable = 1; }
    }
}
/* ---------------- AsyncLocalStorage ---------------- */
static Obj *mahx_als_stack(VM *vm, Obj *store, int create) {
    if (!store) return NULL;
    Value av = obj_get(store, "\001als");
    if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) return av.u.o;
    if (!create) return NULL;
    Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
    obj_define_data(store, "\001als", v_obj(a), 1, 0, 1);
    return a;
}
static Value mahx_als_top(VM *vm, Obj *store) {
    Obj *a = mahx_als_stack(vm, store, 0);
    if (!a || a->len <= 0) return v_undef();
    return a->items[a->len - 1];
}
static void mahx_als_pop(Obj *a) {
    if (a && a->len > 0) a->len--;
}
static void mahx_als_set_enabled(Obj *self, int en) {
    if (!self) return;
    Prop *p = obj_find_prop(self, "enabled");
    if (p) p->val = v_bool(en ? 1 : 0); else obj_set(self, "enabled", v_bool(en ? 1 : 0));
}
static Value mahx_res_make(VM *vm, Value typev, double trigger, int fix_trigger);
static double mahx_exec_id(VM *vm);
static Value mahx_als_run_impl(VM *vm, Obj *self, int skip_this, int argc, Value *argv) {
    int base = skip_this ? 0 : 0;
    Value store = argc > base ? argv[base] : v_undef();
    Value cb = argc > base + 1 ? argv[base + 1] : v_undef();
    if (!mahx_callable(cb)) { mahx_throw_apply(vm, cb); return v_undef(); }
    Obj *a = mahx_als_stack(vm, self, 1);
    if (!a) return v_undef();
    mahx_als_set_enabled(self, 1);
    array_push_raw(a, store);
    Value oldals = mahx_gget(vm, "\001mahx_last_als");
    mahx_gset(vm, "\001mahx_last_als", v_obj(self));
    Value r = call_value(vm, cb, v_undef(), argc > base + 2 ? argc - base - 2 : 0, argc > base + 2 ? argv + base + 2 : NULL);
    if (a->len > 0) a->len--;
    mahx_gset(vm, "\001mahx_last_als", oldals);
    return r;
}
static Value mahx_als_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode >= 16409 && mode < 16410) { /* ALS bound wrapper */
        Value dv = modx_fn_data(vm, fn);
        if (dv.t != V_OBJ || !dv.u.o) return v_undef();
        Value alsv = obj_get(dv.u.o, "\001mahx_als");
        Value store = obj_get(dv.u.o, "\001mahx_store");
        Value f = obj_get(dv.u.o, "\001mahx_fn");
        Obj *a = (alsv.t == V_OBJ && alsv.u.o) ? mahx_als_stack(vm, alsv.u.o, 1) : NULL;
        if (a) array_push_raw(a, store);
        Value r = call_value(vm, f, thisv, argc, argv);
        if (a) mahx_als_pop(a);
        return r;
    }
    if (mode >= 16412 && mode < 16413) { /* snapshot bound wrapper(cb, ...args) */
        Value dv = modx_fn_data(vm, fn);
        if (dv.t != V_OBJ || !dv.u.o) return v_undef();
        Value alsv = obj_get(dv.u.o, "\001mahx_als");
        Value store = obj_get(dv.u.o, "\001mahx_store");
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (!mahx_callable(cb)) { vm_throw_type(vm, "cb is not a function"); return v_undef(); }
        Obj *a = (alsv.t == V_OBJ && alsv.u.o) ? mahx_als_stack(vm, alsv.u.o, 1) : NULL;
        if (a) array_push_raw(a, store);
        Value r = call_value(vm, cb, v_undef(), argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
        if (a) mahx_als_pop(a);
        return r;
    }
    Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
    if (mode >= 16400 && mode < 16401) { /* AsyncLocalStorage constructor */
        if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor AsyncLocalStorage cannot be invoked without 'new'"); return v_undef(); }
        if (!self) self = obj_new(OBJ_OBJECT);
        Value pv = mahx_gget(vm, "\001mahx_als_proto");
        if (pv.t == V_OBJ && pv.u.o) self->proto = pv.u.o;
        obj_set(self, "kResourceStore", v_undef());
        obj_set(self, "enabled", v_bool(0));
        Value ctrv = mahx_gget(vm, "\001mahx_next_id");
        mahx_gset(vm, "\001mahx_next_id", v_num((ctrv.t == V_NUM ? ctrv.u.n : 1.0) + 1.0));
        return v_obj(self);
    }
    if ((mode >= 16401 && mode < 16410) || (mode >= 16411 && mode < 16412)) { /* ALS prototype/static methods */
        if (!self) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (mode >= 16401 && mode < 16402) { /* run */
            return mahx_als_run_impl(vm, self, 0, argc, argv);
        }
        if (mode >= 16402 && mode < 16403) { /* getStore */
            return mahx_als_top(vm, self);
        }
        if (mode >= 16403 && mode < 16404) { /* enterWith */
            Value st = argc > 0 ? argv[0] : v_undef();
            Value ev = obj_get(self, "enabled");
            if (!(ev.t == V_BOOL && ev.u.b)) mahx_als_set_enabled(self, 1);
            Obj *a = mahx_als_stack(vm, self, 1);
            if (a) {
                if (a->len > 0) a->items[a->len - 1] = st;
                else array_push_raw(a, st);
            }
            mahx_gset(vm, "\001mahx_last_als", thisv);
            return v_undef();
        }
        if (mode >= 16404 && mode < 16405) { /* exit */
            Value cb = argc > 0 ? argv[0] : v_undef();
            if (!mahx_callable(cb)) { mahx_throw_apply(vm, cb); return v_undef(); }
            Obj *a = mahx_als_stack(vm, self, 1);
            if (!a) return v_undef();
            array_push_raw(a, v_undef());
            Value r = call_value(vm, cb, v_undef(), argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
            if (a->len > 0) a->len--;
            return r;
        }
        if (mode >= 16405 && mode < 16406) { /* disable */
            Obj *a = mahx_als_stack(vm, self, 0);
            if (a) a->len = 0;
            mahx_als_set_enabled(self, 0);
            return v_undef();
        }
        if (mode >= 16406 && mode < 16407) { /* _enable */
            mahx_als_set_enabled(self, 1);
            return v_undef();
        }
        if (mode >= 16407 && mode < 16408) { /* _propagate */
            return v_undef();
        }
        if (mode >= 16408 && mode < 16409) { /* static bind(fn) */
            Value f = argc > 0 ? argv[0] : v_undef();
            if (!mahx_callable(f)) { mahx_throw_type_arg(vm, "fn", "of type function", f); return v_undef(); }
            Value lv = mahx_gget(vm, "\001mahx_last_als");
            Obj *als = (lv.t == V_OBJ && lv.u.o) ? lv.u.o : NULL;
            Value store = als ? mahx_als_top(vm, als) : v_undef();
            Obj *holder = obj_new(OBJ_OBJECT);
            obj_set(holder, "\001mahx_als", als ? v_obj(als) : v_undef());
            obj_set(holder, "\001mahx_store", store);
            obj_set(holder, "\001mahx_fn", f);
            Value bf = mahx_fn(vm, "bound", 16409, (int)mahx_fn_length(vm, f), v_obj(holder));
            if (bf.t == V_OBJ && bf.u.o) {
                Prop *pn = obj_find_prop(bf.u.o, "name"); if (pn) pn->val = v_str("bound");
                Value br = mahx_res_make(vm, v_str("bound"), mahx_exec_id(vm), 0);
                mahx_attach_bound_meta(vm, bf, br);
            }
            return bf;
        }
        if (mode >= 16411 && mode < 16412) { /* static snapshot() */
            Value lv = mahx_gget(vm, "\001mahx_last_als");
            Obj *als = (lv.t == V_OBJ && lv.u.o) ? lv.u.o : NULL;
            Value store = als ? mahx_als_top(vm, als) : v_undef();
            Obj *holder = obj_new(OBJ_OBJECT);
            obj_set(holder, "\001mahx_als", als ? v_obj(als) : v_undef());
            obj_set(holder, "\001mahx_store", store);
            Value sf = mahx_fn(vm, "bound", 16412, 1, v_obj(holder));
            if (sf.t == V_OBJ && sf.u.o) {
                Prop *pn = obj_find_prop(sf.u.o, "name"); if (pn) pn->val = v_str("bound");
                Value res = mahx_res_make(vm, v_str("Snapshot"), mahx_exec_id(vm), 0);
                mahx_attach_bound_meta(vm, sf, res);
            }
            return sf;
        }
        return v_undef();
    }
    if (mode >= 16409 && mode < 16410) { /* ALS bound wrapper */
        Value dv = modx_fn_data(vm, fn);
        if (dv.t != V_OBJ || !dv.u.o) return v_undef();
        Value alsv = obj_get(dv.u.o, "\001mahx_als");
        Value store = obj_get(dv.u.o, "\001mahx_store");
        Value f = obj_get(dv.u.o, "\001mahx_fn");
        Obj *a = (alsv.t == V_OBJ && alsv.u.o) ? mahx_als_stack(vm, alsv.u.o, 1) : NULL;
        if (a) array_push_raw(a, store);
        Value r = call_value(vm, f, thisv, argc, argv);
        if (a) mahx_als_pop(a);
        return r;
    }
    if (mode >= 16412 && mode < 16413) { /* snapshot bound wrapper(cb, ...args) */
        Value dv = modx_fn_data(vm, fn);
        if (dv.t != V_OBJ || !dv.u.o) return v_undef();
        Value alsv = obj_get(dv.u.o, "\001mahx_als");
        Value store = obj_get(dv.u.o, "\001mahx_store");
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (!mahx_callable(cb)) { vm_throw_type(vm, "cb is not a function"); return v_undef(); }
        Obj *a = (alsv.t == V_OBJ && alsv.u.o) ? mahx_als_stack(vm, alsv.u.o, 1) : NULL;
        if (a) array_push_raw(a, store);
        Value r = call_value(vm, cb, v_undef(), argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
        if (a) mahx_als_pop(a);
        return r;
    }
    return v_undef();
}
/* ---------------- AsyncResource ---------------- */
static double mahx_exec_id(VM *vm);
static void mahx_emit(VM *vm, const char *symkey, int nargs, Value *args);
static Value mahx_res_make(VM *vm, Value typev, double trigger, int fix_trigger) {
    Obj *self = obj_new(OBJ_OBJECT);
    Value pv = mahx_gget(vm, "\001mahx_res_proto");
    if (pv.t == V_OBJ && pv.u.o) self->proto = pv.u.o; else if (vm->object_proto) self->proto = vm->object_proto;
    Value ctrv = mahx_gget(vm, "\001mahx_next_id");
    double nid = (ctrv.t == V_NUM ? ctrv.u.n : 1.0) + 1.0;
    mahx_gset(vm, "\001mahx_next_id", v_num(nid));
    obj_define_data(self, "\001mahx_id", v_num(nid), 1, 0, 1);
    obj_define_data(self, "\001mahx_trig", v_num(trigger), 1, 0, 1);
    obj_define_data(self, "\001mahx_type", typev, 1, 0, 1);
    (void)fix_trigger;
    Value rv = v_obj(self);
    char *ts = value_to_cstring(vm, typev);
    Value args[4] = { v_num(nid), v_str(ts ? ts : ""), v_num(trigger), rv };
    free(ts);
    if (!vm_stopped(vm)) mahx_emit(vm, "\001mahx_sym_init", 4, args);
    return rv;
}
static Value mahx_res_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
    if (mode >= 16442 && mode < 16443) { /* deferred destroy hook task */
        Value idv = modx_fn_data(vm, fn);
        Value a[1] = { idv };
        mahx_emit(vm, "\001mahx_sym_destroy", 1, a);
        return v_undef();
    }
    if (mode >= 16430 && mode < 16431) { /* AsyncResource constructor (also snapshot asyncResource) */
        if (!vm->native_constructing && argc == 0 && !self) { vm_throw_type(vm, "Class constructor AsyncResource cannot be invoked without 'new'"); return v_undef(); }
        Value typev = argc > 0 ? argv[0] : v_undef();
        if (typev.t != V_STR) {
            if (vm->native_constructing) { mahx_throw_type_arg(vm, "type", "of type string", typev); return v_undef(); }
            typev = v_str("Snapshot");
        }
        double trigger = mahx_exec_id(vm);
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value tv = get_property(vm, argv[1], "triggerAsyncId");
            if (vm_stopped(vm)) return v_undef();
            if (tv.t != V_UNDEF) {
                if (tv.t != V_NUM || !(tv.u.n >= 0) || tv.u.n != (double)(long long)tv.u.n) {
                    char buf[128], msg[192];
                    if (tv.t == V_STR) snprintf(buf, sizeof(buf), "%s", tv.u.s ? tv.u.s : "");
                    else { char d[128]; mahx_type_desc(tv, d, sizeof(d)); snprintf(buf, sizeof(buf), "%s", d); }
                    snprintf(msg, sizeof(msg), "Invalid triggerAsyncId value: %s", buf);
                    modn_throw_code(vm, "RangeError", "ERR_INVALID_ASYNC_ID", msg);
                    return v_undef();
                }
                trigger = tv.u.n;
            }
        }
        Value rv = mahx_res_make(vm, typev, trigger, 0);
        if (vm->native_constructing && self) {
            /* keep self identity if engine preallocated it; copy hidden fields */
            Obj *ro = rv.u.o;
            obj_define_data(self, "\001mahx_id", obj_get(ro, "\001mahx_id"), 1, 0, 1);
            obj_define_data(self, "\001mahx_trig", obj_get(ro, "\001mahx_trig"), 1, 0, 1);
            obj_define_data(self, "\001mahx_type", obj_get(ro, "\001mahx_type"), 1, 0, 1);
            return v_obj(self);
        }
        return rv;
    }
    if (mode >= 16431 && mode < 16436) { /* AsyncResource prototype methods */
        if (!self) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Value idv = obj_get(self, "\001mahx_id");
        Value trigv = obj_get(self, "\001mahx_trig");
        if (mode >= 16431 && mode < 16432) { /* runInAsyncScope(fn, thisArg, ...args) */
            Value f = argc > 0 ? argv[0] : v_undef();
            if (!mahx_callable(f)) { mahx_throw_apply(vm, f); return v_undef(); }
            Value th = argc > 1 ? argv[1] : v_undef();
            Value old_id = mahx_gget(vm, "\001mahx_cur_id");
            Value old_trig = mahx_gget(vm, "\001mahx_cur_trig");
            Value old_res = mahx_gget(vm, "\001mahx_cur_res");
            mahx_gset(vm, "\001mahx_cur_id", idv.t == V_NUM ? idv : v_num(1));
            mahx_gset(vm, "\001mahx_cur_trig", trigv.t == V_NUM ? trigv : v_num(0));
            mahx_gset(vm, "\001mahx_cur_res", v_obj(self));
            Value a[1] = { idv.t == V_NUM ? idv : v_num(1) };
            mahx_emit(vm, "\001mahx_sym_before", 1, a);
            Value r = call_value(vm, f, th, argc > 2 ? argc - 2 : 0, argc > 2 ? argv + 2 : NULL);
            mahx_emit(vm, "\001mahx_sym_after", 1, a);
            mahx_gset(vm, "\001mahx_cur_id", old_id.t == V_NUM ? old_id : v_num(1));
            mahx_gset(vm, "\001mahx_cur_trig", old_trig.t == V_NUM ? old_trig : v_num(0));
            mahx_gset(vm, "\001mahx_cur_res", old_res);
            return r;
        }
        if (mode >= 16432 && mode < 16433) { /* emitDestroy: defer destroy callback */
            Value task = mahx_fn(vm, "destroyTask", 16442, 0, idv.t == V_NUM ? idv : v_num(1));
            task_push_fn(vm, task, 0, NULL);
            return v_obj(self);
        }
        if (mode >= 16433 && mode < 16434) { /* asyncId */
            return idv.t == V_NUM ? idv : v_num(0);
        }
        if (mode >= 16434 && mode < 16435) { /* triggerAsyncId */
            return trigv.t == V_NUM ? trigv : v_num(0);
        }
        if (mode >= 16435 && mode < 16436) { /* bind(fn, thisArg) */
            Value f = argc > 0 ? argv[0] : v_undef();
            if (!mahx_callable(f)) { mahx_throw_type_arg(vm, "fn", "of type function", f); return v_undef(); }
            Obj *holder = obj_new(OBJ_OBJECT);
            obj_set(holder, "\001mahx_res", v_obj(self));
            obj_set(holder, "\001mahx_fn", f);
            obj_set(holder, "\001mahx_this", argc > 1 ? argv[1] : v_undef());
            Value bf = mahx_fn(vm, "bound runInAsyncScope", 16436, (int)mahx_fn_length(vm, f), v_obj(holder));
            if (bf.t == V_OBJ && bf.u.o) { Prop *pn = obj_find_prop(bf.u.o, "name"); if (pn) pn->val = v_str("bound runInAsyncScope"); }
            Value br = mahx_res_make(vm, v_str("bound runInAsyncScope"), mahx_exec_id(vm), 0);
            mahx_attach_bound_meta(vm, bf, br);
            return bf;
        }
        return v_undef();
    }
    if (mode >= 16436 && mode < 16437) { /* bound runInAsyncScope wrapper */
        Value dv = modx_fn_data(vm, fn);
        if (dv.t != V_OBJ || !dv.u.o) return v_undef();
        Value res = obj_get(dv.u.o, "\001mahx_res");
        Value f = obj_get(dv.u.o, "\001mahx_fn");
        Value th = obj_get(dv.u.o, "\001mahx_this");
        if (res.t != V_OBJ || !res.u.o) return v_undef();
        Obj *holder = obj_new(OBJ_OBJECT);
        obj_set(holder, "\001mahx_res", res);
        obj_set(holder, "\001mahx_fn", f);
        obj_set(holder, "\001mahx_this", th);
        Value *na = (Value *)xmalloc(sizeof(Value) * (size_t)(argc + 2));
        Value ra[2] = { f, th };
        na[0] = ra[0];
        for (int i = 1; i < argc + 2; i++) na[i] = (i == 1) ? th : argv[i - 2];
        /* call runInAsyncScope on the resource with (fn, thisArg, ...args) */
        Obj *ro = res.u.o;
        Value idv = obj_get(ro, "\001mahx_id");
        Value trigv = obj_get(ro, "\001mahx_trig");
        Value old_id = mahx_gget(vm, "\001mahx_cur_id");
        Value old_trig = mahx_gget(vm, "\001mahx_cur_trig");
        mahx_gset(vm, "\001mahx_cur_id", idv.t == V_NUM ? idv : v_num(1));
        mahx_gset(vm, "\001mahx_cur_trig", trigv.t == V_NUM ? trigv : v_num(0));
        Value a[1] = { idv.t == V_NUM ? idv : v_num(1) };
        mahx_emit(vm, "\001mahx_sym_before", 1, a);
        Value r = call_value(vm, f, th, argc, argv);
        mahx_emit(vm, "\001mahx_sym_after", 1, a);
        mahx_gset(vm, "\001mahx_cur_id", old_id.t == V_NUM ? old_id : v_num(1));
        mahx_gset(vm, "\001mahx_cur_trig", old_trig.t == V_NUM ? old_trig : v_num(0));
        free(na);
        return r;
    }
    if (mode >= 16437 && mode < 16438) { /* AsyncResource static bind(fn, type, thisArg) */
        Value f = argc > 0 ? argv[0] : v_undef();
        if (!mahx_callable(f)) { mahx_throw_type_arg(vm, "fn", "of type function", f); return v_undef(); }
        Value typev = (argc > 1 && argv[1].t != V_UNDEF) ? argv[1] : v_str("bound an async resource");
        if (typev.t != V_STR) { mahx_throw_type_arg(vm, "type", "of type string", typev); return v_undef(); }
        Value th = argc > 2 ? argv[2] : v_undef();
        Value rv = mahx_res_make(vm, typev, mahx_exec_id(vm), 0);
        if (vm_stopped(vm)) return v_undef();
        Obj *holder = obj_new(OBJ_OBJECT);
        obj_set(holder, "\001mahx_res", rv);
        obj_set(holder, "\001mahx_fn", f);
        obj_set(holder, "\001mahx_this", th);
        Value bf = mahx_fn(vm, "bound runInAsyncScope", 16436, (int)mahx_fn_length(vm, f), v_obj(holder));
        if (bf.t == V_OBJ && bf.u.o) { Prop *pn = obj_find_prop(bf.u.o, "name"); if (pn) pn->val = v_str("bound runInAsyncScope"); }
        mahx_attach_bound_meta(vm, bf, rv);
        return bf;
    }
    if (mode >= 16439 && mode < 16440) { /* executionAsyncId */
        Value c = mahx_gget(vm, "\001mahx_cur_id");
        return c.t == V_NUM ? c : v_num(1);
    }
    if (mode >= 16440 && mode < 16441) { /* triggerAsyncId */
        Value c = mahx_gget(vm, "\001mahx_cur_trig");
        return c.t == V_NUM ? c : v_num(0);
    }
    if (mode >= 16441 && mode < 16442) { /* executionAsyncResource */
        Value c = mahx_gget(vm, "\001mahx_cur_res");
        if (c.t == V_OBJ && c.u.o) return c;
        Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
        mahx_gset(vm, "\001mahx_cur_res", v_obj(o));
        return v_obj(o);
    }
    return v_undef();
}
static double mahx_exec_id(VM *vm) {
    Value c = mahx_gget(vm, "\001mahx_cur_id");
    return c.t == V_NUM ? c.u.n : 1.0;
}
/* ---------------- createHook / AsyncHook ---------------- */
static Obj *mahx_hook_list(VM *vm) {
    Value cv = mahx_gget(vm, "\001mahx_hooks");
    if (cv.t == V_OBJ && cv.u.o && cv.u.o->type == OBJ_ARRAY) return cv.u.o;
    Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
    mahx_gset(vm, "\001mahx_hooks", v_obj(a));
    return a;
}
static int mahx_hook_enabled(Obj *h) {
    if (!h) return 0;
    Value ev = obj_get(h, "\001mahx_hen");
    return ev.t == V_BOOL && ev.u.b;
}
static void mahx_emit(VM *vm, const char *symkey, int nargs, Value *args) {
    Value sv = mahx_gget(vm, symkey);
    if (sv.t != V_OBJ || !sv.u.o || sv.u.o->type != OBJ_SYMBOL) return;
    const char *key = symbol_prop_key(sv.u.o);
    Obj *list = mahx_hook_list(vm);
    int n = list->len;
    if (n <= 0) return;
    Value *snap = (Value *)xmalloc(sizeof(Value) * (size_t)n);
    for (int i = 0; i < n; i++) snap[i] = list->items[i];
    for (int i = 0; i < n; i++) {
        Value hv = snap[i];
        if (hv.t != V_OBJ || !hv.u.o) continue;
        if (!mahx_hook_enabled(hv.u.o)) continue;
        Value cb = obj_get(hv.u.o, key);
        if (!mahx_callable(cb)) continue;
        call_value(vm, cb, v_undef(), nargs, args);
        if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    free(snap);
}
static Value mahx_hook_make(VM *vm, Value opts) {
    Value pv = mahx_gget(vm, "\001mahx_hook_proto");
    Obj *h = obj_new(OBJ_OBJECT);
    h->proto = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : vm->object_proto;
    static const char *fields[] = { "init", "before", "after", "destroy", "promiseResolve" };
    static const char *symkeys[] = { "\001mahx_sym_init", "\001mahx_sym_before", "\001mahx_sym_after", "\001mahx_sym_destroy", "\001mahx_sym_promise" };
    for (int i = 0; i < 5; i++) {
        Value cv = v_undef();
        if (opts.t == V_OBJ && opts.u.o) {
            Prop *p = obj_find_prop(opts.u.o, fields[i]);
            if (p) cv = p->val;
        }
        if (cv.t != V_UNDEF && !mahx_callable(cv)) {
            char msg[128]; snprintf(msg, sizeof(msg), "hook.%s must be a function", fields[i]);
            modn_throw_code(vm, "TypeError", "ERR_ASYNC_CALLBACK", msg);
            return v_undef();
        }
        Value sym = mahx_gget(vm, symkeys[i]);
        if (sym.t == V_OBJ && sym.u.o && sym.u.o->type == OBJ_SYMBOL) {
            obj_set(h, symbol_prop_key(sym.u.o), cv);
        }
    }
    Value nosym = mahx_gget(vm, "\001mahx_sym_nopromise");
    if (nosym.t == V_OBJ && nosym.u.o && nosym.u.o->type == OBJ_SYMBOL) obj_set(h, symbol_prop_key(nosym.u.o), v_bool(0));
    obj_define_data(h, "\001mahx_hen", v_bool(0), 1, 0, 1);
    return v_obj(h);
}
static Value mahx_hook_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode >= 16420 && mode < 16421) { /* createHook(callbacks) */
        Value o = argc > 0 ? argv[0] : v_undef();
        if (o.t == V_UNDEF || o.t == V_NULL) { vm_throw_type(vm, "Cannot destructure property 'init' of 'undefined' as it is undefined."); return v_undef(); }
        return mahx_hook_make(vm, o);
    }
    if (mode >= 16421 && mode < 16425) { /* AsyncHook proto enable/disable/ctor */
        if (mode >= 16421 && mode < 16422) { /* ctor (not directly exposed, used internally?) */
            return mahx_hook_make(vm, argc > 0 ? argv[0] : v_undef());
        }
        Obj *h = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
        if (!h) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Obj *list = mahx_hook_list(vm);
        if (mode >= 16422 && mode < 16423) { /* enable */
            if (!mahx_hook_enabled(h)) {
                obj_define_data(h, "\001mahx_hen", v_bool(1), 1, 0, 1);
                int found = 0;
                for (int i = 0; i < list->len; i++) if (list->items[i].t == V_OBJ && list->items[i].u.o == h) { found = 1; break; }
                if (!found) array_push_raw(list, v_obj(h));
            }
            return v_obj(h);
        }
        if (mode >= 16423 && mode < 16424) { /* disable */
            obj_define_data(h, "\001mahx_hen", v_bool(0), 1, 0, 1);
            for (int i = 0; i < list->len; i++) {
                if (list->items[i].t == V_OBJ && list->items[i].u.o == h) {
                    for (int j = i; j + 1 < list->len; j++) list->items[j] = list->items[j + 1];
                    list->len--;
                    break;
                }
            }
            return v_obj(h);
        }
    }
    return v_undef();
}
static Value mahx_make_providers(VM *vm) {
    static const char *prov[] = {
        "NONE","DIRHANDLE","DNSCHANNEL","ELDHISTOGRAM","FILEHANDLE","FILEHANDLECLOSEREQ","BLOBREADER","FSEVENTWRAP","FSREQCALLBACK","FSREQPROMISE",
        "GETADDRINFOREQWRAP","GETNAMEINFOREQWRAP","HEAPSNAPSHOT","HTTP2SESSION","HTTP2STREAM","HTTP2PING","HTTP2SETTINGS","HTTPINCOMINGMESSAGE","HTTPCLIENTREQUEST","JSSTREAM",
        "JSUDPWRAP","MESSAGEPORT","PIPECONNECTWRAP","PIPESERVERWRAP","PIPEWRAP","PROCESSWRAP","PROMISE","QUERYWRAP","QUIC_ENDPOINT","QUIC_LOGSTREAM",
        "QUIC_PACKET","QUIC_SESSION","QUIC_STREAM","QUIC_UDP","SHUTDOWNWRAP","SIGNALWRAP","STATWATCHER","STREAMPIPE","TCPCONNECTWRAP","TCPSERVERWRAP",
        "TCPWRAP","TTYWRAP","UDPSENDWRAP","UDPWRAP","SIGINTWATCHDOG","WORKER","WORKERCPUPROFILE","WORKERCPUUSAGE","WORKERHEAPSNAPSHOT","WORKERHEAPSTATISTICS",
        "WRITEWRAP","ZLIB","CHECKPRIMEREQUEST","PBKDF2REQUEST","KEYPAIRGENREQUEST","KEYGENREQUEST","KEYEXPORTREQUEST","CIPHERREQUEST","DERIVEBITSREQUEST","HASHREQUEST",
        "RANDOMBYTESREQUEST","RANDOMPRIMEREQUEST","SCRYPTREQUEST","SIGNREQUEST","TLSWRAP","VERIFYREQUEST",NULL
    };
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = NULL;
    for (int i = 0; prov[i]; i++) obj_set(o, prov[i], v_num((double)i));
    return v_obj(o);
}
static Obj *mahx_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    /* initialize state */
    mahx_gset(vm, "\001mahx_next_id", v_num(1));
    mahx_gset(vm, "\001mahx_cur_id", v_num(1));
    mahx_gset(vm, "\001mahx_cur_trig", v_num(0));
    mahx_gset(vm, "\001mahx_hooks", v_obj(obj_new(OBJ_ARRAY)));
    Prop *ap = obj_find_prop(mahx_hook_list(vm), "x"); (void)ap;
    mahx_hook_list(vm)->proto = vm->array_proto;
    static const char *symkeys[] = { "\001mahx_sym_init", "\001mahx_sym_before", "\001mahx_sym_after", "\001mahx_sym_destroy", "\001mahx_sym_promise", "\001mahx_sym_nopromise" };
    static const char *symdesc[] = { "init", "before", "after", "destroy", "promiseResolve", "kNoPromiseHook" };
    for (int i = 0; i < 6; i++) mahx_gset(vm, symkeys[i], mahx_make_sym(vm, symdesc[i]));
    /* AsyncLocalStorage prototype */
    Value als_pv = mahx_gget(vm, "\001mahx_als_proto");
    Obj *alsp = NULL;
    if (als_pv.t == V_OBJ && als_pv.u.o) alsp = als_pv.u.o;
    else {
        alsp = obj_new(OBJ_OBJECT); if (vm->object_proto) alsp->proto = vm->object_proto;
        mahx_def_method(vm, alsp, "constructor", 16400, 0);
        mahx_def_method(vm, alsp, "disable", 16405, 0);
        mahx_def_method(vm, alsp, "_enable", 16406, 0);
        mahx_def_method(vm, alsp, "_propagate", 16407, 3);
        mahx_def_method(vm, alsp, "enterWith", 16403, 1);
        mahx_def_method(vm, alsp, "run", 16401, 2);
        mahx_def_method(vm, alsp, "exit", 16404, 1);
        mahx_def_method(vm, alsp, "getStore", 16402, 0);
        mahx_gset(vm, "\001mahx_als_proto", v_obj(alsp));
    }
    /* AsyncResource prototype */
    Value res_pv = mahx_gget(vm, "\001mahx_res_proto");
    Obj *resp = NULL;
    if (res_pv.t == V_OBJ && res_pv.u.o) resp = res_pv.u.o;
    else {
        resp = obj_new(OBJ_OBJECT); if (vm->object_proto) resp->proto = vm->object_proto;
        mahx_def_method(vm, resp, "constructor", 16430, 1);
        mahx_def_method(vm, resp, "runInAsyncScope", 16431, 2);
        mahx_def_method(vm, resp, "emitDestroy", 16432, 0);
        mahx_def_method(vm, resp, "asyncId", 16433, 0);
        mahx_def_method(vm, resp, "triggerAsyncId", 16434, 0);
        mahx_def_method(vm, resp, "bind", 16435, 2);
        mahx_gset(vm, "\001mahx_res_proto", v_obj(resp));
    }
    /* AsyncHook prototype */
    Value hook_pv = mahx_gget(vm, "\001mahx_hook_proto");
    Obj *hookp = NULL;
    if (hook_pv.t == V_OBJ && hook_pv.u.o) hookp = hook_pv.u.o;
    else {
        hookp = obj_new(OBJ_OBJECT); if (vm->object_proto) hookp->proto = vm->object_proto;
        mahx_def_method(vm, hookp, "constructor", 16421, 1);
        mahx_def_method(vm, hookp, "enable", 16422, 0);
        mahx_def_method(vm, hookp, "disable", 16423, 0);
        mahx_gset(vm, "\001mahx_hook_proto", v_obj(hookp));
    }
    (void)hookp; (void)alsp; (void)resp;
    /* module exports in Node v22.24 order */
    Value alsc = mahx_fn(vm, "AsyncLocalStorage", 16400, 0, v_undef());
    if (alsc.t == V_OBJ && alsc.u.o) {
        obj_set(alsc.u.o, "prototype", v_obj(alsp));
        Prop *pp = obj_find_prop(alsc.u.o, "prototype"); if (pp) { pp->enumerable = 0; pp->writable = 0; pp->configurable = 0; }
        Prop *cp = obj_find_prop(alsp, "constructor"); if (cp) cp->val = alsc;
        mahx_def_static(vm, alsc.u.o, "bind", 16408, 1);
        mahx_def_static(vm, alsc.u.o, "snapshot", 16411, 0);
    }
    obj_set(m, "AsyncLocalStorage", alsc);
    Value ahctor = mahx_fn(vm, "AsyncHook", 16421, 1, v_undef());
    if (ahctor.t == V_OBJ && ahctor.u.o) {
        obj_set(ahctor.u.o, "prototype", v_obj(hookp));
        Prop *pp = obj_find_prop(ahctor.u.o, "prototype"); if (pp) { pp->enumerable = 0; pp->writable = 0; pp->configurable = 0; }
        Prop *cp = obj_find_prop(hookp, "constructor"); if (cp) cp->val = ahctor;
    }
    Value ch = mahx_fn(vm, "createHook", 16420, 1, v_undef());
    mahx_attach_default_proto(vm, ch);
    obj_set(m, "createHook", ch);
    { Value f = mahx_fn(vm, "executionAsyncId", 16439, 0, v_undef()); mahx_attach_default_proto(vm, f); obj_set(m, "executionAsyncId", f); }
    { Value f = mahx_fn(vm, "triggerAsyncId", 16440, 0, v_undef()); mahx_attach_default_proto(vm, f); obj_set(m, "triggerAsyncId", f); }
    { Value f = mahx_fn(vm, "executionAsyncResource", 16441, 0, v_undef()); mahx_attach_default_proto(vm, f); obj_set(m, "executionAsyncResource", f); }
    obj_set(m, "asyncWrapProviders", mahx_make_providers(vm));
    Value resc = mahx_fn(vm, "AsyncResource", 16430, 1, v_undef());
    if (resc.t == V_OBJ && resc.u.o) {
        obj_set(resc.u.o, "prototype", v_obj(resp));
        Prop *pp = obj_find_prop(resc.u.o, "prototype"); if (pp) { pp->enumerable = 0; pp->writable = 0; pp->configurable = 0; }
        Prop *cp = obj_find_prop(resp, "constructor"); if (cp) cp->val = resc;
        mahx_def_static(vm, resc.u.o, "bind", 16437, 3);
    }
    obj_set(m, "AsyncResource", resc);
    obj_set(m, "async_hooks", v_obj(m));
    return m;
}
static Value mahx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 16400 && mode < 16420) return mahx_als_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16420 && mode < 16430) return mahx_hook_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16430 && mode < 16450) return mahx_res_native(vm, thisv, argc, argv, mode, name, fn);
    return v_undef();
}
