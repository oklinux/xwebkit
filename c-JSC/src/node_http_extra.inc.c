/* c-JSC Node http extras: real STATUS_CODES/METHODS/header validation,
 * Agent/OutgoingMessage/constructors and _http_* internal modules. */
static Obj *mhe_out_proto(VM *vm);
static Obj *mhe_agent_proto(VM *vm);
static Obj *mhe_http_parser_proto(VM *vm);

static void mhe_throw(VM *vm, const char *code, const char *fmt, const char *arg) {
    char msg[512];
    snprintf(msg, sizeof(msg), fmt, arg ? arg : "");
    modn_throw_code(vm, "TypeError", code, msg);
}
static char *mhe_str(VM *vm, Value v) {
    Value sv = value_to_string(vm, v);
    if (vm_stopped(vm)) return xstrdup("");
    char *s = value_to_cstring(vm, sv);
    return s ? s : xstrdup("");
}
static int mhe_is_token(const char *s) {
    if (!s || !*s) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) continue;
        if (strchr("!#$%&'*+-.^_`|~", (int)c)) continue;
        return 0;
    }
    return 1;
}
static int mhe_invalid_header_char(const char *s) {
    if (!s) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        if (c == 0x09 || (c >= 0x20 && c != 0x7f)) continue;
        return 1;
    }
    return 0;
}
static void mhe_validate_name(VM *vm, Value v) {
    int not_str = (v.t != V_STR);
    char *s = mhe_str(vm, v);
    if (vm_stopped(vm)) { free(s); return; }
    if (not_str || !mhe_is_token(s)) {
        char a[400]; snprintf(a, sizeof(a), "\"%s\"", s);
        mhe_throw(vm, "ERR_INVALID_HTTP_TOKEN", "Header name must be a valid HTTP token [%s]", a);
    }
    free(s);
}
static void mhe_validate_value_str(VM *vm, const char *name, Value v) {
    if (v.t == V_UNDEF) {
        char a[400]; snprintf(a, sizeof(a), "%s", name);
        char msg[512]; snprintf(msg, sizeof(msg), "Invalid value \"undefined\" for header \"%s\"", a);
        modn_throw_code(vm, "TypeError", "ERR_HTTP_INVALID_HEADER_VALUE", msg);
        return;
    }
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < v.u.o->len && !vm_stopped(vm); i++) mhe_validate_value_str(vm, name, v.u.o->items[i]);
        return;
    }
    char *s = mhe_str(vm, v);
    if (vm_stopped(vm)) { free(s); return; }
    if (mhe_invalid_header_char(s)) {
        char a[400]; snprintf(a, sizeof(a), "\"%s\"", name);
        mhe_throw(vm, "ERR_INVALID_CHAR", "Invalid character in header content [%s]", a);
    }
    free(s);
}
static void mhe_validate_value(VM *vm, Value namev, Value valv) {
    mhe_validate_name(vm, namev);
    if (vm_stopped(vm)) return;
    char *name = mhe_str(vm, namev);
    if (!vm_stopped(vm)) mhe_validate_value_str(vm, name, valv);
    free(name);
}
static Value mhe_symbol(VM *vm, const char *desc) {
    Obj *sym = obj_new(OBJ_SYMBOL);
    sym->name = xstrdup(desc);
    sym->proto = vm->symbol_proto;
    sym->symbol_has_desc = 1;
    symbol_assign_key(vm, sym);
    return v_obj(sym);
}
static Obj *mhe_ctor(const char *name, double mode, Obj *proto) {
    Value fv = modn_new_fn(name, mode);
    Obj *f = fv.t == V_OBJ ? fv.u.o : NULL;
    if (!f || !proto) return f;
    obj_set(f, "prototype", v_obj(proto));
    Prop *pp = obj_find_prop(f, "prototype");
    if (pp) { pp->enumerable = 0; pp->writable = 0; }
    obj_set(proto, "constructor", v_obj(f));
    Prop *cp = obj_find_prop(proto, "constructor");
    if (cp) cp->enumerable = 0;
    return f;
}
static void mhe_def_m(Obj *proto, const char *name, double mode) {
    modn_def(proto, name, mode);
    Prop *p = obj_find_prop(proto, name);
    if (p) p->enumerable = 0;
}
static Obj *mhe_make_null_map(void) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = NULL; o->proto_is_null_explicit = 1;
    return o;
}
/* ---------- Agent ---------- */
static Value mhe_make_agent(VM *vm, Value options) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mhe_agent_proto(vm);
    Obj *opts = mhe_make_null_map();
    int have_opt = options.t == V_OBJ && options.u.o && !value_is_callable_value(options);
    if (have_opt) {
        for (Prop *p = options.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001') continue;
            Value pv = get_property(vm, options, p->key);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            if (pv.t == V_UNDEF) continue;
            obj_set(opts, p->key, pv);
        }
    }
    if (!obj_find_prop(opts, "noDelay")) obj_set(opts, "noDelay", v_bool(1));
    if (!obj_find_prop(opts, "path")) obj_set(opts, "path", v_null());
    obj_set(o, "_events", v_obj(mhe_make_null_map()));
    obj_set(o, "_eventsCount", v_num(0));
    obj_set(o, "_maxListeners", v_undef());
    obj_set(o, "options", v_obj(opts));
    double defport = 80;
    if (have_opt) { Value v = get_property(vm, options, "defaultPort"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); } else if (v.t == V_NUM) defport = v.u.n; }
    obj_set(o, "defaultPort", v_num(defport));
    Value proto = have_opt ? get_property(vm, options, "protocol") : v_undef();
    if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); proto = v_undef(); }
    obj_set(o, "protocol", (proto.t == V_STR && proto.u.s) ? proto : v_str("http:"));
    obj_set(o, "requests", v_obj(mhe_make_null_map()));
    obj_set(o, "sockets", v_obj(mhe_make_null_map()));
    obj_set(o, "freeSockets", v_obj(mhe_make_null_map()));
    double v_keepalive = 0, v_msecs = 1000, v_maxs = 0, v_maxfree = 256, v_maxtotal = 0;
    int inf_max = 1, inf_total = 1;
    Value sched = v_str("lifo");
    if (have_opt) {
        Value v = get_property(vm, options, "keepAlive"); if (!vm_stopped(vm) && v.t == V_BOOL) v_keepalive = v.u.b;
        v = get_property(vm, options, "keepAliveMsecs"); if (!vm_stopped(vm) && v.t == V_NUM) v_msecs = v.u.n;
        v = get_property(vm, options, "maxSockets"); if (!vm_stopped(vm) && v.t == V_NUM) { v_maxs = v.u.n; inf_max = 0; } else if (!vm_stopped(vm) && v.t == V_STR && !strcmp(v.u.s ? v.u.s : "", "Infinity")) { inf_max = 1; }
        v = get_property(vm, options, "maxFreeSockets"); if (!vm_stopped(vm) && v.t == V_NUM) v_maxfree = v.u.n;
        v = get_property(vm, options, "maxTotalSockets"); if (!vm_stopped(vm) && v.t == V_NUM) { v_maxtotal = v.u.n; inf_total = 0; }
        v = get_property(vm, options, "scheduling"); if (!vm_stopped(vm) && v.t == V_STR && v.u.s && (!strcmp(v.u.s, "lifo") || !strcmp(v.u.s, "fifo"))) sched = v_str(v.u.s);
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
    }
    obj_set(o, "keepAliveMsecs", v_num(v_msecs));
    obj_set(o, "keepAlive", v_bool(v_keepalive != 0));
    obj_set(o, "maxSockets", inf_max ? v_num(INFINITY) : v_num(v_maxs));
    obj_set(o, "maxFreeSockets", v_num(v_maxfree));
    obj_set(o, "scheduling", sched);
    obj_set(o, "maxTotalSockets", inf_total ? v_num(INFINITY) : v_num(v_maxtotal));
    obj_set(o, "totalSocketCount", v_num(0));
    obj_set(o, "agentKeepAliveTimeoutBuffer", v_num(1000));
    return v_obj(o);
}
static Obj *mhe_agent_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    mhe_def_m(proto, "createConnection", 14504);
    mhe_def_m(proto, "getName", 14504);
    mhe_def_m(proto, "addRequest", 14504);
    mhe_def_m(proto, "createSocket", 14504);
    mhe_def_m(proto, "removeSocket", 14504);
    mhe_def_m(proto, "keepSocketAlive", 14504);
    mhe_def_m(proto, "reuseSocket", 14504);
    mhe_def_m(proto, "destroy", 14504);
    return proto;
}
static Value mhe_agent_method(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (!strcmp(nm, "getName")) {
        Value opts = argc > 0 ? argv[0] : v_undef();
        const char *host = "localhost", *local = "", *family = "";
        double port = 0; int has_port = 0;
        char *hs = NULL, *ls = NULL, *fs = NULL;
        if (opts.t == V_OBJ && opts.u.o) {
            Value v = get_property(vm, opts, "host"); if (!vm_stopped(vm) && v.t == V_STR && v.u.s) host = v.u.s;
            v = get_property(vm, opts, "port"); if (!vm_stopped(vm) && v.t == V_NUM) { port = v.u.n; has_port = 1; }
            v = get_property(vm, opts, "localAddress"); if (!vm_stopped(vm) && v.t == V_STR && v.u.s) local = v.u.s;
            v = get_property(vm, opts, "family"); if (!vm_stopped(vm) && (v.t == V_NUM || v.t == V_STR) && v.t != V_NULL) { fs = mhe_str(vm, v); family = fs ? fs : ""; }
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
        }
        hs = xstrdup(host); ls = xstrdup(local);
        char out[512];
        if (has_port) snprintf(out, sizeof(out), "%s:%.0f:%s:%s", hs, port, ls, family);
        else snprintf(out, sizeof(out), "%s::%s:%s", hs, ls, family);
        size_t ol = strlen(out);
        if (ol > 0 && out[ol - 1] == ':' && !(family && family[0])) out[ol - 1] = 0;
        free(hs); free(ls); free(fs);
        return v_str(out);
    }
    if (!strcmp(nm, "createConnection") || !strcmp(nm, "createSocket")) {
        Value opts = argc > 0 ? argv[0] : v_undef();
        Value cb = v_undef();
        if (!strcmp(nm, "createSocket")) { if (argc > 2 && value_is_callable_value(argv[2])) cb = argv[2]; }
        else { if (argc > 1 && value_is_callable_value(argv[1])) cb = argv[1]; }
        const char *host = "localhost"; double port = 80;
        if (opts.t == V_OBJ && opts.u.o) {
            Value v = get_property(vm, opts, "host"); if (!vm_stopped(vm) && v.t == V_STR && v.u.s) host = v.u.s;
            v = get_property(vm, opts, "hostname"); if (!vm_stopped(vm) && v.t == V_STR && v.u.s) host = v.u.s;
            v = get_property(vm, opts, "port"); if (!vm_stopped(vm) && v.t == V_NUM) port = v.u.n;
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
        }
        Value netm = mod_node_builtin_exports(vm, "net");
        Value sock = v_undef();
        if (netm.t == V_OBJ && netm.u.o) {
            Value fn = get_property(vm, netm, "connect");
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            if (value_is_callable_value(fn)) {
                Value a[3]; a[0] = v_num(port); a[1] = v_str(host); a[2] = cb;
                sock = call_value(vm, fn, netm, 3, a);
            }
        }
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
        if (!strcmp(nm, "createSocket") && value_is_callable_value(cb) && sock.t == V_OBJ) {
            Value a[2] = { v_null(), sock };
            call_value(vm, cb, v_undef(), 2, a);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
        }
        return sock;
    }
    if (!strcmp(nm, "addRequest")) {
        Value req = argc > 0 ? argv[0] : v_undef();
        Value opts = argc > 1 ? argv[1] : v_undef();
        Value fn = get_property(vm, thisv, "createConnection");
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
        Value sock = v_undef();
        if (value_is_callable_value(fn)) sock = call_value(vm, fn, thisv, opts.t == V_UNDEF ? 0 : 1, &opts);
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
        if (req.t == V_OBJ && req.u.o) {
            obj_set(req.u.o, "socket", sock);
            if (sock.t == V_OBJ) http_emit(vm, req, "socket", 1, &sock);
        }
        return v_undef();
    }
    if (!strcmp(nm, "removeSocket")) {
        Value opts = argc > 1 ? argv[1] : v_undef();
        Value nv = get_property(vm, thisv, "getName");
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
        if (value_is_callable_value(nv)) {
            Value k = call_value(vm, nv, thisv, opts.t == V_UNDEF ? 0 : 1, &opts);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            else if (k.t == V_STR && k.u.s) {
                Value sk = get_property(vm, thisv, "sockets");
                if (!vm_stopped(vm) && sk.t == V_OBJ && sk.u.o) {
                    Prop **pp = &sk.u.o->props;
                    while (*pp) { if ((*pp)->key && !strcmp((*pp)->key, k.u.s)) { *pp = (*pp)->next; break; } pp = &(*pp)->next; }
                }
                if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            }
        }
        return v_undef();
    }
    if (!strcmp(nm, "keepSocketAlive")) {
        Value sock = argc > 0 ? argv[0] : v_undef();
        if (sock.t == V_OBJ && sock.u.o) {
            Value sk = get_property(vm, sock, "setKeepAlive");
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            if (value_is_callable_value(sk)) {
                Value ka = get_property(vm, thisv, "keepAlive"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
                Value ms = get_property(vm, thisv, "keepAliveMsecs"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
                Value a[2] = { ka, ms };
                call_value(vm, sk, sock, 2, a);
                if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            }
        }
        return v_bool(1);
    }
    if (!strcmp(nm, "reuseSocket")) {
        Value sock = argc > 0 ? argv[0] : v_undef();
        Value req = argc > 1 ? argv[1] : v_undef();
        if (req.t == V_OBJ && sock.t == V_OBJ) http_emit(vm, req, "socket", 1, &sock);
        return v_undef();
    }
    if (!strcmp(nm, "destroy")) {
        for (const char *key = "sockets"; key; key = !strcmp(key, "sockets") ? "freeSockets" : NULL) {
            Value map = get_property(vm, thisv, key);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            if (map.t == V_OBJ && map.u.o) {
                for (Prop *p = map.u.o->props; p; p = p->next) {
                    if (!p->key || p->key[0] == '\001' || p->val.t != V_OBJ) continue;
                    Obj *arr = p->val.u.o;
                    if (arr->type == OBJ_ARRAY) for (int i = 0; i < arr->len; i++) if (arr->items[i].t == V_OBJ) {
                        Value dm = get_property(vm, arr->items[i], "destroy");
                        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
                        if (value_is_callable_value(dm)) { call_value(vm, dm, arr->items[i], 0, NULL); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); } }
                    }
                }
            }
        }
        return v_undef();
    }
    return v_undef();
}
/* ---------- OutgoingMessage ---------- */
static Obj *mhe_out_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    const char *ms[] = {"_renderHeaders","cork","uncork","setTimeout","destroy","_send","_writeRaw","_storeHeader",
        "setHeader","setHeaders","appendHeader","getHeader","getHeaderNames","getRawHeaderNames","getHeaders","hasHeader",
        "removeHeader","_implicitHeader","write","addTrailers","end","_finish","_flush","_flushOutput","flushHeaders","pipe",NULL};
    for (int i = 0; ms[i]; i++) mhe_def_m(proto, ms[i], 14506);
    obj_define_accessor(proto, "headersSent", modn_new_fn("get headersSent", 14506), v_undef());
    obj_define_accessor(proto, "writableEnded", modn_new_fn("get writableEnded", 14506), v_undef());
    return proto;
}
static Value mhe_make_outgoing(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mhe_out_proto(vm);
    obj_set(o, "\001http_kind", v_str("out"));
    obj_set(o, "outputData", v_null());
    obj_set(o, "outputSize", v_num(0));
    obj_set(o, "writable", v_bool(1));
    obj_set(o, "destroyed", v_bool(0));
    obj_set(o, "_last", v_bool(0));
    obj_set(o, "chunkedEncoding", v_bool(0));
    obj_set(o, "shouldKeepAlive", v_bool(1));
    obj_set(o, "maxRequestsOnConnectionReached", v_bool(0));
    obj_set(o, "_defaultKeepAlive", v_bool(1));
    obj_set(o, "useChunkedEncodingByDefault", v_bool(1));
    obj_set(o, "sendDate", v_bool(1));
    obj_set(o, "_removedConnection", v_bool(0));
    obj_set(o, "_removedContLen", v_bool(0));
    obj_set(o, "_removedTE", v_bool(0));
    obj_set(o, "strictContentLength", v_bool(0));
    obj_set(o, "_contentLength", v_null());
    obj_set(o, "_hasBody", v_bool(1));
    obj_set(o, "_trailer", v_str(""));
    obj_set(o, "finished", v_bool(0));
    obj_set(o, "_headerSent", v_bool(0));
    obj_set(o, "_closed", v_bool(0));
    obj_set(o, "_header", v_null());
    obj_set(o, "_keepAliveTimeout", v_num(0));
    obj_set(o, "_onPendingData", v_null());
    obj_set(o, "\001headers", v_obj(mhe_make_null_map()));
    obj_set(o, "\001body", v_obj(obj_new(OBJ_OBJECT)));
    return v_obj(o);
}
static Value mhe_outgoing_method(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    if (!strcmp(nm, "get headersSent")) {
        Value v = get_property(vm, thisv, "_headerSent");
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_bool(0); }
        return v_bool(v.t == V_BOOL && v.u.b);
    }
    if (!strcmp(nm, "get writableEnded")) {
        Value v = get_property(vm, thisv, "finished");
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_bool(0); }
        return v_bool(v.t == V_BOOL && v.u.b);
    }
    if (!strcmp(nm, "setHeader") || !strcmp(nm, "appendHeader")) {
        if (argc < 1) { mhe_validate_name(vm, v_undef()); return thisv; }
        mhe_validate_value(vm, argv[0], argc > 1 ? argv[1] : v_undef());
        if (vm_stopped(vm)) return thisv;
        char *key = mhe_str(vm, argv[0]);
        char *lc = http_lc_trim(key, strlen(key)); free(key);
        Value hv = get_property(vm, thisv, "\001headers");
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); free(lc); return thisv; }
        if (hv.t != V_OBJ || !hv.u.o) { hv = v_obj(mhe_make_null_map()); obj_set(thisv.u.o, "\001headers", hv); }
        Value prev = get_property(vm, hv, lc);
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); free(lc); return thisv; }
        if (!strcmp(nm, "appendHeader") && prev.t != V_UNDEF) {
            Value val = argc > 1 ? argv[1] : v_undef();
            if (prev.t == V_OBJ && prev.u.o && prev.u.o->type == OBJ_ARRAY) {
                array_push_raw(prev.u.o, val);
            } else {
                Obj *arr = obj_new(OBJ_ARRAY);
                array_push_raw(arr, prev); array_push_raw(arr, val);
                obj_set(hv.u.o, lc, v_obj(arr));
            }
        } else obj_set(hv.u.o, lc, argc > 1 ? argv[1] : v_undef());
        free(lc);
        return thisv;
    }
    if (!strcmp(nm, "getHeader")) {
        char *key = argc > 0 ? mhe_str(vm, argv[0]) : xstrdup("");
        char *lc = http_lc_trim(key, strlen(key)); free(key);
        Value hv = get_property(vm, thisv, "\001headers");
        Value r = (hv.t == V_OBJ) ? get_property(vm, hv, lc) : v_undef();
        free(lc); return r;
    }
    if (!strcmp(nm, "getHeaders")) {
        Value hv = get_property(vm, thisv, "\001headers");
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_obj(obj_new(OBJ_OBJECT)); }
        Obj *o = obj_new(OBJ_OBJECT); o->proto = NULL; o->proto_is_null_explicit = 1;
        Obj *src = (hv.t == V_OBJ) ? hv.u.o : NULL;
        if (src) for (Prop *p = src->props; p; p = p->next) if (p->key && p->key[0] != '\001') obj_set(o, p->key, p->val);
        return v_obj(o);
    }
    if (!strcmp(nm, "getHeaderNames")) {
        Obj *a = obj_new(OBJ_ARRAY);
        Value hv = get_property(vm, thisv, "\001headers");
        if (hv.t == V_OBJ && hv.u.o) for (Prop *p = hv.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') array_push_raw(a, v_str(p->key));
        return v_obj(a);
    }
    if (!strcmp(nm, "getRawHeaderNames")) {
        Obj *a = obj_new(OBJ_ARRAY);
        Value hv = get_property(vm, thisv, "\001headers");
        if (hv.t == V_OBJ && hv.u.o) for (Prop *p = hv.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') array_push_raw(a, v_str(p->key));
        return v_obj(a);
    }
    if (!strcmp(nm, "hasHeader")) {
        char *key = argc > 0 ? mhe_str(vm, argv[0]) : xstrdup("");
        char *lc = http_lc_trim(key, strlen(key)); free(key);
        Value hv = get_property(vm, thisv, "\001headers");
        Value r = (hv.t == V_OBJ) ? get_property(vm, hv, lc) : v_undef();
        free(lc); return v_bool(r.t != V_UNDEF);
    }
    if (!strcmp(nm, "removeHeader")) {
        Value hv = get_property(vm, thisv, "\001headers");
        if (hv.t == V_OBJ && hv.u.o) {
            char *key = argc > 0 ? mhe_str(vm, argv[0]) : xstrdup("");
            char *lc = http_lc_trim(key, strlen(key)); free(key);
            Prop **pp = &hv.u.o->props;
            while (*pp) { if ((*pp)->key && !strcmp((*pp)->key, lc)) { *pp = (*pp)->next; break; } pp = &(*pp)->next; }
            free(lc);
        }
        return v_undef();
    }
    if (!strcmp(nm, "setHeaders")) {
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            for (Prop *p = argv[0].u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') {
                Value a[2] = { v_str(p->key), p->val };
                mhe_outgoing_method(vm, thisv, 2, a, "setHeader");
                if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); break; }
            }
        }
        return thisv;
    }
    if (!strcmp(nm, "write")) {
        if (argc > 0) {
            Value bv = get_property(vm, thisv, "\001body");
            if (bv.t == V_OBJ && bv.u.o) {
                Buf b; buf_init(&b);
                Value dv = get_property(vm, bv, "\001data");
                if (dv.t == V_OBJ) { unsigned char *p = NULL; int n = 0; if (modb_get_ta_bytes(vm, dv, &p, &n)) { if (n > 0) buf_append_n(&b, (const char *)p, (size_t)n); free(p); } }
                http_bytes(vm, argv[0], &b);
                Value bufv = http_buf_val(vm, b.data ? b.data : "", (int)b.len);
                obj_set(bv.u.o, "\001data", bufv); obj_set(bv.u.o, "\001len", v_num((double)b.len));
                free(b.data);
            }
        }
        for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) {
            Value z = v_null(); call_value(vm, argv[i], v_undef(), 1, &z);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); break; }
        }
        return v_bool(1);
    }
    if (!strcmp(nm, "end")) {
        obj_set(thisv.u.o, "finished", v_bool(1));
        obj_set(thisv.u.o, "writableEnded", v_bool(1));
        obj_set(thisv.u.o, "writableFinished", v_bool(1));
        http_emit(vm, thisv, "finish", 0, NULL);
        for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) {
            call_value(vm, argv[i], v_undef(), 0, NULL);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); break; }
        }
        return thisv;
    }
    if (!strcmp(nm, "destroy")) {
        obj_set(thisv.u.o, "destroyed", v_bool(1));
        obj_set(thisv.u.o, "writable", v_bool(0));
        obj_set(thisv.u.o, "writableEnded", v_bool(1));
        if (argc > 0 && argv[0].t == V_OBJ) http_emit(vm, thisv, "error", 1, &argv[0]);
        else http_emit(vm, thisv, "close", 0, NULL);
        return thisv;
    }
    if (!strcmp(nm, "addTrailers") || !strcmp(nm, "flushHeaders") || !strcmp(nm, "cork") || !strcmp(nm, "uncork") ||
        !strcmp(nm, "setTimeout") || !strcmp(nm, "_renderHeaders") || !strcmp(nm, "_send") || !strcmp(nm, "_writeRaw") ||
        !strcmp(nm, "_storeHeader") || !strcmp(nm, "_implicitHeader") || !strcmp(nm, "_finish") || !strcmp(nm, "_flush") ||
        !strcmp(nm, "_flushOutput") || !strcmp(nm, "pipe")) {
        if (!strcmp(nm, "_renderHeaders") || !strcmp(nm, "_header")) return get_property(vm, thisv, "_headers");
        if (!strcmp(nm, "flushHeaders")) obj_set(thisv.u.o, "headersSent", v_bool(1));
        return thisv;
    }
    return v_undef();
}
/* ---------- IncomingMessage helpers ---------- */
static Value mhe_incoming_method(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    if (!strcmp(nm, "_addHeaderLine") || !strcmp(nm, "_addHeaderLines")) {
        if (!strcmp(nm, "_addHeaderLine")) {
            Value f = argc > 0 ? argv[0] : v_undef(), val = argc > 1 ? argv[1] : v_undef();
            Value dest = argc > 2 ? argv[2] : v_undef();
            Value hv = dest.t == V_OBJ ? dest : get_property(vm, thisv, "headers");
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_undef(); }
            if (hv.t != V_OBJ || !hv.u.o) { hv = v_obj(obj_new(OBJ_OBJECT)); obj_set(thisv.u.o, "headers", hv); }
            char *fk = mhe_str(vm, f), *str = mhe_str(vm, f);
            char *lc = http_lc_trim(str, strlen(str)); free(str);
            Value prev = get_property(vm, hv, lc);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); free(fk); free(lc); return v_undef(); }
            if (prev.t != V_UNDEF) {
                if (!strcmp(lc, "set-cookie")) { Value arr = v_obj(obj_new(OBJ_ARRAY)); array_push_raw(arr.u.o, prev); array_push_raw(arr.u.o, val); obj_set(hv.u.o, lc, arr); }
                else { char *p1 = mhe_str(vm, prev), *p2 = mhe_str(vm, val); char *comb = xmalloc(strlen(p1)+strlen(p2)+3); sprintf(comb, "%s, %s", p1, p2); obj_set(hv.u.o, lc, v_str(comb)); free(p1); free(p2); free(comb); }
            } else obj_set(hv.u.o, lc, val);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            free(fk); free(lc);
            return v_undef();
        }
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_ARRAY) {
            Obj *a = argv[0].u.o;
            for (int i = 0; i + 1 < a->len; i += 2) {
                Value p[2] = { a->items[i], a->items[i+1] };
                mhe_incoming_method(vm, thisv, 2, p, "_addHeaderLine");
                if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); break; }
            }
        }
        return v_undef();
    }
    if (!strcmp(nm, "_addHeaderLineDistinct")) {
        if (argc > 0) { char *f = mhe_str(vm, argv[0]); char *lc = http_lc_trim(f, strlen(f)); free(f);
            Value hv = get_property(vm, thisv, "headers");
            int has = (hv.t == V_OBJ && get_property(vm, hv, lc).t != V_UNDEF); free(lc);
            if (!has && argc > 1) { Value p[2] = { argv[0], argv[1] }; return mhe_incoming_method(vm, thisv, 2, p, "_addHeaderLine"); }
        }
        return v_undef();
    }
    if (!strcmp(nm, "setTimeout")) return thisv;
    if (!strcmp(nm, "_destroy")) { obj_set(thisv.u.o, "destroyed", v_bool(1)); return v_undef(); }
    if (!strcmp(nm, "_read")) { obj_set(thisv.u.o, "readable", v_bool(1)); return v_undef(); }
    if (!strcmp(nm, "_dump")) { obj_set(thisv.u.o, "_dumped", v_bool(1)); return thisv; }
    return v_undef();
}
/* ---------- internal helper functions ---------- */
static Value mhe_internal_fn(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (!strcmp(nm, "_checkIsHttpToken")) {
        char *s = argc > 0 ? mhe_str(vm, argv[0]) : xstrdup("");
        int ok = mhe_is_token(s); free(s); return v_bool(ok);
    }
    if (!strcmp(nm, "_checkInvalidHeaderChar")) {
        char *s = argc > 0 ? mhe_str(vm, argv[0]) : xstrdup("");
        int bad = mhe_invalid_header_char(s); free(s); return v_bool(bad);
    }
    if (!strcmp(nm, "isLenient")) return v_bool(0);
    if (!strcmp(nm, "parseUniqueHeadersOption")) {
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) return v_null();
        Obj *a = argv[0].u.o;
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; i < a->len; i++) {
            char *s = mhe_str(vm, a->items[i]);
            char *lc = http_lc_trim(s, strlen(s)); free(s);
            array_push_raw(arr, v_str(lc)); free(lc);
        }
        Value setctor = env_get(vm->global, "Set");
        if (setctor.t == V_OBJ && value_is_callable_value(setctor)) {
            Value av = v_obj(arr);
            Value r = call_value(vm, setctor, v_undef(), 1, &av);
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_null(); }
            return r;
        }
        return v_obj(arr);
    }
    if (!strcmp(nm, "hasPendingRead")) {
        if (argc < 1) return v_undef();
        if (argv[0].t != V_OBJ || !argv[0].u.o) return v_bool(0);
        Value con = get_property(vm, argv[0], "connecting");
        if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_bool(0); }
        if (con.t != V_UNDEF && (con.t != V_BOOL || con.u.b)) return v_bool(0);
        return v_bool(0);
    }
    if (!strcmp(nm, "readStart")) {
        if (argc > 0 && argv[0].t == V_OBJ) {
            Value r = get_property(vm, argv[0], "resume");
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            if (value_is_callable_value(r)) { call_value(vm, r, argv[0], 0, NULL); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); } }
        }
        return v_undef();
    }
    if (!strcmp(nm, "readStop")) {
        if (argc > 0 && argv[0].t == V_OBJ) {
            Value r = get_property(vm, argv[0], "pause");
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            if (value_is_callable_value(r)) { call_value(vm, r, argv[0], 0, NULL); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); } }
        }
        return v_undef();
    }
    if (!strcmp(nm, "freeParser")) {
        if (argc > 0 && argv[0].t == V_OBJ) {
            Value f = get_property(vm, argv[0], "free");
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
            if (value_is_callable_value(f)) { call_value(vm, f, argv[0], 0, NULL); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); } }
        }
        return v_undef();
    }
    if (!strcmp(nm, "prepareError")) {
        Value e = modx_make_error(vm, "Error", "Parse Error", "HPE_INVALID_CONSTANT");
        return e;
    }
    if (!strcmp(nm, "storeHTTPOptions")) return v_undef();
    if (!strcmp(nm, "setupConnectionsTracking")) return v_undef();
    if (!strcmp(nm, "httpServerPreClose")) return v_undef();
    if (!strcmp(nm, "_connectionListener")) {
        if (argc > 0) http_emit(vm, thisv, "connection", 1, &argv[0]);
        return v_undef();
    }
    if (!strcmp(nm, "setMaxIdleHTTPParsers")) {
        if (argc < 1 || argv[0].t != V_NUM || argv[0].u.n < 0 || argv[0].u.n != (double)(long long)argv[0].u.n) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"max\" argument must be of type number");
            return v_undef();
        }
        return v_undef();
    }
    if (!strcmp(nm, "parseError")) return modx_make_error(vm, "Error", "Parse Error", "HPE_INVALID_CONSTANT");
    return v_undef();
}
static Obj *mhe_http_parser_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = vm->object_proto;
    const char *ms[] = {"close","free","remove","execute","finish","initialize","pause","resume","consume","unconsume",NULL};
    for (int i = 0; ms[i]; i++) mhe_def_m(proto, ms[i], 14510);
    return proto;
}
static Value mhe_http_parser_ctor(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mhe_http_parser_proto(vm);
    obj_set(o, "\001http_parser", v_bool(1));
    return v_obj(o);
}
/* ---------- module augmentation ---------- */
static const char *mhe_status_pairs[][2] = {
    {"100","Continue"},{"101","Switching Protocols"},{"102","Processing"},{"103","Early Hints"},
    {"200","OK"},{"201","Created"},{"202","Accepted"},{"203","Non-Authoritative Information"},{"204","No Content"},
    {"205","Reset Content"},{"206","Partial Content"},{"207","Multi-Status"},{"208","Already Reported"},{"226","IM Used"},
    {"300","Multiple Choices"},{"301","Moved Permanently"},{"302","Found"},{"303","See Other"},{"304","Not Modified"},
    {"305","Use Proxy"},{"307","Temporary Redirect"},{"308","Permanent Redirect"},
    {"400","Bad Request"},{"401","Unauthorized"},{"402","Payment Required"},{"403","Forbidden"},{"404","Not Found"},
    {"405","Method Not Allowed"},{"406","Not Acceptable"},{"407","Proxy Authentication Required"},{"408","Request Timeout"},
    {"409","Conflict"},{"410","Gone"},{"411","Length Required"},{"412","Precondition Failed"},{"413","Payload Too Large"},
    {"414","URI Too Long"},{"415","Unsupported Media Type"},{"416","Range Not Satisfiable"},{"417","Expectation Failed"},
    {"418","I'm a Teapot"},{"421","Misdirected Request"},{"422","Unprocessable Entity"},{"423","Locked"},
    {"424","Failed Dependency"},{"425","Too Early"},{"426","Upgrade Required"},{"428","Precondition Required"},
    {"429","Too Many Requests"},{"431","Request Header Fields Too Large"},{"451","Unavailable For Legal Reasons"},
    {"500","Internal Server Error"},{"501","Not Implemented"},{"502","Bad Gateway"},{"503","Service Unavailable"},
    {"504","Gateway Timeout"},{"505","HTTP Version Not Supported"},{"506","Variant Also Negotiates"},
    {"507","Insufficient Storage"},{"508","Loop Detected"},{"509","Bandwidth Limit Exceeded"},
    {"510","Not Extended"},{"511","Network Authentication Required"}, {NULL,NULL}
};
static const char *mhe_status_message(int status) {
    char key[16]; snprintf(key, sizeof(key), "%d", status);
    for (int i = 0; mhe_status_pairs[i][0]; i++) if (!strcmp(mhe_status_pairs[i][0], key)) return mhe_status_pairs[i][1];
    return NULL;
}
static const char *mhe_methods[] = {"ACL","BIND","CHECKOUT","CONNECT","COPY","DELETE","GET","HEAD","LINK","LOCK",
    "M-SEARCH","MERGE","MKACTIVITY","MKCALENDAR","MKCOL","MOVE","NOTIFY","OPTIONS","PATCH","POST","PROPFIND",
    "PROPPATCH","PURGE","PUT","QUERY","REBIND","REPORT","SEARCH","SOURCE","SUBSCRIBE","TRACE","UNBIND","UNLINK",
    "UNLOCK","UNSUBSCRIBE",NULL};
static Obj *mhe_get_http(VM *vm) {
    Value hv = mod_node_builtin_exports(vm, "http");
    if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return NULL; }
    return (hv.t == V_OBJ) ? hv.u.o : NULL;
}
static Obj *mhe_augment_http(VM *vm, Obj *m) {
    if (!m) return m;
    Obj *sc = obj_new(OBJ_OBJECT);
    for (int i = 0; mhe_status_pairs[i][0]; i++) obj_set(sc, mhe_status_pairs[i][0], v_str(mhe_status_pairs[i][1]));
    Obj *meth = obj_new(OBJ_ARRAY);
    for (int i = 0; mhe_methods[i]; i++) array_push_raw(meth, v_str(mhe_methods[i]));
    Obj *outp = mhe_out_proto(vm);
    Obj *srvp = modhttp_server_proto(vm), *resp = modhttp_res_proto(vm), *creqp = modhttp_creq_proto(vm), *reqp = modhttp_req_proto(vm);
    if (resp->proto == http_ee_proto(vm)) resp->proto = outp;
    if (creqp->proto == http_ee_proto(vm)) creqp->proto = outp;
    Obj *srvf = mhe_ctor("Server", 12200, srvp);
    Obj *inf = mhe_ctor("IncomingMessage", 12200, reqp);
    Obj *outf = mhe_ctor("OutgoingMessage", 14505, outp);
    Obj *creqf = mhe_ctor("ClientRequest", 12200, creqp);
    Obj *resf = mhe_ctor("ServerResponse", 12200, resp);
    Obj *agentf = mhe_ctor("Agent", 14503, mhe_agent_proto(vm));
    Value agent = v_obj(agentf);
    Value global_agent = mhe_make_agent(vm, v_undef());
    /* Rebuild in Node's own-key order. */
    Obj *n = obj_new(OBJ_OBJECT);
    modn_def(n, "_connectionListener", 14508);
    obj_set(n, "METHODS", v_obj(meth));
    obj_set(n, "STATUS_CODES", v_obj(sc));
    obj_set(n, "Agent", agent);
    obj_set(n, "ClientRequest", v_obj(creqf));
    obj_set(n, "IncomingMessage", v_obj(inf));
    obj_set(n, "OutgoingMessage", v_obj(outf));
    obj_set(n, "Server", v_obj(srvf));
    obj_set(n, "ServerResponse", v_obj(resf));
    Value cm = get_property(vm, v_obj(m), "createServer"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
    obj_set(n, "createServer", cm);
    modn_def(n, "validateHeaderName", 14501);
    modn_def(n, "validateHeaderValue", 14502);
    Value gm = get_property(vm, v_obj(m), "get"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
    Value rm = get_property(vm, v_obj(m), "request"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
    obj_set(n, "get", gm);
    obj_set(n, "request", rm);
    modn_def(n, "setMaxIdleHTTPParsers", 14508);
    obj_set(n, "maxHeaderSize", v_num(16384));
    obj_set(n, "globalAgent", global_agent);
    Value ws = env_get(vm->global, "WebSocket");
    if (ws.t == V_OBJ) obj_set(n, "WebSocket", ws);
    Value ce = env_get(vm->global, "CloseEvent");
    if (ce.t == V_OBJ) obj_set(n, "CloseEvent", ce);
    Value me = env_get(vm->global, "MessageEvent");
    if (me.t == V_OBJ) obj_set(n, "MessageEvent", me);
    return n;
}
/* ---------- _http_* internal module factories ---------- */
static Value mhe_http_prop(VM *vm, const char *key) {
    Obj *m = mhe_get_http(vm);
    if (!m) return v_undef();
    return get_property(vm, v_obj(m), key);
}
static Value mhe_make_common(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    modn_def(m, "_checkInvalidHeaderChar", 14508);
    modn_def(m, "_checkIsHttpToken", 14508);
    obj_set(m, "chunkExpression", v_obj(make_regexp(vm, "(?:^|\\W)chunked(?:$|\\W)", "i")));
    obj_set(m, "continueExpression", v_obj(make_regexp(vm, "(?:^|\\W)100-continue(?:$|\\W)", "i")));
    obj_set(m, "CRLF", v_str("\r\n"));
    modn_def(m, "freeParser", 14508);
    Obj *hmeth = obj_new(OBJ_ARRAY);
    static const char *common_methods[] = {"DELETE","GET","HEAD","POST","PUT","CONNECT","OPTIONS","TRACE","COPY","LOCK","MKCOL","MOVE","PROPFIND","PROPPATCH","SEARCH","UNLOCK","BIND","REBIND","UNBIND","ACL","REPORT","MKACTIVITY","CHECKOUT","MERGE","M-SEARCH","NOTIFY","SUBSCRIBE","UNSUBSCRIBE","PATCH","PURGE","MKCALENDAR","LINK","UNLINK","SOURCE","QUERY",NULL};
    for (int i = 0; common_methods[i]; i++) array_push_raw(hmeth, v_str(common_methods[i]));
    obj_set(m, "methods", v_obj(hmeth));
    Obj *parsers = obj_new(OBJ_OBJECT);
    obj_set(parsers, "name", v_str("parsers"));
    Obj *hp_ctor = mhe_ctor("HTTPParser", 14509, mhe_http_parser_proto(vm));
    obj_set(parsers, "ctor", v_obj(hp_ctor));
    obj_set(parsers, "max", v_num(1000));
    obj_set(parsers, "list", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(m, "parsers", v_obj(parsers));
    obj_set(m, "kIncomingMessage", mhe_symbol(vm, "IncomingMessage"));
    obj_set(m, "HTTPParser", v_obj(hp_ctor));
    modn_def(m, "isLenient", 14508);
    modn_def(m, "prepareError", 14508);
    obj_set(m, "kSkipPendingData", mhe_symbol(vm, "SkipPendingData"));
    return v_obj(m);
}
static Value mhe_make_internal(VM *vm, const char *name) {
    if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); }
    if (!strcmp(name, "_http_agent")) {
        Obj *m = obj_new(OBJ_OBJECT);
        Value agent = mhe_http_prop(vm, "Agent");
        Value ga = mhe_http_prop(vm, "globalAgent");
        obj_set(m, "Agent", agent); obj_set(m, "globalAgent", ga);
        modn_def(m, "hasPendingRead", 14508);
        return v_obj(m);
    }
    if (!strcmp(name, "_http_client")) {
        Obj *m = obj_new(OBJ_OBJECT);
        obj_set(m, "ClientRequest", mhe_http_prop(vm, "ClientRequest"));
        return v_obj(m);
    }
    if (!strcmp(name, "_http_common")) return mhe_make_common(vm);
    if (!strcmp(name, "_http_incoming")) {
        Obj *m = obj_new(OBJ_OBJECT);
        obj_set(m, "IncomingMessage", mhe_http_prop(vm, "IncomingMessage"));
        modn_def(m, "readStart", 14508);
        modn_def(m, "readStop", 14508);
        return v_obj(m);
    }
    if (!strcmp(name, "_http_outgoing")) {
        Obj *m = obj_new(OBJ_OBJECT);
        obj_set(m, "kHighWaterMark", mhe_symbol(vm, "kHighWaterMark"));
        obj_set(m, "kUniqueHeaders", mhe_symbol(vm, "kUniqueHeaders"));
        modn_def(m, "parseUniqueHeadersOption", 14508);
        Value vn = mhe_http_prop(vm, "validateHeaderName");
        Value vv = mhe_http_prop(vm, "validateHeaderValue");
        obj_set(m, "validateHeaderName", vn); obj_set(m, "validateHeaderValue", vv);
        obj_set(m, "OutgoingMessage", mhe_http_prop(vm, "OutgoingMessage"));
        return v_obj(m);
    }
    if (!strcmp(name, "_http_server")) {
        Obj *m = obj_new(OBJ_OBJECT);
        obj_set(m, "STATUS_CODES", mhe_http_prop(vm, "STATUS_CODES"));
        obj_set(m, "Server", mhe_http_prop(vm, "Server"));
        obj_set(m, "ServerResponse", mhe_http_prop(vm, "ServerResponse"));
        modn_def(m, "setupConnectionsTracking", 14508);
        modn_def(m, "storeHTTPOptions", 14508);
        modn_def(m, "_connectionListener", 14508);
        obj_set(m, "kServerResponse", mhe_symbol(vm, "ServerResponse"));
        modn_def(m, "httpServerPreClose", 14508);
        obj_set(m, "kConnectionsCheckingInterval", mhe_symbol(vm, "http.server.connectionsCheckingInterval"));
        return v_obj(m);
    }
    return v_undef();
}
static Value mhe_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)fn;
    const char *nm = name ? name : "";
    if (mode >= 14501 && mode < 14502) { if (argc > 0) mhe_validate_name(vm, argv[0]); else mhe_validate_name(vm, v_undef()); return v_undef(); }
    if (mode >= 14502 && mode < 14503) {
        if (argc > 1) mhe_validate_value(vm, argv[0], argv[1]);
        else if (argc == 1) mhe_validate_value(vm, argv[0], v_undef());
        else mhe_validate_value(vm, v_undef(), v_undef());
        return v_undef();
    }
    if (mode >= 14503 && mode < 14504) return mhe_make_agent(vm, argc > 0 ? argv[0] : v_undef());
    if (mode >= 14504 && mode < 14505) return mhe_agent_method(vm, thisv, argc, argv, nm);
    if (mode >= 14505 && mode < 14506) return mhe_make_outgoing(vm);
    if (mode >= 14506 && mode < 14507) return mhe_outgoing_method(vm, thisv, argc, argv, nm);
    if (mode >= 14507 && mode < 14508) return mhe_incoming_method(vm, thisv, argc, argv, nm);
    if (mode >= 14508 && mode < 14509) return mhe_internal_fn(vm, thisv, argc, argv, nm);
    if (mode >= 14509 && mode < 14510) return mhe_http_parser_ctor(vm);
    if (mode >= 14510 && mode < 14511) return v_num(0);
    return v_undef();
}
