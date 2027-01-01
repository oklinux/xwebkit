/* c-JSC Node compatibility: crypto asymmetric KeyObject, PEM/DER/JWK,
 * generateKeyPair, Sign/Verify and RSA public/private encrypt/decrypt.
 * Pure C99, reuses WebCrypto RSA/EC/Ed25519/X25519 primitives in this TU. */

/* w260 key extension helpers (implemented in node_crypto_keyext.inc.c) */
static Value ncok_export_jwk_value(VM *vm, Obj *key, int kind);
static int ncok_export_encrypted_pem_value(VM *vm, Obj *key, const char *type, const char *kind,
                                           const char *cipher, Value passv,
                                           const unsigned char *der, size_t dn, Value *out);
static int ncok_decrypt_encrypted_pem(VM *vm, const unsigned char *raw, size_t n, Value passv,
                                      unsigned char **der, size_t *dn, char **label, int *is_enc);
static int ncok_is_pbes2_der(const unsigned char *der, size_t dn);
static int ncok_pbes2_decrypt_der(VM *vm, const unsigned char *der, size_t dn, Value passv,
                                  unsigned char **plain, size_t *plen);
static Value ncok_to_crypto_key(VM *vm, Value thisv, int argc, Value *argv);
static Obj *ncok_new_rsa_pss(VM *vm, int is_priv, const RBig *N, const RBig *E, const RBig *D,
                             const RBig *P, const RBig *Q, const RBig *DP, const RBig *DQ, const RBig *QI,
                             int hw, int mgf_hw, int salt);
static void ncok_apply_pss_params(VM *vm, Obj *key, const unsigned char *params, size_t plen, int has_params);
static Obj *ncok_rsa_pss_public_from_priv(VM *vm, Obj *priv);
static int ncok_build_rsa_pss_algid(Obj *key, DerBuf *out);
static int ncok_pss_sign_with_key(VM *vm, Obj *key, int hw, const unsigned char *data, size_t dn,
                                  int saltlen, int has_salt, int pss_key, unsigned char **sig, size_t *sn);
static int ncok_pss_verify_with_key(VM *vm, Obj *key, int hw, const unsigned char *data, size_t dn,
                                    const unsigned char *sig, size_t sn, int pss_key);
static const char *ncok_hash_name_lower(int hw);

static void ncok_hide(Obj *o, const char *k, Value v) {
    obj_set(o, k, v);
    Prop *p = obj_find_prop(o, k);
    if (p) p->enumerable = 0;
}
static void ncok_store_bytes_prop(Obj *o, const char *k, const unsigned char *p, size_t n) {
    char *s = rsa_b64url_enc(p, n);
    ncok_hide(o, k, v_str(s));
    free(s);
}
static void ncok_store_big_prop(Obj *o, const char *k, const RBig *x) {
    size_t n = 0; unsigned char *b = rb_to_be_alloc(x, &n);
    ncok_store_bytes_prop(o, k, b, n);
    free(b);
}
static int ncok_get_bytes_prop(Obj *o, const char *k, unsigned char **out, size_t *outn) {
    *out = NULL; *outn = 0;
    Value v = obj_get(o, k);
    if (v.t != V_STR || !v.u.s) return 0;
    unsigned char *b = rsa_b64url_dec(v.u.s, outn);
    if (!b) return 0;
    *out = b; return 1;
}
static int ncok_get_fixed(Obj *o, const char *k, unsigned char *dst, size_t bytes) {
    unsigned char *b = NULL; size_t n = 0;
    if (!ncok_get_bytes_prop(o, k, &b, &n) || n > bytes) { free(b); return 0; }
    memset(dst, 0, bytes);
    memcpy(dst + (bytes - n), b, n);
    free(b); return 1;
}
static int ncok_kind(VM *vm, Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Value k = get_property(vm, v, "\001_ko_kind");
    if (k.t != V_STR || !k.u.s) return 0;
    if (!strcmp(k.u.s, "private")) return 2;
    if (!strcmp(k.u.s, "public")) return 1;
    if (!strcmp(k.u.s, "secret")) return 3;
    return 0;
}
static const char *ncok_ctype(VM *vm, Obj *o) {
    Value v = get_property(vm, v_obj(o), "asymmetricKeyType");
    return (v.t == V_STR && v.u.s) ? v.u.s : "";
}
static Obj *ncok_new_obj(VM *vm, int is_priv, const char *asym) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = ncko_proto(vm);
    ncok_hide(o, "\001_ko_kind", v_str(is_priv ? "private" : "public"));
    ncok_hide(o, "type", v_str(is_priv ? "private" : "public"));
    ncok_hide(o, "asymmetricKeyType", v_str(asym));
    return o;
}
static Obj *ncok_new_rsa(VM *vm, int is_priv, const RBig *N, const RBig *E, const RBig *D,
                         const RBig *P, const RBig *Q, const RBig *DP, const RBig *DQ, const RBig *QI) {
    Obj *o = ncok_new_obj(vm, is_priv, "rsa");
    ncok_store_big_prop(o, "__rsa_n", N);
    ncok_store_big_prop(o, "__rsa_e", E);
    if (is_priv) {
        ncok_store_big_prop(o, "__rsa_d", D);
        ncok_store_big_prop(o, "__rsa_p", P);
        ncok_store_big_prop(o, "__rsa_q", Q);
        ncok_store_big_prop(o, "__rsa_dp", DP);
        ncok_store_big_prop(o, "__rsa_dq", DQ);
        ncok_store_big_prop(o, "__rsa_qi", QI);
    }
    Obj *det = obj_new(OBJ_OBJECT);
    obj_set(det, "modulusLength", v_num((double)rb_bitlen(N)));
    obj_set(det, "publicExponent", ncea_rb_to_bigint(vm, E));
    ncok_hide(o, "asymmetricKeyDetails", v_obj(det));
    ncok_hide(o, "\001_ko_bits", v_num((double)rb_bitlen(N)));
    return o;
}
static Obj *ncok_new_ed(VM *vm, int is_priv, const unsigned char seed[32], const unsigned char pub[32]) {
    Obj *o = ncok_new_obj(vm, is_priv, "ed25519");
    ncok_store_bytes_prop(o, "__ed_x", pub, 32);
    if (is_priv && seed) ncok_store_bytes_prop(o, "__ed_d", seed, 32);
    ncok_hide(o, "asymmetricKeyDetails", v_obj(obj_new(OBJ_OBJECT)));
    return o;
}
static Obj *ncok_new_x(VM *vm, int is_priv, const unsigned char seed[32], const unsigned char pub[32]) {
    Obj *o = ncok_new_obj(vm, is_priv, "x25519");
    ncok_store_bytes_prop(o, "__x", pub, 32);
    if (is_priv && seed) ncok_store_bytes_prop(o, "__d", seed, 32);
    ncok_hide(o, "asymmetricKeyDetails", v_obj(obj_new(OBJ_OBJECT)));
    return o;
}
static Obj *ncok_new_ec(VM *vm, int is_priv, int cid, const unsigned char *d, const unsigned char *x, const unsigned char *y) {
    Obj *o = ncok_new_obj(vm, is_priv, "ec");
    const char *nm = ec_specs[cid].name;
    const char *nname = cid == 0 ? "prime256v1" : (cid == 1 ? "secp384r1" : (cid == 2 ? "secp521r1" : nm));
    int bytes = ec_specs[cid].bytes;
    ncok_hide(o, "__ec_curve", v_str(nm));
    ncok_hide(o, "__ec_kind", v_num(1));
    ncok_store_bytes_prop(o, "__ec_x", x, (size_t)bytes);
    ncok_store_bytes_prop(o, "__ec_y", y, (size_t)bytes);
    if (is_priv && d) ncok_store_bytes_prop(o, "__ec_d", d, (size_t)bytes);
    Obj *det = obj_new(OBJ_OBJECT);
    obj_set(det, "namedCurve", v_str(nname));
    ncok_hide(o, "asymmetricKeyDetails", v_obj(det));
    return o;
}
static Value ncok_public_from_priv(VM *vm, Obj *priv) {
    if (!strcmp(ncok_ctype(vm, priv), "rsa-pss")) {
        Obj *pub = ncok_rsa_pss_public_from_priv(vm, priv);
        return pub ? v_obj(pub) : v_undef();
    }
    if (!strcmp(ncok_ctype(vm, priv), "rsa")) {
        RBig N, E;
        if (!rsa_big_prop(priv, "__rsa_n", &N, NULL) || !rsa_big_prop(priv, "__rsa_e", &E, NULL)) return v_undef();
        return v_obj(ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL));
    }
    if (!strcmp(ncok_ctype(vm, priv), "ed25519")) {
        unsigned char pub[32];
        if (!ncok_get_fixed(priv, "__ed_x", pub, 32)) return v_undef();
        return v_obj(ncok_new_ed(vm, 0, NULL, pub));
    }
    if (!strcmp(ncok_ctype(vm, priv), "x25519")) {
        unsigned char pub[32];
        if (!ncok_get_fixed(priv, "__x", pub, 32)) return v_undef();
        return v_obj(ncok_new_x(vm, 0, NULL, pub));
    }
    if (!strcmp(ncok_ctype(vm, priv), "ec")) {
        Value cv = obj_get(priv, "__ec_curve");
        int cid = (cv.t == V_STR && cv.u.s) ? ec_curve_id(cv.u.s) : -1;
        if (cid < 0) return v_undef();
        int bytes = ec_specs[cid].bytes;
        unsigned char x[128], y[128];
        if (!ncok_get_fixed(priv, "__ec_x", x, (size_t)bytes) || !ncok_get_fixed(priv, "__ec_y", y, (size_t)bytes)) return v_undef();
        return v_obj(ncok_new_ec(vm, 0, cid, NULL, x, y));
    }
    return v_undef();
}
static Value ncok_as_public(VM *vm, Value kv) {
    if (ncko_is_keyobject(vm, kv)) {
        int k = ncok_kind(vm, kv);
        if (k == 1) return kv;
        if (k == 2) return ncok_public_from_priv(vm, kv.u.o);
        return v_undef();
    }
    return v_undef();
}

/* ---------- PEM / DER codec ---------- */
static int ncok_is_pem(const unsigned char *b, size_t n) {
    if (!b || n < 20) return 0;
    char *s = (char *)malloc(n + 1);
    if (!s) return 0;
    memcpy(s, b, n); s[n] = 0;
    int ok = strstr(s, "-----BEGIN ") != NULL;
    free(s); return ok;
}
static int ncok_pem_decode(VM *vm, const unsigned char *raw, size_t n, char **label, unsigned char **der, size_t *dn) {
    (void)vm; *label = NULL; *der = NULL; *dn = 0;
    char *s = (char *)malloc(n + 1);
    if (!s) return 0;
    memcpy(s, raw, n); s[n] = 0;
    char *beg = strstr(s, "-----BEGIN ");
    if (!beg) { free(s); return 0; }
    beg += 11;
    char *le = strstr(beg, "-----");
    if (!le) { free(s); return 0; }
    size_t ll = (size_t)(le - beg);
    if (ll == 0 || ll > 80) { free(s); return 0; }
    char *lab = (char *)malloc(ll + 1);
    memcpy(lab, beg, ll); lab[ll] = 0;
    char endmark[128];
    snprintf(endmark, sizeof(endmark), "-----END %s-----", lab);
    char *body = le + 5;
    char *en = strstr(body, endmark);
    if (!en) { free(lab); free(s); return 0; }
    size_t bl = (size_t)(en - body);
    char *clean = (char *)malloc(bl + 1);
    size_t ci = 0;
    for (size_t i = 0; i < bl; i++) {
        unsigned char c = (unsigned char)body[i];
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t' || c == '\\') continue;
        clean[ci++] = (char)c;
    }
    clean[ci] = 0;
    size_t rn = 0; unsigned char *rb = rsa_b64url_dec(clean, &rn);
    free(clean); free(s);
    if (!rb || rn == 0) { free(rb); free(lab); return 0; }
    *label = lab; *der = rb; *dn = rn;
    return 1;
}
static Value ncok_pem_encode(VM *vm, const char *label, const unsigned char *der, size_t n) {
    (void)vm;
    Buf b; buf_init(&b);
    modb_b64_encode(der, (int)n, 0, 1, &b);
    char *s = buf_take(&b);
    size_t sl = s ? strlen(s) : 0;
    size_t cap = sl + sl / 64 + 128;
    char *out = (char *)malloc(cap);
    size_t pos = 0;
    pos += (size_t)snprintf(out + pos, cap - pos, "-----BEGIN %s-----\n", label);
    for (size_t i = 0; i < sl; i += 64) {
        size_t take = sl - i < 64 ? sl - i : 64;
        memcpy(out + pos, s + i, take); pos += take;
        out[pos++] = '\n';
    }
    pos += (size_t)snprintf(out + pos, cap - pos, "-----END %s-----\n", label);
    out[pos] = 0;
    free(s);
    Value res = v_str(out);
    free(out);
    return res;
}
static int ncok_oid_eq(const unsigned char *v, size_t l, const unsigned char *oid_tlv, size_t tlvlen) {
    return tlvlen >= 2 && l == tlvlen - 2 && memcmp(v, oid_tlv + 2, l) == 0;
}
static const unsigned char ncok_oid_rsa_enc[] = {0x06,0x09,0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x01};
static const unsigned char ncok_oid_rsapss[] = {0x06,0x09,0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0a};
static const unsigned char ncok_oid_ecpub[] = {0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01};
static const unsigned char ncok_oid_p256[] = {0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07};
static const unsigned char ncok_oid_p384[] = {0x06,0x05,0x2b,0x81,0x04,0x00,0x22};
static const unsigned char ncok_oid_p521[] = {0x06,0x05,0x2b,0x81,0x04,0x00,0x23};
static const unsigned char ncok_oid_ed25519[] = {0x06,0x03,0x2b,0x65,0x70};
static const unsigned char ncok_oid_x25519[] = {0x06,0x03,0x2b,0x65,0x6e};
static const unsigned char *ncok_curve_oid_tlv(int cid) {
    return cid == 0 ? ncok_oid_p256 : cid == 1 ? ncok_oid_p384 : ncok_oid_p521;
}
static int ncok_oid_to_cid(const unsigned char *v, size_t l) {
    if (ncok_oid_eq(v, l, ncok_oid_p256, sizeof(ncok_oid_p256))) return 0;
    if (ncok_oid_eq(v, l, ncok_oid_p384, sizeof(ncok_oid_p384))) return 1;
    if (ncok_oid_eq(v, l, ncok_oid_p521, sizeof(ncok_oid_p521))) return 2;
    return -1;
}
/* Parse RFC5915 ECPrivateKey body (without outer SEQUENCE). */
static int ncok_sec1_body(const unsigned char *v, size_t l, int cid_hint, unsigned char *dbuf, int *cid_out,
                          unsigned char *x, unsigned char *y) {
    const unsigned char *p = v, *end = v + l; int tag; const unsigned char *e; size_t el;
    RBig ver;
    if (!der_parse_int(&p, end, &ver)) return 0;
    if (!der_next(&p, end, &tag, &e, &el) || tag != 0x04 || el == 0 || el > 66) return 0;
    const unsigned char *dptr = e; size_t dlen = el;
    int cid = cid_hint;
    const unsigned char *pubv = NULL; size_t publ = 0;
    while (p < end) {
        if (!der_next(&p, end, &tag, &e, &el)) break;
        if (tag == 0xa0) {
            const unsigned char *q = e, *qend = e + el; int t2; const unsigned char *o; size_t ol;
            if (der_next(&q, qend, &t2, &o, &ol) && t2 == 0x06) {
                int cc = ncok_oid_to_cid(o, ol);
                if (cc >= 0) { if (cid >= 0 && cid != cc) return 0; cid = cc; }
            }
        } else if (tag == 0xa1) {
            const unsigned char *q = e, *qend = e + el; int t2; const unsigned char *o; size_t ol;
            if (der_next(&q, qend, &t2, &o, &ol) && t2 == 0x03 && ol >= 2 && o[0] == 0) { pubv = o + 1; publ = ol - 1; }
        }
    }
    if (cid < 0 || cid > 2) return 0;
    EcCtx c; ec_ctx_init(&c, cid);
    if ((int)dlen > c.bytes) return 0;
    memset(dbuf, 0, (size_t)c.bytes);
    memcpy(dbuf + (c.bytes - (int)dlen), dptr, dlen);
    RBig d; rb_from_bytes(&d, dbuf, (size_t)c.bytes);
    if (d.n == 0 || rb_cmp(&d, &c.n) >= 0) return 0;
    if (pubv) {
        if (publ != (size_t)(1 + 2 * c.bytes) || pubv[0] != 0x04) return 0;
        RBig xm, ym;
        if (!ec_parse_point_m(&c, pubv, publ, &xm, &ym)) return 0;
        RBig xx, yy; ec_from_mont(&c, &xm, &xx); ec_from_mont(&c, &ym, &yy);
        rb_to_bytes(&xx, x, (size_t)c.bytes); rb_to_bytes(&yy, y, (size_t)c.bytes);
    } else {
        EcPoint G, Q; RBig xx, yy; ec_gpoint(&c, &G); ec_pmul(&c, &G, &d, &Q);
        if (!ec_point_affine(&c, &Q, &xx, &yy)) return 0;
        rb_to_bytes(&xx, x, (size_t)c.bytes); rb_to_bytes(&yy, y, (size_t)c.bytes);
    }
    *cid_out = cid;
    return 1;
}
static Obj *ncok_parse_pkcs1_priv(VM *vm, const unsigned char *v, size_t l) {
    const unsigned char *p = v, *end = v + l; RBig ver, N, E, D, P, Q, DP, DQ, QI;
    if (!der_parse_int(&p, end, &ver) || ver.n > 1) return NULL;
    if (!der_parse_int(&p, end, &N) || !der_parse_int(&p, end, &E) || !der_parse_int(&p, end, &D)
        || !der_parse_int(&p, end, &P) || !der_parse_int(&p, end, &Q) || !der_parse_int(&p, end, &DP)
        || !der_parse_int(&p, end, &DQ) || !der_parse_int(&p, end, &QI)) return NULL;
    if (N.n == 0 || E.n == 0) return NULL;
    return ncok_new_rsa(vm, 1, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
}
static Obj *ncok_parse_ec_priv_sec1(VM *vm, const unsigned char *v, size_t l, int cid_hint) {
    unsigned char d[128], x[128], y[128]; int cid = cid_hint;
    if (!ncok_sec1_body(v, l, cid_hint, d, &cid, x, y)) return NULL;
    return ncok_new_ec(vm, 1, cid, d, x, y);
}
static Obj *ncok_parse_pkcs8(VM *vm, const unsigned char *v, size_t l) {
    const unsigned char *p = v, *end = v + l; int tag; const unsigned char *e; size_t el;
    RBig ver;
    if (!der_parse_int(&p, end, &ver) || ver.n > 1) return NULL;
    if (!der_next(&p, end, &tag, &e, &el) || tag != 0x30) return NULL;
    const unsigned char *ap = e, *aend = e + el; int atag; const unsigned char *o, *params = NULL; size_t ol, paraml = 0;
    if (!der_next(&ap, aend, &atag, &o, &ol) || atag != 0x06) return NULL;
    if (ap < aend) { if (!der_next(&ap, aend, &atag, &params, &paraml)) return NULL; }
    const unsigned char *keyv; size_t keyl;
    if (!der_next(&p, end, &tag, &keyv, &keyl) || tag != 0x04) return NULL;
    if (ncok_oid_eq(o, ol, ncok_oid_rsa_enc, sizeof(ncok_oid_rsa_enc))
        || ncok_oid_eq(o, ol, ncok_oid_rsapss, sizeof(ncok_oid_rsapss))) {
        int is_pss = ncok_oid_eq(o, ol, ncok_oid_rsapss, sizeof(ncok_oid_rsapss));
        const unsigned char *q = keyv, *qend = keyv + keyl; int t; const unsigned char *s; size_t sl;
        if (!der_next(&q, qend, &t, &s, &sl) || t != 0x30) return NULL;
        Obj *k = ncok_parse_pkcs1_priv(vm, s, sl);
        if (k && is_pss) ncok_apply_pss_params(vm, k, params, paraml, params != NULL);
        return k;
    }
    if (ncok_oid_eq(o, ol, ncok_oid_ecpub, sizeof(ncok_oid_ecpub))) {
        int cid = -1;
        if (params && paraml >= 2) cid = ncok_oid_to_cid(params, paraml);
        const unsigned char *q = keyv, *qend = keyv + keyl; int t; const unsigned char *s; size_t sl;
        if (!der_next(&q, qend, &t, &s, &sl) || t != 0x30) return NULL;
        return ncok_parse_ec_priv_sec1(vm, s, sl, cid);
    }
    if (ncok_oid_eq(o, ol, ncok_oid_ed25519, sizeof(ncok_oid_ed25519))) {
        const unsigned char *seed = keyv; size_t sn = keyl;
        if (sn == 34 && keyv[0] == 0x04) { seed = keyv + 2; sn = 32; }
        if (sn != 32) return NULL;
        EdCtx c; ed_ctx_init(&c); RBig a; unsigned char prefix[32], pub[32];
        ed_expand_seed(&c, seed, &a, prefix, pub);
        return ncok_new_ed(vm, 1, seed, pub);
    }
    if (ncok_oid_eq(o, ol, ncok_oid_x25519, sizeof(ncok_oid_x25519))) {
        const unsigned char *seed = keyv; size_t sn = keyl;
        if (sn == 34 && keyv[0] == 0x04) { seed = keyv + 2; sn = 32; }
        if (sn != 32) return NULL;
        XCtx c; xw_ctx_init(&c); unsigned char pub[32]; xw_public_from_priv(&c, seed, pub);
        return ncok_new_x(vm, 1, seed, pub);
    }
    return NULL;
}
static Obj *ncok_parse_priv_der(VM *vm, const unsigned char *der, size_t n) {
    const unsigned char *pp = der, *end = der + n; int tag; const unsigned char *v; size_t l;
    if (!der_next(&pp, end, &tag, &v, &l) || tag != 0x30) return NULL;
    const unsigned char *p = v, *e = v + l; RBig ver;
    if (!der_parse_int(&p, e, &ver)) return NULL;
    int t2; const unsigned char *v2; size_t l2;
    if (!der_next(&p, e, &t2, &v2, &l2)) return NULL;
    if (t2 == 0x02) {
        /* PKCS#1 RSAPrivateKey: version,N,E,D,...; rewind second int N */
        const unsigned char *q = v, *qend = e; RBig v0, N, E, D, P, Q, DP, DQ, QI;
        if (!der_parse_int(&q, qend, &v0) || !der_parse_int(&q, qend, &N) || !der_parse_int(&q, qend, &E)
            || !der_parse_int(&q, qend, &D) || !der_parse_int(&q, qend, &P) || !der_parse_int(&q, qend, &Q)
            || !der_parse_int(&q, qend, &DP) || !der_parse_int(&q, qend, &DQ) || !der_parse_int(&q, qend, &QI)) return NULL;
        return ncok_new_rsa(vm, 1, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
    }
    if (t2 == 0x30) return ncok_parse_pkcs8(vm, v, l);
    if (t2 == 0x04) return ncok_parse_ec_priv_sec1(vm, v, l, -1);
    return NULL;
}
static Obj *ncok_parse_pub_der(VM *vm, const unsigned char *der, size_t n) {
    const unsigned char *pp = der, *end = der + n; int tag; const unsigned char *v; size_t l;
    if (!der_next(&pp, end, &tag, &v, &l) || tag != 0x30) return NULL;
    const unsigned char *p = v, *e = v + l; int t1; const unsigned char *v1; size_t l1;
    if (!der_next(&p, e, &t1, &v1, &l1)) return NULL;
    if (t1 == 0x02) {
        /* PKCS#1 RSAPublicKey: seq { INTEGER N, INTEGER E } */
        const unsigned char *q = v, *qend = e; RBig N, E;
        if (!der_parse_int(&q, qend, &N) || !der_parse_int(&q, qend, &E) || N.n == 0 || E.n == 0) return NULL;
        return ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL);
    }
    if (t1 != 0x30) return NULL;
    const unsigned char *ap = v1, *aend = v1 + l1; int at; const unsigned char *o, *params = NULL; size_t ol, paraml = 0;
    if (!der_next(&ap, aend, &at, &o, &ol) || at != 0x06) return NULL;
    if (ap < aend) { if (!der_next(&ap, aend, &at, &params, &paraml)) return NULL; }
    int t2; const unsigned char *v2; size_t l2;
    if (!der_next(&p, e, &t2, &v2, &l2) || t2 != 0x03 || l2 < 2 || v2[0] != 0) return NULL;
    const unsigned char *kb = v2 + 1; size_t kn = l2 - 1;
    if (ncok_oid_eq(o, ol, ncok_oid_rsa_enc, sizeof(ncok_oid_rsa_enc))
        || ncok_oid_eq(o, ol, ncok_oid_rsapss, sizeof(ncok_oid_rsapss))) {
        int is_pss = ncok_oid_eq(o, ol, ncok_oid_rsapss, sizeof(ncok_oid_rsapss));
        const unsigned char *q = kb, *qend = kb + kn; int t; const unsigned char *s; size_t sl;
        if (!der_next(&q, qend, &t, &s, &sl) || t != 0x30) return NULL;
        const unsigned char *q2 = s, *q2end = s + sl; RBig N, E;
        if (!der_parse_int(&q2, q2end, &N) || !der_parse_int(&q2, q2end, &E) || N.n == 0 || E.n == 0) return NULL;
        Obj *k = ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL);
        if (k && is_pss) ncok_apply_pss_params(vm, k, params, paraml, params != NULL);
        return k;
    }
    if (ncok_oid_eq(o, ol, ncok_oid_ecpub, sizeof(ncok_oid_ecpub))) {
        int cid = -1;
        if (params && paraml >= 2) cid = ncok_oid_to_cid(params, paraml);
        if (cid < 0) return NULL;
        EcCtx c; ec_ctx_init(&c, cid);
        if (kn != (size_t)(1 + 2 * c.bytes) || kb[0] != 0x04) return NULL;
        RBig xm, ym; if (!ec_parse_point_m(&c, kb, kn, &xm, &ym)) return NULL;
        RBig xx, yy; ec_from_mont(&c, &xm, &xx); ec_from_mont(&c, &ym, &yy);
        unsigned char x[128], y[128]; rb_to_bytes(&xx, x, (size_t)c.bytes); rb_to_bytes(&yy, y, (size_t)c.bytes);
        return ncok_new_ec(vm, 0, cid, NULL, x, y);
    }
    if (ncok_oid_eq(o, ol, ncok_oid_ed25519, sizeof(ncok_oid_ed25519))) {
        if (kn != 32) return NULL;
        return ncok_new_ed(vm, 0, NULL, kb);
    }
    if (ncok_oid_eq(o, ol, ncok_oid_x25519, sizeof(ncok_oid_x25519))) {
        if (kn != 32) return NULL;
        return ncok_new_x(vm, 0, NULL, kb);
    }
    return NULL;
}
static Obj *ncok_import_jwk(VM *vm, Obj *jwk, int want_priv) {
    Value ktyv = get_property(vm, v_obj(jwk), "kty");
    char *kty = (ktyv.t == V_STR) ? value_to_cstring(vm, ktyv) : NULL;
    if (!kty) return NULL;
    Obj *res = NULL;
    if (!strcmp(kty, "RSA")) {
        char *ns = rsa_prop_str(vm, jwk, "n"), *es = rsa_prop_str(vm, jwk, "e");
        if (!ns || !es) { free(kty); free(ns); free(es); return NULL; }
        size_t nn = 0, en = 0; unsigned char *nb = rsa_b64url_dec(ns, &nn), *eb = rsa_b64url_dec(es, &en);
        RBig N, E; rb_from_bytes(&N, nb ? nb : (unsigned char *)"", nn); rb_from_bytes(&E, eb ? eb : (unsigned char *)"", en);
        free(nb); free(eb); free(ns); free(es);
        if (N.n == 0 || E.n == 0) { free(kty); return NULL; }
        char *ds = rsa_prop_str(vm, jwk, "d");
        if (ds && *ds) {
            char *ps = rsa_prop_str(vm, jwk, "p"), *qs = rsa_prop_str(vm, jwk, "q");
            char *dps = rsa_prop_str(vm, jwk, "dp"), *dqs = rsa_prop_str(vm, jwk, "dq"), *qis = rsa_prop_str(vm, jwk, "qi");
            if (ps && qs && dps && dqs && qis) {
                RBig D, P, Q, DP, DQ, QI; size_t z = 0; unsigned char *b;
                b = rsa_b64url_dec(ds, &z); rb_from_bytes(&D, b ? b : (unsigned char *)"", z); free(b);
                b = rsa_b64url_dec(ps, &z); rb_from_bytes(&P, b ? b : (unsigned char *)"", z); free(b);
                b = rsa_b64url_dec(qs, &z); rb_from_bytes(&Q, b ? b : (unsigned char *)"", z); free(b);
                b = rsa_b64url_dec(dps, &z); rb_from_bytes(&DP, b ? b : (unsigned char *)"", z); free(b);
                b = rsa_b64url_dec(dqs, &z); rb_from_bytes(&DQ, b ? b : (unsigned char *)"", z); free(b);
                b = rsa_b64url_dec(qis, &z); rb_from_bytes(&QI, b ? b : (unsigned char *)"", z); free(b);
                res = ncok_new_rsa(vm, 1, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
            }
            free(ps); free(qs); free(dps); free(dqs); free(qis);
        } else if (!want_priv) {
            res = ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL);
        }
        free(ds);
    } else if (!strcmp(kty, "OKP")) {
        char *crv = rsa_prop_str(vm, jwk, "crv");
        char *xs = rsa_prop_str(vm, jwk, "x"), *ds = rsa_prop_str(vm, jwk, "d");
        if (crv && xs && (!strcmp(crv, "Ed25519") || !strcmp(crv, "X25519"))) {
            size_t xn = 0, dn = 0; unsigned char *xb = rsa_b64url_dec(xs, &xn);
            unsigned char *db = ds && *ds ? rsa_b64url_dec(ds, &dn) : NULL;
            unsigned char x32[32], d32[32];
            if (xb && xn == 32 && (!db || dn == 32)) {
                memcpy(x32, xb, 32);
                if (db) memcpy(d32, db, 32);
                if (!strcmp(crv, "Ed25519")) {
                    if (db) { EdCtx c; ed_ctx_init(&c); RBig a; unsigned char prefix[32], pub2[32];
                        ed_expand_seed(&c, d32, &a, prefix, pub2);
                        res = ncok_new_ed(vm, 1, d32, pub2); }
                    else if (!want_priv) res = ncok_new_ed(vm, 0, NULL, x32);
                } else {
                    if (db) { XCtx c; xw_ctx_init(&c); unsigned char pub2[32]; xw_public_from_priv(&c, d32, pub2);
                        res = ncok_new_x(vm, 1, d32, pub2); }
                    else if (!want_priv) res = ncok_new_x(vm, 0, NULL, x32);
                }
            }
            free(xb); free(db);
        }
        free(crv); free(xs); free(ds);
    } else if (!strcmp(kty, "EC")) {
        char *crv = rsa_prop_str(vm, jwk, "crv");
        int cid = -1;
        if (crv) { if (!strcmp(crv, "P-256")) cid = 0; else if (!strcmp(crv, "P-384")) cid = 1; else if (!strcmp(crv, "P-521")) cid = 2; }
        if (cid >= 0) {
            int bytes = ec_specs[cid].bytes;
            unsigned char x[128], y[128], d[128];
            Value vx = get_property(vm, v_obj(jwk), "x"), vy = get_property(vm, v_obj(jwk), "y"), vd = get_property(vm, v_obj(jwk), "d");
            size_t xn = 0, yn = 0, dn = 0;
            unsigned char *xb = (vx.t == V_STR) ? rsa_b64url_dec(vx.u.s, &xn) : NULL;
            unsigned char *yb = (vy.t == V_STR) ? rsa_b64url_dec(vy.u.s, &yn) : NULL;
            unsigned char *db = (vd.t == V_STR) ? rsa_b64url_dec(vd.u.s, &dn) : NULL;
            if (xb && yb && xn == (size_t)bytes && yn == (size_t)bytes && (!db || dn <= (size_t)bytes)) {
                memcpy(x, xb, (size_t)bytes); memcpy(y, yb, (size_t)bytes);
                if (db) { memset(d, 0, (size_t)bytes); memcpy(d + (bytes - (int)dn), db, dn);
                    res = ncok_new_ec(vm, 1, cid, d, x, y); }
                else if (!want_priv) res = ncok_new_ec(vm, 0, cid, NULL, x, y);
            }
            free(xb); free(yb); free(db);
        }
        free(crv);
    }
    free(kty);
    return res;
}
static Value ncok_from_cryptokey(VM *vm, Value cv) {
    Obj *k = cv.u.o;
    if (!crypto_key_valid(cv)) return v_undef();
    const char *an = NULL;
    Value av = get_property(vm, cv, "algorithm");
    if (av.t == V_OBJ) { Value nv = get_property(vm, av, "name"); if (nv.t == V_STR) an = nv.u.s; }
    if (an && !strcmp(an, "Ed25519")) {
        int is_priv = 0; if (!ed_key_info(vm, cv, &is_priv)) return v_undef();
        unsigned char pub[32], seed[32];
        if (!ncok_get_fixed(k, "__ed_x", pub, 32)) return v_undef();
        if (is_priv) { if (!ncok_get_fixed(k, "__ed_d", seed, 32)) return v_undef(); return v_obj(ncok_new_ed(vm, 1, seed, pub)); }
        return v_obj(ncok_new_ed(vm, 0, NULL, pub));
    }
    if (an && !strcmp(an, "X25519")) {
        int is_priv = 0; if (!x25519_key_info(vm, cv, &is_priv)) return v_undef();
        unsigned char pub[32], seed[32];
        if (!ncok_get_fixed(k, "__x", pub, 32)) return v_undef();
        if (is_priv) { if (!ncok_get_fixed(k, "__d", seed, 32)) return v_undef(); return v_obj(ncok_new_x(vm, 1, seed, pub)); }
        return v_obj(ncok_new_x(vm, 0, NULL, pub));
    }
    int kind = -1, cid = -1, is_priv = 0;
    if (ec_key_info(vm, cv, &kind, &cid, &is_priv)) {
        int bytes = ec_specs[cid].bytes;
        unsigned char x[128], y[128], d[128];
        if (!ncok_get_fixed(k, "__ec_x", x, (size_t)bytes) || !ncok_get_fixed(k, "__ec_y", y, (size_t)bytes)) return v_undef();
        if (is_priv) { if (!ncok_get_fixed(k, "__ec_d", d, (size_t)bytes)) return v_undef(); return v_obj(ncok_new_ec(vm, 1, cid, d, x, y)); }
        return v_obj(ncok_new_ec(vm, 0, cid, NULL, x, y));
    }
    if (!strcmp(an ? an : "", "RSASSA-PKCS1-v1_5") || !strcmp(an ? an : "", "RSA-PSS") || !strcmp(an ? an : "", "RSA-OAEP")) {
        RBig N, E, D, P, Q, DP, DQ, QI;
        if (!rsa_big_prop(k, "__rsa_n", &N, NULL) || !rsa_big_prop(k, "__rsa_e", &E, NULL)) return v_undef();
        char *tp = value_to_cstring(vm, obj_get(k, "type"));
        int priv = tp && !strcmp(tp, "private"); free(tp);
        if (priv) {
            if (!rsa_big_prop(k, "__rsa_d", &D, NULL) || !rsa_big_prop(k, "__rsa_p", &P, NULL) || !rsa_big_prop(k, "__rsa_q", &Q, NULL)
                || !rsa_big_prop(k, "__rsa_dp", &DP, NULL) || !rsa_big_prop(k, "__rsa_dq", &DQ, NULL) || !rsa_big_prop(k, "__rsa_qi", &QI, NULL)) return v_undef();
            return v_obj(ncok_new_rsa(vm, 1, &N, &E, &D, &P, &Q, &DP, &DQ, &QI));
        }
        return v_obj(ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL));
    }
    /* secret CryptoKey */
    if (strcmp(an ? an : "", "") != 0) {
        size_t n = 0; unsigned char *raw = crypto_key_raw_copy(cv, &n);
        if (raw) { Value r = ncko_make(vm, raw, n); free(raw); return r; }
    }
    return v_undef();
}

/* ---------- createPrivateKey / createPublicKey ---------- */
static int ncok_read_pem_or_der(VM *vm, Value keyv, const char *fmt, unsigned char **der, size_t *dn, char **label) {
    *der = NULL; *dn = 0; *label = NULL;
    if (keyv.t == V_STR) {
        char *s = value_to_cstring(vm, keyv);
        if (!s) return 0;
        int ok = ncok_pem_decode(vm, (const unsigned char *)s, strlen(s), label, der, dn);
        free(s); return ok;
    }
    if (keyv.t == V_OBJ && keyv.u.o && (keyv.u.o->is_arraybuffer || keyv.u.o->ta_kind > 0 || keyv.u.o->is_dataview)) {
        size_t raw_n = 0; unsigned char *raw = crypto_bs_copy(keyv, &raw_n);
        if (!raw) return 0;
        if (fmt && !strcmp(fmt, "der")) { *der = raw; *dn = raw_n; return 1; }
        if (ncok_is_pem(raw, raw_n)) {
            int ok = ncok_pem_decode(vm, raw, raw_n, label, der, dn);
            free(raw); return ok;
        }
        if (fmt && !strcmp(fmt, "pem")) { free(raw); return 0; }
        *der = raw; *dn = raw_n; return 1;
    }
    return 0;
}
static int ncok_check_der_type(VM *vm, Value optv, const char *fmt) {
    if (!fmt || strcmp(fmt, "der")) return 1;
    Value tv = (optv.t == V_OBJ && optv.u.o) ? get_property(vm, optv, "type") : v_undef();
    int ok = 0;
    if (tv.t == V_STR && tv.u.s && (!strcmp(tv.u.s, "pkcs1") || !strcmp(tv.u.s, "pkcs8")
        || !strcmp(tv.u.s, "sec1") || !strcmp(tv.u.s, "spki"))) ok = 1;
    if (!ok) {
        char msg[256];
        if (tv.t == V_STR && tv.u.s) snprintf(msg, sizeof(msg), "The property 'options.type' is invalid. Received '%s'", tv.u.s);
        else snprintf(msg, sizeof(msg), "The property 'options.type' is invalid. Received undefined");
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        return 0;
    }
    return 1;
}
static Value ncok_import_private_any(VM *vm, Value kv, Value optv) {
    if (ncko_is_keyobject(vm, kv)) {
        if (ncok_kind(vm, kv) == 2) return kv;
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be a private key");
        return v_undef();
    }
    if (crypto_key_valid(kv)) {
        Value ko = ncok_from_cryptokey(vm, kv);
        if (ko.t == V_OBJ && ncok_kind(vm, ko) == 2) return ko;
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be a private key");
        return v_undef();
    }
    const char *fmt = "pem";
    Value passv = v_undef();
    if (optv.t == V_OBJ && optv.u.o) {
        Value fv = get_property(vm, optv, "format");
        if (fv.t == V_STR && fv.u.s) fmt = fv.u.s;
        Value pv = get_property(vm, optv, "passphrase");
        if (pv.t != V_UNDEF && pv.t != V_NULL) passv = pv;
    }
    if (!ncok_check_der_type(vm, optv, fmt)) return v_undef();
    if (kv.t == V_OBJ && kv.u.o && !kv.u.o->is_cryptokey && !ncko_is_keyobject(vm, kv) && !kv.u.o->is_arraybuffer && kv.u.o->ta_kind <= 0 && !kv.u.o->is_dataview) {
        Value kty = get_property(vm, kv, "kty");
        if (kty.t == V_STR) {
            Obj *k = ncok_import_jwk(vm, kv.u.o, 1);
            if (k) return v_obj(k);
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_JWK", "Invalid JWK private key");
            return v_undef();
        }
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be a string, Buffer, object, KeyObject, or CryptoKey");
        return v_undef();
    }
    unsigned char *der = NULL; size_t dn = 0; char *label = NULL;
    if (kv.t == V_STR || (kv.t == V_OBJ && kv.u.o && (kv.u.o->is_arraybuffer || kv.u.o->ta_kind > 0 || kv.u.o->is_dataview))) {
        unsigned char *tmp = NULL; size_t tmpl = 0;
        if (kv.t == V_STR) {
            char *str = value_to_cstring(vm, kv);
            if (str) { tmpl = strlen(str); tmp = (unsigned char *)str; }
        } else tmp = crypto_bs_copy(kv, &tmpl);
        if (tmp) {
            int is_enc = 0;
            int er = ncok_decrypt_encrypted_pem(vm, tmp, tmpl, passv, &der, &dn, &label, &is_enc);
            if (er == -2) {
                free(tmp);
                modn_throw_code(vm, "Error", "ERR_OSSL_CRYPTO_INTERRUPTED_OR_CANCELLED", "error:07880109:common libcrypto routines::interrupted or cancelled");
                return v_undef();
            }
            if (er == -3) {
                free(tmp);
                modn_throw_code(vm, "Error", "ERR_OSSL_BAD_DECRYPT", "error:1C800064:Provider routines::bad decrypt");
                return v_undef();
            }
            if (er == 0 && ncok_is_pbes2_der(tmp, tmpl)) {
                if (passv.t == V_UNDEF || passv.t == V_NULL) {
                    free(tmp);
                    modn_throw_code(vm, "TypeError", "ERR_MISSING_PASSPHRASE", "Passphrase required for encrypted key");
                    return v_undef();
                }
                unsigned char *plain = NULL; size_t plen = 0;
                int dr = ncok_pbes2_decrypt_der(vm, tmp, tmpl, passv, &plain, &plen);
                free(tmp);
                if (dr == 1) {
                    der = plain; dn = plen;
                    char *lab = (char *)malloc(12); memcpy(lab, "PRIVATE KEY", 12); label = lab;
                } else if (dr == -3) {
                    modn_throw_code(vm, "Error", "ERR_OSSL_BAD_DECRYPT", "error:1C800064:Provider routines::bad decrypt");
                    return v_undef();
                } else if (dr == -2) {
                    modn_throw_code(vm, "TypeError", "ERR_MISSING_PASSPHRASE", "Passphrase required for encrypted key");
                    return v_undef();
                } else {
                    if (!vm_stopped(vm)) modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Failed to read private key");
                    return v_undef();
                }
                tmp = NULL;
            }
            if (tmp) free(tmp);
        }
    }
    if (!der && !ncok_read_pem_or_der(vm, kv, fmt, &der, &dn, &label)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "Invalid private key encoding");
        return v_undef();
    }
    Obj *k = NULL;
    if (label) {
        if (!strcmp(label, "RSA PRIVATE KEY")) {
            const unsigned char *p = der, *e = der + dn; int tag; const unsigned char *v; size_t l;
            if (der_next(&p, e, &tag, &v, &l) && tag == 0x30) k = ncok_parse_pkcs1_priv(vm, v, l);
        } else if (!strcmp(label, "EC PRIVATE KEY")) {
            const unsigned char *p = der, *e = der + dn; int tag; const unsigned char *v; size_t l;
            if (der_next(&p, e, &tag, &v, &l) && tag == 0x30) k = ncok_parse_ec_priv_sec1(vm, v, l, -1);
        } else if (!strcmp(label, "PRIVATE KEY")) {
            k = ncok_parse_priv_der(vm, der, dn);
        }
    } else {
        k = ncok_parse_priv_der(vm, der, dn);
    }
    free(der); free(label);
    if (!k) {
        modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Failed to read private key");
        return v_undef();
    }
    return v_obj(k);
}
static Value ncok_import_public_any(VM *vm, Value kv, Value optv) {
    if (ncko_is_keyobject(vm, kv)) {
        int k = ncok_kind(vm, kv);
        if (k == 1) return kv;
        if (k == 2) { Value r = ncok_public_from_priv(vm, kv.u.o); if (r.t == V_OBJ) return r; }
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be a public or private key");
        return v_undef();
    }
    if (crypto_key_valid(kv)) {
        Value ko = ncok_from_cryptokey(vm, kv);
        if (ko.t == V_OBJ && ncok_kind(vm, ko) == 2) return ncok_public_from_priv(vm, ko.u.o);
        if (ko.t == V_OBJ && ncok_kind(vm, ko) == 1) return ko;
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be a public or private key");
        return v_undef();
    }
    const char *fmt = "pem";
    if (optv.t == V_OBJ && optv.u.o) {
        Value fv = get_property(vm, optv, "format");
        if (fv.t == V_STR && fv.u.s) fmt = fv.u.s;
    }
    if (!ncok_check_der_type(vm, optv, fmt)) return v_undef();
    if (kv.t == V_OBJ && kv.u.o && !kv.u.o->is_arraybuffer && kv.u.o->ta_kind <= 0 && !kv.u.o->is_dataview && !kv.u.o->is_cryptokey) {
        Value kty = get_property(vm, kv, "kty");
        if (kty.t == V_STR) {
            Obj *k = ncok_import_jwk(vm, kv.u.o, 0);
            if (k) return v_obj(k);
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_JWK", "Invalid JWK public key");
            return v_undef();
        }
    }
    unsigned char *der = NULL; size_t dn = 0; char *label = NULL;
    if (!ncok_read_pem_or_der(vm, kv, fmt, &der, &dn, &label)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "Invalid public key encoding");
        return v_undef();
    }
    Obj *k = NULL;
    if (label && (!strcmp(label, "PUBLIC KEY") || !strcmp(label, "RSA PUBLIC KEY"))) {
        if (!strcmp(label, "RSA PUBLIC KEY")) {
            const unsigned char *p = der, *e = der + dn; int tag; const unsigned char *v; size_t l;
            if (der_next(&p, e, &tag, &v, &l) && tag == 0x30) {
                const unsigned char *q = v, *qe = v + l; RBig N, E;
                if (der_parse_int(&q, qe, &N) && der_parse_int(&q, qe, &E)) k = ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL);
            }
        } else k = ncok_parse_pub_der(vm, der, dn);
    } else if (label && (!strcmp(label, "PRIVATE KEY") || !strcmp(label, "RSA PRIVATE KEY") || !strcmp(label, "EC PRIVATE KEY"))) {
        Obj *pr = NULL;
        if (!strcmp(label, "RSA PRIVATE KEY")) {
            const unsigned char *p = der, *e = der + dn; int tag; const unsigned char *v; size_t l;
            if (der_next(&p, e, &tag, &v, &l) && tag == 0x30) pr = ncok_parse_pkcs1_priv(vm, v, l);
        } else if (!strcmp(label, "EC PRIVATE KEY")) {
            const unsigned char *p = der, *e = der + dn; int tag; const unsigned char *v; size_t l;
            if (der_next(&p, e, &tag, &v, &l) && tag == 0x30) pr = ncok_parse_ec_priv_sec1(vm, v, l, -1);
        } else pr = ncok_parse_priv_der(vm, der, dn);
        if (pr) { Value pub = ncok_public_from_priv(vm, pr); if (pub.t == V_OBJ && pub.u.o) k = pub.u.o; }
    } else if (!label) {
        int pkcs1_only = 0;
        if (fmt && !strcmp(fmt, "der") && optv.t == V_OBJ && optv.u.o) {
            Value tv = get_property(vm, optv, "type");
            if (tv.t == V_STR && tv.u.s && !strcmp(tv.u.s, "pkcs1")) pkcs1_only = 1;
        }
        if (pkcs1_only) {
            const unsigned char *p = der, *e = der + dn; int tag; const unsigned char *v; size_t l;
            if (der_next(&p, e, &tag, &v, &l) && tag == 0x30) {
                const unsigned char *q = v, *qe = v + l; RBig N, E;
                if (der_parse_int(&q, qe, &N) && der_parse_int(&q, qe, &E)) k = ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL);
            }
        } else {
            k = ncok_parse_pub_der(vm, der, dn);
            if (!k) {
                Obj *pr = ncok_parse_priv_der(vm, der, dn);
                if (pr) { Value pub = ncok_public_from_priv(vm, pr); if (pub.t == V_OBJ && pub.u.o) k = pub.u.o; }
            }
        }
    }
    free(der); free(label);
    if (!k) {
        if (fmt && !strcmp(fmt, "der")) modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Failed to read asymmetric key");
        else modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Failed to read public key");
        return v_undef();
    }
    return v_obj(k);
}
static Value ncok_create_private_key(VM *vm, int argc, Value *argv) {
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be specified"); return v_undef(); }
    Value kv = argv[0], optv = v_undef();
    if (kv.t == V_OBJ && kv.u.o && !kv.u.o->is_cryptokey && !ncko_is_keyobject(vm, kv)) {
        Value kprop = get_property(vm, kv, "key");
        if (kprop.t != V_UNDEF) { optv = kv; kv = kprop; }
    }
    return ncok_import_private_any(vm, kv, optv);
}
static Value ncok_create_public_key(VM *vm, int argc, Value *argv) {
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be specified"); return v_undef(); }
    Value kv = argv[0], optv = v_undef();
    if (kv.t == V_OBJ && kv.u.o && !kv.u.o->is_cryptokey && !ncko_is_keyobject(vm, kv)) {
        Value kprop = get_property(vm, kv, "key");
        if (kprop.t != V_UNDEF) { optv = kv; kv = kprop; }
    }
    return ncok_import_public_any(vm, kv, optv);
}

/* ---------- KeyObject.export / equals ---------- */
static int ncok_build_der(VM *vm, Obj *key, const char *type, const char *kind, unsigned char **out, size_t *outn, const char **err) {
    (void)vm; *out = NULL; *outn = 0; *err = NULL;
    const char *asym = ncok_ctype(vm, key);
    int is_priv = !strcmp(kind, "private");
    int is_pss_key = !strcmp(asym, "rsa-pss");
    if (!strcmp(asym, "rsa") || is_pss_key) {
        RBig N, E, D, P, Q, DP, DQ, QI, ZERO; rb_from_u32(&ZERO, 0);
        if (!rsa_big_prop(key, "__rsa_n", &N, NULL) || !rsa_big_prop(key, "__rsa_e", &E, NULL)) { *err = "Invalid RSA key"; return 0; }
        if (is_pss_key && !strcmp(type, "pkcs1")) { *err = "The selected key encoding pkcs1 can only be used for RSA keys."; return 0; }
        DerBuf pssalg; derb_begin(&pssalg);
        const unsigned char *algid_ptr = rsa_algid_der; size_t algid_len = sizeof(rsa_algid_der);
        if (is_pss_key) {
            if (!ncok_build_rsa_pss_algid(key, &pssalg)) { derb_free(&pssalg); *err = "Invalid RSA-PSS key"; return 0; }
            algid_ptr = pssalg.d; algid_len = pssalg.n;
        }
        DerBuf p1; derb_begin(&p1);
        if (!is_priv) {
            derb_put_int(&p1, &N); derb_put_int(&p1, &E);
        } else {
            if (!rsa_big_prop(key, "__rsa_d", &D, NULL) || !rsa_big_prop(key, "__rsa_p", &P, NULL) || !rsa_big_prop(key, "__rsa_q", &Q, NULL)
                || !rsa_big_prop(key, "__rsa_dp", &DP, NULL) || !rsa_big_prop(key, "__rsa_dq", &DQ, NULL) || !rsa_big_prop(key, "__rsa_qi", &QI, NULL)) {
                derb_free(&p1); derb_free(&pssalg); *err = "Invalid RSA private key"; return 0;
            }
            derb_put_int(&p1, &ZERO); derb_put_int(&p1, &N); derb_put_int(&p1, &E); derb_put_int(&p1, &D);
            derb_put_int(&p1, &P); derb_put_int(&p1, &Q); derb_put_int(&p1, &DP); derb_put_int(&p1, &DQ); derb_put_int(&p1, &QI);
        }
        DerBuf seq; derb_begin(&seq);
        if (!strcmp(type, "pkcs1")) {
            derb_put(&seq, 0x30, p1.d, p1.n); derb_free(&p1); derb_free(&pssalg);
            *out = seq.d; *outn = seq.n; return 1;
        }
        if (!is_priv && !strcmp(type, "spki")) {
            DerBuf ps; derb_begin(&ps); derb_put(&ps, 0x30, p1.d, p1.n); derb_free(&p1);
            DerBuf body; derb_begin(&body); derb_raw(&body, algid_ptr, algid_len);
            unsigned char *bits = (unsigned char *)malloc(ps.n + 1); bits[0] = 0; memcpy(bits + 1, ps.d, ps.n);
            derb_put(&body, 0x03, bits, ps.n + 1); free(bits); derb_free(&ps);
            derb_put(&seq, 0x30, body.d, body.n); derb_free(&body); derb_free(&pssalg);
            *out = seq.d; *outn = seq.n; return 1;
        }
        if (is_priv && !strcmp(type, "pkcs8")) {
            DerBuf ps; derb_begin(&ps); derb_put(&ps, 0x30, p1.d, p1.n); derb_free(&p1);
            DerBuf body; derb_begin(&body); derb_put_int(&body, &ZERO);
            derb_raw(&body, algid_ptr, algid_len);
            derb_put(&body, 0x04, ps.d, ps.n); derb_free(&ps);
            derb_put(&seq, 0x30, body.d, body.n); derb_free(&body); derb_free(&pssalg);
            *out = seq.d; *outn = seq.n; return 1;
        }
        derb_free(&p1); derb_free(&seq); derb_free(&pssalg);
        *err = is_pss_key ? "Unsupported RSA-PSS key export type" : "Unsupported RSA key export type"; return 0;
    }
    if (!strcmp(asym, "ec")) {
        Value cv = obj_get(key, "__ec_curve");
        int cid = (cv.t == V_STR && cv.u.s) ? ec_curve_id(cv.u.s) : -1;
        if (cid < 0) { *err = "Invalid EC key"; return 0; }
        int bytes = ec_specs[cid].bytes;
        unsigned char x[128], y[128], d[128];
        if (!ncok_get_fixed(key, "__ec_x", x, (size_t)bytes) || !ncok_get_fixed(key, "__ec_y", y, (size_t)bytes)) { *err = "Invalid EC key"; return 0; }
        if (is_priv && !ncok_get_fixed(key, "__ec_d", d, (size_t)bytes)) { *err = "Invalid EC key"; return 0; }
        const unsigned char *coid = ncok_curve_oid_tlv(cid);
        size_t colen = cid == 0 ? sizeof(ncok_oid_p256) : cid == 1 ? sizeof(ncok_oid_p384) : sizeof(ncok_oid_p521);
        DerBuf acid; derb_begin(&acid); derb_raw(&acid, ncok_oid_ecpub, sizeof(ncok_oid_ecpub)); derb_raw(&acid, coid, colen);
        DerBuf algid; derb_begin(&algid); derb_put(&algid, 0x30, acid.d, acid.n); derb_free(&acid);
        unsigned char *pt = (unsigned char *)malloc((size_t)(1 + 2 * bytes));
        pt[0] = 0x04; memcpy(pt + 1, x, (size_t)bytes); memcpy(pt + 1 + bytes, y, (size_t)bytes);
        if (!is_priv) {
            if (strcmp(type, "spki")) { free(pt); derb_free(&algid); *err = "Unsupported EC key export type"; return 0; }
            DerBuf body; derb_begin(&body); derb_raw(&body, algid.d, algid.n);
            size_t bn = (size_t)(1 + 2 * bytes) + 1;
            unsigned char *bits = (unsigned char *)malloc(bn); bits[0] = 0; memcpy(bits + 1, pt, bn - 1);
            derb_put(&body, 0x03, bits, bn); free(bits); derb_free(&algid);
            DerBuf seq; derb_begin(&seq); derb_put(&seq, 0x30, body.d, body.n); derb_free(&body);
            free(pt); *out = seq.d; *outn = seq.n; return 1;
        }
        DerBuf sec; derb_begin(&sec);
        RBig ONE; rb_from_u32(&ONE, 1);
        derb_put_int(&sec, &ONE);
        derb_put(&sec, 0x04, d, (size_t)bytes);
        DerBuf cwrap; derb_begin(&cwrap); derb_raw(&cwrap, coid, colen);
        derb_put(&sec, 0xa0, cwrap.d, cwrap.n); derb_free(&cwrap);
        unsigned char *bits = (unsigned char *)malloc((size_t)(1 + 2 * bytes) + 1);
        bits[0] = 0; memcpy(bits + 1, pt, (size_t)(1 + 2 * bytes));
        DerBuf bs; derb_begin(&bs); derb_put(&bs, 0x03, bits, (size_t)(2 + 2 * bytes));
        derb_put(&sec, 0xa1, bs.d, bs.n); derb_free(&bs); free(bits);
        DerBuf secseq; derb_begin(&secseq); derb_put(&secseq, 0x30, sec.d, sec.n); derb_free(&sec);
        free(pt);
        if (!strcmp(type, "sec1")) {
            derb_free(&algid); *out = secseq.d; *outn = secseq.n; return 1;
        }
        if (!strcmp(type, "pkcs8")) {
            RBig ONE2; rb_from_u32(&ONE2, 1);
            DerBuf s8; derb_begin(&s8); derb_put_int(&s8, &ONE2); derb_put(&s8, 0x04, d, (size_t)bytes);
            size_t bits8n = (size_t)(2 + 2 * bytes);
            unsigned char *bits8 = (unsigned char *)malloc(bits8n);
            bits8[0] = 0; bits8[1] = 0x04; memcpy(bits8 + 2, x, (size_t)bytes); memcpy(bits8 + 2 + bytes, y, (size_t)bytes);
            DerBuf bs8; derb_begin(&bs8); derb_put(&bs8, 0x03, bits8, bits8n); derb_put(&s8, 0xa1, bs8.d, bs8.n);
            derb_free(&bs8); free(bits8);
            DerBuf ss8; derb_begin(&ss8); derb_put(&ss8, 0x30, s8.d, s8.n); derb_free(&s8);
            RBig ZERO; rb_from_u32(&ZERO, 0);
            DerBuf body; derb_begin(&body); derb_put_int(&body, &ZERO); derb_raw(&body, algid.d, algid.n);
            derb_put(&body, 0x04, ss8.d, ss8.n); derb_free(&algid); derb_free(&secseq); derb_free(&ss8);
            DerBuf seq; derb_begin(&seq); derb_put(&seq, 0x30, body.d, body.n); derb_free(&body);
            *out = seq.d; *outn = seq.n; return 1;
        }
        derb_free(&algid); derb_free(&secseq);
        *err = "Unsupported EC key export type"; return 0;
    }
    if (!strcmp(asym, "ed25519") || !strcmp(asym, "x25519")) {
        int ised = !strcmp(asym, "ed25519");
        unsigned char raw[32];
        unsigned char *b = NULL; size_t bn = 0;
        if (!is_priv) {
            if (!ncok_get_fixed(key, ised ? "__ed_x" : "__x", raw, 32)) { *err = "Invalid key"; return 0; }
        } else {
            if (!ncok_get_fixed(key, ised ? "__ed_d" : "__d", raw, 32)) { *err = "Invalid key"; return 0; }
        }
        if (!is_priv) {
            if (strcmp(type, "spki")) { *err = "Unsupported key export type"; return 0; }
            /* reuse WebCrypto SPKI prefix layout */
            unsigned char der[44];
            if (ised) memcpy(der, ed_spki_prefix, sizeof(ed_spki_prefix));
            else memcpy(der, x25519_spki_prefix, sizeof(x25519_spki_prefix));
            size_t pre = ised ? sizeof(ed_spki_prefix) : sizeof(x25519_spki_prefix);
            memcpy(der + pre, raw, 32);
            (void)b; (void)bn;
            *out = (unsigned char *)malloc(pre + 32); memcpy(*out, der, pre + 32); *outn = pre + 32; return 1;
        }
        if (strcmp(type, "pkcs8")) { *err = "Unsupported key export type"; return 0; }
        unsigned char der[48];
        if (ised) memcpy(der, ed_pkcs8_prefix, sizeof(ed_pkcs8_prefix));
        else memcpy(der, x25519_pkcs8_prefix, sizeof(x25519_pkcs8_prefix));
        size_t pre = ised ? sizeof(ed_pkcs8_prefix) : sizeof(x25519_pkcs8_prefix);
        memcpy(der + pre, raw, 32);
        *out = (unsigned char *)malloc(pre + 32); memcpy(*out, der, pre + 32); *outn = pre + 32; return 1;
    }
    *err = "Unsupported key type"; return 0;
}
static const char *ncok_pem_label(const char *asym, const char *kind, const char *type) {
    int is_priv = !strcmp(kind, "private");
    if (!strcmp(asym, "rsa")) {
        if (is_priv) return !strcmp(type, "pkcs1") ? "RSA PRIVATE KEY" : "PRIVATE KEY";
        return !strcmp(type, "pkcs1") ? "RSA PUBLIC KEY" : "PUBLIC KEY";
    }
    if (!strcmp(asym, "rsa-pss")) return is_priv ? "PRIVATE KEY" : "PUBLIC KEY";
    if (!strcmp(asym, "ec")) {
        if (is_priv && !strcmp(type, "sec1")) return "EC PRIVATE KEY";
        return is_priv ? "PRIVATE KEY" : "PUBLIC KEY";
    }
    return is_priv ? "PRIVATE KEY" : "PUBLIC KEY";
}
static Value ncok_export(VM *vm, Value thisv, Value optv) {
    int k = ncok_kind(vm, thisv);
    if (k != 1 && k != 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "Invalid KeyObject"); return v_undef(); }
    if (optv.t != V_OBJ || !optv.u.o) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options\" argument must be of type object"); return v_undef(); }
    Value tv = get_property(vm, optv, "type"), fv = get_property(vm, optv, "format");
    if (fv.t == V_STR && fv.u.s && !strcmp(fv.u.s, "jwk")) return ncok_export_jwk_value(vm, thisv.u.o, k);
    if (tv.t != V_STR || !tv.u.s) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The property 'options.type' is invalid. Received undefined"); return v_undef(); }
    if (fv.t != V_STR || !fv.u.s) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The property 'options.format' is invalid. Received undefined"); return v_undef(); }
    char *type = value_to_cstring(vm, tv), *fmt = value_to_cstring(vm, fv);
    const char *kind = k == 2 ? "private" : "public";
    unsigned char *der = NULL; size_t dn = 0; const char *err = NULL;
    if (!ncok_build_der(vm, thisv.u.o, type, kind, &der, &dn, &err)) {
        int incompat = err && !strncmp(err, "The selected key encoding", 25);
        free(type); free(fmt);
        if (incompat) modn_throw_code(vm, "Error", "ERR_CRYPTO_INCOMPATIBLE_KEY_OPTIONS", err);
        else modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", err ? err : "Invalid key export options");
        return v_undef();
    }
    Value res;
    if (!strcmp(fmt, "der")) res = zlib_buffer_from(vm, der, dn);
    else if (!strcmp(fmt, "pem")) {
        Value cv = get_property(vm, optv, "cipher"), pv = get_property(vm, optv, "passphrase");
        int has_c = cv.t != V_UNDEF && cv.t != V_NULL;
        int has_p = pv.t != V_UNDEF && pv.t != V_NULL;
        if (k == 2 && (has_c || has_p)) {
            if (!has_c || !has_p) {
                res = v_undef();
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", !has_p
                    ? "The property 'options.passphrase' is invalid. Received undefined"
                    : "The property 'options.cipher' is invalid. Received undefined");
            } else if (cv.t != V_STR || !cv.u.s) {
                res = v_undef();
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The property 'options.cipher' is invalid");
            } else {
                Value eout = v_undef();
                if (!ncok_export_encrypted_pem_value(vm, thisv.u.o, type, kind, cv.u.s, pv, der, dn, &eout)) {
                    free(der); free(type); free(fmt); return v_undef();
                }
                free(der); free(type); free(fmt);
                return eout;
            }
        } else res = ncok_pem_encode(vm, ncok_pem_label(ncok_ctype(vm, thisv.u.o), kind, type), der, dn);
    } else {
        res = v_undef();
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The property 'options.format' must be 'pem', 'der', or 'jwk'");
    }
    free(der); free(type); free(fmt);
    return res;
}
static Value ncok_equal(VM *vm, Value thisv, Value other) {
    if (!ncko_is_keyobject(vm, other)) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"otherKey\" argument must be an instance of KeyObject"); return v_undef(); }
    int k1 = ncok_kind(vm, thisv), k2 = ncok_kind(vm, other);
    if (!k1 || k1 != k2) return v_bool(0);
    if (k1 == 3) {
        unsigned char *a = NULL, *b = NULL; size_t an = 0, bn = 0;
        if (!ncko_get_data(vm, thisv, &a, &an) || !ncko_get_data(vm, other, &b, &bn)) { free(a); free(b); return v_bool(0); }
        int eq = an == bn && (an == 0 || memcmp(a, b, an) == 0);
        free(a); free(b); return v_bool(eq);
    }
    const char *asym = ncok_ctype(vm, thisv.u.o);
    if (strcmp(asym, ncok_ctype(vm, other.u.o))) return v_bool(0);
    const char *kind = k1 == 2 ? "private" : "public";
    unsigned char *a = NULL, *b = NULL; size_t an = 0, bn = 0; const char *err = NULL;
    const char *dt = (!strcmp(asym, "ec") && k1 == 2) ? "sec1" : ((!strcmp(asym, "rsa") && k1 == 2) ? "pkcs1" : (k1 == 2 ? "pkcs8" : "spki"));
    int ok = ncok_build_der(vm, thisv.u.o, dt, kind, &a, &an, &err)
          && ncok_build_der(vm, other.u.o, dt, kind, &b, &bn, &err);
    int eq = ok && an == bn && (an == 0 || memcmp(a, b, an) == 0);
    free(a); free(b); return v_bool(eq);
}

/* ---------- signature helpers (RSA PKCS#1 v1.5 / ECDSA DER / Ed25519) ---------- */
static int ncok_digest_id(const char *s) {
    if (!s) return -2;
    char norm[64]; size_t k = 0;
    for (const char *p = s; *p && k + 1 < sizeof(norm); p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '-' || c == '_' || c == ' ') continue;
        norm[k++] = (char)toupper(c);
    }
    norm[k] = 0;
    if (!strcmp(norm, "NULL") || !strcmp(norm, "UNDEFINED") || !*norm) return -2;
    if (strstr(norm, "SHA3256")) return 4;
    if (strstr(norm, "SHA3384")) return 5;
    if (strstr(norm, "SHA3512")) return 6;
    if (strstr(norm, "SHA256")) return 1;
    if (strstr(norm, "SHA384")) return 2;
    if (strstr(norm, "SHA512")) return 3;
    if (strstr(norm, "SHA1")) return 0;
    return -1;
}
static int ncok_ec_priv_scalar(VM *vm, EcCtx *c, Obj *key, RBig *d) {
    (void)vm; unsigned char db[128];
    if (!ncok_get_fixed(key, "__ec_d", db, (size_t)c->bytes)) return 0;
    rb_from_bytes(d, db, (size_t)c->bytes);
    return d->n > 0 && rb_cmp(d, &c->n) < 0;
}
static int ncok_ec_pub_point(VM *vm, EcCtx *c, Obj *key, EcPoint *Q) {
    (void)vm; unsigned char x[128], y[128];
    if (!ncok_get_fixed(key, "__ec_x", x, (size_t)c->bytes) || !ncok_get_fixed(key, "__ec_y", y, (size_t)c->bytes)) return 0;
    RBig XM, YM; ec_to_mont(c, &(RBig){0}, &XM);
    RBig xr, yr; rb_from_bytes(&xr, x, (size_t)c->bytes); rb_from_bytes(&yr, y, (size_t)c->bytes);
    ec_to_mont(c, &xr, &XM); ec_to_mont(c, &yr, &YM);
    ec_pmake(c, &XM, &YM, Q);
    return 1;
}
static int ncok_rsa_priv_parts(Obj *key, RBig *N, RBig *D) {
    if (!rsa_big_prop(key, "__rsa_n", N, NULL) || !rsa_big_prop(key, "__rsa_d", D, NULL)) return 0;
    return 1;
}
static int ncok_rsa_pub_parts(Obj *key, RBig *N, RBig *E) {
    if (!rsa_big_prop(key, "__rsa_n", N, NULL) || !rsa_big_prop(key, "__rsa_e", E, NULL)) return 0;
    return 1;
}
static int ncok_ecdsa_sign_raw(EcCtx *c, EcPoint *Qdummy, const RBig *d, const RBig *z, unsigned char *sig, size_t *siglen) {
    (void)Qdummy;
    EcPoint G; ec_gpoint(c, &G);
    RBig r, s, k, x, y;
    for (int tries = 0; tries < 64; tries++) {
        ec_rand_scalar(c, &k);
        EcPoint R; ec_pmul(c, &G, &k, &R);
        if (!ec_point_affine(c, &R, &x, &y)) continue;
        r = x; ec_nreduce(c, &r);
        if (r.n == 0) continue;
        RBig rM, dM, zM, sumM, kinv, t;
        en_to_mont(c, &r, &rM); en_to_mont(c, d, &dM);
        en_mul(c, &rM, &dM, &t); en_from_mont(c, &t, &t);
        en_add(c, z, &t, &sumM);
        ec_ninv(c, &k, &kinv);
        RBig kM, sum_mont;
        en_to_mont(c, &kinv, &kM); en_to_mont(c, &sumM, &sum_mont);
        en_mul(c, &kM, &sum_mont, &t); en_from_mont(c, &t, &s);
        if (s.n == 0) continue;
        DerBuf rb; derb_begin(&rb); derb_put_int(&rb, &r); derb_put_int(&rb, &s);
        DerBuf out; derb_begin(&out); derb_put(&out, 0x30, rb.d, rb.n); derb_free(&rb);
        if (out.n > 160) { derb_free(&out); continue; }
        memcpy(sig, out.d, out.n); *siglen = out.n; derb_free(&out);
        return 1;
    }
    return 0;
}
static int ncok_ecdsa_verify_raw(EcCtx *c, EcPoint *Q, const RBig *z, const unsigned char *sig, size_t sn) {
    const unsigned char *p = sig, *end = sig + sn; int tag; const unsigned char *v; size_t l;
    if (!der_next(&p, end, &tag, &v, &l) || tag != 0x30) return 0;
    const unsigned char *q = v, *qend = v + l; RBig r, s;
    if (!der_parse_int(&q, qend, &r) || !der_parse_int(&q, qend, &s)) return 0;
    if (r.n == 0 || s.n == 0 || rb_cmp(&r, &c->n) >= 0 || rb_cmp(&s, &c->n) >= 0) return 0;
    RBig w, u1, u2, tM;
    ec_ninv(c, &s, &w);
    en_to_mont(c, z, &tM); en_to_mont(c, &w, &u1); en_mul(c, &tM, &u1, &u1); en_from_mont(c, &u1, &u1);
    en_to_mont(c, &r, &tM); en_to_mont(c, &w, &u2); en_mul(c, &tM, &u2, &u2); en_from_mont(c, &u2, &u2);
    EcPoint G, A, B, R; ec_gpoint(c, &G);
    ec_pmul(c, &G, &u1, &A); ec_pmul(c, Q, &u2, &B); ec_padd(c, &A, &B, &R);
    if (R.inf) return 0;
    RBig x, y; if (!ec_point_affine(c, &R, &x, &y)) return 0;
    ec_nreduce(c, &x);
    return rb_eq(&x, &r);
}
static int ncok_sign_raw(VM *vm, Obj *key, int hw, const unsigned char *data, size_t dn,
                         int padding, int has_padding, int saltlen, int has_salt,
                         unsigned char **sig, size_t *sn) {
    *sig = NULL; *sn = 0;
    const char *asym = ncok_ctype(vm, key);
    int pss_key = !strcmp(asym, "rsa-pss");
    if (!strcmp(asym, "rsa") || pss_key) {
        if (hw < 0) { modn_throw_code(vm, "TypeError", "ERR_OSSL_INVALID_DIGEST", "Invalid digest algorithm"); return 0; }
        int pad = pss_key ? 6 : (has_padding ? padding : 1);
        if (pss_key && has_padding && padding != 6) {
            modn_throw_code(vm, "Error", "ERR_OSSL_ILLEGAL_OR_UNSUPPORTED_PADDING_MODE", "error:1C8000A5:Provider routines::illegal or unsupported padding mode");
            return 0;
        }
        if (pad == 6) return ncok_pss_sign_with_key(vm, key, hw, data, dn, saltlen, has_salt, pss_key, sig, sn);
        if (pad == 4 || pad == 3) {
            modn_throw_code(vm, "Error", "ERR_OSSL_ILLEGAL_OR_UNSUPPORTED_PADDING_MODE", "error:1C8000A5:Provider routines::illegal or unsupported padding mode");
            return 0;
        }
        RBig N, D; if (!ncok_rsa_priv_parts(key, &N, &D)) { modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Invalid RSA private key"); return 0; }
        int k = (rb_bitlen(&N) + 7) / 8;
        size_t plen = 0; const char *pfx = rsa_digest_prefix(hw, &plen); int hlen = crypto_hash_len(hw);
        if (k < (int)(plen + (size_t)hlen + 11)) { modn_throw_code(vm, "Error", "ERR_OSSL_RSA_KEY_TOO_SMALL", "RSA key too small for signature"); return 0; }
        unsigned char digest[64]; size_t dl = 0; crypto_hash_bytes(hw, data, dn, digest, &dl);
        unsigned char *em = (unsigned char *)malloc((size_t)k);
        memset(em, 0, (size_t)k); em[0] = 0; em[1] = 1;
        size_t ps = (size_t)k - plen - (size_t)hlen - 3; memset(em + 2, 0xFF, ps); em[2 + ps] = 0;
        memcpy(em + 3 + ps, pfx, plen); memcpy(em + 3 + ps + plen, digest, (size_t)hlen);
        RBig m, s; rb_from_bytes(&m, em, (size_t)k); rb_modpow(&m, &D, &N, &s);
        unsigned char *out = (unsigned char *)malloc((size_t)k); rb_to_bytes(&s, out, (size_t)k);
        free(em); *sig = out; *sn = (size_t)k; return 1;
    }
    if (!strcmp(asym, "ec")) {
        if (hw < 0) { modn_throw_code(vm, "TypeError", "ERR_OSSL_INVALID_DIGEST", "Invalid digest algorithm"); return 0; }
        Value cv = obj_get(key, "__ec_curve"); int cid = (cv.t == V_STR && cv.u.s) ? ec_curve_id(cv.u.s) : -1;
        if (cid < 0) { modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Invalid EC key"); return 0; }
        EcCtx c; ec_ctx_init(&c, cid);
        RBig d; if (!ncok_ec_priv_scalar(vm, &c, key, &d)) { modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Invalid EC private key"); return 0; }
        unsigned char digest[64]; size_t dl = 0; crypto_hash_bytes(hw, data, dn, digest, &dl);
        RBig z; int take = c.bytes < (int)dl ? c.bytes : (int)dl; rb_from_bytes(&z, digest, (size_t)take); ec_nreduce(&c, &z);
        unsigned char *out = (unsigned char *)malloc(160); size_t on = 0;
        if (!ncok_ecdsa_sign_raw(&c, NULL, &d, &z, out, &on)) { free(out); modn_throw_code(vm, "Error", "ERR_OSSL_ECDSA_SIGN_FAILED", "ECDSA signing failed"); return 0; }
        *sig = out; *sn = on; return 1;
    }
    if (!strcmp(asym, "ed25519")) {
        unsigned char seed[32], pub[32];
        if (!ncok_get_fixed(key, "__ed_d", seed, 32) || !ncok_get_fixed(key, "__ed_x", pub, 32)) { modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Invalid Ed25519 private key"); return 0; }
        EdCtx c; ed_ctx_init(&c);
        unsigned char *out = (unsigned char *)malloc(64);
        ed_sign_core(&c, seed, pub, data, dn, out);
        *sig = out; *sn = 64; return 1;
    }
    modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEYTYPE", "Unsupported key type for signing");
    return 0;
}
static int ncok_verify_raw(VM *vm, Obj *key, int hw, const unsigned char *data, size_t dn,
                           const unsigned char *sig, size_t sn, int padding, int has_padding) {
    const char *asym = ncok_ctype(vm, key);
    int pss_key = !strcmp(asym, "rsa-pss");
    if (!strcmp(asym, "rsa") || pss_key) {
        if (hw < 0) return -1;
        int pad = pss_key ? 6 : (has_padding ? padding : 1);
        if (pss_key && has_padding && padding != 6) {
            modn_throw_code(vm, "Error", "ERR_OSSL_ILLEGAL_OR_UNSUPPORTED_PADDING_MODE", "error:1C8000A5:Provider routines::illegal or unsupported padding mode");
            return -1;
        }
        if (pad == 6) return ncok_pss_verify_with_key(vm, key, hw, data, dn, sig, sn, pss_key);
        if (pad == 4 || pad == 3) {
            modn_throw_code(vm, "Error", "ERR_OSSL_ILLEGAL_OR_UNSUPPORTED_PADDING_MODE", "error:1C8000A5:Provider routines::illegal or unsupported padding mode");
            return -1;
        }
        RBig N, E; if (!ncok_rsa_pub_parts(key, &N, &E)) return -1;
        int k = (rb_bitlen(&N) + 7) / 8;
        if (sn != (size_t)k) return 0;
        RBig s; rb_from_bytes(&s, sig, sn); if (rb_cmp(&s, &N) >= 0) return 0;
        RBig m; rb_modpow(&s, &E, &N, &m);
        size_t plen = 0; const char *pfx = rsa_digest_prefix(hw, &plen); int hlen = crypto_hash_len(hw);
        if (k < (int)(plen + (size_t)hlen + 11)) return 0;
        unsigned char *em = (unsigned char *)malloc((size_t)k); rb_to_bytes(&m, em, (size_t)k);
        unsigned char digest[64]; size_t dl = 0; crypto_hash_bytes(hw, data, dn, digest, &dl);
        unsigned char *exp = (unsigned char *)malloc((size_t)k);
        memset(exp, 0, (size_t)k); exp[0] = 0; exp[1] = 1;
        size_t ps = (size_t)k - plen - (size_t)hlen - 3; memset(exp + 2, 0xFF, ps); exp[2 + ps] = 0;
        memcpy(exp + 3 + ps, pfx, plen); memcpy(exp + 3 + ps + plen, digest, (size_t)hlen);
        unsigned char diff = 0; for (int i = 0; i < k; i++) diff |= (unsigned char)(em[i] ^ exp[i]);
        free(em); free(exp); return diff == 0;
    }
    if (!strcmp(asym, "ec")) {
        if (hw < 0) return -1;
        Value cv = obj_get(key, "__ec_curve"); int cid = (cv.t == V_STR && cv.u.s) ? ec_curve_id(cv.u.s) : -1;
        if (cid < 0) return 0;
        EcCtx c; ec_ctx_init(&c, cid); EcPoint Q;
        if (!ncok_ec_pub_point(vm, &c, key, &Q)) return 0;
        unsigned char digest[64]; size_t dl = 0; crypto_hash_bytes(hw, data, dn, digest, &dl);
        RBig z; int take = c.bytes < (int)dl ? c.bytes : (int)dl; rb_from_bytes(&z, digest, (size_t)take); ec_nreduce(&c, &z);
        return ncok_ecdsa_verify_raw(&c, &Q, &z, sig, sn);
    }
    if (!strcmp(asym, "ed25519")) {
        if (sn != 64) return 0;
        unsigned char pub[32]; if (!ncok_get_fixed(key, "__ed_x", pub, 32)) return 0;
        EdCtx c; ed_ctx_init(&c);
        return ed_verify_core(&c, pub, data, dn, sig);
    }
    return 0;
}
static Value ncok_resolve_priv(VM *vm, Value v) {
    if (v.t == V_OBJ && v.u.o && !v.u.o->is_cryptokey && !ncko_is_keyobject(vm, v)) {
        Value kp = get_property(vm, v, "key");
        if (kp.t != V_UNDEF) return ncok_import_private_any(vm, kp, v);
    }
    return ncok_import_private_any(vm, v, v_undef());
}
static Value ncok_resolve_pub(VM *vm, Value v) {
    if (v.t == V_OBJ && v.u.o && !v.u.o->is_cryptokey && !ncko_is_keyobject(vm, v)) {
        Value kp = get_property(vm, v, "key");
        if (kp.t != V_UNDEF) return ncok_import_public_any(vm, kp, v);
    }
    return ncok_import_public_any(vm, v, v_undef());
}

/* ---------- Sign / Verify classes ---------- */
static Obj *ncok_sign_proto_new(VM *vm, const char *cache, int verify) {
    Value pv = env_get(vm->global, cache);
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    modn_def(p, "update", 13830);
    modn_def(p, verify ? "verify" : "sign", verify ? 13832 : 13831);
    modn_def(p, "_write", 13833);
    env_define(vm->global, cache, v_obj(p));
    return p;
}
static Obj *ncok_sign_proto(VM *vm) { return ncok_sign_proto_new(vm, "\001_ncok_sign_proto", 0); }
static Obj *ncok_verify_proto(VM *vm) { return ncok_sign_proto_new(vm, "\001_ncok_verify_proto", 1); }
static Value ncok_sign_update(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    unsigned char *add = NULL; size_t addn = 0;
    Value enc = (argc > 1) ? argv[1] : v_undef();
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"data\" argument must be specified"); return v_undef(); }
    if (!ncea_take_bytes(vm, argv[0], enc, &add, &addn)) return v_undef();
    Value oldv = obj_get(thisv.u.o, "\001_data");
    unsigned char *old = NULL; size_t oldn = 0;
    if (oldv.t == V_OBJ && oldv.u.o) { if (!zlib_input_bytes(vm, oldv, &old, &oldn)) { free(add); return v_undef(); } }
    unsigned char *nb = (unsigned char *)malloc(oldn + addn + 1);
    if (!nb) { free(old); free(add); vm_throw_named(vm, "RangeError", "Out of memory"); return v_undef(); }
    if (oldn) memcpy(nb, old, oldn); if (addn) memcpy(nb + oldn, add, addn);
    free(old); free(add);
    obj_set(thisv.u.o, "\001_data", zlib_buffer_from(vm, nb, oldn + addn));
    free(nb);
    return thisv;
}
static void ncok_key_options(VM *vm, Value v, int *has_pad, int *pad, int *has_salt, int *salt) {
    *has_pad = 0; *pad = -1; *has_salt = 0; *salt = -1;
    if (v.t != V_OBJ || !v.u.o || v.u.o->is_cryptokey || ncko_is_keyobject(vm, v)) return;
    Value kp = get_property(vm, v, "key");
    if (kp.t == V_UNDEF) return;
    Value pv = get_property(vm, v, "padding");
    if (pv.t != V_UNDEF && pv.t != V_NULL) { *has_pad = 1; *pad = (int)value_to_number(pv); }
    Value sv = get_property(vm, v, "saltLength");
    if (sv.t != V_UNDEF && sv.t != V_NULL) { *has_salt = 1; *salt = (int)value_to_number(sv); }
}
static Value ncok_sign_sign(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be specified"); return v_undef(); }
    Value algv = obj_get(thisv.u.o, "\001_alg");
    char *algs = (algv.t == V_STR) ? value_to_cstring(vm, algv) : NULL;
    int hw = ncok_digest_id(algs); free(algs);
    if (hw == -1) { modn_throw_code(vm, "TypeError", "ERR_OSSL_INVALID_DIGEST", "Invalid digest algorithm"); return v_undef(); }
    int has_pad = 0, pad = -1, has_salt = 0, salt = -1;
    ncok_key_options(vm, argc > 0 ? argv[0] : v_undef(), &has_pad, &pad, &has_salt, &salt);
    Value keyv = ncok_resolve_priv(vm, argv[0]);
    if (keyv.t != V_OBJ || !keyv.u.o || vm_stopped(vm)) return v_undef();
    if (ncok_kind(vm, keyv) != 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be a private key"); return v_undef(); }
    if (!strcmp(ncok_ctype(vm, keyv.u.o), "x25519")) { modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "X25519 keys cannot be used for signing"); return v_undef(); }
    if (!strcmp(ncok_ctype(vm, keyv.u.o), "ed25519")) { modn_throw_code(vm, "Error", "ERR_CRYPTO_UNSUPPORTED_OPERATION", "Unsupported crypto operation"); return v_undef(); }
    unsigned char *data = NULL; size_t dn = 0;
    Value dv = obj_get(thisv.u.o, "\001_data");
    if (dv.t == V_OBJ && dv.u.o) { if (!zlib_input_bytes(vm, dv, &data, &dn)) return v_undef(); }
    unsigned char *sig = NULL; size_t sn = 0;
    int ok = ncok_sign_raw(vm, keyv.u.o, hw, data ? data : (unsigned char *)"", dn, pad, has_pad, salt, has_salt, &sig, &sn);
    free(data);
    if (!ok) { free(sig); return v_undef(); }
    Value outEnc = (argc > 1) ? argv[1] : v_undef();
    Value res = ncea_out_value(vm, sig, sn, outEnc);
    free(sig);
    return res;
}
static Value ncok_verify_verify(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" and \"signature\" arguments must be specified"); return v_undef(); }
    Value algv = obj_get(thisv.u.o, "\001_alg");
    char *algs = (algv.t == V_STR) ? value_to_cstring(vm, algv) : NULL;
    int hw = ncok_digest_id(algs); free(algs);
    if (hw == -1) { modn_throw_code(vm, "TypeError", "ERR_OSSL_INVALID_DIGEST", "Invalid digest algorithm"); return v_undef(); }
    int has_pad = 0, pad = -1, has_salt = 0, salt = -1;
    ncok_key_options(vm, argc > 0 ? argv[0] : v_undef(), &has_pad, &pad, &has_salt, &salt);
    Value keyv = ncok_resolve_pub(vm, argv[0]);
    if (keyv.t != V_OBJ || !keyv.u.o || vm_stopped(vm)) return v_undef();
    if (!strcmp(ncok_ctype(vm, keyv.u.o), "ed25519") || !strcmp(ncok_ctype(vm, keyv.u.o), "x25519")) { modn_throw_code(vm, "Error", "ERR_CRYPTO_UNSUPPORTED_OPERATION", "Unsupported crypto operation"); return v_undef(); }
    unsigned char *data = NULL; size_t dn = 0;
    Value dv = obj_get(thisv.u.o, "\001_data");
    if (dv.t == V_OBJ && dv.u.o) { if (!zlib_input_bytes(vm, dv, &data, &dn)) return v_undef(); }
    Value enc = (argc > 2) ? argv[2] : v_undef();
    unsigned char *sig = NULL; size_t sn = 0;
    if (!ncea_take_bytes(vm, argv[1], enc, &sig, &sn)) { free(data); return v_undef(); }
    int r = ncok_verify_raw(vm, keyv.u.o, hw, data ? data : (unsigned char *)"", dn, sig, sn, pad, has_pad);
    free(data); free(sig);
    if (r < 0) { if (!vm_stopped(vm)) modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Invalid verify key"); return v_undef(); }
    return v_bool(r);
}
static Value ncok_create_sign_obj(VM *vm, int argc, Value *argv, int verify) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = verify ? ncok_verify_proto(vm) : ncok_sign_proto(vm);
    Value alg = argc > 0 ? argv[0] : v_undef();
    if (alg.t != V_STR) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\" argument must be of type string");
        return v_undef();
    }
    char *a = value_to_cstring(vm, alg);
    if (!a) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\" argument must be a string"); return v_undef(); }
    int hw = ncok_digest_id(a);
    if (hw < 0) { free(a); modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_DIGEST", "Invalid digest algorithm"); return v_undef(); }
    obj_set(o, "\001_alg", v_str(a));
    free(a);
    obj_set(o, "\001_data", zlib_buffer_from(vm, (const unsigned char *)"", 0));
    return v_obj(o);
}

/* ---------- RSA publicEncrypt / privateDecrypt / privateEncrypt / publicDecrypt ---------- */
static int ncok_rsa_pub_op(VM *vm, Obj *key, int dec, int padding, int hw, const unsigned char *label, size_t llen,
                           const unsigned char *in, size_t inn, unsigned char **out, size_t *outn, const char **code, const char **msg) {
    RBig N, E; *out = NULL; *outn = 0; *code = NULL; *msg = NULL;
    if (!ncok_rsa_pub_parts(key, &N, &E)) { *code = "ERR_OSSL_UNSUPPORTED"; *msg = "Invalid RSA public key"; return 0; }
    int k = (rb_bitlen(&N) + 7) / 8;
    int hlen = hw >= 0 ? crypto_hash_len(hw) : 0;
    if (!dec) {
        if (padding == 1) {
            if (inn + 11 > (size_t)k) { *code = "ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE"; *msg = "Data too large for key size"; return 0; }
            unsigned char *em = (unsigned char *)malloc((size_t)k); memset(em, 0, (size_t)k);
            em[0] = 0; em[1] = 2;
            size_t ps = (size_t)k - inn - 3;
            for (size_t i = 0; i < ps; i++) { unsigned char r = 0; while (!r) crypto_random_bytes(&r, 1); em[2 + i] = r; }
            em[2 + ps] = 0; memcpy(em + 3 + ps, in, inn);
            RBig m, c; rb_from_bytes(&m, em, (size_t)k); rb_modpow(&m, &E, &N, &c);
            unsigned char *res = (unsigned char *)malloc((size_t)k); rb_to_bytes(&c, res, (size_t)k);
            free(em); *out = res; *outn = (size_t)k; return 1;
        }
        if (padding == 4) {
            if (inn + (size_t)(2 * hlen + 2) > (size_t)k) { *code = "ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE"; *msg = "Data too large for key size"; return 0; }
            unsigned char *em = (unsigned char *)malloc((size_t)k); memset(em, 0, (size_t)k);
            unsigned char lhash[64]; size_t lhl = 0; crypto_hash_bytes(hw, label ? label : (const unsigned char *)"", llen, lhash, &lhl);
            int dbLen = k - hlen - 1; unsigned char *DB = em + 1 + hlen;
            memcpy(DB, lhash, (size_t)hlen);
            size_t ps = (size_t)dbLen - (size_t)hlen - 1 - inn;
            memset(DB + hlen, 0, ps); DB[hlen + ps] = 0x01; memcpy(DB + hlen + ps + 1, in, inn);
            unsigned char *seed = em + 1; crypto_random_bytes(seed, (size_t)hlen);
            unsigned char *dbMask = (unsigned char *)malloc((size_t)dbLen); rsa_mgf1(hw, seed, (size_t)hlen, dbMask, (size_t)dbLen);
            for (int i = 0; i < dbLen; i++) DB[i] ^= dbMask[i];
            unsigned char *seedMask = (unsigned char *)malloc((size_t)hlen); rsa_mgf1(hw, DB, (size_t)dbLen, seedMask, (size_t)hlen);
            for (int i = 0; i < hlen; i++) seed[i] ^= seedMask[i];
            free(dbMask); free(seedMask);
            RBig m, c; rb_from_bytes(&m, em, (size_t)k); rb_modpow(&m, &E, &N, &c);
            unsigned char *res = (unsigned char *)malloc((size_t)k); rb_to_bytes(&c, res, (size_t)k);
            free(em); *out = res; *outn = (size_t)k; return 1;
        }
        if (padding == 3) {
            if (inn > (size_t)k) { *code = "ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE"; *msg = "Data too large for key size"; return 0; }
            unsigned char *em = (unsigned char *)malloc((size_t)k); memset(em, 0, (size_t)k);
            memcpy(em + ((size_t)k - inn), in, inn);
            RBig m, c; rb_from_bytes(&m, em, (size_t)k); rb_modpow(&m, &E, &N, &c);
            unsigned char *res = (unsigned char *)malloc((size_t)k); rb_to_bytes(&c, res, (size_t)k);
            free(em); *out = res; *outn = (size_t)k; return 1;
        }
        *code = "ERR_INVALID_ARG_VALUE"; *msg = "Invalid RSA padding"; return 0;
    }
    if (inn != (size_t)k) { *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "Invalid RSA ciphertext length"; return 0; }
    RBig c; rb_from_bytes(&c, in, inn); if (rb_cmp(&c, &N) >= 0) { *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "Invalid RSA ciphertext"; return 0; }
    unsigned char *em = (unsigned char *)malloc((size_t)k);
    if (padding == 3) { rb_to_bytes(&c, em, (size_t)k); *out = em; *outn = (size_t)k; return 1; }
    RBig m; rb_modpow(&c, &E, &N, &m); rb_to_bytes(&m, em, (size_t)k);
    if (padding == 1) {
        if (em[0] != 0 || em[1] != 2) { free(em); *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "PKCS1 padding invalid"; return 0; }
        int idx = -1; for (int i = 2; i < k; i++) { if (em[i] == 0) { idx = i; break; } }
        if (idx < 0 || idx - 2 < 8) { free(em); *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "PKCS1 padding invalid"; return 0; }
        size_t on = (size_t)(k - idx - 1); unsigned char *res = (unsigned char *)malloc(on ? on : 1);
        if (on) memcpy(res, em + idx + 1, on); free(em); *out = res; *outn = on; return 1;
    }
    if (padding == 4) {
        uint64_t diff0 = (uint64_t)(em[0] != 0);
        unsigned char lhash[64]; size_t lhl = 0; crypto_hash_bytes(hw, label ? label : (const unsigned char *)"", llen, lhash, &lhl);
        int dbLen = k - hlen - 1;
        if (dbLen < hlen + 1) { free(em); *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "RSA keys too small"; return 0; }
        unsigned char *seed = (unsigned char *)malloc((size_t)hlen); memcpy(seed, em + 1, (size_t)hlen);
        unsigned char *DB = (unsigned char *)malloc((size_t)dbLen); memcpy(DB, em + 1 + hlen, (size_t)dbLen);
        unsigned char *sm = (unsigned char *)malloc((size_t)hlen); rsa_mgf1(hw, DB, (size_t)dbLen, sm, (size_t)hlen);
        for (int i = 0; i < hlen; i++) seed[i] ^= sm[i];
        unsigned char *dm = (unsigned char *)malloc((size_t)dbLen); rsa_mgf1(hw, seed, (size_t)hlen, dm, (size_t)dbLen);
        for (int i = 0; i < dbLen; i++) DB[i] ^= dm[i];
        uint64_t diff = diff0;
        for (int i = 0; i < hlen; i++) diff |= (uint64_t)(DB[i] ^ lhash[i]);
        int idx = -1, bad = 0;
        for (int i = hlen; i < dbLen; i++) { if (DB[i] == 0) continue; if (DB[i] == 1 && idx < 0) idx = i; else if (idx < 0) { bad = 1; break; } }
        free(seed); free(sm); free(dm);
        if (diff || bad || idx < 0) { free(DB); free(em); *code = "ERR_OSSL_RSA_OAEP_DECODING_ERROR"; *msg = "OAEP decoding error"; return 0; }
        size_t on = (size_t)dbLen - (size_t)idx - 1; unsigned char *res = (unsigned char *)malloc(on ? on : 1);
        if (on) memcpy(res, DB + idx + 1, on);
        free(DB); free(em); *out = res; *outn = on; return 1;
    }
    free(em); *code = "ERR_INVALID_ARG_VALUE"; *msg = "Invalid RSA padding"; return 0;
}
static int ncok_rsa_priv_crypt(VM *vm, Obj *key, int encrypt, int padding, const unsigned char *in, size_t inn,
                               unsigned char **out, size_t *outn, const char **code, const char **msg) {
    (void)vm; RBig N, D, E; *out = NULL; *outn = 0; *code = NULL; *msg = NULL;
    if (encrypt) {
        if (!ncok_rsa_priv_parts(key, &N, &D)) { *code = "ERR_OSSL_UNSUPPORTED"; *msg = "Invalid RSA private key"; return 0; }
        if (!rsa_big_prop(key, "__rsa_e", &E, NULL)) { rb_zero(&E); rb_from_u32(&E, 65537); }
    } else {
        if (!ncok_rsa_pub_parts(key, &N, &E)) { *code = "ERR_OSSL_UNSUPPORTED"; *msg = "Invalid RSA public key"; return 0; }
        D = E;
    }
    int k = (rb_bitlen(&N) + 7) / 8;
    if (encrypt) {
        if (padding != 1 && padding != 3) { *code = "ERR_INVALID_ARG_VALUE"; *msg = "Invalid privateEncrypt padding"; return 0; }
        unsigned char *em = (unsigned char *)malloc((size_t)k); memset(em, 0, (size_t)k);
        if (padding == 1) {
            if (inn + 11 > (size_t)k) { free(em); *code = "ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE"; *msg = "Data too large for key size"; return 0; }
            em[0] = 0; em[1] = 1;
            size_t ps = (size_t)k - inn - 3; memset(em + 2, 0xFF, ps); em[2 + ps] = 0; memcpy(em + 3 + ps, in, inn);
        } else {
            if (inn > (size_t)k) { free(em); *code = "ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE"; *msg = "Data too large for key size"; return 0; }
            memcpy(em + ((size_t)k - inn), in, inn);
        }
        RBig m, s; rb_from_bytes(&m, em, (size_t)k); rb_modpow(&m, &D, &N, &s);
        unsigned char *res = (unsigned char *)malloc((size_t)k); rb_to_bytes(&s, res, (size_t)k);
        free(em); *out = res; *outn = (size_t)k; return 1;
    }
    if (inn != (size_t)k) { *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "Invalid RSA signature length"; return 0; }
    RBig s; rb_from_bytes(&s, in, inn); if (rb_cmp(&s, &N) >= 0) { *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "Invalid RSA signature"; return 0; }
    RBig m; rb_modpow(&s, &E, &N, &m);
    unsigned char *em = (unsigned char *)malloc((size_t)k); rb_to_bytes(&m, em, (size_t)k);
    if (padding == 3) { *out = em; *outn = (size_t)k; return 1; }
    if (em[0] != 0 || em[1] != 1) { free(em); *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "PKCS1 padding invalid"; return 0; }
    int idx = -1; for (int i = 2; i < k; i++) { if (em[i] == 0) { idx = i; break; } }
    if (idx < 0) { free(em); *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "PKCS1 padding invalid"; return 0; }
    size_t on = (size_t)(k - idx - 1); unsigned char *res = (unsigned char *)malloc(on ? on : 1);
    if (on) memcpy(res, em + idx + 1, on); free(em); *out = res; *outn = on; return 1;
}
static int ncok_rsa_keyopt(VM *vm, Value keyarg, Value *keyactual, int *padding, int *hw, Value *label, int defpad) {
    *keyactual = keyarg; *padding = defpad; *hw = 0; *label = v_undef();
    if (keyarg.t == V_OBJ && keyarg.u.o && !ncko_is_keyobject(vm, keyarg) && !crypto_key_valid(keyarg) &&
        !keyarg.u.o->is_arraybuffer && keyarg.u.o->ta_kind <= 0 && !keyarg.u.o->is_dataview) {
        Value kp = get_property(vm, keyarg, "key");
        if (kp.t != V_UNDEF) {
            *keyactual = kp;
            Value pv = get_property(vm, keyarg, "padding");
            if (pv.t == V_NUM) *padding = (int)value_to_number(pv);
            else if (pv.t == V_STR && pv.u.s) {
                if (!strcmp(pv.u.s, "RSA_NO_PADDING")) *padding = 3;
                else if (!strcmp(pv.u.s, "RSA_PKCS1_PADDING")) *padding = 1;
                else if (!strcmp(pv.u.s, "RSA_PKCS1_OAEP_PADDING")) *padding = 4;
            }
            Value hv = get_property(vm, keyarg, "oaepHash");
            if (hv.t != V_UNDEF && hv.t != V_NULL) {
                char *hs = value_to_cstring(vm, hv);
                int h = hs ? ncok_digest_id(hs) : -1; free(hs);
                if (h < 0) { modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_DIGEST", "Invalid digest algorithm"); return 0; }
                *hw = h;
            }
            Value lv = get_property(vm, keyarg, "oaepLabel");
            if (lv.t != V_UNDEF && lv.t != V_NULL) *label = lv;
        }
    }
    return 1;
}
static int ncok_rsa_priv_decrypt_op(VM *vm, Obj *key, int padding, int hw, const unsigned char *label, size_t llen,
                                    const unsigned char *in, size_t inn, unsigned char **out, size_t *outn, const char **code, const char **msg) {
    (void)vm; RBig N, D; *out = NULL; *outn = 0; *code = NULL; *msg = NULL;
    if (!ncok_rsa_priv_parts(key, &N, &D)) { *code = "ERR_OSSL_UNSUPPORTED"; *msg = "Invalid RSA private key"; return 0; }
    int k = (rb_bitlen(&N) + 7) / 8;
    if (inn != (size_t)k) { *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "Invalid RSA ciphertext length"; return 0; }
    RBig c; rb_from_bytes(&c, in, inn);
    if (rb_cmp(&c, &N) >= 0) { *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "Invalid RSA ciphertext"; return 0; }
    unsigned char *em = (unsigned char *)malloc((size_t)k);
    if (padding == 3) { RBig m; rb_modpow(&c, &D, &N, &m); rb_to_bytes(&m, em, (size_t)k); *out = em; *outn = (size_t)k; return 1; }
    RBig m; rb_modpow(&c, &D, &N, &m); rb_to_bytes(&m, em, (size_t)k);
    if (padding == 1) {
        if (em[0] != 0 || em[1] != 2) { free(em); *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "PKCS1 padding invalid"; return 0; }
        int idx = -1; for (int i = 2; i < k; i++) { if (em[i] == 0) { idx = i; break; } }
        if (idx < 0 || idx - 2 < 8) { free(em); *code = "ERR_OSSL_RSA_BAD_DECRYPT"; *msg = "PKCS1 padding invalid"; return 0; }
        size_t on = (size_t)(k - idx - 1); unsigned char *res = (unsigned char *)malloc(on ? on : 1);
        if (on) memcpy(res, em + idx + 1, on); free(em); *out = res; *outn = on; return 1;
    }
    if (padding == 4) {
        int hlen = hw >= 0 ? crypto_hash_len(hw) : 20;
        int dbLen = k - hlen - 1;
        if (dbLen < hlen + 1 || em[0] != 0) { free(em); *code = "ERR_OSSL_RSA_OAEP_DECODING_ERROR"; *msg = "OAEP decoding error"; return 0; }
        unsigned char lhash[64]; size_t lhl = 0; crypto_hash_bytes(hw, label ? label : (const unsigned char *)"", llen, lhash, &lhl);
        unsigned char *seed = (unsigned char *)malloc((size_t)hlen); memcpy(seed, em + 1, (size_t)hlen);
        unsigned char *DB = (unsigned char *)malloc((size_t)dbLen); memcpy(DB, em + 1 + hlen, (size_t)dbLen);
        unsigned char *sm = (unsigned char *)malloc((size_t)hlen); rsa_mgf1(hw, DB, (size_t)dbLen, sm, (size_t)hlen);
        for (int i = 0; i < hlen; i++) seed[i] ^= sm[i];
        unsigned char *dm = (unsigned char *)malloc((size_t)dbLen); rsa_mgf1(hw, seed, (size_t)hlen, dm, (size_t)dbLen);
        for (int i = 0; i < dbLen; i++) DB[i] ^= dm[i];
        unsigned char diff = 0; for (int i = 0; i < hlen; i++) diff |= (unsigned char)(DB[i] ^ lhash[i]);
        int idx = -1, bad = 0;
        for (int i = hlen; i < dbLen; i++) { if (DB[i] == 0) continue; if (DB[i] == 1 && idx < 0) idx = i; else if (idx < 0) { bad = 1; break; } }
        free(seed); free(sm); free(dm); free(em);
        if (diff || bad || idx < 0) { free(DB); *code = "ERR_OSSL_RSA_OAEP_DECODING_ERROR"; *msg = "OAEP decoding error"; return 0; }
        size_t on = (size_t)dbLen - (size_t)idx - 1; unsigned char *res = (unsigned char *)malloc(on ? on : 1);
        if (on) memcpy(res, DB + idx + 1, on);
        free(DB); *out = res; *outn = on; return 1;
    }
    free(em); *code = "ERR_INVALID_ARG_VALUE"; *msg = "Invalid RSA padding"; return 0;
}
static Value ncok_rsa_pubop(VM *vm, int argc, Value *argv, int isdec) {
    if (argc < 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" and \"buffer\" arguments must be specified"); return v_undef(); }
    int padding = 4, hw = 0; Value label, keyarg;
    if (!ncok_rsa_keyopt(vm, argv[0], &keyarg, &padding, &hw, &label, 4)) return v_undef();
    Value keyv = isdec ? ncok_resolve_priv(vm, keyarg) : ncok_resolve_pub(vm, keyarg);
    if (keyv.t != V_OBJ || !keyv.u.o || vm_stopped(vm)) return v_undef();
    if (strcmp(ncok_ctype(vm, keyv.u.o), "rsa")) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be an RSA key"); return v_undef(); }
    unsigned char *in = NULL, *lab = NULL; size_t inn = 0, labn = 0;
    if (!ncea_take_bytes(vm, argv[1], v_undef(), &in, &inn)) return v_undef();
    if (label.t != V_UNDEF && label.t != V_NULL) { if (!ncea_take_bytes(vm, label, v_undef(), &lab, &labn)) { free(in); return v_undef(); } }
    unsigned char *out = NULL; size_t outn = 0; const char *code = NULL, *msg = NULL;
    int ok = isdec ? ncok_rsa_priv_decrypt_op(vm, keyv.u.o, padding, hw, lab, labn, in, inn, &out, &outn, &code, &msg)
                   : ncok_rsa_pub_op(vm, keyv.u.o, 0, padding, hw, lab, labn, in, inn, &out, &outn, &code, &msg);
    free(in); free(lab);
    if (!ok) { modn_throw_code(vm, "Error", code ? code : "ERR_OSSL_RSA_BAD_DECRYPT", msg ? msg : "RSA operation failed"); return v_undef(); }
    Value res = zlib_buffer_from(vm, out ? out : (const unsigned char *)"", outn);
    free(out); return res;
}
static Value ncok_rsa_privop(VM *vm, int argc, Value *argv, int isenc) {
    if (argc < 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" and \"buffer\" arguments must be specified"); return v_undef(); }
    int padding = 1, hw = 0; Value label, keyarg;
    if (!ncok_rsa_keyopt(vm, argv[0], &keyarg, &padding, &hw, &label, 1)) return v_undef();
    if (isenc) {
        Value keyv = ncok_resolve_priv(vm, keyarg);
        if (keyv.t != V_OBJ || !keyv.u.o || vm_stopped(vm)) return v_undef();
        if (strcmp(ncok_ctype(vm, keyv.u.o), "rsa")) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be an RSA key"); return v_undef(); }
        unsigned char *in = NULL; size_t inn = 0; if (!ncea_take_bytes(vm, argv[1], v_undef(), &in, &inn)) return v_undef();
        unsigned char *out = NULL; size_t outn = 0; const char *code = NULL, *msg = NULL;
        int ok = ncok_rsa_priv_crypt(vm, keyv.u.o, 1, padding, in, inn, &out, &outn, &code, &msg);
        free(in);
        if (!ok) { modn_throw_code(vm, "Error", code ? code : "ERR_OSSL_RSA_BAD_DECRYPT", msg ? msg : "RSA operation failed"); return v_undef(); }
        Value res = zlib_buffer_from(vm, out ? out : (const unsigned char *)"", outn); free(out); return res;
    }
    Value keyv = ncok_resolve_pub(vm, keyarg);
    if (keyv.t != V_OBJ || !keyv.u.o || vm_stopped(vm)) return v_undef();
    if (strcmp(ncok_ctype(vm, keyv.u.o), "rsa")) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be an RSA key"); return v_undef(); }
    unsigned char *in = NULL; size_t inn = 0; if (!ncea_take_bytes(vm, argv[1], v_undef(), &in, &inn)) return v_undef();
    unsigned char *out = NULL; size_t outn = 0; const char *code = NULL, *msg = NULL;
    int ok = ncok_rsa_priv_crypt(vm, keyv.u.o, 0, padding, in, inn, &out, &outn, &code, &msg);
    free(in);
    if (!ok) { modn_throw_code(vm, "Error", code ? code : "ERR_OSSL_RSA_BAD_DECRYPT", msg ? msg : "RSA operation failed"); return v_undef(); }
    Value res = zlib_buffer_from(vm, out ? out : (const unsigned char *)"", outn); free(out); return res;
}

/* ---------- generateKeyPairSync / generateKeyPair ---------- */
static int ncok_gen_rsa_parts(int bits, uint32_t e, RBig *N, RBig *E, RBig *D, RBig *P, RBig *Q, RBig *DP, RBig *DQ, RBig *QI) {
    if (bits < 512 || (bits & 1) || e < 3 || !(e & 1)) return 0;
    int pbits = bits / 2;
    RBig PM1, QM1, PHI, PM2;
    rb_from_u32(E, e);
    int guard = 0;
    for (;;) {
        if (++guard > 10000) return 0;
        for (;;) {
            rb_random_candidate(P, pbits);
            if (rb_mod_small(P, e) == 1) continue;
            if (ncea_is_prime_RBig(P)) break;
        }
        for (;;) {
            rb_random_candidate(Q, pbits);
            if (rb_cmp(Q, P) == 0) continue;
            if (rb_mod_small(Q, e) == 1) continue;
            if (ncea_is_prime_RBig(Q)) break;
        }
        rb_mul_full(P, Q, N); if (rb_bitlen(N) == bits) break;
    }
    PM1 = *P; rb_sub_small(&PM1, 1); QM1 = *Q; rb_sub_small(&QM1, 1);
    rb_mul_full(&PM1, &QM1, &PHI);
    if (!rb_inv_mod_small_e(&PHI, e, D) || !rb_inv_mod_small_e(&PM1, e, DP) || !rb_inv_mod_small_e(&QM1, e, DQ)) return 0;
    PM2 = *P; rb_sub_small(&PM2, 2);
    return rb_modpow(Q, &PM2, P, QI);
}
static Value ncok_export_with_opt(VM *vm, Obj *key, Value encv) {
    if (encv.t != V_OBJ || !encv.u.o) return v_obj(key);
    Value tv = get_property(vm, encv, "type"), fv = get_property(vm, encv, "format");
    if (tv.t == V_UNDEF && fv.t == V_UNDEF) return v_obj(key);
    Obj *opt = obj_new(OBJ_OBJECT);
    if (tv.t != V_UNDEF) obj_set(opt, "type", tv);
    if (fv.t != V_UNDEF) obj_set(opt, "format", fv);
    Value cv = get_property(vm, encv, "cipher");
    if (cv.t != V_UNDEF && cv.t != V_NULL) obj_set(opt, "cipher", cv);
    Value ppv = get_property(vm, encv, "passphrase");
    if (ppv.t != V_UNDEF && ppv.t != V_NULL) obj_set(opt, "passphrase", ppv);
    return ncok_export(vm, v_obj(key), v_obj(opt));
}
static int ncok_generate_pair_values(VM *vm, const char *type, Value optv, Value *pubOut, Value *privOut) {
    *pubOut = v_undef(); *privOut = v_undef();
    if (!type) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"type\" argument must be a string"); return 0; }
    char tp[32]; size_t tl = strlen(type); if (tl >= sizeof(tp)) tl = sizeof(tp) - 1;
    for (size_t i = 0; i < tl; i++) tp[i] = (char)tolower((unsigned char)type[i]); tp[tl] = 0;
    Obj *pub = NULL, *priv = NULL;
    if (!strcmp(tp, "rsa") || !strcmp(tp, "rsa-pss")) {
        int ispss = !strcmp(tp, "rsa-pss");
        int bits = 2048; uint32_t e = 65537;
        int have_h = 0, have_m = 0, have_s = 0, hw = 0, mgf = 0, salt = 20;
        if (optv.t == V_OBJ && optv.u.o) {
            Value ml = get_property(vm, optv, "modulusLength");
            if (ml.t != V_UNDEF && ml.t != V_NULL) bits = (int)value_to_number(ml);
            Value ev = get_property(vm, optv, "publicExponent");
            if (ev.t != V_UNDEF && ev.t != V_NULL) {
                double ed = value_to_number(ev); e = (uint32_t)ed;
            }
            if (ispss) {
                Value hv = get_property(vm, optv, "hashAlgorithm");
                if (hv.t != V_UNDEF && hv.t != V_NULL) {
                    char *hs = value_to_cstring(vm, hv);
                    if (!hs || ncok_digest_id(hs) < 0) { free(hs); modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_DIGEST", "Invalid digest algorithm"); return 0; }
                    hw = ncok_digest_id(hs); have_h = 1; free(hs);
                }
                Value mv = get_property(vm, optv, "mgf1HashAlgorithm");
                if (mv.t != V_UNDEF && mv.t != V_NULL) {
                    char *ms = value_to_cstring(vm, mv);
                    if (!ms || ncok_digest_id(ms) < 0) { free(ms); modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_DIGEST", "Invalid digest algorithm"); return 0; }
                    mgf = ncok_digest_id(ms); have_m = 1; free(ms);
                }
                Value sv = get_property(vm, optv, "saltLength");
                if (sv.t != V_UNDEF && sv.t != V_NULL) {
                    double sd = value_to_number(sv);
                    if (!(sd >= 0) || sd > 2147483647.0) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"options.saltLength\" is out of range"); return 0; }
                    salt = (int)sd; have_s = 1;
                }
                if (have_h || have_m || have_s) {
                    if (!have_h) hw = 0;
                    if (!have_m) mgf = hw;
                    if (!have_s) { static const int hlen_[7] = {20, 32, 48, 64, 32, 48, 64}; salt = hlen_[hw >= 0 && hw < 7 ? hw : 0]; }
                } else { hw = -1; mgf = -1; salt = -1; }
            }
        }
        if (bits < 512 || (bits & 1)) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The modulus length must be at least 512 and a multiple of 2"); return 0; }
        if (e < 3 || !(e & 1)) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The public exponent must be an odd integer greater than 2"); return 0; }
        RBig N, E, D, P, Q, DP, DQ, QI;
        if (!ncok_gen_rsa_parts(bits, e, &N, &E, &D, &P, &Q, &DP, &DQ, &QI)) { modn_throw_code(vm, "Error", "ERR_OSSL_RSA_GENERATION_FAILED", "RSA key generation failed"); return 0; }
        if (ispss) {
            priv = ncok_new_rsa_pss(vm, 1, &N, &E, &D, &P, &Q, &DP, &DQ, &QI, hw, mgf, salt);
            pub = ncok_new_rsa_pss(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL, hw, mgf, salt);
        } else {
            priv = ncok_new_rsa(vm, 1, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
            pub = ncok_new_rsa(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL);
        }
    } else if (!strcmp(tp, "ed25519") || !strcmp(tp, "x25519")) {
        unsigned char seed[32], pubraw[32];
        crypto_random_bytes(seed, 32);
        if (!strcmp(tp, "ed25519")) {
            EdCtx c; ed_ctx_init(&c); RBig a; unsigned char prefix[32];
            ed_expand_seed(&c, seed, &a, prefix, pubraw);
            priv = ncok_new_ed(vm, 1, seed, pubraw);
            pub = ncok_new_ed(vm, 0, NULL, pubraw);
        } else {
            XCtx c; xw_ctx_init(&c); xw_public_from_priv(&c, seed, pubraw);
            priv = ncok_new_x(vm, 1, seed, pubraw);
            pub = ncok_new_x(vm, 0, NULL, pubraw);
        }
    } else if (!strcmp(tp, "ec")) {
        char *crv = NULL;
        if (optv.t == V_OBJ && optv.u.o) { Value cv = get_property(vm, optv, "namedCurve"); if (cv.t == V_STR) crv = value_to_cstring(vm, cv); }
        int cid = -1;
        if (!crv || !strcmp(crv, "prime256v1") || !strcmp(crv, "P-256") || !strcmp(crv, "secp256r1")) cid = 0;
        else if (!strcmp(crv, "secp384r1") || !strcmp(crv, "P-384")) cid = 1;
        else if (!strcmp(crv, "secp521r1") || !strcmp(crv, "P-521")) cid = 2;
        free(crv);
        if (cid < 0) { modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INCOMPATIBLE_KEY_OPTIONS", "Unsupported elliptic curve"); return 0; }
        EcCtx c; ec_ctx_init(&c, cid);
        RBig d, x, y; EcPoint G, Q; ec_rand_scalar(&c, &d); ec_gpoint(&c, &G); ec_pmul(&c, &G, &d, &Q);
        if (!ec_point_affine(&c, &Q, &x, &y)) { modn_throw_code(vm, "Error", "ERR_CRYPTO_KEY_GENERATION_FAILED", "EC key generation failed"); return 0; }
        int bytes = c.bytes; unsigned char db[128], xb[128], yb[128];
        rb_to_bytes(&d, db, (size_t)bytes); rb_to_bytes(&x, xb, (size_t)bytes); rb_to_bytes(&y, yb, (size_t)bytes);
        priv = ncok_new_ec(vm, 1, cid, db, xb, yb);
        pub = ncok_new_ec(vm, 0, cid, NULL, xb, yb);
    } else {
        char msg[128]; snprintf(msg, sizeof(msg), "Unsupported key type \"%s\"", tp);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg); return 0;
    }
    Value pe = v_undef(), se = v_undef();
    if (optv.t == V_OBJ && optv.u.o) { pe = get_property(vm, optv, "publicKeyEncoding"); se = get_property(vm, optv, "privateKeyEncoding"); }
    Value pv = ncok_export_with_opt(vm, pub, pe); if (vm_stopped(vm)) return 0;
    Value sv = ncok_export_with_opt(vm, priv, se); if (vm_stopped(vm)) return 0;
    *pubOut = pv; *privOut = sv; return 1;
}
static Value ncok_generate_pair_sync(VM *vm, int argc, Value *argv) {
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"type\" argument must be a string"); return v_undef(); }
    char *type = value_to_cstring(vm, argv[0]);
    Value opt = argc > 1 ? argv[1] : v_undef(), pub, priv;
    int ok = ncok_generate_pair_values(vm, type, opt, &pub, &priv);
    free(type);
    if (!ok) return v_undef();
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "publicKey", pub); obj_set(r, "privateKey", priv);
    return v_obj(r);
}
static void ncok_schedule_kp(VM *vm, Value cb, Value pub, Value priv) {
    Obj *h = NULL;
    Value fn = mods_make_helper("ncokKeyPairCallback", 13820, &h);
    obj_set(h, "\001cb", cb);
    obj_set(h, "\001pub", pub);
    obj_set(h, "\001priv", priv);
    task_push_fn(vm, fn, 0, NULL);
}
static Value ncok_generate_pair(VM *vm, int argc, Value *argv) {
    Value cb = v_undef();
    for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
    if (!value_is_callable_value(cb)) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"callback\" argument must be of type function"); return v_undef(); }
    if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"type\" argument must be a string"); return v_undef(); }
    char *type = value_to_cstring(vm, argv[0]);
    Value opt = v_undef();
    for (int i = 1; i < argc; i++) if (!value_is_callable_value(argv[i])) { opt = argv[i]; break; }
    Value pub, priv;
    int ok = ncok_generate_pair_values(vm, type, opt, &pub, &priv);
    free(type);
    if (!ok) return v_undef();
    ncok_schedule_kp(vm, cb, pub, priv);
    return v_undef();
}
static Value ncok_oneshot_sign(VM *vm, int argc, Value *argv, int verify) {
    if (argc < (verify ? 4 : 3)) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "Missing arguments"); return v_undef(); }
    char *algs = NULL;
    if (argv[0].t == V_STR) algs = value_to_cstring(vm, argv[0]); else if (argv[0].t == V_OBJ && argv[0].u.o) { Value nv = get_property(vm, argv[0], "name"); if (nv.t == V_STR) algs = value_to_cstring(vm, nv); }
    int hw = (argv[0].t == V_NULL || argv[0].t == V_UNDEF) ? -2 : ncok_digest_id(algs);
    free(algs);
    if (hw == -1) { modn_throw_code(vm, "TypeError", "ERR_OSSL_INVALID_DIGEST", "Invalid digest algorithm"); return v_undef(); }
    unsigned char *data = NULL; size_t dn = 0;
    if (!ncea_take_bytes(vm, argv[1], v_undef(), &data, &dn)) return v_undef();
    int has_pad = 0, pad = -1, has_salt = 0, salt = -1;
    ncok_key_options(vm, argv[2], &has_pad, &pad, &has_salt, &salt);
    if (!verify) {
        Value kv = ncok_resolve_priv(vm, argv[2]);
        if (kv.t != V_OBJ || !kv.u.o || vm_stopped(vm)) { free(data); return v_undef(); }
        unsigned char *sig = NULL; size_t sn = 0;
        int ok = ncok_sign_raw(vm, kv.u.o, hw, data, dn, pad, has_pad, salt, has_salt, &sig, &sn); free(data);
        if (!ok) { free(sig); return v_undef(); }
        Value out = zlib_buffer_from(vm, sig, sn); free(sig); return out;
    }
    Value kv = ncok_resolve_pub(vm, argv[2]);
    if (kv.t != V_OBJ || !kv.u.o || vm_stopped(vm)) { free(data); return v_undef(); }
    unsigned char *sig = NULL; size_t sn = 0;
    if (!ncea_take_bytes(vm, argv[3], v_undef(), &sig, &sn)) { free(data); return v_undef(); }
    int r = ncok_verify_raw(vm, kv.u.o, hw, data, dn, sig, sn, pad, has_pad);
    free(data); free(sig);
    if (r < 0) { modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Invalid verify key"); return v_undef(); }
    return v_bool(r);
}

/* ---------- native dispatch ---------- */
static Value ncok_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name;
    if (mode >= 13800 && mode < 13801) return ncok_create_private_key(vm, argc, argv);
    if (mode >= 13801 && mode < 13802) return ncok_create_public_key(vm, argc, argv);
    if (mode >= 13802 && mode < 13803) return ncok_create_sign_obj(vm, argc, argv, 0);
    if (mode >= 13803 && mode < 13804) return ncok_create_sign_obj(vm, argc, argv, 1);
    if (mode >= 13804 && mode < 13805) return ncok_rsa_pubop(vm, argc, argv, 0);
    if (mode >= 13805 && mode < 13806) return ncok_rsa_pubop(vm, argc, argv, 1);
    if (mode >= 13806 && mode < 13807) return ncok_rsa_privop(vm, argc, argv, 1);
    if (mode >= 13807 && mode < 13808) return ncok_rsa_privop(vm, argc, argv, 0);
    if (mode >= 13808 && mode < 13809) return ncok_generate_pair_sync(vm, argc, argv);
    if (mode >= 13809 && mode < 13810) return ncok_generate_pair(vm, argc, argv);
    if (mode >= 13810 && mode < 13811) return ncok_oneshot_sign(vm, argc, argv, 0);
    if (mode >= 13811 && mode < 13812) return ncok_oneshot_sign(vm, argc, argv, 1);
    if (mode >= 13820 && mode < 13821) {
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value pub = mods_ctx_get(vm, fn, "\001pub");
        Value priv = mods_ctx_get(vm, fn, "\001priv");
        Value a[3]; a[0] = v_null(); a[1] = pub; a[2] = priv;
        mods_call_cb(vm, cb, 3, a);
        return v_undef();
    }
    if (mode >= 13830 && mode < 13831) return ncok_sign_update(vm, thisv, argc, argv);
    if (mode >= 13831 && mode < 13832) return ncok_sign_sign(vm, thisv, argc, argv);
    if (mode >= 13832 && mode < 13833) return ncok_verify_verify(vm, thisv, argc, argv);
    if (mode >= 13833 && mode < 13834) return ncok_sign_update(vm, thisv, argc, argv);
    return v_undef();
}
static Value ncok_make_sign_ctor(VM *vm, int verify) {
    Value pv = env_get(vm->global, verify ? "\001_ncok_verify_ctor" : "\001_ncok_sign_ctor");
    if (pv.t == V_OBJ && pv.u.o) return pv;
    Obj *proto = verify ? ncok_verify_proto(vm) : ncok_sign_proto(vm);
    Value ctor = modn_new_fn(verify ? "Verify" : "Sign", verify ? 13803 : 13802);
    if (ctor.t == V_OBJ && ctor.u.o) {
        obj_set(ctor.u.o, "prototype", v_obj(proto));
        obj_set(proto, "constructor", ctor);
        Prop *cp = obj_find_prop(proto, "constructor"); if (cp) cp->enumerable = 0;
    }
    env_define(vm->global, verify ? "\001_ncok_verify_ctor" : "\001_ncok_sign_ctor", ctor);
    return ctor;
}
