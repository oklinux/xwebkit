/* c-JSC Node compatibility: crypto Diffie-Hellman, ECDH and prime APIs.
 * Pure C99/libc, reuses c-JSC's RBig/Montgomery and short-Weierstrass
 * EC arithmetic already present in webapi_helpers.inc.c. */

/* ===================== shared crypto argument helpers ===================== */
static int ncea_arg_is_enc(Value v) {
    if (v.t != V_STR || !v.u.s || !*v.u.s) return 0;
    return modb_enc_id(v.u.s) != 0;
}
static Value ncea_enc_arg(int argc, Value *argv, int i) {
    if (i < argc && argv[i].t == V_STR) return argv[i];
    return v_undef();
}
static Value ncea_out_value(VM *vm, const unsigned char *p, size_t n, Value encv) {
    if (encv.t == V_STR && encv.u.s && !strcmp(encv.u.s, "buffer")) encv = v_undef();
    if (encv.t == V_STR && encv.u.s && *encv.u.s) {
        int enc = modb_enc_id(encv.u.s);
        if (!enc) {
            char msg[160];
            snprintf(msg, sizeof(msg), "Unknown encoding: %s", encv.u.s);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
            return v_undef();
        }
        Buf b; buf_init(&b);
        modb_dec_bytes(p, (int)n, enc, &b);
        char *s = buf_take(&b);
        Value out = v_str(s ? s : "");
        free(s);
        return out;
    }
    return zlib_buffer_from(vm, p, n);
}
static int ncea_take_bytes(VM *vm, Value v, Value encv, unsigned char **out, size_t *outn) {
    *out = NULL; *outn = 0;
    if (encv.t == V_STR && encv.u.s && !strcmp(encv.u.s, "buffer")) encv = v_undef();
    if (v.t == V_STR && encv.t == V_STR && encv.u.s && !ncea_arg_is_enc(encv)) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Unknown encoding: %s", encv.u.s);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        return 0;
    }
    return node_crypto_bytes(vm, v, encv, out, outn);
}
static int ncea_dec_to_rb(const char *s, RBig *out) {
    if (!s || !*s) return 0;
    if (s[0] == '-') return 0;
    if (s[0] == '+') s++;
    if (!*s) return 0;
    size_t len = strlen(s);
    if (len > 2400) return 0;
    rb_zero(out);
    for (const char *q = s; *q; q++) {
        if (*q < '0' || *q > '9') return 0;
        rb_mul_small(out, 10);
        RBig d; rb_from_u32(&d, (uint32_t)(*q - '0'));
        rb_add(out, &d);
        if (out->n > RB_MAX) return 0;
    }
    return 1;
}
static char *ncea_rb_to_dec(const RBig *a) {
    RBig t = *a;
    if (t.n == 0) return xstrdup("0");
    size_t cap = t.n * 32 + 4, pos = 0;
    unsigned char *digits = (unsigned char *)malloc(cap);
    if (!digits) return xstrdup("0");
    while (t.n > 0) {
        uint32_t chunk = rb_div_small(&t, 1000000000u);
        for (int i = 0; i < 9; i++) { digits[pos++] = (unsigned char)('0' + chunk % 10u); chunk /= 10u; }
    }
    while (pos > 1 && digits[pos - 1] == '0') pos--;
    char *out = (char *)malloc(pos + 1);
    if (!out) { free(digits); return xstrdup("0"); }
    for (size_t i = 0; i < pos; i++) out[i] = (char)digits[pos - 1 - i];
    out[pos] = 0;
    free(digits);
    return out;
}
static Value ncea_rb_to_bigint(VM *vm, const RBig *a) {
    char *dec = ncea_rb_to_dec(a);
    Value v = bigint_from_cstr(vm, dec, NULL);
    free(dec);
    return v;
}
static int ncea_candidate_rb(VM *vm, Value v, RBig *out) {
    if (v.t == V_OBJ && v.u.o && obj_has(v.u.o, "__bigint")) {
        Value bv = obj_get(v.u.o, "__bigint");
        if (bv.t == V_STR && bv.u.s && ncea_dec_to_rb(bv.u.s, out)) return 1;
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The \"candidate\" is out of range");
        return 0;
    }
    if (v.t == V_STR || (v.t == V_OBJ && v.u.o && (v.u.o->ta_kind > 0 || v.u.o->is_dataview || v.u.o->is_arraybuffer))) {
        unsigned char *p = NULL; size_t n = 0;
        if (!node_crypto_bytes(vm, v, v_undef(), &p, &n)) return 0;
        rb_from_bytes(out, p, n);
        free(p);
        return 1;
    }
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE",
        "The \"candidate\" argument must be of type bigint or an instance of ArrayBuffer, TypedArray, Buffer, or DataView");
    return 0;
}

/* ===================== prime testing / generation ===================== */
static const uint16_t ncea_small_primes[] = {
    2,3,5,7,11,13,17,19,23,29,31,37,41,43,47,53,59,61,67,71,73,79,83,89,97,
    101,103,107,109,113,127,131,137,139,149,151,157,163,167,173,179,181,191,193,197,199,
    211,223,227,229,233,239,241,251,257,263,269,271,277,281,283,293,307,311,313,317,331,
    337,347,349,353,359,367,373,379,383,389,397,401,409,419,421,431,433,439,443,449,457,
    461,463,467,479,487,491,499,503,509,521,523,541,547,557,563,569,571,577,587,593,599,
    601,607,613,617,619,631,641,643,647,653,659,661,673,677,683,691,701,709,719,727,733,
    739,743,751,757,761,769,773,787,797,809,811,821,823,827,829,839,853,857,859,863,877,
    881,883,887,907,911,919,929,937,941,947,953,967,971,977,983,991,997
};
static int ncea_is_prime_RBig(const RBig *n) {
    if (n->n == 0) return 0;
    if (rb_cmp(n, &(RBig){ .d = {2}, .n = 1 }) < 0) return 0;
    if (rb_cmp(n, &(RBig){ .d = {4}, .n = 1 }) < 0) return 1;
    if (!(n->d[0] & 1u)) return 0;
    for (size_t i = 0; i < sizeof(ncea_small_primes) / sizeof(ncea_small_primes[0]); i++) {
        uint32_t p = ncea_small_primes[i];
        if (rb_bitlen(n) <= 10) {
            if (n->n == 1 && n->d[0] == p) return 1;
            if (n->n == 1 && n->d[0] < p) return 0;
        }
        if (rb_mod_small(n, p) == 0) return (n->n == 1 && n->d[0] == p) ? 1 : 0;
    }
    return rb_is_probable_prime(n);
}
static int ncea_prime_options(VM *vm, Value optv, int *want_bigint, int *safe,
                              int *has_add, uint32_t *addv, int *has_rem, uint32_t *remv) {
    *want_bigint = 0; *safe = 0; *has_add = 0; *has_rem = 0; *addv = 0; *remv = 0;
    if (optv.t == V_UNDEF || optv.t == V_NULL) return 1;
    if (optv.t != V_OBJ || !optv.u.o) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options\" argument must be of type object");
        return 0;
    }
    if (value_to_bool(get_property(vm, optv, "bigint"))) *want_bigint = 1;
    if (value_to_bool(get_property(vm, optv, "safe"))) *safe = 1;
    Value av = get_property(vm, optv, "add"), rv = get_property(vm, optv, "rem");
    if (vm_stopped(vm)) return 0;
    if (av.t != V_UNDEF && av.t != V_NULL) {
        RBig a;
        if (!(av.t == V_OBJ && av.u.o && (obj_has(av.u.o, "__bigint") || av.u.o->ta_kind > 0 || av.u.o->is_dataview || av.u.o->is_arraybuffer))) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE",
                "The \"options.add\" property must be of type bigint or an instance of ArrayBuffer, TypedArray, Buffer, or DataView");
            return 0;
        }
        if (!ncea_candidate_rb(vm, av, &a)) return 0;
        if (rb_bitlen(&a) > 32) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "invalid options.add"); return 0; }
        *has_add = 1; *addv = a.n ? a.d[0] : 0;
        if (*addv == 0) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "invalid options.add"); return 0; }
    }
    if (rv.t != V_UNDEF && rv.t != V_NULL) {
        RBig r;
        if (!(rv.t == V_OBJ && rv.u.o && (obj_has(rv.u.o, "__bigint") || rv.u.o->ta_kind > 0 || rv.u.o->is_dataview || rv.u.o->is_arraybuffer))) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE",
                "The \"options.rem\" property must be of type bigint or an instance of ArrayBuffer, TypedArray, Buffer, or DataView");
            return 0;
        }
        if (!ncea_candidate_rb(vm, rv, &r)) return 0;
        if (rb_bitlen(&r) > 32) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "invalid options.rem"); return 0; }
        *has_rem = 1; *remv = r.n ? r.d[0] : 0;
    }
    if (*has_add && !*has_rem) { *has_rem = 1; *remv = 0; }
    if (*has_add && *has_rem && *addv <= *remv) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "invalid options.rem");
        return 0;
    }
    return 1;
}
static int ncea_candidate_allowed(const RBig *cand, int has_add, uint32_t addv, int has_rem, uint32_t remv) {
    if (!has_add || !has_rem) return 1;
    return rb_mod_small(cand, addv) == remv;
}
static int ncea_generate_prime_bits(int bits, int safe, int has_add, uint32_t addv, int has_rem, uint32_t remv, RBig *out) {
    if (bits < 2) return 0;
    if (bits > 8320) bits = 8320;
    int tries = 0;
    for (;;) {
        if (++tries > 2000000) return 0;
        rb_random_candidate(out, bits);
        if (bits <= 31) {
            uint32_t v = out->n ? out->d[0] : 0;
            uint32_t limit = bits >= 32 ? 0xffffffffu : ((1u << bits) - 1u);
            if (v > limit) continue;
        }
        if (!ncea_candidate_allowed(out, has_add, addv, has_rem, remv)) continue;
        if (safe) {
            RBig q;
            for (;;) {
                rb_random_candidate(&q, bits - 1);
                if (bits - 1 <= 31) {
                    uint32_t qv = q.n ? q.d[0] : 0;
                    uint32_t qlimit = ((1u << (bits - 1)) - 1u);
                    if (qv > qlimit) continue;
                }
                if (!ncea_is_prime_RBig(&q)) continue;
                RBig p = q; rb_shl1(&p); rb_add_small(&p, 1);
                if (rb_bitlen(&p) != bits) continue;
                if (!ncea_candidate_allowed(&p, has_add, addv, has_rem, remv)) continue;
                if (ncea_is_prime_RBig(&p)) { *out = p; return 1; }
            }
        }
        if (ncea_is_prime_RBig(out)) return 1;
    }
}
static int ncea_uint_arg(VM *vm, Value v, const char *name, double lo, double hi, unsigned long long *out) {
    double d = value_to_number(v);
    if (vm_stopped(vm)) return 0;
    if (!isfinite(d) || trunc(d) != d || d < lo || d > hi) {
        char msg[192];
        snprintf(msg, sizeof(msg), "The value of \"%s\" is out of range. It must be >= %.0f and <= %.0f. Received %g", name, lo, hi, d);
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
        return 0;
    }
    *out = (unsigned long long)d;
    return 1;
}
static Value ncea_checkprime_impl(VM *vm, int argc, Value *argv, int is_sync) {
    if (argc < 1) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"candidate\" argument must be of type bigint or an instance of ArrayBuffer, TypedArray, Buffer, or DataView");
        return v_undef();
    }
    RBig cand;
    if (!ncea_candidate_rb(vm, argv[0], &cand)) return v_undef();
    Value cb = v_undef();
    if (!is_sync) {
        int ci = argc - 1;
        cb = argv[ci];
        if (!value_is_callable_value(cb)) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"callback\" argument must be of type function");
            return v_undef();
        }
    }
    int prime = ncea_is_prime_RBig(&cand);
    if (!is_sync) { zlib_schedule_cb(vm, cb, v_undef(), v_bool(prime)); return v_undef(); }
    return v_bool(prime);
}
static Value ncea_genprime_impl(VM *vm, int argc, Value *argv, int is_sync) {
    if (argc < 1) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"size\" argument must be of type number");
        return v_undef();
    }
    unsigned long long size = 0;
    if (!ncea_uint_arg(vm, argv[0], "size", 2, 8192, &size)) return v_undef();
    int want_bigint = 0, safe = 0, has_add = 0, has_rem = 0;
    uint32_t addv = 0, remv = 0;
    Value optv = argc > 1 ? argv[1] : v_undef();
    Value cb = v_undef();
    if (!is_sync) {
        cb = argv[argc - 1];
        if (!value_is_callable_value(cb)) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"callback\" argument must be of type function");
            return v_undef();
        }
        if (argc > 2 && argv[1].t == V_OBJ) optv = argv[1];
        else optv = v_undef();
    }
    if (!ncea_prime_options(vm, optv, &want_bigint, &safe, &has_add, &addv, &has_rem, &remv)) return v_undef();
    RBig p;
    if (!ncea_generate_prime_bits((int)size, safe, has_add, addv, has_rem, remv, &p)) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to generate prime");
        return v_undef();
    }
    Value result;
    if (want_bigint) {
        result = ncea_rb_to_bigint(vm, &p);
    } else {
        int bytes = (int)((size + 7) / 8);
        unsigned char *buf = (unsigned char *)malloc((size_t)bytes);
        if (!buf) { modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
        rb_to_bytes(&p, buf, (size_t)bytes);
        result = cm_arraybuffer_from(vm, buf, (size_t)bytes);
        free(buf);
    }
    if (!is_sync) { zlib_schedule_cb(vm, cb, v_undef(), result); return v_undef(); }
    return result;
}

/* ===================== ECDH (prime256v1/secp256k1/secp384r1/secp521r1) ===================== */
typedef struct {
    const char *name;
    int cid, bits, bytes;
} CmEcCurve;
static const CmEcCurve ncea_curves[4] = {
    { "prime256v1", 0, 256, 32 },
    { "secp384r1", 1, 384, 48 },
    { "secp521r1", 2, 521, 66 },
    { "secp256k1", 3, 256, 32 }
};
static int ncea_curve_lookup(const char *s) {
    if (!s) return -1;
    for (int i = 0; i < 4; i++) if (!strcmp(s, ncea_curves[i].name)) return i;
    return -1;
}
static int ncea_ec_init(EcCtx *c, int cid) {
    if (cid >= 0 && cid <= 2) return ec_ctx_init(c, cid);
    if (cid != 3) return 0;
    memset(c, 0, sizeof(*c));
    c->id = 3; c->bits = 256; c->bytes = 32;
    rb_from_hex(&c->p, "fffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2f");
    rb_zero(&c->a);
    rb_from_hex(&c->b, "07");
    rb_from_hex(&c->gx, "79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798");
    rb_from_hex(&c->gy, "483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8");
    rb_from_hex(&c->n, "fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141");
    c->pm2 = c->p; rb_sub_small(&c->pm2, 2);
    c->nm2 = c->n; rb_sub_small(&c->nm2, 2);
    c->inv = ec_mont_inv32(c->p.d[0]); c->ninv = ec_mont_inv32(c->n.d[0]);
    rb_pow2mod(&c->rmont, 32 * c->p.n, &c->p);
    rb_pow2mod(&c->r2, 64 * c->p.n, &c->p);
    rb_pow2mod(&c->nrmont, 32 * c->n.n, &c->n);
    rb_pow2mod(&c->nr2, 64 * c->n.n, &c->n);
    rb_from_u32(&c->one, 1);
    ec_to_mont(c, &c->a, &c->am);
    ec_to_mont(c, &c->b, &c->bm);
    ec_to_mont(c, &c->gx, &c->gxm);
    ec_to_mont(c, &c->gy, &c->gym);
    ec_small_mont(c, 2, &c->two);
    ec_small_mont(c, 3, &c->three);
    ec_small_mont(c, 8, &c->eight);
    return 1;
}
static int ncea_ec_on_curve_m(EcCtx *c, const RBig *xm, const RBig *ym, RBig *rhs_out) {
    RBig lhs, x3, ax, rhs, t;
    ec_mul(c, ym, ym, &lhs);
    ec_mul(c, xm, xm, &t); ec_mul(c, &t, xm, &x3);
    ec_mul(c, &c->am, xm, &ax);
    ec_add(c, &x3, &ax, &rhs);
    ec_add(c, &rhs, &c->bm, &rhs);
    if (rhs_out) *rhs_out = rhs;
    return rb_eq(&lhs, &rhs);
}
static int ncea_parse_point(EcCtx *c, const unsigned char *raw, size_t len, RBig *xm_out, RBig *ym_out) {
    int bytes = c->bytes;
    RBig x, y;
    if (len == (size_t)(1 + 2 * bytes) && (raw[0] == 0x04 || raw[0] == 0x06 || raw[0] == 0x07)) {
        rb_from_bytes(&x, raw + 1, (size_t)bytes);
        rb_from_bytes(&y, raw + 1 + bytes, (size_t)bytes);
        if (rb_cmp(&x, &c->p) >= 0 || rb_cmp(&y, &c->p) >= 0) return 0;
        RBig XM, YM;
        ec_to_mont(c, &x, &XM); ec_to_mont(c, &y, &YM);
        if (!ncea_ec_on_curve_m(c, &XM, &YM, NULL)) return 0;
        if (raw[0] != 0x04) {
            int want = raw[0] & 1;
            int got = (int)(y.d[0] & 1u);
            if (want != got) return 0;
        }
        *xm_out = XM; *ym_out = YM;
        return 1;
    }
    if (len == (size_t)(1 + bytes) && (raw[0] == 0x02 || raw[0] == 0x03)) {
        rb_from_bytes(&x, raw + 1, (size_t)bytes);
        if (rb_cmp(&x, &c->p) >= 0) return 0;
        RBig XM, t;
        ec_to_mont(c, &x, &XM);
        RBig lhs, rhs;
        ec_mul(c, &XM, &XM, &t);
        ec_mul(c, &t, &XM, &t);
        ec_mul(c, &c->am, &XM, &rhs);
        ec_add(c, &t, &rhs, &rhs);
        ec_add(c, &rhs, &c->bm, &rhs);
        ec_from_mont(c, &rhs, &lhs);
        RBig exp = c->p;
        rb_add_small(&exp, 1);
        rb_shr1(&exp); rb_shr1(&exp);
        if (!rb_modpow(&lhs, &exp, &c->p, &y)) return 0;
        RBig YM, chk;
        ec_to_mont(c, &y, &YM);
        ec_mul(c, &YM, &YM, &chk);
        if (!rb_eq(&chk, &rhs)) return 0;
        int want = raw[0] & 1;
        int got = (int)(y.d[0] & 1u);
        if (want != got) {
            if (rb_is_zero(&y)) return 0;
            RBig ny = c->p; rb_sub(&ny, &y);
            y = ny; ec_to_mont(c, &y, &YM);
        }
        *xm_out = XM; *ym_out = YM;
        return 1;
    }
    return 0;
}
static int ncea_encode_point_buf(EcCtx *c, const RBig *x, const RBig *y, const char *fmt,
                                 unsigned char **out, size_t *outlen) {
    int mode = 0;
    if (fmt && *fmt) {
        if (!strcmp(fmt, "uncompressed")) mode = 0;
        else if (!strcmp(fmt, "compressed")) mode = 1;
        else if (!strcmp(fmt, "hybrid")) mode = 2;
        else return -1;
    }
    size_t len = mode == 1 ? (size_t)(1 + c->bytes) : (size_t)(1 + 2 * c->bytes);
    unsigned char *b = (unsigned char *)malloc(len);
    if (!b) return -1;
    int odd = (int)(y->d[0] & 1u);
    if (mode == 1) {
        b[0] = (unsigned char)(0x02 | odd);
        rb_to_bytes(x, b + 1, (size_t)c->bytes);
    } else {
        b[0] = mode == 2 ? (unsigned char)(0x06 | odd) : 0x04;
        rb_to_bytes(x, b + 1, (size_t)c->bytes);
        rb_to_bytes(y, b + 1 + c->bytes, (size_t)c->bytes);
    }
    *out = b; *outlen = len;
    return 0;
}
static int ncea_fmt_from_arg(VM *vm, Value v, const char **fmt) {
    *fmt = "uncompressed";
    if (v.t == V_UNDEF || v.t == V_NULL) return 1;
    if (v.t == V_STR) { *fmt = v.u.s ? v.u.s : "uncompressed"; return 1; }
    if (v.t == V_OBJ && v.u.o) {
        Value fv = get_property(vm, v, "format");
        if (vm_stopped(vm)) return 0;
        if (fv.t == V_STR) { *fmt = fv.u.s ? fv.u.s : "uncompressed"; return 1; }
        if (fv.t == V_UNDEF) return 1;
    }
    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"format\" argument must be of type string");
    return 0;
}
static Obj *ncea_ecdh_proto(VM *vm);
static Obj *ncea_dh_proto(VM *vm);
static Obj *ncea_dhg_proto(VM *vm);
static int ncea_instance_cid(VM *vm, Value thisv, const char *key) {
    if (thisv.t != V_OBJ || !thisv.u.o) return -1;
    Value cv = get_property(vm, thisv, key);
    if (vm_stopped(vm)) return -1;
    if (cv.t != V_NUM) return -1;
    return (int)cv.u.n;
}
static Obj *ncea_ecdh_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_eca_ecdh_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    modn_def(p, "computeSecret", 13702);
    modn_def(p, "setPrivateKey", 13703);
    modn_def(p, "setPublicKey", 13704);
    modn_def(p, "getPrivateKey", 13705);
    modn_def(p, "generateKeys", 13706);
    modn_def(p, "getPublicKey", 13707);
    env_define(vm->global, "\001_eca_ecdh_proto", v_obj(p));
    return p;
}
static Value ncea_ecdh_new(VM *vm, int cid) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = ncea_ecdh_proto(vm);
    obj_set(o, "\001_eca_ecdh_cid", v_num((double)cid));
    return v_obj(o);
}
static Value ncea_ecdh_make_ctor(VM *vm) {
    Value fv = modn_new_fn("ECDH", 13701);
    Obj *f = fv.t == V_OBJ ? fv.u.o : NULL;
    Obj *p = ncea_ecdh_proto(vm);
    if (f) {
        obj_set(f, "prototype", v_obj(p));
        Prop *pp = obj_find_prop(f, "prototype"); if (pp) { pp->enumerable = 0; pp->writable = 0; }
    }
    obj_set(p, "constructor", fv);
    Prop *cp = obj_find_prop(p, "constructor"); if (cp) cp->enumerable = 0;
    obj_set(f, "convertKey", modn_new_fn("convertKey", 13708));
    return fv;
}
static Value ncea_ecdh_create(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR || !argv[0].u.s) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"curve\" argument must be of type string");
        return v_undef();
    }
    int cid = ncea_curve_lookup(argv[0].u.s);
    if (cid < 0) {
        modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_CURVE", "Invalid EC curve name");
        return v_undef();
    }
    return ncea_ecdh_new(vm, cid);
}
static int ncea_ecdh_derive_pub(EcCtx *c, const RBig *priv, RBig *x, RBig *y) {
    EcPoint G, Q;
    ec_gpoint(c, &G);
    ec_pmul(c, &G, priv, &Q);
    return ec_point_affine(c, &Q, x, y);
}
static Value ncea_ecdh_get_pub_bytes(VM *vm, Value thisv, EcCtx *c, const RBig *priv, const char *fmt, unsigned char **out, size_t *outn) {
    (void)thisv;
    RBig x, y;
    if (!ncea_ecdh_derive_pub(c, priv, &x, &y)) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to get ECDH public key");
        return v_undef();
    }
    if (ncea_encode_point_buf(c, &x, &y, fmt, out, outn) != 0) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid public key format");
        return v_undef();
    }
    return v_bool(1);
}
static int ncea_get_priv_rb(VM *vm, Value thisv, RBig *priv, int *has) {
    *has = 0;
    Value pv = get_property(vm, thisv, "\001_eca_ecdh_priv");
    if (vm_stopped(vm)) return 0;
    if (pv.t == V_OBJ && pv.u.o) {
        unsigned char *p = NULL; size_t n = 0;
        if (!zlib_input_bytes(vm, pv, &p, &n)) return 0;
        if (n > 0) { rb_from_bytes(priv, p, n); *has = priv->n > 0; }
        free(p);
    }
    return 1;
}
static int ncea_get_pub_rb(VM *vm, Value thisv, unsigned char **out, size_t *outn) {
    *out = NULL; *outn = 0;
    Value pv = get_property(vm, thisv, "\001_eca_ecdh_pub");
    if (vm_stopped(vm)) return 0;
    if (!(pv.t == V_OBJ && pv.u.o)) return 0;
    return zlib_input_bytes(vm, pv, out, outn);
}
static Value ncea_ecdh_generate_keys(VM *vm, Value thisv, int argc, Value *argv) {
    int cid = ncea_instance_cid(vm, thisv, "\001_eca_ecdh_cid");
    if (cid < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    EcCtx c; if (!ncea_ec_init(&c, cid)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    RBig d; ec_rand_scalar(&c, &d);
    size_t pbn = 0;
    unsigned char *pb = rb_to_be_alloc(&d, &pbn);
    if (!pb) { modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
    obj_set(thisv.u.o, "\001_eca_ecdh_priv", zlib_buffer_from(vm, pb, pbn));
    free(pb);
    const char *fmt = "uncompressed";
    if (!ncea_fmt_from_arg(vm, argc > 1 ? argv[1] : v_undef(), &fmt)) return v_undef();
    unsigned char *pub = NULL; size_t pn = 0;
    Value ok = ncea_ecdh_get_pub_bytes(vm, thisv, &c, &d, fmt, &pub, &pn);
    if (vm_stopped(vm)) return v_undef();
    (void)ok;
    Value encv = ncea_enc_arg(argc, argv, 0);
    Value res = ncea_out_value(vm, pub, pn, encv);
    free(pub);
    return res;
}
static Value ncea_ecdh_get_private_keys(VM *vm, Value thisv, int argc, Value *argv) {
    int cid = ncea_instance_cid(vm, thisv, "\001_eca_ecdh_cid");
    if (cid < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    EcCtx c; if (!ncea_ec_init(&c, cid)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    RBig d; int has = 0;
    if (!ncea_get_priv_rb(vm, thisv, &d, &has)) return v_undef();
    if (!has) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to get ECDH private key");
        return v_undef();
    }
    unsigned char *pb = NULL; size_t pn = 0;
    if (!ncea_take_bytes(vm, get_property(vm, thisv, "\001_eca_ecdh_priv"), v_undef(), &pb, &pn)) return v_undef();
    Value res = ncea_out_value(vm, pb, pn, ncea_enc_arg(argc, argv, 0));
    free(pb);
    return res;
}
static Value ncea_ecdh_get_public_keys(VM *vm, Value thisv, int argc, Value *argv) {
    int cid = ncea_instance_cid(vm, thisv, "\001_eca_ecdh_cid");
    if (cid < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    EcCtx c; if (!ncea_ec_init(&c, cid)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    RBig d; int has = 0;
    if (!ncea_get_priv_rb(vm, thisv, &d, &has)) return v_undef();
    const char *fmt = "uncompressed";
    if (argc > 1 && !ncea_fmt_from_arg(vm, argv[1], &fmt)) return v_undef();
    else if (argc == 1 && argv[0].t != V_STR && argv[0].t != V_UNDEF && argv[0].t != V_NULL && !ncea_fmt_from_arg(vm, argv[0], &fmt)) return v_undef();
    unsigned char *pub = NULL; size_t pn = 0;
    if (has) {
        RBig x, y;
        if (!ncea_ecdh_derive_pub(&c, &d, &x, &y)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to get ECDH public key");
            return v_undef();
        }
        if (ncea_encode_point_buf(&c, &x, &y, fmt, &pub, &pn) != 0) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid public key format");
            return v_undef();
        }
    } else {
        unsigned char *raw = NULL; size_t rn = 0;
        if (!ncea_get_pub_rb(vm, thisv, &raw, &rn) || !raw) {
            free(raw);
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to get ECDH public key");
            return v_undef();
        }
        RBig xm, ym, x, y;
        if (!ncea_parse_point(&c, raw, rn, &xm, &ym)) {
            free(raw);
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to get ECDH public key");
            return v_undef();
        }
        free(raw);
        ec_from_mont(&c, &xm, &x); ec_from_mont(&c, &ym, &y);
        if (ncea_encode_point_buf(&c, &x, &y, fmt, &pub, &pn) != 0) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid public key format");
            return v_undef();
        }
    }
    Value res = ncea_out_value(vm, pub, pn, ncea_enc_arg(argc, argv, 0));
    free(pub);
    return res;
}
static int ncea_ecdh_set_priv_validate(EcCtx *c, const RBig *d) {
    return d->n > 0 && rb_cmp(d, &c->n) < 0;
}
static Value ncea_ecdh_set_private(VM *vm, Value thisv, int argc, Value *argv) {
    int cid = ncea_instance_cid(vm, thisv, "\001_eca_ecdh_cid");
    if (cid < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
    EcCtx c; ncea_ec_init(&c, cid);
    unsigned char *p = NULL; size_t n = 0;
    Value encv = argc > 1 ? argv[1] : v_undef();
    if (!ncea_take_bytes(vm, argv[0], encv, &p, &n)) return v_undef();
    RBig d; rb_from_bytes(&d, p, n);
    if (!ncea_ecdh_set_priv_validate(&c, &d)) {
        free(p);
        modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_KEYTYPE", "Private key is not valid for specified curve.");
        return v_undef();
    }
    size_t outn = 0;
    unsigned char *outp = rb_to_be_alloc(&d, &outn);
    obj_set(thisv.u.o, "\001_eca_ecdh_priv", zlib_buffer_from(vm, outp, outn));
    free(outp); free(p);
    return thisv;
}
static Value ncea_ecdh_set_public(VM *vm, Value thisv, int argc, Value *argv) {
    int cid = ncea_instance_cid(vm, thisv, "\001_eca_ecdh_cid");
    if (cid < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
    EcCtx c; ncea_ec_init(&c, cid);
    unsigned char *p = NULL; size_t n = 0;
    Value encv = argc > 1 ? argv[1] : v_undef();
    if (!ncea_take_bytes(vm, argv[0], encv, &p, &n)) return v_undef();
    RBig xm, ym;
    if (!ncea_parse_point(&c, p, n, &xm, &ym)) {
        free(p);
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to convert Buffer to EC_POINT");
        return v_undef();
    }
    RBig x, y; ec_from_mont(&c, &xm, &x); ec_from_mont(&c, &ym, &y);
    unsigned char *enc = NULL; size_t en = 0;
    if (ncea_encode_point_buf(&c, &x, &y, "uncompressed", &enc, &en) != 0) {
        free(p);
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to convert Buffer to EC_POINT");
        return v_undef();
    }
    free(p);
    obj_set(thisv.u.o, "\001_eca_ecdh_pub", zlib_buffer_from(vm, enc, en));
    free(enc);
    return thisv;
}
static Value ncea_ecdh_compute_secret(VM *vm, Value thisv, int argc, Value *argv) {
    int cid = ncea_instance_cid(vm, thisv, "\001_eca_ecdh_cid");
    if (cid < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"otherPublicKey\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
    EcCtx c; ncea_ec_init(&c, cid);
    RBig d; int has = 0;
    if (!ncea_get_priv_rb(vm, thisv, &d, &has)) return v_undef();
    if (!has) {
        modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_KEYPAIR", "Invalid key pair");
        return v_undef();
    }
    Value inenc = v_undef(), outenc = v_undef();
    if (argc > 1 && argv[1].t == V_STR) inenc = argv[1];
    if (argc > 2 && argv[2].t == V_STR) outenc = argv[2];
    unsigned char *pub = NULL; size_t pn = 0;
    if (!ncea_take_bytes(vm, argv[0], inenc, &pub, &pn)) return v_undef();
    RBig xm, ym;
    if (!ncea_parse_point(&c, pub, pn, &xm, &ym)) {
        free(pub);
        modn_throw_code(vm, "Error", "ERR_CRYPTO_ECDH_INVALID_PUBLIC_KEY", "Public key is invalid");
        return v_undef();
    }
    free(pub);
    EcPoint Q; ec_pmake(&c, &xm, &ym, &Q);
    EcPoint R; ec_pmul(&c, &Q, &d, &R);
    RBig x, y;
    if (!ec_point_affine(&c, &R, &x, &y)) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to compute ECDH secret");
        return v_undef();
    }
    unsigned char *sec = (unsigned char *)malloc((size_t)c.bytes);
    if (!sec) { modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
    rb_to_bytes(&x, sec, (size_t)c.bytes);
    Value res = ncea_out_value(vm, sec, (size_t)c.bytes, outenc);
    free(sec);
    return res;
}
static Value ncea_ecdh_convert_key(VM *vm, int argc, Value *argv) {
    if (argc < 2 || argv[1].t != V_STR || !argv[1].u.s) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"curve\" argument must be of type string");
        return v_undef();
    }
    int cid = ncea_curve_lookup(argv[1].u.s);
    if (cid < 0) {
        modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_CURVE", "Invalid EC curve name");
        return v_undef();
    }
    EcCtx c; ncea_ec_init(&c, cid);
    Value inenc = argc > 2 && argv[2].t == V_STR ? argv[2] : v_undef();
    Value outenc = argc > 3 && argv[3].t == V_STR ? argv[3] : v_undef();
    const char *fmt = "uncompressed";
    if (argc > 4 && !ncea_fmt_from_arg(vm, argv[4], &fmt)) return v_undef();
    unsigned char *p = NULL; size_t n = 0;
    if (!ncea_take_bytes(vm, argv[0], inenc, &p, &n)) return v_undef();
    RBig xm, ym;
    if (!ncea_parse_point(&c, p, n, &xm, &ym)) {
        free(p);
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to convert Buffer to EC_POINT");
        return v_undef();
    }
    free(p);
    RBig x, y; ec_from_mont(&c, &xm, &x); ec_from_mont(&c, &ym, &y);
    unsigned char *out = NULL; size_t on = 0;
    if (ncea_encode_point_buf(&c, &x, &y, fmt, &out, &on) != 0) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid public key format");
        return v_undef();
    }
    Value res = ncea_out_value(vm, out, on, outenc);
    free(out);
    return res;
}

/* ===================== Diffie-Hellman ===================== */
typedef struct { const char *name; const char *hex; } CmDhGroup;
static const CmDhGroup ncea_dh_groups[] = {
    { "modp1",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a63a3620ffffffffffffffff"
    },
    { "modp2",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed"
      "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece65381ffffffffffffffff"
    },
    { "modp5",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed"
      "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece45b3dc2007cb8a163bf0598da48361c55d39a69163fa8fd24cf5f"
      "83655d23dca3ad961c62f356208552bb9ed529077096966d670c354e4abc9804f1746c08ca237327ffffffffffffffff"
    },
    { "modp14",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed"
      "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece45b3dc2007cb8a163bf0598da48361c55d39a69163fa8fd24cf5f"
      "83655d23dca3ad961c62f356208552bb9ed529077096966d670c354e4abc9804f1746c08ca18217c32905e462e36ce3b"
      "e39e772c180e86039b2783a2ec07a28fb5c55df06f4c52c9de2bcbf6955817183995497cea956ae515d2261898fa0510"
      "15728e5a8aacaa68ffffffffffffffff"
    },
    { "modp15",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed"
      "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece45b3dc2007cb8a163bf0598da48361c55d39a69163fa8fd24cf5f"
      "83655d23dca3ad961c62f356208552bb9ed529077096966d670c354e4abc9804f1746c08ca18217c32905e462e36ce3b"
      "e39e772c180e86039b2783a2ec07a28fb5c55df06f4c52c9de2bcbf6955817183995497cea956ae515d2261898fa0510"
      "15728e5a8aaac42dad33170d04507a33a85521abdf1cba64ecfb850458dbef0a8aea71575d060c7db3970f85a6e1e4c7"
      "abf5ae8cdb0933d71e8c94e04a25619dcee3d2261ad2ee6bf12ffa06d98a0864d87602733ec86a64521f2b18177b200c"
      "bbe117577a615d6c770988c0bad946e208e24fa074e5ab3143db5bfce0fd108e4b82d120a93ad2caffffffffffffffff"
    },
    { "modp16",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed"
      "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece45b3dc2007cb8a163bf0598da48361c55d39a69163fa8fd24cf5f"
      "83655d23dca3ad961c62f356208552bb9ed529077096966d670c354e4abc9804f1746c08ca18217c32905e462e36ce3b"
      "e39e772c180e86039b2783a2ec07a28fb5c55df06f4c52c9de2bcbf6955817183995497cea956ae515d2261898fa0510"
      "15728e5a8aaac42dad33170d04507a33a85521abdf1cba64ecfb850458dbef0a8aea71575d060c7db3970f85a6e1e4c7"
      "abf5ae8cdb0933d71e8c94e04a25619dcee3d2261ad2ee6bf12ffa06d98a0864d87602733ec86a64521f2b18177b200c"
      "bbe117577a615d6c770988c0bad946e208e24fa074e5ab3143db5bfce0fd108e4b82d120a92108011a723c12a787e6d7"
      "88719a10bdba5b2699c327186af4e23c1a946834b6150bda2583e9ca2ad44ce8dbbbc2db04de8ef92e8efc141fbecaa6"
      "287c59474e6bc05d99b2964fa090c3a2233ba186515be7ed1f612970cee2d7afb81bdd762170481cd0069127d5b05aa9"
      "93b4ea988d8fddc186ffb7dc90a6c08f4df435c934063199ffffffffffffffff"
    },
    { "modp17",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed"
      "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece45b3dc2007cb8a163bf0598da48361c55d39a69163fa8fd24cf5f"
      "83655d23dca3ad961c62f356208552bb9ed529077096966d670c354e4abc9804f1746c08ca18217c32905e462e36ce3b"
      "e39e772c180e86039b2783a2ec07a28fb5c55df06f4c52c9de2bcbf6955817183995497cea956ae515d2261898fa0510"
      "15728e5a8aaac42dad33170d04507a33a85521abdf1cba64ecfb850458dbef0a8aea71575d060c7db3970f85a6e1e4c7"
      "abf5ae8cdb0933d71e8c94e04a25619dcee3d2261ad2ee6bf12ffa06d98a0864d87602733ec86a64521f2b18177b200c"
      "bbe117577a615d6c770988c0bad946e208e24fa074e5ab3143db5bfce0fd108e4b82d120a92108011a723c12a787e6d7"
      "88719a10bdba5b2699c327186af4e23c1a946834b6150bda2583e9ca2ad44ce8dbbbc2db04de8ef92e8efc141fbecaa6"
      "287c59474e6bc05d99b2964fa090c3a2233ba186515be7ed1f612970cee2d7afb81bdd762170481cd0069127d5b05aa9"
      "93b4ea988d8fddc186ffb7dc90a6c08f4df435c93402849236c3fab4d27c7026c1d4dcb2602646dec9751e763dba37bd"
      "f8ff9406ad9e530ee5db382f413001aeb06a53ed9027d831179727b0865a8918da3edbebcf9b14ed44ce6cbaced4bb1b"
      "db7f1447e6cc254b332051512bd7af426fb8f401378cd2bf5983ca01c64b92ecf032ea15d1721d03f482d7ce6e74fef6"
      "d55e702f46980c82b5a84031900b1c9e59e7c97fbec7e8f323a97a7e36cc88be0f1d45b7ff585ac54bd407b22b4154aa"
      "cc8f6d7ebf48e1d814cc5ed20f8037e0a79715eef29be32806a1d58bb7c5da76f550aa3d8a1fbff0eb19ccb1a313d55c"
      "da56c9ec2ef29632387fe8d76e3c0468043e8f663f4860ee12bf2d5b0b7474d6e694f91e6dcc4024ffffffffffffffff"
    },
    { "modp18",
      "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd"
      "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed"
      "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece45b3dc2007cb8a163bf0598da48361c55d39a69163fa8fd24cf5f"
      "83655d23dca3ad961c62f356208552bb9ed529077096966d670c354e4abc9804f1746c08ca18217c32905e462e36ce3b"
      "e39e772c180e86039b2783a2ec07a28fb5c55df06f4c52c9de2bcbf6955817183995497cea956ae515d2261898fa0510"
      "15728e5a8aaac42dad33170d04507a33a85521abdf1cba64ecfb850458dbef0a8aea71575d060c7db3970f85a6e1e4c7"
      "abf5ae8cdb0933d71e8c94e04a25619dcee3d2261ad2ee6bf12ffa06d98a0864d87602733ec86a64521f2b18177b200c"
      "bbe117577a615d6c770988c0bad946e208e24fa074e5ab3143db5bfce0fd108e4b82d120a92108011a723c12a787e6d7"
      "88719a10bdba5b2699c327186af4e23c1a946834b6150bda2583e9ca2ad44ce8dbbbc2db04de8ef92e8efc141fbecaa6"
      "287c59474e6bc05d99b2964fa090c3a2233ba186515be7ed1f612970cee2d7afb81bdd762170481cd0069127d5b05aa9"
      "93b4ea988d8fddc186ffb7dc90a6c08f4df435c93402849236c3fab4d27c7026c1d4dcb2602646dec9751e763dba37bd"
      "f8ff9406ad9e530ee5db382f413001aeb06a53ed9027d831179727b0865a8918da3edbebcf9b14ed44ce6cbaced4bb1b"
      "db7f1447e6cc254b332051512bd7af426fb8f401378cd2bf5983ca01c64b92ecf032ea15d1721d03f482d7ce6e74fef6"
      "d55e702f46980c82b5a84031900b1c9e59e7c97fbec7e8f323a97a7e36cc88be0f1d45b7ff585ac54bd407b22b4154aa"
      "cc8f6d7ebf48e1d814cc5ed20f8037e0a79715eef29be32806a1d58bb7c5da76f550aa3d8a1fbff0eb19ccb1a313d55c"
      "da56c9ec2ef29632387fe8d76e3c0468043e8f663f4860ee12bf2d5b0b7474d6e694f91e6dbe115974a3926f12fee5e4"
      "38777cb6a932df8cd8bec4d073b931ba3bc832b68d9dd300741fa7bf8afc47ed2576f6936ba424663aab639c5ae4f568"
      "3423b4742bf1c978238f16cbe39d652de3fdb8befc848ad922222e04a4037c0713eb57a81a23f0c73473fc646cea306b"
      "4bcbc8862f8385ddfa9d4b7fa2c087e879683303ed5bdd3a062b3cf5b3a278a66d2a13f83f44f82ddf310ee074ab6a36"
      "4597e899a0255dc164f31cc50846851df9ab48195ded7ea1b1d510bd7ee74d73faf36bc31ecfa268359046f4eb879f92"
      "4009438b481c6cd7889a002ed5ee382bc9190da6fc026e479558e4475677e9aa9e3050e2765694dfc81f56e880b96e71"
      "60c980dd98edd3dfffffffffffffffff"
    },
};
static Obj *ncea_dh_proto_new(VM *vm, const char *cache_key) {
    Value pv = env_get(vm->global, cache_key);
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    modn_def(p, "generateKeys", 13713);
    modn_def(p, "computeSecret", 13714);
    modn_def(p, "getPrime", 13715);
    modn_def(p, "getGenerator", 13716);
    modn_def(p, "getPublicKey", 13717);
    modn_def(p, "getPrivateKey", 13718);
    modn_def(p, "setPrivateKey", 13719);
    modn_def(p, "setPublicKey", 13720);
    env_define(vm->global, cache_key, v_obj(p));
    return p;
}
static Obj *ncea_dh_proto(VM *vm) { return ncea_dh_proto_new(vm, "\001_eca_dh_proto"); }
static Obj *ncea_dhg_proto(VM *vm) { return ncea_dh_proto_new(vm, "\001_eca_dhg_proto"); }
static Value ncea_dh_make_ctor(VM *vm) {
    Value fv = modn_new_fn("DiffieHellman", 13711);
    Obj *f = fv.t == V_OBJ ? fv.u.o : NULL;
    Obj *p = ncea_dh_proto(vm);
    if (f) {
        obj_set(f, "prototype", v_obj(p));
        Prop *pp = obj_find_prop(f, "prototype"); if (pp) { pp->enumerable = 0; pp->writable = 0; }
    }
    obj_set(p, "constructor", fv);
    Prop *cp = obj_find_prop(p, "constructor"); if (cp) cp->enumerable = 0;
    return fv;
}
static Value ncea_dhg_make_ctor(VM *vm) {
    Value fv = modn_new_fn("DiffieHellmanGroup", 13722);
    Obj *f = fv.t == V_OBJ ? fv.u.o : NULL;
    Obj *p = ncea_dhg_proto(vm);
    if (f) {
        obj_set(f, "prototype", v_obj(p));
        Prop *pp = obj_find_prop(f, "prototype"); if (pp) { pp->enumerable = 0; pp->writable = 0; }
    }
    obj_set(p, "constructor", fv);
    Prop *cp = obj_find_prop(p, "constructor"); if (cp) cp->enumerable = 0;
    return fv;
}
static Value ncea_dh_new(VM *vm, int group) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = group ? ncea_dhg_proto(vm) : ncea_dh_proto(vm);
    obj_set(o, "\001_eca_dh_marker", v_bool(1));
    obj_set(o, "verifyError", v_num(0));
    return v_obj(o);
}
static int ncea_dh_get_buf(VM *vm, Value thisv, const char *key, unsigned char **out, size_t *outn) {
    *out = NULL; *outn = 0;
    Value v = get_property(vm, thisv, key);
    if (vm_stopped(vm)) return 0;
    if (!(v.t == V_OBJ && v.u.o)) return 0;
    return zlib_input_bytes(vm, v, out, outn);
}
static int ncea_dh_is_instance(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return 0;
    Value m = get_property(vm, thisv, "\001_eca_dh_marker");
    if (vm_stopped(vm)) return 0;
    return m.t == V_BOOL && m.u.b;
}
static Value ncea_dh_setup(VM *vm, Value *out_inst, const unsigned char *prime, size_t pn,
                           const unsigned char *gen, size_t gn) {
    if (pn < 2) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid DH parameters");
        return v_undef();
    }
    RBig p; rb_from_bytes(&p, prime, pn);
    if (!(p.d[0] & 1u)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid DH parameters");
        return v_undef();
    }
    Value inst = ncea_dh_new(vm, 0);
    obj_set(inst.u.o, "\001_eca_dh_p", zlib_buffer_from(vm, prime, pn));
    obj_set(inst.u.o, "\001_eca_dh_g", zlib_buffer_from(vm, gen, gn));
    *out_inst = inst;
    return inst;
}
static Value ncea_dh_create(VM *vm, int argc, Value *argv) {
    if (argc < 1) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"sizeOrKey\" argument must be of type number or string");
        return v_undef();
    }
    unsigned char *pb = NULL, *gb = NULL; size_t plen = 0, glen = 0;
    Value genv = v_undef(); Value primeenc = v_undef();
    if (argv[0].t == V_NUM) {
        unsigned long long bits = 0;
        if (!ncea_uint_arg(vm, argv[0], "sizeOrKey", 512, 8192, &bits)) return v_undef();
        Value gv = argc > 1 ? argv[1] : v_num(2);
        double gd = value_to_number(gv);
        if (vm_stopped(vm)) return v_undef();
        if (!isfinite(gd) || trunc(gd) != gd || gd < 2 || gd > 2147483647.0) {
            modn_throw_code(vm, "Error", "ERR_OSSL_DH_BAD_GENERATOR", "error:02800065:Diffie-Hellman routines::bad generator");
            return v_undef();
        }
        unsigned long long g = (unsigned long long)gd;
        RBig p;
        if (!ncea_generate_prime_bits((int)bits, 0, 0, 0, 0, 0, &p)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to generate DH parameters");
            return v_undef();
        }
        int pn = (int)((bits + 7) / 8);
        pb = (unsigned char *)malloc((size_t)pn);
        if (!pb) { modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
        rb_to_bytes(&p, pb, (size_t)pn); plen = (size_t)pn;
        unsigned char tmp[8]; int ti = 0;
        unsigned long long gv2 = g;
        while (gv2) { tmp[7 - ti++] = (unsigned char)(gv2 & 0xffu); gv2 >>= 8; }
        gb = (unsigned char *)malloc((size_t)(ti ? ti : 1));
        if (!gb) { free(pb); modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
        memcpy(gb, tmp + 8 - ti, (size_t)(ti ? ti : 1)); glen = (size_t)(ti ? ti : 1);
    } else {
        if (argv[0].t == V_STR && argc > 1 && ncea_arg_is_enc(argv[1])) {
            primeenc = argv[1];
            if (argc > 2) genv = argv[2];
            if (argc > 3 && argv[3].t == V_STR) { /* generator encoding handled below */ }
        } else {
            if (argc > 1 && (argv[1].t == V_NUM || argv[1].t == V_STR || (argv[1].t == V_OBJ && argv[1].u.o && argv[1].u.o->ta_kind > 0))) genv = argv[1];
        }
        if (!ncea_take_bytes(vm, argv[0], primeenc, &pb, &plen)) return v_undef();
        if (plen > 0 && !(pb[plen - 1] & 1u)) {
            free(pb);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid DH parameters");
            return v_undef();
        }
        if (genv.t == V_UNDEF || genv.t == V_NULL) {
            gb = (unsigned char *)malloc(1);
            if (gb) { gb[0] = 2; glen = 1; }
        } else if (genv.t == V_NUM) {
            double gd = value_to_number(genv);
            if (vm_stopped(vm)) { free(pb); return v_undef(); }
            if (!isfinite(gd) || trunc(gd) != gd || gd < 2 || gd > 2147483647.0) {
                free(pb);
                modn_throw_code(vm, "Error", "ERR_OSSL_DH_BAD_GENERATOR", "error:02800065:Diffie-Hellman routines::bad generator");
                return v_undef();
            }
            unsigned long long g = (unsigned long long)gd;
            unsigned char tmp[8]; int ti = 0;
            while (g) { tmp[7 - ti++] = (unsigned char)(g & 0xffu); g >>= 8; }
            gb = (unsigned char *)malloc((size_t)(ti ? ti : 1));
            if (gb) { memcpy(gb, tmp + 8 - ti, (size_t)(ti ? ti : 1)); glen = (size_t)(ti ? ti : 1); }
        } else {
            Value genc = (argc > 3) ? argv[3] : (argc > 2 && argv[2].t == V_STR && ncea_arg_is_enc(argv[2]) ? argv[2] : v_undef());
            if (!ncea_take_bytes(vm, genv, genc, &gb, &glen)) { free(pb); return v_undef(); }
        }
        if (!gb || glen == 0) { free(pb); free(gb); modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid DH parameters"); return v_undef(); }
    }
    Value inst = v_undef();
    ncea_dh_setup(vm, &inst, pb, plen, gb, glen);
    free(pb); free(gb);
    return inst;
}
static Value ncea_dh_group(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR || !argv[0].u.s) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"name\" argument must be of type string");
        return v_undef();
    }
    const CmDhGroup *g = NULL;
    for (size_t i = 0; i < sizeof(ncea_dh_groups) / sizeof(ncea_dh_groups[0]); i++)
        if (!strcmp(argv[0].u.s, ncea_dh_groups[i].name)) { g = &ncea_dh_groups[i]; break; }
    if (!g) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Unknown Diffie-Hellman group");
        return v_undef();
    }
    size_t hexlen = strlen(g->hex), pn = hexlen / 2;
    unsigned char *pb = (unsigned char *)malloc(pn);
    if (!pb) { modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
    for (size_t i = 0; i < pn; i++) {
        int hi = g->hex[2 * i], lo = g->hex[2 * i + 1];
        hi = hi >= 'a' ? hi - 'a' + 10 : hi >= 'A' ? hi - 'A' + 10 : hi - '0';
        lo = lo >= 'a' ? lo - 'a' + 10 : lo >= 'A' ? lo - 'A' + 10 : lo - '0';
        pb[i] = (unsigned char)((hi << 4) | lo);
    }
    Value inst = ncea_dh_new(vm, 1);
    obj_set(inst.u.o, "\001_eca_dh_p", zlib_buffer_from(vm, pb, pn));
    unsigned char gen = 2;
    obj_set(inst.u.o, "\001_eca_dh_g", zlib_buffer_from(vm, &gen, 1));
    free(pb);
    return inst;
}
static int ncea_dh_priv_from(VM *vm, Value thisv, RBig *priv, RBig *p) {
    unsigned char *pb = NULL, *kb = NULL; size_t pn = 0, kn = 0;
    if (!ncea_dh_get_buf(vm, thisv, "\001_eca_dh_p", &pb, &pn)) return 0;
    if (!ncea_dh_get_buf(vm, thisv, "\001_eca_dh_priv", &kb, &kn)) { free(pb); return -1; }
    if (!kb || kn == 0) { free(pb); free(kb); return -1; }
    rb_from_bytes(p, pb, pn); rb_from_bytes(priv, kb, kn);
    free(pb); free(kb);
    return 1;
}
static Value ncea_dh_generate(VM *vm, Value thisv, int argc, Value *argv) {
    if (!ncea_dh_is_instance(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    unsigned char *pb = NULL, *gb = NULL; size_t pn = 0, gn = 0;
    if (!ncea_dh_get_buf(vm, thisv, "\001_eca_dh_p", &pb, &pn)) return v_undef();
    if (!ncea_dh_get_buf(vm, thisv, "\001_eca_dh_g", &gb, &gn)) { free(pb); return v_undef(); }
    RBig p, g; rb_from_bytes(&p, pb, pn); rb_from_bytes(&g, gb, gn);
    int privlen = (int)(pn / 2); if (privlen > 32) privlen = 32; if (privlen < 8) privlen = 8;
    unsigned char *kb = (unsigned char *)malloc((size_t)privlen);
    if (!kb) { free(pb); free(gb); modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
    RBig priv;
    for (;;) {
        crypto_random_bytes(kb, (size_t)privlen);
        kb[0] |= 0x80u;
        rb_from_bytes(&priv, kb, (size_t)privlen);
        if (priv.n > 0 && rb_cmp(&priv, &p) < 0) break;
    }
    RBig pub; rb_modpow(&g, &priv, &p, &pub);
    obj_set(thisv.u.o, "\001_eca_dh_priv", zlib_buffer_from(vm, kb, (size_t)privlen));
    free(kb);
    unsigned char *out = (unsigned char *)malloc(pn);
    if (!out) { free(pb); free(gb); modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
    rb_to_bytes(&pub, out, pn);
    obj_set(thisv.u.o, "\001_eca_dh_pub", zlib_buffer_from(vm, out, pn));
    free(pb); free(gb);
    Value res = ncea_out_value(vm, out, pn, ncea_enc_arg(argc, argv, 0));
    free(out);
    return res;
}
static Value ncea_dh_get_vals(VM *vm, Value thisv, int argc, Value *argv, const char *key,
                              const char *cache_key) {
    (void)cache_key;
    if (!ncea_dh_is_instance(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (!strcmp(key, "\001_eca_dh_priv")) {
        unsigned char *pb = NULL; size_t pn = 0;
        if (!ncea_dh_get_buf(vm, thisv, "\001_eca_dh_p", &pb, &pn)) return v_undef();
        free(pb);
        RBig d, p; int st = ncea_dh_priv_from(vm, thisv, &d, &p);
        if (st <= 0) {
            if (vm_stopped(vm)) return v_undef();
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_STATE", "No private key - did you forget to generate one?");
            return v_undef();
        }
    }
    unsigned char *b = NULL; size_t n = 0;
    if (!ncea_dh_get_buf(vm, thisv, key, &b, &n) || !b || n == 0) {
        free(b);
        if (vm_stopped(vm)) return v_undef();
        if (!strcmp(key, "\001_eca_dh_pub"))
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_STATE", "No public key - did you forget to generate one?");
        else
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_STATE", "No key material");
        return v_undef();
    }
    Value res = ncea_out_value(vm, b, n, ncea_enc_arg(argc, argv, 0));
    free(b);
    return res;
}
static Value ncea_dh_compute_secret(VM *vm, Value thisv, int argc, Value *argv) {
    if (!ncea_dh_is_instance(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"otherPublicKey\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
    RBig p, priv; int st = ncea_dh_priv_from(vm, thisv, &priv, &p);
    Value inenc = (argc > 1 && argv[1].t == V_STR) ? argv[1] : v_undef();
    Value outenc = (argc > 2 && argv[2].t == V_STR) ? argv[2] : v_undef();
    if (st < 0) return ncea_out_value(vm, (const unsigned char *)"", 0, outenc);
    if (st == 0) return v_undef();
    unsigned char *ob = NULL; size_t on = 0;
    if (!ncea_take_bytes(vm, argv[0], inenc, &ob, &on)) return v_undef();
    RBig y; rb_from_bytes(&y, ob, on);
    free(ob);
    RBig one;
    rb_from_u32(&one, 1);
    if (rb_cmp(&y, &one) <= 0 || rb_cmp(&y, &p) >= 0) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to compute Diffie-Hellman secret");
        return v_undef();
    }
    RBig sec; if (!rb_modpow(&y, &priv, &p, &sec)) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to compute Diffie-Hellman secret");
        return v_undef();
    }
    size_t pn = 0;
    unsigned char *pb = NULL;
    if (!ncea_dh_get_buf(vm, thisv, "\001_eca_dh_p", &pb, &pn)) return v_undef();
    free(pb);
    unsigned char *out = (unsigned char *)malloc(pn);
    if (!out) { modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
    rb_to_bytes(&sec, out, pn);
    Value res = ncea_out_value(vm, out, pn, outenc);
    free(out);
    return res;
}
static Value ncea_dh_set_private(VM *vm, Value thisv, int argc, Value *argv) {
    if (!ncea_dh_is_instance(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"privateKey\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
    unsigned char *p = NULL; size_t n = 0;
    Value encv = argc > 1 ? argv[1] : v_undef();
    if (!ncea_take_bytes(vm, argv[0], encv, &p, &n)) return v_undef();
    obj_set(thisv.u.o, "\001_eca_dh_priv", zlib_buffer_from(vm, p, n));
    free(p);
    return thisv;
}
static Value ncea_dh_set_public(VM *vm, Value thisv, int argc, Value *argv) {
    if (!ncea_dh_is_instance(vm, thisv)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"publicKey\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
    unsigned char *p = NULL; size_t n = 0;
    Value encv = argc > 1 ? argv[1] : v_undef();
    if (!ncea_take_bytes(vm, argv[0], encv, &p, &n)) return v_undef();
    unsigned char *pb = NULL; size_t pn = 0;
    if (!ncea_dh_get_buf(vm, thisv, "\001_eca_dh_p", &pb, &pn)) { free(p); return v_undef(); }
    /* normalize to modulus byte length */
    RBig y, P; rb_from_bytes(&y, p, n); rb_from_bytes(&P, pb, pn);
    free(p); free(pb);
    if (rb_cmp(&y, &P) >= 0 || rb_is_zero(&y) || rb_is_one(&y)) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Failed to compute Diffie-Hellman secret");
        return v_undef();
    }
    size_t outn = 0;
    unsigned char *out = rb_to_be_alloc(&y, &outn);
    if (!out) { modn_throw_code(vm, "RangeError", "Out of memory", "Out of memory"); return v_undef(); }
    obj_set(thisv.u.o, "\001_eca_dh_pub", zlib_buffer_from(vm, out, outn));
    free(out);
    (void)pn;
    return thisv;
}

/* ===================== native dispatch ===================== */
static Value ncea_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode >= 13700 && mode < 13701) return ncea_ecdh_create(vm, argc, argv);
    if (mode >= 13701 && mode < 13702) {
        Obj *inst = NULL;
        if (vm->native_constructing && thisv.t == V_OBJ && thisv.u.o) inst = thisv.u.o;
        else inst = obj_new(OBJ_OBJECT), inst->proto = ncea_ecdh_proto(vm);
        if (argc < 1 || argv[0].t != V_STR || !argv[0].u.s) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"curve\" argument must be of type string");
            return v_undef();
        }
        int cid = ncea_curve_lookup(argv[0].u.s);
        if (cid < 0) {
            modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_CURVE", "Invalid EC curve name");
            return v_undef();
        }
        obj_set(inst, "\001_eca_ecdh_cid", v_num((double)cid));
        return v_obj(inst);
    }
    if (mode >= 13702 && mode < 13703) return ncea_ecdh_compute_secret(vm, thisv, argc, argv);
    if (mode >= 13703 && mode < 13704) return ncea_ecdh_set_private(vm, thisv, argc, argv);
    if (mode >= 13704 && mode < 13705) return ncea_ecdh_set_public(vm, thisv, argc, argv);
    if (mode >= 13705 && mode < 13706) return ncea_ecdh_get_private_keys(vm, thisv, argc, argv);
    if (mode >= 13706 && mode < 13707) return ncea_ecdh_generate_keys(vm, thisv, argc, argv);
    if (mode >= 13707 && mode < 13708) return ncea_ecdh_get_public_keys(vm, thisv, argc, argv);
    if (mode >= 13708 && mode < 13709) return ncea_ecdh_convert_key(vm, argc, argv);
    if (mode >= 13710 && mode < 13711) return ncea_dh_create(vm, argc, argv);
    if (mode >= 13711 && mode < 13712) {
        Obj *inst = NULL;
        if (vm->native_constructing && thisv.t == V_OBJ && thisv.u.o) inst = thisv.u.o;
        else { inst = obj_new(OBJ_OBJECT); inst->proto = ncea_dh_proto(vm); }
        /* recreate via create then copy state to preserve supplied this for new */
        Value created = ncea_dh_create(vm, argc, argv);
        if (vm_stopped(vm)) return v_undef();
        if (created.t == V_OBJ && created.u.o) {
            const char *keys[] = { "\001_eca_dh_marker", "\001_eca_dh_p", "\001_eca_dh_g", "\001_eca_dh_priv", "\001_eca_dh_pub", NULL };
            for (int i = 0; keys[i]; i++) {
                Value kv = obj_get(created.u.o, keys[i]);
                if (kv.t != V_UNDEF) obj_set(inst, keys[i], kv);
            }
            obj_set(inst, "verifyError", v_num(0));
            return v_obj(inst);
        }
        return created;
    }
    if (mode >= 13712 && mode < 13713) return ncea_dh_group(vm, argc, argv);
    if (mode >= 13713 && mode < 13714) return ncea_dh_generate(vm, thisv, argc, argv);
    if (mode >= 13714 && mode < 13715) return ncea_dh_compute_secret(vm, thisv, argc, argv);
    if (mode >= 13715 && mode < 13716) return ncea_dh_get_vals(vm, thisv, argc, argv, "\001_eca_dh_p", NULL);
    if (mode >= 13716 && mode < 13717) return ncea_dh_get_vals(vm, thisv, argc, argv, "\001_eca_dh_g", NULL);
    if (mode >= 13717 && mode < 13718) return ncea_dh_get_vals(vm, thisv, argc, argv, "\001_eca_dh_pub", NULL);
    if (mode >= 13718 && mode < 13719) return ncea_dh_get_vals(vm, thisv, argc, argv, "\001_eca_dh_priv", NULL);
    if (mode >= 13719 && mode < 13720) return ncea_dh_set_private(vm, thisv, argc, argv);
    if (mode >= 13720 && mode < 13721) return ncea_dh_set_public(vm, thisv, argc, argv);
    if (mode >= 13722 && mode < 13723) return ncea_dh_group(vm, argc, argv);
    if (mode >= 13730 && mode < 13731) return ncea_checkprime_impl(vm, argc, argv, 1);
    if (mode >= 13731 && mode < 13732) return ncea_checkprime_impl(vm, argc, argv, 0);
    if (mode >= 13732 && mode < 13733) return ncea_genprime_impl(vm, argc, argv, 1);
    if (mode >= 13733 && mode < 13734) return ncea_genprime_impl(vm, argc, argv, 0);
    return v_undef();
}
