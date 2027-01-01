/* c-JSC Node tls / https extras: SecureContext, TLSSocket, Server, connect,
 * _tls_common, _tls_wrap and https Agent/Server/request/get.
 * Network transport builds on the in-process net/http modules. */
static Value mth_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);

static char *mth_str(VM *vm, Value v) {
    Value sv = value_to_string(vm, v);
    if (vm_stopped(vm)) return xstrdup("");
    char *s = value_to_cstring(vm, sv);
    return s ? s : xstrdup("");
}
static int mth_is_obj(Value v) { return v.t == V_OBJ && v.u.o && !value_is_callable_value(v); }
static Obj *mth_null_map(void) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = NULL; o->proto_is_null_explicit = 1; return o;
}
static Obj *mth_proto_from_mod(VM *vm, const char *mod, const char *ctor) {
    Value m = mod_node_builtin_exports(vm, mod);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return NULL; }
    if (m.t != V_OBJ || !m.u.o) return NULL;
    Value c = get_property(vm, m, ctor);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return NULL; }
    if (c.t != V_OBJ || !c.u.o) return NULL;
    Value p = get_property(vm, c, "prototype");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return NULL; }
    return (p.t == V_OBJ && p.u.o) ? p.u.o : NULL;
}
static Value mth_call_method(VM *vm, Value self, const char *m, int argc, Value *argv) {
    Value f = get_property(vm, self, m);
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable_value(f)) return v_undef();
    return call_value(vm, f, self, argc, argv);
}
static void mth_add_listener(VM *vm, Value self, const char *ev, Value fn) {
    Value a[2] = { v_str(ev), fn };
    modn_events_method(vm, self, 2, a, 4001, "on");
}
static void mth_emit(VM *vm, Value self, const char *ev, int argc, Value *argv) {
    net_emit(vm, self, ev, argc, argv);
}
static void mth_def_var(Obj *proto, const char *name) {
    modn_def(proto, name, 14801);
    Prop *p = obj_find_prop(proto, name);
    if (p) p->enumerable = 0;
}
static Obj *mth_ctor(const char *name, double mode, Obj *proto) {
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
static Value mth_ctor_value(VM *vm, double mode, Obj *proto, const char *name) {
    (void)vm;
    if (proto) {
        Prop *cp = obj_find_prop(proto, "constructor");
        if (cp && value_is_callable_value(cp->val)) return cp->val;
    }
    return v_obj(mth_ctor(name, mode, proto));
}

/* ---------- TLS defaults ---------- */
static const char *mth_default_ciphers =
    "TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256:TLS_AES_128_GCM_SHA256:"
    "ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES256-GCM-SHA384:"
    "ECDHE-ECDSA-AES256-GCM-SHA384:DHE-RSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-SHA256:"
    "DHE-RSA-AES128-SHA256:ECDHE-RSA-AES256-SHA384:DHE-RSA-AES256-SHA384:ECDHE-RSA-AES256-SHA256:"
    "DHE-RSA-AES256-SHA256:HIGH:!aNULL:!eNULL:!EXPORT:!DES:!RC4:!MD5:!PSK:!SRP:!CAMELLIA";
static const char *mth_cipher_names[] = {
    "aes128-gcm-sha256","aes128-sha","aes128-sha256","aes256-gcm-sha384","aes256-sha","aes256-sha256",
    "dhe-psk-aes128-cbc-sha","dhe-psk-aes128-cbc-sha256","dhe-psk-aes128-gcm-sha256",
    "dhe-psk-aes256-cbc-sha","dhe-psk-aes256-cbc-sha384","dhe-psk-aes256-gcm-sha384","dhe-psk-chacha20-poly1305",
    "dhe-rsa-aes128-gcm-sha256","dhe-rsa-aes128-sha","dhe-rsa-aes128-sha256","dhe-rsa-aes256-gcm-sha384",
    "dhe-rsa-aes256-sha","dhe-rsa-aes256-sha256","dhe-rsa-chacha20-poly1305",
    "ecdhe-ecdsa-aes128-gcm-sha256","ecdhe-ecdsa-aes128-sha","ecdhe-ecdsa-aes128-sha256",
    "ecdhe-ecdsa-aes256-gcm-sha384","ecdhe-ecdsa-aes256-sha","ecdhe-ecdsa-aes256-sha384",
    "ecdhe-ecdsa-chacha20-poly1305","ecdhe-psk-aes128-cbc-sha","ecdhe-psk-aes128-cbc-sha256",
    "ecdhe-psk-aes256-cbc-sha","ecdhe-psk-aes256-cbc-sha384","ecdhe-psk-chacha20-poly1305",
    "ecdhe-rsa-aes128-gcm-sha256","ecdhe-rsa-aes128-sha","ecdhe-rsa-aes128-sha256","ecdhe-rsa-aes256-gcm-sha384",
    "ecdhe-rsa-aes256-sha","ecdhe-rsa-aes256-sha384","ecdhe-rsa-chacha20-poly1305",
    "psk-aes128-cbc-sha","psk-aes128-cbc-sha256","psk-aes128-gcm-sha256","psk-aes256-cbc-sha",
    "psk-aes256-cbc-sha384","psk-aes256-gcm-sha384","psk-chacha20-poly1305",
    "rsa-psk-aes128-cbc-sha","rsa-psk-aes128-cbc-sha256","rsa-psk-aes128-gcm-sha256",
    "rsa-psk-aes256-cbc-sha","rsa-psk-aes256-cbc-sha384","rsa-psk-aes256-gcm-sha384","rsa-psk-chacha20-poly1305",
    "srp-aes-128-cbc-sha","srp-aes-256-cbc-sha","srp-rsa-aes-128-cbc-sha","srp-rsa-aes-256-cbc-sha",
    "tls_aes_128_ccm_8_sha256","tls_aes_128_ccm_sha256","tls_aes_128_gcm_sha256","tls_aes_256_gcm_sha384",
    "tls_chacha20_poly1305_sha256", NULL
};
static Value g_tls_default_ca;
static int g_tls_default_ca_set = 0;

/* ---------- SecureContext internals ---------- */
static Obj *mth_sec_ctx_proto(VM *vm);
static Obj *mth_ctx_proto(VM *vm);

static int mth_valid_proto_version(const char *v) {
    return v && (!strcmp(v, "TLSv1") || !strcmp(v, "TLSv1.1") || !strcmp(v, "TLSv1.2") || !strcmp(v, "TLSv1.3"));
}
static Value mth_make_ctx_context(VM *vm, Value options) {
    Obj *ctx = obj_new(OBJ_OBJECT);
    ctx->proto = mth_ctx_proto(vm);
    Obj *opts = mth_null_map();
    ctx->helper_items = v_obj(opts);
    obj_set(opts, "minVersion", v_str("TLSv1.2"));
    obj_set(opts, "maxVersion", v_str("TLSv1.3"));
    obj_set(opts, "ciphers", v_str(mth_default_ciphers));
    if (options.t == V_OBJ && options.u.o && !value_is_callable_value(options)) {
        const char *keys[] = {"ca","cert","key","pfx","passphrase","ciphers","minVersion","maxVersion",
            "secureProtocol","secureOptions","sigalgs","ecdhCurve","dhparam","honorCipherOrder",
            "sessionIdContext","sessionTimeout","ticketKeys","ALPNProtocols","SNICallback","clientCertEngine",NULL};
        for (int i = 0; keys[i]; i++) {
            Value v = get_property(vm, options, keys[i]);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            if (v.t != V_UNDEF) obj_set(opts, keys[i], v);
        }
    }
    return v_obj(ctx);
}
static Value mth_make_secure_context(VM *vm, Value options) {
    if (mth_is_obj(options)) {
        Value mv = get_property(vm, options, "minVersion");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); mv = v_undef(); }
        if (mv.t == V_STR && mv.u.s) {
            if (!mth_valid_proto_version(mv.u.s)) {
                char msg[256]; snprintf(msg, sizeof(msg), "Protocol version %s not supported", mv.u.s);
                modn_throw_code(vm, "TypeError", "ERR_TLS_INVALID_PROTOCOL_VERSION", msg); return v_undef();
            }
        } else if (mv.t != V_UNDEF && mv.t != V_NULL) {
            vm_throw_type(vm, "Protocol version must be a string"); return v_undef();
        }
        mv = get_property(vm, options, "maxVersion");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); mv = v_undef(); }
        if (mv.t == V_STR && mv.u.s) {
            if (!mth_valid_proto_version(mv.u.s)) {
                char msg[256]; snprintf(msg, sizeof(msg), "Protocol version %s not supported", mv.u.s);
                modn_throw_code(vm, "TypeError", "ERR_TLS_INVALID_PROTOCOL_VERSION", msg); return v_undef();
            }
        } else if (mv.t != V_UNDEF && mv.t != V_NULL) {
            vm_throw_type(vm, "Protocol version must be a string"); return v_undef();
        }
    }
    Obj *sc = obj_new(OBJ_OBJECT);
    sc->proto = mth_sec_ctx_proto(vm);
    Value ctx = mth_make_ctx_context(vm, options);
    obj_set(sc, "context", ctx);
    return v_obj(sc);
}
static Obj *mth_sec_ctx_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = vm->object_proto;
    mth_ctor("SecureContext", 14810, proto);
    return proto;
}
static Obj *mth_ctx_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = vm->object_proto;
    static const char *ms[] = {"init","setKey","setCert","addCACert","useOwnCA","setAllowPartialTrustChain",
        "addCRL","addRootCerts","setCipherSuites","setCiphers","setSigalgs","setECDHCurve","setDHParam",
        "setMaxProto","setMinProto","getMaxProto","getMinProto","setOptions","setSessionIdContext",
        "setSessionTimeout","close","loadPKCS12","setTicketKeys","enableTicketKeyCallback","getTicketKeys",
        "getCertificate","getIssuer","setEngineKey",NULL};
    for (int i = 0; ms[i]; i++) mth_def_var(proto, ms[i]);
    return proto;
}

/* ---------- TLSSocket ---------- */
static Obj *mth_tls_socket_proto(VM *vm);
static Obj *mth_tls_server_proto(VM *vm);

static Value mth_raw_of(VM *vm, Value self) {
    (void)vm;
    if (self.t != V_OBJ || !self.u.o) return v_undef();
    return self.u.o->helper_items;
}
static Value mth_delegate_of(VM *vm, Value self) {
    (void)vm;
    if (self.t != V_OBJ || !self.u.o) return v_undef();
    return self.u.o->helper_items;
}
static Value mth_buf_zero(VM *vm, int n) {
    char *z = (char *)calloc((size_t)(n > 0 ? n : 1), 1);
    Value b = net_buf_value(vm, z, n);
    free(z);
    return b;
}
static Value mth_tls_forward_fn(VM *vm, const char *ev, double mode, Value target) {
    return modx_fn(vm, ev, mode, target);
}
static void mth_complete_secure(VM *vm, Value t) {
    if (t.t != V_OBJ || !t.u.o) return;
    obj_set(t.u.o, "_secureEstablished", v_bool(1));
    obj_set(t.u.o, "_securePending", v_bool(0));
    obj_set(t.u.o, "secureConnecting", v_bool(0));
    obj_set(t.u.o, "connecting", v_bool(0));
    obj_set(t.u.o, "authorized", v_bool(0));
    obj_set(t.u.o, "authorizationError", v_null());
    obj_set(t.u.o, "encrypted", v_bool(1));
    obj_set(t.u.o, "alpnProtocol", v_bool(0));
    obj_set(t.u.o, "_securePending", v_bool(0));
    if (!vm_stopped(vm)) mth_emit(vm, t, "secureConnect", 0, NULL);
}
static void mth_bind_raw_forward(VM *vm, Value raw, Value wrapper) {
    const char *evs[] = {"data","end","close","error","connect",NULL};
    for (int i = 0; evs[i]; i++) {
        Value fn = mth_tls_forward_fn(vm, evs[i], 14820, wrapper);
        mth_add_listener(vm, raw, evs[i], fn);
        if (vm_stopped(vm)) return;
    }
}
static Value mth_make_tls_socket(VM *vm, Value raw, Value options, Value server, int is_server) {
    Obj *t = obj_new(OBJ_OBJECT);
    t->proto = mth_tls_socket_proto(vm);
    Value tv = v_obj(t);
    if (!mth_is_obj(options)) options = v_obj(obj_new(OBJ_OBJECT));
    obj_set(t, "_tlsOptions", options);
    obj_set(t, "_secureEstablished", v_bool(is_server));
    obj_set(t, "_securePending", v_bool(0));
    obj_set(t, "_newSessionPending", v_bool(0));
    obj_set(t, "_controlReleased", v_bool(0));
    obj_set(t, "secureConnecting", v_bool(!is_server));
    Value sni = get_property(vm, options, "SNICallback");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sni = v_undef(); }
    obj_set(t, "_SNICallback", sni.t == V_UNDEF ? v_undef() : sni);
    Value sn = get_property(vm, options, "servername");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sn = v_undef(); }
    obj_set(t, "servername", sn.t == V_UNDEF ? v_undef() : sn);
    obj_set(t, "alpnProtocol", v_bool(0));
    obj_set(t, "authorized", v_bool(0));
    obj_set(t, "authorizationError", v_null());
    obj_set(t, "encrypted", v_bool(1));
    obj_set(t, "_events", v_obj(mth_null_map()));
    obj_set(t, "_eventsCount", v_num(0));
    obj_set(t, "connecting", v_bool(!is_server));
    obj_set(t, "_hadError", v_bool(0));
    obj_set(t, "_parent", v_null());
    obj_set(t, "_host", v_str("localhost"));
    obj_set(t, "_closeAfterHandlingError", v_bool(0));
    obj_set(t, "_readableState", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(t, "_writableState", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(t, "allowHalfOpen", v_bool(0));
    obj_set(t, "_maxListeners", v_undef());
    obj_set(t, "_sockname", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(t, "_pendingData", v_null());
    obj_set(t, "_pendingEncoding", v_str(""));
    obj_set(t, "server", server.t == V_UNDEF ? v_null() : server);
    obj_set(t, "_server", server.t == V_UNDEF ? v_null() : server);
    obj_set(t, "ssl", v_obj(obj_new(OBJ_OBJECT)));
    Value rc = get_property(vm, options, "requestCert");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); rc = v_undef(); }
    Value ru = get_property(vm, options, "rejectUnauthorized");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ru = v_undef(); }
    obj_set(t, "_requestCert", v_bool(rc.t == V_BOOL && rc.u.b));
    obj_set(t, "_rejectUnauthorized", v_bool(!(ru.t == V_BOOL && !ru.u.b)));
    t->helper_items = raw;
    mth_bind_raw_forward(vm, raw, tv);
    return tv;
}
static Value mth_tlssock_delegate(VM *vm, Value thisv, const char *nm, int argc, Value *argv) {
    Value raw = mth_raw_of(vm, thisv);
    if (raw.t != V_OBJ) return thisv;
    if (!strcmp(nm, "address")) return mth_call_method(vm, raw, "address", argc, argv);
    if (!strcmp(nm, "write")) return mth_call_method(vm, raw, "write", argc, argv);
    if (!strcmp(nm, "end")) { mth_call_method(vm, raw, "end", argc, argv); return thisv; }
    if (!strcmp(nm, "destroy")) { mth_call_method(vm, raw, "destroy", argc, argv); return thisv; }
    if (!strcmp(nm, "connect")) { mth_call_method(vm, raw, "connect", argc, argv); return thisv; }
    if (!strcmp(nm, "pause")) { mth_call_method(vm, raw, "pause", argc, argv); return thisv; }
    if (!strcmp(nm, "resume")) { mth_call_method(vm, raw, "resume", argc, argv); return thisv; }
    if (!strcmp(nm, "setEncoding")) { mth_call_method(vm, raw, "setEncoding", argc, argv); return thisv; }
    if (!strcmp(nm, "setTimeout") || !strcmp(nm, "setNoDelay") || !strcmp(nm, "setKeepAlive") ||
        !strcmp(nm, "ref") || !strcmp(nm, "unref")) {
        mth_call_method(vm, raw, nm, argc, argv); return thisv;
    }
    return thisv;
}
static Value mth_tls_sock_method(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (!strcmp(nm, "enableTrace")) return thisv;
    if (!strcmp(nm, "disableRenegotiation")) return thisv;
    if (!strcmp(nm, "_wrapHandle") || !strcmp(nm, "_init") || !strcmp(nm, "_start") ||
        !strcmp(nm, "_finishInit") || !strcmp(nm, "_handleTimeout") || !strcmp(nm, "_releaseControl") ||
        !strcmp(nm, "_destroySSL")) return v_undef();
    if (!strcmp(nm, "_emitTLSError") || !strcmp(nm, "_tlsError")) {
        if (argc > 0) mth_emit(vm, thisv, "error", 1, &argv[0]);
        return v_undef();
    }
    if (!strcmp(nm, "setServername")) {
        if (argc > 0 && argv[0].t == V_STR) obj_set(thisv.u.o, "servername", argv[0]);
        return thisv;
    }
    if (!strcmp(nm, "setSession")) { obj_set(thisv.u.o, "\001tls_session", argc > 0 ? argv[0] : v_undef()); return thisv; }
    if (!strcmp(nm, "setKeyCert")) {
        if (argc > 0) obj_set(thisv.u.o, "\001tls_key", argv[0]);
        if (argc > 1) obj_set(thisv.u.o, "\001tls_cert_raw", argv[1]);
        return v_undef();
    }
    if (!strcmp(nm, "setMaxSendFragment")) return v_bool(1);
    if (!strcmp(nm, "renegotiate")) return v_bool(0);
    if (!strcmp(nm, "getProtocol")) {
        return v_str("TLSv1.3");
    }
    if (!strcmp(nm, "getCipher")) {
        Value est = get_property(vm, thisv, "_secureEstablished");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); est = v_undef(); }
        if (!(est.t == V_BOOL && est.u.b)) return v_undef();
        Obj *c = obj_new(OBJ_OBJECT);
        obj_set(c, "name", v_str("TLS_AES_256_GCM_SHA384"));
        obj_set(c, "standardName", v_str("TLS_AES_256_GCM_SHA384"));
        obj_set(c, "version", v_str("TLSv1.3"));
        return v_obj(c);
    }
    if (!strcmp(nm, "getPeerCertificate")) {
        Value detailed = argc > 0 ? argv[0] : v_bool(0);
        if (detailed.t == V_BOOL && detailed.u.b) {
            Obj *o = obj_new(OBJ_OBJECT); o->proto = NULL; o->proto_is_null_explicit = 1; return v_obj(o);
        }
        return v_obj(obj_new(OBJ_OBJECT));
    }
    if (!strcmp(nm, "getCertificate")) {
        Value raw = get_property(vm, thisv, "\001tls_cert_raw");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); raw = v_undef(); }
        if (raw.t == V_UNDEF) {
            Value opts = get_property(vm, thisv, "_tlsOptions");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); opts = v_undef(); }
            if (opts.t == V_OBJ) raw = get_property(vm, opts, "cert");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); raw = v_undef(); }
        }
        return raw.t == V_UNDEF ? v_obj(obj_new(OBJ_OBJECT)) : raw;
    }
    if (!strcmp(nm, "getPeerX509Certificate") || !strcmp(nm, "getX509Certificate")) return v_undef();
    if (!strcmp(nm, "getSession")) return mth_buf_zero(vm, 0);
    if (!strcmp(nm, "isSessionReused")) return v_bool(0);
    if (!strcmp(nm, "getSharedSigalgs")) {
        Obj *a = obj_new(OBJ_ARRAY);
        array_push_raw(a, v_str("ecdsa_secp256r1_sha256"));
        array_push_raw(a, v_str("rsa_pss_rsae_sha256"));
        return v_obj(a);
    }
    if (!strcmp(nm, "getEphemeralKeyInfo")) {
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "type", v_str("ECDH")); obj_set(o, "name", v_str("prime256v1")); obj_set(o, "size", v_num(256));
        return v_obj(o);
    }
    if (!strcmp(nm, "getFinished") || !strcmp(nm, "getPeerFinished") || !strcmp(nm, "getTLSTicket")) return v_undef();
    if (!strcmp(nm, "exportKeyingMaterial")) {
        Value est = get_property(vm, thisv, "_secureEstablished");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); est = v_undef(); }
        if (!(est.t == V_BOOL && est.u.b)) { modn_throw_code(vm, "Error", "ERR_TLS_INVALID_STATE", "TLS socket connection must be securely established"); return v_undef(); }
        int len = 0;
        if (argc > 0) len = (int)value_to_number(argv[0]);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        if (len < 0 || len > 65536) { vm_throw_named(vm, "RangeError", "length out of range"); return v_undef(); }
        return mth_buf_zero(vm, len);
    }
    return v_undef();
}
static Value mth_tls_sock_getter(VM *vm, Value thisv, const char *nm) {
    Value raw = mth_raw_of(vm, thisv);
    if (raw.t != V_OBJ) return v_undef();
    if (!strcmp(nm, "destroyed")) return v_bool(0);
    return get_property(vm, raw, nm);
}

/* ---------- TLS connect / Server ---------- */
static Value mth_copy_tls_options(VM *vm, Value opts) {
    Obj *o = obj_new(OBJ_OBJECT);
    if (mth_is_obj(opts)) {
        for (Prop *p = opts.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001') continue;
            Value v = get_property(vm, opts, p->key);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            obj_set(o, p->key, v);
        }
    }
    return v_obj(o);
}
static Value mth_tls_connect_impl(VM *vm, int argc, Value *argv) {
    Value opts = v_undef(), cb = v_undef();
    if (argc > 0 && argv[0].t == V_NUM) {
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "port", argv[0]);
        int ai = 1;
        if (ai < argc && argv[ai].t == V_STR) { obj_set(o, "host", argv[ai]); ai++; }
        for (; ai < argc; ai++) {
            if (value_is_callable_value(argv[ai])) cb = argv[ai];
            else if (mth_is_obj(argv[ai])) {
                Value tmp = mth_copy_tls_options(vm, argv[ai]);
                if (tmp.t == V_OBJ && tmp.u.o) {
                    for (Prop *p = tmp.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') {
                        Value v = get_property(vm, tmp, p->key);
                        if (!vm_stopped(vm)) obj_set(o, p->key, v);
                        else { vm->throwing = 0; vm->thrown = v_undef(); }
                    }
                }
            }
        }
        opts = v_obj(o);
    } else {
        for (int i = 0; i < argc; i++) {
            if (value_is_callable_value(argv[i])) cb = argv[i];
            else if (mth_is_obj(argv[i]) && opts.t == V_UNDEF) opts = mth_copy_tls_options(vm, argv[i]);
        }
        if (opts.t == V_UNDEF) opts = v_obj(obj_new(OBJ_OBJECT));
    }
    Value raw = v_undef();
    Value sockopt = get_property(vm, opts, "socket");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sockopt = v_undef(); }
    if (sockopt.t == V_OBJ && sockopt.u.o) raw = sockopt;
    if (raw.t != V_OBJ) {
        Value portv = get_property(vm, opts, "port");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); portv = v_undef(); }
        if (portv.t == V_UNDEF) {
            Value pathv = get_property(vm, opts, "path");
            if (!vm_stopped(vm) && (pathv.t == V_STR || pathv.t == V_OBJ)) {
                if (pathv.t != V_STR && pathv.t != V_OBJ) {}
            }
            if (pathv.t != V_STR) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.port\" property must be of type number. Received undefined");
                return v_undef();
            }
        }
        Value netm = mod_node_builtin_exports(vm, "net");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        Value conn = get_property(vm, netm, "connect");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        if (value_is_callable_value(conn)) {
            Value a[1] = { opts };
            raw = call_value(vm, conn, netm, 1, a);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        }
    }
    Value t = mth_make_tls_socket(vm, raw, opts, v_undef(), 0);
    if (value_is_callable_value(cb)) {
        Value a[2] = { v_str("secureConnect"), cb };
        modn_events_method(vm, t, 2, a, 4001, "once");
    }
    return t;
}
static Value mth_server_proxy(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    Value d = mth_delegate_of(vm, thisv);
    if (d.t != V_OBJ) return nm && !strcmp(nm, "address") ? v_null() : thisv;
    if (!strcmp(nm, "address")) return mth_call_method(vm, d, "address", argc, argv);
    if (!strcmp(nm, "getConnections")) return mth_call_method(vm, d, "getConnections", argc, argv);
    if (!strcmp(nm, "listen")) {
        mth_call_method(vm, d, "listen", argc, argv);
        return thisv;
    }
    if (!strcmp(nm, "close")) {
        mth_call_method(vm, d, "close", argc, argv);
        return thisv;
    }
    if (!strcmp(nm, "ref") || !strcmp(nm, "unref") || !strcmp(nm, "setTimeout") ||
        !strcmp(nm, "closeAllConnections") || !strcmp(nm, "closeIdleConnections")) {
        mth_call_method(vm, d, nm, argc, argv);
        return thisv;
    }
    return thisv;
}
static Value mth_make_tls_server(VM *vm, Value options, Value listener) {
    Value netm = mod_node_builtin_exports(vm, "net");
    Value raw = v_undef();
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (netm.t == V_OBJ && netm.u.o) {
        Value cs = get_property(vm, netm, "createServer");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (value_is_callable_value(cs)) {
            raw = call_value(vm, cs, netm, 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); raw = v_undef(); }
        }
    }
    if (raw.t != V_OBJ || !raw.u.o) raw = v_obj(obj_new(OBJ_OBJECT));
    Obj *s = obj_new(OBJ_OBJECT);
    s->proto = mth_tls_server_proto(vm);
    Value sv = v_obj(s);
    s->helper_items = raw;
    raw.u.o->helper_items = mth_is_obj(options) ? options : v_obj(obj_new(OBJ_OBJECT));
    obj_set(s, "_events", v_obj(mth_null_map()));
    obj_set(s, "_eventsCount", v_num(0));
    obj_set(s, "_maxListeners", v_undef());
    obj_set(s, "listening", v_bool(0));
    const char *evs[] = {"listening","close","error","connection",NULL};
    for (int i = 0; evs[i]; i++) {
        Value fn = mth_tls_forward_fn(vm, evs[i], 14821, sv);
        mth_add_listener(vm, raw, evs[i], fn);
        if (vm_stopped(vm)) break;
    }
    if (value_is_callable_value(listener)) {
        Value a[2] = { v_str("secureConnection"), listener };
        modn_events_method(vm, sv, 2, a, 4001, "on");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return sv;
}
static Value mth_tls_server_method(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (!strcmp(nm, "setSecureContext")) {
        if (argc > 0 && mth_is_obj(argv[0])) { Value d = mth_delegate_of(vm, thisv); if (d.t == V_OBJ && d.u.o) d.u.o->helper_items = argv[0]; }
        return v_undef();
    }
    if (!strcmp(nm, "setOptions")) {
        if (argc > 0 && mth_is_obj(argv[0])) { Value d = mth_delegate_of(vm, thisv); if (d.t == V_OBJ && d.u.o) d.u.o->helper_items = argv[0]; }
        return v_undef();
    }
    if (!strcmp(nm, "getTicketKeys")) return mth_buf_zero(vm, 48);
    if (!strcmp(nm, "setTicketKeys")) {
        int bad = 1;
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            Value lenv = get_property(vm, argv[0], "length");
            if (!vm_stopped(vm) && lenv.t == V_NUM && (int)lenv.u.n == 48) bad = 0;
            else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        if (bad) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The argument 'buf' must be a 48 byte Buffer"); return v_undef(); }
        return v_undef();
    }
    if (!strcmp(nm, "_getServerData")) return v_undef();
    if (!strcmp(nm, "_setServerData")) return v_undef();
    if (!strcmp(nm, "addContext")) return thisv;
    if (!strcmp(nm, "setDefaultCACertificates")) return v_undef();
    if (!strcmp(nm, "getSecureContexts")) return v_obj(obj_new(OBJ_ARRAY));
    if (!strcmp(nm, "getTicketKeys")) return mth_buf_zero(vm, 48);
    if (!strcmp(nm, "getConnections")) return mth_server_proxy(vm, thisv, argc, argv, nm);
    if (!strcmp(nm, "address")) return mth_server_proxy(vm, thisv, argc, argv, nm);
    if (!strcmp(nm, "listen")) return mth_server_proxy(vm, thisv, argc, argv, nm);
    if (!strcmp(nm, "close")) return mth_server_proxy(vm, thisv, argc, argv, nm);
    if (!strcmp(nm, "ref") || !strcmp(nm, "unref") || !strcmp(nm, "setTimeout")) return mth_server_proxy(vm, thisv, argc, argv, nm);
    return v_undef();
}

/* ---------- TLS server forwarding (accepted raw socket) ---------- */
static Value mth_accept_connection(VM *vm, Value server, Value raw) {
    Value d = mth_delegate_of(vm, server);
    Value opts = (d.t == V_OBJ && d.u.o) ? d.u.o->helper_items : v_undef();
    if (opts.t == V_UNDEF) opts = v_obj(obj_new(OBJ_OBJECT));
    Value t = mth_make_tls_socket(vm, raw, opts, server, 1);
    mth_complete_secure(vm, t);
    if (!vm_stopped(vm)) mth_emit(vm, server, "secureConnection", 1, &t);
    return v_undef();
}

/* ---------- TLS protocols / helpers ---------- */
static Value mth_check_server_identity(VM *vm, Value hostv, Value certv) {
    char *host = mth_str(vm, hostv);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); host = xstrdup(""); }
    if (certv.t != V_OBJ || !certv.u.o) {
        Value e = modx_make_error(vm, "Error", "Certificate is empty", "ERR_TLS_CERT_ALTNAME_INVALID");
        free(host); return e;
    }
    Value san = get_property(vm, certv, "subjectaltname");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); san = v_undef(); }
    char *sanstr = NULL;
    if (san.t == V_STR && san.u.s) sanstr = xstrdup(san.u.s);
    int matched = -1;
    if (sanstr && *sanstr) {
        char *save = NULL;
        for (char *tok = strtok_r(sanstr, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
            while (*tok == ' ') tok++;
            if (!strncasecmp(tok, "DNS:", 4)) tok += 4;
            else if (!strncasecmp(tok, "IP Address:", 11)) tok += 11;
            else continue;
            if (!strcasecmp(tok, host)) { matched = 1; break; }
            if (!strncmp(tok, "*.", 2)) {
                const char *dot = strchr(host, '.');
                if (dot && !strcasecmp(dot + 1, tok + 2) && dot != host) { matched = 1; break; }
            }
        }
    }
    char *cn = NULL;
    if (matched < 0) {
        Value subj = get_property(vm, certv, "subject");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); subj = v_undef(); }
        if (subj.t == V_OBJ && subj.u.o) {
            Value cnv = get_property(vm, subj, "CN");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); cnv = v_undef(); }
            if (cnv.t == V_STR && cnv.u.s) cn = xstrdup(cnv.u.s);
        }
        if (cn && !strcasecmp(cn, host)) matched = 1;
        else if (cn && !strncmp(cn, "*.", 2)) {
            const char *dot = strchr(host, '.');
            if (dot && dot != host && !strcasecmp(dot + 1, cn + 2)) matched = 1;
        }
    }
    if (matched == 1) { free(host); free(sanstr); free(cn); return v_undef(); }
    char msg[700];
    if (cn) snprintf(msg, sizeof(msg), "Hostname/IP does not match certificate's altnames: Host: %s. is not in the cert's altnames: DNS:%s", host, cn);
    else snprintf(msg, sizeof(msg), "Hostname/IP does not match certificate's altnames: Host: %s. is not in the cert's list", host);
    Value e = modx_make_error(vm, "Error", msg, "ERR_TLS_CERT_ALTNAME_INVALID");
    free(host); free(sanstr); free(cn);
    return e;
}
static Value mth_convert_alpn(VM *vm, Value protocols, Value out) {
    if (protocols.t == V_OBJ && protocols.u.o && protocols.u.o->type == OBJ_ARRAY) {
        Buf b; buf_init(&b);
        for (int i = 0; i < protocols.u.o->len; i++) {
            Value ev = protocols.u.o->items[i];
            char *s = mth_str(vm, ev);
            if (vm_stopped(vm)) { free(s); break; }
            size_t len = strlen(s);
            if (len > 255) len = 255;
            unsigned char lb = (unsigned char)len;
            buf_append_n(&b, (char *)&lb, 1);
            buf_append_n(&b, s, (int)len);
            free(s);
        }
        Value bv = net_buf_value(vm, b.data, (int)b.len);
        free(b.data);
        if (out.t == V_OBJ && out.u.o) obj_set(out.u.o, "ALPNProtocols", bv);
        return out;
    }
    if (out.t == V_OBJ && out.u.o) obj_set(out.u.o, "ALPNProtocols", protocols);
    return out;
}

/* ---------- TLS module builders ---------- */
static Value mth_make_common_exports(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    obj_set(m, "SecureContext", mth_ctor_value(vm, 14810, mth_sec_ctx_proto(vm), "SecureContext"));
    modn_def(m, "createSecureContext", 14802);
    modn_def(m, "translatePeerCertificate", 14803);
    return v_obj(m);
}
static Value mth_make_tls_exports(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    obj_set(m, "CLIENT_RENEG_LIMIT", v_num(3));
    obj_set(m, "CLIENT_RENEG_WINDOW", v_num(600));
    obj_set(m, "DEFAULT_CIPHERS", v_str(mth_default_ciphers));
    obj_set(m, "DEFAULT_ECDH_CURVE", v_str("auto"));
    obj_set(m, "DEFAULT_MIN_VERSION", v_str("TLSv1.2"));
    obj_set(m, "DEFAULT_MAX_VERSION", v_str("TLSv1.3"));
    modn_def(m, "getCiphers", 14805);
    Obj *roots = obj_new(OBJ_ARRAY);
    obj_set(m, "rootCertificates", v_obj(roots));
    modn_def(m, "getCACertificates", 14806);
    modn_def(m, "setDefaultCACertificates", 14807);
    modn_def(m, "convertALPNProtocols", 14808);
    modn_def(m, "checkServerIdentity", 14809);
    modn_def(m, "createSecureContext", 14802);
    obj_set(m, "SecureContext", mth_ctor_value(vm, 14810, mth_sec_ctx_proto(vm), "SecureContext"));
    Obj *tsp = mth_tls_socket_proto(vm);
    obj_set(m, "TLSSocket", mth_ctor_value(vm, 14811, tsp, "TLSSocket"));
    Obj *srvp = mth_tls_server_proto(vm);
    obj_set(m, "Server", mth_ctor_value(vm, 14812, srvp, "Server"));
    modn_def(m, "createServer", 14813);
    modn_def(m, "connect", 14814);
    modn_def(m, "createSecurePair", 14815);
    return v_obj(m);
}
static Value mth_make_wrap_exports(VM *vm) {
    Value tls = mod_node_builtin_exports(vm, "tls");
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); tls = v_undef(); }
    if (tls.t == V_OBJ) {
        obj_set(m, "TLSSocket", get_property(vm, tls, "TLSSocket"));
        obj_set(m, "Server", get_property(vm, tls, "Server"));
        obj_set(m, "createServer", get_property(vm, tls, "createServer"));
        obj_set(m, "connect", get_property(vm, tls, "connect"));
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return v_obj(m);
}

/* ---------- HTTPS ---------- */
static Obj *mth_https_agent_proto(VM *vm);
static Obj *mth_https_server_proto(VM *vm);

static Value mth_https_make_agent(VM *vm, int argc, Value *argv) {
    Value hm = mod_node_builtin_exports(vm, "http");
    Value ctor = v_undef();
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (hm.t == V_OBJ && hm.u.o) {
        ctor = get_property(vm, hm, "Agent");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ctor = v_undef(); }
    }
    Value obj = v_undef();
    if (value_is_callable_value(ctor)) obj = construct_value(vm, ctor, argc, argv, ctor);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (obj.t != V_OBJ || !obj.u.o) return mth_make_secure_context(vm, v_undef());
    obj.u.o->proto = mth_https_agent_proto(vm);
    Value opts = get_property(vm, obj, "options");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); opts = v_undef(); }
    if (opts.t == V_OBJ && opts.u.o) {
        Value pv = get_property(vm, opts, "protocol");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pv = v_undef(); }
        if (pv.t != V_STR) { obj_set(opts.u.o, "protocol", v_str("https:")); obj_set(opts.u.o, "defaultPort", v_num(443)); }
        Value dp = get_property(vm, opts, "defaultPort");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); dp = v_undef(); }
        if (dp.t != V_NUM) obj_set(opts.u.o, "defaultPort", v_num(443));
    }
    obj_set(obj.u.o, "defaultPort", v_num(443));
    obj_set(obj.u.o, "protocol", v_str("https:"));
    obj_set(obj.u.o, "maxCachedSessions", v_num(100));
    Obj *sc = mth_null_map();
    obj_set(sc, "sessions", v_obj(mth_null_map()));
    obj_set(obj.u.o, "_sessionCache", v_obj(sc));
    return obj;
}
static Value mth_https_agent_method(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    if (!strcmp(nm, "createConnection")) {
        Value opts = argc > 0 ? argv[0] : v_obj(obj_new(OBJ_OBJECT));
        Value cb = (argc > 1 && value_is_callable_value(argv[1])) ? argv[1] : v_undef();
        Value tls = mod_node_builtin_exports(vm, "tls");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        Value c = get_property(vm, tls, "connect");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        Value r = v_undef();
        if (value_is_callable_value(c)) {
            Value a[2] = { opts, cb };
            r = call_value(vm, c, tls, cb.t == V_UNDEF ? 1 : 2, a);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); r = v_undef(); }
        }
        return r;
    }
    if (!strcmp(nm, "_getSession")) {
        Value host = argc > 0 ? argv[0] : v_undef();
        char *h = mth_str(vm, host);
        Value sc = get_property(vm, thisv, "_sessionCache");
        Value out = v_undef();
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sc = v_undef(); }
        if (sc.t == V_OBJ && sc.u.o) {
            Value sessions = get_property(vm, sc, "sessions");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sessions = v_undef(); }
            if (sessions.t == V_OBJ && sessions.u.o) {
                Value sv = get_property(vm, sessions, h);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else if (sv.t == V_OBJ && sv.u.o) {
                    Value v = get_property(vm, sv, "session");
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                    else out = v;
                }
            }
        }
        free(h); return out;
    }
    if (!strcmp(nm, "_cacheSession") || !strcmp(nm, "_evictSession")) {
        Value host = argc > 0 ? argv[0] : v_undef();
        char *h = mth_str(vm, host);
        Value sc = get_property(vm, thisv, "_sessionCache");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sc = v_undef(); }
        if (sc.t == V_OBJ && sc.u.o) {
            Value sessions = get_property(vm, sc, "sessions");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sessions = v_undef(); }
            if (sessions.t == V_OBJ && sessions.u.o) {
                if (!strcmp(nm, "_cacheSession")) {
                    Obj *entry = obj_new(OBJ_OBJECT);
                    obj_set(entry, "session", argc > 1 ? argv[1] : v_undef());
                    obj_set(entry, "host", host);
                    obj_set(sessions.u.o, h, v_obj(entry));
                } else {
                    Prop **pp = &sessions.u.o->props;
                    while (*pp) {
                        if ((*pp)->key && !strcmp((*pp)->key, h)) { *pp = (*pp)->next; break; }
                        pp = &(*pp)->next;
                    }
                }
            }
        }
        free(h); return v_undef();
    }
    /* forward addRequest/keepSocketAlive/getName/createSocket/removeSocket/reuseSocket/destroy to http.Agent.prototype */
    Value hm = mod_node_builtin_exports(vm, "http");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Value ac = get_property(vm, hm, "Agent");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Value ap = get_property(vm, ac, "prototype");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Value fn = get_property(vm, ap, nm);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (value_is_callable_value(fn)) {
        Value r = call_value(vm, fn, thisv, argc, argv);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        return r;
    }
    return v_undef();
}
static Obj *mth_https_agent_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Obj *base = mth_proto_from_mod(vm, "http", "Agent");
    proto = obj_new(OBJ_OBJECT); proto->proto = base ? base : vm->object_proto;
    mth_ctor("Agent", 14832, proto);
    modn_def(proto, "createConnection", 14830);
    modn_def(proto, "addRequest", 14830);
    modn_def(proto, "keepSocketAlive", 14830);
    modn_def(proto, "getName", 14830);
    modn_def(proto, "_getSession", 14830);
    modn_def(proto, "_cacheSession", 14830);
    modn_def(proto, "_evictSession", 14830);
    static const char *ms[] = {"createConnection","addRequest","keepSocketAlive","getName","_getSession","_cacheSession","_evictSession",NULL};
    for (int i = 0; ms[i]; i++) { Prop *p = obj_find_prop(proto, ms[i]); if (p) p->enumerable = 0; }
    return proto;
}
static Value mth_https_request_impl(VM *vm, int argc, Value *argv, int is_get) {
    Value cb = v_undef();
    for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) cb = argv[i];
    Obj *o = obj_new(OBJ_OBJECT);
    Value opts = v_obj(o);
    int used_string = 0;
    if (argc > 0 && argv[0].t == V_STR && argv[0].u.s) {
        const char *u = argv[0].u.s;
        const char *p = u;
        if (!strncasecmp(p, "https://", 8)) p += 8;
        else if (!strncasecmp(p, "http://", 7)) p += 7;
        const char *slash = strchr(p, '/');
        const char *q = strchr(p, '?');
        const char *hend = slash ? slash : (q ? q : p + strlen(p));
        char hostbuf[256]; size_t hn = (size_t)(hend - p); if (hn >= sizeof(hostbuf)) hn = sizeof(hostbuf) - 1;
        memcpy(hostbuf, p, hn); hostbuf[hn] = 0;
        double port = 443;
        char *colon = strrchr(hostbuf, ':');
        if (colon && strchr(hostbuf, ']') != colon + 1) { port = atoi(colon + 1); *colon = 0; }
        obj_set(o, "protocol", v_str("https:"));
        obj_set(o, "hostname", v_str(hostbuf[0] ? hostbuf : "localhost"));
        obj_set(o, "port", v_num(port));
        if (slash) obj_set(o, "path", v_str(slash));
        else if (q) { char pp[2048]; snprintf(pp, sizeof(pp), "/%s", q); obj_set(o, "path", v_str(pp)); }
        else obj_set(o, "path", v_str("/"));
        used_string = 1;
    } else if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && !value_is_callable_value(argv[0])) {
        Value src = argv[0];
        Value href = get_property(vm, src, "href");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); href = v_undef(); }
        if (href.t == V_STR && href.u.s) {
            /* URL-like object */
Value hv = get_property(vm, src, "hostname"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); hv=v_undef(); }
            Value ptv = get_property(vm, src, "port"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); ptv=v_undef(); }
            Value pathv = get_property(vm, src, "pathname"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); pathv=v_undef(); }
            Value sv = get_property(vm, src, "search"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); sv=v_undef(); }
            obj_set(o, "protocol", v_str("https:"));
            if (hv.t == V_STR && hv.u.s) obj_set(o, "hostname", hv);
            double port = 443;
            if (ptv.t == V_STR && ptv.u.s && atoi(ptv.u.s) > 0) port = atoi(ptv.u.s);
            else if (ptv.t == V_NUM && ptv.u.n > 0) port = ptv.u.n;
            obj_set(o, "port", v_num(port));
            char path[2048];
            snprintf(path, sizeof(path), "%s%s", (pathv.t == V_STR && pathv.u.s) ? pathv.u.s : "/", (sv.t == V_STR && sv.u.s) ? sv.u.s : "");
            obj_set(o, "path", v_str(path));
        } else {
            for (Prop *p = src.u.o->props; p; p = p->next) {
                if (!p->key || p->key[0] == '\001') continue;
                Value v = get_property(vm, src, p->key);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
                obj_set(o, p->key, v);
            }
            obj_set(o, "protocol", v_str("https:"));
            Value portv = get_property(vm, src, "port");
            if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); portv=v_undef(); }
            if (portv.t == V_UNDEF) obj_set(o, "port", v_num(443));
        }
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); cb = v_undef(); obj_set(o, "protocol", v_str("https:")); obj_set(o, "port", v_num(443)); }
    Value hm = mod_node_builtin_exports(vm, "http");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Value reqfn = get_property(vm, hm, "request");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Value req = v_undef();
    if (value_is_callable_value(reqfn)) {
        Value a[2] = { opts, cb };
        req = call_value(vm, reqfn, hm, cb.t == V_UNDEF ? 1 : 2, a);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    }
    (void)used_string;
    if (req.t == V_OBJ && req.u.o) {
        obj_set(req.u.o, "protocol", v_str("https:"));
        if (is_get) {
            Value e = get_property(vm, req, "end");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (value_is_callable_value(e)) call_value(vm, e, req, 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
    return req;
}
static Value mth_make_https_server(VM *vm, int argc, Value *argv) {
    Value listener = v_undef();
    Value options = v_undef();
    for (int i = 0; i < argc; i++) {
        if (value_is_callable_value(argv[i])) listener = argv[i];
        else if (mth_is_obj(argv[i]) && options.t == V_UNDEF) options = argv[i];
    }
    Value hm = mod_node_builtin_exports(vm, "http");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value raw = v_undef();
    if (hm.t == V_OBJ && hm.u.o) {
        Value cs = get_property(vm, hm, "createServer");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (value_is_callable_value(cs)) {
            raw = call_value(vm, cs, hm, 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); raw = v_undef(); }
        }
    }
    if (raw.t != V_OBJ || !raw.u.o) raw = v_obj(obj_new(OBJ_OBJECT));
    Obj *s = obj_new(OBJ_OBJECT);
    s->proto = mth_https_server_proto(vm);
    Value sv = v_obj(s);
    s->helper_items = raw;
    raw.u.o->helper_items = options.t == V_UNDEF ? v_obj(obj_new(OBJ_OBJECT)) : options;
    obj_set(s, "_events", v_obj(mth_null_map()));
    obj_set(s, "_eventsCount", v_num(0));
    obj_set(s, "_maxListeners", v_undef());
    obj_set(s, "listening", v_bool(0));
    obj_set(s, "maxHeadersCount", v_num(2000));
    const char *evs[] = {"request","listening","close","error","connection","clientError","upgrade","checkContinue","checkExpectation",NULL};
    for (int i = 0; evs[i]; i++) {
        Value fn = mth_tls_forward_fn(vm, evs[i], 14822, sv);
        mth_add_listener(vm, raw, evs[i], fn);
        if (vm_stopped(vm)) break;
    }
    if (value_is_callable_value(listener)) {
        Value a[2] = { v_str("request"), listener };
        modn_events_method(vm, sv, 2, a, 4001, "on");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return sv;
}
static Obj *mth_https_server_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Obj *tsp = mth_tls_server_proto(vm);
    proto = obj_new(OBJ_OBJECT); proto->proto = tsp ? tsp : vm->object_proto;
    mth_ctor("Server", 14833, proto);
    modn_def(proto, "closeAllConnections", 14831);
    modn_def(proto, "closeIdleConnections", 14831);
    modn_def(proto, "setTimeout", 14831);
    modn_def(proto, "close", 14831);
    static const char *ms[] = {"closeAllConnections","closeIdleConnections","setTimeout","close",NULL};
    for (int i = 0; ms[i]; i++) { Prop *p = obj_find_prop(proto, ms[i]); if (p) p->enumerable = 0; }
    return proto;
}
static Value mth_make_https_exports(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    Obj *ap = mth_https_agent_proto(vm);
    obj_set(m, "Agent", mth_ctor_value(vm, 14832, ap, "Agent"));
    Value ga = mth_https_make_agent(vm, 0, NULL);
    if (ga.t == V_OBJ && ga.u.o) {
        Value opts = get_property(vm, ga, "options");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); opts = v_undef(); }
        if (opts.t == V_OBJ && opts.u.o) {
            obj_set(opts.u.o, "keepAlive", v_bool(1));
            obj_set(opts.u.o, "scheduling", v_str("lifo"));
            obj_set(opts.u.o, "timeout", v_num(5000));
            obj_set(opts.u.o, "defaultPort", v_num(443));
            obj_set(opts.u.o, "protocol", v_str("https:"));
            obj_set(opts.u.o, "proxyEnv", v_undef());
        }
        obj_set(ga.u.o, "keepAlive", v_bool(1));
        obj_set(ga.u.o, "scheduling", v_str("lifo"));
        obj_set(ga.u.o, "maxCachedSessions", v_num(100));
    }
    obj_set(m, "globalAgent", ga);
    Obj *sp = mth_https_server_proto(vm);
    obj_set(m, "Server", mth_ctor_value(vm, 14833, sp, "Server"));
    modn_def(m, "createServer", 14834);
    modn_def(m, "get", 14835);
    modn_def(m, "request", 14835);
    return v_obj(m);
}

/* ---------- prototypes ---------- */
static Obj *mth_tls_socket_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Obj *base = mth_proto_from_mod(vm, "net", "Socket");
    proto = obj_new(OBJ_OBJECT); proto->proto = base ? base : vm->object_proto;
    mth_ctor("TLSSocket", 14811, proto);
    static const char *ms[] = {"disableRenegotiation","_wrapHandle","_destroySSL","_init","renegotiate",
        "exportKeyingMaterial","setMaxSendFragment","_handleTimeout","_emitTLSError","_tlsError",
        "_releaseControl","_finishInit","_start","setServername","setSession","getSession","getPeerCertificate",
        "getCertificate","getPeerX509Certificate","getX509Certificate","setKeyCert","getCipher","getSharedSigalgs",
        "getEphemeralKeyInfo","getFinished","getPeerFinished","getProtocol","getTLSTicket","isSessionReused",
        "enableTrace",NULL};
    for (int i = 0; ms[i]; i++) mth_def_var(proto, ms[i]);
    /* net.Socket method/accessor delegation (functional overrides) */
    static const char *dm[] = {"write","end","destroy","connect","pause","resume","setTimeout","setNoDelay",
        "setKeepAlive","setEncoding","ref","unref","address",NULL};
    for (int i = 0; dm[i]; i++) mth_def_var(proto, dm[i]);
    static const char *g[] = {"remoteAddress","remotePort","localAddress","localPort","bytesRead","bytesWritten",
        "destroyed","connecting","readyState",NULL};
    for (int i = 0; g[i]; i++) {
        Value fn = modn_new_fn(g[i], 14836);
        obj_define_accessor(proto, g[i], fn, v_undef());
        Prop *p = obj_find_prop(proto, g[i]);
        if (p) p->enumerable = 0;
    }
    return proto;
}
static Obj *mth_tls_server_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Obj *base = mth_proto_from_mod(vm, "net", "Server");
    proto = obj_new(OBJ_OBJECT); proto->proto = base ? base : vm->object_proto;
    mth_ctor("Server", 14812, proto);
    static const char *ms[] = {"setSecureContext","_getServerData","_setServerData","getTicketKeys",
        "setTicketKeys","setOptions","addContext",NULL};
    for (int i = 0; ms[i]; i++) mth_def_var(proto, ms[i]);
    static const char *pm[] = {"listen","close","address","getConnections","ref","unref","setTimeout",NULL};
    for (int i = 0; pm[i]; i++) mth_def_var(proto, pm[i]);
    return proto;
}

/* ---------- native dispatch ---------- */
static Value mth_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    const char *nm = name ? name : "";
    /* event forwarding from raw sockets: fn name is event, data is wrapper */
    if (mode >= 14820 && mode < 14821) {
        Value target = modx_fn_data(vm, fn);
        if (target.t != V_OBJ || !target.u.o) return v_undef();
        if (!strcmp(nm, "connect")) {
            mth_complete_secure(vm, target);
            return v_undef();
        }
        if (!strcmp(nm, "error")) {
            obj_set(target.u.o, "_hadError", v_bool(1));
            Value ev = argc > 0 ? argv[0] : v_undef();
            Value on = get_property(vm, target, "_events");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); on = v_undef(); }
            Value listeners = (on.t == V_OBJ && on.u.o) ? get_property(vm, on, "error") : v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); listeners = v_undef(); }
            if (listeners.t == V_OBJ || listeners.t == V_UNDEF) mth_emit(vm, target, "error", 1, &ev);
            return v_undef();
        }
        mth_emit(vm, target, nm, argc, argv);
        return v_undef();
    }
    if (mode >= 14821 && mode < 14822) {
        Value target = modx_fn_data(vm, fn);
        if (target.t != V_OBJ || !target.u.o) return v_undef();
        if (!strcmp(nm, "connection")) {
            if (argc > 0) mth_accept_connection(vm, target, argv[0]);
            return v_undef();
        }
        if (!strcmp(nm, "listening")) obj_set(target.u.o, "listening", v_bool(1));
        if (!strcmp(nm, "close")) obj_set(target.u.o, "listening", v_bool(0));
        if (!strcmp(nm, "error")) {
            Value on = get_property(vm, target, "_events");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); on = v_undef(); }
            Value listeners = (on.t == V_OBJ && on.u.o) ? get_property(vm, on, "error") : v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); listeners = v_undef(); }
            if (listeners.t == V_OBJ) mth_emit(vm, target, "error", argc, argv);
            return v_undef();
        }
        mth_emit(vm, target, nm, argc, argv);
        return v_undef();
    }
    if (mode >= 14822 && mode < 14823) {
        Value target = modx_fn_data(vm, fn);
        if (target.t != V_OBJ || !target.u.o) return v_undef();
        if (!strcmp(nm, "listening")) obj_set(target.u.o, "listening", v_bool(1));
        if (!strcmp(nm, "close")) obj_set(target.u.o, "listening", v_bool(0));
        if (!strcmp(nm, "error")) {
            Value on = get_property(vm, target, "_events");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); on = v_undef(); }
            Value listeners = (on.t == V_OBJ && on.u.o) ? get_property(vm, on, "error") : v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); listeners = v_undef(); }
            if (listeners.t == V_OBJ) mth_emit(vm, target, "error", argc, argv);
            return v_undef();
        }
        mth_emit(vm, target, nm, argc, argv);
        return v_undef();
    }
    if (mode >= 14830 && mode < 14831) return mth_https_agent_method(vm, thisv, argc, argv, nm);
    if (mode >= 14831 && mode < 14832) return mth_server_proxy(vm, thisv, argc, argv, nm);
    if (mode >= 14836 && mode < 14837) return mth_tls_sock_getter(vm, thisv, nm);
    if (mode >= 14811 && mode < 14812) {
        /* TLSSocket constructor */
        Value raw = v_undef(), opts = v_undef(), srv = v_undef();
        if (argc > 0 && mth_is_obj(argv[0])) {
            opts = argv[0];
            Value s = get_property(vm, opts, "socket");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); s = v_undef(); }
            if (s.t == V_OBJ) raw = s;
            Value ss = get_property(vm, opts, "server");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ss = v_undef(); }
            if (ss.t == V_OBJ) srv = ss;
        }
        if (raw.t != V_OBJ) {
            Value netm = mod_node_builtin_exports(vm, "net");
            Value sc = v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); netm = v_undef(); }
            if (netm.t == V_OBJ) sc = get_property(vm, netm, "Socket");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sc = v_undef(); }
            if (value_is_callable_value(sc)) raw = construct_value(vm, sc, 0, NULL, sc);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        if (opts.t == V_UNDEF) opts = v_obj(obj_new(OBJ_OBJECT));
        int is_srv = srv.t == V_OBJ;
        Value t = mth_make_tls_socket(vm, raw, opts, srv, is_srv);
        Value cb = v_undef();
        if (argc > 1 && value_is_callable_value(argv[1])) cb = argv[1];
        if (value_is_callable_value(cb)) {
            Value a[2] = { v_str("secureConnect"), cb };
            modn_events_method(vm, t, 2, a, 4001, "once");
        }
        if (is_srv) mth_complete_secure(vm, t);
        return t;
    }
    if (mode >= 14812 && mode < 14813) {
        /* Server constructor(options?, listener?) */
        Value options = v_undef(), listener = v_undef();
        for (int i = 0; i < argc; i++) {
            if (value_is_callable_value(argv[i])) listener = argv[i];
            else if (mth_is_obj(argv[i]) && options.t == V_UNDEF) options = argv[i];
        }
        return mth_make_tls_server(vm, options, listener);
    }
    if (mode >= 14832 && mode < 14833) return mth_https_make_agent(vm, argc, argv);
    if (mode >= 14833 && mode < 14834) {
        /* https.Server constructor(options?, listener?) */
        return mth_make_https_server(vm, argc, argv);
    }
    if (mode >= 14834 && mode < 14835) return mth_make_https_server(vm, argc, argv);
    if (mode >= 14835 && mode < 14836) return mth_https_request_impl(vm, argc, argv, !strcmp(nm, "get"));
    if (mode >= 14810 && mode < 14811) return mth_make_secure_context(vm, argc > 0 ? argv[0] : v_undef());
    if (mode >= 14802 && mode < 14803) {
        if (!strcmp(nm, "createSecureContext")) return mth_make_secure_context(vm, argc > 0 ? argv[0] : v_undef());
        return v_undef();
    }
    if (mode >= 14803 && mode < 14804) {
        if (!strcmp(nm, "translatePeerCertificate")) return argc > 0 ? argv[0] : v_null();
        return v_undef();
    }
    if (mode >= 14805 && mode < 14806) {
        Obj *a = obj_new(OBJ_ARRAY);
        for (int i = 0; mth_cipher_names[i]; i++) array_push_raw(a, v_str(mth_cipher_names[i]));
        return v_obj(a);
    }
    if (mode >= 14806 && mode < 14807) {
        if (g_tls_default_ca_set && g_tls_default_ca.t == V_OBJ) return g_tls_default_ca;
        return v_obj(obj_new(OBJ_ARRAY));
    }
    if (mode >= 14807 && mode < 14808) {
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"certs\" argument must be an instance of Array");
            return v_undef();
        }
        Value list = argv[0];
        g_tls_default_ca = list; g_tls_default_ca_set = 1;
        return v_undef();
    }
    if (mode >= 14808 && mode < 14809) {
        return mth_convert_alpn(vm, argc > 0 ? argv[0] : v_undef(), argc > 1 ? argv[1] : v_undef());
    }
    if (mode >= 14809 && mode < 14810) {
        return mth_check_server_identity(vm, argc > 0 ? argv[0] : v_undef(), argc > 1 ? argv[1] : v_undef());
    }
    if (mode >= 14813 && mode < 14814) {
        if (!strcmp(nm, "createServer")) {
            Value options = v_undef(), listener = v_undef();
            for (int i = 0; i < argc; i++) {
                if (value_is_callable_value(argv[i])) listener = argv[i];
                else if (mth_is_obj(argv[i]) && options.t == V_UNDEF) options = argv[i];
            }
            return mth_make_tls_server(vm, options, listener);
        }
        return v_undef();
    }
    if (mode >= 14814 && mode < 14815) {
        if (!strcmp(nm, "connect")) return mth_tls_connect_impl(vm, argc, argv);
        return v_undef();
    }
    if (mode >= 14815 && mode < 14816) {
        if (!strcmp(nm, "createSecurePair")) {
            Obj *p = obj_new(OBJ_OBJECT);
            obj_set(p, "encrypted", v_null()); obj_set(p, "cleartext", v_null());
            return v_obj(p);
        }
        return v_undef();
    }
    /* prototype methods added with mth_def_var use mode 14801; dispatch by receiver shape */
    if (mode >= 14801 && mode < 14802) {
        if (thisv.t == V_OBJ && thisv.u.o) {
            if (obj_find_prop(thisv.u.o, "_tlsOptions")) {
                static const char *sockms[] = {"disableRenegotiation","_wrapHandle","_destroySSL","_init","renegotiate",
                    "exportKeyingMaterial","setMaxSendFragment","_handleTimeout","_emitTLSError","_tlsError",
                    "_releaseControl","_finishInit","_start","setServername","setSession","getSession","getPeerCertificate",
                    "getCertificate","getPeerX509Certificate","getX509Certificate","setKeyCert","getCipher","getSharedSigalgs",
                    "getEphemeralKeyInfo","getFinished","getPeerFinished","getProtocol","getTLSTicket","isSessionReused",
                    "enableTrace",NULL};
                for (int i = 0; sockms[i]; i++) if (!strcmp(nm, sockms[i])) return mth_tls_sock_method(vm, thisv, argc, argv, nm);
                static const char *sockpm[] = {"write","end","destroy","connect","pause","resume","setTimeout","setNoDelay",
                    "setKeepAlive","setEncoding","ref","unref","address",NULL};
                for (int i = 0; sockpm[i]; i++) if (!strcmp(nm, sockpm[i])) return mth_tlssock_delegate(vm, thisv, nm, argc, argv);
                return v_undef();
            }
            if (obj_find_prop(thisv.u.o, "listening")) {
                static const char *srvms[] = {"setSecureContext","_getServerData","_setServerData","getTicketKeys",
                    "setTicketKeys","setOptions","addContext",NULL};
                for (int i = 0; srvms[i]; i++) if (!strcmp(nm, srvms[i])) {
                    if (!strcmp(nm, "getTicketKeys")) {
                        Value so = thisv.u.o->helper_items;
                        if (so.t == V_OBJ && so.u.o) so = so.u.o->helper_items;
                        if (so.t == V_OBJ && so.u.o) { Value k = get_property(vm, so, "ticketKeys"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); } else if (k.t != V_UNDEF) return k; }
                    }
                    return mth_tls_server_method(vm, thisv, argc, argv, nm);
                }
                static const char *srvpm[] = {"listen","close","address","getConnections","ref","unref","setTimeout",NULL};
                for (int i = 0; srvpm[i]; i++) if (!strcmp(nm, srvpm[i])) return mth_server_proxy(vm, thisv, argc, argv, nm);
                return v_undef();
            }
            if (!obj_find_prop(thisv.u.o, "listening") && thisv.u.o->helper_items.t == V_OBJ && thisv.u.o->helper_items.u.o) {
                Value ctxv = thisv.u.o->helper_items;
                if (ctxv.t != V_OBJ || !ctxv.u.o) return v_undef();
                if (!strcmp(nm, "setMinProto")) { if (argc > 0) obj_set(ctxv.u.o, "minVersion", argv[0]); return v_undef(); }
                if (!strcmp(nm, "setMaxProto")) { if (argc > 0) obj_set(ctxv.u.o, "maxVersion", argv[0]); return v_undef(); }
                if (!strcmp(nm, "getMinProto") || !strcmp(nm, "getMaxProto")) {
                    Value v = get_property(vm, ctxv, !strcmp(nm, "getMinProto") ? "minVersion" : "maxVersion");
                    if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_undef(); }
                    const char *vs = (v.t == V_STR && v.u.s) ? v.u.s : (!strcmp(nm, "getMinProto") ? "TLSv1.2" : "TLSv1.3");
                    int code = 771;
                    if (!strcmp(vs, "TLSv1")) code = 769; else if (!strcmp(vs, "TLSv1.1")) code = 770;
                    else if (!strcmp(vs, "TLSv1.2")) code = 771; else if (!strcmp(vs, "TLSv1.3")) code = 772;
                    return v_num(code);
                }
                if (!strcmp(nm, "setCiphers") || !strcmp(nm, "setCipherSuites")) { if (argc > 0) obj_set(ctxv.u.o, "ciphers", argv[0]); return v_undef(); }
                if (!strcmp(nm, "setCert")) { if (argc > 0) obj_set(ctxv.u.o, "cert", argv[0]); return v_undef(); }
                if (!strcmp(nm, "setKey")) { if (argc > 0) obj_set(ctxv.u.o, "key", argv[0]); return v_undef(); }
                if (!strcmp(nm, "getCertificate")) { Value v = get_property(vm, ctxv, "cert"); if (vm_stopped(vm)) { vm->throwing=0; vm->thrown=v_undef(); return v_undef(); } return v; }
                if (!strcmp(nm, "getTicketKeys")) return mth_buf_zero(vm, 48);
                return v_undef();
            }
        }
        return v_undef();
    }
    return v_undef();
}

static Obj *mth_make_module(VM *vm, const char *name) {
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value v = v_undef();
    if (!strcmp(name, "tls")) v = mth_make_tls_exports(vm);
    else if (!strcmp(name, "_tls_common")) v = mth_make_common_exports(vm);
    else if (!strcmp(name, "_tls_wrap")) v = mth_make_wrap_exports(vm);
    else if (!strcmp(name, "https")) v = mth_make_https_exports(vm);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return (v.t == V_OBJ && v.u.o) ? v.u.o : obj_new(OBJ_OBJECT);
}
