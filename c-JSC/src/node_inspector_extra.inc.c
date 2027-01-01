/* c-JSC Node inspector builtins: in-process inspector.Session CDP subset
 * (Runtime.evaluate / enable / heap usage / protocol stubs), inspector.open
 * state, inspector.console bridge, Network event names, NetworkResources,
 * and inspector/promises Session wrapper. Pure C99/libc, no external deps. */
static int ninsp_open = 0;
static int ninsp_port = 9229;
static char ninsp_host[128] = "127.0.0.1";
static const char *ninsp_uuid = "c0000000-0000-4000-8000-000000000001";
static long long ninsp_obj_seq = 0;
static int ninsp_exc_seq = 0;

static Value ninsp_ctor_fn(VM *vm, const char *name, double mode);
static Obj *ninsp_session_proto(VM *vm);
static Obj *ninsp_psession_proto(VM *vm);
static Value ninsp_eval_code(VM *vm, const char *code, Value *exc_out);

static void ninsp_throw(VM *vm, const char *msg, const char *code) {
    modn_throw_code(vm, "Error", code, msg);
}
static char *ninsp_arg_str(VM *vm, int argc, Value *argv, int idx) {
    if (idx >= argc) return xstrdup("");
    Value v = argv[idx];
    if (v.t == V_UNDEF) return xstrdup("");
    Value sv = value_to_string(vm, v);
    if (vm_stopped(vm)) return xstrdup("");
    char *s = value_to_cstring(vm, sv);
    return s ? s : xstrdup("");
}
static Value ninsp_error_value(VM *vm, const char *code, const char *msg) {
    return modx_make_error(vm, "Error", msg, code);
}
static void ninsp_emit(VM *vm, Value self, const char *ev, int argc, Value *argv) {
    Value a[8]; if (argc > 6) argc = 6;
    a[0] = v_str(ev);
    for (int i = 0; i < argc; i++) a[i + 1] = argv[i];
    modn_events_method(vm, self, argc + 1, a, 4001, "emit");
}
static Value ninsp_ctor_fn(VM *vm, const char *name, double mode) {
    Obj *fn = obj_new(OBJ_NATIVE);
    fn->native_id = B_NODE_BUILTIN; fn->name = xstrdup(name);
    fn->proto = vm->function_proto;
    fn->helper_items = v_num(mode);
    return v_obj(fn);
}
static void ninsp_init_ee(VM *vm, Obj *o) {
    Obj *evs = obj_new(OBJ_OBJECT);
    evs->proto = NULL; evs->proto_is_null_explicit = 1;
    obj_set(o, "_events", v_obj(evs));
    obj_set(o, "_eventsCount", v_num(0));
    obj_set(o, "_maxListeners", v_undef());
    (void)vm;
}
static Obj *ninsp_session_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Value ev = mod_node_builtin_exports(vm, "events");
    Obj *eep = vm->object_proto;
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = get_property(vm, ev, "EventEmitter");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (ee.t == V_OBJ && ee.u.o) {
            Value p = get_property(vm, ee, "prototype");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (p.t == V_OBJ && p.u.o) eep = p.u.o;
        }
    }
    proto = obj_new(OBJ_OBJECT); proto->proto = eep;
    Value ctor = ninsp_ctor_fn(vm, "Session", 14601);
    obj_set(proto, "constructor", ctor);
    obj_set(ctor.u.o, "prototype", v_obj(proto));
    { Prop *cp = obj_find_prop(proto, "constructor"); if (cp) cp->enumerable = 0; }
    const char *ms[] = {"connect", "connectToMainThread", "post", "disconnect", NULL};
    for (int i = 0; ms[i]; i++) {
        Value f = modx_fn(vm, ms[i], 14602, v_undef());
        obj_set(proto, ms[i], f);
    }
    return proto;
}
static Obj *ninsp_psession_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = ninsp_session_proto(vm);
    Value ctor = ninsp_ctor_fn(vm, "Session", 14601);
    obj_set(proto, "constructor", ctor);
    obj_set(ctor.u.o, "prototype", v_obj(proto));
    { Prop *cp = obj_find_prop(proto, "constructor"); if (cp) cp->enumerable = 0; }
    Value f = modx_fn(vm, "post", 14603, v_undef());
    obj_set(proto, "post", f);
    return proto;
}
static Value ninsp_new_session(VM *vm, int promises) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = promises ? ninsp_psession_proto(vm) : ninsp_session_proto(vm);
    ninsp_init_ee(vm, o);
    o->helper_kind = 14601;
    o->helper_state = 0;
    return v_obj(o);
}
static int ninsp_is_connected(VM *vm, Value thisv) {
    (void)vm;
    if (thisv.t != V_OBJ || !thisv.u.o) return 0;
    return thisv.u.o->helper_kind == 14601 && thisv.u.o->helper_state == 1;
}
static Value ninsp_remote_bool(VM *vm, Value v) {
    Obj *ro = obj_new(OBJ_OBJECT);
    obj_set(ro, "type", v_str("boolean"));
    obj_set(ro, "value", v);
    return v_obj(ro);
}
static Value ninsp_remote(VM *vm, Value v, int by_value) {
    Obj *ro = obj_new(OBJ_OBJECT);
    char buf[128];
    if (v.t == V_UNDEF) { obj_set(ro, "type", v_str("undefined")); return v_obj(ro); }
    if (v.t == V_NULL) {
        obj_set(ro, "type", v_str("object")); obj_set(ro, "subtype", v_str("null")); obj_set(ro, "value", v_null());
        return v_obj(ro);
    }
    if (v.t == V_BOOL) return ninsp_remote_bool(vm, v);
    if (v.t == V_NUM) {
        obj_set(ro, "type", v_str("number"));
        double d = v.u.n;
        if (isnan(d)) { obj_set(ro, "unserializableValue", v_str("NaN")); obj_set(ro, "description", v_str("NaN")); }
        else if (isinf(d)) { const char *s = d < 0 ? "-Infinity" : "Infinity"; obj_set(ro, "unserializableValue", v_str(s)); obj_set(ro, "description", v_str(s)); }
        else {
            obj_set(ro, "value", v_num(d));
            if (d == 0 && signbit(d)) { snprintf(buf, sizeof(buf), "-0"); obj_set(ro, "unserializableValue", v_str("-0")); }
            else snprintf(buf, sizeof(buf), "%.15g", d);
            obj_set(ro, "description", v_str(buf));
        }
        return v_obj(ro);
    }
    if (v.t == V_STR) {
        obj_set(ro, "type", v_str("string")); obj_set(ro, "value", v);
        return v_obj(ro);
    }
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_SYMBOL) {
        Value dv = get_property(vm, v, "description");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); dv = v_undef(); }
        char d[256]; snprintf(d, sizeof(d), "Symbol(%s)", (dv.t == V_STR && dv.u.s) ? dv.u.s : "");
        obj_set(ro, "type", v_str("symbol")); obj_set(ro, "description", v_str(d));
        ninsp_obj_seq++; snprintf(buf, sizeof(buf), "insp.%lld", ninsp_obj_seq);
        obj_set(ro, "objectId", v_str(buf));
        return v_obj(ro);
    }
    const char *cls = "Object"; const char *sub = NULL;
    int is_fn = value_is_callable_value(v);
    if (by_value && !is_fn && !(v.t == V_OBJ && v.u.o && (v.u.o->type == OBJ_ERROR || v.u.o->type == OBJ_SYMBOL))) {
        obj_set(ro, "type", v_str("object"));
        obj_set(ro, "value", v);
        return v_obj(ro);
    }
    if (is_fn) cls = "Function";
    else if (v.t == V_OBJ && v.u.o) {
        if (v.u.o->type == OBJ_ARRAY) { cls = "Array"; sub = "array"; }
        else if (v.u.o->type == OBJ_ERROR) { cls = "Error"; sub = "error"; }
        else if (v.u.o->type == OBJ_FUNC || v.u.o->type == OBJ_NATIVE) cls = "Function";
    }
    obj_set(ro, "type", v_str(is_fn ? "function" : "object"));
    if (sub) obj_set(ro, "subtype", v_str(sub));
    obj_set(ro, "className", v_str(cls));
    char *desc = value_to_cstring(vm, v);
    if (!vm_stopped(vm) && desc) {
        if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY) {
            snprintf(buf, sizeof(buf), "Array(%d)", v.u.o->len);
            obj_set(ro, "description", v_str(buf));
        } else obj_set(ro, "description", v_str(desc));
    }
    free(desc);
    ninsp_obj_seq++;
    snprintf(buf, sizeof(buf), "insp.%lld", ninsp_obj_seq);
    obj_set(ro, "objectId", v_str(buf));
    if (by_value && !is_fn && !(v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ERROR)) {
        Value js = json_stringify(vm, v, v_undef(), v_undef());
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (js.t == V_STR) obj_set(ro, "value", v);
    }
    return v_obj(ro);
}
static Value ninsp_eval_code(VM *vm, const char *code, Value *exc_out) {
    char *src = xstrdup(code ? code : "");
    Parser p; memset(&p, 0, sizeof(p)); p.src = src;
    Node *prog = parse_program(&p);
    if (p.failed) {
        Value err = modx_make_error(vm, "SyntaxError", p.err, "ERR_INSPECTOR_COMMAND");
        free(src);
        if (exc_out) *exc_out = err;
        return modx_make_error(vm, "SyntaxError", p.err, NULL);
    }
    Value r = eval(vm, vm->global, prog);
    free(src);
    if (vm_stopped(vm)) {
        Value thrown = vm->thrown;
        vm->throwing = 0; vm->thrown = v_undef();
        if (exc_out) *exc_out = thrown;
        return thrown;
    }
    return r;
}
static Value ninsp_make_result(VM *vm, const char *method, Value params) {
    if (!strcmp(method, "Runtime.evaluate")) {
        Value ev = params.t == V_OBJ && params.u.o ? get_property(vm, params, "expression") : v_undef();
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (ev.t != V_STR) {
            ninsp_throw(vm, "Inspector error -32602: Invalid params: 'expression' is required", "ERR_INSPECTOR_COMMAND");
            return v_undef();
        }
        int byv = 0;
        if (params.t == V_OBJ && params.u.o) {
            Value bv = get_property(vm, params, "returnByValue");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (bv.t == V_BOOL) byv = bv.u.b;
        }
        Value exc = v_undef();
        Value r = ninsp_eval_code(vm, ev.u.s ? ev.u.s : "", &exc);
        Obj *res = obj_new(OBJ_OBJECT);
        if (exc.t != V_UNDEF) {
            Value ro = ninsp_remote(vm, r, 0);
            obj_set(res, "result", ro);
            Obj *det = obj_new(OBJ_OBJECT);
            ninsp_exc_seq++;
            obj_set(det, "exceptionId", v_num(ninsp_exc_seq));
            obj_set(det, "text", v_str("Uncaught"));
            obj_set(det, "lineNumber", v_num(0));
            obj_set(det, "columnNumber", v_num(0));
            obj_set(det, "scriptId", v_str("1"));
            obj_set(det, "exception", ro);
            obj_set(res, "exceptionDetails", v_obj(det));
        } else {
            obj_set(res, "result", ninsp_remote(vm, r, byv));
        }
        return v_obj(res);
    }
    if (!strcmp(method, "Runtime.enable")) {
        Obj *r = obj_new(OBJ_OBJECT); return v_obj(r);
    }
    if (!strcmp(method, "Runtime.disable") || !strcmp(method, "Debugger.disable") ||
        !strcmp(method, "Profiler.disable") || !strcmp(method, "HeapProfiler.disable") ||
        !strcmp(method, "Network.disable") || !strcmp(method, "NodeRuntime.disable"))
        return v_obj(obj_new(OBJ_OBJECT));
    if (!strcmp(method, "Runtime.getHeapUsage")) {
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "usedSize", v_num(1024)); obj_set(o, "totalSize", v_num(2048));
        return v_obj(o);
    }
    if (!strcmp(method, "Runtime.globalLexicalScopeNames")) {
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "names", v_obj(obj_new(OBJ_ARRAY))); return v_obj(o);
    }
    if (!strcmp(method, "Runtime.getIsolateId")) {
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "id", v_str("c-JSC")); return v_obj(o);
    }
    if (!strcmp(method, "Runtime.getVersion")) {
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "product", v_str("c-JSC"));
        obj_set(o, "revision", v_str("1")); obj_set(o, "protocolVersion", v_str("1.3"));
        return v_obj(o);
    }
    if (!strcmp(method, "Schema.getDomains")) {
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "domains", v_obj(obj_new(OBJ_ARRAY))); return v_obj(o);
    }
    if (!strcmp(method, "Debugger.enable")) {
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "debuggerId", v_str("c-JSC-debugger")); return v_obj(o);
    }
    if (!strcmp(method, "Profiler.enable") || !strcmp(method, "Profiler.start") ||
        !strcmp(method, "Profiler.stop") || !strcmp(method, "HeapProfiler.enable") ||
        !strcmp(method, "HeapProfiler.collectGarbage") || !strcmp(method, "Network.enable") ||
        !strcmp(method, "Debugger.setBreakpointByUrl") || !strcmp(method, "Runtime.runIfWaitingForDebugger") ||
        !strcmp(method, "NodeRuntime.enable") || !strcmp(method, "NodeRuntime.notifyWhenWaitingForDisconnect") ||
        !strcmp(method, "Console.enable") || !strcmp(method, "Console.disable"))
        return v_obj(obj_new(OBJ_OBJECT));
    if (!strcmp(method, "Profiler.stop")) {
        Obj *o = obj_new(OBJ_OBJECT); Obj *pr = obj_new(OBJ_OBJECT);
        Obj *nodes = obj_new(OBJ_ARRAY); obj_set(pr, "nodes", v_obj(nodes));
        obj_set(o, "profile", v_obj(pr)); return v_obj(o);
    }
    char msg[512];
    snprintf(msg, sizeof(msg), "Inspector error -32601: '%s' wasn't found", method ? method : "");
    ninsp_throw(vm, msg, "ERR_INSPECTOR_COMMAND");
    return v_undef();
}
static void ninsp_run_post(VM *vm, Value data) {
    if (data.t != V_OBJ || !data.u.o) return;
    Value sess = get_property(vm, data, "session");
    Value methodv = get_property(vm, data, "method");
    Value params = get_property(vm, data, "params");
    Value cb = get_property(vm, data, "cb");
    Value pv = get_property(vm, data, "promise");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    const char *method = (methodv.t == V_STR && methodv.u.s) ? methodv.u.s : "";
    Value result = ninsp_make_result(vm, method, params);
    if (vm_stopped(vm)) {
        Value err = vm->thrown;
        vm->throwing = 0; vm->thrown = v_undef();
        if (pv.t == V_OBJ && pv.u.o) { promise_settle(vm, pv.u.o, 2, err); return; }
        if (value_is_callable_value(cb)) { Value a[1] = { err }; call_value(vm, cb, v_undef(), 1, a); }
        return;
    }
    int want_notif = (sess.t == V_OBJ && sess.u.o && !strcmp(method, "Runtime.enable"));
    if (want_notif && sess.u.o) sess.u.o->helper_counter = 1;
    if (pv.t == V_OBJ && pv.u.o) promise_resolve_value(vm, pv.u.o, result);
    else if (value_is_callable_value(cb)) {
        Value a[2]; a[0] = v_null(); a[1] = result;
        call_value(vm, cb, v_undef(), 2, a);
        if (vm_stopped(vm)) return;
    }
    if (want_notif) {
        Obj *note = obj_new(OBJ_OBJECT);
        obj_set(note, "method", v_str("Runtime.executionContextCreated"));
        Obj *params_o = obj_new(OBJ_OBJECT), *ctx = obj_new(OBJ_OBJECT);
        obj_set(ctx, "id", v_num(1)); obj_set(ctx, "origin", v_str("")); obj_set(ctx, "name", v_str(""));
        obj_set(params_o, "context", v_obj(ctx)); obj_set(note, "params", v_obj(params_o));
        Value nv = v_obj(note);
        ninsp_emit(vm, sess, "inspectorNotification", 1, &nv);
    }
}
static Value ninsp_session_method(VM *vm, Value thisv, int argc, Value *argv, const char *name, double mode) {
    if (thisv.t != V_OBJ || !thisv.u.o) {
        ninsp_throw(vm, "The \"this\" value must be an inspector Session", "ERR_INVALID_THIS"); return v_undef();
    }
    if (!strcmp(name, "connect")) {
        if (ninsp_is_connected(vm, thisv)) {
            ninsp_throw(vm, "The inspector session is already connected", "ERR_INSPECTOR_ALREADY_CONNECTED");
            return v_undef();
        }
        thisv.u.o->helper_kind = 14601; thisv.u.o->helper_state = 1;
        return v_undef();
    }
    if (!strcmp(name, "connectToMainThread")) {
        ninsp_throw(vm, "Current thread is not a worker", "ERR_INSPECTOR_NOT_WORKER");
        return v_undef();
    }
    if (!strcmp(name, "disconnect")) {
        int was = ninsp_is_connected(vm, thisv);
        thisv.u.o->helper_kind = 14601; thisv.u.o->helper_state = 0;
        if (was) ninsp_emit(vm, thisv, "disconnect", 0, NULL);
        return v_undef();
    }
    if (!strcmp(name, "post")) {
        int promises = (mode >= 14603 && mode < 14604);
        char *method = ninsp_arg_str(vm, argc, argv, 0);
        if (vm_stopped(vm)) { free(method); return v_undef(); }
        Value params = argc > 1 ? argv[1] : v_undef();
        if (params.t != V_OBJ && params.t != V_UNDEF && params.t != V_NULL) params = v_undef();
        Value cb = v_undef();
        if (!promises) {
            for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) cb = argv[i];
        }
        if (!ninsp_is_connected(vm, thisv)) {
            Value err = ninsp_error_value(vm, "ERR_INSPECTOR_NOT_CONNECTED", "Session is not connected");
            free(method);
            if (promises) {
                Obj *p = promise_new(vm); promise_settle(vm, p, 2, err); return v_obj(p);
            }
            vm->thrown = err; vm->throwing = 1;
            return v_undef();
        }
        Obj *p = NULL;
        if (promises) { p = promise_new(vm); }
        Obj *d = obj_new(OBJ_OBJECT);
        obj_set(d, "session", thisv); obj_set(d, "method", v_str(method));
        obj_set(d, "params", params); obj_set(d, "cb", cb);
        if (p) obj_set(d, "promise", v_obj(p));
        task_push_fn(vm, modx_fn(vm, "inspPost", 14620, v_obj(d)), 0, NULL);
        free(method);
        if (p) return v_obj(p);
        return v_undef();
    }
    return v_undef();
}
static Obj *ninsp_make_console(VM *vm) {
    Obj *c = obj_new(OBJ_OBJECT);
    const char *ms[] = {"debug","error","info","log","warn","dir","dirxml","table","trace","group","groupCollapsed","groupEnd","clear","count","countReset","assert","profile","profileEnd","time","timeLog","timeEnd","timeStamp","context",NULL};
    for (int i = 0; ms[i]; i++) {
        Value f = modx_fn(vm, ms[i], 14610, v_undef());
        obj_set(c, ms[i], f);
    }
    return c;
}
static Value ninsp_console_call(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    (void)thisv; (void)argc; (void)argv;
    if (!strcmp(name, "context")) return v_obj(ninsp_make_console(vm));
    /* inspector.console reports to attached inspector sessions rather than
     * writing to stdout; with no attached debugger it is intentionally quiet. */
    return v_undef();
}
static Obj *ninsp_make_network(VM *vm) {
    Obj *n = obj_new(OBJ_OBJECT);
    const char *ms[] = {"requestWillBeSent","responseReceived","loadingFinished","loadingFailed","dataSent","dataReceived",NULL};
    for (int i = 0; ms[i]; i++) obj_set(n, ms[i], modx_fn(vm, ms[i], 14611, v_undef()));
    return n;
}
static Obj *ninsp_make_resources(VM *vm) {
    Obj *r = obj_new(OBJ_OBJECT);
    Obj *st = obj_new(OBJ_OBJECT); st->proto = NULL; st->proto_is_null_explicit = 1;
    r->helper_items = v_obj(st);
    obj_set(r, "put", modx_fn(vm, "put", 14612, v_undef()));
    return r;
}
static Obj *ninsp_make_module(VM *vm, int promises) {
    Obj *m = obj_new(OBJ_OBJECT); if (vm->object_proto) m->proto = vm->object_proto;
    if (!promises) {
        modn_def(m, "open", 14600);
        modn_def(m, "close", 14600);
        modn_def(m, "url", 14600);
        modn_def(m, "waitForDebugger", 14600);
        obj_set(m, "console", v_obj(ninsp_make_console(vm)));
    } else {
        modn_def(m, "open", 14600);
        modn_def(m, "close", 14600);
        modn_def(m, "url", 14600);
        modn_def(m, "waitForDebugger", 14600);
        obj_set(m, "console", v_obj(ninsp_make_console(vm)));
    }
    Value ctor = ninsp_ctor_fn(vm, "Session", 14601);
    Obj *proto = promises ? ninsp_psession_proto(vm) : ninsp_session_proto(vm);
    obj_set(ctor.u.o, "prototype", v_obj(proto));
    obj_set(proto, "constructor", ctor);
    obj_set(m, "Session", ctor);
    obj_set(m, "Network", v_obj(ninsp_make_network(vm)));
    obj_set(m, "NetworkResources", v_obj(ninsp_make_resources(vm)));
    return m;
}
static Value ninsp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    const char *nm = name ? name : "";
    if (mode >= 14620 && mode < 14621) {
        Value data = modx_fn_data(vm, fn);
        ninsp_run_post(vm, data);
        return v_undef();
    }
    if (mode >= 14612 && mode < 14613) {
        if (argc >= 1 && thisv.t == V_OBJ && thisv.u.o) {
            Value st = (thisv.u.o->helper_items.t == V_OBJ) ? thisv.u.o->helper_items : v_undef();
            if (st.t == V_OBJ && st.u.o) {
                Value key = value_to_string(vm, argv[0]);
                if (!vm_stopped(vm)) {
                    char *ks = value_to_cstring(vm, key);
                    if (ks) obj_set(st.u.o, ks, argc > 1 ? argv[1] : v_undef());
                    free(ks);
                }
            }
        }
        return v_undef();
    }
    if (mode >= 14611 && mode < 14612) return v_undef();
    if (mode >= 14610 && mode < 14611) return ninsp_console_call(vm, thisv, argc, argv, nm);
    if (mode >= 14603 && mode < 14604) return ninsp_session_method(vm, thisv, argc, argv, nm, mode);
    if (mode >= 14602 && mode < 14603) return ninsp_session_method(vm, thisv, argc, argv, nm, mode);
    if (mode >= 14601 && mode < 14602) {
        int promises = 0;
        if (thisv.t == V_OBJ && thisv.u.o && thisv.u.o->proto == ninsp_psession_proto(vm)) promises = 1;
        return ninsp_new_session(vm, promises);
    }
    if (mode >= 14600 && mode < 14601) {
        if (!strcmp(nm, "[nodejs.dispose]")) { ninsp_open = 0; return v_undef(); }
        if (!strcmp(nm, "open")) {
            int port = 9229; char host[128] = "127.0.0.1";
            if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) {
                double n = argv[0].t == V_NUM ? argv[0].u.n : -1;
                if (argv[0].t != V_NUM || n < 0 || n > 65535) {
                    modn_throw_code(vm, "RangeError", "ERR_SOCKET_BAD_PORT", "Port should be >= 0 and < 65536. Received type number.");
                    return v_undef();
                }
                port = (int)n;
            }
            if (argc > 1 && argv[1].t == V_STR && argv[1].u.s && argv[1].u.s[0]) {
                snprintf(host, sizeof(host), "%s", argv[1].u.s);
            }
            ninsp_open = 1; ninsp_port = port; snprintf(ninsp_host, sizeof(ninsp_host), "%s", host);
            Obj *d = obj_new(OBJ_OBJECT); d->proto = NULL; d->proto_is_null_explicit = 1;
            Value disp = modx_fn(vm, "[nodejs.dispose]", 14600, v_undef());
            Value sym = v_undef();
            Value symctor = env_get(vm->global, "Symbol");
            if (symctor.t == V_OBJ && symctor.u.o) {
                Value sfor = get_property(vm, symctor, "for");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else if (value_is_callable_value(sfor)) {
                    Value arg = v_str("nodejs.dispose");
                    sym = call_value(vm, sfor, symctor, 1, &arg);
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sym = v_undef(); }
                }
            }
            if (sym.t == V_OBJ && sym.u.o && sym.u.o->type == OBJ_SYMBOL) {
                char *key = value_to_property_key(vm, sym);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else obj_define_data(d, key, disp, 0, 0, 0);
                free(key);
            }
            return v_obj(d);
        }
        if (!strcmp(nm, "close")) { ninsp_open = 0; return v_undef(); }
        if (!strcmp(nm, "url")) {
            if (!ninsp_open) return v_undef();
            char out[512]; snprintf(out, sizeof(out), "ws://%s:%d/%s", ninsp_host, ninsp_port, ninsp_uuid);
            return v_str(out);
        }
        if (!strcmp(nm, "waitForDebugger")) return v_undef();
    }
    return v_undef();
}
