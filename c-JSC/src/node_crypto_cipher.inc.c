/* c-JSC Node compatibility: AES symmetric ciphers (ECB/CBC/CTR/CFB/OFB/GCM)
 * with createCipheriv/createDecipheriv and Cipher/Decipher style objects.
 * Pure C99, no external libraries. */

typedef struct {
    unsigned char rk[240];
    int nr;
} CmAes;

static const unsigned char cm_aes_sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};
static unsigned char cm_aes_rsbox[256];
static int cm_aes_rsbox_ready = 0;
static void cm_aes_init_rsbox(void) {
    if (cm_aes_rsbox_ready) return;
    for (int i = 0; i < 256; i++) cm_aes_rsbox[cm_aes_sbox[i]] = (unsigned char)i;
    cm_aes_rsbox_ready = 1;
}
static unsigned char cm_aes_xtime(unsigned char x) {
    return (unsigned char)((x << 1) ^ ((x & 0x80) ? 0x1b : 0));
}
static unsigned char cm_aes_mul(unsigned char a, unsigned char b) {
    unsigned char r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = cm_aes_xtime(a);
        b >>= 1;
    }
    return r;
}
static void cm_aes_expand(CmAes *c, const unsigned char *key, int keylen) {
    static const unsigned char rcon[11] = {0x00,0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36};
    int nk = keylen / 4;
    int nr = nk + 6;
    int total = 4 * (nr + 1);
    unsigned char *w = c->rk;
    c->nr = nr;
    memcpy(w, key, (size_t)keylen);
    for (int i = nk; i < total; i++) {
        unsigned char t[4];
        memcpy(t, w + (i - 1) * 4, 4);
        if (i % nk == 0) {
            unsigned char tmp = t[0];
            t[0] = cm_aes_sbox[t[1]] ^ rcon[i / nk];
            t[1] = cm_aes_sbox[t[2]];
            t[2] = cm_aes_sbox[t[3]];
            t[3] = cm_aes_sbox[tmp];
        } else if (nk > 6 && i % nk == 4) {
            t[0] = cm_aes_sbox[t[0]]; t[1] = cm_aes_sbox[t[1]];
            t[2] = cm_aes_sbox[t[2]]; t[3] = cm_aes_sbox[t[3]];
        }
        for (int j = 0; j < 4; j++) w[i * 4 + j] = (unsigned char)(w[(i - nk) * 4 + j] ^ t[j]);
    }
    cm_aes_init_rsbox();
}
static void cm_aes_add_rk(unsigned char s[16], const unsigned char *rk) {
    for (int i = 0; i < 16; i++) s[i] ^= rk[i];
}
static void cm_aes_encrypt(const CmAes *c, const unsigned char in[16], unsigned char out[16]) {
    unsigned char s[16], t[16];
    memcpy(s, in, 16);
    cm_aes_add_rk(s, c->rk);
    for (int r = 1; r <= c->nr; r++) {
        for (int i = 0; i < 16; i++) s[i] = cm_aes_sbox[s[i]];
        /* ShiftRows: state is column-major, row r shifted left by r */
        for (int row = 0; row < 4; row++)
            for (int col = 0; col < 4; col++)
                t[row + 4 * col] = s[row + 4 * ((col + row) & 3)];
        if (r != c->nr) {
            for (int col = 0; col < 4; col++) {
                unsigned char a0 = t[4*col], a1 = t[4*col+1], a2 = t[4*col+2], a3 = t[4*col+3];
                unsigned char x = (unsigned char)(a0 ^ a1 ^ a2 ^ a3);
                s[4*col+0] = (unsigned char)(a0 ^ x ^ cm_aes_xtime((unsigned char)(a0 ^ a1)));
                s[4*col+1] = (unsigned char)(a1 ^ x ^ cm_aes_xtime((unsigned char)(a1 ^ a2)));
                s[4*col+2] = (unsigned char)(a2 ^ x ^ cm_aes_xtime((unsigned char)(a2 ^ a3)));
                s[4*col+3] = (unsigned char)(a3 ^ x ^ cm_aes_xtime((unsigned char)(a3 ^ a0)));
            }
        } else memcpy(s, t, 16);
        cm_aes_add_rk(s, c->rk + 16 * r);
    }
    memcpy(out, s, 16);
}
static void cm_aes_decrypt(const CmAes *c, const unsigned char in[16], unsigned char out[16]) {
    unsigned char s[16], t[16];
    memcpy(s, in, 16);
    cm_aes_add_rk(s, c->rk + 16 * c->nr);
    for (int r = c->nr - 1; r >= 0; r--) {
        for (int row = 0; row < 4; row++)
            for (int col = 0; col < 4; col++)
                t[row + 4 * ((col + row) & 3)] = s[row + 4 * col];
        for (int i = 0; i < 16; i++) s[i] = cm_aes_rsbox[t[i]];
        cm_aes_add_rk(s, c->rk + 16 * r);
        if (r != 0) {
            for (int col = 0; col < 4; col++) {
                unsigned char y0 = s[4*col], y1 = s[4*col+1], y2 = s[4*col+2], y3 = s[4*col+3];
                /* inverse mix columns using standard constants */
                t[4*col+0] = (unsigned char)(cm_aes_mul(y0,14) ^ cm_aes_mul(y1,11) ^ cm_aes_mul(y2,13) ^ cm_aes_mul(y3,9));
                t[4*col+1] = (unsigned char)(cm_aes_mul(y0,9)  ^ cm_aes_mul(y1,14) ^ cm_aes_mul(y2,11) ^ cm_aes_mul(y3,13));
                t[4*col+2] = (unsigned char)(cm_aes_mul(y0,13) ^ cm_aes_mul(y1,9)  ^ cm_aes_mul(y2,14) ^ cm_aes_mul(y3,11));
                t[4*col+3] = (unsigned char)(cm_aes_mul(y0,11) ^ cm_aes_mul(y1,13) ^ cm_aes_mul(y2,9)  ^ cm_aes_mul(y3,14));
            }
            memcpy(s, t, 16);
        }
    }
    memcpy(out, s, 16);
}

enum { CMC_MODE_ECB = 0, CMC_MODE_CBC = 1, CMC_MODE_CTR = 2, CMC_MODE_GCM = 3, CMC_MODE_CFB = 4, CMC_MODE_OFB = 5 };

typedef struct {
    int enc;
    int mode;
    int keybits;
    int keylen;
    int ivlen;
    CmAes aes;
    unsigned char iv[16];
    unsigned char buf[16];
    int buflen;
    int pad;
    int final_done;
    unsigned char last_block[16];
    int have_last;
    /* stream modes */
    unsigned char ctr_block[16];
    unsigned char ks[16];
    int ks_pos;
    unsigned char fb[16];
    /* GCM state */
    unsigned char gh_h[16];
    unsigned char gh_y[16];
    unsigned char gcm_j0[16];
    unsigned char gcm_tag[16];
    unsigned char gcm_exp[16];
    int gcm_tag_len;
    int gcm_started;
    int gcm_aad_done;
    int gcm_has_expected;
    int gcm_has_tag;
    unsigned char aad_part[16];
    int aad_plen;
    uint64_t aad_len;
    unsigned char ct_part[16];
    int ct_plen;
    uint64_t ct_len;
} CmCipher;

static CmCipher **g_cm_ciphers = NULL;
static int g_cm_ciphers_n = 0, g_cm_ciphers_cap = 0;
static int cm_cipher_register(CmCipher *st) {
    if (g_cm_ciphers_n >= g_cm_ciphers_cap) {
        int nc = g_cm_ciphers_cap ? g_cm_ciphers_cap * 2 : 16;
        g_cm_ciphers = (CmCipher **)xrealloc(g_cm_ciphers, (size_t)nc * sizeof(CmCipher *));
        g_cm_ciphers_cap = nc;
    }
    g_cm_ciphers[g_cm_ciphers_n] = st;
    return g_cm_ciphers_n++;
}
static CmCipher *cm_cipher_of(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return NULL;
    Value idv = get_property(vm, thisv, "\001_cmcid");
    if (vm_stopped(vm) || idv.t != V_NUM) return NULL;
    int id = (int)idv.u.n;
    if (id < 0 || id >= g_cm_ciphers_n) return NULL;
    return g_cm_ciphers[id];
}

/* ---- GF(2^128) GHASH ---- */
static void cm_ghash_mul(unsigned char y[16], const unsigned char h[16]) {
    uint64_t z0 = 0, z1 = 0;
    uint64_t v0 = 0, v1 = 0;
    for (int i = 0; i < 8; i++) {
        v0 = (v0 << 8) | h[i];
        v1 = (v1 << 8) | h[i + 8];
    }
    for (int i = 0; i < 128; i++) {
        if ((y[i >> 3] >> (7 - (i & 7))) & 1) { z0 ^= v0; z1 ^= v1; }
        int lsb = (int)(v1 & 1ULL);
        v1 = (v1 >> 1) | ((v0 & 1ULL) << 63);
        v0 >>= 1;
        if (lsb) v0 ^= 0xe100000000000000ULL;
    }
    for (int i = 0; i < 8; i++) {
        y[i] = (unsigned char)(z0 >> (56 - 8 * i));
        y[i + 8] = (unsigned char)(z1 >> (56 - 8 * i));
    }
}
static void cm_ghash_block(CmCipher *st, const unsigned char block[16]) {
    for (int i = 0; i < 16; i++) st->gh_y[i] ^= block[i];
    cm_ghash_mul(st->gh_y, st->gh_h);
}
static void cm_ghash_stream(CmCipher *st, unsigned char part[16], int *plen, const unsigned char *p, size_t n) {
    size_t i = 0;
    while (i < n) {
        size_t take = 16 - (size_t)*plen;
        if (take > n - i) take = n - i;
        memcpy(part + *plen, p + i, take);
        *plen += (int)take;
        i += take;
        if (*plen == 16) { cm_ghash_block(st, part); *plen = 0; }
    }
}
static void cm_ghash_pad(CmCipher *st, unsigned char part[16], int *plen) {
    if (*plen > 0) {
        memset(part + *plen, 0, (size_t)(16 - *plen));
        cm_ghash_block(st, part);
        *plen = 0;
    }
}
static void cm_gcm_inc32(unsigned char ctr[16]) {
    uint32_t c = ((uint32_t)ctr[12] << 24) | ((uint32_t)ctr[13] << 16) | ((uint32_t)ctr[14] << 8) | ctr[15];
    c++;
    ctr[12] = (unsigned char)(c >> 24); ctr[13] = (unsigned char)(c >> 16);
    ctr[14] = (unsigned char)(c >> 8); ctr[15] = (unsigned char)c;
}
static void cm_gcm_refill_ks(CmCipher *st) {
    cm_gcm_inc32(st->ctr_block);
    cm_aes_encrypt(&st->aes, st->ctr_block, st->ks);
    st->ks_pos = 0;
}

static void cm_cipher_init_state(CmCipher *st, const CmAes *aes, const unsigned char *key, int keylen,
                                 int mode, int enc, const unsigned char *iv, int ivlen) {
    memset(st, 0, sizeof(*st));
    st->enc = enc; st->mode = mode; st->keylen = keylen; st->keybits = keylen * 8;
    st->aes = *aes; st->pad = 1;
    st->ivlen = ivlen;
    if (mode == CMC_MODE_ECB) return;
    if (mode == CMC_MODE_GCM) {
        unsigned char zero[16]; memset(zero, 0, sizeof(zero));
        unsigned char h[16]; cm_aes_encrypt(&st->aes, zero, h);
        memcpy(st->gh_h, h, 16);
        memset(st->gh_y, 0, 16);
        if (ivlen == 12) {
            memcpy(st->gcm_j0, iv, 12);
            st->gcm_j0[12] = 0; st->gcm_j0[13] = 0; st->gcm_j0[14] = 0; st->gcm_j0[15] = 1;
        } else {
            unsigned char part[16]; int plen = 0;
            cm_ghash_stream(st, part, &plen, iv, (size_t)ivlen);
            cm_ghash_pad(st, part, &plen);
            unsigned char lb[16]; memset(lb, 0, sizeof(lb));
            uint64_t bits = (uint64_t)ivlen * 8ULL;
            for (int i = 0; i < 8; i++) lb[15 - i] = (unsigned char)(bits >> (8 * i));
            cm_ghash_block(st, lb);
            memcpy(st->gcm_j0, st->gh_y, 16);
            memset(st->gh_y, 0, 16);
        }
        memcpy(st->ctr_block, st->gcm_j0, 16);
        st->ks_pos = 16;
        return;
    }
    memcpy(st->iv, iv, 16);
    if (mode == CMC_MODE_CTR || mode == CMC_MODE_CFB || mode == CMC_MODE_OFB) {
        memcpy(st->fb, iv, 16);
        memcpy(st->ctr_block, iv, 16);
        st->ks_pos = 16;
    }
}

static void cm_cipher_block(CmCipher *st, const unsigned char in[16], unsigned char out[16]) {
    if (st->enc) {
        if (st->mode == CMC_MODE_CBC) {
            unsigned char x[16];
            for (int i = 0; i < 16; i++) x[i] = (unsigned char)(in[i] ^ st->iv[i]);
            cm_aes_encrypt(&st->aes, x, out);
            memcpy(st->iv, out, 16);
        } else {
            cm_aes_encrypt(&st->aes, in, out);
        }
    } else {
        if (st->mode == CMC_MODE_CBC) {
            unsigned char x[16];
            cm_aes_decrypt(&st->aes, in, x);
            for (int i = 0; i < 16; i++) out[i] = (unsigned char)(x[i] ^ st->iv[i]);
            memcpy(st->iv, in, 16);
        } else {
            cm_aes_decrypt(&st->aes, in, out);
        }
    }
}

static void cm_cipher_refill_stream(CmCipher *st) {
    if (st->mode == CMC_MODE_CTR) {
        cm_aes_encrypt(&st->aes, st->ctr_block, st->ks);
        /* increment 128-bit big-endian counter */
        for (int i = 15; i >= 0; i--) {
            if (++st->ctr_block[i] != 0) break;
        }
        st->ks_pos = 0;
    } else if (st->mode == CMC_MODE_CFB) {
        cm_aes_encrypt(&st->aes, st->fb, st->ks);
        st->ks_pos = 0;
    } else if (st->mode == CMC_MODE_OFB) {
        cm_aes_encrypt(&st->aes, st->fb, st->ks);
        memcpy(st->fb, st->ks, 16);
        st->ks_pos = 0;
    }
}

static void cm_cipher_stream_data(CmCipher *st, const unsigned char *in, size_t n, Buf *out, int feed_cfb_feedback) {
    for (size_t i = 0; i < n; i++) {
        if (st->ks_pos == 16) cm_cipher_refill_stream(st);
        unsigned char o = (unsigned char)(in[i] ^ st->ks[st->ks_pos]);
        if (st->mode == CMC_MODE_CFB) {
            if (feed_cfb_feedback) st->fb[st->ks_pos] = st->enc ? o : in[i];
            else st->fb[st->ks_pos] = o; /* decrypt feedback uses ciphertext input */
            if (!st->enc) st->fb[st->ks_pos] = in[i];
        }
        buf_putc(out, (char)o);
        st->ks_pos++;
    }
}

static void cm_gcm_process(CmCipher *st, const unsigned char *in, size_t n, Buf *out) {
    for (size_t i = 0; i < n; i++) {
        if (st->ks_pos == 16) cm_gcm_refill_ks(st);
        unsigned char o = (unsigned char)(in[i] ^ st->ks[st->ks_pos]);
        buf_putc(out, (char)o);
        st->ks_pos++;
    }
    if (st->enc) {
        /* GHASH ciphertext output */
        const unsigned char *ct = (const unsigned char *)out->data + (out->len - (int)n);
        cm_ghash_stream(st, st->ct_part, &st->ct_plen, ct, n);
    } else {
        cm_ghash_stream(st, st->ct_part, &st->ct_plen, in, n);
    }
    st->ct_len += (uint64_t)n;
}

static void cm_gcm_compute_tag(CmCipher *st, unsigned char tag[16]) {
    cm_ghash_pad(st, st->ct_part, &st->ct_plen);
    unsigned char lb[16];
    uint64_t abits = st->aad_len * 8ULL, cbits = st->ct_len * 8ULL;
    for (int i = 0; i < 8; i++) {
        lb[7 - i] = (unsigned char)(abits >> (8 * i));
        lb[15 - i] = (unsigned char)(cbits >> (8 * i));
    }
    cm_ghash_block(st, lb);
    unsigned char ek[16];
    cm_aes_encrypt(&st->aes, st->gcm_j0, ek);
    for (int i = 0; i < 16; i++) tag[i] = (unsigned char)(ek[i] ^ st->gh_y[i]);
}

/* ---- argument/error helpers ---- */
static int cm_cipher_parse_alg(const char *alg, int *bits, int *mode, char *canon, size_t cap) {
    if (!alg) return 0;
    char b[64]; size_t k = 0;
    for (const char *p = alg; *p && k + 1 < sizeof(b); p++) b[k++] = (char)tolower((unsigned char)*p);
    b[k] = 0;
    int kb = 0;
    const char *r = NULL;
    if (!strncmp(b, "aes-", 4)) r = b + 4;
    else if (!strncmp(b, "aes", 3)) r = b + 3;
    else return 0;
    if (!strncmp(r, "128", 3)) { kb = 128; r += 3; }
    else if (!strncmp(r, "192", 3)) { kb = 192; r += 3; }
    else if (!strncmp(r, "256", 3)) { kb = 256; r += 3; }
    else return 0;
    if (*r == '-') r++;
    int md = -1;
    if (!strcmp(r, "cbc")) md = CMC_MODE_CBC;
    else if (!strcmp(r, "ctr")) md = CMC_MODE_CTR;
    else if (!strcmp(r, "gcm")) md = CMC_MODE_GCM;
    else if (!strcmp(r, "ecb")) md = CMC_MODE_ECB;
    else if (!strcmp(r, "cfb")) md = CMC_MODE_CFB;
    else if (!strcmp(r, "ofb")) md = CMC_MODE_OFB;
    else return 0;
    *bits = kb; *mode = md;
    if (canon) snprintf(canon, cap, "aes-%d-%s", kb, r);
    return 1;
}

static int cm_cipher_get_bytes(VM *vm, int argc, Value *argv, int idx, unsigned char **out, size_t *outlen) {
    *out = NULL; *outlen = 0;
    if (idx >= argc || argv[idx].t == V_UNDEF || argv[idx].t == V_NULL) {
        vm_throw_type(vm, "The \"key\" argument must be of type string or an instance of Buffer, TypedArray, or DataView");
        return 0;
    }
    if (!node_crypto_bytes(vm, argv[idx], v_undef(), out, outlen)) return 0;
    return 1;
}
static Value cm_cipher_output_value(VM *vm, const unsigned char *p, size_t n, const char *encname) {
    if (encname && *encname) {
        int enc = modb_enc_id(encname);
        if (!enc) {
            char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", encname);
            vm_throw_type(vm, msg);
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

static Obj *cm_cipher_proto_obj(VM *vm) {
    Value pv = env_get(vm->global, "\001_cmcipher_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    modn_def(p, "update", 13210);
    modn_def(p, "final", 13211);
    modn_def(p, "setAutoPadding", 13212);
    modn_def(p, "setAAD", 13213);
    modn_def(p, "getAuthTag", 13214);
    modn_def(p, "setAuthTag", 13215);
    env_define(vm->global, "\001_cmcipher_proto", v_obj(p));
    return p;
}

static Value cm_cipher_create(VM *vm, int argc, Value *argv, int enc) {
    if (argc < 2) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\", \"key\", and \"iv\" arguments are required");
        return v_undef();
    }
    if (argv[0].t != V_STR) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\" argument must be of type string");
        return v_undef();
    }
    int bits = 0, mode = 0; char canon[64];
    if (!cm_cipher_parse_alg(argv[0].u.s, &bits, &mode, canon, sizeof(canon))) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_UNKNOWN_CIPHER", "Unknown cipher");
        return v_undef();
    }
    unsigned char *key = NULL; size_t kn = 0;
    if (argc < 2 || argv[1].t == V_UNDEF || argv[1].t == V_NULL) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"key\" argument must be of type string or an instance of Buffer, TypedArray, or DataView");
        return v_undef();
    }
    if (!node_crypto_bytes(vm, argv[1], v_undef(), &key, &kn)) return v_undef();
    if ((int)kn != bits / 8) {
        free(key);
        modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_KEYLEN", "Invalid key length");
        return v_undef();
    }
    unsigned char iv[64]; memset(iv, 0, sizeof(iv));
    int ivlen = 0;
    if (mode != CMC_MODE_ECB) {
        unsigned char *ivp = NULL; size_t ivn = 0;
        if (argc < 3 || argv[2].t == V_UNDEF || argv[2].t == V_NULL) {
            free(key);
            modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_IV", "Invalid initialization vector");
            return v_undef();
        }
        if (!node_crypto_bytes(vm, argv[2], v_undef(), &ivp, &ivn)) { free(key); return v_undef(); }
        if (mode == CMC_MODE_GCM) {
            if (ivn < 1 || ivn > 64) {
                free(key); free(ivp);
                modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_IV", "Invalid initialization vector");
                return v_undef();
            }
        } else if (ivn != 16) {
            free(key); free(ivp);
            modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_IV", "Invalid initialization vector");
            return v_undef();
        }
        memcpy(iv, ivp, ivn); ivlen = (int)ivn;
        free(ivp);
    }
    int tag_len = 16;
    if (mode == CMC_MODE_GCM && argc > 3 && argv[3].t == V_OBJ && argv[3].u.o) {
        Value tv = get_property(vm, argv[3], "authTagLength");
        if (!vm_stopped(vm) && tv.t != V_UNDEF) {
            double d = value_to_number(tv);
            if (!isfinite(d) || floor(d) != d || d < 4 || d > 16) {
                free(key);
                modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"authTagLength\" is out of range.");
                return v_undef();
            }
            tag_len = (int)d;
        }
    }
    CmAes aes; cm_aes_expand(&aes, key, (int)kn);
    CmCipher *st = (CmCipher *)xmalloc(sizeof(CmCipher));
    cm_cipher_init_state(st, &aes, key, (int)kn, mode, enc, iv, ivlen);
    st->gcm_tag_len = tag_len;
    free(key);
    int id = cm_cipher_register(st);
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = cm_cipher_proto_obj(vm);
    ncleg_attach_cipher_proto(vm, o, enc);
    obj_set(o, "\001_cmcid", v_num(id));
    obj_set(o, "\001_cmcipher_mode", v_str(canon));
    return v_obj(o);
}

static Value cm_cipher_update(VM *vm, CmCipher *st, int argc, Value *argv) {
    if (st->final_done) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_STATE", "Cipher already finalized");
        return v_undef();
    }
    int in_enc = MODB_ENC_UTF8;
    const char *out_enc = NULL;
    if (argc < 1) {
        vm_throw_type(vm, "The \"data\" argument must be of type string or an instance of Buffer, TypedArray, or DataView");
        return v_undef();
    }
    if (argv[0].t == V_STR) {
        if (argc > 1 && argv[1].t == V_STR && argv[1].u.s && *argv[1].u.s) {
            in_enc = modb_enc_id(argv[1].u.s);
            if (!in_enc) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", argv[1].u.s); vm_throw_type(vm, msg); return v_undef(); }
        }
        if (argc > 2 && argv[2].t == V_STR && argv[2].u.s) out_enc = argv[2].u.s;
    } else {
        if (argc > 1 && argv[1].t == V_STR && argv[1].u.s) out_enc = argv[1].u.s;
    }
    unsigned char *in = NULL; size_t n = 0;
    if (argv[0].t == V_STR) {
        Buf ib; buf_init(&ib);
        modb_enc_str(argv[0].u.s ? argv[0].u.s : "", in_enc, &ib);
        n = (size_t)ib.len;
        in = (unsigned char *)ib.data;
    } else {
        if (!zlib_input_bytes(vm, argv[0], &in, &n)) return v_undef();
    }
    Buf out; buf_init(&out);
    if (st->mode == CMC_MODE_GCM) {
        if (!st->gcm_aad_done) {
            cm_ghash_pad(st, st->aad_part, &st->aad_plen);
            st->gcm_aad_done = 1;
        }
        if (!st->gcm_started) st->gcm_started = 1;
        if (n) cm_gcm_process(st, in, n, &out);
    } else if (st->mode == CMC_MODE_CTR || st->mode == CMC_MODE_CFB || st->mode == CMC_MODE_OFB) {
        if (n) cm_cipher_stream_data(st, in, n, &out, 0);
    } else {
        size_t pos = 0;
        while (pos < n) {
            size_t take = 16 - (size_t)st->buflen;
            if (take > n - pos) take = n - pos;
            memcpy(st->buf + st->buflen, in + pos, take);
            st->buflen += (int)take;
            pos += take;
            if (st->buflen == 16) {
                unsigned char ob[16];
                cm_cipher_block(st, st->buf, ob);
                st->buflen = 0;
                if (!st->enc && st->pad) {
                    if (st->have_last) buf_append_n(&out, (const char *)st->last_block, 16);
                    memcpy(st->last_block, ob, 16);
                    st->have_last = 1;
                } else {
                    buf_append_n(&out, (const char *)ob, 16);
                }
            }
        }
    }
    free(in);
    Value res = cm_cipher_output_value(vm, (const unsigned char *)out.data, (size_t)out.len, out_enc);
    free(out.data);
    return res;
}

static Value cm_cipher_final(VM *vm, CmCipher *st, int argc, Value *argv) {
    if (st->final_done) {
        modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_STATE", "Cipher already finalized");
        return v_undef();
    }
    const char *out_enc = (argc > 0 && argv[0].t == V_STR && argv[0].u.s) ? argv[0].u.s : NULL;
    Buf out; buf_init(&out);
    int err = 0; char errmsg[256] = "";
    if (st->mode == CMC_MODE_GCM) {
        if (!st->gcm_aad_done) { cm_ghash_pad(st, st->aad_part, &st->aad_plen); st->gcm_aad_done = 1; }
        cm_gcm_compute_tag(st, st->gcm_tag);
        st->gcm_has_tag = 1;
        if (!st->enc) {
            if (!st->gcm_has_expected) {
                err = 1; snprintf(errmsg, sizeof(errmsg), "Unsupported state or unable to authenticate data");
            } else {
                int tlen = st->gcm_tag_len;
                unsigned char diff = 0;
                for (int i = 0; i < tlen; i++) diff |= (unsigned char)(st->gcm_tag[i] ^ st->gcm_exp[i]);
                if (diff) { err = 1; snprintf(errmsg, sizeof(errmsg), "Unsupported state or unable to authenticate data"); }
            }
        }
    } else if (st->mode == CMC_MODE_CTR || st->mode == CMC_MODE_CFB || st->mode == CMC_MODE_OFB) {
        /* stream ciphers produce no final block */
    } else if (st->enc) {
        if (st->pad) {
            int padval = 16 - st->buflen;
            unsigned char blk[16];
            if (st->buflen) memcpy(blk, st->buf, (size_t)st->buflen);
            for (int i = st->buflen; i < 16; i++) blk[i] = (unsigned char)padval;
            unsigned char ob[16];
            cm_cipher_block(st, blk, ob);
            buf_append_n(&out, (const char *)ob, 16);
            st->buflen = 0;
        } else if (st->buflen != 0) {
            err = 1; snprintf(errmsg, sizeof(errmsg), "data not multiple of block length");
        }
    } else {
        if (st->buflen != 0) { err = 1; snprintf(errmsg, sizeof(errmsg), "data not multiple of block length"); }
        else if (st->pad) {
            if (!st->have_last) { err = 1; snprintf(errmsg, sizeof(errmsg), "data not multiple of block length"); }
            else {
                unsigned char padval = st->last_block[15];
                int bad = (padval < 1 || padval > 16);
                if (!bad) for (int i = 16 - padval; i < 16; i++) if (st->last_block[i] != padval) { bad = 1; break; }
                if (bad) { err = 1; snprintf(errmsg, sizeof(errmsg), "error:1C800064:Provider routines::bad decrypt"); }
                else if (16 - padval > 0) buf_append_n(&out, (const char *)st->last_block, 16 - padval);
            }
        } else if (st->have_last) {
            buf_append_n(&out, (const char *)st->last_block, 16);
        }
    }
    if (err) {
        free(out.data);
        if (strstr(errmsg, "bad decrypt")) modn_throw_code(vm, "Error", "ERR_OSSL_BAD_DECRYPT", errmsg);
        else vm_throw_named(vm, "Error", errmsg);
        return v_undef();
    }
    st->final_done = 1;
    Value res = cm_cipher_output_value(vm, (const unsigned char *)out.data, (size_t)out.len, out_enc);
    free(out.data);
    return res;
}

static Value modcc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode >= 13200 && mode < 13201) return cm_cipher_create(vm, argc, argv, 1);
    if (mode >= 13201 && mode < 13202) return cm_cipher_create(vm, argc, argv, 0);
    if (mode >= 13202 && mode < 13203) {
        static const char *algs[] = {
            "aes-128-cbc","aes-192-cbc","aes-256-cbc","aes-128-ctr","aes-192-ctr","aes-256-ctr",
            "aes-128-gcm","aes-192-gcm","aes-256-gcm","aes-128-ecb","aes-192-ecb","aes-256-ecb",
            "aes-128-cfb","aes-192-cfb","aes-256-cfb","aes-128-ofb","aes-192-ofb","aes-256-ofb",NULL
        };
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; algs[i]; i++) array_push_raw(arr, v_str(algs[i]));
        return v_obj(arr);
    }
    if (mode >= 13203 && mode < 13204) {
        if (argc < 1 || argv[0].t != V_STR) return v_undef();
        int bits = 0, md = 0; char canon[64];
        if (!cm_cipher_parse_alg(argv[0].u.s, &bits, &md, canon, sizeof(canon))) return v_undef();
        static const char *modes[] = {"ecb","cbc","ctr","gcm","cfb","ofb"};
        char nm[80];
        if (md == CMC_MODE_GCM) snprintf(nm, sizeof(nm), "id-aes%d-gcm", bits);
        else snprintf(nm, sizeof(nm), "%s", canon);
        int nid = 0;
        if (md == CMC_MODE_CBC) nid = bits == 128 ? 419 : (bits == 192 ? 423 : 427);
        else if (md == CMC_MODE_CTR) nid = bits == 128 ? 904 : (bits == 192 ? 905 : 906);
        else if (md == CMC_MODE_GCM) nid = bits == 128 ? 895 : (bits == 192 ? 898 : 901);
        else if (md == CMC_MODE_ECB) nid = bits == 128 ? 418 : (bits == 192 ? 422 : 426);
        else if (md == CMC_MODE_CFB) nid = bits == 128 ? 421 : (bits == 192 ? 425 : 429);
        else if (md == CMC_MODE_OFB) nid = bits == 128 ? 420 : (bits == 192 ? 424 : 428);
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "mode", v_str(modes[md]));
        obj_set(o, "name", v_str(nm));
        obj_set(o, "nid", v_num(nid));
        obj_set(o, "blockSize", v_num(md == CMC_MODE_CBC || md == CMC_MODE_ECB ? 16 : 1));
        if (md != CMC_MODE_ECB) obj_set(o, "ivLength", v_num(md == CMC_MODE_GCM ? 12 : 16));
        obj_set(o, "keyLength", v_num(bits / 8));
        return v_obj(o);
    }
    if (mode >= 13210 && mode < 13211) {
        CmCipher *st = cm_cipher_of(vm, thisv);
        if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        return cm_cipher_update(vm, st, argc, argv);
    }
    if (mode >= 13211 && mode < 13212) {
        CmCipher *st = cm_cipher_of(vm, thisv);
        if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        return cm_cipher_final(vm, st, argc, argv);
    }
    if (mode >= 13212 && mode < 13213) {
        CmCipher *st = cm_cipher_of(vm, thisv);
        if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (argc > 0) st->pad = value_to_bool(argv[0]) ? 1 : 0;
        return thisv;
    }
    if (mode >= 13213 && mode < 13214) {
        CmCipher *st = cm_cipher_of(vm, thisv);
        if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (st->mode != CMC_MODE_GCM) {
            modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_STATE", "setAAD is only supported for GCM ciphers");
            return v_undef();
        }
        if (st->gcm_started) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_STATE", "Attempting to set AAD in unsupported state");
            return v_undef();
        }
        if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
        unsigned char *p = NULL; size_t n = 0;
        if (!cm_cipher_get_bytes(vm, argc, argv, 0, &p, &n)) return v_undef();
        cm_ghash_stream(st, st->aad_part, &st->aad_plen, p, n);
        st->aad_len += (uint64_t)n;
        free(p);
        return thisv;
    }
    if (mode >= 13214 && mode < 13215) {
        CmCipher *st = cm_cipher_of(vm, thisv);
        if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (st->mode != CMC_MODE_GCM || !st->enc) {
            modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_STATE", "getAuthTag is only supported for GCM encryption");
            return v_undef();
        }
        if (!st->gcm_has_tag) {
            modn_throw_code(vm, "Error", "ERR_CRYPTO_INVALID_STATE", "Attempting to get auth tag in unsupported state");
            return v_undef();
        }
        return zlib_buffer_from(vm, st->gcm_tag, (size_t)st->gcm_tag_len);
    }
    if (mode >= 13215 && mode < 13216) {
        CmCipher *st = cm_cipher_of(vm, thisv);
        if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (st->mode != CMC_MODE_GCM || st->enc) {
            modn_throw_code(vm, "TypeError", "ERR_CRYPTO_INVALID_STATE", "setAuthTag is only supported for GCM decryption");
            return v_undef();
        }
        if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
        unsigned char *p = NULL; size_t n = 0;
        if (!cm_cipher_get_bytes(vm, argc, argv, 0, &p, &n)) return v_undef();
        if (n < 4 || n > 16) {
            free(p);
            modn_throw_code(vm, "RangeError", "ERR_CRYPTO_INVALID_AUTH_TAG", "Invalid authentication tag length");
            return v_undef();
        }
        memcpy(st->gcm_exp, p, n);
        st->gcm_tag_len = (int)n;
        st->gcm_has_expected = 1;
        free(p);
        return thisv;
    }
    return v_undef();
}
