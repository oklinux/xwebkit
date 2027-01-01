/* ===================== Node crypto KeyObject / SecretKeyObject ===================== */
static Value ncok_equal(VM *vm, Value thisv, Value other);
static Value ncok_export(VM *vm, Value thisv, Value optv);
static Value ncok_from_cryptokey(VM *vm, Value cv);
static Value ncok_to_crypto_key(VM *vm, Value thisv, int argc, Value *argv);
static int ncko_kind_is(VM *vm, Value v, const char *kind) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Value k = get_property(vm, v, "\001_ko_kind");
    return k.t == V_STR && k.u.s && !strcmp(k.u.s, kind);
}
static int ncko_is_keyobject(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Value k = get_property(vm, v, "\001_ko_kind");
    return k.t == V_STR && k.u.s && (!strcmp(k.u.s, "secret") || !strcmp(k.u.s, "private") || !strcmp(k.u.s, "public"));
}
static int ncko_get_data(VM *vm, Value v, unsigned char **out, size_t *outlen) {
    *out = NULL; *outlen = 0;
    if (!ncko_kind_is(vm, v, "secret")) return 0;
    Value dv = get_property(vm, v, "\001_ko_data");
    if (dv.t != V_OBJ || !dv.u.o) return 0;
    return zlib_input_bytes(vm, dv, out, outlen);
}
static Obj *ncko_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_ko_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    modn_def(p, "export", 13303);
    modn_def(p, "equals", 13302);
    modn_def(p, "toCryptoKey", 13307);
    env_define(vm->global, "\001_ko_proto", v_obj(p));
    return p;
}
static Obj *ncko_secret_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_ko_secret_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = ncko_proto(vm);
    env_define(vm->global, "\001_ko_secret_proto", v_obj(p));
    return p;
}
static void ncko_hide_prop(Obj *o, const char *k, Value v) {
    obj_set(o, k, v);
    Prop *p = obj_find_prop(o, k);
    if (p) p->enumerable = 0;
}
static Value ncko_make(VM *vm, const unsigned char *data, size_t n) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = ncko_secret_proto(vm);
    ncko_hide_prop(o, "\001_ko_kind", v_str("secret"));
    ncko_hide_prop(o, "\001_ko_data", zlib_buffer_from(vm, data, n));
    ncko_hide_prop(o, "type", v_str("secret"));
    ncko_hide_prop(o, "symmetricKeySize", v_num((double)n));
    return v_obj(o);
}
static Value modko_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn; (void)name;
    if (mode >= 13300 && mode < 13301) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The argument 'type' is invalid. Received undefined");
        return v_undef();
    }
    if (mode >= 13301 && mode < 13302) {
        if (argc < 1) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be of type string or an instance of Buffer, TypedArray, or DataView");
            return v_undef();
        }
        unsigned char *p = NULL; size_t n = 0;
        if (!node_crypto_bytes(vm, argv[0], v_undef(), &p, &n)) return v_undef();
        Value r = ncko_make(vm, p ? p : (const unsigned char *)"", n);
        free(p);
        return r;
    }
    if (mode >= 13302 && mode < 13303) {
        if (thisv.t != V_OBJ || !ncko_is_keyobject(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (!ncko_kind_is(vm, thisv, "secret")) return ncok_equal(vm, thisv, argc > 0 ? argv[0] : v_undef());
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || !ncko_is_keyobject(vm, argv[0])) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"otherKey\" argument must be an instance of KeyObject");
            return v_undef();
        }
        unsigned char *a = NULL, *b = NULL; size_t an = 0, bn = 0;
        if (!ncko_get_data(vm, thisv, &a, &an)) return v_undef();
        if (!ncko_get_data(vm, argv[0], &b, &bn)) { free(a); return v_undef(); }
        if (an != bn) { free(a); free(b); return v_bool(0); }
        unsigned char diff = 0;
        for (size_t i = 0; i < an; i++) diff |= (unsigned char)(a[i] ^ b[i]);
        free(a); free(b);
        return v_bool(diff == 0);
    }
    if (mode >= 13303 && mode < 13304) {
        if (thisv.t != V_OBJ || !ncko_is_keyobject(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (!ncko_kind_is(vm, thisv, "secret")) return ncok_export(vm, thisv, argc > 0 ? argv[0] : v_undef());
        unsigned char *p = NULL; size_t n = 0;
        if (!ncko_get_data(vm, thisv, &p, &n)) return v_undef();
        Value optv = argc > 0 ? argv[0] : v_undef();
        Value fmtv = v_undef();
        if (optv.t == V_OBJ && optv.u.o) fmtv = get_property(vm, optv, "format");
        if (fmtv.t == V_STR && fmtv.u.s && !strcmp(fmtv.u.s, "jwk")) {
            Buf b; buf_init(&b);
            modb_dec_bytes(p ? p : (const unsigned char *)"", (int)n, MODB_ENC_B64URL, &b);
            char *s = buf_take(&b);
            Obj *o = obj_new(OBJ_OBJECT);
            if (vm->object_proto) o->proto = vm->object_proto;
            obj_set(o, "kty", v_str("oct"));
            obj_set(o, "k", v_str(s ? s : ""));
            free(s); free(p);
            return v_obj(o);
        }
        if (fmtv.t == V_UNDEF || fmtv.t == V_NULL || (fmtv.t == V_STR && fmtv.u.s && !strcmp(fmtv.u.s, "buffer"))) {
            Value r = zlib_buffer_from(vm, p ? p : (const unsigned char *)"", n);
            free(p);
            return r;
        }
        char msg[220];
        snprintf(msg, sizeof(msg), "The property 'options.format' must be one of: undefined, 'buffer', 'jwk'. Received '%s'", (fmtv.t == V_STR && fmtv.u.s) ? fmtv.u.s : "undefined");
        free(p);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        return v_undef();
    }
    if (mode >= 13304 && mode < 13305) {
        if (argc >= 1 && crypto_key_valid(argv[0])) return ncok_from_cryptokey(vm, argv[0]);
        const char *inst = "Object";
        if (argc >= 1 && ncko_is_keyobject(vm, argv[0])) {
            if (ncko_kind_is(vm, argv[0], "secret")) inst = "SecretKeyObject";
            else if (ncko_kind_is(vm, argv[0], "private")) inst = "PrivateKeyObject";
            else inst = "PublicKeyObject";
        }
        char msg[192];
        snprintf(msg, sizeof(msg), "The \"key\" argument must be an instance of CryptoKey. Received an instance of %s", inst);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    if (mode >= 13305 && mode < 13306) {
        static const char *curves[] = {
            "Oakley-EC2N-3","Oakley-EC2N-4","SM2","brainpoolP160r1","brainpoolP160t1","brainpoolP192r1",
            "brainpoolP192t1","brainpoolP224r1","brainpoolP224t1","brainpoolP256r1","brainpoolP256t1","brainpoolP320r1",
            "brainpoolP320t1","brainpoolP384r1","brainpoolP384t1","brainpoolP512r1","brainpoolP512t1","c2pnb163v1",
            "c2pnb163v2","c2pnb163v3","c2pnb176v1","c2pnb208w1","c2pnb272w1","c2pnb304w1","c2pnb368w1","c2tnb191v1",
            "c2tnb191v2","c2tnb191v3","c2tnb239v1","c2tnb239v2","c2tnb239v3","c2tnb359v1","c2tnb431r1",
            "prime192v1","prime192v2","prime192v3","prime239v1","prime239v2","prime239v3","prime256v1",
            "secp112r1","secp112r2","secp128r1","secp128r2","secp160k1","secp160r1","secp160r2","secp192k1",
            "secp224k1","secp224r1","secp256k1","secp384r1","secp521r1","sect113r1","sect113r2","sect131r1",
            "sect131r2","sect163k1","sect163r1","sect163r2","sect193r1","sect193r2","sect233k1","sect233r1",
            "sect239k1","sect283k1","sect283r1","sect409k1","sect409r1","sect571k1","sect571r1",
            "wap-wsg-idm-ecid-wtls1","wap-wsg-idm-ecid-wtls10","wap-wsg-idm-ecid-wtls11","wap-wsg-idm-ecid-wtls12",
            "wap-wsg-idm-ecid-wtls3","wap-wsg-idm-ecid-wtls4","wap-wsg-idm-ecid-wtls5","wap-wsg-idm-ecid-wtls6",
            "wap-wsg-idm-ecid-wtls7","wap-wsg-idm-ecid-wtls8","wap-wsg-idm-ecid-wtls9",NULL
        };
        Obj *a = obj_new(OBJ_ARRAY);
        for (int i = 0; curves[i]; i++) array_push_raw(a, v_str(curves[i]));
        return v_obj(a);
    }
    if (mode >= 13306 && mode < 13307) {
        Value wc = env_get(vm->global, "crypto");
        if (!(wc.t == V_OBJ && wc.u.o)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        return crypto_get_random_values(vm, wc, argc, argv);
    }
    if (mode >= 13307 && mode < 13308) {
        if (thisv.t != V_OBJ || !ncko_is_keyobject(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        return ncok_to_crypto_key(vm, thisv, argc, argv);
    }
    return v_undef();
}
