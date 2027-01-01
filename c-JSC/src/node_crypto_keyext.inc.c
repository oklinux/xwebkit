/* c-JSC w260: Node crypto key extensions (pure C99)
 * - RSA-PSS KeyObject type, params, signing and verification
 * - KeyObject.export({ format: 'jwk' }) for RSA/EC/Ed25519/X25519
 * - KeyObject.prototype.toCryptoKey()
 * - encrypted PEM export/import: PBES2 (PBKDF2 + AES-CBC) and legacy OpenSSL PEM
 */

/* ---------------- digest / OID helpers ---------------- */
static const char *ncok_hash_name_lower(int hw) {
    switch (hw) {
        case 0: return "sha1";
        case 1: return "sha256";
        case 2: return "sha384";
        case 3: return "sha512";
        case 4: return "sha3-256";
        case 5: return "sha3-384";
        case 6: return "sha3-512";
        default: return NULL;
    }
}
static const unsigned char *ncok_digest_oid_content(int hw, size_t *len) {
    static const unsigned char h1[] = {0x2b,0x0e,0x03,0x02,0x1a};
    static const unsigned char h256[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01};
    static const unsigned char h384[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02};
    static const unsigned char h512[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x03};
    static const unsigned char h3_256[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x08};
    static const unsigned char h3_384[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x09};
    static const unsigned char h3_512[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x0a};
    switch (hw) {
        case 0: *len = sizeof(h1); return h1;
        case 1: *len = sizeof(h256); return h256;
        case 2: *len = sizeof(h384); return h384;
        case 3: *len = sizeof(h512); return h512;
        case 4: *len = sizeof(h3_256); return h3_256;
        case 5: *len = sizeof(h3_384); return h3_384;
        case 6: *len = sizeof(h3_512); return h3_512;
        default: *len = 0; return NULL;
    }
}
static int ncok_digest_from_oid_content(const unsigned char *v, size_t l) {
    for (int i = 0; i < 7; i++) {
        size_t ol = 0; const unsigned char *o = ncok_digest_oid_content(i, &ol);
        if (o && ol == l && memcmp(o, v, l) == 0) return i;
    }
    return -1;
}
/* AlgorithmIdentifier content (SEQUENCE body): OID [params] */
static int ncok_algid_digest(const unsigned char *v, size_t l) {
    const unsigned char *q = v, *e = v + l; int t; const unsigned char *o; size_t ol;
    if (!der_next(&q, e, &t, &o, &ol) || t != 0x06) return -1;
    return ncok_digest_from_oid_content(o, ol);
}

/* ---------------- RSA-PSS key metadata ---------------- */
static int ncok_pss_meta(Obj *key, int *hw, int *mgf, int *salt) {
    *hw = -1; *mgf = -1; *salt = -1;
    Value v = obj_get(key, "__pss_hash");
    if (v.t != V_NUM) return 0;
    *hw = (int)value_to_number(v);
    v = obj_get(key, "__pss_mgf"); if (v.t == V_NUM) *mgf = (int)value_to_number(v);
    v = obj_get(key, "__pss_salt"); if (v.t == V_NUM) *salt = (int)value_to_number(v);
    return 1;
}
static void ncok_mark_rsa_pss(VM *vm, Obj *key, int hw, int mgf, int salt) {
    (void)vm;
    ncok_hide(key, "asymmetricKeyType", v_str("rsa-pss"));
    Value dv = obj_get(key, "asymmetricKeyDetails");
    Obj *det = (dv.t == V_OBJ && dv.u.o) ? dv.u.o : obj_new(OBJ_OBJECT);
    if (hw >= 0) {
        const char *hn = ncok_hash_name_lower(hw);
        const char *mn = ncok_hash_name_lower(mgf >= 0 ? mgf : hw);
        obj_set(det, "hashAlgorithm", v_str(hn ? hn : "sha1"));
        obj_set(det, "mgf1HashAlgorithm", v_str(mn ? mn : "sha1"));
        obj_set(det, "saltLength", v_num((double)(salt >= 0 ? salt : 20)));
        ncok_hide(key, "__pss_hash", v_num((double)hw));
        ncok_hide(key, "__pss_mgf", v_num((double)(mgf >= 0 ? mgf : hw)));
        ncok_hide(key, "__pss_salt", v_num((double)(salt >= 0 ? salt : 20)));
    }
    if (!(dv.t == V_OBJ && dv.u.o)) ncok_hide(key, "asymmetricKeyDetails", v_obj(det));
}
static Obj *ncok_new_rsa_pss(VM *vm, int is_priv, const RBig *N, const RBig *E, const RBig *D,
                             const RBig *P, const RBig *Q, const RBig *DP, const RBig *DQ, const RBig *QI,
                             int hw, int mgf_hw, int salt) {
    Obj *o = ncok_new_rsa(vm, is_priv, N, E, D, P, Q, DP, DQ, QI);
    ncok_mark_rsa_pss(vm, o, hw, mgf_hw, salt);
    return o;
}
static Obj *ncok_rsa_pss_public_from_priv(VM *vm, Obj *priv) {
    RBig N, E;
    if (!ncok_rsa_pub_parts(priv, &N, &E)) return NULL;
    int hw, mgf, salt; ncok_pss_meta(priv, &hw, &mgf, &salt);
    return ncok_new_rsa_pss(vm, 0, &N, &E, NULL, NULL, NULL, NULL, NULL, NULL, hw, mgf, salt);
}
/* Parse RSASSA-PSS-params content (inside SEQUENCE) */
static void ncok_apply_pss_params(VM *vm, Obj *key, const unsigned char *params, size_t plen, int has_params) {
    if (!has_params || !params) { ncok_mark_rsa_pss(vm, key, -1, -1, -1); return; }
    int hw = 0, mgf = 0, salt = 20; /* RFC defaults */
    const unsigned char *q = params, *e = params + plen;
    while (q < e) {
        int t; const unsigned char *v; size_t l;
        if (!der_next(&q, e, &t, &v, &l)) break;
        if (t == 0xa0 || t == 0xa1) {
            const unsigned char *p = v, *pe = v + l; int t2; const unsigned char *a; size_t al;
            if (der_next(&p, pe, &t2, &a, &al) && t2 == 0x30) {
                if (t == 0xa0) {
                    int h = ncok_algid_digest(a, al); if (h >= 0) hw = h;
                } else {
                    const unsigned char *mp = a, *me = a + al; int t3; const unsigned char *oid; size_t ol;
                    if (der_next(&mp, me, &t3, &oid, &ol) && t3 == 0x06) {
                        static const unsigned char mgf1[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x08};
                        if (ol == sizeof(mgf1) && memcmp(oid, mgf1, ol) == 0) {
                            if (der_next(&mp, me, &t3, &oid, &ol) && t3 == 0x30) {
                                int h = ncok_algid_digest(oid, ol); if (h >= 0) mgf = h;
                            }
                        }
                    }
                }
            }
        } else if (t == 0xa2) {
            const unsigned char *p = v, *pe = v + l; int ti; const unsigned char *iv; size_t il;
            if (der_next(&p, pe, &ti, &iv, &il) && ti == 0x02) {
                unsigned long x = 0; int ok = 1;
                for (size_t i = 0; i < il; i++) { if (x > 0x7fffffUL) { ok = 0; break; } x = x * 256 + iv[i]; }
                if (ok && x <= 0x7fffffffUL) salt = (int)x;
            }
        }
    }
    ncok_mark_rsa_pss(vm, key, hw, mgf, salt);
}
/* Build AlgorithmIdentifier SEQUENCE for RSA-PSS key (full TLV) */
static int ncok_build_rsa_pss_algid(Obj *key, DerBuf *out) {
    static const unsigned char pss_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0a};
    static const unsigned char mgf1_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x08};
    DerBuf alg; derb_begin(&alg);
    derb_put(&alg, 0x06, pss_oid, sizeof(pss_oid));
    int hw, mgf, salt; int have = ncok_pss_meta(key, &hw, &mgf, &salt);
    if (have && hw >= 0) {
        size_t hlen = 0; const unsigned char *ho = ncok_digest_oid_content(hw, &hlen);
        size_t mlen = 0; const unsigned char *mo = ncok_digest_oid_content(mgf >= 0 ? mgf : hw, &mlen);
        if (!ho || !mo) { derb_free(&alg); return 0; }
        DerBuf hseq; derb_begin(&hseq);
        derb_put(&hseq, 0x06, ho, hlen); derb_put(&hseq, 0x05, NULL, 0);
        DerBuf htlv; derb_begin(&htlv); derb_put(&htlv, 0x30, hseq.d, hseq.n); derb_free(&hseq);
        DerBuf mseq; derb_begin(&mseq);
        derb_put(&mseq, 0x06, mgf1_oid, sizeof(mgf1_oid));
        derb_raw(&mseq, htlv.d, htlv.n);
        derb_free(&htlv);
        DerBuf mtlv; derb_begin(&mtlv); derb_put(&mtlv, 0x30, mseq.d, mseq.n); derb_free(&mseq);
        /* hseq rebuilt for [0] contains hash AlgorithmIdentifier */
        DerBuf h2seq; derb_begin(&h2seq);
        derb_put(&h2seq, 0x06, ho, hlen); derb_put(&h2seq, 0x05, NULL, 0);
        DerBuf h2tlv; derb_begin(&h2tlv); derb_put(&h2tlv, 0x30, h2seq.d, h2seq.n); derb_free(&h2seq);
        DerBuf saltseq; derb_begin(&saltseq);
        RBig sr; rb_from_u32(&sr, (uint32_t)(salt >= 0 ? salt : 20)); derb_put_int(&saltseq, &sr);
        DerBuf params; derb_begin(&params);
        derb_put(&params, 0xa0, h2tlv.d, h2tlv.n); derb_free(&h2tlv);
        derb_put(&params, 0xa1, mtlv.d, mtlv.n); derb_free(&mtlv);
        derb_put(&params, 0xa2, saltseq.d, saltseq.n); derb_free(&saltseq);
        derb_put(&alg, 0x30, params.d, params.n); derb_free(&params);
    }
    derb_begin(out);
    derb_put(out, 0x30, alg.d, alg.n);
    derb_free(&alg);
    return 1;
}

/* ---------------- RSA-PSS sign / verify ---------------- */
static int ncok_pss_sign_with_key(VM *vm, Obj *key, int hw, const unsigned char *data, size_t dn,
                                  int saltlen, int has_salt, int pss_key, unsigned char **sig, size_t *sn) {
    int kh, km, ks; ncok_pss_meta(key, &kh, &km, &ks);
    if (kh >= 0 && hw != kh) {
        modn_throw_code(vm, "Error", "ERR_OSSL_DIGEST_NOT_ALLOWED", "error:1C8000AE:Provider routines::digest not allowed");
        return 0;
    }
    int mgf = (km >= 0) ? km : hw;
    RBig N, D;
    if (!ncok_rsa_priv_parts(key, &N, &D)) {
        modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Invalid RSA private key");
        return 0;
    }
    int modBits = rb_bitlen(&N), emLen = (modBits - 1 + 7) / 8;
    int hlen = crypto_hash_len(hw);
    int maxSalt = emLen - hlen - 2;
    if (maxSalt < 0) {
        modn_throw_code(vm, "Error", "ERR_OSSL_INVALID_SALT_LENGTH", "error:1C800070:Provider routines::invalid salt length");
        return 0;
    }
    int sLen;
    if (has_salt) {
        if (saltlen == -1) sLen = hlen;
        else if (saltlen == -2) sLen = maxSalt;
        else if (saltlen < 0) sLen = hlen;
        else sLen = saltlen;
    } else if (ks >= 0) sLen = ks;
    else sLen = maxSalt;
    if (pss_key && ks >= 0 && sLen < ks) {
        modn_throw_code(vm, "Error", "ERR_OSSL_PSS_SALTLEN_TOO_SMALL", "error:1C8000AC:Provider routines::pss saltlen too small");
        return 0;
    }
    if (sLen > maxSalt) {
        modn_throw_code(vm, "Error", "ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE", "error:0200006E:rsa routines::data too large for key size");
        return 0;
    }
    unsigned char mh[64]; size_t ml = 0;
    crypto_hash_bytes(hw, data, dn, mh, &ml);
    unsigned char *salt = (unsigned char *)malloc((size_t)(sLen ? sLen : 1));
    crypto_random_bytes(salt, (size_t)sLen);
    size_t plen = 8 + (size_t)hlen + (size_t)sLen;
    unsigned char *mprime = (unsigned char *)malloc(plen);
    memset(mprime, 0, 8); memcpy(mprime + 8, mh, (size_t)hlen);
    if (sLen > 0) memcpy(mprime + 8 + hlen, salt, (size_t)sLen);
    unsigned char H[64]; size_t hl = 0;
    crypto_hash_bytes(hw, mprime, plen, H, &hl);
    int dbLen = emLen - hlen - 1;
    unsigned char *DB = (unsigned char *)malloc((size_t)dbLen);
    memset(DB, 0, (size_t)dbLen);
    DB[dbLen - 1 - sLen] = 0x01;
    if (sLen > 0) memcpy(DB + dbLen - sLen, salt, (size_t)sLen);
    unsigned char *dbMask = (unsigned char *)malloc((size_t)dbLen);
    rsa_mgf1(mgf, H, (size_t)hlen, dbMask, (size_t)dbLen);
    for (int i = 0; i < dbLen; i++) DB[i] ^= dbMask[i];
    int emBits = modBits - 1;
    int zeroBits = 8 * emLen - emBits;
    if (zeroBits > 0) DB[0] &= (unsigned char)(0xFF >> zeroBits);
    unsigned char *EM = (unsigned char *)malloc((size_t)emLen);
    memcpy(EM, DB, (size_t)dbLen); memcpy(EM + dbLen, H, (size_t)hlen); EM[emLen - 1] = 0xBC;
    RBig m; rb_from_bytes(&m, EM, (size_t)emLen);
    RBig s; rb_modpow(&m, &D, &N, &s);
    *sig = (unsigned char *)malloc((size_t)emLen);
    rb_to_bytes(&s, *sig, (size_t)emLen); *sn = (size_t)emLen;
    free(salt); free(mprime); free(DB); free(dbMask); free(EM);
    return 1;
}
static int ncok_pss_verify_with_key(VM *vm, Obj *key, int hw, const unsigned char *data, size_t dn,
                                    const unsigned char *sig, size_t sn, int pss_key) {
    (void)pss_key;
    int kh, km, ks; ncok_pss_meta(key, &kh, &km, &ks); (void)ks;
    if (kh >= 0 && hw != kh) {
        modn_throw_code(vm, "Error", "ERR_OSSL_DIGEST_NOT_ALLOWED", "error:1C8000AE:Provider routines::digest not allowed");
        return -1;
    }
    int mgf = (km >= 0) ? km : hw;
    RBig N, E;
    if (!ncok_rsa_pub_parts(key, &N, &E)) return -1;
    int modBits = rb_bitlen(&N), emLen = (modBits - 1 + 7) / 8;
    int hlen = crypto_hash_len(hw);
    if (emLen < hlen + 2 || sn != (size_t)emLen) return 0;
    RBig s; rb_from_bytes(&s, sig, sn);
    if (rb_cmp(&s, &N) >= 0) return 0;
    RBig m; rb_modpow(&s, &E, &N, &m);
    unsigned char *EM = (unsigned char *)malloc((size_t)emLen);
    rb_to_bytes(&m, EM, (size_t)emLen);
    int ok = 0;
    if (EM[emLen - 1] == 0xBC) {
        int emBits = modBits - 1, zeroBits = 8 * emLen - emBits;
        int dbLen = emLen - hlen - 1;
        unsigned char *DB = (unsigned char *)malloc((size_t)dbLen);
        memcpy(DB, EM, (size_t)dbLen);
        int bad = 0;
        if (zeroBits > 0) {
            unsigned char topMask = (unsigned char)(0xFF << (8 - zeroBits));
            if (EM[0] & topMask) bad = 1;
        }
        if (!bad) {
            unsigned char *dbMask = (unsigned char *)malloc((size_t)dbLen);
            rsa_mgf1(mgf, EM + dbLen, (size_t)hlen, dbMask, (size_t)dbLen);
            for (int i = 0; i < dbLen; i++) DB[i] ^= dbMask[i];
            if (zeroBits > 0) DB[0] &= (unsigned char)(0xFF >> zeroBits);
            int pos = -1, good = 1;
            for (int i = 0; i < dbLen; i++) {
                if (DB[i] == 0) continue;
                if (DB[i] == 0x01) pos = i;
                else good = 0;
                break;
            }
            if (good && pos >= 0) {
                int sLen = dbLen - pos - 1;
                if (ks >= 0 && sLen != ks) good = 0;
                if (good) {
                    unsigned char mh[64]; size_t ml = 0;
                    crypto_hash_bytes(hw, data, dn, mh, &ml);
                    size_t plen = 8 + (size_t)hlen + (size_t)sLen;
                    unsigned char *mprime = (unsigned char *)malloc(plen);
                    memset(mprime, 0, 8); memcpy(mprime + 8, mh, (size_t)hlen);
                    if (sLen > 0) memcpy(mprime + 8 + hlen, DB + pos + 1, (size_t)sLen);
                    unsigned char H2[64]; size_t h2l = 0;
                    crypto_hash_bytes(hw, mprime, plen, H2, &h2l);
                    unsigned char diff = 0;
                    for (int i = 0; i < hlen; i++) diff |= (unsigned char)(H2[i] ^ EM[dbLen + i]);
                    ok = (diff == 0);
                    free(mprime);
                }
            }
            free(dbMask);
        }
        free(DB);
    }
    free(EM);
    return ok;
}

/* ---------------- JWK export ---------------- */
static Value ncok_export_jwk_value(VM *vm, Obj *key, int kind) {
    const char *ct = ncok_ctype(vm, key);
    int priv = kind == 2;
    Obj *o = obj_new(OBJ_OBJECT);
    if (!strcmp(ct, "rsa")) {
        obj_set(o, "kty", v_str("RSA"));
        Value v;
        v = obj_get(key, "__rsa_n"); if (v.t == V_STR) obj_set(o, "n", v);
        v = obj_get(key, "__rsa_e"); if (v.t == V_STR) obj_set(o, "e", v);
        if (priv) {
            static const char *const pairs[6][2] = {
                {"__rsa_d","d"},{"__rsa_p","p"},{"__rsa_q","q"},{"__rsa_dp","dp"},{"__rsa_dq","dq"},{"__rsa_qi","qi"}
            };
            for (int i = 0; i < 6; i++) {
                v = obj_get(key, pairs[i][0]); if (v.t == V_STR) obj_set(o, pairs[i][1], v);
            }
        }
        return v_obj(o);
    }
    if (!strcmp(ct, "ec")) {
        Value cv = obj_get(key, "__ec_curve");
        if (cv.t != V_STR || !cv.u.s) { modn_throw_code(vm, "Error", "ERR_CRYPTO_JWK_UNSUPPORTED_KEY_TYPE", "Unsupported JWK Key Type."); return v_undef(); }
        Value xv = obj_get(key, "__ec_x"), yv = obj_get(key, "__ec_y");
        if (xv.t != V_STR || yv.t != V_STR) { modn_throw_code(vm, "Error", "ERR_CRYPTO_JWK_UNSUPPORTED_CURVE", "Unsupported JWK EC curve."); return v_undef(); }
        obj_set(o, "kty", v_str("EC"));
        obj_set(o, "x", xv); obj_set(o, "y", yv);
        obj_set(o, "crv", cv);
        if (priv) { Value dv = obj_get(key, "__ec_d"); if (dv.t == V_STR) obj_set(o, "d", dv); }
        return v_obj(o);
    }
    if (!strcmp(ct, "ed25519")) {
        obj_set(o, "crv", v_str("Ed25519"));
        if (priv) { Value dv = obj_get(key, "__ed_d"); if (dv.t == V_STR) obj_set(o, "d", dv); }
        Value xv = obj_get(key, "__ed_x"); if (xv.t == V_STR) obj_set(o, "x", xv);
        obj_set(o, "kty", v_str("OKP"));
        return v_obj(o);
    }
    if (!strcmp(ct, "x25519")) {
        obj_set(o, "crv", v_str("X25519"));
        if (priv) { Value dv = obj_get(key, "__d"); if (dv.t == V_STR) obj_set(o, "d", dv); }
        Value xv = obj_get(key, "__x"); if (xv.t == V_STR) obj_set(o, "x", xv);
        obj_set(o, "kty", v_str("OKP"));
        return v_obj(o);
    }
    modn_throw_code(vm, "Error", "ERR_CRYPTO_JWK_UNSUPPORTED_KEY_TYPE", "Unsupported JWK Key Type.");
    return v_undef();
}

static int ncok_is_pbes2_der(const unsigned char *der, size_t dn) {
    static const unsigned char pbes2_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x05,0x0d};
    const unsigned char *q = der, *e = der + dn; int t; const unsigned char *seq; size_t sl;
    if (!der_next(&q, e, &t, &seq, &sl) || t != 0x30) return 0;
    const unsigned char *p = seq, *pe = seq + sl; const unsigned char *alg; size_t algl;
    if (!der_next(&p, pe, &t, &alg, &algl) || t != 0x30) return 0;
    const unsigned char *ap = alg, *ae = alg + algl; const unsigned char *oid; size_t ol;
    if (!der_next(&ap, ae, &t, &oid, &ol) || t != 0x06) return 0;
    return ol == sizeof(pbes2_oid) && memcmp(oid, pbes2_oid, ol) == 0;
}

/* ---------------- encrypted PEM: PBES2 + legacy OpenSSL ---------------- */
static int ncok_str_case_eq(const char *a, const char *b) { return a && b && strcasecmp(a, b) == 0; }
typedef struct { const char *name; int keylen, ivlen; const unsigned char *oid; size_t olen; } NcokCipher;
static int ncok_cipher_info(const char *name, NcokCipher *out) {
    static const unsigned char o128[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x01,0x02};
    static const unsigned char o192[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x01,0x16};
    static const unsigned char o256[] = {0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x01,0x2a};
    if (!name) return 0;
    if (ncok_str_case_eq(name, "aes-128-cbc")) { out->name = "AES-128-CBC"; out->keylen = 16; out->ivlen = 16; out->oid = o128; out->olen = sizeof(o128); return 1; }
    if (ncok_str_case_eq(name, "aes-192-cbc")) { out->name = "AES-192-CBC"; out->keylen = 24; out->ivlen = 16; out->oid = o192; out->olen = sizeof(o192); return 1; }
    if (ncok_str_case_eq(name, "aes-256-cbc")) { out->name = "AES-256-CBC"; out->keylen = 32; out->ivlen = 16; out->oid = o256; out->olen = sizeof(o256); return 1; }
    return 0;
}
static int ncok_cipher_from_oid(const unsigned char *v, size_t l, int *keylen) {
    NcokCipher ci;
    if (ncok_cipher_info("aes-128-cbc", &ci) && ci.olen == l && memcmp(ci.oid, v, l) == 0) { *keylen = 16; return 1; }
    if (ncok_cipher_info("aes-192-cbc", &ci) && ci.olen == l && memcmp(ci.oid, v, l) == 0) { *keylen = 24; return 1; }
    if (ncok_cipher_info("aes-256-cbc", &ci) && ci.olen == l && memcmp(ci.oid, v, l) == 0) { *keylen = 32; return 1; }
    return 0;
}
static int ncok_pass_bytes(VM *vm, Value pv, unsigned char **out, size_t *outn) {
    *out = NULL; *outn = 0;
    if (pv.t == V_STR) {
        char *s = value_to_cstring(vm, pv);
        if (!s) return 0;
        *out = (unsigned char *)s; *outn = strlen(s); return 1;
    }
    unsigned char *b = crypto_bs_copy(pv, outn);
    if (!b) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"passphrase\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return 0; }
    *out = b; return 1;
}
static int ncok_pem_body_decode(const char *start, const char *end, unsigned char **out, size_t *outn) {
    size_t cap = (size_t)(end - start) + 4;
    char *clean = (char *)malloc(cap + 1);
    size_t n = 0;
    for (const char *p = start; p < end; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        clean[n++] = (char)c;
    }
    clean[n] = 0;
    unsigned char *b = rsa_b64url_dec(clean, outn);
    free(clean);
    if (!b) return 0;
    *out = b; return 1;
}
static int ncok_hex_nibble(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static void ncok_evp_bytes_to_key_md5(const unsigned char *pass, size_t plen, const unsigned char *iv, unsigned char *key, size_t keylen) {
    size_t off = 0;
    unsigned char prev[16]; size_t prevlen = 0;
    while (off < keylen) {
        size_t total = prevlen + plen + 8;
        unsigned char *buf = (unsigned char *)malloc(total);
        if (prevlen) memcpy(buf, prev, prevlen);
        if (plen) memcpy(buf + prevlen, pass, plen);
        memcpy(buf + prevlen + plen, iv, 8);
        node_md5_digest(buf, total, prev);
        free(buf);
        prevlen = 16;
        size_t take = keylen - off < 16 ? keylen - off : 16;
        memcpy(key + off, prev, take);
        off += take;
    }
}
static int ncok_pbes2_encrypt_der(VM *vm, const unsigned char *der, size_t dn,
                                  const unsigned char *pass, size_t plen,
                                  const NcokCipher *ci, unsigned char **out, size_t *outn) {
    (void)vm;
    static const unsigned char pbes2_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x05,0x0d};
    static const unsigned char pbkdf2_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x05,0x0c};
    static const unsigned char hmac256_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x02,0x09};
    unsigned char salt[16], iv[16], key[32];
    crypto_random_bytes(salt, 16); crypto_random_bytes(iv, 16);
    crypto_pbkdf2(1, pass, plen, salt, 16, 2048, key, (size_t)ci->keylen);
    const char *en = NULL, *em = NULL; size_t ctlen = 0;
    unsigned char *ct = crypto_aes_cbc_run(key, (size_t)ci->keylen, iv, der, dn, 0, 1, &ctlen, &en, &em);
    if (!ct) return 0;
    DerBuf saltv; derb_begin(&saltv); derb_put(&saltv, 0x04, salt, 16);
    DerBuf iterv; derb_begin(&iterv); RBig it; rb_from_u32(&it, 2048); derb_put_int(&iterv, &it);
    DerBuf prfseq; derb_begin(&prfseq); derb_put(&prfseq, 0x06, hmac256_oid, sizeof(hmac256_oid)); derb_put(&prfseq, 0x05, NULL, 0);
    DerBuf prfwrap; derb_begin(&prfwrap); derb_put(&prfwrap, 0x30, prfseq.d, prfseq.n); derb_free(&prfseq);
    DerBuf kdfp; derb_begin(&kdfp); derb_raw(&kdfp, saltv.d, saltv.n); derb_raw(&kdfp, iterv.d, iterv.n); derb_raw(&kdfp, prfwrap.d, prfwrap.n);
    derb_free(&saltv); derb_free(&iterv); derb_free(&prfwrap);
    DerBuf kdfseq; derb_begin(&kdfseq); derb_put(&kdfseq, 0x06, pbkdf2_oid, sizeof(pbkdf2_oid)); derb_put(&kdfseq, 0x30, kdfp.d, kdfp.n); derb_free(&kdfp);
    DerBuf kdfalg; derb_begin(&kdfalg); derb_put(&kdfalg, 0x30, kdfseq.d, kdfseq.n); derb_free(&kdfseq);
    DerBuf encseq; derb_begin(&encseq); derb_put(&encseq, 0x06, ci->oid, ci->olen); derb_put(&encseq, 0x04, iv, 16);
    DerBuf encalg; derb_begin(&encalg); derb_put(&encalg, 0x30, encseq.d, encseq.n); derb_free(&encseq);
    DerBuf p2; derb_begin(&p2); derb_raw(&p2, kdfalg.d, kdfalg.n); derb_raw(&p2, encalg.d, encalg.n); derb_free(&kdfalg); derb_free(&encalg);
    DerBuf p2wrap; derb_begin(&p2wrap); derb_put(&p2wrap, 0x30, p2.d, p2.n); derb_free(&p2);
    DerBuf algseq; derb_begin(&algseq); derb_put(&algseq, 0x06, pbes2_oid, sizeof(pbes2_oid)); derb_raw(&algseq, p2wrap.d, p2wrap.n); derb_free(&p2wrap);
    DerBuf algwrap; derb_begin(&algwrap); derb_put(&algwrap, 0x30, algseq.d, algseq.n); derb_free(&algseq);
    DerBuf body; derb_begin(&body); derb_raw(&body, algwrap.d, algwrap.n); derb_put(&body, 0x04, ct, ctlen); derb_free(&algwrap);
    DerBuf seq; derb_begin(&seq); derb_put(&seq, 0x30, body.d, body.n); derb_free(&body);
    free(ct);
    *out = seq.d; *outn = seq.n;
    return 1;
}
static int ncok_pbes2_decrypt_der(VM *vm, const unsigned char *der, size_t dn, Value passv, unsigned char **plain, size_t *plen) {
    static const unsigned char pbes2_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x05,0x0d};
    static const unsigned char pbkdf2_oid[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x05,0x0c};
    static const unsigned char prf1[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x02,0x07};
    static const unsigned char prf256[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x02,0x09};
    static const unsigned char prf384[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x02,0x0a};
    static const unsigned char prf512[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x02,0x0b};
    const unsigned char *q = der, *e = der + dn; int t; const unsigned char *seq; size_t sl;
    if (!der_next(&q, e, &t, &seq, &sl) || t != 0x30) return -1;
    const unsigned char *p = seq, *pe = seq + sl;
    const unsigned char *alg, *ct; size_t algl, ctl;
    if (!der_next(&p, pe, &t, &alg, &algl) || t != 0x30) return -1;
    if (!der_next(&p, pe, &t, &ct, &ctl) || t != 0x04) return -1;
    const unsigned char *ap = alg, *ae = alg + algl;
    const unsigned char *oid; size_t ol;
    if (!der_next(&ap, ae, &t, &oid, &ol) || t != 0x06) return -1;
    if (!(ol == sizeof(pbes2_oid) && memcmp(oid, pbes2_oid, ol) == 0)) return -1;
    const unsigned char *pars, *kdf, *enc; size_t parsl, kdfl, encl;
    if (!der_next(&ap, ae, &t, &pars, &parsl) || t != 0x30) return -1;
    const unsigned char *pp = pars, *ppe = pars + parsl;
    if (!der_next(&pp, ppe, &t, &kdf, &kdfl) || t != 0x30) return -1;
    if (!der_next(&pp, ppe, &t, &enc, &encl) || t != 0x30) return -1;
    /* key derivation */
    const unsigned char *kp = kdf, *ke = kdf + kdfl;
    if (!der_next(&kp, ke, &t, &oid, &ol) || t != 0x06) return -1;
    if (!(ol == sizeof(pbkdf2_oid) && memcmp(oid, pbkdf2_oid, ol) == 0)) return -1;
    const unsigned char *kpars; size_t kparsl;
    if (!der_next(&kp, ke, &t, &kpars, &kparsl) || t != 0x30) return -1;
    const unsigned char *salt = NULL; size_t saltl = 0;
    int iters = 0, prf = 0, keybits_opt = 0;
    const unsigned char *kq = kpars, *kqe = kpars + kparsl;
    while (kq < kqe) {
        const unsigned char *v; size_t l;
        if (!der_next(&kq, kqe, &t, &v, &l)) break;
        if (t == 0x04) { salt = v; saltl = l; }
        else if (t == 0x02) {
            unsigned long x = 0;
            for (size_t i = 0; i < l; i++) x = (x << 8) | v[i];
            if (!iters) iters = (int)x; else keybits_opt = (int)x;
        } else if (t == 0x30) {
            const unsigned char *z = v, *ze = v + l; int t2; const unsigned char *po; size_t pol;
            if (der_next(&z, ze, &t2, &po, &pol) && t2 == 0x06) {
                if (pol == sizeof(prf1) && memcmp(po, prf1, pol) == 0) prf = 0;
                else if (pol == sizeof(prf256) && memcmp(po, prf256, pol) == 0) prf = 1;
                else if (pol == sizeof(prf384) && memcmp(po, prf384, pol) == 0) prf = 2;
                else if (pol == sizeof(prf512) && memcmp(po, prf512, pol) == 0) prf = 3;
            }
        }
    }
    /* encryption scheme */
    const unsigned char *ep = enc, *ee = enc + encl;
    if (!der_next(&ep, ee, &t, &oid, &ol) || t != 0x06) return -1;
    int keylen = 0;
    if (!ncok_cipher_from_oid(oid, ol, &keylen)) {
        modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Unsupported encrypted private key cipher");
        return -1;
    }
    const unsigned char *iv; size_t ivl;
    if (!der_next(&ep, ee, &t, &iv, &ivl) || t != 0x04 || ivl != 16) return -1;
    if (!salt || iters <= 0) return -1;
    if (keybits_opt > 0 && keybits_opt / 8 <= 32) keylen = keybits_opt / 8;
    if (passv.t == V_UNDEF || passv.t == V_NULL) return -2;
    unsigned char *pass = NULL; size_t passl = 0;
    if (!ncok_pass_bytes(vm, passv, &pass, &passl)) return -1;
    unsigned char key[32];
    crypto_pbkdf2(prf, pass, passl, salt, saltl, iters, key, (size_t)keylen);
    free(pass);
    const char *en = NULL, *em = NULL; size_t outn = 0;
    unsigned char *out = crypto_aes_cbc_run(key, (size_t)keylen, iv, ct, ctl, 1, 1, &outn, &en, &em);
    if (!out) return -3;
    *plain = out; *plen = outn;
    return 1;
}
static int ncok_pbes2_decrypt_pem_der(VM *vm, const unsigned char *der, size_t dn, Value passv, unsigned char **plain, size_t *plen) {
    return ncok_pbes2_decrypt_der(vm, der, dn, passv, plain, plen);
}
static int ncok_export_encrypted_pem_value(VM *vm, Obj *key, const char *type, const char *kind,
                                           const char *cipher, Value passv,
                                           const unsigned char *der, size_t dn, Value *out) {
    (void)key; (void)kind;
    NcokCipher ci;
    if (!ncok_cipher_info(cipher, &ci)) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_UNKNOWN_CIPHER", "Unknown cipher");
        return 0;
    }
    unsigned char *pass = NULL; size_t passl = 0;
    if (!ncok_pass_bytes(vm, passv, &pass, &passl)) return 0;
    if (!strcmp(type, "pkcs8")) {
        unsigned char *enc = NULL; size_t en = 0;
        if (!ncok_pbes2_encrypt_der(vm, der, dn, pass, passl, &ci, &enc, &en)) {
            free(pass);
            modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Failed to encrypt private key");
            return 0;
        }
        free(pass);
        *out = ncok_pem_encode(vm, "ENCRYPTED PRIVATE KEY", enc, en);
        free(enc);
        return 1;
    }
    if (!strcmp(type, "pkcs1") || !strcmp(type, "sec1")) {
        const char *label = !strcmp(type, "pkcs1") ? "RSA PRIVATE KEY" : "EC PRIVATE KEY";
        unsigned char iv[16], k[32];
        crypto_random_bytes(iv, 16);
        ncok_evp_bytes_to_key_md5(pass, passl, iv, k, (size_t)ci.keylen);
        free(pass);
        const char *en = NULL, *em = NULL; size_t ctl = 0;
        unsigned char *ct = crypto_aes_cbc_run(k, (size_t)ci.keylen, iv, der, dn, 0, 1, &ctl, &en, &em);
        if (!ct) {
            modn_throw_code(vm, "Error", "ERR_OSSL_UNSUPPORTED", "Failed to encrypt private key");
            return 0;
        }
        Buf b; buf_init(&b);
        modb_b64_encode(ct, (int)ctl, 0, 1, &b);
        char *b64 = buf_take(&b);
        free(ct);
        size_t ilen = b64 ? strlen(b64) : 0;
        size_t cap = ilen + ilen / 64 + 320;
        char *buf = (char *)malloc(cap);
        size_t pos = 0;
        pos += (size_t)snprintf(buf + pos, cap - pos, "-----BEGIN %s-----\n", label);
        pos += (size_t)snprintf(buf + pos, cap - pos, "Proc-Type: 4,ENCRYPTED\nDEK-Info: %s,", ci.name);
        for (int i = 0; i < 16; i++) pos += (size_t)snprintf(buf + pos, cap - pos, "%02X", iv[i]);
        buf[pos++] = '\n'; buf[pos++] = '\n';
        for (size_t i = 0; i < ilen; i += 64) {
            size_t take = ilen - i < 64 ? ilen - i : 64;
            memcpy(buf + pos, b64 + i, take); pos += take;
            buf[pos++] = '\n';
        }
        pos += (size_t)snprintf(buf + pos, cap - pos, "-----END %s-----\n", label);
        buf[pos] = 0;
        free(b64);
        *out = v_str(buf);
        free(buf);
        return 1;
    }
    free(pass);
    modn_throw_code(vm, "Error", "ERR_CRYPTO_INCOMPATIBLE_KEY_OPTIONS", "Unsupported encrypted key export type");
    return 0;
}
/* Returns 1 encrypted+parsed, 0 not encrypted/not PEM, -1 malformed, -2 missing pass, -3 bad decrypt */
static int ncok_decrypt_encrypted_pem(VM *vm, const unsigned char *raw, size_t n, Value passv,
                                      unsigned char **der, size_t *dn, char **label, int *is_enc) {
    *is_enc = 0;
    if (!raw || n < 32) return 0;
    char *text = (char *)malloc(n + 1);
    memcpy(text, raw, n); text[n] = 0;
    char *beg = strstr(text, "-----BEGIN ");
    if (!beg) { free(text); return 0; }
    char *lbl = beg + 11;
    char *dashes = strstr(lbl, "-----");
    if (!dashes) { free(text); return 0; }
    size_t labl = (size_t)(dashes - lbl);
    char lbuf[128];
    if (labl >= sizeof(lbuf)) labl = sizeof(lbuf) - 1;
    memcpy(lbuf, lbl, labl); lbuf[labl] = 0;
    char *body = strstr(dashes + 5, "\n");
    if (!body) { free(text); return 0; }
    body++;
    char *end = strstr(body, "-----END ");
    if (!end) { free(text); return 0; }
    if (!strcmp(lbuf, "ENCRYPTED PRIVATE KEY")) {
        unsigned char *pder = NULL; size_t pdn = 0;
        if (!ncok_pem_body_decode(body, end, &pder, &pdn)) { free(text); return -1; }
        unsigned char *plain = NULL; size_t plen = 0;
        int r = ncok_pbes2_decrypt_pem_der(vm, pder, pdn, passv, &plain, &plen);
        free(pder); free(text);
        if (r == -2) return -2;
        if (r == -3) return -3;
        if (r != 1) return -1;
        char *lab0 = (char *)malloc(12); memcpy(lab0, "PRIVATE KEY", 12);
        *der = plain; *dn = plen; *label = lab0; *is_enc = 1;
        return 1;
    }
    /* legacy Proc-Type / DEK-Info encrypted PEM */
    char *pt = strstr(body, "Proc-Type:");
    if (!pt || pt > end) { free(text); return 0; }
    char *line_end = strchr(pt, '\n');
    if (!line_end || line_end > end) { free(text); return 0; }
    char *ptval = pt + 10;
    while (ptval < line_end && (*ptval == ' ' || *ptval == '\t')) ptval++;
    if (strncmp(ptval, "4,ENCRYPTED", 11) != 0 && strstr(ptval, "ENCRYPTED") == NULL) { free(text); return 0; }
    char *dek = strstr(pt, "DEK-Info:");
    if (!dek || dek > end) { free(text); return 0; }
    dek += 9;
    while (dek < end && (*dek == ' ' || *dek == '\t')) dek++;
    char *comma = strchr(dek, ',');
    if (!comma || comma > end) { free(text); return 0; }
    char cname[64]; size_t cnamelen = (size_t)(comma - dek);
    if (cnamelen >= sizeof(cname)) cnamelen = sizeof(cname) - 1;
    memcpy(cname, dek, cnamelen); cname[cnamelen] = 0;
    /* trim trailing spaces */
    while (cnamelen > 0 && (cname[cnamelen - 1] == ' ' || cname[cnamelen - 1] == '\t')) cname[--cnamelen] = 0;
    NcokCipher ci;
    if (!ncok_cipher_info(cname, &ci)) { free(text); return -1; }
    char *hex = comma + 1;
    unsigned char iv[32]; int ivn = 0;
    while (hex < end && ivn < ci.ivlen) {
        int hi = ncok_hex_nibble((unsigned char)hex[0]), lo = ncok_hex_nibble((unsigned char)hex[1]);
        if (hi < 0 || lo < 0) break;
        iv[ivn++] = (unsigned char)((hi << 4) | lo);
        hex += 2;
    }
    if (ivn != ci.ivlen) { free(text); return -1; }
    char *blank = strstr(line_end, "\n\n");
    if (!blank || blank > end) { free(text); return 0; }
    char *bstart = blank + 2;
    unsigned char *ct = NULL; size_t ctl = 0;
    if (!ncok_pem_body_decode(bstart, end, &ct, &ctl)) { free(text); return -1; }
    if (passv.t == V_UNDEF || passv.t == V_NULL) { free(ct); free(text); return -2; }
    unsigned char *pass = NULL; size_t passl = 0;
    if (!ncok_pass_bytes(vm, passv, &pass, &passl)) { free(ct); free(text); return -1; }
    unsigned char k[32];
    ncok_evp_bytes_to_key_md5(pass, passl, iv, k, (size_t)ci.keylen);
    free(pass);
    const char *en = NULL, *em = NULL; size_t outn = 0;
    unsigned char *plain = crypto_aes_cbc_run(k, (size_t)ci.keylen, iv, ct, ctl, 1, 1, &outn, &en, &em);
    free(ct);
    if (!plain) { free(text); return -3; }
    char *lab = (char *)malloc(labl + 1);
    memcpy(lab, lbuf, labl); lab[labl] = 0;
    free(text);
    *der = plain; *dn = outn; *label = lab; *is_enc = 1;
    return 1;
}

/* ---------------- KeyObject.prototype.toCryptoKey ---------------- */
static int ncok_alg_parts(VM *vm, Value al, char *name, size_t cap, Value *named_curve, Value *hashv) {
    if (al.t == V_STR && al.u.s) {
        snprintf(name, cap, "%s", al.u.s);
        if (named_curve) *named_curve = v_undef();
        if (hashv) *hashv = v_undef();
    } else if (al.t == V_OBJ && al.u.o) {
        char *ns = value_to_cstring(vm, get_property(vm, al, "name"));
        if (!ns) return 0;
        snprintf(name, cap, "%s", ns);
        free(ns);
        if (named_curve) *named_curve = get_property(vm, al, "namedCurve");
        if (hashv) *hashv = get_property(vm, al, "hash");
    } else return 0;
    ec_upper(name);
    return 1;
}
static int ncok_parse_usage_arg(VM *vm, Value uv, const char *const *allowed, int allow_empty, Value *out,
                                const char *label) {
    const char *en = NULL, *em = NULL;
    if (!crypto_parse_usages(vm, uv, allowed, allow_empty, out, &en, &em)) {
        char msg[256];
        snprintf(msg, sizeof(msg), "%s", em ? em : "Invalid key usages");
        if (strstr(msg, "Unsupported key usage") && label) {
            snprintf(msg, sizeof(msg), "Unsupported key usage for %s %s key",
                     !strncmp(label, "RSA", 3) ? "an" : "a", label);
        }
        if (en && !strcmp(en, "SyntaxError")) { vm_throw_dom_exception(vm, "SyntaxError", msg); return 0; }
        modn_throw_code(vm, en ? en : "TypeError", en && !strcmp(en, "TypeError") ? "ERR_INVALID_ARG_TYPE" : "ERR_INVALID_ARG_VALUE", msg);
        return 0;
    }
    return 1;
}
static Value ncok_to_crypto_key(VM *vm, Value thisv, int argc, Value *argv) {
    int ko = ncok_kind(vm, thisv);
    if (!ko) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"this\" value must be a KeyObject"); return v_undef(); }
    Value al = argc > 0 ? argv[0] : v_undef();
    int extractable = argc > 1 ? value_to_bool(argv[1]) : 0;
    Value usagesv = argc > 2 ? argv[2] : v_undef();
    if (al.t != V_OBJ && al.t != V_STR) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\" argument must be of type object or string");
        return v_undef();
    }
    char upname[64]; Value ncv = v_undef(), hv = v_undef();
    if (!ncok_alg_parts(vm, al, upname, sizeof(upname), &ncv, &hv)) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm.name\" property must be of type string");
        return v_undef();
    }
    if (ko == 3) {
        unsigned char *data = NULL; size_t dn = 0;
        if (!ncko_get_data(vm, thisv, &data, &dn)) return v_undef();
        if (!strcmp(upname, "HMAC")) {
            char canon[16];
            if (hv.t == V_UNDEF || hv.t == V_NULL) {
                free(data);
                modn_throw_code(vm, "TypeError", "ERR_MISSING_OPTION", "Failed to normalize algorithm: passed algorithm can not be converted to 'HmacImportParams' because 'hash' is required in 'HmacImportParams'.");
                return v_undef();
            }
            int hw = crypto_hash_from_value(vm, hv, canon);
            if (hw < 0) { free(data); modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Unrecognized algorithm name"); return v_undef(); }
            static const char *const use[] = {"sign", "verify", NULL};
            Value uv;
            if (!ncok_parse_usage_arg(vm, usagesv, use, 1, &uv, "HMAC")) { free(data); return v_undef(); }
            Obj *ck = crypto_new_key(vm, "secret", "HMAC", hw, (int)(dn * 8), data, dn, extractable, uv);
            free(data);
            return v_obj(ck);
        }
        if (!strcmp(upname, "AES-CBC") || !strcmp(upname, "AES-CTR") || !strcmp(upname, "AES-GCM") || !strcmp(upname, "AES-KW")) {
            if (dn != 16 && dn != 24 && dn != 32) {
                free(data);
                modn_throw_code(vm, "Error", "ERR_INVALID_ARG_VALUE", "Invalid key length");
                return v_undef();
            }
            static const char *const use[] = {"encrypt", "decrypt", "wrapKey", "unwrapKey", NULL};
            Value uv;
            if (!ncok_parse_usage_arg(vm, usagesv, use, 1, &uv, upname)) { free(data); return v_undef(); }
            const char *nm = !strcmp(upname, "AES-CBC") ? "AES-CBC" : !strcmp(upname, "AES-CTR") ? "AES-CTR" : !strcmp(upname, "AES-GCM") ? "AES-GCM" : "AES-KW";
            Obj *ck = crypto_new_key(vm, "secret", nm, -1, (int)(dn * 8), data, dn, extractable, uv);
            free(data);
            return v_obj(ck);
        }
        free(data);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Unrecognized algorithm name");
        return v_undef();
    }
    const char *ct = ncok_ctype(vm, thisv.u.o);
    int priv = ko == 2;
    if (!strcmp(ct, "rsa")) {
        int kind = !strcmp(upname, "RSASSA-PKCS1-V1_5") ? 0 : !strcmp(upname, "RSA-PSS") ? 1 : !strcmp(upname, "RSA-OAEP") ? 2 : -1;
        if (kind < 0) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Unrecognized algorithm name"); return v_undef(); }
        if (hv.t == V_UNDEF || hv.t == V_NULL) {
            modn_throw_code(vm, "TypeError", "ERR_MISSING_OPTION", "Failed to normalize algorithm: passed algorithm can not be converted to 'RsaHashedImportParams' because 'hash' is required in 'RsaHashedImportParams'.");
            return v_undef();
        }
        char canon[16]; int hw = crypto_hash_from_value(vm, hv, canon);
        if (hw < 0) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Unrecognized algorithm name"); return v_undef(); }
        static const char *const use_sign[] = {"sign", NULL};
        static const char *const use_verify[] = {"verify", NULL};
        static const char *const use_enc[] = {"encrypt", NULL};
        static const char *const use_dec[] = {"decrypt", NULL};
        const char *const *use = kind == 2 ? (priv ? use_dec : use_enc) : (priv ? use_sign : use_verify);
        const char *label = kind == 0 ? "RSASSA-PKCS1-v1_5" : kind == 1 ? "RSA-PSS" : "RSA-OAEP";
        Value uv;
        if (!ncok_parse_usage_arg(vm, usagesv, use, priv ? 0 : 1, &uv, label)) return v_undef();
        RBig N, E, D, P, Q, DP, DQ, QI;
        if (!rsa_big_prop(thisv.u.o, "__rsa_n", &N, NULL) || !rsa_big_prop(thisv.u.o, "__rsa_e", &E, NULL)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid RSA key");
            return v_undef();
        }
        if (priv && (!rsa_big_prop(thisv.u.o, "__rsa_d", &D, NULL) || !rsa_big_prop(thisv.u.o, "__rsa_p", &P, NULL)
            || !rsa_big_prop(thisv.u.o, "__rsa_q", &Q, NULL) || !rsa_big_prop(thisv.u.o, "__rsa_dp", &DP, NULL)
            || !rsa_big_prop(thisv.u.o, "__rsa_dq", &DQ, NULL) || !rsa_big_prop(thisv.u.o, "__rsa_qi", &QI, NULL))) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid RSA private key");
            return v_undef();
        }
        int bits = rb_bitlen(&N);
        Obj *ck = rsa_build_key(vm, kind, hw, priv, extractable, uv, bits, &N, &E, &D, &P, &Q, &DP, &DQ, &QI);
        return v_obj(ck);
    }
    if (!strcmp(ct, "rsa-pss")) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid key type");
        return v_undef();
    }
    if (!strcmp(ct, "ec")) {
        int kind = !strcmp(upname, "ECDSA") ? 1 : !strcmp(upname, "ECDH") ? 2 : -1;
        if (kind < 0) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Unrecognized algorithm name"); return v_undef(); }
        char *cname = value_to_cstring(vm, ncv);
        if (!cname) { modn_throw_code(vm, "TypeError", "ERR_MISSING_OPTION", "Failed to normalize algorithm: 'namedCurve' is required"); return v_undef(); }
        int cid = ec_curve_id(cname);
        free(cname);
        if (cid < 0) { vm_throw_dom_exception(vm, "NotSupportedError", "Unrecognized namedCurve"); return v_undef(); }
        Value cv = obj_get(thisv.u.o, "__ec_curve");
        int kcid = (cv.t == V_STR && cv.u.s) ? ec_curve_id(cv.u.s) : -1;
        if (kcid != cid) { modn_throw_code(vm, "Error", "ERR_INVALID_ARG_VALUE", "Key algorithm mismatch"); return v_undef(); }
        static const char *const use_sign[] = {"sign", NULL};
        static const char *const use_verify[] = {"verify", NULL};
        static const char *const use_derive[] = {"deriveKey", "deriveBits", NULL};
        static const char *const use_none[] = {NULL};
        const char *const *use = kind == 1 ? (priv ? use_sign : use_verify) : (priv ? use_derive : use_none);
        Value uv;
        if (!ncok_parse_usage_arg(vm, usagesv, use, priv ? 0 : 1, &uv, kind == 1 ? "ECDSA" : "ECDH")) return v_undef();
        int bytes = ec_specs[cid].bytes;
        unsigned char x[128], y[128], d[128];
        if (!ncok_get_fixed(thisv.u.o, "__ec_x", x, (size_t)bytes) || !ncok_get_fixed(thisv.u.o, "__ec_y", y, (size_t)bytes)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid EC key");
            return v_undef();
        }
        if (priv && !ncok_get_fixed(thisv.u.o, "__ec_d", d, (size_t)bytes)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid EC private key");
            return v_undef();
        }
        Obj *ck = ec_make_key(vm, kind, cid, priv, extractable, uv, priv ? d : NULL, x, y, NULL);
        return v_obj(ck);
    }
    if (!strcmp(ct, "ed25519")) {
        if (strcmp(upname, "ED25519")) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Unrecognized algorithm name"); return v_undef(); }
        static const char *const use_sign[] = {"sign", NULL};
        static const char *const use_verify[] = {"verify", NULL};
        Value uv;
        if (!ncok_parse_usage_arg(vm, usagesv, priv ? use_sign : use_verify, priv ? 0 : 1, &uv, "Ed25519")) return v_undef();
        unsigned char pub[32], seed[32];
        if (!ncok_get_fixed(thisv.u.o, "__ed_x", pub, 32)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid Ed25519 key");
            return v_undef();
        }
        if (priv && !ncok_get_fixed(thisv.u.o, "__ed_d", seed, 32)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid Ed25519 private key");
            return v_undef();
        }
        Obj *ck = ed_make_key(vm, priv, extractable, uv, priv ? seed : NULL, pub);
        return v_obj(ck);
    }
    if (!strcmp(ct, "x25519")) {
        if (strcmp(upname, "X25519")) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid key type"); return v_undef(); }
        static const char *const use_derive[] = {"deriveKey", "deriveBits", NULL};
        static const char *const use_none[] = {NULL};
        Value uv;
        if (!ncok_parse_usage_arg(vm, usagesv, priv ? use_derive : use_none, priv ? 0 : 1, &uv, "X25519")) return v_undef();
        unsigned char pub[32], seed[32];
        if (!ncok_get_fixed(thisv.u.o, "__x", pub, 32)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid X25519 key");
            return v_undef();
        }
        if (priv && !ncok_get_fixed(thisv.u.o, "__d", seed, 32)) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid X25519 private key");
            return v_undef();
        }
        Obj *ck = x25519_make_key(vm, priv, extractable, uv, pub, priv ? seed : NULL);
        return v_obj(ck);
    }
    modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE", "Invalid key type");
    return v_undef();
}
