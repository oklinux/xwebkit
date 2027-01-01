/* c-JSC Node compatibility: real perf_hooks module (Performance entries,
 * marks/measures, PerformanceObserver, resource timing, histogram helpers).
 * Pure C99/libc. Native mode 16200-16299. */
static Obj *mph_global_obj(VM *vm) { return vm->global_object; }
static Value mph_gget(VM *vm, const char *key) { return obj_get(mph_global_obj(vm), key); }
static void mph_gset(VM *vm, const char *key, Value v) {
    Obj *g = mph_global_obj(vm);
    if (!g) return;
    for (Prop *p = g->props; p; p = p->next) if (!strcmp(p->key, key)) { p->val = v; return; }
    obj_define_data(g, key, v, 1, 0, 1);
}
static void mph_meta(Obj *o, const char *name, int len) {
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
static Value mph_fn(VM *vm, const char *name, double mode, int len, Value data) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) {
        fv.u.o->helper_items = modx_holder(vm, mode, data);
        mph_meta(fv.u.o, name, len);
    }
    return fv;
}
static double mph_clock_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}
static double mph_time_origin(VM *vm) {
    Value tv = mph_gget(vm, "\001mph_epoch");
    if (tv.t == V_NUM) return tv.u.n;
    struct timespec tr; clock_gettime(CLOCK_REALTIME, &tr);
    double origin = (double)tr.tv_sec * 1000.0 + (double)tr.tv_nsec / 1000000.0;
    mph_gset(vm, "\001mph_epoch", v_num(origin));
    if (mph_gget(vm, "\001mph_base").t != V_NUM) mph_gset(vm, "\001mph_base", v_num(mph_clock_ms()));
    return origin;
}
static double mph_now(VM *vm) {
    Value bv = mph_gget(vm, "\001mph_base");
    if (bv.t != V_NUM) { double b = mph_clock_ms(); mph_gset(vm, "\001mph_base", v_num(b)); return 0; }
    return mph_clock_ms() - bv.u.n;
}
static Obj *mph_entries(VM *vm) {
    Value ev = mph_gget(vm, "\001mph_entries");
    if (ev.t == V_OBJ && ev.u.o && ev.u.o->type == OBJ_ARRAY) return ev.u.o;
    Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
    mph_gset(vm, "\001mph_entries", v_obj(a));
    return a;
}
static Obj *mph_observers(VM *vm) {
    Value ov = mph_gget(vm, "\001mph_observers");
    if (ov.t == V_OBJ && ov.u.o && ov.u.o->type == OBJ_ARRAY) return ov.u.o;
    Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
    mph_gset(vm, "\001mph_observers", v_obj(a));
    return a;
}
static Obj *mph_proto(VM *vm, const char *key) {
    Value pv = mph_gget(vm, key);
    return (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
}
static double mph_val_num(VM *vm, Value v, double fallback) {
    if (v.t == V_NUM) return v.u.n;
    if (v.t == V_UNDEF) return fallback;
    double d = value_to_number(v);
    if (isnan(d)) return fallback;
    return d;
}
static char *mph_val_str(VM *vm, Value v, const char *fallback) {
    if (v.t == V_UNDEF) return xstrdup(fallback ? fallback : "");
    if (v.t == V_STR) return xstrdup(v.u.s ? v.u.s : "");
    Value s = value_to_string(vm, v);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return xstrdup(fallback ? fallback : ""); }
    char *r = value_to_cstring(vm, s);
    return r ? r : xstrdup(fallback ? fallback : "");
}
static void mph_set_detail(VM *vm, Obj *e, Value detail) {
    if (detail.t == V_UNDEF) detail = v_null();
    obj_define_data(e, "\001mph_detail", detail, 1, 0, 1);
}
static Value mph_make_entry_obj(VM *vm, const char *proto_key, const char *name, const char *type, double start, double dur, Value detail) {
    Obj *e = obj_new(OBJ_OBJECT);
    Obj *p = mph_proto(vm, proto_key);
    e->proto = p ? p : vm->object_proto;
    if (name) obj_define_data(e, "\001mph_name", v_str(name), 1, 0, 1); else obj_define_data(e, "\001mph_name", v_undef(), 1, 0, 1);
    if (type) obj_define_data(e, "\001mph_entryType", v_str(type), 1, 0, 1); else obj_define_data(e, "\001mph_entryType", v_str("mark"), 1, 0, 1);
    obj_define_data(e, "\001mph_startTime", v_num(start), 1, 0, 1);
    obj_define_data(e, "\001mph_duration", v_num(dur), 1, 0, 1);
    mph_set_detail(vm, e, detail);
    return v_obj(e);
}
static Value mph_prop_get(VM *vm, Value thisv, const char *field) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    char key[40]; snprintf(key, sizeof(key), "\001mph_%s", field);
    Value v = obj_get(thisv.u.o, key);
    if (v.t == V_UNDEF && !strcmp(field, "detail")) return v_null();
    if (v.t == V_UNDEF && !strcmp(field, "duration")) return v_num(0);
    if (v.t == V_UNDEF && !strcmp(field, "startTime")) return v_num(0);
    return v;
}
static Value mph_entry_to_json(VM *vm, Value thisv, int resource) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
    const char *ks[] = {"name","entryType","startTime","duration",NULL};
    for (int i = 0; ks[i]; i++) obj_set(o, ks[i], mph_prop_get(vm, thisv, ks[i]));
    if (resource) {
        const char *rs[] = {"initiatorType","workerStart","redirectStart","redirectEnd","fetchStart","domainLookupStart","domainLookupEnd","connectStart","connectEnd","secureConnectionStart","nextHopProtocol","requestStart","responseStart","responseEnd","encodedBodySize","decodedBodySize","transferSize","deliveryType","responseStatus",NULL};
        for (int i = 0; rs[i]; i++) obj_set(o, rs[i], mph_prop_get(vm, thisv, rs[i]));
    } else {
        obj_set(o, "detail", mph_prop_get(vm, thisv, "detail"));
    }
    return v_obj(o);
}
static int mph_entry_match_type(VM *vm, Value entry, const char *type) {
    if (!type) return 1;
    Value tv = mph_prop_get(vm, entry, "entryType");
    return tv.t == V_STR && tv.u.s && !strcmp(tv.u.s, type);
}
static int mph_entry_match_name(VM *vm, Value entry, const char *name) {
    if (!name) return 1;
    Value nv = mph_prop_get(vm, entry, "name");
    return nv.t == V_STR && nv.u.s && !strcmp(nv.u.s, name);
}
static void mph_observer_notify(VM *vm, Value entry);
static void mph_observer_task(VM *vm, Obj *fn);
static void mph_notify_observers(VM *vm, Value entry) {
    mph_observer_notify(vm, entry);
}
static void mph_observer_notify(VM *vm, Value entry) {
    Obj *obs = mph_observers(vm);
    if (!obs) return;
    for (int i = 0; i < obs->len; i++) {
        Value ov = obs->items[i];
        if (ov.t != V_OBJ || !ov.u.o) continue;
        Obj *o = ov.u.o;
        Value conn = obj_get(o, "\001ob_conn");
        if (conn.t == V_BOOL && !conn.u.b) continue;
        Value tv = mph_prop_get(vm, entry, "entryType");
        const char *et = (tv.t == V_STR && tv.u.s) ? tv.u.s : "";
        Value typesv = obj_get(o, "\001ob_types");
        int match = 0;
        if (typesv.t == V_OBJ && typesv.u.o && typesv.u.o->type == OBJ_ARRAY) {
            for (int j = 0; j < typesv.u.o->len; j++) {
                Value t = typesv.u.o->items[j];
                if (t.t == V_STR && t.u.s && !strcmp(t.u.s, et)) { match = 1; break; }
            }
        }
        Value single = obj_get(o, "\001ob_type");
        if (!match && single.t == V_STR && single.u.s && !strcmp(single.u.s, et)) match = 1;
        if (!match) continue;
        Value qv = obj_get(o, "\001ob_queue");
        if (qv.t != V_OBJ || !qv.u.o || qv.u.o->type != OBJ_ARRAY) {
            Obj *q = obj_new(OBJ_ARRAY); if (vm->array_proto) q->proto = vm->array_proto;
            obj_define_data(o, "\001ob_queue", v_obj(q), 1, 0, 1);
            qv = v_obj(q);
        }
        array_push_raw(qv.u.o, entry);
        Value sch = obj_get(o, "\001ob_scheduled");
        if (!(sch.t == V_BOOL && sch.u.b)) {
            obj_define_data(o, "\001ob_scheduled", v_bool(1), 1, 0, 1);
            Value taskfn = mph_fn(vm, "obsDispatch", 16251, 0, ov);
            task_push_fn(vm, taskfn, 0, NULL);
        }
    }
}
static Obj *mph_make_entry_list(VM *vm, Obj *entries) {
    Obj *l = obj_new(OBJ_OBJECT);
    Obj *p = mph_proto(vm, "\001mph_list_proto");
    l->proto = p ? p : vm->object_proto;
    Obj *copy = obj_new(OBJ_ARRAY); if (vm->array_proto) copy->proto = vm->array_proto;
    if (entries) for (int i = 0; i < entries->len; i++) array_push_raw(copy, entries->items[i]);
    obj_define_data(l, "\001mph_items", v_obj(copy), 1, 0, 1);
    return l;
}
static void mph_observer_task(VM *vm, Obj *fn) {
    Value ov = modx_fn_data(vm, fn);
    if (ov.t != V_OBJ || !ov.u.o) return;
    Obj *o = ov.u.o;
    obj_define_data(o, "\001ob_scheduled", v_bool(0), 1, 0, 1);
    Value qv = obj_get(o, "\001ob_queue");
    if (qv.t != V_OBJ || !qv.u.o || qv.u.o->type != OBJ_ARRAY || qv.u.o->len <= 0) return;
    Obj *oldq = qv.u.o;
    Obj *q = obj_new(OBJ_ARRAY); if (vm->array_proto) q->proto = vm->array_proto;
    for (int i = 0; i < oldq->len; i++) array_push_raw(q, oldq->items[i]);
    oldq->len = 0;
    Obj *list = mph_make_entry_list(vm, q);
    Value cb = obj_get(o, "\001ob_cb");
    if (value_is_callable_value(cb)) {
        Value args[2] = { v_obj(list), ov };
        call_value(vm, cb, v_undef(), 2, args);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
}
static Value mph_filter_entries(VM *vm, Obj *items, const char *name, const char *type) {
    Obj *out = obj_new(OBJ_ARRAY); if (vm->array_proto) out->proto = vm->array_proto;
    if (items) for (int i = 0; i < items->len; i++) {
        Value e = items->items[i];
        if (!mph_entry_match_name(vm, e, name)) continue;
        if (!mph_entry_match_type(vm, e, type)) continue;
        array_push_raw(out, e);
    }
    return v_obj(out);
}
static Obj *mph_find_last_by_name(VM *vm, const char *name, int prefer_mark) {
    Obj *a = mph_entries(vm);
    if (!a) return NULL;
    for (int i = a->len - 1; i >= 0; i--) {
        Value e = a->items[i];
        if (e.t != V_OBJ || !e.u.o) continue;
        if (!mph_entry_match_name(vm, e, name)) continue;
        Value tv = mph_prop_get(vm, e, "entryType");
        if (prefer_mark && tv.t == V_STR && tv.u.s && strcmp(tv.u.s, "mark")) continue;
        return e.u.o;
    }
    return NULL;
}
static double mph_resolve_time(VM *vm, Value v, double def, int is_end, int *found) {
    if (found) *found = 1;
    if (v.t == V_UNDEF) return def;
    if (v.t == V_NUM) return v.u.n;
    char *n = mph_val_str(vm, v, "");
    if (!n[0]) { free(n); return def; }
    Obj *m = mph_find_last_by_name(vm, n, 1);
    free(n);
    if (!m) {
        if (found) *found = 0;
        return def;
    }
    Value sv = mph_prop_get(vm, v_obj(m), "startTime");
    Value dv = mph_prop_get(vm, v_obj(m), "duration");
    double st = sv.t == V_NUM ? sv.u.n : 0;
    return is_end ? st + (dv.t == V_NUM ? dv.u.n : 0) : st;
}
static Value mph_perf_mark(VM *vm, int argc, Value *argv) {
    char *name = argc > 0 ? mph_val_str(vm, argv[0], "undefined") : xstrdup("undefined");
    double start = mph_now(vm); Value detail = v_null();
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value st = get_property(vm, argv[1], "startTime");
        if (!vm_stopped(vm) && st.t == V_NUM) start = st.u.n;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        Value dv = get_property(vm, argv[1], "detail");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else detail = dv;
    }
    Value entry = mph_make_entry_obj(vm, "\001mph_mark_proto", name, "mark", start, 0, detail);
    Obj *a = mph_entries(vm); if (a) array_push_raw(a, entry);
    mph_notify_observers(vm, entry);
    free(name);
    return entry;
}
static void mph_throw_missing_mark(VM *vm, Value spec) {
    char *nm = mph_val_str(vm, spec, "");
    char msg[256]; snprintf(msg, sizeof(msg), "The \"%s\" performance mark has not been set", nm);
    free(nm);
    Obj *e = dom_exception_alloc(vm, msg, "SyntaxError");
    obj_set(e, "code", v_num(12));
    vm->thrown = v_obj(e); vm->throwing = 1;
}
static Value mph_perf_measure(VM *vm, int argc, Value *argv) {
    char *name = argc > 0 ? mph_val_str(vm, argv[0], "undefined") : xstrdup("undefined");
    double start = 0, end = 0, dur = 0; int have_dur = 0; Value detail = v_null();
    int found = 1;
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value sv = get_property(vm, argv[1], "start");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sv = v_undef(); }
        Value ev = get_property(vm, argv[1], "end");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ev = v_undef(); }
        Value dv = get_property(vm, argv[1], "duration");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); dv = v_undef(); }
        Value det = get_property(vm, argv[1], "detail");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else detail = det;
        start = mph_resolve_time(vm, sv, 0, 0, &found);
        if (!found) { mph_throw_missing_mark(vm, sv); free(name); return v_undef(); }
        if (dv.t == V_NUM) { dur = dv.u.n; have_dur = 1; }
        end = mph_resolve_time(vm, ev, have_dur ? start + dur : mph_now(vm), 1, &found);
        if (!found) { mph_throw_missing_mark(vm, ev); free(name); return v_undef(); }
        if (have_dur) end = start + dur;
    } else {
        Value sv = argc > 1 ? argv[1] : v_undef();
        Value ev = argc > 2 ? argv[2] : v_undef();
        start = mph_resolve_time(vm, sv, 0, 0, &found);
        if (!found) { mph_throw_missing_mark(vm, sv); free(name); return v_undef(); }
        end = mph_resolve_time(vm, ev, mph_now(vm), 1, &found);
        if (!found) { mph_throw_missing_mark(vm, ev); free(name); return v_undef(); }
    }
    if (!have_dur) dur = end >= start ? end - start : 0;
    Value entry = mph_make_entry_obj(vm, "\001mph_measure_proto", name, "measure", start, dur, detail);
    Obj *a = mph_entries(vm); if (a) array_push_raw(a, entry);
    mph_notify_observers(vm, entry);
    free(name);
    return entry;
}
static Value mph_hist_record(VM *vm, Value thisv, double val) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Obj *o = thisv.u.o;
    Value cntv = obj_get(o, "\001h_count"); double cnt = cntv.t == V_NUM ? cntv.u.n : 0;
    Value sv = obj_get(o, "\001h_sum"); double sum = sv.t == V_NUM ? sv.u.n : 0;
    Value mnv = obj_get(o, "\001h_min"); Value mxv = obj_get(o, "\001h_max");
    double mn = mnv.t == V_NUM ? mnv.u.n : val, mx = mxv.t == V_NUM ? mxv.u.n : val;
    if (val < mn) mn = val; if (val > mx) mx = val;
    cnt++; sum += val;
    Value ssq = obj_get(o, "\001h_sumsq"); double sq = ssq.t == V_NUM ? ssq.u.n : 0;
    sq += val * val;
    obj_set(o, "\001h_count", v_num(cnt));
    obj_set(o, "\001h_sum", v_num(sum));
    obj_set(o, "\001h_min", v_num(mn));
    obj_set(o, "\001h_max", v_num(mx));
    obj_set(o, "\001h_sumsq", v_num(sq));
    int bucket = 0;
    if (val > 0) { bucket = (int)floor(log2(val)); if (bucket < 0) bucket = 0; if (bucket > 63) bucket = 63; }
    char bk[32]; snprintf(bk, sizeof(bk), "\001h_b%d", bucket);
    Value bv = obj_get(o, bk); obj_set(o, bk, v_num((bv.t == V_NUM ? bv.u.n : 0) + 1));
    return v_undef();
}
static Value mph_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 16200 && mode < 16210) { /* entry getters / toJSON */
        if (mode >= 16202 && mode < 16204) return mph_entry_to_json(vm, thisv, mode >= 16203);
        const char *f = (!strncmp(name, "get ", 4)) ? name + 4 : name;
        Value v = mph_prop_get(vm, thisv, f);
        if (v.t == V_UNDEF) {
            if (!strcmp(f, "entryType")) return v_str("resource");
            if (!strcmp(f, "name")) return v_str("");
            if (!strcmp(f, "detail")) return v_null();
            if (!strcmp(f, "initiatorType")) return v_str("other");
            if (!strcmp(f, "nextHopProtocol")) return v_str("");
            if (!strcmp(f, "deliveryType")) return v_str("");
            return v_num(0);
        }
        return v;
    }
    if (mode >= 16210 && mode < 16220) { /* constructors */
        if (mode >= 16210 && mode < 16211) { /* PerformanceEntry(name,type,start,duration) */
            char *nm = argc > 0 ? mph_val_str(vm, argv[0], "undefined") : xstrdup("undefined");
            char *ty = argc > 1 ? mph_val_str(vm, argv[1], "undefined") : xstrdup("undefined");
            double st = argc > 2 ? mph_val_num(vm, argv[2], 0) : 0;
            double du = argc > 3 ? mph_val_num(vm, argv[3], 0) : 0;
            Value ev = mph_make_entry_obj(vm, "\001mph_entry_proto", nm, ty, st, du, v_null());
            free(nm); free(ty); return ev;
        }
        if (mode >= 16211 && mode < 16212) { /* PerformanceMark(name, options) */
            return mph_perf_mark(vm, argc, argv);
        }
        if (mode >= 16212 && mode < 16213) { /* PerformanceMeasure(name, options) */
            return mph_perf_measure(vm, argc, argv);
        }
        if (mode >= 16213 && mode < 16214) { /* Performance */
            Obj *e = obj_new(OBJ_OBJECT);
            Obj *p = mph_proto(vm, "\001mph_perf_proto"); e->proto = p ? p : vm->object_proto;
            return v_obj(e);
        }
        if (mode >= 16214 && mode < 16215) { /* PerformanceObserver(cb) */
            Value cb = argc > 0 ? argv[0] : v_undef();
            if (!value_is_callable_value(cb)) { vm_throw_type(vm, "The \"callback\" argument must be of type function"); return v_undef(); }
            Obj *o = obj_new(OBJ_OBJECT);
            Obj *p = mph_proto(vm, "\001mph_obs_proto"); o->proto = p ? p : vm->object_proto;
            obj_define_data(o, "\001ob_cb", cb, 1, 0, 1);
            Obj *types = obj_new(OBJ_ARRAY); if (vm->array_proto) types->proto = vm->array_proto;
            obj_define_data(o, "\001ob_types", v_obj(types), 1, 0, 1);
            Obj *q = obj_new(OBJ_ARRAY); if (vm->array_proto) q->proto = vm->array_proto;
            obj_define_data(o, "\001ob_queue", v_obj(q), 1, 0, 1);
            obj_define_data(o, "\001ob_scheduled", v_bool(0), 1, 0, 1);
            obj_define_data(o, "\001ob_conn", v_bool(1), 1, 0, 1);
            Obj *obs = mph_observers(vm); if (obs) array_push_raw(obs, v_obj(o));
            return v_obj(o);
        }
        if (mode >= 16215 && mode < 16216) { /* PerformanceObserverEntryList */
            Obj *l = mph_make_entry_list(vm, NULL);
            return v_obj(l);
        }
        if (mode >= 16216 && mode < 16217) { /* PerformanceResourceTiming */
            return mph_make_entry_obj(vm, "\001mph_resource_proto", argc > 0 ? "" : "", "resource", 0, 0, v_null());
        }
    }
    if (mode >= 16220 && mode < 16230) { /* performance methods */
        if (mode >= 16220 && mode < 16221) return mph_perf_mark(vm, argc, argv);
        if (mode >= 16221 && mode < 16222) return mph_perf_measure(vm, argc, argv);
        if (mode >= 16222 && mode < 16223) { /* getEntries */
            Obj *a = mph_entries(vm);
            const char *wn = NULL, *wt = NULL; char *ns = NULL, *ts = NULL;
            if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
                Value nv = get_property(vm, argv[0], "name"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else if (nv.t != V_UNDEF) { ns = mph_val_str(vm, nv, ""); wn = ns; }
                Value tv = get_property(vm, argv[0], "entryType"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else if (tv.t != V_UNDEF) { ts = mph_val_str(vm, tv, ""); wt = ts; }
            }
            Value out = mph_filter_entries(vm, a, wn, wt);
            free(ns); free(ts); return out;
        }
        if (mode >= 16223 && mode < 16224) { /* getEntriesByName */
            Obj *a = mph_entries(vm); char *nm = argc > 0 ? mph_val_str(vm, argv[0], "") : xstrdup("");
            char *ty = argc > 1 ? mph_val_str(vm, argv[1], "") : NULL;
            Value out = mph_filter_entries(vm, a, nm, (ty && ty[0]) ? ty : NULL);
            free(nm); free(ty); return out;
        }
        if (mode >= 16224 && mode < 16225) { /* getEntriesByType */
            Obj *a = mph_entries(vm); char *ty = argc > 0 ? mph_val_str(vm, argv[0], "") : xstrdup("");
            Value out = mph_filter_entries(vm, a, NULL, ty); free(ty); return out;
        }
        if (mode >= 16225 && mode < 16226) { /* clearMarks */
            Obj *a = mph_entries(vm);
            char *nm = argc > 0 ? mph_val_str(vm, argv[0], "") : NULL;
            if (a) {
                int w = 0;
                for (int i = 0; i < a->len; i++) {
                    Value e = a->items[i]; int del = 0;
                    if (mph_entry_match_type(vm, e, "mark") && (!nm || mph_entry_match_name(vm, e, nm))) del = 1;
                    if (!del) a->items[w++] = e;
                }
                a->len = w;
            }
            free(nm); return v_undef();
        }
        if (mode >= 16226 && mode < 16227) { /* clearMeasures */
            Obj *a = mph_entries(vm);
            char *nm = argc > 0 ? mph_val_str(vm, argv[0], "") : NULL;
            if (a) {
                int w = 0;
                for (int i = 0; i < a->len; i++) {
                    Value e = a->items[i]; int del = 0;
                    if (mph_entry_match_type(vm, e, "measure") && (!nm || mph_entry_match_name(vm, e, nm))) del = 1;
                    if (!del) a->items[w++] = e;
                }
                a->len = w;
            }
            free(nm); return v_undef();
        }
        if (mode >= 16227 && mode < 16228) return v_num(mph_now(vm)); /* now */
        if (mode >= 16228 && mode < 16229) { /* toJSON */
            Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
            obj_set(o, "timeOrigin", v_num(mph_time_origin(vm)));
            return v_obj(o);
        }
        if (mode >= 16229 && mode < 16230) { /* timeOrigin getter */
            return v_num(mph_time_origin(vm));
        }
    }
    if (mode >= 16230 && mode < 16250) {
        if (mode >= 16230 && mode < 16231) { /* clearResourceTimings */
            Obj *a = mph_entries(vm);
            if (a) { int w = 0; for (int i = 0; i < a->len; i++) if (!mph_entry_match_type(vm, a->items[i], "resource")) a->items[w++] = a->items[i]; a->len = w; }
            return v_undef();
        }
        if (mode >= 16231 && mode < 16232) { /* setResourceTimingBufferSize */
            mph_gset(vm, "\001mph_bufsize", v_num(mph_val_num(vm, argc > 0 ? argv[0] : v_undef(), 0)));
            return v_undef();
        }
        if (mode >= 16232 && mode < 16233) { /* eventLoopUtilization */
            Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
            double el = mph_now(vm);
            obj_set(o, "idle", v_num(0)); obj_set(o, "active", v_num(el)); obj_set(o, "utilization", v_num(1));
            return v_obj(o);
        }
        if (mode >= 16233 && mode < 16234) { /* nodeTiming */
            Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
            obj_set(o, "name", v_str("node"));
            obj_set(o, "entryType", v_str("node"));
            obj_set(o, "startTime", v_num(0));
            obj_set(o, "duration", v_num(mph_now(vm)));
            return v_obj(o);
        }
        if (mode >= 16234 && mode < 16235) { /* markResourceTiming */
            char *nm = argc > 0 ? mph_val_str(vm, argv[0], "undefined") : xstrdup("undefined");
            char *it = argc > 1 ? mph_val_str(vm, argv[1], "other") : xstrdup("other");
            double st = argc > 2 ? mph_val_num(vm, argv[2], 0) : 0;
            double du = argc > 3 ? mph_val_num(vm, argv[3], 0) : 0;
            Value evr = mph_make_entry_obj(vm, "\001mph_resource_proto", nm, "resource", st, du, v_null());
            Obj *e = evr.u.o;
            obj_define_data(e, "\001mph_initiatorType", v_str(it), 1, 0, 1);
            const char *flds[] = {"workerStart","redirectStart","redirectEnd","fetchStart","domainLookupStart","domainLookupEnd","connectStart","connectEnd","secureConnectionStart","requestStart","responseStart","responseEnd","encodedBodySize","decodedBodySize","transferSize","responseStatus",NULL};
            for (int i = 0; flds[i]; i++) {
                int ai = 4 + i;
                double vv = ai < argc ? mph_val_num(vm, argv[ai], 0) : 0;
                char key[64]; snprintf(key, sizeof(key), "\001mph_%s", flds[i]);
                obj_define_data(e, key, v_num(vv), 1, 0, 1);
            }
            if (argc > 20) { char *dt = mph_val_str(vm, argv[20], "http/1.1"); obj_define_data(e, "\001mph_deliveryType", v_str(dt), 1, 0, 1); free(dt); }
            Obj *a = mph_entries(vm); if (a) array_push_raw(a, v_obj(e));
            mph_notify_observers(vm, v_obj(e));
            free(nm); free(it);
            return v_obj(e);
        }
        if (mode >= 16235 && mode < 16236) { /* timerify(fn, options) */
            if (argc < 1 || !value_is_callable_value(argv[0])) { vm_throw_type(vm, "The \"fn\" argument must be of type function"); return v_undef(); }
            Obj *h = obj_new(OBJ_OBJECT);
            obj_set(h, "\001fn", argv[0]);
            char *nm = NULL;
            Value fname = get_property(vm, argv[0], "name");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            if (fname.t == V_STR && fname.u.s && fname.u.s[0]) nm = xstrdup(fname.u.s);
            else if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
                Value nv = get_property(vm, argv[1], "name");
                if (!vm_stopped(vm) && nv.t == V_STR && nv.u.s) nm = xstrdup(nv.u.s);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
            obj_set(h, "\001name", v_str(nm ? nm : ""));
            free(nm);
            Value out = mph_fn(vm, "timerified", 16236, 0, v_obj(h));
            return out;
        }
        if (mode >= 16236 && mode < 16237) { /* timerified wrapper */
            Value dv = modx_fn_data(vm, fn);
            if (dv.t != V_OBJ || !dv.u.o) return v_undef();
            Obj *h = dv.u.o;
            Value target = obj_get(h, "\001fn");
            double start = mph_now(vm);
            Value r = value_is_callable_value(target) ? call_value(vm, target, thisv, argc, argv) : v_undef();
            double dur = mph_now(vm) - start;
            char *nm = mph_val_str(vm, obj_get(h, "\001name"), "undefined");
            Value entry = mph_make_entry_obj(vm, "\001mph_measure_proto", nm, "measure", 0, dur, v_null());
            Obj *a = mph_entries(vm); if (a) array_push_raw(a, entry);
            mph_notify_observers(vm, entry);
            free(nm);
            return r;
        }
        if (mode >= 16237 && mode < 16238) return v_null(); /* onresourcetimingbufferfull */
        if (mode >= 16238 && mode < 16239) { /* Performance.prototype.addEvent... optional */
            if (!strcmp(name, "addEventListener") || !strcmp(name, "removeEventListener")) return v_undef();
            if (!strcmp(name, "dispatchEvent")) return v_bool(1);
        }
    }
    if (mode >= 16240 && mode < 16245) {
        if (mode >= 16240 && mode < 16241) { /* monitorEventLoopDelay */
            Obj *o = obj_new(OBJ_OBJECT);
            Obj *p = mph_proto(vm, "\001mph_delay_proto"); o->proto = p ? p : vm->object_proto;
            obj_set(o, "\001h_count", v_num(0)); obj_set(o, "\001h_sum", v_num(0));
            return v_obj(o);
        }
        if (mode >= 16241 && mode < 16242) { /* createHistogram */
            Obj *o = obj_new(OBJ_OBJECT);
            Obj *p = mph_proto(vm, "\001mph_hist_proto"); o->proto = p ? p : vm->object_proto;
            obj_set(o, "\001h_count", v_num(0)); obj_set(o, "\001h_sum", v_num(0));
            return v_obj(o);
        }
    }
    if (mode >= 16250 && mode < 16260) {
        if (mode >= 16250 && mode < 16251) return v_undef();
        if (mode >= 16251 && mode < 16252) { mph_observer_task(vm, fn); return v_undef(); }
        if (mode >= 16252 && mode < 16253) { /* observer.observe */
            if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
            Obj *o = thisv.u.o;
            Obj *types = NULL; Obj *q = NULL;
            if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
                Value et = get_property(vm, argv[0], "entryTypes");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); et = v_undef(); }
                if (et.t == V_OBJ && et.u.o && et.u.o->type == OBJ_ARRAY) {
                    types = et.u.o;
                }
                Value single = get_property(vm, argv[0], "type");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); single = v_undef(); }
                if (single.t == V_STR) obj_define_data(o, "\001ob_type", single, 1, 0, 1);
                Value buffered = get_property(vm, argv[0], "buffered");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); buffered = v_undef(); }
                if (buffered.t == V_BOOL && buffered.u.b) {
                    if (!types) {
                        Value tv = obj_get(o, "\001ob_types");
                        if (tv.t == V_OBJ && tv.u.o) types = tv.u.o;
                    }
                    Obj *all = mph_entries(vm);
                    Obj *q2 = obj_get(o, "\001ob_queue").t == V_OBJ ? obj_get(o, "\001ob_queue").u.o : NULL;
                    if (all && q2) for (int i = 0; i < all->len; i++) {
                        Value e = all->items[i];
                        if (types && types->len > 0) {
                            int m = 0;
                            for (int j = 0; j < types->len; j++) if (types->items[j].t == V_STR && types->items[j].u.s && mph_entry_match_type(vm, e, types->items[j].u.s)) m = 1;
                            if (!m) continue;
                        } else {
                            char *ty = mph_val_str(vm, single, "");
                            int m = mph_entry_match_type(vm, e, ty); free(ty);
                            if (!m) continue;
                        }
                        array_push_raw(q2, e);
                    }
                }
            }
            if (types) {
                Obj *nt = obj_new(OBJ_ARRAY); if (vm->array_proto) nt->proto = vm->array_proto;
                for (int i = 0; i < types->len; i++) array_push_raw(nt, types->items[i]);
                obj_define_data(o, "\001ob_types", v_obj(nt), 1, 0, 1);
            }
            obj_define_data(o, "\001ob_conn", v_bool(1), 1, 0, 1);
            (void)q;
            return v_undef();
        }
        if (mode >= 16253 && mode < 16254) { /* disconnect */
            if (thisv.t == V_OBJ && thisv.u.o) {
                Obj *o = thisv.u.o;
                Value qv = obj_get(o, "\001ob_queue"); if (qv.t == V_OBJ && qv.u.o) qv.u.o->len = 0;
                Value tv = obj_get(o, "\001ob_types"); if (tv.t == V_OBJ && tv.u.o) tv.u.o->len = 0;
                obj_define_data(o, "\001ob_type", v_undef(), 1, 0, 1);
                obj_define_data(o, "\001ob_conn", v_bool(0), 1, 0, 1);
            }
            return v_undef();
        }
        if (mode >= 16254 && mode < 16255) { /* takeRecords */
            if (thisv.t != V_OBJ || !thisv.u.o) return v_obj(obj_new(OBJ_ARRAY));
            Obj *o = thisv.u.o;
            Obj *out = obj_new(OBJ_ARRAY); if (vm->array_proto) out->proto = vm->array_proto;
            Value qv = obj_get(o, "\001ob_queue");
            if (qv.t == V_OBJ && qv.u.o) for (int i = 0; i < qv.u.o->len; i++) array_push_raw(out, qv.u.o->items[i]);
            if (qv.t == V_OBJ && qv.u.o) qv.u.o->len = 0;
            return v_obj(out);
        }
    }
    if (mode >= 16260 && mode < 16290) { /* entry list methods + histogram */
        if (mode >= 16260 && mode < 16261) { /* list.getEntries */
            if (thisv.t != V_OBJ || !thisv.u.o) return v_obj(obj_new(OBJ_ARRAY));
            Value iv = obj_get(thisv.u.o, "\001mph_items");
            return mph_filter_entries(vm, (iv.t == V_OBJ && iv.u.o) ? iv.u.o : NULL, NULL, NULL);
        }
        if (mode >= 16261 && mode < 16262) { /* list.getEntriesByName */
            if (thisv.t != V_OBJ || !thisv.u.o) return v_obj(obj_new(OBJ_ARRAY));
            Value iv = obj_get(thisv.u.o, "\001mph_items");
            char *nm = argc > 0 ? mph_val_str(vm, argv[0], "") : xstrdup("");
            char *ty = argc > 1 ? mph_val_str(vm, argv[1], "") : NULL;
            Value out = mph_filter_entries(vm, (iv.t == V_OBJ && iv.u.o) ? iv.u.o : NULL, nm, (ty && ty[0]) ? ty : NULL);
            free(nm); free(ty); return out;
        }
        if (mode >= 16262 && mode < 16263) { /* list.getEntriesByType */
            if (thisv.t != V_OBJ || !thisv.u.o) return v_obj(obj_new(OBJ_ARRAY));
            Value iv = obj_get(thisv.u.o, "\001mph_items");
            char *ty = argc > 0 ? mph_val_str(vm, argv[0], "") : xstrdup("");
            Value out = mph_filter_entries(vm, (iv.t == V_OBJ && iv.u.o) ? iv.u.o : NULL, NULL, ty);
            free(ty); return out;
        }
        if (mode >= 16270 && mode < 16280) { /* histogram methods */
            if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
            Obj *o = thisv.u.o;
            if (!strcmp(name, "record") || !strcmp(name, "recordDelta")) {
                double val = argc > 0 ? mph_val_num(vm, argv[0], 0) : 0;
                if (!strcmp(name, "recordDelta")) { double last = obj_get(o, "\001h_last").t == V_NUM ? obj_get(o, "\001h_last").u.n : mph_now(vm); double cur = mph_now(vm); val = cur - last; obj_set(o, "\001h_last", v_num(cur)); }
                return mph_hist_record(vm, thisv, val);
            }
            if (!strcmp(name, "add")) {
                if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
                    Value hv = obj_get(argv[0].u.o, "\001h_hist");
                    if (hv.t == V_OBJ && hv.u.o) {
                        Value cntv = obj_get(hv.u.o, "\001h_count");
                        if (cntv.t == V_NUM) for (int i = 0; i < (int)cntv.u.n && i < 64; i++) mph_hist_record(vm, thisv, i);
                    }
                }
                return v_undef();
            }
            if (!strcmp(name, "reset")) {
                obj_set(o, "\001h_count", v_num(0)); obj_set(o, "\001h_sum", v_num(0));
                obj_set(o, "\001h_sumsq", v_num(0)); obj_set(o, "\001h_min", v_num(9223372036854775807.0)); obj_set(o, "\001h_max", v_num(0));
                return v_undef();
            }
            if (!strcmp(name, "enable") || !strcmp(name, "disable")) return v_undef();
            if (!strcmp(name, "toJSON")) {
                Obj *j = obj_new(OBJ_OBJECT); if (vm->object_proto) j->proto = vm->object_proto;
                obj_set(j, "count", obj_get(o, "\001h_count"));
                return v_obj(j);
            }
            if (!strcmp(name, "percentiles") || !strcmp(name, "percentilesBigInt")) return v_obj(obj_new(OBJ_ARRAY));
            return v_undef();
        }
        if (mode >= 16280 && mode < 16290) { /* histogram getters */
            if (thisv.t != V_OBJ || !thisv.u.o) return v_num(0);
            Obj *o = thisv.u.o;
            double cnt = obj_get(o, "\001h_count").t == V_NUM ? obj_get(o, "\001h_count").u.n : 0;
            double sum = obj_get(o, "\001h_sum").t == V_NUM ? obj_get(o, "\001h_sum").u.n : 0;
            double mn = obj_get(o, "\001h_min").t == V_NUM ? obj_get(o, "\001h_min").u.n : 0;
            double mx = obj_get(o, "\001h_max").t == V_NUM ? obj_get(o, "\001h_max").u.n : 0;
            double sq = obj_get(o, "\001h_sumsq").t == V_NUM ? obj_get(o, "\001h_sumsq").u.n : 0;
            const char *hn = !strncmp(name, "get ", 4) ? name + 4 : name;
            if (!strcmp(hn, "count")) return v_num(cnt);
            if (!strcmp(hn, "min")) return v_num(cnt > 0 ? mn : 0);
            if (!strcmp(hn, "max")) return v_num(mx);
            if (!strcmp(hn, "mean")) return v_num(cnt > 0 ? sum / cnt : 0);
            if (!strcmp(hn, "stddev")) { if (cnt <= 0) return v_num(0); double mean = sum / cnt; double var = sq / cnt - mean * mean; return v_num(var > 0 ? sqrt(var) : 0); }
            if (!strcmp(hn, "percentile")) { double p = argc > 0 ? mph_val_num(vm, argv[0], 50) : 50; return v_num(mx * p / 100.0); }
            if (!strcmp(hn, "exceeds")) { double x = argc > 0 ? mph_val_num(vm, argv[0], 0) : 0; return v_num(mx > x ? cnt : 0); }
            return v_num(0);
        }
    }
    return v_undef();
}
static void mph_def_method(VM *vm, Obj *o, const char *name, double mode, int len, Value data) {
    obj_set(o, name, mph_fn(vm, name, mode, len, data));
    Prop *p = obj_find_prop(o, name); if (p) { p->enumerable = 0; p->writable = 1; p->configurable = 1; }
}
static void mph_def_getter(VM *vm, Obj *o, const char *prop, const char *fname, double mode) {
    char gname[64]; snprintf(gname, sizeof(gname), "get %s", fname);
    Value g = mph_fn(vm, gname, mode, 0, v_undef());
    obj_define_accessor(o, prop, g, v_undef());
    Prop *p = obj_find_prop(o, prop); if (p) { p->enumerable = 0; p->configurable = 1; }
}
static Obj *mph_make_module(VM *vm) {
    Obj *g = mph_global_obj(vm);
    Obj *etp = NULL;
    Value et = env_get(vm->global, "EventTarget");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); et = v_undef(); }
    if (et.t == V_OBJ && et.u.o) {
        Value etpv = obj_get(et.u.o, "prototype");
        if (etpv.t == V_OBJ && etpv.u.o) etp = etpv.u.o;
    }
    /* capture process time base/origin once */
    {
        struct timespec tro; clock_gettime(CLOCK_REALTIME, &tro);
        mph_gset(vm, "\001mph_base", v_num(mph_clock_ms()));
        mph_gset(vm, "\001mph_epoch", v_num((double)tro.tv_sec * 1000.0 + (double)tro.tv_nsec / 1000000.0));
    }
    
    Value perf_ctor = mph_fn(vm, "Performance", 16213, 0, v_undef());
    
    Value entry_ctor = mph_fn(vm, "PerformanceEntry", 16210, 0, v_undef());
    Value mark_ctor = mph_fn(vm, "PerformanceMark", 16211, 1, v_undef());
    Value meas_ctor = mph_fn(vm, "PerformanceMeasure", 16212, 0, v_undef());
    Value res_ctor = mph_fn(vm, "PerformanceResourceTiming", 16216, 0, v_undef());
    Value list_ctor = mph_fn(vm, "PerformanceObserverEntryList", 16215, 0, v_undef());
    Value obs_ctor = mph_fn(vm, "PerformanceObserver", 16214, 1, v_undef());
    /* PerformanceEntry.prototype */
    Obj *ep = obj_new(OBJ_OBJECT); ep->proto = vm->object_proto;
    obj_set(ep, "constructor", entry_ctor);
    mph_gset(vm, "\001mph_entry_proto", v_obj(ep));
    mph_def_getter(vm, ep, "name", "name", 16200);
    mph_def_getter(vm, ep, "entryType", "entryType", 16200);
    mph_def_getter(vm, ep, "startTime", "startTime", 16200);
    mph_def_getter(vm, ep, "duration", "duration", 16200);
    mph_def_method(vm, ep, "toJSON", 16202, 0, v_undef());
    /* PerformanceMark / Measure */
    Obj *mp = obj_new(OBJ_OBJECT); mp->proto = ep;
    obj_set(mp, "constructor", mark_ctor);
    mph_gset(vm, "\001mph_mark_proto", v_obj(mp));
    mph_def_getter(vm, mp, "detail", "detail", 16200);
    mph_def_method(vm, mp, "toJSON", 16202, 0, v_undef());
    Obj *msp = obj_new(OBJ_OBJECT); msp->proto = ep;
    obj_set(msp, "constructor", meas_ctor);
    mph_gset(vm, "\001mph_measure_proto", v_obj(msp));
    mph_def_getter(vm, msp, "detail", "detail", 16200);
    mph_def_method(vm, msp, "toJSON", 16202, 0, v_undef());
    /* PerformanceResourceTiming.prototype */
    Obj *rp = obj_new(OBJ_OBJECT); rp->proto = ep;
    obj_set(rp, "constructor", res_ctor);
    mph_gset(vm, "\001mph_resource_proto", v_obj(rp));
    const char *rprops[] = {"name","startTime","duration","initiatorType","workerStart","redirectStart","redirectEnd","fetchStart","domainLookupStart","domainLookupEnd","connectStart","connectEnd","secureConnectionStart","nextHopProtocol","requestStart","responseStart","responseEnd","encodedBodySize","decodedBodySize","transferSize","deliveryType","responseStatus",NULL};
    for (int i = 0; rprops[i]; i++) mph_def_getter(vm, rp, rprops[i], rprops[i], 16200);
    mph_def_method(vm, rp, "toJSON", 16203, 0, v_undef());
    /* PerformanceObserverEntryList.prototype */
    Obj *lp = obj_new(OBJ_OBJECT); lp->proto = vm->object_proto;
    obj_set(lp, "constructor", list_ctor);
    mph_gset(vm, "\001mph_list_proto", v_obj(lp));
    mph_def_method(vm, lp, "getEntries", 16260, 0, v_undef());
    mph_def_method(vm, lp, "getEntriesByType", 16262, 1, v_undef());
    mph_def_method(vm, lp, "getEntriesByName", 16261, 1, v_undef());
    /* PerformanceObserver.prototype */
    Obj *op = obj_new(OBJ_OBJECT); op->proto = vm->object_proto;
    obj_set(op, "constructor", obs_ctor);
    mph_gset(vm, "\001mph_obs_proto", v_obj(op));
    mph_def_method(vm, op, "observe", 16252, 1, v_undef());
    mph_def_method(vm, op, "disconnect", 16253, 0, v_undef());
    mph_def_method(vm, op, "takeRecords", 16254, 0, v_undef());
    /* Performance.prototype */
    Obj *pp = obj_new(OBJ_OBJECT); pp->proto = etp ? etp : vm->object_proto;
    obj_set(pp, "constructor", perf_ctor);
    mph_gset(vm, "\001mph_perf_proto", v_obj(pp));
    mph_def_method(vm, pp, "clearMarks", 16225, 0, v_undef());
    mph_def_method(vm, pp, "clearMeasures", 16226, 0, v_undef());
    mph_def_method(vm, pp, "clearResourceTimings", 16230, 0, v_undef());
    mph_def_method(vm, pp, "getEntries", 16222, 0, v_undef());
    mph_def_method(vm, pp, "getEntriesByName", 16223, 1, v_undef());
    mph_def_method(vm, pp, "getEntriesByType", 16224, 1, v_undef());
    mph_def_method(vm, pp, "mark", 16220, 1, v_undef());
    mph_def_method(vm, pp, "measure", 16221, 1, v_undef());
    mph_def_method(vm, pp, "now", 16227, 0, v_undef());
    mph_def_method(vm, pp, "setResourceTimingBufferSize", 16231, 1, v_undef());
    mph_def_getter(vm, pp, "timeOrigin", "timeOrigin", 16229);
    mph_def_method(vm, pp, "toJSON", 16228, 0, v_undef());
    mph_def_method(vm, pp, "eventLoopUtilization", 16232, 2, v_undef());
    mph_def_getter(vm, pp, "nodeTiming", "nodeTiming", 16233);
    mph_def_method(vm, pp, "markResourceTiming", 16234, 7, v_undef());
    mph_def_method(vm, pp, "timerify", 16235, 1, v_undef());
    mph_def_getter(vm, pp, "onresourcetimingbufferfull", "onresourcetimingbufferfull", 16237);
    /* constructors link prototypes */
    obj_set(perf_ctor.u.o, "prototype", v_obj(pp));
    obj_set(entry_ctor.u.o, "prototype", v_obj(ep));
    obj_set(mark_ctor.u.o, "prototype", v_obj(mp));
    obj_set(meas_ctor.u.o, "prototype", v_obj(msp));
    obj_set(res_ctor.u.o, "prototype", v_obj(rp));
    obj_set(list_ctor.u.o, "prototype", v_obj(lp));
    obj_set(obs_ctor.u.o, "prototype", v_obj(op));
    
    /* supportedEntryTypes */
    {
        Obj *st = obj_new(OBJ_ARRAY); if (vm->array_proto) st->proto = vm->array_proto;
        const char *sts[] = {"dns","function","gc","http","http2","mark","measure","net","resource",NULL};
        for (int i = 0; sts[i]; i++) array_push_raw(st, v_str(sts[i]));
        obj_define_data(obs_ctor.u.o, "supportedEntryTypes", v_obj(st), 0, 1, 1);
    }
    
    /* global performance object: reuse existing, upgrade prototype and methods */
    Value pv = env_get(vm->global, "performance");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pv = v_undef(); }
    Obj *perf = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
    if (!perf) {
        perf = obj_new(OBJ_OBJECT);
        env_define(vm->global, "performance", v_obj(perf));
        pv = v_obj(perf);
    }
    
    perf->proto = pp;
    const char *pm[] = {"now","getEntries","getEntriesByType","getEntriesByName","mark","measure","clearMarks","clearMeasures","clearResourceTimings","setResourceTimingBufferSize","toJSON",NULL};
    double pmodes[] = {16227,16222,16224,16223,16220,16221,16225,16226,16230,16231,16228};
    for (int i = 0; pm[i]; i++) mph_def_method(vm, perf, pm[i], pmodes[i], (i==2||i==3||i==9)?1:0, v_undef());
    {
        struct timespec tro; clock_gettime(CLOCK_REALTIME, &tro);
        double to = (double)tro.tv_sec * 1000.0 + (double)tro.tv_nsec / 1000000.0;
        Obj *gp = perf;
        for (Prop *pr = gp->props; pr; pr = pr->next) if (!strcmp(pr->key, "timeOrigin")) { pr->val = v_num(to); break; }
    }
    if (perf->type == OBJ_OBJECT) {
        /* memory object remains from web performance */
    }
    
    /* histogram & event loop delay objects */
    Obj *hbp = obj_new(OBJ_OBJECT); hbp->proto = vm->object_proto;
    Value hbc = mph_fn(vm, "Histogram", 16213, 0, v_undef());
    obj_set(hbp, "constructor", hbc);
    const char *hg[] = {"count","countBigInt","min","minBigInt","max","maxBigInt","mean","exceeds","exceedsBigInt","stddev","percentile","percentileBigInt","percentiles","percentilesBigInt",NULL};
    for (int i = 0; hg[i]; i++) {
        char gn[64]; snprintf(gn, sizeof(gn), "get %s", hg[i]);
        Value gv = mph_fn(vm, gn, 16280, (!strcmp(hg[i],"percentile")||!strcmp(hg[i],"exceeds"))?1:0, v_undef());
        obj_define_accessor(hbp, hg[i], gv, v_undef());
        Prop *pr = obj_find_prop(hbp, hg[i]); if (pr) { pr->enumerable = 0; pr->configurable = 1; }
    }
    mph_def_method(vm, hbp, "reset", 16270, 0, v_undef());
    mph_def_method(vm, hbp, "toJSON", 16270, 0, v_undef());
    Obj *hp = obj_new(OBJ_OBJECT); hp->proto = hbp;
    Value hc = mph_fn(vm, "RecordableHistogram", 16213, 0, v_undef());
    obj_set(hp, "constructor", hc);
    mph_def_method(vm, hp, "record", 16270, 1, v_undef());
    mph_def_method(vm, hp, "recordDelta", 16270, 0, v_undef());
    mph_def_method(vm, hp, "add", 16270, 1, v_undef());
    obj_set(hc.u.o, "prototype", v_obj(hp));
    mph_gset(vm, "\001mph_hist_proto", v_obj(hp));
    Obj *dp = obj_new(OBJ_OBJECT); dp->proto = hbp;
    Value dc = mph_fn(vm, "IntervalHistogram", 16213, 0, v_undef());
    obj_set(dp, "constructor", dc);
    mph_def_method(vm, dp, "enable", 16271, 0, v_undef());
    mph_def_method(vm, dp, "disable", 16271, 0, v_undef());
    obj_set(dc.u.o, "prototype", v_obj(dp));
    mph_gset(vm, "\001mph_delay_proto", v_obj(dp));
    
    /* module exports in Node v22 order */
    Obj *m = obj_new(OBJ_OBJECT); if (vm->object_proto) m->proto = vm->object_proto;
    env_define(vm->global, "Performance", perf_ctor);
    if (vm->global_object) obj_define_data(vm->global_object, "Performance", perf_ctor, 1, 0, 1);
    obj_set(m, "Performance", perf_ctor);
    obj_set(m, "PerformanceEntry", entry_ctor);
    obj_set(m, "PerformanceMark", mark_ctor);
    obj_set(m, "PerformanceMeasure", meas_ctor);
    obj_set(m, "PerformanceObserver", obs_ctor);
    obj_set(m, "PerformanceObserverEntryList", list_ctor);
    obj_set(m, "PerformanceResourceTiming", res_ctor);
    Value mdel = mph_fn(vm, "monitorEventLoopDelay", 16240, 0, v_undef());
    obj_set(m, "monitorEventLoopDelay", mdel);
    Value hcrt = mph_fn(vm, "createHistogram", 16241, 0, v_undef());
    obj_set(m, "createHistogram", hcrt);
    obj_set(m, "performance", v_obj(perf));
    Obj *consts = obj_new(OBJ_OBJECT); if (vm->object_proto) consts->proto = vm->object_proto;
    const char *ck[] = {"NODE_PERFORMANCE_GC_MAJOR","NODE_PERFORMANCE_GC_MINOR","NODE_PERFORMANCE_GC_INCREMENTAL","NODE_PERFORMANCE_GC_WEAKCB","NODE_PERFORMANCE_GC_FLAGS_NO","NODE_PERFORMANCE_GC_FLAGS_CONSTRUCT_RETAINED","NODE_PERFORMANCE_GC_FLAGS_FORCED","NODE_PERFORMANCE_GC_FLAGS_SYNCHRONOUS_PHANTOM_PROCESSING","NODE_PERFORMANCE_GC_FLAGS_ALL_AVAILABLE_GARBAGE","NODE_PERFORMANCE_GC_FLAGS_ALL_EXTERNAL_MEMORY","NODE_PERFORMANCE_GC_FLAGS_SCHEDULE_IDLE",NULL};
    double cv[] = {4,1,8,16,0,2,4,8,16,32,64};
    for (int i = 0; ck[i]; i++) obj_set(consts, ck[i], v_num(cv[i]));
    obj_set(m, "constants", v_obj(consts));
    
    /* extra native mode handlers for histogram creation/delay mixed with perf methods */
    return m;
}
