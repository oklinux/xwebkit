/* c-JSC Node compatibility extra builtins: timers, readline, punycode,
 * diagnostics_channel, perf_hooks. Pure C99/libc, no external deps. */
static Value modn_events_method(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name);
static void modn_bputs(Buf *b, const char *s);

static Value modx_holder(VM *vm, double mode, Value data) {
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "\001mode", v_num(mode));
    if (data.t != V_UNDEF) obj_set(h, "\001data", data);
    (void)vm;
    return v_obj(h);
}
static Value modx_fn(VM *vm, const char *name, double mode, Value data) {
    Obj *fn = obj_new(OBJ_NATIVE);
    fn->native_id = B_NODE_BUILTIN;
    fn->name = xstrdup(name);
    fn->proto = vm->function_proto;
    fn->helper_items = modx_holder(vm, mode, data);
    return v_obj(fn);
}
static Value modx_fn_data(VM *vm, Obj *fn) {
    if (!fn || fn->helper_items.t != V_OBJ || !fn->helper_items.u.o) return v_undef();
    return get_property(vm, fn->helper_items, "\001data");
}
static Value modx_make_error(VM *vm, const char *name, const char *msg, const char *code) {
    Value ctor = env_get(vm->global, name);
    if (ctor.t != V_OBJ && ctor.t != V_UNDEF) ctor = v_undef();
    if (ctor.t == V_UNDEF) ctor = env_get(vm->global, "Error");
    Value av = v_str(msg ? msg : "");
    Value e = v_undef();
    if (value_is_callable_value(ctor)) {
        e = call_value(vm, ctor, v_undef(), 1, &av);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); e = v_undef(); }
    }
    if (e.t != V_OBJ || !e.u.o) { e = v_obj(obj_new(OBJ_ERROR)); obj_set(e.u.o, "message", v_str(msg ? msg : "")); }
    obj_set(e.u.o, "name", v_str(name));
    if (code) obj_set(e.u.o, "code", v_str(code));
    return e;
}
static void modx_task_clear(VM *vm, int id) {
    if (id <= 0) return;
    if (vm->cleared_count < 1024) vm->cleared_ids[vm->cleared_count++] = id;
    int w = 0;
    for (int i = 0; i < vm->task_count; i++) {
        if (vm->tasks[i].id == id) { free(vm->tasks[i].argv); continue; }
        vm->tasks[w++] = vm->tasks[i];
    }
    vm->task_count = w;
}
static Value modx_timeout_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001timeout_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    obj_set(p, "\001mode", v_num(9810));
    const char *m[] = {"ref","unref","hasRef","refresh","close",NULL};
    for (int i = 0; m[i]; i++) obj_set(p, m[i], modx_fn(vm, m[i], 9810, v_undef()));
    env_define(vm->global, "\001timeout_proto", v_obj(p));
    return v_obj(p);
}
static Value modx_make_timeout(VM *vm, int id, int repeat, Value cb, double delay, int ec, Value *ev) {
    Obj *t = obj_new(OBJ_OBJECT);
    t->proto = modx_timeout_proto(vm).u.o;
    obj_set(t, "\001id", v_num(id));
    obj_set(t, "\001repeat", v_bool(repeat));
    obj_set(t, "\001ref", v_bool(1));
    obj_set(t, "\001destroyed", v_bool(0));
    obj_set(t, "\001delay", v_num(delay));
    obj_set(t, "\001fn", cb);
    Obj *args = obj_new(OBJ_ARRAY);
    for (int i = 0; i < ec; i++) array_push_raw(args, ev[i]);
    obj_set(t, "\001args", v_obj(args));
    return v_obj(t);
}
static int modx_ival(VM *vm, Value v) {
    if (v.t == V_OBJ && v.u.o) {
        Value iv = get_property(vm, v, "\001id");
        if (!vm_stopped(vm) && iv.t == V_NUM) return (int)iv.u.n;
        return 0;
    }
    if (v.t == V_NUM) return (int)v.u.n;
    if (v.t == V_STR) return atoi(v.u.s ? v.u.s : "0");
    return 0;
}
static Value modx_timer_set(VM *vm, int argc, Value *argv, int repeat, int immediate) {
    if (argc < 1 || !value_is_callable_value(argv[0])) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"callback\" argument must be of type function");
        return v_undef();
    }
    double delay = 0;
    int tid = 0;
    if (immediate) {
        int n = argc + 1;
        Value *tmp = (Value *)xmalloc(sizeof(Value) * (size_t)(n > 0 ? n : 1));
        tmp[0] = argv[0]; tmp[1] = v_num(0);
        for (int i = 1; i < argc; i++) tmp[i + 1] = argv[i];
        tid = (int)timer_schedule(vm, n, tmp, 0).u.n;
        free(tmp);
        return modx_make_timeout(vm, tid, 0, argv[0], 0, argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
    }
    if (argc > 1 && argv[1].t == V_NUM) delay = argv[1].u.n;
    else if (argc > 1 && argv[1].t != V_UNDEF) delay = value_to_number(argv[1]);
    if (vm_stopped(vm)) return v_undef();
    if (delay < 0 || isnan(delay)) delay = 0;
    tid = (int)timer_schedule(vm, argc, argv, repeat).u.n;
    return modx_make_timeout(vm, tid, repeat, argv[0], delay, argc > 2 ? argc - 2 : 0, argc > 2 ? argv + 2 : NULL);
}
static Value modx_timer_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn;
    if (mode >= 9800 && mode < 9802) {
        int repeat = mode > 9800.5;
        return modx_timer_set(vm, argc, argv, repeat, 0);
    }
    if (mode >= 9802 && mode < 9803) return modx_timer_set(vm, argc, argv, 0, 1);
    if (mode >= 9803 && mode < 9804) {
        int id = argc > 0 ? modx_ival(vm, argv[0]) : 0;
        modx_task_clear(vm, id);
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) { obj_set(argv[0].u.o, "\001destroyed", v_bool(1)); obj_set(argv[0].u.o, "_destroyed", v_bool(1)); }
        return v_undef();
    }
    if (mode >= 9810 && mode < 9811) {
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        Obj *t = thisv.u.o;
        if (!strcmp(name, "ref")) { obj_set(t, "\001ref", v_bool(1)); return thisv; }
        if (!strcmp(name, "unref")) { obj_set(t, "\001ref", v_bool(0)); return thisv; }
        if (!strcmp(name, "hasRef")) { Value rv = get_property(vm, thisv, "\001ref"); return v_bool(rv.t != V_BOOL || rv.u.b); }
        if (!strcmp(name, "close")) { modx_task_clear(vm, modx_ival(vm, thisv)); obj_set(t, "\001destroyed", v_bool(1)); return v_undef(); }
        if (!strcmp(name, "refresh")) {
            Value dv = get_property(vm, thisv, "\001destroyed");
            if (dv.t == V_BOOL && dv.u.b) return thisv;
            modx_task_clear(vm, modx_ival(vm, thisv));
            Value fv = get_property(vm, thisv, "\001fn");
            Value delay = get_property(vm, thisv, "\001delay");
            Value av = get_property(vm, thisv, "\001args");
            Value rep = get_property(vm, thisv, "\001repeat");
            int ec = (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) ? av.u.o->len : 0;
            Value *tmp = (Value *)xmalloc(sizeof(Value) * (size_t)(ec + 2));
            tmp[0] = fv; tmp[1] = delay.t == V_NUM ? delay : v_num(0);
            for (int i = 0; i < ec; i++) tmp[i + 2] = av.u.o->items[i];
            int nid = (int)timer_schedule(vm, ec + 2, tmp, rep.t == V_BOOL && rep.u.b).u.n;
            free(tmp);
            obj_set(t, "\001id", v_num(nid));
            obj_set(t, "_destroyed", v_bool(0));
            obj_set(t, "\001destroyed", v_bool(0));
            return thisv;
        }
    }
    return v_undef();
}
/* ---------- timers/promises ---------- */
static void modx_resolve_obj(VM *vm, Value pv, Value val) {
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) promise_resolve_value(vm, pv.u.o, val);
}
static Value modx_task_promise(VM *vm, int mode, Value pv, Value val) {
    if (mode == 9820) { modx_resolve_obj(vm, pv, val); return v_undef(); }
    if (mode == 9822) {
        Value itv = val;
        Obj *it = itv.t == V_OBJ ? itv.u.o : NULL;
        int closed = 0;
        if (it) { Value cv = get_property(vm, itv, "\001closed"); closed = cv.t == V_BOOL && cv.u.b; }
        Value res = v_obj(obj_new(OBJ_OBJECT));
        if (closed || !it) { obj_set(res.u.o, "value", v_undef()); obj_set(res.u.o, "done", v_bool(1)); }
        else {
            Value iv = get_property(vm, itv, "\001value");
            Value av = get_property(vm, itv, "\001signal");
            int aborted = 0;
            if (av.t == V_OBJ && av.u.o) { Value ab = get_property(vm, av, "aborted"); aborted = ab.t == V_BOOL && ab.u.b; }
            if (aborted) {
                Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
                if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) promise_settle(vm, pv.u.o, 2, err);
                return v_undef();
            }
            obj_set(res.u.o, "value", iv.t == V_UNDEF ? v_undef() : iv);
            obj_set(res.u.o, "done", v_bool(0));
        }
        modx_resolve_obj(vm, pv, res);
        return v_undef();
    }
    return v_undef();
}
static Value modx_make_interval_iter(VM *vm, Value val, Value signal) {
    Obj *it = obj_new(OBJ_OBJECT);
    Obj *proto = obj_new(OBJ_OBJECT);
    proto->proto = vm->object_proto;
    obj_set(proto, "next", modx_fn(vm, "next", 9822, v_obj(it)));
    obj_set(proto, "return", modx_fn(vm, "return", 9823, v_obj(it)));
    obj_set(proto, "throw", modx_fn(vm, "throw", 9824, v_obj(it)));
    obj_set(proto, "Symbol.\037asyncIterator", modx_fn(vm, "[Symbol.asyncIterator]", 9825, v_obj(it)));
    it->proto = proto;
    obj_set(it, "\001value", val);
    obj_set(it, "\001signal", signal);
    obj_set(it, "\001closed", v_bool(0));
    return v_obj(it);
}
static Value modx_timers_promise_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv;
    if (mode >= 9820 && mode < 9822) {
        Value dv = modx_fn_data(vm, fn);
        if (dv.t == V_OBJ && dv.u.o) {
            Value pv = get_property(vm, dv, "p");
            Value vv = mode < 9821 ? get_property(vm, dv, "v") : get_property(vm, dv, "it");
            return modx_task_promise(vm, 9820, pv, vv);
        }
        return v_undef();
    }
    if (mode >= 9822 && mode < 9823) {
        Value dv = modx_fn_data(vm, fn);
        if (dv.t == V_OBJ && dv.u.o) {
            Value pv = get_property(vm, dv, "p");
            if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) {
                Value it = get_property(vm, dv, "it");
                return modx_task_promise(vm, 9822, pv, it);
            }
        }
    }
    if (mode >= 9830 && mode < 9834) {
        double delay = 1; Value val = v_undef(); Value opts = v_undef();
        if (mode >= 9831 && mode < 9832) {
            /* setImmediate(value, options) */
            if (argc > 0) val = argv[0];
            if (argc > 1) opts = argv[1];
        } else {
            if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) {
                if (argv[0].t == V_NUM) delay = argv[0].u.n; else delay = value_to_number(argv[0]);
                if (vm_stopped(vm)) return v_undef();
                if (isnan(delay) || delay < 0) delay = 0;
            }
            if (argc > 1) val = argv[1];
            if (argc > 2) opts = argv[2];
        }
        Value signal = v_undef();
        if (opts.t == V_OBJ && opts.u.o) signal = get_property(vm, opts, "signal");
        if (signal.t == V_OBJ && signal.u.o) {
            Value ab = get_property(vm, signal, "aborted");
            if (ab.t == V_BOOL && ab.u.b) {
                Obj *p = promise_new(vm);
                Value err = modx_make_error(vm, "AbortError", "The operation was aborted", "ABORT_ERR");
                promise_settle(vm, p, 2, err);
                return v_obj(p);
            }
        }
        if (name && !strcmp(name, "setInterval")) return modx_make_interval_iter(vm, val, signal);
        Obj *p = promise_new(vm);
        Obj *d = obj_new(OBJ_OBJECT);
        obj_set(d, "mode", v_num(9820)); obj_set(d, "p", v_obj(p)); obj_set(d, "v", val);
        Value task = modx_fn(vm, "timerPromiseTick", 9820, v_obj(d));
        task_push_fn(vm, task, 0, NULL);
        return v_obj(p);
    }
    if (mode >= 9822 && mode < 9824) {
        Value itv = modx_fn_data(vm, fn);
        Obj *p = promise_new(vm);
        if (mode >= 9823 && mode < 9824) {
            if (itv.t == V_OBJ && itv.u.o) obj_set(itv.u.o, "\001closed", v_bool(1));
            Value r = v_obj(obj_new(OBJ_OBJECT));
            obj_set(r.u.o, "value", v_undef()); obj_set(r.u.o, "done", v_bool(1));
            promise_resolve_value(vm, p, r);
            return v_obj(p);
        }
        Value out = v_undef();
        if (itv.t == V_OBJ && itv.u.o) {
            Value cv = get_property(vm, itv, "\001closed");
            if (cv.t == V_BOOL && cv.u.b) {
                Value r = v_obj(obj_new(OBJ_OBJECT)); obj_set(r.u.o, "value", v_undef()); obj_set(r.u.o, "done", v_bool(1));
                promise_resolve_value(vm, p, r); return v_obj(p);
            }
        }
        Obj *d = obj_new(OBJ_OBJECT);
        obj_set(d, "mode", v_num(9822)); obj_set(d, "p", v_obj(p)); obj_set(d, "it", itv);
        Value task = modx_fn(vm, "intervalTick", 9822, v_obj(d));
        task_push_fn(vm, task, 0, NULL);
        return v_obj(p);
    }
    if (mode >= 9824 && mode < 9825) {
        Obj *p = promise_new(vm);
        Value err = modx_make_error(vm, "Error", "iterator throw", NULL);
        promise_settle(vm, p, 2, err);
        return v_obj(p);
    }
    if (mode >= 9825 && mode < 9826) return modx_fn_data(vm, fn);
    return v_undef();
}
static Obj *modn_make_timers_promises(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    modn_def(m, "setTimeout", 9830);
    modn_def(m, "setImmediate", 9831);
    modn_def(m, "setInterval", 9832);
    modn_def(m, "scheduler", 0);
    Value sv = get_property(vm, v_obj(m), "scheduler");
    if (sv.t == V_OBJ && sv.u.o) {
        modn_def(sv.u.o, "wait", 9830);
        modn_def(sv.u.o, "yield", 9831);
    }
    return m;
}
static Obj *modn_make_timers(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    modn_def(m, "setTimeout", 9800);
    modn_def(m, "setInterval", 9801);
    modn_def(m, "setImmediate", 9802);
    modn_def(m, "clearTimeout", 9803);
    modn_def(m, "clearInterval", 9803);
    modn_def(m, "clearImmediate", 9803);
    Obj *tp = modn_make_timers_promises(vm);
    obj_set(m, "promises", v_obj(tp));
    Value uv = mod_node_builtin_exports(vm, "util");
    (void)uv;
    return m;
}
/* ---------- readline ---------- */
static char *modx_value_text(VM *vm, Value v) {
    if (v.t == V_STR) return xstrdup(v.u.s ? v.u.s : "");
    if (v.t == V_OBJ && v.u.o) {
        Value ts = get_property(vm, v, "toString");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (value_is_callable_value(ts)) {
            Value out = call_value(vm, ts, v, 0, NULL);
            if (!vm_stopped(vm) && out.t == V_STR) return xstrdup(out.u.s ? out.u.s : "");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
    if (v.t == V_UNDEF) return xstrdup("undefined");
    if (v.t == V_NULL) return xstrdup("null");
    if (v.t == V_BOOL) return xstrdup(v.u.b ? "true" : "false");
    if (v.t == V_NUM) { char b[64]; snprintf(b, sizeof(b), "%.15g", v.u.n); return xstrdup(b); }
    return xstrdup("");
}
static Value modx_str_val(VM *vm, Value v) {
    if (v.t == V_STR) return v;
    char *s = modx_value_text(vm, v);
    Value out = v_str_take(s);
    return out;
}
static void modx_call_cb(VM *vm, Value fn, int argc, Value *argv) {
    (void)vm; (void)fn; (void)argc; (void)argv;
}
static void modx_write_stream(VM *vm, Value stream, const char *text) {
    if (stream.t != V_OBJ || !stream.u.o || !text) return;
    Value w = get_property(vm, stream, "write");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (value_is_callable_value(w)) {
        Value a = v_str(text);
        call_value(vm, w, stream, 1, &a);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
}
static void modx_stream_listen(VM *vm, Value stream, const char *ev, Value fn, int add) {
    if (stream.t != V_OBJ || !stream.u.o) return;
    Value m = get_property(vm, stream, add ? "on" : "removeListener");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (value_is_callable_value(m)) {
        Value a[2]; a[0] = v_str(ev); a[1] = fn;
        call_value(vm, m, stream, 2, a);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
}
static void modx_rl_finish_waiters(VM *vm, Obj *rl) {
    Value wv = get_property(vm, v_obj(rl), "\001waiters");
    if (wv.t == V_OBJ && wv.u.o && wv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < wv.u.o->len; i++) {
            Value pv = wv.u.o->items[i];
            if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) {
                Value r = v_obj(obj_new(OBJ_OBJECT));
                obj_set(r.u.o, "value", v_undef()); obj_set(r.u.o, "done", v_bool(1));
                promise_resolve_value(vm, pv.u.o, r);
            }
        }
        obj_set(rl, "\001waiters", v_obj(obj_new(OBJ_ARRAY)));
    }
}
static void modx_rl_emit_line(VM *vm, Obj *rl, const char *line) {
    /* pending question consumes the next line */
    Value qcb = get_property(vm, v_obj(rl), "\001qcb");
    Value qres = get_property(vm, v_obj(rl), "\001qres");
    if (value_is_callable_value(qcb)) {
        obj_set(rl, "\001qcb", v_undef()); obj_set(rl, "\001qres", v_undef());
        Value a = v_str(line);
        call_value(vm, qcb, v_obj(rl), 1, &a);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return;
    }
    if (qres.t == V_OBJ && qres.u.o && qres.u.o->type == OBJ_PROMISE) {
        obj_set(rl, "\001qres", v_undef());
        promise_resolve_value(vm, qres.u.o, v_str(line));
        return;
    }
    /* async iterator queue / waiters */
    Value waiters = get_property(vm, v_obj(rl), "\001waiters");
    int delivered = 0;
    if (waiters.t == V_OBJ && waiters.u.o && waiters.u.o->type == OBJ_ARRAY && waiters.u.o->len > 0) {
        Value pv = waiters.u.o->items[0];
        for (int i = 1; i < waiters.u.o->len; i++) waiters.u.o->items[i - 1] = waiters.u.o->items[i];
        waiters.u.o->len--;
        if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) {
            Value r = v_obj(obj_new(OBJ_OBJECT));
            obj_set(r.u.o, "value", v_str(line)); obj_set(r.u.o, "done", v_bool(0));
            promise_resolve_value(vm, pv.u.o, r);
            delivered = 1;
        }
    }
    if (!delivered) {
        Value q = get_property(vm, v_obj(rl), "\001queue");
        if (q.t != V_OBJ || !q.u.o) { q = v_obj(obj_new(OBJ_ARRAY)); obj_set(rl, "\001queue", q); }
        array_push_raw(q.u.o, v_str(line));
    }
    Value args[2]; args[0] = v_str("line"); args[1] = v_str(line);
    modn_events_method(vm, v_obj(rl), 2, args, 4001, "emit");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
}
static void modx_rl_process(VM *vm, Obj *rl, const char *data) {
    Value pv = get_property(vm, v_obj(rl), "\001paused");
    int paused = pv.t == V_BOOL && pv.u.b;
    Value bv = get_property(vm, v_obj(rl), "\001buf");
    const char *old = (bv.t == V_STR && bv.u.s) ? bv.u.s : "";
    Buf b; buf_init(&b);
    buf_append_n(&b, old, strlen(old));
    if (data && *data) buf_append_n(&b, data, strlen(data));
    char *all = buf_take(&b); if (!all) { all = xstrdup(old); }
    size_t n = strlen(all), start = 0;
    for (size_t i = 0; i < n && !paused; i++) {
        if (all[i] == '\n' || all[i] == '\r') {
            size_t end = i;
            if (all[i] == '\r' && i + 1 < n && all[i + 1] == '\n') i++;
            char *line = xstrndup(all + start, end - start);
            modx_rl_emit_line(vm, rl, line);
            free(line);
            start = i + 1;
        }
    }
    if (start > 0) memmove(all, all + start, n - start + 1);
    obj_set(rl, "\001buf", v_str(all));
    free(all);
}
static void modx_rl_close(VM *vm, Obj *rl, int emit) {
    Value cv = get_property(vm, v_obj(rl), "\001closed");
    if (cv.t == V_BOOL && cv.u.b) return;
    obj_set(rl, "\001closed", v_bool(1));
    Value input = get_property(vm, v_obj(rl), "\001input");
    Value h = get_property(vm, v_obj(rl), "\001handler");
    Value eh = get_property(vm, v_obj(rl), "\001endor");
    if (input.t == V_OBJ && input.u.o) {
        if (h.t == V_OBJ) modx_stream_listen(vm, input, "data", h, 0);
        if (eh.t == V_OBJ) modx_stream_listen(vm, input, "end", eh, 0);
    }
    modx_rl_finish_waiters(vm, rl);
    if (emit) { Value a = v_str("close"); modn_events_method(vm, v_obj(rl), 1, &a, 4001, "emit"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } }
}
static Value modx_rl_data_tick(VM *vm, Obj *fn, int argc, Value *argv) {
    Value rlv = modx_fn_data(vm, fn);
    if (rlv.t != V_OBJ || !rlv.u.o) return v_undef();
    Obj *rl = rlv.u.o;
    if (argc > 0) {
        char *txt = modx_value_text(vm, argv[0]);
        Value pv = get_property(vm, rlv, "\001paused");
        if (pv.t == V_BOOL && pv.u.b) {
            Value bv = get_property(vm, rlv, "\001buf");
            const char *old = (bv.t == V_STR && bv.u.s) ? bv.u.s : "";
            Buf b; buf_init(&b); buf_append_n(&b, old, strlen(old)); buf_append_n(&b, txt, strlen(txt));
            char *all = buf_take(&b); obj_set(rl, "\001buf", v_str(all ? all : "")); free(all);
        } else {
            modx_rl_process(vm, rl, txt);
        }
        free(txt);
    }
    return v_undef();
}
static Value modx_rl_end_tick(VM *vm, Obj *fn, int argc, Value *argv) {
    (void)argc; (void)argv;
    Value rlv = modx_fn_data(vm, fn);
    if (rlv.t == V_OBJ && rlv.u.o) {
        Obj *rl = rlv.u.o;
        modx_rl_process(vm, rl, "");
        Value bv = get_property(vm, rlv, "\001buf");
        if (bv.t == V_STR && bv.u.s && bv.u.s[0]) {
            char *rest = xstrdup(bv.u.s);
            obj_set(rl, "\001buf", v_str(""));
            modx_rl_emit_line(vm, rl, rest);
            free(rest);
        }
        modx_rl_close(vm, rl, 1);
    }
    return v_undef();
}
static Value modx_make_promise_result(VM *vm, Value val, int done) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "value", done ? v_undef() : val);
    obj_set(r, "done", v_bool(done));
    (void)vm;
    return v_obj(r);
}
static Value modx_rl_next(VM *vm, Value rlv) {
    Obj *p = promise_new(vm);
    if (rlv.t != V_OBJ || !rlv.u.o) { promise_resolve_value(vm, p, modx_make_promise_result(vm, v_undef(), 1)); return v_obj(p); }
    Obj *rl = rlv.u.o;
    Value qv = get_property(vm, rlv, "\001queue");
    if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY && qv.u.o->len > 0) {
        Value line = qv.u.o->items[0];
        for (int i = 1; i < qv.u.o->len; i++) qv.u.o->items[i - 1] = qv.u.o->items[i];
        qv.u.o->len--;
        promise_resolve_value(vm, p, modx_make_promise_result(vm, line, 0));
        return v_obj(p);
    }
    Value cv = get_property(vm, rlv, "\001closed");
    if (cv.t == V_BOOL && cv.u.b) { promise_resolve_value(vm, p, modx_make_promise_result(vm, v_undef(), 1)); return v_obj(p); }
    Value wv = get_property(vm, rlv, "\001waiters");
    if (wv.t != V_OBJ || !wv.u.o) { wv = v_obj(obj_new(OBJ_ARRAY)); obj_set(rl, "\001waiters", wv); }
    array_push_raw(wv.u.o, v_obj(p));
    return v_obj(p);
}
static Value modx_rl_method(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    Value datav = modx_fn_data(vm, fn);
    Obj *rl = NULL;
    if (datav.t == V_OBJ && datav.u.o) rl = datav.u.o;
    else if (thisv.t == V_OBJ && thisv.u.o) rl = thisv.u.o;
    if (!rl) return v_undef();
    Value rlv = v_obj(rl);
    if (mode >= 9904 && mode < 9905) { /* question */
        char *q = modn_arg(vm, argc, argv, 0);
        Value output = get_property(vm, rlv, "\001output");
        modx_write_stream(vm, output, q);
        obj_set(rl, "\001prompt", v_str(q));
        Value cb = argc > 1 ? argv[1] : v_undef();
        Value flag = get_property(vm, rlv, "\001promises");
        int isp = flag.t == V_BOOL && flag.u.b;
        if (value_is_callable_value(cb)) {
            obj_set(rl, "\001qcb", cb); obj_set(rl, "\001qres", v_undef());
            free(q); return v_undef();
        }
        if (isp || cb.t == V_UNDEF) {
            Obj *p = promise_new(vm);
            obj_set(rl, "\001qcb", v_undef()); obj_set(rl, "\001qres", v_obj(p));
            free(q); return v_obj(p);
        }
        free(q); return v_undef();
    }
    if (mode >= 9905 && mode < 9906) { /* prompt */
        Value pv = get_property(vm, rlv, "\001prompt");
        char *ps = (pv.t == V_STR && pv.u.s) ? xstrdup(pv.u.s) : xstrdup("> ");
        Value output = get_property(vm, rlv, "\001output");
        modx_write_stream(vm, output, ps);
        free(ps);
        return v_undef();
    }
    if (mode >= 9906 && mode < 9907) { /* setPrompt */
        char *ps = modn_arg(vm, argc, argv, 0);
        obj_set(rl, "\001prompt", v_str(ps)); free(ps); return v_undef();
    }
    if (mode >= 9907 && mode < 9908) { /* getPrompt */
        Value pv = get_property(vm, rlv, "\001prompt");
        return pv.t == V_STR ? pv : v_str("> ");
    }
    if (mode >= 9908 && mode < 9909) { /* write */
        if (argc < 1) return v_bool(0);
        char *txt = modx_value_text(vm, argv[0]);
        Value output = get_property(vm, rlv, "\001output");
        modx_write_stream(vm, output, txt);
        Value cv = get_property(vm, rlv, "\001closed");
        if (!(cv.t == V_BOOL && cv.u.b)) modx_rl_process(vm, rl, txt);
        free(txt); return v_bool(1);
    }
    if (mode >= 9909 && mode < 9910) { modx_rl_close(vm, rl, 1); return v_undef(); } /* close */
    if (mode >= 9910 && mode < 9911) { /* async iterator next */
        return modx_rl_next(vm, rlv);
    }
    if (mode >= 9911 && mode < 9912) { /* async iterator return */
        modx_rl_close(vm, rl, 0);
        Obj *p = promise_new(vm);
        promise_resolve_value(vm, p, modx_make_promise_result(vm, v_undef(), 1));
        return v_obj(p);
    }
    if (mode >= 9912 && mode < 9913) { /* [Symbol.asyncIterator] */
        return rlv;
    }
    if (mode >= 9913 && mode < 9914) { /* pause */
        obj_set(rl, "\001paused", v_bool(1));
        Value a = v_str("pause"); modn_events_method(vm, rlv, 1, &a, 4001, "emit");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return rlv;
    }
    if (mode >= 9914 && mode < 9915) { /* resume */
        obj_set(rl, "\001paused", v_bool(0));
        modx_rl_process(vm, rl, "");
        Value a = v_str("resume"); modn_events_method(vm, rlv, 1, &a, 4001, "emit");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return rlv;
    }
    if (mode >= 9915 && mode < 9916) { /* getCursorPos */
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "rows", v_num(0)); obj_set(o, "cols", v_num(0)); return v_obj(o);
    }
    if (mode >= 9916 && mode < 9919) { /* clearLine / clearScreenDown / moveCursor: cursor arg passthrough */
        if (mode >= 9917 && mode < 9918) return v_bool(1);
        return v_bool(1);
    }
    if (mode >= 9919 && mode < 9920) { return v_undef(); }
    (void)name;
    return v_undef();
}
static Value modn_create_readline_impl(VM *vm, int argc, Value *argv, int promises) {
    Value input = v_undef(), output = v_undef(), prompt = v_undef();
    int terminal = 0;
    int is_opts = 0;
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value maybe_in = get_property(vm, argv[0], "input");
        if (argc == 1 || maybe_in.t != V_UNDEF) is_opts = 1;
    }
    if (is_opts) {
        input = get_property(vm, argv[0], "input");
        output = get_property(vm, argv[0], "output");
        prompt = get_property(vm, argv[0], "prompt");
        Value tv = get_property(vm, argv[0], "terminal");
        if (tv.t == V_BOOL) terminal = tv.u.b;
    } else {
        if (argc > 0) input = argv[0];
        if (argc > 1) output = argv[1];
        /* positional third argument is completer, prompt stays default */
    }
    Obj *rl = obj_new(OBJ_OBJECT);
    Value events = mod_node_builtin_exports(vm, "events");
    if (events.t == V_OBJ && events.u.o) {
        Value pv = get_property(vm, events, "prototype");
        if (pv.t == V_OBJ && pv.u.o) rl->proto = pv.u.o;
    }
    Value rlv = v_obj(rl);
    obj_set(rl, "\001input", input);
    obj_set(rl, "\001output", output);
    char *ps = (prompt.t == V_STR && prompt.u.s) ? xstrdup(prompt.u.s) : xstrdup("> ");
    obj_set(rl, "\001prompt", v_str(ps)); free(ps);
    obj_set(rl, "\001paused", v_bool(0));
    obj_set(rl, "\001closed", v_bool(0));
    obj_set(rl, "\001buf", v_str(""));
    obj_set(rl, "\001promises", v_bool(promises));
    obj_set(rl, "\001terminal", v_bool(terminal));
    obj_set(rl, "\001queue", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(rl, "\001waiters", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(rl, "terminal", v_bool(terminal));
    Value h = modx_fn(vm, "rlData", 9902, rlv);
    Value eh = modx_fn(vm, "rlEnd", 9903, rlv);
    obj_set(rl, "\001handler", h);
    obj_set(rl, "\001endor", eh);
    if (input.t == V_OBJ && input.u.o) {
        modx_stream_listen(vm, input, "data", h, 1);
        modx_stream_listen(vm, input, "end", eh, 1);
    }
    /* methods attached on instance */
    struct { const char *n; double m; } mm[] = {
        {"question",9904},{"prompt",9905},{"setPrompt",9906},{"getPrompt",9907},
        {"write",9908},{"close",9909},{"pause",9913},{"resume",9914},
        {"getCursorPos",9915},{"clearLine",9916},{"clearScreenDown",9916},{"moveCursor",9917},
        {"cursorTo",9918},{"getRecoverableError",9919},{"next",9910},{"return",9911},
        {"[Symbol.asyncIterator]",9912},NULL};
    for (int i = 0; mm[i].n; i++) {
        Value mf = modx_fn(vm, mm[i].n, mm[i].m, rlv);
        if (!strcmp(mm[i].n, "[Symbol.asyncIterator]")) obj_set(rl, "Symbol.\037asyncIterator", mf);
        else obj_set(rl, mm[i].n, mf);
    }
    if (terminal && output.t != V_UNDEF) {
        Value pv = get_property(vm, rlv, "\001prompt");
        modx_write_stream(vm, output, pv.t == V_STR ? pv.u.s : "> ");
    }
    return rlv;
}
static Obj *modn_make_readline_mod(VM *vm, int promises) {
    Obj *m = obj_new(OBJ_OBJECT);
    modn_def(m, "Interface", promises ? 9931 : 9930);
    modn_def(m, "createInterface", promises ? 9931 : 9930);
    if (!promises) {
        const char *names[] = {"cursorTo","moveCursor","clearLine","clearScreenDown","emitKeypressEvents",NULL};
        for (int i = 0; names[i]; i++) modn_def(m, names[i], 9932);
    } else {
        modn_def(m, "Readline", 9933);
    }
    return m;
}
/* ---------- punycode ---------- */
static int modx_utf8_cps(const char *s, unsigned *out, int max) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    int n = 0;
    while (*p) {
        unsigned cp = 0; int len = 1;
        if (*p < 0x80) { cp = *p; len = 1; }
        else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F); len = 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); len = 3; }
        else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = ((*p & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); len = 4; }
        else { cp = *p; len = 1; }
        if (n < max) out[n++] = cp;
        p += len;
    }
    return n;
}
static unsigned modx_puny_adapt(unsigned delta, unsigned numpoints, int first) {
    delta = first ? delta / 700 : delta / 2;
    delta += delta / numpoints;
    unsigned k = 0;
    while (delta > 455) { delta /= 35; k += 36; }
    return k + (36 * delta) / (delta + 38);
}
static int modx_puny_digit(unsigned d) {
    if (d < 26) return (int)('a' + d);
    if (d < 36) return (int)('0' + (d - 26));
    return -1;
}
static char *modx_puny_encode_cps(const unsigned *in, int len) {
    Buf b; buf_init(&b);
    int h = 0;
    for (int i = 0; i < len; i++) if (in[i] < 0x80) { buf_putc(&b, (char)in[i]); h++; }
    int bcnt = h;
    if (bcnt > 0) buf_putc(&b, '-');
    unsigned n = 0x80, delta = 0, bias = 72;
    while (h < len) {
        unsigned m = 0xFFFFFFFFu;
        for (int i = 0; i < len; i++) if (in[i] >= n && in[i] < m) m = in[i];
        if (m - n > (0xFFFFFFFFu - delta) / (unsigned)(h + 1)) { free(b.data); return NULL; }
        delta += (m - n) * (unsigned)(h + 1);
        n = m;
        for (int i = 0; i < len; i++) {
            if (in[i] < n) { delta++; if (delta == 0) { free(b.data); return NULL; } }
            else if (in[i] == n) {
                unsigned q = delta;
                for (unsigned k = 36;; k += 36) {
                    unsigned t = k <= bias ? 1 : (k >= bias + 26 ? 26 : k - bias);
                    if (q < t) break;
                    int dg = modx_puny_digit(t + (q - t) % (36 - t));
                    if (dg < 0) { free(b.data); return NULL; }
                    buf_putc(&b, (char)dg);
                    q = (q - t) / (36 - t);
                }
                int dg = modx_puny_digit(q);
                if (dg < 0) { free(b.data); return NULL; }
                buf_putc(&b, (char)dg);
                bias = modx_puny_adapt(delta, (unsigned)(h + 1), h == bcnt);
                delta = 0; h++;
            }
        }
        delta++; n++;
    }
    return buf_take(&b);
}
static int modx_puny_decode_label(const char *s, unsigned *out, int max) {
    size_t n = strlen(s);
    const char *dash = NULL;
    for (size_t i = n; i > 0; i--) if (s[i - 1] == '-') { dash = s + i - 1; break; }
    int outn = 0;
    size_t pos = 0;
    if (dash) {
        for (const char *p = s; p < dash; p++) {
            if ((unsigned char)*p >= 0x80) return -1;
            if (outn < max) out[outn++] = (unsigned char)*p;
        }
        pos = (size_t)(dash - s) + 1;
    }
    unsigned nn = 0x80, i = 0, bias = 72;
    while (pos < n) {
        unsigned oldi = i, w = 1;
        for (unsigned k = 36;; k += 36) {
            if (pos >= n) return -1;
            unsigned char c = (unsigned char)s[pos++];
            int digit;
            if (c >= 'a' && c <= 'z') digit = c - 'a';
            else if (c >= 'A' && c <= 'Z') digit = c - 'A';
            else if (c >= '0' && c <= '9') digit = c - '0' + 26;
            else return -1;
            if ((unsigned)digit > (0xFFFFFFFFu - i) / w) return -1;
            i += (unsigned)digit * w;
            unsigned t = k <= bias ? 1 : (k >= bias + 26 ? 26 : k - bias);
            if ((unsigned)digit < t) break;
            if (w > 0xFFFFFFFFu / (36 - t)) return -1;
            w *= (36 - t);
        }
        unsigned ncount = (unsigned)outn + 1;
        bias = modx_puny_adapt(i - oldi, ncount, oldi == 0);
        if (i / ncount > 0xFFFFFFFFu - nn) return -1;
        nn += i / ncount;
        i %= ncount;
        if (outn >= max) return -1;
        for (int j = outn; j > (int)i; j--) out[j] = out[j - 1];
        out[i] = nn;
        outn++;
        i++;
    }
    return outn;
}
static char *modx_puny_encode_str(const char *s) {
    int cap = (int)strlen(s) * 2 + 8;
    unsigned *cps = (unsigned *)xmalloc(sizeof(unsigned) * (size_t)cap);
    int n = 0;
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p) {
        unsigned cp = 0; int len = 1;
        if (*p < 0x80) { cp = *p; }
        else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F); len = 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); len = 3; }
        else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = ((*p & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); len = 4; }
        else { cp = *p; len = 1; }
        cps[n++] = cp; p += len;
    }
    char *r = modx_puny_encode_cps(cps, n);
    free(cps);
    return r;
}
static char *modx_puny_decode_str(const char *s) {
    unsigned cps[4096];
    int n = modx_puny_decode_label(s ? s : "", cps, 4096);
    if (n < 0) return NULL;
    Buf b; buf_init(&b);
    for (int i = 0; i < n; i++) buf_append_utf8(&b, cps[i]);
    return buf_take(&b);
}
static int modx_is_dot_at(const char *s, size_t i, size_t n) {
    unsigned char c = (unsigned char)s[i];
    if (c == '.') return 1;
    if (c == 0xE3 && i + 2 < n && (unsigned char)s[i+1] == 0x80 && (unsigned char)s[i+2] == 0x82) return 3; /* 。 */
    if (c == 0xEF && i + 2 < n && (unsigned char)s[i+1] == 0xBC && (unsigned char)s[i+2] == 0x8E) return 3; /* ． */
    if (c == 0xEF && i + 2 < n && (unsigned char)s[i+1] == 0xBD && (unsigned char)s[i+2] == 0xA1) return 3; /* ｡ */
    return 0;
}
static char *modx_puny_map_domain(const char *domain, int enc) {
    Buf b; buf_init(&b);
    const char *s = domain ? domain : "";
    size_t n = strlen(s), start = 0;
    for (size_t i = 0; i <= n;) {
        size_t dl = i < n ? (size_t)modx_is_dot_at(s, i, n) : 0;
        if (i == n || dl) {
            size_t ll = i - start;
            char *label = xstrndup(s + start, ll);
            int nonascii = 0;
            for (char *q = label; *q; q++) if ((unsigned char)*q >= 0x80) { nonascii = 1; break; }
            if (enc) {
                if (nonascii) {
                    char *pe = modx_puny_encode_str(label);
                    if (pe) { modn_bputs(&b, "xn--"); modn_bputs(&b, pe); free(pe); }
                } else modn_bputs(&b, label);
            } else {
                if (ll >= 4 && label[0]=='x' && label[1]=='n' && label[2]=='-' && label[3]=='-') {
                    char *pd = modx_puny_decode_str(label + 4);
                    if (pd) { modn_bputs(&b, pd); free(pd); } else modn_bputs(&b, label);
                } else modn_bputs(&b, label);
            }
            free(label);
            if (dl) { buf_putc(&b, '.'); i += dl; start = i; }
            else break;
        } else i++;
    }
    return buf_take(&b);
}
static char *modx_puny_to_ascii(const char *s) { return modx_puny_map_domain(s, 1); }
static char *modx_puny_to_unicode(const char *s) { return modx_puny_map_domain(s, 0); }
static char *modx_puny_ucs2_encode(const unsigned *cps, int n) {
    Buf b; buf_init(&b);
    for (int i = 0; i < n; i++) buf_append_utf8(&b, cps[i]);
    return buf_take(&b);
}
static Value modx_puny_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn; (void)name;
    if (mode >= 10000 && mode < 10001) { /* encode/decode/toASCII/toUnicode/ucs2 */
        char *s = argc > 0 ? modx_value_text(vm, argv[0]) : xstrdup("");
        char *out = NULL;
        if (mode >= 10000 && mode < 10000.2) out = modx_puny_encode_str(s);
        else if (mode >= 10000.2 && mode < 10000.4) out = modx_puny_decode_str(s);
        else if (mode >= 10000.4 && mode < 10000.6) out = modx_puny_to_ascii(s);
        else if (mode >= 10000.6 && mode < 10000.8) out = modx_puny_to_unicode(s);
        else { /* ucs2.encode */
            int cap = (int)strlen(s) + 8;
            unsigned *cps = (unsigned *)xmalloc(sizeof(unsigned) * (size_t)cap);
            int n = 0;
            size_t sl = strlen(s);
            if (argc == 1 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_ARRAY) {
                Obj *ar = argv[0].u.o;
                for (int i = 0; i < ar->len; i++) { double dv = value_to_number(ar->items[i]); if (!vm_stopped(vm)) cps[n++] = (unsigned)dv; }
                out = modx_puny_ucs2_encode(cps, n);
            } else {
                (void)sl; out = modx_puny_encode_str(s);
            }
            free(cps);
        }
        free(s);
        if (!out) { vm_throw_named(vm, "RangeError", "Invalid punycode input"); return v_undef(); }
        return v_str_take(out);
    }
    if (mode >= 10001 && mode < 10002) { /* ucs2.decode: return array of code points */
        char *s = argc > 0 ? modx_value_text(vm, argv[0]) : xstrdup("");
        Obj *a = obj_new(OBJ_ARRAY);
        const unsigned char *p = (const unsigned char *)s;
        while (*p) {
            unsigned cp = 0; int len = 1;
            if (*p < 0x80) cp = *p;
            else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F); len = 2; }
            else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); len = 3; }
            else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = ((*p & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); len = 4; }
            else cp = *p;
            array_push_raw(a, v_num((double)cp));
            p += len;
        }
        free(s);
        return v_obj(a);
    }
    return v_undef();
}
/* ---------- diagnostics_channel ---------- */
static Obj *modx_dc_map(VM *vm) {
    Value mv = env_get(vm->global, "\001diag_channels");
    if (mv.t == V_OBJ && mv.u.o) return mv.u.o;
    Obj *m = obj_new(OBJ_OBJECT);
    env_define(vm->global, "\001diag_channels", v_obj(m));
    return m;
}
static Value modx_dc_channel_obj(VM *vm, const char *name) {
    Obj *map = modx_dc_map(vm);
    char key[512]; snprintf(key, sizeof(key), "c:%s", name ? name : "");
    Value cv = get_property(vm, v_obj(map), key);
    if (cv.t == V_OBJ && cv.u.o) return cv;
    Obj *ch = obj_new(OBJ_OBJECT);
    obj_set(ch, "name", v_str(name ? name : ""));
    obj_set(ch, "\001subs", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(ch, "hasSubscribers", v_bool(0));
    obj_set(ch, "subscribe", modx_fn(vm, "subscribe", 10101, v_obj(ch)));
    obj_set(ch, "unsubscribe", modx_fn(vm, "unsubscribe", 10102, v_obj(ch)));
    obj_set(ch, "publish", modx_fn(vm, "publish", 10103, v_obj(ch)));
    obj_set(ch, "bindStore", modx_fn(vm, "bindStore", 10104, v_obj(ch)));
    obj_set(ch, "unbindStore", modx_fn(vm, "unbindStore", 10105, v_obj(ch)));
    obj_set(ch, "runStores", modx_fn(vm, "runStores", 10106, v_obj(ch)));
    obj_set(ch, "tracingChannel", modx_fn(vm, "tracingChannel", 10107, v_obj(ch)));
    obj_set(map, key, v_obj(ch));
    return v_obj(ch);
}
static Value modx_dc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name;
    if (mode >= 10100 && mode < 10101) { /* channel(name) */
        char *n = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        Value ch = modx_dc_channel_obj(vm, n); free(n); return ch;
    }
    if (mode >= 10110 && mode < 10111) { /* hasSubscribers(name) */
        char *n = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        Value ch = modx_dc_channel_obj(vm, n); free(n);
        Value sv = get_property(vm, ch, "\001subs");
        return v_bool(sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY && sv.u.o->len > 0);
    }
    if (mode >= 10120 && mode < 10121) { /* subscribe(name, fn) */
        char *n = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        Value ch = modx_dc_channel_obj(vm, n); free(n);
        if (argc > 1 && value_is_callable_value(argv[1])) {
            Value sv = get_property(vm, ch, "\001subs");
            if (sv.t == V_OBJ && sv.u.o) array_push_raw(sv.u.o, argv[1]);
            obj_set(ch.u.o, "hasSubscribers", v_bool(1));
        }
        return v_undef();
    }
    if (mode >= 10121 && mode < 10122) { /* unsubscribe(name, fn) */
        char *n = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        Value ch = modx_dc_channel_obj(vm, n); free(n);
        if (argc > 1) {
            Value sv = get_property(vm, ch, "\001subs");
            if (sv.t == V_OBJ && sv.u.o) {
                Obj *subs2 = sv.u.o;
                for (int i = 0; i < subs2->len; i++) if (subs2->items[i].t == V_OBJ && argv[1].t == V_OBJ && subs2->items[i].u.o == argv[1].u.o) {
                    for (int j = i + 1; j < subs2->len; j++) subs2->items[j - 1] = subs2->items[j];
                    subs2->len--; break;
                }
            }
        }
        return v_undef();
    }
    Value dv = modx_fn_data(vm, fn);
    Obj *ch = (dv.t == V_OBJ && dv.u.o) ? dv.u.o : NULL;
    if (!ch) return v_undef();
    Obj *subs = NULL;
    Value sv = get_property(vm, v_obj(ch), "\001subs");
    if (sv.t == V_OBJ && sv.u.o) subs = sv.u.o;
    if (mode >= 10101 && mode < 10102) { /* channel.subscribe */
        if (argc < 1 || !value_is_callable_value(argv[0])) { vm_throw_type(vm, "The \"listener\" argument must be of type function"); return v_undef(); }
        if (subs) array_push_raw(subs, argv[0]);
        obj_set(ch, "hasSubscribers", v_bool(1));
        return v_undef();
    }
    if (mode >= 10102 && mode < 10103) { /* unsubscribe */
        if (subs && argc > 0) {
            for (int i = 0; i < subs->len; i++) {
                if (subs->items[i].t == V_OBJ && argv[0].t == V_OBJ && subs->items[i].u.o == argv[0].u.o) {
                    for (int j = i + 1; j < subs->len; j++) subs->items[j - 1] = subs->items[j];
                    subs->len--; break;
                }
            }
        }
        obj_set(ch, "hasSubscribers", v_bool(subs && subs->len > 0));
        return v_undef();
    }
    if (mode >= 10103 && mode < 10104) { /* publish */
        if (subs) {
            Obj *copy = obj_new(OBJ_ARRAY);
            for (int i = 0; i < subs->len; i++) array_push_raw(copy, subs->items[i]);
            for (int i = 0; i < copy->len; i++) {
                if (value_is_callable_value(copy->items[i])) {
                    Value msg = argc > 0 ? argv[0] : v_undef();
                    Value nm = get_property(vm, v_obj(ch), "name");
                    Value a[2] = {msg, nm};
                    call_value(vm, copy->items[i], v_undef(), 2, a);
                    if (vm_stopped(vm)) break;
                }
            }
        }
        return v_undef();
    }
    if (mode >= 10104 && mode < 10107) { return argc > 1 ? argv[1] : v_undef(); }
    if (mode >= 10107 && mode < 10108) {
        Obj *t = obj_new(OBJ_OBJECT);
        const char *names[] = {"start","end","asyncStart","asyncEnd","error","subscribe","unsubscribe",NULL};
        for (int i = 0; names[i]; i++) obj_set(t, names[i], modx_fn(vm, names[i], 10108, v_obj(t)));
        obj_set(t, "hasSubscribers", v_bool(0));
        return v_obj(t);
    }
    if (mode >= 10108 && mode < 10109) return v_undef();
    return v_undef();
}
static Obj *modn_make_diagnostics_channel(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    modn_def(m, "channel", 10100);
    modn_def(m, "hasSubscribers", 10110);
    modn_def(m, "subscribe", 10120);
    modn_def(m, "unsubscribe", 10121);
    modn_def(m, "Channel", 10100);
    modn_def(m, "tracingChannel", 10107);
    return m;
}
/* ---------- perf_hooks ---------- */
static Obj *modx_perf_entries(VM *vm, Obj *perf) {
    Value ev = get_property(vm, v_obj(perf), "\001entries");
    if (ev.t == V_OBJ && ev.u.o && ev.u.o->type == OBJ_ARRAY) return ev.u.o;
    Obj *a = obj_new(OBJ_ARRAY);
    obj_set(perf, "\001entries", v_obj(a));
    return a;
}
static Value modx_perf_entry(VM *vm, const char *name, const char *type, double start, double dur) {
    Obj *e = obj_new(OBJ_OBJECT);
    obj_set(e, "name", v_str(name)); obj_set(e, "entryType", v_str(type));
    obj_set(e, "startTime", v_num(start)); obj_set(e, "duration", v_num(dur));
    obj_set(e, "toJSON", modx_fn(vm, "toJSON", 10220, v_obj(e)));
    (void)vm; return v_obj(e);
}
static Value modx_perf_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    Value datav = modx_fn_data(vm, fn);
    Obj *perf = (datav.t == V_OBJ && datav.u.o) ? datav.u.o : NULL;
    if (!perf && thisv.t == V_OBJ) perf = thisv.u.o;
    if (mode >= 10200 && mode < 10201) { /* mark */
        char *n = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        Obj *a = perf ? modx_perf_entries(vm, perf) : NULL;
        Value ent = modx_perf_entry(vm, n, "mark", 0, 0);
        if (a) array_push_raw(a, ent);
        free(n); return ent;
    }
    if (mode >= 10201 && mode < 10202) { /* measure */
        char *n = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        double start = 0, dur = 0;
        Obj *a = perf ? modx_perf_entries(vm, perf) : NULL;
        if (a) {
            for (int i = 0; i < a->len; i++) {
                Value nmv = a->items[i].t == V_OBJ ? get_property(vm, a->items[i], "name") : v_undef();
                if (nmv.t == V_STR && nmv.u.s && !strcmp(nmv.u.s, n)) {
                    Value st = get_property(vm, a->items[i], "startTime"); if (st.t == V_NUM) start = st.u.n;
                }
            }
        }
        Value ent = modx_perf_entry(vm, n, "measure", start, dur);
        if (a) array_push_raw(a, ent);
        free(n); return ent;
    }
    if (mode >= 10202 && mode < 10205) { /* getEntries* */
        const char *wantType = NULL, *wantName = NULL;
        if (mode >= 10203 && mode < 10204 && argc > 0) { wantName = value_to_cstring(vm, argv[0]); }
        else if (mode >= 10204 && mode < 10205 && argc > 0) { wantType = value_to_cstring(vm, argv[0]); }
        Obj *out = obj_new(OBJ_ARRAY);
        if (perf) {
            Obj *a = modx_perf_entries(vm, perf);
            for (int i = 0; i < a->len; i++) {
                Value ev = a->items[i];
                if (ev.t != V_OBJ) continue;
                Value tv = get_property(vm, ev, "entryType");
                Value nv = get_property(vm, ev, "name");
                if (wantType && (!tv.u.s || strcmp(tv.u.s, wantType))) continue;
                if (wantName && (!nv.u.s || strcmp(nv.u.s, wantName))) continue;
                array_push_raw(out, ev);
            }
        }
        if (wantName) free((char *)wantName);
        if (wantType) free((char *)wantType);
        return v_obj(out);
    }
    if (mode >= 10205 && mode < 10207) { /* clearMarks/clearMeasures */
        if (perf) {
            Obj *a = modx_perf_entries(vm, perf);
            const char *type = mode < 10206 ? "mark" : "measure";
            int w = 0;
            for (int i = 0; i < a->len; i++) {
                Value ev = a->items[i]; int keep = 1;
                if (ev.t == V_OBJ) {
                    Value tv = get_property(vm, ev, "entryType");
                    if (tv.t == V_STR && tv.u.s && !strcmp(tv.u.s, type)) keep = 0;
                }
                if (keep) a->items[w++] = ev;
            }
            a->len = w;
        }
        return v_undef();
    }
    if (mode >= 10207 && mode < 10208) { /* now */
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        return v_num((double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6);
    }
    if (mode >= 10208 && mode < 10209) { /* toJSON */
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "timeOrigin", v_num(0)); return v_obj(o);
    }
    if (mode >= 10220 && mode < 10221) {
        if (thisv.t == V_OBJ) {
            Obj *o = obj_new(OBJ_OBJECT);
            const char *ks[] = {"name","entryType","startTime","duration",NULL};
            for (int i = 0; ks[i]; i++) obj_set(o, ks[i], get_property(vm, thisv, ks[i]));
            return v_obj(o);
        }
        return v_undef();
    }
    return v_undef();
}
static Obj *modn_make_perf_hooks(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    Value pv = env_get(vm->global, "performance");
    Obj *perf = NULL;
    if (pv.t == V_OBJ && pv.u.o) perf = pv.u.o;
    else {
        Obj *p = obj_new(OBJ_OBJECT);
        obj_set(p, "now", modx_fn(vm, "now", 10207, v_obj(p)));
        obj_set(p, "timeOrigin", v_num(0));
        env_define(vm->global, "performance", v_obj(p));
        perf = p;
    }
    const char *pnames[] = {"mark","measure","getEntries","getEntriesByName","getEntriesByType","clearMarks","clearMeasures","toJSON",NULL};
    double pmodes[] = {10200,10201,10202,10203,10204,10205,10206,10208};
    for (int i = 0; pnames[i]; i++) obj_set(perf, pnames[i], modx_fn(vm, pnames[i], pmodes[i], v_obj(perf)));
    if (get_property(vm, v_obj(perf), "timeOrigin").t == V_UNDEF) obj_set(perf, "timeOrigin", v_num(0));
    obj_set(m, "performance", v_obj(perf));
    Obj *ctor = obj_new(OBJ_NATIVE);
    ctor->native_id = B_NODE_BUILTIN; ctor->name = xstrdup("PerformanceObserver"); ctor->proto = vm->function_proto;
    ctor->helper_items = v_num(10230);
    Obj *cp = obj_new(OBJ_OBJECT);
    obj_set(cp, "observe", modx_fn(vm, "observe", 10231, v_undef()));
    obj_set(cp, "disconnect", modx_fn(vm, "disconnect", 10231, v_undef()));
    obj_set(cp, "takeRecords", modx_fn(vm, "takeRecords", 10232, v_undef()));
    obj_set(ctor, "prototype", v_obj(cp));
    obj_set(m, "PerformanceObserver", v_obj(ctor));
    const char *stubs[] = {"Performance","PerformanceEntry","PerformanceMark","PerformanceMeasure","PerformanceObserverEntryList","PerformanceResourceTiming",NULL};
    for (int i = 0; stubs[i]; i++) {
        Obj *st = obj_new(OBJ_NATIVE); st->native_id = B_NODE_BUILTIN; st->name = xstrdup(stubs[i]); st->proto = vm->function_proto; st->helper_items = v_num(10233);
        obj_set(st, "prototype", v_obj(obj_new(OBJ_OBJECT)));
        obj_set(m, stubs[i], v_obj(st));
    }
    obj_set(m, "constants", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(m, "createHistogram", modx_fn(vm, "createHistogram", 10234, v_undef()));
    obj_set(m, "monitorEventLoopDelay", modx_fn(vm, "monitorEventLoopDelay", 10235, v_undef()));
    return m;
}
/* ---------- unified dispatch ---------- */
static Value modn_extra_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 9800 && mode < 9820) return modx_timer_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 9820 && mode < 9900) return modx_timers_promise_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 9900 && mode < 9940) {
        if (mode >= 9930 && mode < 9932) return modn_create_readline_impl(vm, argc, argv, mode > 9930.5);
        if (mode >= 9932 && mode < 9933) {
            /* module-level cursor helpers + emitKeypressEvents: invoke callback if provided */
            for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) { call_value(vm, argv[i], v_undef(), 1, (Value[]){v_undef()}); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } break; }
            return v_undef();
        }
        if (mode >= 9902 && mode < 9903) return modx_rl_data_tick(vm, fn, argc, argv);
        if (mode >= 9903 && mode < 9904) return modx_rl_end_tick(vm, fn, argc, argv);
        return modx_rl_method(vm, thisv, argc, argv, mode, name, fn);
    }
    if (mode >= 10000 && mode < 10100) return modx_puny_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 10100 && mode < 10200) return modx_dc_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 10200 && mode < 10300) {
        if (mode >= 10230) {
            if (mode >= 10230 && mode < 10231) {
                Obj *o = obj_new(OBJ_OBJECT);
                obj_set(o, "observe", modx_fn(vm, "observe", 10231, v_undef()));
                obj_set(o, "disconnect", modx_fn(vm, "disconnect", 10231, v_undef()));
                obj_set(o, "takeRecords", modx_fn(vm, "takeRecords", 10232, v_undef()));
                return v_obj(o);
            }
            if (mode >= 10234 && mode < 10236) {
                Obj *o = obj_new(OBJ_OBJECT);
                obj_set(o, "enable", modx_fn(vm, "enable", 10231, v_undef()));
                obj_set(o, "disable", modx_fn(vm, "disable", 10231, v_undef()));
                obj_set(o, "reset", modx_fn(vm, "reset", 10231, v_undef()));
                return v_obj(o);
            }
            if (mode >= 10232 && mode < 10233) return v_obj(obj_new(OBJ_ARRAY));
            if (mode >= 10231 && mode < 10232) return v_undef();
            return v_undef();
        }
        return modx_perf_native(vm, thisv, argc, argv, mode, name, fn);
    }
    return v_undef();
}
