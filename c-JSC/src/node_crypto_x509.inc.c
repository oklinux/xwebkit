/* c-JSC Node compatibility: crypto.X509Certificate (pure C99 DER/PEM parser,
 * certificate properties, signature verification, host/email/IP matching).
 * Reuses DER/PEM/KeyObject/signature primitives from this TU. */

static Value nx509_make_ctor(VM *vm);
static Value nx509_native(VM *vm, Value thisv, int argc, Value *argv, double mode,
                          const char *name, Obj *fn);

static Value nx509_buf(VM *vm, const unsigned char *p, size_t n) {
    return zlib_buffer_from(vm, p ? p : (const unsigned char *)"", n);
}

static Obj *nx509_new_array(VM *vm) {
    Obj *a = obj_new(OBJ_ARRAY);
    a->proto = vm->array_proto ? vm->array_proto : vm->object_proto;
    return a;
}

static Obj *nx509_state(Value v) {
    if (v.t != V_OBJ || !v.u.o) return NULL;
    if (v.u.o->helper_items.t != V_OBJ || !v.u.o->helper_items.u.o) return NULL;
    Obj *s = v.u.o->helper_items.u.o;
    Value m = obj_get(s, "\001_x509_state");
    if (m.t == V_BOOL && m.u.b) return s;
    return NULL;
}

static const char *nx_arg_desc(Value v, char *buf, size_t cap) {
    if (v.t == V_UNDEF) return "undefined";
    if (v.t == V_NULL) return "null";
    if (v.t == V_BOOL) return v.u.b ? "type boolean (true)" : "type boolean (false)";
    if (v.t == V_NUM) { snprintf(buf, cap, "type number (%.15g)", v.u.n); return buf; }
    if (v.t == V_STR) {
        const char *s = v.u.s ? v.u.s : "";
        snprintf(buf, cap, "type string ('%.12s%s')", s, strlen(s) > 12 ? "..." : "");
        return buf;
    }
    return "an instance of Object";
}

static int nx509_get_bytes(Obj *st, const char *key, unsigned char **out, size_t *outn) {
    *out = NULL; *outn = 0;
    Value v = obj_get(st, key);
    if (v.t != V_OBJ || !v.u.o) return 0;
    unsigned char *p = crypto_bs_copy(v, outn);
    if (!p) return 0;
    *out = p;
    return 1;
}

/* ---------- OID / ASN.1 display helpers ---------- */
static int nx_oid_str(const unsigned char *p, size_t l, char *out, size_t cap) {
    if (!p || l == 0 || cap == 0) return 0;
    size_t pos = 0;
    unsigned long long v = 0;
    int first = 1, in_val = 0;
    for (size_t i = 0; i < l; i++) {
        v = (v << 7) | (unsigned long long)(p[i] & 0x7f);
        in_val = 1;
        if (p[i] & 0x80) {
            if (i + 1 >= l || v > 0xFFFFFFFFULL) return 0;
            continue;
        }
        if (first) {
            unsigned long long a = v < 40 ? 0 : (v < 80 ? 1 : 2);
            unsigned long long b = v - 40 * a;
            int k = snprintf(out + pos, cap > pos ? cap - pos : 0, "%llu.%llu", a, b);
            if (k < 0 || (size_t)k >= (cap > pos ? cap - pos : 0)) return 0;
            pos += (size_t)k;
            first = 0;
        } else {
            int k = snprintf(out + pos, cap > pos ? cap - pos : 0, ".%llu", v);
            if (k < 0 || (size_t)k >= (cap > pos ? cap - pos : 0)) return 0;
            pos += (size_t)k;
        }
        v = 0; in_val = 0;
    }
    return !in_val && !first;
}

static int nx_oid_eq(const unsigned char *p, size_t l, const char *dotted) {
    char buf[160];
    if (!nx_oid_str(p, l, buf, sizeof(buf))) return 0;
    return !strcmp(buf, dotted);
}

static const char *nx_attr_short(const unsigned char *p, size_t l, char *oidbuf, size_t cap) {
    if (nx_oid_eq(p, l, "2.5.4.3")) return "CN";
    if (nx_oid_eq(p, l, "2.5.4.6")) return "C";
    if (nx_oid_eq(p, l, "2.5.4.7")) return "L";
    if (nx_oid_eq(p, l, "2.5.4.8")) return "ST";
    if (nx_oid_eq(p, l, "2.5.4.10")) return "O";
    if (nx_oid_eq(p, l, "2.5.4.11")) return "OU";
    if (nx_oid_eq(p, l, "2.5.4.5")) return "serialNumber";
    if (nx_oid_eq(p, l, "2.5.4.9")) return "street";
    if (nx_oid_eq(p, l, "2.5.4.12")) return "title";
    if (nx_oid_eq(p, l, "2.5.4.4")) return "surname";
    if (nx_oid_eq(p, l, "2.5.4.42")) return "givenName";
    if (nx_oid_eq(p, l, "2.5.4.43")) return "initials";
    if (nx_oid_eq(p, l, "2.5.4.17")) return "postalCode";
    if (nx_oid_eq(p, l, "1.2.840.113549.1.9.1")) return "emailAddress";
    if (nx_oid_eq(p, l, "0.9.2342.19200300.100.1.25")) return "DC";
    if (nx_oid_eq(p, l, "0.9.2342.19200300.100.1.1")) return "UID";
    if (nx_oid_eq(p, l, "2.5.4.15")) return "businessCategory";
    if (nx_oid_str(p, l, oidbuf, cap)) return oidbuf;
    return "OID";
}

static void nx_dn_value(int tag, const unsigned char *p, size_t l, Buf *out) {
    if (tag == 0x1e) { /* BMPString */
        for (size_t i = 0; i + 1 < l; i += 2) {
            unsigned u = ((unsigned)p[i] << 8) | (unsigned)p[i + 1];
            if (u >= 0xD800u && u <= 0xDBFFu && i + 3 < l) {
                unsigned lo = ((unsigned)p[i + 2] << 8) | (unsigned)p[i + 3];
                if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                    u = 0x10000u + ((u - 0xD800u) << 10) + (lo - 0xDC00u);
                    i += 2;
                }
            }
            string_append_wtf8_cp(out, u);
        }
        return;
    }
    if (tag == 0x1c) { /* UniversalString */
        for (size_t i = 0; i + 3 < l; i += 4) {
            unsigned u = ((unsigned)p[i] << 24) | ((unsigned)p[i + 1] << 16)
                       | ((unsigned)p[i + 2] << 8) | (unsigned)p[i + 3];
            string_append_wtf8_cp(out, u);
        }
        return;
    }
    if (tag == 0x14) { /* TeletexString treated as Latin-1 */
        for (size_t i = 0; i < l; i++) string_append_wtf8_cp(out, p[i]);
        return;
    }
    buf_append_n(out, (const char *)p, l);
}

static char *nx_name_string(const unsigned char *v, size_t l, char **cn_out, char **email_out) {
    Buf b; buf_init(&b);
    const unsigned char *p = v, *e = v + l;
    int first = 1;
    while (p < e) {
        int tag; const unsigned char *set; size_t setl;
        if (!der_next(&p, e, &tag, &set, &setl) || tag != 0x31) break;
        const unsigned char *sp = set, *se = set + setl;
        while (sp < se) {
            int at; const unsigned char *atv; size_t atl;
            if (!der_next(&sp, se, &at, &atv, &atl) || at != 0x30) break;
            const unsigned char *ap = atv, *ae = atv + atl;
            int ot; const unsigned char *oid; size_t oidl;
            if (!der_next(&ap, ae, &ot, &oid, &oidl) || ot != 0x06) continue;
            int vt; const unsigned char *val; size_t vall;
            if (!der_next(&ap, ae, &vt, &val, &vall)) continue;
            char oidbuf[160];
            const char *shortn = nx_attr_short(oid, oidl, oidbuf, sizeof(oidbuf));
            Buf vb; buf_init(&vb);
            nx_dn_value(vt, val, vall, &vb);
            const char *text = vb.data ? vb.data : "";
            if (!first) buf_putc(&b, '\n');
            first = 0;
            buf_append(&b, shortn);
            buf_putc(&b, '=');
            buf_append(&b, text);
            if (cn_out && !*cn_out && !strcmp(shortn, "CN")) *cn_out = xstrdup(text);
            if (email_out && !*email_out && (!strcmp(shortn, "emailAddress") || !strcmp(shortn, "email")))
                *email_out = xstrdup(text);
            free(vb.data);
        }
    }
    return buf_take(&b);
}

/* ---------- UTC time conversion ---------- */
static long long nx_days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (m + (m > 2 ? -3u : 9u)) + 2u) / 5u + d - 1u;
    unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097LL + (long long)doe - 719468LL;
}

static void nx_civil_from_days(long long z, int *yy, unsigned *mm, unsigned *dd) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int y = (int)yoe + (int)(era * 400);
    unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    unsigned mp = (5u * doy + 2u) / 153u;
    unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    unsigned m = mp + (mp < 10u ? 3u : (unsigned)-9);
    y += (m <= 2u);
    *yy = y; *mm = m; *dd = d;
}

static int nx_parse_digits(const unsigned char *p, size_t n, int *out) {
    int v = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9') return 0;
        v = v * 10 + (p[i] - '0');
    }
    *out = v;
    return 1;
}

static int nx_parse_cert_time(int tag, const unsigned char *p, size_t l,
                              int *y, int *mo, int *d, int *h, int *mi, int *s) {
    if (tag == 0x17) {
        if (l < 11) return 0;
        int yy;
        if (!nx_parse_digits(p, 2, &yy) || !nx_parse_digits(p + 2, 2, mo)
            || !nx_parse_digits(p + 4, 2, d) || !nx_parse_digits(p + 6, 2, h)
            || !nx_parse_digits(p + 8, 2, mi)) return 0;
        *s = 0;
        if (l >= 13 && p[10] >= '0' && p[10] <= '9') {
            if (!nx_parse_digits(p + 10, 2, s)) return 0;
        }
        *y = yy >= 50 ? 1900 + yy : 2000 + yy;
    } else if (tag == 0x18) {
        if (l < 15) return 0;
        if (!nx_parse_digits(p, 4, y) || !nx_parse_digits(p + 4, 2, mo)
            || !nx_parse_digits(p + 6, 2, d) || !nx_parse_digits(p + 8, 2, h)
            || !nx_parse_digits(p + 10, 2, mi) || !nx_parse_digits(p + 12, 2, s)) return 0;
    } else {
        return 0;
    }
    if (*mo < 1 || *mo > 12 || *d < 1 || *d > 31 || *h > 23 || *mi > 59 || *s > 60) return 0;
    return 1;
}

static double nx_time_ms(int y, int mo, int d, int h, int mi, int s) {
    long long days = nx_days_from_civil(y, (unsigned)mo, (unsigned)d);
    return (double)(days * 86400LL + (long long)h * 3600LL + (long long)mi * 60LL + (long long)s) * 1000.0;
}

static void nx_fmt_time(char *out, size_t cap, double msd) {
    static const char *mon[] = {"Jan","Feb","Mar","Apr","May","Jun",
                                "Jul","Aug","Sep","Oct","Nov","Dec"};
    long long secs = (long long)floor(msd / 1000.0);
    long long days = secs / 86400LL;
    long long rem = secs % 86400LL;
    if (rem < 0) { rem += 86400LL; days -= 1; }
    int y; unsigned mo, d;
    nx_civil_from_days(days, &y, &mo, &d);
    int hh = (int)(rem / 3600LL); rem %= 3600LL;
    int mm = (int)(rem / 60LL);
    int ss = (int)(rem % 60LL);
    snprintf(out, cap, "%s %2u %02d:%02d:%02d %04d GMT",
             mon[(mo - 1) % 12], d, hh, mm, ss, y);
}

static void nx_hex_upper(const unsigned char *p, size_t n, Buf *out) {
    static const char *hx = "0123456789ABCDEF";
    for (size_t i = 0; i < n; i++) {
        buf_putc(out, hx[p[i] >> 4]);
        buf_putc(out, hx[p[i] & 15]);
    }
}

static char *nx_serial_string(const unsigned char *p, size_t l) {
    while (l > 1 && p[0] == 0) { p++; l--; }
    Buf b; buf_init(&b);
    nx_hex_upper(p, l, &b);
    return buf_take(&b);
}

static char *nx_fingerprint_str(Obj *st, int hw) {
    unsigned char *raw = NULL; size_t rawn = 0;
    if (!nx509_get_bytes(st, "\001_x_raw", &raw, &rawn)) return NULL;
    unsigned char dig[64]; size_t dl = 0;
    crypto_hash_bytes(hw, raw, rawn, dig, &dl);
    free(raw);
    Buf b; buf_init(&b);
    static const char *hx = "0123456789ABCDEF";
    for (size_t i = 0; i < dl; i++) {
        if (i) buf_putc(&b, ':');
        buf_putc(&b, hx[dig[i] >> 4]);
        buf_putc(&b, hx[dig[i] & 15]);
    }
    return buf_take(&b);
}

/* ---------- signature algorithm / extensions ---------- */
static int nx_sig_alg_parse(const unsigned char *alg, size_t algl,
                            char *keykind, size_t keycap, int *hw, int *pss_salt) {
    const unsigned char *p = alg, *e = alg + algl;
    int tag; const unsigned char *oid; size_t oidl;
    if (!der_next(&p, e, &tag, &oid, &oidl) || tag != 0x06) return 0;
    char oids[160];
    if (!nx_oid_str(oid, oidl, oids, sizeof(oids))) return 0;
    *hw = -1; *pss_salt = 0;
    if (!strcmp(oids, "1.2.840.113549.1.1.5")) { snprintf(keykind, keycap, "rsa"); *hw = 0; return 1; }
    if (!strcmp(oids, "1.2.840.113549.1.1.11")) { snprintf(keykind, keycap, "rsa"); *hw = 1; return 1; }
    if (!strcmp(oids, "1.2.840.113549.1.1.12")) { snprintf(keykind, keycap, "rsa"); *hw = 2; return 1; }
    if (!strcmp(oids, "1.2.840.113549.1.1.13")) { snprintf(keykind, keycap, "rsa"); *hw = 3; return 1; }
    if (!strcmp(oids, "1.2.840.10045.4.1")) { snprintf(keykind, keycap, "ec"); *hw = 0; return 1; }
    if (!strcmp(oids, "1.2.840.10045.4.3.2")) { snprintf(keykind, keycap, "ec"); *hw = 1; return 1; }
    if (!strcmp(oids, "1.2.840.10045.4.3.3")) { snprintf(keykind, keycap, "ec"); *hw = 2; return 1; }
    if (!strcmp(oids, "1.2.840.10045.4.3.4")) { snprintf(keykind, keycap, "ec"); *hw = 3; return 1; }
    if (!strcmp(oids, "1.3.101.112")) { snprintf(keykind, keycap, "ed25519"); *hw = 0; return 1; }
    if (!strcmp(oids, "1.2.840.113549.1.1.10")) {
        int h = 0, salt = 20;
        int ptag; const unsigned char *pv; size_t pvl;
        if (der_next(&p, e, &ptag, &pv, &pvl) && ptag == 0x30) {
            const unsigned char *q = pv, *qe = pv + pvl;
            while (q < qe) {
                int t; const unsigned char *v; size_t vl;
                if (!der_next(&q, qe, &t, &v, &vl)) break;
                if (t == 0xA0) {
                    const unsigned char *ap = v, *ae = v + vl;
                    int t2; const unsigned char *ai; size_t ail;
                    if (der_next(&ap, ae, &t2, &ai, &ail) && t2 == 0x30) {
                        const unsigned char *hp = ai, *he = ai + ail;
                        int t3; const unsigned char *ho; size_t hol;
                        if (der_next(&hp, he, &t3, &ho, &hol) && t3 == 0x06) {
                            char hs[128];
                            if (nx_oid_str(ho, hol, hs, sizeof(hs))) {
                                if (!strcmp(hs, "1.3.14.3.2.26")) h = 0;
                                else if (!strcmp(hs, "2.16.840.1.101.3.4.2.1")) h = 1;
                                else if (!strcmp(hs, "2.16.840.1.101.3.4.2.2")) h = 2;
                                else if (!strcmp(hs, "2.16.840.1.101.3.4.2.3")) h = 3;
                            }
                        }
                    }
                } else if (t == 0xA2) {
                    const unsigned char *sp = v, *se = v + vl;
                    int t2; const unsigned char *si; size_t sil;
                    if (der_next(&sp, se, &t2, &si, &sil) && t2 == 0x02 && sil > 0 && sil <= 4) {
                        int sv = 0;
                        for (size_t k = 0; k < sil; k++) sv = (sv << 8) | si[k];
                        salt = sv;
                    }
                }
            }
        }
        snprintf(keykind, keycap, "pss");
        *hw = h; *pss_salt = salt;
        return 1;
    }
    return 0;
}

static void nx_ext_san_parse(VM *vm, Obj *st, const unsigned char *v, size_t l) {
    const unsigned char *p = v, *e = v + l;
    int tag; const unsigned char *seq; size_t seql;
    if (!der_next(&p, e, &tag, &seq, &seql) || tag != 0x30) return;
    Obj *dns = obj_get(st, "\001_x_dns").u.o;
    Obj *emails = obj_get(st, "\001_x_emails").u.o;
    Obj *ips = obj_get(st, "\001_x_ips").u.o;
    Buf disp; buf_init(&disp);
    const unsigned char *q = seq, *qe = seq + seql;
    int first = 1;
    while (q < qe) {
        int t; const unsigned char *val; size_t vl;
        if (!der_next(&q, qe, &t, &val, &vl)) break;
        char pfx[32]; Buf item; buf_init(&item);
        if (t == 0x82) {
            snprintf(pfx, sizeof(pfx), "DNS:");
            char *s = xstrndup((const char *)val, vl);
            array_push_raw(dns, v_str(s));
            buf_append_n(&item, s, strlen(s));
            free(s);
        } else if (t == 0x81) {
            snprintf(pfx, sizeof(pfx), "email:");
            char *s = xstrndup((const char *)val, vl);
            array_push_raw(emails, v_str(s));
            buf_append_n(&item, s, strlen(s));
            free(s);
        } else if (t == 0x87) {
            char ip[INET6_ADDRSTRLEN];
            int af = vl == 4 ? AF_INET : (vl == 16 ? AF_INET6 : 0);
            if (af == AF_INET && inet_ntop(af, val, ip, sizeof(ip))) {
                snprintf(pfx, sizeof(pfx), "IP Address:");
                array_push_raw(ips, nx509_buf(vm, val, vl));
                buf_append(&item, ip);
            } else if (af == AF_INET6 && vl == 16) {
                snprintf(pfx, sizeof(pfx), "IP Address:");
                array_push_raw(ips, nx509_buf(vm, val, vl));
                for (int g = 0; g < 8; g++) {
                    unsigned grp = ((unsigned)val[g * 2] << 8) | val[g * 2 + 1];
                    char gs[16];
                    snprintf(gs, sizeof(gs), g ? ":%X" : "%X", grp);
                    buf_append(&item, gs);
                }
            } else {
                snprintf(pfx, sizeof(pfx), "IP Address:");
                Buf hx; buf_init(&hx); nx_hex_upper(val, vl, &hx);
                buf_append(&item, hx.data ? hx.data : "");
                free(hx.data);
            }
        } else if (t == 0x86) {
            snprintf(pfx, sizeof(pfx), "URI:");
            buf_append_n(&item, (const char *)val, vl);
        } else if (t == 0xA4) {
            snprintf(pfx, sizeof(pfx), "DirName:");
            const unsigned char *dp = val, *de = val + vl;
            int tt; const unsigned char *ff; size_t fl;
            if (der_next(&dp, de, &tt, &ff, &fl) && tt == 0x30) {
                char *dn = nx_name_string(ff, fl, NULL, NULL);
                buf_append(&item, dn ? dn : "");
                free(dn);
            }
        } else if (t == 0x88) {
            snprintf(pfx, sizeof(pfx), "Registered ID:");
            char os[160];
            if (nx_oid_str(val, vl, os, sizeof(os))) buf_append(&item, os);
        } else {
            snprintf(pfx, sizeof(pfx), "othername:");
            Buf hx; buf_init(&hx); nx_hex_upper(val, vl, &hx);
            buf_append(&item, hx.data ? hx.data : "");
            free(hx.data);
        }
        if (!first) buf_append(&disp, ", ");
        first = 0;
        buf_append(&disp, pfx);
        buf_append_n(&disp, item.data ? item.data : "", item.len);
        free(item.data);
    }
    char *s = buf_take(&disp);
    obj_set(st, "\001_x_sandisp", v_str(s));
    free(s);
    obj_set(st, "\001_x_sanpresent", v_bool(1));
}

static void nx_ext_eku_parse(VM *vm, Obj *st, const unsigned char *v, size_t l) {
    Value av = obj_get(st, "\001_x_eku");
    Obj *arr = (av.t == V_OBJ && av.u.o) ? av.u.o : nx509_new_array(vm);
    const unsigned char *p = v, *e = v + l;
    int tag; const unsigned char *seq; size_t seql;
    if (!der_next(&p, e, &tag, &seq, &seql) || tag != 0x30) return;
    const unsigned char *q = seq, *qe = seq + seql;
    while (q < qe) {
        int t; const unsigned char *oid; size_t oidl;
        if (!der_next(&q, qe, &t, &oid, &oidl)) break;
        if (t != 0x06) continue;
        char os[160];
        if (nx_oid_str(oid, oidl, os, sizeof(os))) array_push_raw(arr, v_str(os));
    }
    obj_set(st, "\001_x_eku", v_obj(arr));
    obj_set(st, "\001_x_eku_present", v_bool(1));
}

static void nx_extensions_parse(VM *vm, Obj *st, const unsigned char *v, size_t l) {
    const unsigned char *p = v, *e = v + l;
    int tag; const unsigned char *seq; size_t seql;
    if (!der_next(&p, e, &tag, &seq, &seql) || tag != 0x30) return;
    const unsigned char *q = seq, *qe = seq + seql;
    while (q < qe) {
        int t; const unsigned char *ext; size_t extl;
        if (!der_next(&q, qe, &t, &ext, &extl) || t != 0x30) break;
        const unsigned char *ep = ext, *ee = ext + extl;
        int ot; const unsigned char *oid; size_t oidl;
        if (!der_next(&ep, ee, &ot, &oid, &oidl) || ot != 0x06) continue;
        int nt; const unsigned char *nv; size_t nvl;
        if (!der_next(&ep, ee, &nt, &nv, &nvl)) continue;
        if (nt == 0x01) { /* critical */
            if (!der_next(&ep, ee, &nt, &nv, &nvl)) continue;
        }
        if (nt != 0x04) continue;
        const unsigned char *ev = nv; size_t evl = nvl;
        if (nx_oid_eq(oid, oidl, "2.5.29.19")) { /* basicConstraints */
            const unsigned char *bp = ev, *be = ev + evl;
            int st2; const unsigned char *bs; size_t bsl;
            if (der_next(&bp, be, &st2, &bs, &bsl) && st2 == 0x30) {
                obj_set(st, "\001_x_bc_present", v_bool(1));
                const unsigned char *ip = bs, *ie = bs + bsl;
                while (ip < ie) {
                    int tt; const unsigned char *ff; size_t fl;
                    if (!der_next(&ip, ie, &tt, &ff, &fl)) break;
                    if (tt == 0x01 && fl >= 1) obj_set(st, "\001_x_bc_ca", v_bool(ff[0] != 0));
                }
            }
        } else if (nx_oid_eq(oid, oidl, "2.5.29.15")) { /* keyUsage */
            const unsigned char *bp = ev, *be = ev + evl;
            int st2; const unsigned char *bs; size_t bsl;
            if (der_next(&bp, be, &st2, &bs, &bsl) && st2 == 0x03 && bsl >= 2) {
                obj_set(st, "\001_x_ku_present", v_bool(1));
                /* keyCertSign is named bit 5 => mask 0x04 in first content byte after unused count */
                obj_set(st, "\001_x_keycertsign", v_bool((bs[1] & 0x04) != 0));
            }
        } else if (nx_oid_eq(oid, oidl, "2.5.29.37")) { /* extKeyUsage */
            nx_ext_eku_parse(vm, st, ev, evl);
        } else if (nx_oid_eq(oid, oidl, "2.5.29.17")) { /* subjectAltName */
            nx_ext_san_parse(vm, st, ev, evl);
        } else if (nx_oid_eq(oid, oidl, "2.5.29.14")) { /* subjectKeyIdentifier */
            const unsigned char *bp = ev, *be = ev + evl;
            int st2; const unsigned char *bs; size_t bsl;
            if (der_next(&bp, be, &st2, &bs, &bsl) && st2 == 0x04)
                obj_set(st, "\001_x_ski", nx509_buf(vm, bs, bsl));
        } else if (nx_oid_eq(oid, oidl, "2.5.29.35")) { /* authorityKeyIdentifier */
            const unsigned char *bp = ev, *be = ev + evl;
            int st2; const unsigned char *bs; size_t bsl;
            if (der_next(&bp, be, &st2, &bs, &bsl) && st2 == 0x30) {
                const unsigned char *ap = bs, *ae = bs + bsl;
                while (ap < ae) {
                    int tt; const unsigned char *ff; size_t fl;
                    if (!der_next(&ap, ae, &tt, &ff, &fl)) break;
                    if (tt == 0x80 && fl > 0) {
                        obj_set(st, "\001_x_aki", nx509_buf(vm, ff, fl));
                    } else if (tt == 0xA0 && fl > 0) {
                        const unsigned char *kp = ff, *ke = ff + fl;
                        int kt; const unsigned char *kf; size_t kl;
                        if (der_next(&kp, ke, &kt, &kf, &kl) && kt == 0x04 && kl > 0)
                            obj_set(st, "\001_x_aki", nx509_buf(vm, kf, kl));
                    }
                }
            }
        }
    }
}

/* ---------- certificate parse ---------- */
static Obj *nx509_parse_der(VM *vm, const unsigned char *raw, size_t rawn) {
    const unsigned char *p = raw, *e = raw + rawn;
    int tag; const unsigned char *oval; size_t ol;
    if (!der_next(&p, e, &tag, &oval, &ol) || tag != 0x30) return NULL;
    const unsigned char *q = oval, *qe = oval + ol;
    const unsigned char *tbs_start = q;
    int t1; const unsigned char *tbs; size_t tbsl;
    if (!der_next(&q, qe, &t1, &tbs, &tbsl) || t1 != 0x30) return NULL;
    size_t tbs_raw_len = (size_t)(q - tbs_start);
    int t2; const unsigned char *alg; size_t algl;
    if (!der_next(&q, qe, &t2, &alg, &algl) || t2 != 0x30) return NULL;
    int t3; const unsigned char *sigb; size_t sigbl;
    if (!der_next(&q, qe, &t3, &sigb, &sigbl) || t3 != 0x03 || sigbl < 2 || sigb[0] > 7) return NULL;

    Obj *st = obj_new(OBJ_OBJECT);
    if (vm->object_proto) st->proto = vm->object_proto;
    obj_set(st, "\001_x509_state", v_bool(1));
    obj_set(st, "\001_x_raw", nx509_buf(vm, raw, rawn));
    obj_set(st, "\001_x_tbs", nx509_buf(vm, tbs_start, tbs_raw_len));
    obj_set(st, "\001_x_sig", nx509_buf(vm, sigb + 1, sigbl - 1));
    obj_set(st, "\001_x_dns", v_obj(nx509_new_array(vm)));
    obj_set(st, "\001_x_emails", v_obj(nx509_new_array(vm)));
    obj_set(st, "\001_x_ips", v_obj(nx509_new_array(vm)));
    obj_set(st, "\001_x_eku", v_obj(nx509_new_array(vm)));
    obj_set(st, "\001_x_ca", v_bool(0));
    obj_set(st, "\001_x_bc_present", v_bool(0));
    obj_set(st, "\001_x_bc_ca", v_bool(0));
    obj_set(st, "\001_x_ku_present", v_bool(0));
    obj_set(st, "\001_x_keycertsign", v_bool(0));
    obj_set(st, "\001_x_sanpresent", v_bool(0));
    obj_set(st, "\001_x_eku_present", v_bool(0));

    char sigkind[16]; int sighw = -1, pss_salt = 0;
    if (!nx_sig_alg_parse(alg, algl, sigkind, sizeof(sigkind), &sighw, &pss_salt)) {
        snprintf(sigkind, sizeof(sigkind), "unsupported");
    }
    obj_set(st, "\001_x_sigkey", v_str(sigkind));
    obj_set(st, "\001_x_sighw", v_num((double)sighw));
    obj_set(st, "\001_x_psssalt", v_num((double)pss_salt));

    /* TBSCertificate */
    const unsigned char *tp = tbs, *te = tbs + tbsl;
    int ct; const unsigned char *cv; size_t cl;
    if (!der_next(&tp, te, &ct, &cv, &cl)) return NULL;
    if (ct == 0xA0) {
        if (!der_next(&tp, te, &ct, &cv, &cl)) return NULL;
    }
    if (ct != 0x02) return NULL;
    char *serial = nx_serial_string(cv, cl);
    obj_set(st, "\001_x_serial", v_str(serial));
    free(serial);

    if (!der_next(&tp, te, &ct, &cv, &cl) || ct != 0x30) return NULL; /* tbs sigalg */

    const unsigned char *iss_start = tp;
    if (!der_next(&tp, te, &ct, &cv, &cl) || ct != 0x30) return NULL;
    size_t iss_raw_len = (size_t)(tp - iss_start);
    char *issuer = nx_name_string(cv, cl, NULL, NULL);
    obj_set(st, "\001_x_issuer", v_str(issuer));
    free(issuer);
    obj_set(st, "\001_x_issder", nx509_buf(vm, iss_start, iss_raw_len));

    if (!der_next(&tp, te, &ct, &cv, &cl) || ct != 0x30) return NULL; /* validity */
    {
        const unsigned char *vp = cv, *ve = cv + cl;
        int vt1, vt2; const unsigned char *v1, *v2; size_t v1l, v2l;
        if (!der_next(&vp, ve, &vt1, &v1, &v1l) || !der_next(&vp, ve, &vt2, &v2, &v2l)) return NULL;
        int y1, mo1, d1, h1, mi1, s1, y2, mo2, d2, h2, mi2, s2;
        if (!nx_parse_cert_time(vt1, v1, v1l, &y1, &mo1, &d1, &h1, &mi1, &s1)) return NULL;
        if (!nx_parse_cert_time(vt2, v2, v2l, &y2, &mo2, &d2, &h2, &mi2, &s2)) return NULL;
        double ms1 = nx_time_ms(y1, mo1, d1, h1, mi1, s1);
        double ms2 = nx_time_ms(y2, mo2, d2, h2, mi2, s2);
        char b1[64], b2[64];
        nx_fmt_time(b1, sizeof(b1), ms1);
        nx_fmt_time(b2, sizeof(b2), ms2);
        obj_set(st, "\001_x_vf", v_str(b1));
        obj_set(st, "\001_x_vt", v_str(b2));
        obj_set(st, "\001_x_vfms", v_num(ms1));
        obj_set(st, "\001_x_vtms", v_num(ms2));
    }

    const unsigned char *sub_start = tp;
    if (!der_next(&tp, te, &ct, &cv, &cl) || ct != 0x30) return NULL;
    size_t sub_raw_len = (size_t)(tp - sub_start);
    char *cn = NULL, *subjemail = NULL;
    char *subject = nx_name_string(cv, cl, &cn, &subjemail);
    obj_set(st, "\001_x_subject", v_str(subject));
    free(subject);
    if (cn) { obj_set(st, "\001_x_cn", v_str(cn)); free(cn); }
    if (subjemail) { obj_set(st, "\001_x_subjemail", v_str(subjemail)); free(subjemail); }
    obj_set(st, "\001_x_subder", nx509_buf(vm, sub_start, sub_raw_len));

    const unsigned char *spki_start = tp;
    if (!der_next(&tp, te, &ct, &cv, &cl) || ct != 0x30) return NULL;
    size_t spki_len = (size_t)(tp - spki_start);
    obj_set(st, "\001_x_spki", nx509_buf(vm, spki_start, spki_len));
    {
        unsigned char *spki_copy = (unsigned char *)malloc(spki_len);
        if (spki_copy) {
            memcpy(spki_copy, spki_start, spki_len);
            Obj *pk = ncok_parse_pub_der(vm, spki_copy, spki_len);
            if (pk) obj_set(st, "\001_x_pub", v_obj(pk));
            free(spki_copy);
        }
    }

    while (tp < te) {
        const unsigned char *fs = tp;
        int ft; const unsigned char *fv; size_t fl;
        if (!der_next(&tp, te, &ft, &fv, &fl)) break;
        if (ft == 0xA3) nx_extensions_parse(vm, st, fv, fl);
        (void)fs;
    }

    int bc = obj_get(st, "\001_x_bc_ca").t == V_BOOL && obj_get(st, "\001_x_bc_ca").u.b;
    int bcp = obj_get(st, "\001_x_bc_present").t == V_BOOL && obj_get(st, "\001_x_bc_present").u.b;
    int kup = obj_get(st, "\001_x_ku_present").t == V_BOOL && obj_get(st, "\001_x_ku_present").u.b;
    int kcs = obj_get(st, "\001_x_keycertsign").t == V_BOOL && obj_get(st, "\001_x_keycertsign").u.b;
    obj_set(st, "\001_x_ca", v_bool(bcp && bc && (!kup || kcs)));

    char *fp1 = nx_fingerprint_str(st, 0);
    char *fp256 = nx_fingerprint_str(st, 1);
    char *fp512 = nx_fingerprint_str(st, 3);
    obj_set(st, "\001_x_fp1", v_str(fp1 ? fp1 : ""));
    obj_set(st, "\001_x_fp256", v_str(fp256 ? fp256 : ""));
    obj_set(st, "\001_x_fp512", v_str(fp512 ? fp512 : ""));
    free(fp1); free(fp256); free(fp512);
    return st;
}

/* ---------- constructor ---------- */
static int nx_input_der(VM *vm, Value v, unsigned char **der, size_t *dn) {
    *der = NULL; *dn = 0;
    if (v.t == V_STR) {
        char *s = value_to_cstring(vm, v);
        if (!s) return 0;
        char *label = NULL; unsigned char *dec = NULL; size_t dn2 = 0;
        int ok = ncok_pem_decode(vm, (const unsigned char *)s, strlen(s), &label, &dec, &dn2);
        free(s);
        if (ok && label && !strcmp(label, "CERTIFICATE")) {
            free(label); *der = dec; *dn = dn2; return 1;
        }
        free(label); free(dec); return 0;
    }
    if (v.t == V_OBJ && v.u.o &&
        (v.u.o->is_arraybuffer || v.u.o->ta_kind > 0 || v.u.o->is_dataview)) {
        size_t n = 0; unsigned char *raw = crypto_bs_copy(v, &n);
        if (!raw) return 0;
        if (ncok_is_pem(raw, n)) {
            char *label = NULL; unsigned char *dec = NULL; size_t dn2 = 0;
            int ok = ncok_pem_decode(vm, raw, n, &label, &dec, &dn2);
            free(raw); free(label);
            if (ok) { *der = dec; *dn = dn2; return 1; }
            free(dec); return 0;
        }
        *der = raw; *dn = n; return 1;
    }
    return -1;
}

static Value nx509_construct(VM *vm, Value thisv, int argc, Value *argv) {
    if (!vm->native_constructing || thisv.t != V_OBJ || !thisv.u.o) {
        vm_throw_type(vm, "Class constructor X509Certificate cannot be invoked without 'new'");
        return v_undef();
    }
    if (argc < 1) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE",
                        "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, or DataView. Received undefined");
        return v_undef();
    }
    unsigned char *der = NULL; size_t dn = 0;
    int inok = nx_input_der(vm, argv[0], &der, &dn);
    if (inok < 0) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE",
                        "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, or DataView.");
        return v_undef();
    }
    if (!inok) {
        modn_throw_code(vm, "Error", "ERR_OSSL_PEM_NO_START_LINE",
                        "error:0480006C:PEM routines::no start line");
        return v_undef();
    }
    Obj *st = nx509_parse_der(vm, der, dn);
    free(der);
    if (!st) {
        modn_throw_code(vm, "Error", "ERR_OSSL_PEM_NO_START_LINE",
                        "error:0480006C:PEM routines::no start line");
        return v_undef();
    }
    thisv.u.o->helper_items = v_obj(st);
    return thisv;
}

/* ---------- signature verification ---------- */
static int nx509_verify_sig(VM *vm, Obj *st, Obj *pkey) {
    unsigned char *tbs = NULL, *sig = NULL;
    size_t tbsn = 0, siglen = 0;
    if (!nx509_get_bytes(st, "\001_x_tbs", &tbs, &tbsn)) return 0;
    if (!nx509_get_bytes(st, "\001_x_sig", &sig, &siglen)) { free(tbs); return 0; }
    Value skv = obj_get(st, "\001_x_sigkey");
    const char *sk = (skv.t == V_STR && skv.u.s) ? skv.u.s : "";
    int hw = (obj_get(st, "\001_x_sighw").t == V_NUM) ? (int)obj_get(st, "\001_x_sighw").u.n : -1;
    const char *pk = ncok_ctype(vm, pkey);
    int ok = 0;
    if (!strcmp(sk, "ed25519")) {
        if (!strcmp(pk, "ed25519")) ok = ncok_verify_raw(vm, pkey, hw, tbs, tbsn, sig, siglen, 1, 0) > 0;
    } else if (!strcmp(sk, "rsa") || !strcmp(sk, "ec")) {
        if (!strcmp(pk, sk) && hw >= 0) ok = ncok_verify_raw(vm, pkey, hw, tbs, tbsn, sig, siglen, 1, 0) > 0;
    } else if (!strcmp(sk, "pss")) {
        if ((!strcmp(pk, "rsa") || !strcmp(pk, "rsa-pss")) && hw >= 0) {
            RBig N, E;
            if (ncok_rsa_pub_parts(pkey, &N, &E)) {
                int salt = (obj_get(st, "\001_x_psssalt").t == V_NUM) ? (int)obj_get(st, "\001_x_psssalt").u.n : 20;
                ok = rsa_pss_verify(vm, hw, salt, tbs, tbsn, &N, rb_bitlen(&N), &E, sig, siglen);
            }
        }
    }
    free(tbs); free(sig);
    return ok;
}

static Value nx509_check_private(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *st = nx509_state(thisv);
    if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1 || argv[0].t != V_OBJ || !ncko_is_keyobject(vm, argv[0])) {
        char b[128], msg[300];
        snprintf(msg, sizeof(msg), "The \"pkey\" argument must be an instance of KeyObject. Received %s",
                 nx_arg_desc(argc > 0 ? argv[0] : v_undef(), b, sizeof(b)));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    int k = ncok_kind(vm, argv[0]);
    if (k != 2) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE",
                        "The argument 'pkey' is invalid. Received non-private KeyObject");
        return v_undef();
    }
    Value pubv = obj_get(st, "\001_x_pub");
    if (pubv.t != V_OBJ || !pubv.u.o) return v_bool(0);
    Value derived = ncok_public_from_priv(vm, argv[0].u.o);
    if (derived.t != V_OBJ || !derived.u.o) return v_bool(0);
    const char *asym = ncok_ctype(vm, pubv.u.o);
    if (strcmp(asym, ncok_ctype(vm, derived.u.o))) return v_bool(0);
    const char *type = "spki";
    unsigned char *a = NULL, *b = NULL; size_t an = 0, bn = 0; const char *err = NULL;
    int ok = ncok_build_der(vm, pubv.u.o, type, "public", &a, &an, &err)
          && ncok_build_der(vm, derived.u.o, type, "public", &b, &bn, &err);
    int eq = ok && an == bn && (an == 0 || memcmp(a, b, an) == 0);
    free(a); free(b);
    return v_bool(eq);
}

static Value nx509_check_issued(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *st = nx509_state(thisv);
    if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) {
        char b[128], msg[300];
        snprintf(msg, sizeof(msg), "The \"otherCert\" argument must be an instance of X509Certificate. Received %s",
                 nx_arg_desc(argc > 0 ? argv[0] : v_undef(), b, sizeof(b)));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    Obj *other = nx509_state(argv[0]);
    if (!other) {
        char b[128], msg[300];
        snprintf(msg, sizeof(msg), "The \"otherCert\" argument must be an instance of X509Certificate. Received %s",
                 nx_arg_desc(argv[0], b, sizeof(b)));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    if (other == st) return v_bool(0);
    unsigned char *iss = NULL, *sub = NULL; size_t issn = 0, subn = 0;
    if (!nx509_get_bytes(st, "\001_x_issder", &iss, &issn)
        || !nx509_get_bytes(other, "\001_x_subder", &sub, &subn)) {
        free(iss); free(sub); return v_bool(0);
    }
    int match = issn == subn && (issn == 0 || memcmp(iss, sub, issn) == 0);
    free(iss); free(sub);
    if (!match) return v_bool(0);
    if (obj_get(other, "\001_x_ku_present").t == V_BOOL && obj_get(other, "\001_x_ku_present").u.b) {
        if (!(obj_get(other, "\001_x_keycertsign").t == V_BOOL && obj_get(other, "\001_x_keycertsign").u.b))
            return v_bool(0);
    }
    unsigned char *aki = NULL, *ski = NULL; size_t akin = 0, skin = 0;
    int has_aki = nx509_get_bytes(st, "\001_x_aki", &aki, &akin);
    int has_ski = nx509_get_bytes(other, "\001_x_ski", &ski, &skin);
    if (has_aki && has_ski) {
        match = akin == skin && (akin == 0 || memcmp(aki, ski, akin) == 0);
    }
    free(aki); free(ski);
    return v_bool(match);
}

/* ---------- host / email / IP checks ---------- */
static int nx_ci_eq_n(const char *a, size_t an, const char *b, size_t bn) {
    if (an != bn) return 0;
    for (size_t i = 0; i < an; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    }
    return 1;
}

static int nx_glob_match(const char *pat, size_t pn, const char *host, size_t hn,
                         int wild, int partial, int multi) {
    if (!wild) return nx_ci_eq_n(pat, pn, host, hn);
    size_t pi = 0, hi = 0;
    while (pi < pn && hi < hn) {
        if (pat[pi] == '*') {
            if (!partial) {
                /* only a whole-label leading wildcard is allowed */
                if (!(pi == 0 && pn > 1 && pat[1] == '.')) return 0;
            }
            size_t start = hi;
            int must_one = (pi + 1 < pn && pat[pi + 1] == '.');
            if (must_one) start = hi + 1;
            for (size_t k = start; k <= hn; k++) {
                if (k > hi && host[k - 1] == '.' && !multi) break;
                if (nx_glob_match(pat + pi + 1, pn - pi - 1, host + k, hn - k, wild, partial, multi))
                    return 1;
            }
            return 0;
        }
        if (tolower((unsigned char)pat[pi]) != tolower((unsigned char)host[hi])) return 0;
        pi++; hi++;
    }
    if (pi == pn && hi == hn) return 1;
    while (pi < pn && pat[pi] == '*') pi++;
    return pi == pn && hi == hn;
}

static int nx_host_match(const char *pat, const char *host, int wild, int partial, int multi) {
    if (!pat || !host) return 0;
    size_t pn = strlen(pat), hn = strlen(host);
    if (!wild) return nx_ci_eq_n(pat, pn, host, hn);
    if (pat[0] == '*' && pat[1] == '.' && pat[2] != 0) {
        size_t sfx = pn - 1; /* ".example.com" */
        if (hn <= sfx) return 0;
        if (!nx_ci_eq_n(pat + 1, sfx, host + (hn - sfx), sfx)) return 0;
        size_t prelen = hn - sfx;
        if (prelen == 0) return 0;
        if (!multi && memchr(host, '.', prelen)) return 0;
        return 1;
    }
    return nx_glob_match(pat, pn, host, hn, wild, partial, multi);
}

static Value nx509_check_host(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *st = nx509_state(thisv);
    if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1 || argv[0].t != V_STR) {
        char b[128], msg[300];
        snprintf(msg, sizeof(msg), "The \"name\" argument must be of type string. Received %s",
                 nx_arg_desc(argc > 0 ? argv[0] : v_undef(), b, sizeof(b)));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    const char *host = argv[0].u.s ? argv[0].u.s : "";
    int subj = 0, wild = 1, partial = 1, multi = 0;
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value sv = get_property(vm, argv[1], "subject");
        if (vm_stopped(vm)) return v_undef();
        if (sv.t == V_STR && sv.u.s) {
            if (!strcmp(sv.u.s, "always")) subj = 1;
            else if (!strcmp(sv.u.s, "never")) subj = 2;
            else if (!strcmp(sv.u.s, "default")) subj = 0;
            else {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE",
                                "The property 'options.subject' is invalid.");
                return v_undef();
            }
        }
        Value wv = get_property(vm, argv[1], "wildcards");
        if (vm_stopped(vm)) return v_undef();
        if (wv.t != V_UNDEF) wild = (wv.t == V_BOOL ? wv.u.b : value_to_bool(wv));
        Value pv = get_property(vm, argv[1], "partialWildcards");
        if (vm_stopped(vm)) return v_undef();
        if (pv.t != V_UNDEF) partial = (pv.t == V_BOOL ? pv.u.b : value_to_bool(pv));
        Value mv = get_property(vm, argv[1], "multiLabelWildcards");
        if (vm_stopped(vm)) return v_undef();
        if (mv.t != V_UNDEF) multi = (mv.t == V_BOOL ? mv.u.b : value_to_bool(mv));
    }
    Value dns = obj_get(st, "\001_x_dns");
    if (dns.t == V_OBJ && dns.u.o) {
        for (int i = 0; i < dns.u.o->len; i++) {
            Value it = dns.u.o->items[i];
            if (it.t == V_STR && it.u.s && nx_host_match(it.u.s, host, wild, partial, multi))
                return it;
        }
    }
    int has_san = obj_get(st, "\001_x_sanpresent").t == V_BOOL && obj_get(st, "\001_x_sanpresent").u.b;
    if (subj == 2 || (subj == 0 && has_san)) return v_undef();
    Value cn = obj_get(st, "\001_x_cn");
    if (cn.t == V_STR && cn.u.s && nx_host_match(cn.u.s, host, wild, partial, multi))
        return cn;
    return v_undef();
}

static Value nx509_check_email(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *st = nx509_state(thisv);
    if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1 || argv[0].t != V_STR) {
        char b[128], msg[300];
        snprintf(msg, sizeof(msg), "The \"email\" argument must be of type string. Received %s",
                 nx_arg_desc(argc > 0 ? argv[0] : v_undef(), b, sizeof(b)));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    const char *email = argv[0].u.s ? argv[0].u.s : "";
    Value ev = obj_get(st, "\001_x_emails");
    if (ev.t == V_OBJ && ev.u.o) {
        for (int i = 0; i < ev.u.o->len; i++) {
            Value it = ev.u.o->items[i];
            if (it.t == V_STR && it.u.s && !strcmp(it.u.s, email))
                return it;
        }
    }
    Value se = obj_get(st, "\001_x_subjemail");
    if (se.t == V_STR && se.u.s && !strcmp(se.u.s, email))
        return se;
    Value cn = obj_get(st, "\001_x_cn");
    if (cn.t == V_STR && cn.u.s && strchr(cn.u.s, '@') && !strcmp(cn.u.s, email))
        return cn;
    return v_undef();
}

static Value nx509_check_ip(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *st = nx509_state(thisv);
    if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (argc < 1 || argv[0].t != V_STR) {
        char b[128], msg[300];
        snprintf(msg, sizeof(msg), "The \"ip\" argument must be of type string. Received %s",
                 nx_arg_desc(argc > 0 ? argv[0] : v_undef(), b, sizeof(b)));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    const char *s = argv[0].u.s ? argv[0].u.s : "";
    unsigned char probe[16];
    int af = AF_INET;
    if (inet_pton(AF_INET, s, probe) != 1) {
        af = AF_INET6;
        if (inet_pton(AF_INET6, s, probe) != 1) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Invalid IP");
            return v_undef();
        }
    }
    size_t want = af == AF_INET ? 4 : 16;
    Value ips = obj_get(st, "\001_x_ips");
    if (ips.t == V_OBJ && ips.u.o) {
        for (int i = 0; i < ips.u.o->len; i++) {
            Value it = ips.u.o->items[i];
            unsigned char *b = NULL; size_t bn = 0;
            if (it.t == V_OBJ && it.u.o && crypto_bs_copy(it, &bn)) {
                b = crypto_bs_copy(it, &bn);
                if (b && bn == want && memcmp(b, probe, want) == 0) {
                    free(b);
                    return argv[0];
                }
                free(b);
            }
        }
    }
    return v_undef();
}

/* ---------- legacy object ---------- */
static Obj *nx509_dn_obj(VM *vm, const char *s) {
    Obj *o = obj_new(OBJ_OBJECT);
    if (vm->object_proto) o->proto = vm->object_proto;
    if (!s) return o;
    const char *p = s;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t ln = nl ? (size_t)(nl - p) : strlen(p);
        const char *eq = memchr(p, '=', ln);
        if (eq && eq > p) {
            char *k = xstrndup(p, (size_t)(eq - p));
            char *val = xstrndup(eq + 1, ln - (size_t)(eq - p) - 1);
            obj_set(o, k, v_str(val));
            free(k); free(val);
        }
        if (!nl) break;
        p = nl + 1;
    }
    return o;
}

static Value nx509_to_legacy(VM *vm, Value thisv) {
    Obj *st = nx509_state(thisv);
    if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Obj *o = obj_new(OBJ_OBJECT);
    if (vm->object_proto) o->proto = vm->object_proto;
    Value sv = obj_get(st, "\001_x_subject");
    Value iv = obj_get(st, "\001_x_issuer");
    obj_set(o, "subject", v_obj(nx509_dn_obj(vm, sv.t == V_STR ? sv.u.s : "")));
    obj_set(o, "issuer", v_obj(nx509_dn_obj(vm, iv.t == V_STR ? iv.u.s : "")));
    if (obj_get(st, "\001_x_sanpresent").t == V_BOOL && obj_get(st, "\001_x_sanpresent").u.b) {
        Value sd = obj_get(st, "\001_x_sandisp");
        if (sd.t == V_STR) obj_set(o, "subjectaltname", sd);
    }
    obj_set(o, "ca", v_bool(obj_get(st, "\001_x_ca").t == V_BOOL && obj_get(st, "\001_x_ca").u.b));
    Value pubv = obj_get(st, "\001_x_pub");
    if (pubv.t == V_OBJ && pubv.u.o) {
        const char *asym = ncok_ctype(vm, pubv.u.o);
        if (!strcmp(asym, "rsa")) {
            RBig N, E;
            if (rsa_big_prop(pubv.u.o, "__rsa_n", &N, NULL)
                && rsa_big_prop(pubv.u.o, "__rsa_e", &E, NULL)) {
                size_t nn = 0; unsigned char *nb = rb_to_be_alloc(&N, &nn);
                Buf hb; buf_init(&hb); nx_hex_upper(nb, nn, &hb);
                char *ns = buf_take(&hb);
                obj_set(o, "modulus", v_str(ns));
                free(ns); free(nb);
                obj_set(o, "bits", v_num((double)rb_bitlen(&N)));
                size_t en = 0; unsigned char *eb = rb_to_be_alloc(&E, &en);
                size_t eoff = 0;
                while (en - eoff > 1 && eb[eoff] == 0) eoff++;
                Buf bh; buf_init(&bh);
                if (en > eoff) {
                    buf_append(&bh, "0x");
                    char fh[4];
                    snprintf(fh, sizeof(fh), "%X", (unsigned)eb[eoff]);
                    buf_append(&bh, fh);
                    if (en - eoff > 1) nx_hex_upper(eb + eoff + 1, en - eoff - 1, &bh);
                }
                else buf_append(&bh, "0x0");
                char *es = buf_take(&bh);
                obj_set(o, "exponent", v_str(es));
                free(es); free(eb);
                Value spki = obj_get(st, "\001_x_spki");
                if (spki.t == V_OBJ) obj_set(o, "pubkey", spki);
            }
        } else if (!strcmp(asym, "ec")) {
            Value cv = obj_get(pubv.u.o, "__ec_curve");
            int cid = (cv.t == V_STR && cv.u.s) ? ec_curve_id(cv.u.s) : -1;
            if (cid >= 0 && cid < 3) {
                int bytes = ec_specs[cid].bytes;
                unsigned char x[128], y[128], pt[1 + 256];
                if (ncok_get_fixed(pubv.u.o, "__ec_x", x, (size_t)bytes)
                    && ncok_get_fixed(pubv.u.o, "__ec_y", y, (size_t)bytes)) {
                    pt[0] = 0x04; memcpy(pt + 1, x, (size_t)bytes); memcpy(pt + 1 + bytes, y, (size_t)bytes);
                    obj_set(o, "bits", v_num((double)ec_specs[cid].bits));
                    obj_set(o, "pubkey", nx509_buf(vm, pt, (size_t)(1 + 2 * bytes)));
                    static const char *an[] = {"prime256v1", "secp384r1", "secp521r1"};
                    static const char *nn[] = {"P-256", "P-384", "P-521"};
                    obj_set(o, "asn1Curve", v_str(an[cid]));
                    obj_set(o, "nistCurve", v_str(nn[cid]));
                }
            }
        }
    }
    obj_set(o, "valid_from", obj_get(st, "\001_x_vf"));
    obj_set(o, "valid_to", obj_get(st, "\001_x_vt"));
    obj_set(o, "fingerprint", obj_get(st, "\001_x_fp1"));
    obj_set(o, "fingerprint256", obj_get(st, "\001_x_fp256"));
    obj_set(o, "fingerprint512", obj_get(st, "\001_x_fp512"));
    if (obj_get(st, "\001_x_eku_present").t == V_BOOL && obj_get(st, "\001_x_eku_present").u.b) {
        obj_set(o, "ext_key_usage", obj_get(st, "\001_x_eku"));
    }
    obj_set(o, "serialNumber", obj_get(st, "\001_x_serial"));
    obj_set(o, "raw", obj_get(st, "\001_x_raw"));
    return v_obj(o);
}

/* ---------- prototype / native dispatch ---------- */
static Obj *nx509_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_nx509_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    static const struct { const char *name; int mode; } meths[] = {
        {"toString", 13907}, {"toJSON", 13908}, {"toLegacyObject", 13909},
        {"checkHost", 13901}, {"checkEmail", 13902}, {"checkIP", 13903},
        {"checkIssued", 13904}, {"checkPrivateKey", 13905}, {"verify", 13906},
        {NULL, 0}
    };
    for (int i = 0; meths[i].name; i++) {
        Value fn = modn_new_fn(meths[i].name, (double)meths[i].mode);
        obj_define_data(p, meths[i].name, fn, 1, 0, 1);
    }
    static const struct { const char *name; int mode; } getters[] = {
        {"subject", 13910}, {"subjectAltName", 13911}, {"issuer", 13912},
        {"issuerCertificate", 13913}, {"infoAccess", 13914}, {"validFrom", 13915},
        {"validTo", 13916}, {"validFromDate", 13917}, {"validToDate", 13918},
        {"fingerprint", 13919}, {"fingerprint256", 13920}, {"fingerprint512", 13921},
        {"keyUsage", 13922}, {"serialNumber", 13923}, {"raw", 13924},
        {"publicKey", 13925}, {"ca", 13926}, {NULL, 0}
    };
    for (int i = 0; getters[i].name; i++) {
        Value g = modn_new_fn(getters[i].name, (double)getters[i].mode);
        obj_define_accessor(p, getters[i].name, g, v_undef());
        Prop *pr = obj_find_prop(p, getters[i].name);
        if (pr) { pr->enumerable = 0; pr->configurable = 1; }
    }
    env_define(vm->global, "\001_nx509_proto", v_obj(p));
    return p;
}

static Value nx509_make_ctor(VM *vm) {
    Value cv = env_get(vm->global, "\001_nx509_ctor");
    if (cv.t == V_OBJ && cv.u.o) return cv;
    Obj *p = nx509_proto(vm);
    Value ctor = modn_new_fn("X509Certificate", 13900);
    if (ctor.t == V_OBJ && ctor.u.o) {
        obj_define_data(ctor.u.o, "prototype", v_obj(p), 0, 0, 0);
        obj_define_data(p, "constructor", ctor, 1, 0, 1);
    }
    env_define(vm->global, "\001_nx509_ctor", ctor);
    return ctor;
}

static Value nx509_getter(VM *vm, Value thisv, int mode) {
    Obj *st = nx509_state(thisv);
    if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    switch (mode) {
        case 13910: return obj_get(st, "\001_x_subject");
        case 13911: {
            if (!(obj_get(st, "\001_x_sanpresent").t == V_BOOL && obj_get(st, "\001_x_sanpresent").u.b))
                return v_undef();
            return obj_get(st, "\001_x_sandisp");
        }
        case 13912: return obj_get(st, "\001_x_issuer");
        case 13913: case 13914: return v_undef();
        case 13915: return obj_get(st, "\001_x_vf");
        case 13916: return obj_get(st, "\001_x_vt");
        case 13917: return make_date(vm, obj_get(st, "\001_x_vfms").u.n);
        case 13918: return make_date(vm, obj_get(st, "\001_x_vtms").u.n);
        case 13919: return obj_get(st, "\001_x_fp1");
        case 13920: return obj_get(st, "\001_x_fp256");
        case 13921: return obj_get(st, "\001_x_fp512");
        case 13922: {
            if (!(obj_get(st, "\001_x_eku_present").t == V_BOOL && obj_get(st, "\001_x_eku_present").u.b))
                return v_undef();
            return obj_get(st, "\001_x_eku");
        }
        case 13923: return obj_get(st, "\001_x_serial");
        case 13924: return obj_get(st, "\001_x_raw");
        case 13925: {
            Value pv = obj_get(st, "\001_x_pub");
            return (pv.t == V_OBJ) ? pv : v_undef();
        }
        case 13926: return obj_get(st, "\001_x_ca");
    }
    return v_undef();
}

static Value nx509_native(VM *vm, Value thisv, int argc, Value *argv, double mode,
                          const char *name, Obj *fn) {
    (void)name; (void)fn;
    int m = (int)mode;
    if (m == 13900) return nx509_construct(vm, thisv, argc, argv);
    if (m >= 13910 && m <= 13926) return nx509_getter(vm, thisv, m);
    Obj *st = nx509_state(thisv);
    if (m >= 13901 && m <= 13909) {
        if (!st) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    }
    if (m == 13901) return nx509_check_host(vm, thisv, argc, argv);
    if (m == 13902) return nx509_check_email(vm, thisv, argc, argv);
    if (m == 13903) return nx509_check_ip(vm, thisv, argc, argv);
    if (m == 13904) return nx509_check_issued(vm, thisv, argc, argv);
    if (m == 13905) return nx509_check_private(vm, thisv, argc, argv);
    if (m == 13906) {
        if (argc < 1 || argv[0].t != V_OBJ || !ncko_is_keyobject(vm, argv[0])) {
            char b[128], msg[300];
            snprintf(msg, sizeof(msg), "The \"pkey\" argument must be an instance of KeyObject. Received %s",
                     nx_arg_desc(argc > 0 ? argv[0] : v_undef(), b, sizeof(b)));
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
        if (ncok_kind(vm, argv[0]) != 1) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE",
                            "The argument 'pkey' is invalid. Received non-public KeyObject");
            return v_undef();
        }
        return v_bool(nx509_verify_sig(vm, st, argv[0].u.o));
    }
    if (m == 13907 || m == 13908) {
        unsigned char *raw = NULL; size_t rawn = 0;
        if (!nx509_get_bytes(st, "\001_x_raw", &raw, &rawn)) return v_undef();
        Value res = ncok_pem_encode(vm, "CERTIFICATE", raw, rawn);
        free(raw);
        return res;
    }
    if (m == 13909) return nx509_to_legacy(vm, thisv);
    return v_undef();
}
