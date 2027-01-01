/* c-JSC Node compatibility: crypto legacy/completion APIs (pure C99).
 * Certificate (SPKAC), diffieHellman, generateKey(Sync), secureHeapUsed,
 * setEngine, Hash/Hmac/Cipheriv/Decipheriv constructors. */

typedef struct {
    unsigned char *der;
    size_t dn;
    size_t pkc_off, pkc_len;
    size_t spki_off, spki_len;
    size_t chal_off, chal_len;
    size_t sig_off, sig_len;
    int hw;
} NclegSpkac;

static const char *ncleg_recv_desc(Value v, char *buf, size_t cap) {
    if (v.t == V_UNDEF) return "undefined";
    if (v.t == V_NULL) return "null";
    if (v.t == V_BOOL) return v.u.b ? "type boolean (true)" : "type boolean (false)";
    if (v.t == V_NUM) { snprintf(buf, cap, "type number (%.15g)", v.u.n); return buf; }
    if (v.t == V_STR) { snprintf(buf, cap, "type string ('%.12s')", v.u.s ? v.u.s : ""); return buf; }
    return "an instance of Object";
}

static const char *ncleg_val_desc(Value v, char *buf, size_t cap) {
    if (v.t == V_UNDEF) return "undefined";
    if (v.t == V_NULL) return "null";
    if (v.t == V_BOOL) return v.u.b ? "true" : "false";
    if (v.t == V_NUM) { snprintf(buf, cap, "%.15g", v.u.n); return buf; }
    if (v.t == V_STR) { snprintf(buf, cap, "'%s'", v.u.s ? v.u.s : ""); return buf; }
    return "an instance of Object";
}

static int ncleg_sig_oid_to_hw(const unsigned char *oid, size_t ol) {
    static const unsigned char md5[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x04};
    static const unsigned char sha1[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x05};
    static const unsigned char sha256[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0b};
    static const unsigned char sha384[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0c};
    static const unsigned char sha512[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0d};
    if (ol == sizeof(md5) && !memcmp(oid, md5, ol)) return 7;
    if (ol == sizeof(sha1) && !memcmp(oid, sha1, ol)) return 0;
    if (ol == sizeof(sha256) && !memcmp(oid, sha256, ol)) return 1;
    if (ol == sizeof(sha384) && !memcmp(oid, sha384, ol)) return 2;
    if (ol == sizeof(sha512) && !memcmp(oid, sha512, ol)) return 3;
    return -1;
}

static int ncleg_spkac_parse(unsigned char *der, size_t dn, NclegSpkac *o) {
    memset(o, 0, sizeof(*o));
    o->der = der; o->dn = dn; o->hw = -1;
    const unsigned char *q = der, *end = der + dn, *v; int t; size_t l;
    if (!der_next(&q, end, &t, &v, &l) || t != 0x30) return 0;
    const unsigned char *p = v, *pe = v + l;
    const unsigned char *pkcstart = p, *pkcv; size_t pkcl;
    if (!der_next(&p, pe, &t, &pkcv, &pkcl) || t != 0x30) return 0;
    o->pkc_off = (size_t)(pkcstart - der);
    o->pkc_len = (size_t)(pkcv + pkcl - pkcstart);
    const unsigned char *algv; size_t algl;
    if (!der_next(&p, pe, &t, &algv, &algl) || t != 0x30) return 0;
    const unsigned char *ap = algv, *ae = algv + algl, *oid; size_t ol;
    if (!der_next(&ap, ae, &t, &oid, &ol) || t != 0x06) return 0;
    o->hw = ncleg_sig_oid_to_hw(oid, ol);
    if (o->hw < 0) return 0;
    const unsigned char *sigv; size_t sigl;
    if (!der_next(&p, pe, &t, &sigv, &sigl) || t != 0x03 || sigl < 2 || sigv[0] != 0) return 0;
    o->sig_off = (size_t)(sigv + 1 - der);
    o->sig_len = sigl - 1;
    const unsigned char *pp = pkcv, *ppe = pkcv + pkcl, *spkistart = pp, *spkiv; size_t spkil;
    if (!der_next(&pp, ppe, &t, &spkiv, &spkil) || t != 0x30) return 0;
    o->spki_off = (size_t)(spkistart - der);
    o->spki_len = (size_t)(spkiv + spkil - spkistart);
    const unsigned char *chv; size_t chl;
    if (!der_next(&pp, ppe, &t, &chv, &chl) || t != 0x16) return 0;
    o->chal_off = (size_t)(chv - der);
    o->chal_len = chl;
    return 1;
}

static int ncleg_spkac_input(VM *vm, Value v, unsigned char **out, size_t *outn, int *empty) {
    *out = NULL; *outn = 0; *empty = 0;
    unsigned char *raw = NULL; size_t rn = 0;
    if (v.t == V_STR) {
        if (!v.u.s) return 1;
        rn = strlen(v.u.s);
        raw = (unsigned char *)malloc(rn ? rn : 1);
        if (rn) memcpy(raw, v.u.s, rn);
    } else if (v.t == V_OBJ && v.u.o && (v.u.o->is_arraybuffer || v.u.o->ta_kind > 0 || v.u.o->is_dataview)) {
        raw = crypto_bs_copy(v, &rn);
        if (!raw) return 0;
    } else {
        char rb[64]; const char *rd = ncleg_recv_desc(v, rb, sizeof(rb));
        char msg[256];
        snprintf(msg, sizeof(msg), "The \"spkac\" argument must be of type string or an instance of ArrayBuffer, Buffer, TypedArray, or DataView. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return 0;
    }
    if (rn == 0) { free(raw); *empty = 1; return 1; }
    char *clean = (char *)malloc(rn + 1);
    size_t cn = 0;
    for (size_t i = 0; i < rn; i++) {
        unsigned char c = raw[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        clean[cn++] = (char)c;
    }
    clean[cn] = 0;
    free(raw);
    unsigned char *b = rsa_b64url_dec(clean, outn);
    free(clean);
    if (!b || *outn == 0) { free(b); *outn = 0; return 1; }
    *out = b;
    return 1;
}

static int ncleg_verify_md5_rsa(Obj *key, const unsigned char *msg, size_t mlen,
                                const unsigned char *sig, size_t sn) {
    RBig N, E;
    if (!ncok_rsa_pub_parts(key, &N, &E)) return 0;
    int k = (rb_bitlen(&N) + 7) / 8;
    if (sn != (size_t)k) return 0;
    RBig s; rb_from_bytes(&s, sig, sn);
    if (rb_cmp(&s, &N) >= 0) return 0;
    RBig m; rb_modpow(&s, &E, &N, &m);
    static const unsigned char prefix[] = {0x30,0x20,0x30,0x0c,0x06,0x08,0x2a,0x86,0x48,0x86,0xf7,0x0d,0x02,0x05,0x05,0x00,0x04,0x10};
    size_t need = 3 + 8 + sizeof(prefix) + 16;
    if ((size_t)k < need) return 0;
    unsigned char *em = (unsigned char *)malloc((size_t)k);
    rb_to_bytes(&m, em, (size_t)k);
    unsigned char dig[16]; node_md5_digest(msg, mlen, dig);
    size_t ps = (size_t)k - 3 - sizeof(prefix) - 16;
    int ok = em[0] == 0 && em[1] == 1 && ps >= 8;
    for (size_t i = 0; ok && i < ps; i++) if (em[2 + i] != 0xff) ok = 0;
    if (ok && em[2 + ps] != 0) ok = 0;
    if (ok && memcmp(em + 3 + ps, prefix, sizeof(prefix)) != 0) ok = 0;
    if (ok && memcmp(em + 3 + ps + sizeof(prefix), dig, 16) != 0) ok = 0;
    free(em);
    return ok;
}

static Value ncleg_cert_call(VM *vm, int argc, Value *argv, int which) {
    Value arg = argc > 0 ? argv[0] : v_undef();
    unsigned char *der = NULL; size_t dn = 0; int empty = 0;
    if (!ncleg_spkac_input(vm, arg, &der, &dn, &empty)) return v_undef();
    if (empty) { free(der); return v_str(""); }
    NclegSpkac sp;
    int ok = der && dn > 0 && ncleg_spkac_parse(der, dn, &sp);
    if (!ok) {
        free(der);
        return which == 0 ? v_bool(0) : v_str("");
    }
    if (which == 1) {
        Value res = zlib_buffer_from(vm, der + sp.chal_off, sp.chal_len);
        free(der);
        return res;
    }
    if (which == 2) {
        Value pem = ncok_pem_encode(vm, "PUBLIC KEY", der + sp.spki_off, sp.spki_len);
        char *s = value_to_cstring(vm, pem);
        Value buf = zlib_buffer_from(vm, (const unsigned char *)(s ? s : ""), s ? strlen(s) : 0);
        free(s); free(der);
        return buf;
    }
    int verified = 0;
    Obj *key = ncok_parse_pub_der(vm, der + sp.spki_off, sp.spki_len);
    if (key && !vm_stopped(vm)) {
        if (sp.hw == 7)
            verified = ncleg_verify_md5_rsa(key, der + sp.pkc_off, sp.pkc_len, der + sp.sig_off, sp.sig_len);
        else {
            int r = ncok_verify_raw(vm, key, sp.hw, der + sp.pkc_off, sp.pkc_len,
                                    der + sp.sig_off, sp.sig_len, 1, 0);
            if (r == 1) verified = 1;
        }
    }
    if (vm_stopped(vm) && vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    free(der);
    return v_bool(verified);
}

/* ---------------- diffieHellman ---------------- */
static Value ncleg_diffie_hellman(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->is_arraybuffer
        || argv[0].u.o->ta_kind > 0 || argv[0].u.o->is_dataview) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc > 0 ? argv[0] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"options\" argument must be of type object. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Value opt = argv[0];
    Value priv = get_property(vm, opt, "privateKey");
    Value pub = get_property(vm, opt, "publicKey");
    if (!ncko_is_keyobject(vm, priv)) {
        char rb[64]; const char *rd = ncleg_val_desc(priv, rb, sizeof(rb));
        char msg[200];
        snprintf(msg, sizeof(msg), "The property 'options.privateKey' is invalid. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        return v_undef();
    }
    if (!ncko_is_keyobject(vm, pub)) {
        char rb[64]; const char *rd = ncleg_val_desc(pub, rb, sizeof(rb));
        char msg[200];
        snprintf(msg, sizeof(msg), "The property 'options.publicKey' is invalid. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        return v_undef();
    }
    int pk = ncok_kind(vm, priv);
    if (pk != 2) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Invalid key object type %s, expected private.", pk == 1 ? "public" : "secret");
        modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", msg);
        return v_undef();
    }
    int uk = ncok_kind(vm, pub);
    if (uk == 3) {
        modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid key object type secret, expected private or public.");
        return v_undef();
    }
    const char *pt = ncok_ctype(vm, priv.u.o);
    const char *ut = ncok_ctype(vm, pub.u.o);
    if (strcmp(pt, ut) != 0) {
        char msg[200];
        snprintf(msg, sizeof(msg), "Incompatible key types for Diffie-Hellman: %s and %s", pt, ut);
        modn_throw_code(vm, "Error", "ERR_CRYPTO_INCOMPATIBLE_KEY", msg);
        return v_undef();
    }
    if (!strcmp(pt, "x25519")) {
        unsigned char d[32], x[32], out[32];
        if (!ncok_get_fixed(priv.u.o, "__d", d, 32) || !ncok_get_fixed(pub.u.o, "__x", x, 32)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to derive key");
            return v_undef();
        }
        XCtx c; xw_ctx_init(&c);
        if (!xw_scalar_mult(&c, out, d, x)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to derive key");
            return v_undef();
        }
        return zlib_buffer_from(vm, out, 32);
    }
    if (!strcmp(pt, "ec")) {
        Value pcv = obj_get(priv.u.o, "__ec_curve"), ucv = obj_get(pub.u.o, "__ec_curve");
        const char *pcn = (pcv.t == V_STR && pcv.u.s) ? pcv.u.s : "";
        const char *ucn = (ucv.t == V_STR && ucv.u.s) ? ucv.u.s : "";
        if (strcmp(pcn, ucn) != 0) {
            modn_throw_code(vm, "Error", "ERR_OSSL_MISMATCHING_DOMAIN_PARAMETERS", "error:1C8000CB:Provider routines::mismatching domain parameters");
            return v_undef();
        }
        int cid = ec_curve_id(pcn);
        if (cid < 0) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to derive key");
            return v_undef();
        }
        EcCtx c; ec_ctx_init(&c, cid);
        unsigned char *db = (unsigned char *)malloc((size_t)c.bytes), *xb = (unsigned char *)malloc((size_t)c.bytes), *yb = (unsigned char *)malloc((size_t)c.bytes);
        if (!ncok_get_fixed(priv.u.o, "__ec_d", db, (size_t)c.bytes) || !ncok_get_fixed(pub.u.o, "__ec_x", xb, (size_t)c.bytes)
            || !ncok_get_fixed(pub.u.o, "__ec_y", yb, (size_t)c.bytes)) {
            free(db); free(xb); free(yb);
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to derive key");
            return v_undef();
        }
        unsigned char *raw = (unsigned char *)malloc((size_t)(1 + 2 * c.bytes));
        raw[0] = 0x04; memcpy(raw + 1, xb, (size_t)c.bytes); memcpy(raw + 1 + c.bytes, yb, (size_t)c.bytes);
        RBig d, xm, ym;
        rb_from_bytes(&d, db, (size_t)c.bytes);
        free(db); free(xb); free(yb);
        if (rb_cmp(&d, &c.n) >= 0) {
            free(raw);
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to derive key");
            return v_undef();
        }
        int okp = ec_parse_point_m(&c, raw, (size_t)(1 + 2 * c.bytes), &xm, &ym);
        free(raw);
        if (!okp) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to derive key");
            return v_undef();
        }
        EcPoint Q, S; ec_pmake(&c, &xm, &ym, &Q);
        ec_pmul(&c, &Q, &d, &S);
        RBig rx, ry;
        if (S.inf || !ec_point_affine(&c, &S, &rx, &ry)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to derive key");
            return v_undef();
        }
        unsigned char *out = (unsigned char *)malloc((size_t)c.bytes);
        rb_to_bytes(&rx, out, (size_t)c.bytes);
        Value res = zlib_buffer_from(vm, out, (size_t)c.bytes);
        free(out);
        return res;
    }
    modn_throw_code(vm, "Error", "ERR_CRYPTO_INCOMPATIBLE_KEY", "Incompatible key types for Diffie-Hellman");
    return v_undef();
}

/* ---------------- generateKey / generateKeySync ---------------- */
static int ncleg_key_length(VM *vm, Value typev, Value opt, int *bytes_out) {
    char *type = value_to_cstring(vm, typev);
    int ok = 1;
    if (!type) type = xstrdup("");
    if (!strcmp(type, "aes")) {
        Value lv = get_property(vm, opt, "length");
        double d = value_to_number(lv);
        int bad = 0;
        char recv[64];
        if (lv.t == V_UNDEF) snprintf(recv, sizeof(recv), "undefined");
        else if (lv.t == V_NUM) snprintf(recv, sizeof(recv), "%.15g", lv.u.n);
        else { snprintf(recv, sizeof(recv), "%.15g", d); bad = 1; }
        if (lv.t == V_UNDEF || bad || (d != 128 && d != 192 && d != 256)) {
            char msg[200];
            snprintf(msg, sizeof(msg), "The property 'options.length' must be one of: 128, 192, 256. Received %s", recv);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
            ok = 0;
        } else *bytes_out = (int)(d / 8);
    } else if (!strcmp(type, "hmac")) {
        Value lv = get_property(vm, opt, "length");
        if (lv.t != V_NUM) {
            char rb[64]; const char *rd = ncleg_recv_desc(lv, rb, sizeof(rb));
            char msg[200];
            snprintf(msg, sizeof(msg), "The \"options.length\" property must be of type number. Received %s", rd);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            ok = 0;
        } else {
            double d = lv.u.n;
            if (d != (double)(long long)d) {
                char msg[200];
                snprintf(msg, sizeof(msg), "The value of \"options.length\" is out of range. It must be an integer. Received %.15g", d);
                modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
                ok = 0;
            } else if (d < 8 || d > 2147483647.0) {
                char msg[200];
                snprintf(msg, sizeof(msg), "The value of \"options.length\" is out of range. It must be >= 8 && <= 2147483647. Received %.15g", d);
                modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
                ok = 0;
            } else *bytes_out = (int)((long long)d / 8);
        }
    } else {
        char msg[160];
        snprintf(msg, sizeof(msg), "The argument 'type' must be a supported key type. Received '%s'", type);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        ok = 0;
    }
    free(type);
    return ok;
}

static Value ncleg_generate_key_sync(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc > 0 ? argv[0] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"type\" argument must be of type string. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Value opt = argc > 1 ? argv[1] : v_undef();
    if (opt.t == V_UNDEF) { opt = v_obj(obj_new(OBJ_OBJECT)); opt.u.o->proto = vm->object_proto; }
    else if (opt.t != V_OBJ || !opt.u.o || opt.u.o->is_arraybuffer || opt.u.o->ta_kind > 0 || opt.u.o->is_dataview) {
        char rb[64]; const char *rd = ncleg_recv_desc(opt, rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"options\" argument must be of type object. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    int bytes = 0;
    if (!ncleg_key_length(vm, argv[0], opt, &bytes)) return v_undef();
    unsigned char *buf = (unsigned char *)malloc((size_t)(bytes ? bytes : 1));
    crypto_random_bytes(buf, (size_t)bytes);
    Value k = ncko_make(vm, buf, (size_t)bytes);
    free(buf);
    return k;
}

static Value ncleg_generate_key_async(VM *vm, int argc, Value *argv) {
    Value cb = v_undef();
    for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
    if (!value_is_callable_value(cb)) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc >= 3 ? argv[2] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"callback\" argument must be of type function. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    if (argc < 1 || argv[0].t != V_STR) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc > 0 ? argv[0] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"type\" argument must be of type string. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Value opt = v_undef();
    for (int i = 1; i < argc; i++) if (!value_is_callable_value(argv[i])) { opt = argv[i]; break; }
    if (opt.t == V_UNDEF) { opt = v_obj(obj_new(OBJ_OBJECT)); opt.u.o->proto = vm->object_proto; }
    else if (opt.t != V_OBJ || !opt.u.o) {
        char rb[64]; const char *rd = ncleg_recv_desc(opt, rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"options\" argument must be of type object. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    int bytes = 0;
    if (!ncleg_key_length(vm, argv[0], opt, &bytes)) return v_undef();
    unsigned char *buf = (unsigned char *)malloc((size_t)(bytes ? bytes : 1));
    crypto_random_bytes(buf, (size_t)bytes);
    Value key = ncko_make(vm, buf, (size_t)bytes);
    free(buf);
    Obj *h = NULL;
    Value fn = mods_make_helper("nclegGenerateKeyCallback", 13970, &h);
    obj_set(h, "\001cb", cb);
    obj_set(h, "\001key", key);
    task_push_fn(vm, fn, 0, NULL);
    return v_undef();
}

static Value ncleg_secure_heap_used(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = vm->object_proto;
    obj_set(o, "total", v_num(0));
    obj_set(o, "used", v_num(0));
    obj_set(o, "utilization", v_num(0));
    obj_set(o, "min", v_num(0));
    return v_obj(o);
}

static Value ncleg_set_engine(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc > 0 ? argv[0] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"id\" argument must be of type string. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    char msg[256];
    snprintf(msg, sizeof(msg), "Engine \"%s\" was not found", argv[0].u.s ? argv[0].u.s : "");
    modn_throw_code(vm, "Error", "ERR_CRYPTO_ENGINE_UNKNOWN", msg);
    return v_undef();
}

/* ---------------- constructors ---------------- */
static Value ncleg_hash_ctor(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc > 0 ? argv[0] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"algorithm\" argument must be of type string. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    int alg = node_hash_alg_id(argv[0].u.s);
    if (alg < 0) { vm_throw_named(vm, "Error", "Digest method not supported"); return v_undef(); }
    return node_make_hash_obj(vm, alg, 0, NULL, 0);
}

static Value ncleg_hmac_ctor(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc > 0 ? argv[0] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"algorithm\" argument must be of type string. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    if (argc < 2) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be of type string or an instance of ArrayBuffer, Buffer, TypedArray, DataView, KeyObject, or CryptoKey. Received undefined");
        return v_undef();
    }
    int alg = node_hash_alg_id(argv[0].u.s);
    if (alg < 0) { vm_throw_named(vm, "Error", "Digest method not supported"); return v_undef(); }
    unsigned char *kb = NULL; size_t kn = 0;
    Value encv = argc > 2 ? argv[2] : v_undef();
    if (!node_crypto_bytes(vm, argv[1], encv, &kb, &kn)) return v_undef();
    Value r = node_make_hash_obj(vm, alg, 1, kb, kn);
    free(kb);
    return r;
}

static Value ncleg_cipher_ctor(VM *vm, int argc, Value *argv, int enc) {
    if (argc < 1 || argv[0].t != V_STR) {
        char rb[64]; const char *rd = ncleg_recv_desc(argc > 0 ? argv[0] : v_undef(), rb, sizeof(rb));
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"cipher\" argument must be of type string. Received %s", rd);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Value r = cm_cipher_create(vm, argc, argv, enc);
    if (vm_stopped(vm)) return r;
    if (r.t == V_OBJ && r.u.o) {
        const char *key = enc ? "\001_ncleg_cipheriv_proto" : "\001_ncleg_decipheriv_proto";
        Value pv = env_get(vm->global, key);
        if (pv.t == V_OBJ && pv.u.o) r.u.o->proto = pv.u.o;
    }
    return r;
}

static Obj *ncleg_cipher_proto(VM *vm, int enc) {
    const char *key = enc ? "\001_ncleg_cipheriv_proto" : "\001_ncleg_decipheriv_proto";
    Value pv = env_get(vm->global, key);
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = cm_cipher_proto_obj(vm);
    env_define(vm->global, key, v_obj(p));
    return p;
}

static Value ncleg_make_hash_ctor(VM *vm, int hmac) {
    const char *key = hmac ? "\001_ncleg_hmac_ctor" : "\001_ncleg_hash_ctor";
    Value cv = env_get(vm->global, key);
    if (cv.t == V_OBJ && cv.u.o) return cv;
    Obj *proto = node_hash_proto(vm, hmac);
    Value ctor = modn_new_fn(hmac ? "Hmac" : "Hash", hmac ? 13966 : 13965);
    if (ctor.t == V_OBJ && ctor.u.o) {
        obj_define_data(ctor.u.o, "prototype", v_obj(proto), 0, 0, 0);
        obj_define_data(proto, "constructor", ctor, 1, 0, 1);
    }
    env_define(vm->global, key, ctor);
    return ctor;
}

static void ncleg_attach_cipher_proto(VM *vm, Obj *o, int enc) {
    if (!vm || !o) return;
    ncleg_make_cipher_ctor(vm, enc);
    const char *key = enc ? "\001_ncleg_cipheriv_proto" : "\001_ncleg_decipheriv_proto";
    Value pv = env_get(vm->global, key);
    if (pv.t == V_OBJ && pv.u.o) o->proto = pv.u.o;
}

static Value ncleg_make_cipher_ctor(VM *vm, int enc) {
    const char *key = enc ? "\001_ncleg_cipheriv_ctor" : "\001_ncleg_decipheriv_ctor";
    Value cv = env_get(vm->global, key);
    if (cv.t == V_OBJ && cv.u.o) return cv;
    Obj *proto = ncleg_cipher_proto(vm, enc);
    Value ctor = modn_new_fn(enc ? "Cipheriv" : "Decipheriv", enc ? 13967 : 13968);
    if (ctor.t == V_OBJ && ctor.u.o) {
        obj_define_data(ctor.u.o, "prototype", v_obj(proto), 0, 0, 0);
        obj_define_data(proto, "constructor", ctor, 1, 0, 1);
    }
    env_define(vm->global, key, ctor);
    return ctor;
}

static Obj *ncleg_cert_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_ncleg_cert_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    Value ctor = modn_new_fn("Certificate", 13950);
    obj_define_data(p, "constructor", ctor, 1, 0, 1);
    static const struct { const char *name; int mode; } meths[] = {
        {"verifySpkac", 13951}, {"exportPublicKey", 13952}, {"exportChallenge", 13953}, {NULL, 0}
    };
    for (int i = 0; meths[i].name; i++) {
        Value fn = modn_new_fn(meths[i].name, (double)meths[i].mode);
        obj_define_data(p, meths[i].name, fn, 1, 0, 1);
    }
    env_define(vm->global, "\001_ncleg_cert_ctor", ctor);
    env_define(vm->global, "\001_ncleg_cert_proto", v_obj(p));
    return p;
}

static Value ncleg_make_cert_ctor(VM *vm) {
    Value cv = env_get(vm->global, "\001_ncleg_cert_ctor");
    if (cv.t == V_OBJ && cv.u.o) return cv;
    Obj *proto = ncleg_cert_proto(vm);
    Value ctor = env_get(vm->global, "\001_ncleg_cert_ctor");
    if (ctor.t == V_OBJ && ctor.u.o) {
        obj_define_data(ctor.u.o, "prototype", v_obj(proto), 0, 0, 0);
        static const char *names[] = {"exportChallenge", "exportPublicKey", "verifySpkac", NULL};
        for (int i = 0; names[i]; i++) {
            Prop *mp = obj_find_prop(proto, names[i]);
            Value fn = (mp && !mp->accessor) ? mp->val : v_undef();
            obj_define_data(ctor.u.o, names[i], fn, 1, 1, 1);
        }
    }
    return ctor;
}

static Value ncleg_native(VM *vm, Value thisv, int argc, Value *argv, double mode,
                          const char *name, Obj *fn) {
    (void)thisv; (void)name; (void)fn;
    if (mode >= 13950 && mode < 13951) {
        Obj *o = obj_new(OBJ_OBJECT);
        o->proto = ncleg_cert_proto(vm);
        return v_obj(o);
    }
    if (mode >= 13951 && mode < 13952) return ncleg_cert_call(vm, argc, argv, 0);
    if (mode >= 13952 && mode < 13953) return ncleg_cert_call(vm, argc, argv, 2);
    if (mode >= 13953 && mode < 13954) return ncleg_cert_call(vm, argc, argv, 1);
    if (mode >= 13960 && mode < 13961) return ncleg_diffie_hellman(vm, argc, argv);
    if (mode >= 13961 && mode < 13962) return ncleg_generate_key_sync(vm, argc, argv);
    if (mode >= 13962 && mode < 13963) return ncleg_generate_key_async(vm, argc, argv);
    if (mode >= 13963 && mode < 13964) return ncleg_secure_heap_used(vm);
    if (mode >= 13964 && mode < 13965) return ncleg_set_engine(vm, argc, argv);
    if (mode >= 13965 && mode < 13966) return ncleg_hash_ctor(vm, argc, argv);
    if (mode >= 13966 && mode < 13967) return ncleg_hmac_ctor(vm, argc, argv);
    if (mode >= 13967 && mode < 13968) return ncleg_cipher_ctor(vm, argc, argv, 1);
    if (mode >= 13968 && mode < 13969) return ncleg_cipher_ctor(vm, argc, argv, 0);
    if (mode >= 13970 && mode < 13971) {
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value key = mods_ctx_get(vm, fn, "\001key");
        Value a[2]; a[0] = v_null(); a[1] = key;
        mods_call_cb(vm, cb, 2, a);
        return v_undef();
    }
    return v_undef();
}
