/* c-JSC Node trace_events module: createTracing/getEnabledCategories with
 * category validation, enabled state and process-global enabled category set.
 * Pure C99. */

static const char *mte_type_desc(Value v, char *buf, size_t cap) {
    switch (v.t) {
        case V_UNDEF: return "undefined";
        case V_NULL: return "null";
        case V_BOOL: snprintf(buf, cap, "type boolean (%s)", v.u.b ? "true" : "false"); return buf;
        case V_NUM: {
            if (v.u.n == (long long)v.u.n) snprintf(buf, cap, "type number (%lld)", (long long)v.u.n);
            else snprintf(buf, cap, "type number (%g)", v.u.n);
            return buf;
        }
        case V_STR:
            snprintf(buf, cap, "type string ('%s')", v.u.s ? v.u.s : "");
            return buf;
        case V_OBJ:
            if (v.u.o && v.u.o->type == OBJ_ARRAY) return "an instance of Array";
            if (v.u.o && v.u.o->type == OBJ_FUNC) return "function";
            if (v.u.o && v.u.o->type == OBJ_NATIVE) return "function";
            if (v.u.o && v.u.o->type == OBJ_DATE) return "an instance of Date";
            if (v.u.o && v.u.o->type == OBJ_REGEXP) return "an instance of RegExp";
            if (v.u.o && v.u.o->type == OBJ_ERROR) return "an instance of Error";
            if (v.u.o && v.u.o->type == OBJ_PROMISE) return "an instance of Promise";
            return "an instance of Object";
    }
    return "an instance of Object";
}

static void mte_throw_arg(VM *vm, const char *prop, Value got) {
    char desc[256];
    const char *d = mte_type_desc(got, desc, sizeof(desc));
    char msg[512];
    if (!strcmp(d, "undefined") || !strcmp(d, "null")) snprintf(msg, sizeof(msg), "The \"%s\" argument must be of type object. Received %s", prop, d);
    else snprintf(msg, sizeof(msg), "The \"%s\" argument must be of type object. Received %s", prop, d);
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
}

/* local direct property lookup without VM error machinery */
static Value mte_get_direct(Value obj, const char *key) {
    if (obj.t != V_OBJ || !obj.u.o) return v_undef();
    Prop *p = obj_find_prop(obj.u.o, key);
    if (!p || p->accessor) return v_undef();
    return p->val;
}

static Obj *mte_enabled_list(VM *vm) {
    Value v = env_get(vm->global, "\001_te_enabled");
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY) return v.u.o;
    Obj *a = obj_new(OBJ_ARRAY);
    env_define(vm->global, "\001_te_enabled", v_obj(a));
    return a;
}

static int mte_list_has(Obj *a, Value tracer) {
    for (int i = 0; i < a->len; i++) if (a->items[i].t == V_OBJ && tracer.t == V_OBJ && a->items[i].u.o == tracer.u.o) return 1;
    return 0;
}

static void mte_list_add(VM *vm, Value tracer) {
    Obj *a = mte_enabled_list(vm);
    if (!mte_list_has(a, tracer)) array_push_raw(a, tracer);
}

static void mte_list_del(Obj *a, Value tracer) {
    for (int i = 0; i < a->len; i++) {
        if (a->items[i].t == V_OBJ && tracer.t == V_OBJ && a->items[i].u.o == tracer.u.o) {
            for (int j = i; j + 1 < a->len; j++) a->items[j] = a->items[j + 1];
            a->len--;
            return;
        }
    }
}

static Value mte_get_enabled_categories(VM *vm) {
    Obj *list = mte_enabled_list(vm);
    char *cats[512]; int nc = 0;
    for (int i = 0; i < list->len; i++) {
        Value st = mte_get_direct(list->items[i], "\001_te_state");
        if (st.t != V_OBJ || !st.u.o) {
            if (list->items[i].t == V_OBJ && list->items[i].u.o) st = list->items[i].u.o->helper_items;
            if (st.t != V_OBJ || !st.u.o) continue;
        }
        Value cs = mte_get_direct(st, "\001_te_cats");
        if (cs.t != V_STR || !cs.u.s) continue;
        const char *p = cs.u.s;
        while (*p && nc < 512) {
            const char *q = strchr(p, ',');
            size_t len = q ? (size_t)(q - p) : strlen(p);
            if (len > 0) {
                char *s = xmalloc(len + 1);
                memcpy(s, p, len); s[len] = 0;
                int dup = 0;
                for (int k = 0; k < nc; k++) if (!strcmp(cats[k], s)) { dup = 1; break; }
                if (dup) free(s); else cats[nc++] = s;
            }
            if (!q) break;
            p = q + 1;
        }
    }
    if (nc == 0) return v_undef();
    for (int i = 1; i < nc; i++) {
        char *key = cats[i]; int j = i - 1;
        while (j >= 0 && strcmp(cats[j], key) > 0) { cats[j + 1] = cats[j]; j--; }
        cats[j + 1] = key;
    }
    Buf b; buf_init(&b);
    for (int i = 0; i < nc; i++) {
        if (i) buf_putc(&b, ',');
        for (const char *s = cats[i]; *s; s++) buf_putc(&b, *s);
        free(cats[i]);
    }
    char *out = buf_take(&b);
    Value r = v_str(out ? out : "");
    free(out);
    return r;
}

static Value mte_create_tracing(VM *vm, int argc, Value *argv) {
    Value opts = argc > 0 ? argv[0] : v_undef();
    if (opts.t != V_OBJ || !opts.u.o || opts.u.o->type == OBJ_ARRAY) {
        mte_throw_arg(vm, "options", opts);
        return v_undef();
    }
    Value cats = get_property(vm, opts, "categories");
    if (vm_stopped(vm)) return v_undef();
    if (cats.t != V_OBJ || !cats.u.o || cats.u.o->type != OBJ_ARRAY) {
        char desc[256]; const char *d = mte_type_desc(cats, desc, sizeof(desc));
        char msg[512];
        snprintf(msg, sizeof(msg), "The \"options.categories\" property must be an instance of Array. Received %s", d);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Obj *arr = cats.u.o;
    if (arr->len == 0) {
        modn_throw_code(vm, "TypeError", "ERR_TRACE_EVENTS_CATEGORY_REQUIRED", "At least one category is required");
        return v_undef();
    }
    for (int i = 0; i < arr->len; i++) {
        if (arr->items[i].t != V_STR) {
            char desc[256]; const char *d = mte_type_desc(arr->items[i], desc, sizeof(desc));
            char msg[512];
            snprintf(msg, sizeof(msg), "The \"options.categories[%d]\" property must be of type string. Received %s", i, d);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
    }
    Buf b; buf_init(&b);
    for (int i = 0; i < arr->len; i++) {
        if (i) buf_putc(&b, ',');
        const char *s = arr->items[i].u.s ? arr->items[i].u.s : "";
        for (; *s; s++) buf_putc(&b, *s);
    }
    char *joined = buf_take(&b);
    Obj *st = obj_new(OBJ_OBJECT);
    obj_set(st, "\001_te_cats", v_str(joined ? joined : ""));
    obj_set(st, "\001_te_enabled", v_bool(0));
    free(joined);

    Obj *proto = NULL;
    Value pv = env_get(vm->global, "\001_te_proto");
    if (pv.t == V_OBJ && pv.u.o) proto = pv.u.o;
    if (!proto) {
        proto = obj_new(OBJ_OBJECT);
        if (vm->object_proto) proto->proto = vm->object_proto;
        Value ctor = modn_new_fn("Tracing", 0);
        obj_define_data(proto, "constructor", ctor, 1, 0, 1);
        obj_define_data(proto, "enable", modn_new_fn("enable", 14304), 1, 0, 1);
        obj_define_data(proto, "disable", modn_new_fn("disable", 14305), 1, 0, 1);
        obj_define_accessor(proto, "enabled", modn_new_fn("get enabled", 14302), v_undef());
        obj_define_accessor(proto, "categories", modn_new_fn("get categories", 14303), v_undef());
        Prop *p;
        p = obj_find_prop(proto, "enabled"); if (p) p->enumerable = 0;
        p = obj_find_prop(proto, "categories"); if (p) p->enumerable = 0;
        env_define(vm->global, "\001_te_proto", v_obj(proto));
    }
    Obj *t = obj_new(OBJ_OBJECT);
    t->proto = proto;
    t->helper_items = v_obj(st);
    return v_obj(t);
}

static Value mte_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode >= 14300 && mode < 14301) return mte_create_tracing(vm, argc, argv);
    if (mode >= 14301 && mode < 14302) return mte_get_enabled_categories(vm);
    Value st = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o->helper_items : v_undef();
    if (st.t != V_OBJ || !st.u.o || mte_get_direct(st, "\001_te_cats").t != V_STR) {
        vm_throw_type(vm, "Illegal invocation");
        return v_undef();
    }
    if (mode >= 14302 && mode < 14303) {
        return mte_get_direct(st, "\001_te_enabled");
    }
    if (mode >= 14303 && mode < 14304) {
        return mte_get_direct(st, "\001_te_cats");
    }
    if (mode >= 14304 && mode < 14305) {
        int was = 0;
        Prop *p = obj_find_prop(st.u.o, "\001_te_enabled");
        if (p && p->val.t == V_BOOL && p->val.u.b) was = 1;
        obj_set(st.u.o, "\001_te_enabled", v_bool(1));
        if (!was) mte_list_add(vm, thisv);
        return v_undef();
    }
    if (mode >= 14305 && mode < 14306) {
        int was = 0;
        Prop *p = obj_find_prop(st.u.o, "\001_te_enabled");
        if (p && p->val.t == V_BOOL && p->val.u.b) was = 1;
        obj_set(st.u.o, "\001_te_enabled", v_bool(0));
        if (was) mte_list_del(mte_enabled_list(vm), thisv);
        return v_undef();
    }
    return v_undef();
}

static Obj *mte_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    obj_set(m, "createTracing", modn_new_fn("createTracing", 14300));
    obj_set(m, "getEnabledCategories", modn_new_fn("getEnabledCategories", 14301));
    return m;
}
