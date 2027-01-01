/* c-JSC Node compatibility: crypto KDFs (PBKDF2/HKDF/scrypt) and
 * util additions (parseArgs/styleText/parseEnv). Pure C99/libc. */

/* ===================== crypto KDFs ===================== */
typedef struct {
    unsigned char *data;
    size_t len;
} CmBytes;

static int cm_alg_check(VM *vm, const char *digest) {
    int alg = node_hash_alg_id(digest);
    if (alg < 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Invalid digest: %s", digest ? digest : "");
        vm_throw_named(vm, "TypeError", msg);
        if (vm->thrown.t == V_OBJ && vm->thrown.u.o) obj_set(vm->thrown.u.o, "code", v_str("ERR_CRYPTO_INVALID_DIGEST"));
        return -1;
    }
    return alg;
}

static Value cm_arraybuffer_from(VM *vm, const unsigned char *p, size_t n) {
    Value av = ab_new(vm, (int)n);
    if (av.t == V_OBJ && av.u.o) {
        Obj *bytes = ta_buffer_bytes(av.u.o);
        if (bytes) for (size_t i = 0; i < n && i < (size_t)bytes->len; i++) bytes->items[i] = v_num((double)p[i]);
    }
    return av;
}

static int cm_take_bytes(VM *vm, Value v, const char *what, unsigned char **out, size_t *outlen) {
    *out = NULL; *outlen = 0;
    if (!node_crypto_bytes(vm, v, v_undef(), out, outlen)) return 0;
    (void)what;
    return 1;
}

static int cm_uint_arg(VM *vm, Value v, const char *name, double min, double max, unsigned long long *out) {
    double d = value_to_number(v);
    if (vm_stopped(vm)) return 0;
    if (!isfinite(d) || floor(d) != d || d < min || d > max) {
        char msg[192];
        if (max > 1.0e9) snprintf(msg, sizeof(msg), "The value of \"%s\" is out of range. It must be >= %g && <= %.0f. Received %g", name, min, max, d);
        else snprintf(msg, sizeof(msg), "The value of \"%s\" is out of range. It must be >= %g and <= %g. Received %g", name, min, max, d);
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
        return 0;
    }
    *out = (unsigned long long)d;
    return 1;
}

static void cm_pbkdf2_run(int alg, const unsigned char *pass, size_t passlen,
                          const unsigned char *salt, size_t saltlen,
                          unsigned long long iters, unsigned char *out, size_t outlen) {
    int hlen = node_hash_digest_size(alg);
    if (hlen <= 0 || outlen == 0) return;
    size_t blocks = (outlen + (size_t)hlen - 1) / (size_t)hlen;
    unsigned char *u = (unsigned char *)malloc((size_t)hlen);
    unsigned char *t = (unsigned char *)malloc((size_t)hlen);
    unsigned char *acc = (unsigned char *)malloc((size_t)hlen);
    unsigned char *in = (unsigned char *)malloc(saltlen + 4);
    if (!u || !t || !acc || !in) { free(u); free(t); free(acc); free(in); return; }
    if (saltlen) memcpy(in, salt, saltlen);
    size_t pos = 0;
    for (size_t b = 1; b <= blocks; b++) {
        uint32_t idx = (uint32_t)b;
        in[saltlen] = (unsigned char)((idx >> 24) & 0xffu);
        in[saltlen + 1] = (unsigned char)((idx >> 16) & 0xffu);
        in[saltlen + 2] = (unsigned char)((idx >> 8) & 0xffu);
        in[saltlen + 3] = (unsigned char)(idx & 0xffu);
        size_t ul = 0;
        node_hmac_compute(alg, pass, passlen, in, saltlen + 4, u, &ul);
        if (ul != (size_t)hlen) { memcpy(t, u, ul < (size_t)hlen ? ul : (size_t)hlen); memset(t + ul, 0, ul < (size_t)hlen ? (size_t)hlen - ul : 0); ul = (size_t)hlen; }
        memcpy(acc, u, (size_t)hlen);
        for (unsigned long long j = 1; j < iters; j++) {
            node_hmac_compute(alg, pass, passlen, u, (size_t)hlen, t, &ul);
            if (ul != (size_t)hlen) { memset(t + ul, 0, ul < (size_t)hlen ? (size_t)hlen - ul : 0); ul = (size_t)hlen; }
            for (int k = 0; k < hlen; k++) acc[k] ^= t[k];
            memcpy(u, t, (size_t)hlen);
        }
        size_t take = outlen - pos < (size_t)hlen ? outlen - pos : (size_t)hlen;
        memcpy(out + pos, acc, take);
        pos += take;
        if (pos >= outlen) break;
    }
    free(u); free(t); free(acc); free(in);
}

static Value cm_pbkdf2_impl(VM *vm, int argc, Value *argv, int is_sync) {
    if (argc < (is_sync ? 5 : 6)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"password\", \"salt\", \"iterations\", \"keylen\", and \"digest\" arguments are required");
        return v_undef();
    }
    char *dig = modn_arg(vm, argc, argv, 4);
    int alg = cm_alg_check(vm, dig);
    if (alg < 0) { free(dig); return v_undef(); }
    free(dig);
    unsigned char *pass = NULL, *salt = NULL; size_t pl = 0, sl = 0;
    if (!cm_take_bytes(vm, argv[0], "password", &pass, &pl)) return v_undef();
    if (!cm_take_bytes(vm, argv[1], "salt", &salt, &sl)) { free(pass); return v_undef(); }
    unsigned long long iters = 0, keylen = 0;
    if (!cm_uint_arg(vm, argv[2], "iterations", 1, 2147483647.0, &iters)) { free(pass); free(salt); return v_undef(); }
    if (!cm_uint_arg(vm, argv[3], "keylen", 0, 2147483647.0, &keylen)) { free(pass); free(salt); return v_undef(); }
    if (keylen == 0) {
        modn_throw_code(vm, "Error", NULL, "Deriving bits failed");
        free(pass); free(salt); return v_undef();
    }
    Value cb = v_undef();
    if (!is_sync) {
        cb = argv[5];
        if (!value_is_callable_value(cb)) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"callback\" argument must be of type function");
            free(pass); free(salt); return v_undef();
        }
    }
    unsigned char *out = (unsigned char *)xmalloc((size_t)(keylen ? keylen : 1));
    if (!out) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "Out of memory");
        free(pass); free(salt); return v_undef();
    }
    cm_pbkdf2_run(alg, pass, pl, salt, sl, iters, out, (size_t)keylen);
    free(pass); free(salt);
    Value res = zlib_buffer_from(vm, out, (size_t)keylen);
    free(out);
    if (is_sync) return res;
    zlib_schedule_cb(vm, cb, v_null(), res);
    return v_undef();
}

static unsigned char *cm_hkdf_run(int alg, const unsigned char *ikm, size_t ikml,
                                  const unsigned char *salt, size_t saltl,
                                  const unsigned char *info, size_t infol,
                                  size_t outlen) {
    int hlen = node_hash_digest_size(alg);
    if (hlen <= 0) return NULL;
    if (outlen > (size_t)255 * (size_t)hlen) return NULL;
    unsigned char zeros[128]; memset(zeros, 0, sizeof(zeros));
    unsigned char prk[64]; size_t prkl = 0;
    node_hmac_compute(alg, saltl ? salt : zeros, saltl ? saltl : (size_t)hlen, ikm, ikml, prk, &prkl);
    if (prkl != (size_t)hlen) return NULL;
    unsigned char *out = (unsigned char *)xmalloc(outlen ? outlen : 1);
    unsigned char *msg = (unsigned char *)xmalloc(infol + 32);
    if (!out || !msg) { free(out); free(msg); return NULL; }
    unsigned char t[64]; size_t tl = 0, pos = 0;
    unsigned ctr = 1;
    while (pos < outlen) {
        size_t m = 0;
        if (tl) { memcpy(msg + m, t, tl); m += tl; }
        if (infol) { memcpy(msg + m, info, infol); m += infol; }
        msg[m++] = (unsigned char)ctr;
        node_hmac_compute(alg, prk, prkl, msg, m, t, &tl);
        size_t take = outlen - pos < tl ? outlen - pos : tl;
        memcpy(out + pos, t, take); pos += take;
        if (++ctr > 255) break;
    }
    free(msg);
    return out;
}

static Value cm_hkdf_impl(VM *vm, int argc, Value *argv, int is_sync) {
    if (argc < (is_sync ? 5 : 6)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"digest\", \"ikm\", \"salt\", \"info\", and \"keylen\" arguments are required");
        return v_undef();
    }
    char *dig = modn_arg(vm, argc, argv, 0);
    int alg = cm_alg_check(vm, dig);
    if (alg < 0) { free(dig); return v_undef(); }
    free(dig);
    unsigned char *ikm = NULL, *salt = NULL, *info = NULL; size_t il = 0, sl = 0, fl = 0;
    if (!cm_take_bytes(vm, argv[1], "ikm", &ikm, &il)) return v_undef();
    if (argv[2].t != V_UNDEF && argv[2].t != V_NULL && !cm_take_bytes(vm, argv[2], "salt", &salt, &sl)) { free(ikm); return v_undef(); }
    if (argv[3].t != V_UNDEF && argv[3].t != V_NULL && !cm_take_bytes(vm, argv[3], "info", &info, &fl)) { free(ikm); free(salt); return v_undef(); }
    unsigned long long keylen = 0;
    if (!cm_uint_arg(vm, argv[4], "keylen", 0, 2147483647.0, &keylen)) { free(ikm); free(salt); free(info); return v_undef(); }
    if (keylen > (unsigned long long)255 * (unsigned long long)node_hash_digest_size(alg)) {
        modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_KEYLEN", "Invalid key length");
        free(ikm); free(salt); free(info); return v_undef();
    }
    Value cb = v_undef();
    if (!is_sync) {
        cb = argv[5];
        if (!value_is_callable_value(cb)) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"callback\" argument must be of type function");
            free(ikm); free(salt); free(info); return v_undef();
        }
    }
    unsigned char *out = cm_hkdf_run(alg, ikm, il, salt, sl, info, fl, (size_t)keylen);
    free(ikm); free(salt); free(info);
    if (!out) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_HKDF_FAILED", "HKDF operation failed");
        return v_undef();
    }
    Value res = cm_arraybuffer_from(vm, out, (size_t)keylen);
    free(out);
    if (is_sync) return res;
    zlib_schedule_cb(vm, cb, v_null(), res);
    return v_undef();
}

/* scrypt (RFC 7914) */
static uint32_t cm_rotl32(uint32_t x, int c) { return (x << c) | (x >> (32 - c)); }

static void cm_salsa20_8(uint32_t out[16], const uint32_t in[16]) {
    uint32_t x[16];
    for (int i = 0; i < 16; i++) x[i] = in[i];
    for (int i = 0; i < 8; i += 2) {
        x[4]  ^= cm_rotl32(x[0]  + x[12], 7);  x[8]  ^= cm_rotl32(x[4]  + x[0],  9);
        x[12] ^= cm_rotl32(x[8]  + x[4],  13); x[0]  ^= cm_rotl32(x[12] + x[8],  18);
        x[9]  ^= cm_rotl32(x[5]  + x[1],  7);  x[13] ^= cm_rotl32(x[9]  + x[5],  9);
        x[1]  ^= cm_rotl32(x[13] + x[9],  13); x[5]  ^= cm_rotl32(x[1]  + x[13], 18);
        x[14] ^= cm_rotl32(x[10] + x[6],  7);  x[2]  ^= cm_rotl32(x[14] + x[10], 9);
        x[6]  ^= cm_rotl32(x[2]  + x[14], 13); x[10] ^= cm_rotl32(x[6]  + x[2],  18);
        x[3]  ^= cm_rotl32(x[15] + x[11], 7);  x[7]  ^= cm_rotl32(x[3]  + x[15], 9);
        x[11] ^= cm_rotl32(x[7]  + x[3],  13); x[15] ^= cm_rotl32(x[11] + x[7],  18);
        x[1]  ^= cm_rotl32(x[0]  + x[3],  7);  x[2]  ^= cm_rotl32(x[1]  + x[0],  9);
        x[3]  ^= cm_rotl32(x[2]  + x[1],  13); x[0]  ^= cm_rotl32(x[3]  + x[2],  18);
        x[6]  ^= cm_rotl32(x[5]  + x[4],  7);  x[7]  ^= cm_rotl32(x[6]  + x[5],  9);
        x[4]  ^= cm_rotl32(x[7]  + x[6],  13); x[5]  ^= cm_rotl32(x[4]  + x[7],  18);
        x[11] ^= cm_rotl32(x[10] + x[9],  7);  x[8]  ^= cm_rotl32(x[11] + x[10], 9);
        x[9]  ^= cm_rotl32(x[8]  + x[11], 13); x[10] ^= cm_rotl32(x[9]  + x[8],  18);
        x[12] ^= cm_rotl32(x[15] + x[14], 7);  x[13] ^= cm_rotl32(x[12] + x[15], 9);
        x[14] ^= cm_rotl32(x[13] + x[12], 13); x[15] ^= cm_rotl32(x[14] + x[13], 18);
    }
    for (int i = 0; i < 16; i++) out[i] = x[i] + in[i];
}

static uint32_t cm_le32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void cm_put_le32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v & 0xffu); p[1] = (unsigned char)((v >> 8) & 0xffu);
    p[2] = (unsigned char)((v >> 16) & 0xffu); p[3] = (unsigned char)((v >> 24) & 0xffu);
}

static void cm_blockmix(unsigned char *B, unsigned char *Y, int r) {
    uint32_t X[16], T[16];
    for (int i = 0; i < 16; i++) X[i] = cm_le32(B + (size_t)(2 * r - 1) * 64 + i * 4);
    for (int i = 0; i < 2 * r; i++) {
        for (int k = 0; k < 16; k++) T[k] = X[k] ^ cm_le32(B + (size_t)i * 64 + k * 4);
        cm_salsa20_8(X, T);
        int oi = (i & 1) ? (r + i / 2) : (i / 2);
        for (int k = 0; k < 16; k++) cm_put_le32(Y + (size_t)oi * 64 + k * 4, X[k]);
    }
    memcpy(B, Y, (size_t)128 * (size_t)r);
}

static void cm_romix(unsigned char *B, int N, int r) {
    size_t bs = (size_t)128 * (size_t)r;
    unsigned char *V = (unsigned char *)malloc((size_t)N * bs);
    unsigned char *Y = (unsigned char *)malloc(bs);
    if (!V || !Y) { free(V); free(Y); return; }
    for (int i = 0; i < N; i++) {
        memcpy(V + (size_t)i * bs, B, bs);
        cm_blockmix(B, Y, r);
    }
    for (int i = 0; i < N; i++) {
        size_t last = (size_t)(2 * r - 1) * 64;
        uint64_t j = (uint64_t)cm_le32(B + last) | ((uint64_t)cm_le32(B + last + 4) << 32);
        size_t idx = (size_t)(j & (uint64_t)(N - 1));
        const unsigned char *vj = V + idx * bs;
        for (size_t k = 0; k < bs; k++) B[k] ^= vj[k];
        cm_blockmix(B, Y, r);
    }
    free(V); free(Y);
}

static int cm_scrypt_run(const unsigned char *pass, size_t pl, const unsigned char *salt, size_t sl,
                         int N, int r, int p, unsigned char *out, size_t outlen) {
    size_t blen = (size_t)p * 128 * (size_t)r;
    unsigned char *B = (unsigned char *)xmalloc(blen ? blen : 1);
    if (!B) return 0;
    cm_pbkdf2_run(1, pass, pl, salt, sl, 1, B, blen);
    for (int i = 0; i < p; i++) cm_romix(B + (size_t)i * 128 * (size_t)r, N, r);
    cm_pbkdf2_run(1, pass, pl, B, blen, 1, out, outlen);
    free(B);
    return 1;
}

static int cm_scrypt_params(VM *vm, Value opts, int *N, int *r, int *p, unsigned long long *maxmem) {
    double nd = 16384, rd = 8, pd = 1, md = 32.0 * 1024 * 1024;
    if (opts.t == V_OBJ && opts.u.o) {
        Value v = get_property(vm, opts, "N");
        if (vm_stopped(vm)) return 0;
        if (v.t != V_UNDEF) nd = value_to_number(v);
        v = get_property(vm, opts, "cost");
        if (vm_stopped(vm)) return 0;
        if (v.t != V_UNDEF) nd = value_to_number(v);
        v = get_property(vm, opts, "r");
        if (vm_stopped(vm)) return 0;
        if (v.t != V_UNDEF) rd = value_to_number(v);
        v = get_property(vm, opts, "p");
        if (vm_stopped(vm)) return 0;
        if (v.t != V_UNDEF) pd = value_to_number(v);
        v = get_property(vm, opts, "maxmem");
        if (vm_stopped(vm)) return 0;
        if (v.t != V_UNDEF) md = value_to_number(v);
    }
    if (!(nd >= 2) || floor(nd) != nd || nd > 2147483648.0 || (((unsigned long long)nd) & (((unsigned long long)nd) - 1ULL)) != 0) {
        modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_SCRYPT_PARAMS", "Invalid scrypt params");
        return 0;
    }
    if (!(rd >= 1) || floor(rd) != rd || rd > 2147483647.0) {
        modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_SCRYPT_PARAMS", "Invalid scrypt params");
        return 0;
    }
    if (!(pd >= 1) || floor(pd) != pd || pd > 2147483647.0) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"p\" is out of range.");
        return 0;
    }
    if (!(md >= 0) || !isfinite(md)) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"maxmem\" is out of range.");
        return 0;
    }
    unsigned long long n = (unsigned long long)nd, rr = (unsigned long long)rd, pp = (unsigned long long)pd;
    unsigned long long mem = 128ULL * n * rr;
    if (n > 0xffffffffULL / 128ULL / rr || mem > (unsigned long long)md || mem > 0x7fffffffULL) {
        modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_SCRYPT_PARAMS", "Invalid scrypt params");
        return 0;
    }
    if (rr > 0x7fffffffULL / 128ULL / pp) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"p\" is out of range.");
        return 0;
    }
    *N = (int)n; *r = (int)rr; *p = (int)pp; *maxmem = (unsigned long long)md;
    return 1;
}

static Value cm_scrypt_impl(VM *vm, int argc, Value *argv, int is_sync) {
    int need = is_sync ? 3 : 4;
    if (argc < need) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"password\", \"salt\", and \"keylen\" arguments are required");
        return v_undef();
    }
    unsigned char *pass = NULL, *salt = NULL; size_t pl = 0, sl = 0;
    if (!cm_take_bytes(vm, argv[0], "password", &pass, &pl)) return v_undef();
    if (!cm_take_bytes(vm, argv[1], "salt", &salt, &sl)) { free(pass); return v_undef(); }
    unsigned long long keylen = 0;
    if (!cm_uint_arg(vm, argv[2], "keylen", 0, 2147483647.0, &keylen)) { free(pass); free(salt); return v_undef(); }
    Value opts = v_undef(), cb = v_undef();
    int ai = 3;
    if (ai < argc && argv[ai].t == V_OBJ && argv[ai].u.o) { opts = argv[ai]; ai++; }
    if (!is_sync) {
        if (ai < argc) cb = argv[ai];
        if (!value_is_callable_value(cb)) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"callback\" argument must be of type function");
            free(pass); free(salt); return v_undef();
        }
    }
    int N = 16384, r = 8, p = 1; unsigned long long maxmem = 0;
    if (!cm_scrypt_params(vm, opts, &N, &r, &p, &maxmem)) { free(pass); free(salt); return v_undef(); }
    unsigned char *out = (unsigned char *)xmalloc((size_t)(keylen ? keylen : 1));
    if (!out) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "Out of memory");
        free(pass); free(salt); return v_undef();
    }
    int ok = cm_scrypt_run(pass, pl, salt, sl, N, r, p, out, (size_t)keylen);
    free(pass); free(salt);
    if (!ok) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_OPERATION_FAILED", "Out of memory");
        free(out); return v_undef();
    }
    Value res = zlib_buffer_from(vm, out, (size_t)keylen);
    free(out);
    if (is_sync) return res;
    zlib_schedule_cb(vm, cb, v_null(), res);
    return v_undef();
}

/* ===================== util.parseArgs ===================== */
typedef struct {
    char *name;
    char shortc;
    int type; /* 0 string, 1 boolean */
    int multiple;
    int has_default;
    Value defv;
} CmOpt;

typedef struct {
    char *raw;
    int is_pos;
} CmArgTok;

static void cm_pa_free_opts(CmOpt *opts, int n) {
    if (!opts) return;
    for (int i = 0; i < n; i++) free(opts[i].name);
    free(opts);
}
static void cm_pa_throw(VM *vm, const char *code, const char *msg) {
    modn_throw_code(vm, "TypeError", code, msg);
}
static CmOpt *cm_pa_find_long(CmOpt *opts, int n, const char *name, int len) {
    for (int i = 0; i < n; i++) {
        if ((int)strlen(opts[i].name) == len && !strncmp(opts[i].name, name, (size_t)len)) return &opts[i];
    }
    return NULL;
}
static CmOpt *cm_pa_find_short(CmOpt *opts, int n, char c) {
    for (int i = 0; i < n; i++) if (opts[i].shortc == c) return &opts[i];
    for (int i = 0; i < n; i++) if (opts[i].name[0] == c && opts[i].name[1] == 0) return &opts[i];
    return NULL;
}

static void cm_pa_token(VM *vm, Obj *tokens, const char *kind, const char *name, const char *rawname,
                        double index, int has_value, Value value, int inline_value) {
    if (!tokens) return;
    Obj *t = obj_new(OBJ_OBJECT);
    obj_set(t, "kind", v_str(kind));
    if (name) obj_set(t, "name", v_str(name));
    if (rawname) obj_set(t, "rawName", v_str(rawname));
    obj_set(t, "index", v_num(index));
    if (has_value && value.t != V_UNDEF) {
        obj_set(t, "value", value);
        if (strcmp(kind, "positional")) obj_set(t, "inlineValue", v_bool(inline_value));
    }
    array_push_raw(tokens, v_obj(t));
}

static void cm_pa_set_value(VM *vm, Obj *values, CmOpt *opt, const char *name, Value val) {
    if (!opt || !opt->multiple) {
        obj_set(values, opt ? opt->name : name, val);
        return;
    }
    Value av = get_property(vm, v_obj(values), opt->name);
    Obj *arr;
    if (!vm_stopped(vm) && av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) arr = av.u.o;
    else { arr = obj_new(OBJ_ARRAY); obj_set(values, opt->name, v_obj(arr)); }
    array_push_raw(arr, val);
}

static Value cm_parse_args(VM *vm, int argc, Value *argv) {
    Value config = argc > 0 ? argv[0] : v_undef();
    Value vargs = v_undef();
    int strict = 1, allow_pos = 0, want_tokens = 0;
    Value optionsv = v_undef();
    if (config.t == V_OBJ && config.u.o) {
        Value v = get_property(vm, config, "args");
        if (vm_stopped(vm)) return v_undef();
        if (v.t != V_UNDEF) vargs = v;
        v = get_property(vm, config, "options");
        if (vm_stopped(vm)) return v_undef();
        if (v.t != V_UNDEF) optionsv = v;
        v = get_property(vm, config, "strict");
        if (vm_stopped(vm)) return v_undef();
        if (v.t != V_UNDEF) strict = value_to_bool(v);
        v = get_property(vm, config, "allowPositionals");
        if (vm_stopped(vm)) return v_undef();
        if (v.t != V_UNDEF) allow_pos = value_to_bool(v);
        v = get_property(vm, config, "tokens");
        if (vm_stopped(vm)) return v_undef();
        if (v.t != V_UNDEF) want_tokens = value_to_bool(v);
    }
    if (vargs.t == V_UNDEF) {
        Value proc = env_get(vm->global, "process");
        if (proc.t == V_OBJ && proc.u.o) {
            Value av = get_property(vm, proc, "argv");
            if (!vm_stopped(vm)) vargs = av;
        }
    }
    if (vargs.t != V_OBJ || !vargs.u.o || vargs.u.o->type != OBJ_ARRAY) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"args\" argument must be an instance of Array");
        return v_undef();
    }
    Obj *argsarr = vargs.u.o;
    int nargs = argsarr->len;
    char **args = (char **)calloc((size_t)(nargs > 0 ? nargs : 1), sizeof(char *));
    for (int i = 0; i < nargs; i++) {
        if (argsarr->items[i].t != V_STR) {
            for (int k = 0; k < i; k++) free(args[k]);
            free(args);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The elements of \"args\" must be strings");
            return v_undef();
        }
        args[i] = xstrdup(argsarr->items[i].u.s ? argsarr->items[i].u.s : "");
    }
    CmOpt *opts = NULL; int nopt = 0;
    Obj *values = obj_new(OBJ_OBJECT);
    if (optionsv.t != V_UNDEF) {
        if (optionsv.t != V_OBJ || !optionsv.u.o) {
            for (int i = 0; i < nargs; i++) free(args[i]);
            free(args);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options\" argument must be an object");
            return v_undef();
        }
        Obj *oo = optionsv.u.o;
        for (Prop *p = oo->props; p; p = p->next) {
            if (!p->key || !p->enumerable || p->accessor || p->key[0] == '\001') continue;
            Value ov = p->val;
            if (ov.t != V_OBJ || !ov.u.o) {
                for (int i = 0; i < nopt; i++) free(opts[i].name);
                free(opts);
                for (int i = 0; i < nargs; i++) free(args[i]);
                free(args);
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Option definitions must be objects");
                return v_undef();
            }
            opts = (CmOpt *)xrealloc(opts, (size_t)(nopt + 1) * sizeof(CmOpt));
            CmOpt *o = &opts[nopt];
            memset(o, 0, sizeof(*o));
            o->name = xstrdup(p->key);
            Value tv = get_property(vm, ov, "type");
            if (tv.t == V_STR && tv.u.s && !strcmp(tv.u.s, "boolean")) o->type = 1;
            else if (tv.t == V_STR && tv.u.s && !strcmp(tv.u.s, "string")) o->type = 0;
            else {
                for (int i = 0; i <= nopt; i++) free(opts[i].name);
                free(opts);
                for (int i = 0; i < nargs; i++) free(args[i]);
                free(args);
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Option type must be 'string' or 'boolean'");
                return v_undef();
            }
            Value sv = get_property(vm, ov, "short");
            if (sv.t != V_UNDEF) {
                if (sv.t != V_STR || !sv.u.s || strlen(sv.u.s) != 1) {
                    for (int i = 0; i <= nopt; i++) free(opts[i].name);
                    free(opts);
                    for (int i = 0; i < nargs; i++) free(args[i]);
                    free(args);
                    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The \"short\" option must be a single character");
                    return v_undef();
                }
                o->shortc = sv.u.s[0];
            }
            Value mv = get_property(vm, ov, "multiple");
            if (mv.t != V_UNDEF && value_to_bool(mv)) o->multiple = 1;
            Value dv = get_property(vm, ov, "default");
            if (dv.t != V_UNDEF) { o->has_default = 1; o->defv = dv; }
            nopt++;
        }
        for (int i = 0; i < nopt; i++) {
            CmOpt *o = &opts[i];
            if (!o->has_default) continue;
            if (o->multiple && o->defv.t == V_OBJ && o->defv.u.o && o->defv.u.o->type == OBJ_ARRAY) {
                Obj *arr = obj_new(OBJ_ARRAY);
                for (int k = 0; k < o->defv.u.o->len; k++) array_push_raw(arr, o->defv.u.o->items[k]);
                obj_set(values, o->name, v_obj(arr));
            } else obj_set(values, o->name, o->defv);
        }
    }
    Obj *tokens = want_tokens ? obj_new(OBJ_ARRAY) : NULL;
    Obj *positionals = obj_new(OBJ_ARRAY);
    int end_opts = 0;
    for (int i = 0; i < nargs && !vm_stopped(vm); i++) {
        const char *a = args[i];
        size_t al = strlen(a);
        if (end_opts) {
            if (strict && !allow_pos) {
                char msg[512]; snprintf(msg, sizeof(msg), "Unexpected argument '%s'. This command does not take positional arguments", a);
                cm_pa_throw(vm, "ERR_PARSE_ARGS_UNEXPECTED_POSITIONAL", msg);
                break;
            }
            array_push_raw(positionals, v_str(a));
            cm_pa_token(vm, tokens, "positional", NULL, NULL, i, 1, v_str(a), 0);
            continue;
        }
        if (!strcmp(a, "--")) {
            cm_pa_token(vm, tokens, "option-terminator", NULL, NULL, i, 0, v_undef(), 0);
            end_opts = 1;
            continue;
        }
        if (al > 2 && a[0] == '-' && a[1] == '-') {
            const char *nm = a + 2;
            const char *eq = strchr(nm, '=');
            size_t nl = eq ? (size_t)(eq - nm) : strlen(nm);
            char namebuf[512]; if (nl >= sizeof(namebuf)) nl = sizeof(namebuf) - 1;
            memcpy(namebuf, nm, nl); namebuf[nl] = 0;
            CmOpt *o = cm_pa_find_long(opts, nopt, namebuf, (int)nl);
            char rawname[520]; snprintf(rawname, sizeof(rawname), "--%s", namebuf);
            if (!o) {
                if (strict) {
                    char msg[600]; snprintf(msg, sizeof(msg), "Unknown option '%s'", rawname);
                    cm_pa_throw(vm, "ERR_PARSE_ARGS_UNKNOWN_OPTION", msg);
                    break;
                }
                if (o == NULL && strict) break;
                if (eq) {
                    Value vv = v_str(eq + 1);
                    obj_set(values, namebuf, vv);
                    cm_pa_token(vm, tokens, "option", namebuf, rawname, i, 1, vv, 1);
                } else {
                    Value vv = v_bool(1);
                    obj_set(values, namebuf, vv);
                    cm_pa_token(vm, tokens, "option", namebuf, rawname, i, 0, v_undef(), 0);
                }
                continue;
            }
            if (o->type == 1) {
                if (eq) {
                    char msg[600]; snprintf(msg, sizeof(msg), "Option '%s' does not take an argument", rawname);
                    cm_pa_throw(vm, "ERR_PARSE_ARGS_INVALID_OPTION_VALUE", msg);
                    break;
                }
                Value vv = v_bool(1);
                cm_pa_set_value(vm, values, o, o->name, vv);
                cm_pa_token(vm, tokens, "option", o->name, rawname, i, 0, v_undef(), 0);
            } else {
                Value vv = v_undef();
                int inlinev = 0;
                if (eq) { vv = v_str(eq + 1); inlinev = 1; }
                else {
                    if (i + 1 >= nargs) {
                        char msg[600]; snprintf(msg, sizeof(msg), "Option '%s <%s>' argument missing", rawname, "value");
                        cm_pa_throw(vm, "ERR_PARSE_ARGS_INVALID_OPTION_VALUE", msg);
                        break;
                    }
                    const char *nxt = args[i + 1];
                    if (nxt[0] == '-' && nxt[1]) {
                        char msg[600]; snprintf(msg, sizeof(msg), "Option '%s <%s>' argument missing", rawname, "value");
                        cm_pa_throw(vm, "ERR_PARSE_ARGS_INVALID_OPTION_VALUE", msg);
                        break;
                    }
                    vv = v_str(nxt); i++;
                }
                cm_pa_set_value(vm, values, o, o->name, vv);
                cm_pa_token(vm, tokens, "option", o->name, rawname, i - (inlinev ? 0 : (eq ? 0 : 1)), 1, vv, inlinev);
            }
            continue;
        }
        if (al > 1 && a[0] == '-' && a[1] != '-') {
            int consumed_next = 0;
            for (size_t pos = 1; pos < al && !vm_stopped(vm); pos++) {
                char c = a[pos];
                CmOpt *o = cm_pa_find_short(opts, nopt, c);
                char rawname[8]; snprintf(rawname, sizeof(rawname), "-%c", c);
                char tokname[2]; tokname[0] = c; tokname[1] = 0;
                if (!o) {
                    if (strict) {
                        char msg[128]; snprintf(msg, sizeof(msg), "Unknown option '%s'", rawname);
                        cm_pa_throw(vm, "ERR_PARSE_ARGS_UNKNOWN_OPTION", msg);
                        break;
                    }
                    obj_set(values, tokname, v_bool(1));
                    cm_pa_token(vm, tokens, "option", tokname, rawname, i, 0, v_undef(), 0);
                    continue;
                }
                if (o->type == 1) {
                    cm_pa_set_value(vm, values, o, o->name, v_bool(1));
                    cm_pa_token(vm, tokens, "option", o->name, rawname, i, 0, v_undef(), 0);
                    continue;
                }
                Value vv = v_undef();
                int inlinev = 0;
                if (pos + 1 < al) {
                    vv = v_str(a + pos + 1); inlinev = 1;
                } else {
                    if (i + 1 >= nargs) {
                        char msg[600]; snprintf(msg, sizeof(msg), "Option '%s <%s>' argument missing", rawname, "value");
                        cm_pa_throw(vm, "ERR_PARSE_ARGS_INVALID_OPTION_VALUE", msg);
                        break;
                    }
                    const char *nxt = args[i + 1];
                    if (nxt[0] == '-' && nxt[1]) {
                        char msg[600];
                        snprintf(msg, sizeof(msg), "Option '%s' argument is ambiguous.\nDid you forget to specify the option argument for '%s'?\nTo specify an option argument starting with a dash use '--%s=-XYZ' or '%s-XYZ'.", rawname, rawname, o->name, rawname);
                        cm_pa_throw(vm, "ERR_PARSE_ARGS_INVALID_OPTION_VALUE", msg);
                        break;
                    }
                    vv = v_str(nxt); consumed_next = 1; i++;
                }
                cm_pa_set_value(vm, values, o, o->name, vv);
                cm_pa_token(vm, tokens, "option", o->name, rawname, i - consumed_next, 1, vv, inlinev);
                break;
            }
            continue;
        }
        if (strict && !allow_pos) {
            char msg[600]; snprintf(msg, sizeof(msg), "Unexpected argument '%s'. This command does not take positional arguments", a);
            cm_pa_throw(vm, "ERR_PARSE_ARGS_UNEXPECTED_POSITIONAL", msg);
            break;
        }
        array_push_raw(positionals, v_str(a));
        cm_pa_token(vm, tokens, "positional", NULL, NULL, i, 1, v_str(a), 0);
    }
    Value out = v_undef();
    if (!vm_stopped(vm)) {
        Obj *res = obj_new(OBJ_OBJECT);
        obj_set(res, "values", v_obj(values));
        obj_set(res, "positionals", v_obj(positionals));
        if (want_tokens) obj_set(res, "tokens", v_obj(tokens));
        out = v_obj(res);
    }
    cm_pa_free_opts(opts, nopt);
    for (int i = 0; i < nargs; i++) free(args[i]);
    free(args);
    return out;
}

/* ===================== util.styleText ===================== */
typedef struct { const char *name; int open; int close; } CmStyle;
static const CmStyle cm_styles[] = {
    {"reset",0,0},{"bold",1,22},{"dim",2,22},{"italic",3,23},{"underline",4,24},{"blink",5,25},
    {"inverse",7,27},{"hidden",8,28},{"strikethrough",9,29},{"doubleunderline",21,24},
    {"black",30,39},{"red",31,39},{"green",32,39},{"yellow",33,39},{"blue",34,39},{"magenta",35,39},{"cyan",36,39},{"white",37,39},
    {"bgBlack",40,49},{"bgRed",41,49},{"bgGreen",42,49},{"bgYellow",43,49},{"bgBlue",44,49},{"bgMagenta",45,49},{"bgCyan",46,49},{"bgWhite",47,49},
    {"framed",51,54},{"overlined",53,55},{"gray",90,39},{"redBright",91,39},{"greenBright",92,39},{"yellowBright",93,39},{"blueBright",94,39},{"magentaBright",95,39},{"cyanBright",96,39},{"whiteBright",97,39},
    {"bgGray",100,49},{"bgRedBright",101,49},{"bgGreenBright",102,49},{"bgYellowBright",103,49},{"bgBlueBright",104,49},{"bgMagentaBright",105,49},{"bgCyanBright",106,49},{"bgWhiteBright",107,49},
    {NULL,0,0}
};
static const CmStyle *cm_style_find(const char *s) {
    for (int i = 0; cm_styles[i].name; i++) if (!strcmp(cm_styles[i].name, s)) return &cm_styles[i];
    return NULL;
}
static Value cm_style_text(VM *vm, int argc, Value *argv) {
    if (argc < 2) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"format\" and \"text\" arguments are required");
        return v_undef();
    }
    if (argv[1].t != V_STR) {
        if (argv[1].t == V_OBJ && argv[1].u.o && argv[1].u.o->type == OBJ_ARRAY)
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"text\" argument must be of type string. Received an instance of Array");
        else
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"text\" argument must be of type string");
        return v_undef();
    }
    int use_color = 0;
    int validate = 1;
    if (argc > 2 && argv[2].t == V_OBJ && argv[2].u.o) {
        Value vs = get_property(vm, argv[2], "validateStream");
        if (!vm_stopped(vm) && vs.t != V_UNDEF && !value_to_bool(vs)) validate = 0;
    }
    if (!validate) use_color = 1;
    else {
        const char *fc = getenv("FORCE_COLOR");
        const char *nc = getenv("NO_COLOR");
        if (nc && *nc) use_color = 0;
        else if (fc && *fc && strcmp(fc, "0")) use_color = 1;
        else {
            Value proc = env_get(vm->global, "process");
            if (proc.t == V_OBJ && proc.u.o) {
                Value so = get_property(vm, proc, "stdout");
                if (!vm_stopped(vm) && so.t == V_OBJ && so.u.o) {
                    Value it = get_property(vm, so, "isTTY");
                    if (!vm_stopped(vm) && value_to_bool(it)) use_color = 1;
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                }
            }
        }
    }
    const CmStyle *list[64]; int n = 0;
    if (argv[0].t == V_STR) {
        const CmStyle *st = cm_style_find(argv[0].u.s ? argv[0].u.s : "");
        if (!st) {
            char msg[1024]; snprintf(msg, sizeof(msg), "The argument 'format' must be one of: %s. Received '%s'", "'reset', 'bold', 'dim', 'italic', 'underline', 'blink', 'inverse', 'hidden', 'strikethrough', 'doubleunderline', 'black', 'red', 'green', 'yellow', 'blue', 'magenta', 'cyan', 'white', 'bgBlack', 'bgRed', 'bgGreen', 'bgYellow', 'bgBlue', 'bgMagenta', 'bgCyan', 'bgWhite', 'framed', 'overlined', 'gray', 'redBright', 'greenBright', 'yellowBright', 'blueBright', 'magentaBright', 'cyanBright', 'whiteBright', 'bgGray', 'bgRedBright', 'bgGreenBright', 'bgYellowBright', 'bgBlueBright', 'bgMagentaBright', 'bgCyanBright', 'bgWhiteBright'", argv[0].u.s ? argv[0].u.s : "");
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
            return v_undef();
        }
        list[n++] = st;
    } else if (argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_ARRAY) {
        Obj *fa = argv[0].u.o;
        for (int i = 0; i < fa->len && n < 64; i++) {
            if (fa->items[i].t != V_STR) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The elements of \"format\" must be strings");
                return v_undef();
            }
            const CmStyle *st = cm_style_find(fa->items[i].u.s ? fa->items[i].u.s : "");
            if (!st) {
                char msg[1024]; snprintf(msg, sizeof(msg), "The argument 'format' must be one of: %s. Received '%s'", "'reset', 'bold', 'dim', 'italic', 'underline', 'blink', 'inverse', 'hidden', 'strikethrough', 'doubleunderline', 'black', 'red', 'green', 'yellow', 'blue', 'magenta', 'cyan', 'white', 'bgBlack', 'bgRed', 'bgGreen', 'bgYellow', 'bgBlue', 'bgMagenta', 'bgCyan', 'bgWhite', 'framed', 'overlined', 'gray', 'redBright', 'greenBright', 'yellowBright', 'blueBright', 'magentaBright', 'cyanBright', 'whiteBright', 'bgGray', 'bgRedBright', 'bgGreenBright', 'bgYellowBright', 'bgBlueBright', 'bgMagentaBright', 'bgCyanBright', 'bgWhiteBright'", fa->items[i].u.s ? fa->items[i].u.s : "");
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
                return v_undef();
            }
            list[n++] = st;
        }
    } else {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"format\" argument must be of type string or an instance of Array");
        return v_undef();
    }
    const char *text = argv[1].u.s ? argv[1].u.s : "";
    if (!use_color || n == 0) return v_str(text);
    Buf b; buf_init(&b);
    for (int i = 0; i < n; i++) {
        char tmp[32]; snprintf(tmp, sizeof(tmp), "\x1b[%dm", list[i]->open);
        modn_bputs(&b, tmp);
    }
    modn_bputs(&b, text);
    for (int i = n - 1; i >= 0; i--) {
        char tmp[32];
        if (list[i]->close == 0) snprintf(tmp, sizeof(tmp), "\x1b[0m");
        else snprintf(tmp, sizeof(tmp), "\x1b[%dm", list[i]->close);
        modn_bputs(&b, tmp);
    }
    return v_str(buf_take(&b));
}

/* ===================== util.parseEnv ===================== */
static Value cm_parse_env(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"content\" argument must be of type string");
        return v_undef();
    }
    const char *s = argv[0].u.s ? argv[0].u.s : "";
    if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
    Obj *out = obj_new(OBJ_OBJECT);
    size_t i = 0, n = strlen(s);
    while (i < n) {
        /* skip horizontal whitespace */
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) i++;
        if (i >= n) break;
        if (s[i] == '\n') { i++; continue; }
        if (s[i] == '#') { while (i < n && s[i] != '\n') i++; continue; }
        const char *line0 = s + i;
        size_t lstart = i;
        /* optional export */
        if (!strncmp(s + i, "export", 6) && (s[i + 6] == ' ' || s[i + 6] == '\t')) {
            i += 6;
            while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
        }
        size_t kstart = i;
        while (i < n && s[i] != '=' && s[i] != '\n') i++;
        if (i >= n || s[i] != '=') {
            while (i < n && s[i] != '\n') i++;
            continue;
        }
        size_t kend = i;
        while (kend > kstart && (s[kend - 1] == ' ' || s[kend - 1] == '\t')) kend--;
        i++; /* '=' */
        while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
        Buf vb; buf_init(&vb);
        if (i < n && (s[i] == '"' || s[i] == '\'' || s[i] == '`')) {
            char q = s[i++];
            while (i < n) {
                char c = s[i++];
                if (q == '"' && c == '\\' && i < n) {
                    char e = s[i++];
                    switch (e) {
                        case 'n': buf_putc(&vb, '\n'); break;
                        case 'r': buf_putc(&vb, '\r'); break;
                        case 't': buf_putc(&vb, '\t'); break;
                        case 'b': buf_putc(&vb, '\b'); break;
                        case 'f': buf_putc(&vb, '\f'); break;
                        case 'v': buf_putc(&vb, '\v'); break;
                        case '\\': buf_putc(&vb, '\\'); break;
                        case '"': buf_putc(&vb, '"'); break;
                        case '\'': buf_putc(&vb, '\''); break;
                        default: buf_putc(&vb, '\\'); buf_putc(&vb, e); break;
                    }
                    continue;
                }
                if (c == q) break;
                buf_putc(&vb, c);
            }
            while (i < n && s[i] != '\n') i++;
        } else {
            size_t vstart = i;
            while (i < n && s[i] != '\n') i++;
            size_t vend = i;
            while (vend > vstart && (s[vend - 1] == ' ' || s[vend - 1] == '\t' || s[vend - 1] == '\r')) vend--;
            /* strip inline comment preceded by whitespace */
            size_t cut = vend;
            for (size_t k = vstart; k < vend; k++) {
                if (s[k] == '#') { cut = k; break; }
            }
            while (cut > vstart && (s[cut - 1] == ' ' || s[cut - 1] == '\t')) cut--;
            for (size_t k = vstart; k < cut; k++) buf_putc(&vb, s[k]);
        }
        char *key = (char *)xmalloc(kend - kstart + 1);
        size_t kl = kend - kstart;
        memcpy(key, s + kstart, kl); key[kl] = 0;
        char *val = buf_take(&vb);
        if (kl > 0) obj_set(out, key, v_str(val ? val : ""));
        free(val); free(key);
        if (i < n && s[i] == '\n') i++;
        (void)line0; (void)lstart;
    }
    return v_obj(out);
}


/* ===================== util extras ===================== */
static Value cm_util_types_extra(VM *vm, const char *name, int argc, Value *argv) {
    Value a = argc > 0 ? argv[0] : v_undef();
    Obj *o = (a.t == V_OBJ) ? a.u.o : NULL;
    if (!strcmp(name, "isAnyArrayBuffer")) return v_bool(o && o->is_arraybuffer);
    if (!strcmp(name, "isCryptoKey")) return v_bool(o && o->is_cryptokey);
    if (!strcmp(name, "isModuleNamespaceObject")) return v_bool(o && o->is_module_namespace);
    if (!strcmp(name, "isKeyObject")) {
        if (!o) return v_bool(0);
        Value kk = get_property(vm, v_obj(o), "\001_ko_kind");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_bool(0); }
        return v_bool(kk.t == V_STR && kk.u.s && (!strcmp(kk.u.s, "secret") || !strcmp(kk.u.s, "private") || !strcmp(kk.u.s, "public")));
    }
    if (!strcmp(name, "isExternal")) return v_bool(0);
    if (!strcmp(name, "isAsyncFunction")) {
        if (!o || o->type != OBJ_FUNC || !o->fn_node) return v_bool(0);
        return v_bool((o->fn_node->flags & 8) != 0);
    }
    if (!strcmp(name, "isGeneratorFunction")) {
        if (!o || o->type != OBJ_FUNC || !o->fn_node) return v_bool(0);
        return v_bool((o->fn_node->flags & 16) != 0);
    }
    if (!strcmp(name, "isGeneratorObject")) {
        if (!o) return v_bool(0);
        return v_bool(o->gen_state != NULL);
    }
    if (!strcmp(name, "isMapIterator")) return v_bool(o && o->type == OBJ_OBJECT && o->iterator_kind == 1 && vm->map_iter_proto && o->proto == vm->map_iter_proto);
    if (!strcmp(name, "isSetIterator")) return v_bool(o && o->type == OBJ_OBJECT && o->iterator_kind == 2 && vm->set_iter_proto && o->proto == vm->set_iter_proto);
    return v_bool(0);
}
static Value cm_util_is_alias(const char *name, int argc, Value *argv) {
    Value a = argc > 0 ? argv[0] : v_undef();
    if (!strcmp(name, "isArray")) return v_bool(a.t == V_OBJ && a.u.o && a.u.o->type == OBJ_ARRAY && a.u.o->ta_kind == 0);
    if (!strcmp(name, "isBoolean")) return v_bool(a.t == V_BOOL);
    if (!strcmp(name, "isNull")) return v_bool(a.t == V_NULL);
    if (!strcmp(name, "isNullOrUndefined")) return v_bool(a.t == V_NULL || a.t == V_UNDEF);
    if (!strcmp(name, "isNumber")) return v_bool(a.t == V_NUM);
    if (!strcmp(name, "isString")) return v_bool(a.t == V_STR);
    if (!strcmp(name, "isSymbol")) return v_bool(a.t == V_OBJ && a.u.o && a.u.o->type == OBJ_SYMBOL);
    if (!strcmp(name, "isUndefined")) return v_bool(a.t == V_UNDEF);
    if (!strcmp(name, "isFunction")) return v_bool(value_is_callable_value(a));
    if (!strcmp(name, "isObject")) return v_bool(a.t == V_OBJ && !value_is_callable_value(a));
    if (!strcmp(name, "isPrimitive")) return v_bool(!(a.t == V_OBJ || value_is_callable_value(a)));
    if (!strcmp(name, "isDate")) return v_bool(a.t == V_OBJ && a.u.o && a.u.o->type == OBJ_DATE);
    if (!strcmp(name, "isRegExp")) return v_bool(a.t == V_OBJ && a.u.o && a.u.o->type == OBJ_REGEXP);
    if (!strcmp(name, "isError")) return v_bool(a.t == V_OBJ && a.u.o && a.u.o->type == OBJ_ERROR);
    if (!strcmp(name, "isBuffer")) return v_bool(a.t == V_OBJ && a.u.o && a.u.o->ta_kind > 0 && modb_is_buf_value(a));
    return v_bool(0);
}
static int cm_node_debug_enabled(const char *section) {
    const char *env = getenv("NODE_DEBUG");
    if (!env || !*env || !section || !*section) return 0;
    size_t sl = strlen(section);
    const char *p = env;
    while (*p) {
        const char *q = strchr(p, ',');
        size_t len = q ? (size_t)(q - p) : strlen(p);
        while (len && (*p == ' ' || *p == '\t')) { p++; len--; }
        while (len && (p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
        if (len == sl && !strncasecmp(p, section, sl)) return 1;
        if (!q) break;
        p = q + 1;
    }
    return 0;
}
static Value cm_util_format_with_options(VM *vm, int argc, Value *argv) {
    if (argc < 1) return v_str("");
    if (argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_OBJECT) {
        return modn_util_format(vm, argc - 1, argv + 1);
    }
    return modn_util_format(vm, argc, argv);
}

/* ===================== dispatch ===================== */

static Value modcm_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name; (void)fn;
    if (mode >= 13000 && mode < 13001) return cm_pbkdf2_impl(vm, argc, argv, 1);
    if (mode >= 13001 && mode < 13002) return cm_pbkdf2_impl(vm, argc, argv, 0);
    if (mode >= 13002 && mode < 13003) return cm_hkdf_impl(vm, argc, argv, 1);
    if (mode >= 13003 && mode < 13004) return cm_hkdf_impl(vm, argc, argv, 0);
    if (mode >= 13004 && mode < 13005) return cm_scrypt_impl(vm, argc, argv, 1);
    if (mode >= 13005 && mode < 13006) return cm_scrypt_impl(vm, argc, argv, 0);
    if (mode >= 13100 && mode < 13101) return cm_parse_args(vm, argc, argv);
    if (mode >= 13101 && mode < 13102) return cm_style_text(vm, argc, argv);
    if (mode >= 13102 && mode < 13103) return cm_parse_env(vm, argc, argv);
    if (mode >= 13110 && mode < 13111) return cm_util_format_with_options(vm, argc, argv);
    if (mode >= 13111 && mode < 13112) {
        char *sec = modn_arg(vm, argc, argv, 0);
        Value fn = modx_fn(vm, "debuglog", 13112, v_str(sec ? sec : ""));
        if (fn.t == V_OBJ && fn.u.o) obj_set(fn.u.o, "enabled", v_bool(cm_node_debug_enabled(sec ? sec : "")));
        free(sec);
        return fn;
    }
    if (mode >= 13112 && mode < 13113) {
        Value dv = modx_fn_data(vm, fn);
        const char *sec = (dv.t == V_STR && dv.u.s) ? dv.u.s : "";
        if (!cm_node_debug_enabled(sec)) return v_undef();
        Value msgv = modn_util_format(vm, argc, argv);
        const char *msg = msgv.t == V_STR && msgv.u.s ? msgv.u.s : "";
        char up[96]; size_t ul = strlen(sec); if (ul > sizeof(up) - 1) ul = sizeof(up) - 1;
        for (size_t k = 0; k < ul; k++) up[k] = (char)toupper((unsigned char)sec[k]);
        up[ul] = 0;
        char hdr[128]; snprintf(hdr, sizeof(hdr), "%s %ld: ", up, (long)getpid());
        int fd = 2;
        ssize_t wr = write(fd, hdr, strlen(hdr)); (void)wr;
        wr = write(fd, msg, strlen(msg)); (void)wr;
        wr = write(fd, "\n", 1); (void)wr;
        return v_undef();
    }
    if (mode >= 13120 && mode < 13121) return cm_util_is_alias(name, argc, argv);
    if (mode >= 13130 && mode < 13131) return cm_util_types_extra(vm, name, argc, argv);
    return v_undef();
}
