/* c-JSC Node dns builtin: lookup via getaddrinfo/getnameinfo and a small
 * pure C DNS wire-format resolver for resolve and reverse. Pure C99/libc. */
#define DN_MAX_SERVERS 4
typedef struct DnRes {
    Obj *obj;
    char servers[DN_MAX_SERVERS][64];
    int nservers;
    int timeout_ms;
} DnRes;

static DnRes dns_default_res;
static int dns_default_ready = 0;
#define DN_MAX_RESOLVERS 32
static DnRes *dns_resolvers[DN_MAX_RESOLVERS];
static int dns_resolver_count = 0;
static unsigned short dns_txid = 0x4a11;
static char dn_result_order[16] = "verbatim";

static void dns_load_resolv(void) {
    if (dns_default_ready) return;
    dns_default_ready = 1;
    dns_default_res.obj = NULL; dns_default_res.nservers = 0; dns_default_res.timeout_ms = 3000;
    FILE *f = fopen("/etc/resolv.conf", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof(line), f)) {
            char *p = line;
            while (*p == ' ' || *p == '\t') p++;
            if (strncmp(p, "nameserver", 10) != 0) continue;
            p += 10;
            while (*p == ' ' || *p == '\t') p++;
            char srv[64]; int n = 0;
            while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '#' && n < 63) srv[n++] = *p++;
            srv[n] = 0;
            if (n > 0 && dns_default_res.nservers < DN_MAX_SERVERS) snprintf(dns_default_res.servers[dns_default_res.nservers++], 64, "%s", srv);
        }
        fclose(f);
    }
    if (dns_default_res.nservers == 0) { snprintf(dns_default_res.servers[0], 64, "127.0.0.1"); dns_default_res.nservers = 1; }
}
static int dn_is_ip(const char *s, int *family) {
    unsigned char buf[16];
    if (inet_pton(AF_INET, s ? s : "", buf) == 1) { if (family) *family = AF_INET; return 1; }
    if (inet_pton(AF_INET6, s ? s : "", buf) == 1) { if (family) *family = AF_INET6; return 1; }
    return 0;
}
static Value dn_make_err(VM *vm, const char *code, const char *syscall, const char *host, const char *detail) {
    char msg[512];
    if (detail && *detail) snprintf(msg, sizeof(msg), "%s %s %s", syscall ? syscall : "getaddrinfo", code ? code : "ENOTFOUND", detail);
    else snprintf(msg, sizeof(msg), "%s %s %s", syscall ? syscall : "getaddrinfo", code ? code : "ENOTFOUND", host ? host : "");
    Value e = modx_make_error(vm, "Error", msg, code ? code : "ENOTFOUND");
    if (e.t == V_OBJ && e.u.o) {
        if (syscall) obj_set(e.u.o, "syscall", v_str(syscall));
        if (host) obj_set(e.u.o, "hostname", v_str(host));
    }
    return e;
}
static Value dn_schedule_cb_job(VM *vm, Value cb, Value err, int nvals, Value *vals) {
    if (!value_is_callable_value(cb)) return v_undef();
    Obj *job = obj_new(OBJ_OBJECT);
    obj_set(job, "cb", cb);
    Obj *args = obj_new(OBJ_ARRAY);
    array_push_raw(args, err);
    for (int i = 0; i < nvals; i++) array_push_raw(args, vals[i]);
    obj_set(job, "args", v_obj(args));
    task_push_fn(vm, modx_fn(vm, "dnsCallback", 12590, v_obj(job)), 0, NULL);
    return v_undef();
}
static Value dn_settle_promise_job(VM *vm, Value promise, Value err, Value val) {
    Obj *job = obj_new(OBJ_OBJECT);
    obj_set(job, "promise", promise);
    if (err.t != V_UNDEF) obj_set(job, "err", err);
    obj_set(job, "value", val);
    task_push_fn(vm, modx_fn(vm, "dnsSettle", 12591, v_obj(job)), 0, NULL);
    return promise;
}
static int dn_read_u16(const unsigned char *b, int len, int off) {
    if (off < 0 || off + 2 > len) return -1;
    return ((int)b[off] << 8) | b[off + 1];
}
static unsigned long dn_read_u32(const unsigned char *b, int len, int off) {
    if (off < 0 || off + 4 > len) return 0;
    return ((unsigned long)b[off] << 24) | ((unsigned long)b[off + 1] << 16) | ((unsigned long)b[off + 2] << 8) | b[off + 3];
}
static int dn_skip_name(const unsigned char *b, int len, int *pos) {
    int p = *pos, jumps = 0;
    while (p < len) {
        unsigned c = b[p];
        if (c == 0) { p++; *pos = p; return 0; }
        if ((c & 0xC0) == 0xC0) { if (p + 1 >= len) return -1; p += 2; *pos = p; return 0; }
        if (c & 0xC0) return -1;
        p += 1 + (int)c;
        if (p > len) return -1;
        if (++jumps > 512) return -1;
    }
    return -1;
}
static int dn_read_name(const unsigned char *b, int len, int *pos, char *out, int outsz) {
    int p = *pos, jumped = 0, first_end = -1, depth = 0, ol = 0;
    if (outsz <= 0) return -1;
    while (p < len) {
        unsigned c = b[p];
        if (c == 0) {
            p++;
            if (!jumped) first_end = p;
            break;
        }
        if ((c & 0xC0) == 0xC0) {
            if (p + 1 >= len) return -1;
            int ptr = ((int)(c & 0x3F) << 8) | b[p + 1];
            if (!jumped) first_end = p + 2;
            jumped = 1;
            if (++depth > 24) return -1;
            p = ptr;
            continue;
        }
        if (c & 0xC0) return -1;
        p++;
        if (p + (int)c > len) return -1;
        if (ol > 0 && ol < outsz - 1) out[ol++] = '.';
        if (ol + (int)c >= outsz) return -1;
        memcpy(out + ol, b + p, (size_t)c);
        ol += (int)c;
        p += (int)c;
        if (++depth > 256) return -1;
    }
    out[ol] = 0;
    if (first_end < 0) return -1;
    *pos = first_end;
    return 0;
}
static int dn_build_qname(const char *name, Buf *out) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", name ? name : "");
    size_t l = strlen(tmp);
    while (l > 0 && tmp[l - 1] == '.') tmp[--l] = 0;
    if (l == 0) { buf_putc(out, 0); return 0; }
    if (l >= 254) return -1;
    const char *p = tmp;
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t ll = dot ? (size_t)(dot - p) : strlen(p);
        if (ll == 0 || ll > 63) return -1;
        buf_putc(out, (char)ll);
        buf_append_n(out, p, ll);
        if (!dot) break;
        p = dot + 1;
    }
    buf_putc(out, 0);
    return 0;
}
static int dn_last_error = 0;
static int dn_exchange(const char *server, const unsigned char *query, int qlen, int timeout_ms, unsigned char *resp, int respcap) {
    dn_last_error = 0;
    int fam = AF_INET;
    unsigned char abuf[16];
    int pfamily = 0;
    if (inet_pton(AF_INET, server, abuf) == 1) pfamily = AF_INET;
    else if (inet_pton(AF_INET6, server, abuf) == 1) pfamily = AF_INET6;
    else return -1;
    fam = pfamily;
    int fd = socket(fam, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    struct sockaddr_storage ss; socklen_t sl;
    memset(&ss, 0, sizeof(ss));
    if (fam == AF_INET) {
        struct sockaddr_in *a = (struct sockaddr_in *)&ss;
        a->sin_family = AF_INET; a->sin_port = htons(53); memcpy(&a->sin_addr, abuf, 4);
        sl = sizeof(*a);
    } else {
        struct sockaddr_in6 *a = (struct sockaddr_in6 *)&ss;
        a->sin6_family = AF_INET6; a->sin6_port = htons(53); memcpy(&a->sin6_addr, abuf, 16);
        sl = sizeof(*a);
    }
    if (connect(fd, (struct sockaddr *)&ss, sl) != 0) { dn_last_error = errno; close(fd); return -3; }
    ssize_t sn = send(fd, query, (size_t)qlen, 0);
    if (sn != (ssize_t)qlen) { dn_last_error = errno; close(fd); return -3; }
    int waited = 0;
    while (waited < timeout_ms) {
        fd_set rfds; FD_ZERO(&rfds); FD_SET(fd, &rfds);
        int step = timeout_ms - waited; if (step > 500) step = 500;
        struct timeval tv; tv.tv_sec = step / 1000; tv.tv_usec = (step % 1000) * 1000;
        int sr = select(fd + 1, &rfds, NULL, NULL, &tv);
        waited += step;
        if (sr < 0) { if (errno == EINTR) continue; break; }
        if (sr == 0) continue;
        ssize_t rn = recvfrom(fd, resp, (size_t)respcap, 0, NULL, NULL);
        if (rn > 0) {
            if (rn >= 2 && resp[0] == query[0] && resp[1] == query[1]) { close(fd); return (int)rn; }
            continue;
        }
        if (rn < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) continue;
        if (rn < 0) dn_last_error = errno;
        break;
    }
    close(fd);
    return dn_last_error ? -3 : -2;
}
static int dn_qtype_from_name(const char *s) {
    if (!s || !*s) return 1;
    if (!strcasecmp(s, "A")) return 1;
    if (!strcasecmp(s, "NS")) return 2;
    if (!strcasecmp(s, "CNAME")) return 5;
    if (!strcasecmp(s, "SOA")) return 6;
    if (!strcasecmp(s, "PTR")) return 12;
    if (!strcasecmp(s, "MX")) return 15;
    if (!strcasecmp(s, "TXT")) return 16;
    if (!strcasecmp(s, "AAAA")) return 28;
    if (!strcasecmp(s, "SRV")) return 33;
    if (!strcasecmp(s, "ANY")) return 255;
    if (!strcasecmp(s, "CAA")) return 257;
    if (!strcasecmp(s, "NAPTR")) return 35;
    if (!strcasecmp(s, "TLSA")) return 52;
    return -1;
}
static const char *dn_qtype_label(int t) {
    switch (t) {
        case 1: return "A"; case 2: return "NS"; case 5: return "CNAME"; case 6: return "SOA";
        case 12: return "PTR"; case 15: return "MX"; case 16: return "TXT"; case 28: return "AAAA";
        case 33: return "SRV"; case 35: return "NAPTR"; case 255: return "ANY"; case 257: return "CAA";
    }
    return "A";
}
static int dn_rcode_error(int rcode, const char **code) {
    switch (rcode) {
        case 0: *code = "ENODATA"; return 0;
        case 1: *code = "EFORMERR"; return 1;
        case 2: *code = "ESERVFAIL"; return 1;
        case 3: *code = "ENOTFOUND"; return 1;
        case 4: *code = "ENOTIMP"; return 1;
        case 5: *code = "EREFUSED"; return 1;
    }
    *code = "EBADRESP"; return 1;
}
static void dn_append_txt(VM *vm, Obj *arr, const unsigned char *msg, int rdlen, int rdoff) {
    Obj *inner = obj_new(OBJ_ARRAY);
    int p = rdoff, end = rdoff + rdlen;
    while (p < end) {
        int l = msg[p++];
        if (p + l > end) break;
        char *s = (char *)xmalloc((size_t)l + 1);
        memcpy(s, msg + p, (size_t)l); s[l] = 0;
        array_push_raw(inner, v_str(s));
        free(s);
        p += l;
    }
    array_push_raw(arr, v_obj(inner));
}
static int dn_exec_query(VM *vm, DnRes *res, const char *host, int qtype, int with_ttl, Value *out, int depth) {
    if (depth > 4) { *out = dn_make_err(vm, "ECNAME", "queryA", host, host); return -1; }
    if (!res || res->nservers <= 0) { *out = dn_make_err(vm, "ENOTFOUND", "queryA", host, host); return -1; }
    Buf q; buf_init(&q);
    unsigned char hdr[12]; memset(hdr, 0, sizeof(hdr));
    dns_txid = (unsigned short)(dns_txid + 0x1f3d);
    hdr[0] = (unsigned char)(dns_txid >> 8); hdr[1] = (unsigned char)(dns_txid & 0xff);
    hdr[2] = 0x01; hdr[3] = 0x00; /* RD */
    hdr[5] = 1;
    buf_append_n(&q, (const char *)hdr, 12);
    if (dn_build_qname(host, &q) != 0) {
        free(q.data);
        *out = dn_make_err(vm, "EBADNAME", "queryA", host, host);
        return -1;
    }
    char tt[4] = { 0, (char)qtype, 0, 1 };
    buf_append_n(&q, tt, 4);
    unsigned char resp[8192]; int rlen = -2;
    for (int attempt = 0; attempt < res->nservers && rlen == -2; attempt++) {
        int to = res->timeout_ms > 0 ? res->timeout_ms / res->nservers : 1500;
        if (to < 400) to = 400;
        rlen = dn_exchange(res->servers[attempt], (const unsigned char *)q.data, (int)q.len, to, resp, sizeof(resp));
    }
    free(q.data);
    if (rlen < 12) {
        const char *ecode = "ETIMEOUT";
        if (dn_last_error == ECONNREFUSED) ecode = "ECONNREFUSED";
        else if (dn_last_error == EHOSTUNREACH) ecode = "EHOSTUNREACH";
        else if (dn_last_error == ENETUNREACH) ecode = "ENETUNREACH";
        *out = dn_make_err(vm, ecode, "queryA", host, host);
        return -1;
    }
    int rcode = resp[3] & 0x0F;
    int qd = dn_read_u16(resp, rlen, 4);
    int an = dn_read_u16(resp, rlen, 6);
    int pos = 12;
    for (int i = 0; i < qd; i++) {
        if (dn_skip_name(resp, rlen, &pos) != 0 || pos + 4 > rlen) { *out = dn_make_err(vm, "EBADRESP", "queryA", host, host); return -1; }
        pos += 4;
    }
    Obj *arr = obj_new(OBJ_ARRAY);
    char cname[256] = "";
    int saw_match = 0;
    for (int i = 0; i < an && pos < rlen; i++) {
        if (dn_skip_name(resp, rlen, &pos) != 0) break;
        if (pos + 10 > rlen) break;
        int type = dn_read_u16(resp, rlen, pos);
        int ttl = (int)dn_read_u32(resp, rlen, pos + 4);
        int rdlen = dn_read_u16(resp, rlen, pos + 8);
        pos += 10;
        int rdoff = pos;
        if (rdoff + rdlen > rlen) break;
        pos += rdlen;
        if (type == 5 && rdlen > 0) {
            int np = rdoff;
            if (dn_read_name(resp, rlen, &np, cname, sizeof(cname)) != 0) cname[0] = 0;
        }
        if (qtype != 255 && type != qtype) continue;
        Value item = v_undef();
        if (type == 1 && rdlen == 4) {
            char ip[64]; inet_ntop(AF_INET, resp + rdoff, ip, sizeof(ip));
            if (with_ttl) { Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "address", v_str(ip)); obj_set(o, "ttl", v_num(ttl)); item = v_obj(o); }
            else item = v_str(ip);
        } else if (type == 28 && rdlen == 16) {
            char ip[128]; inet_ntop(AF_INET6, resp + rdoff, ip, sizeof(ip));
            if (with_ttl) { Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "address", v_str(ip)); obj_set(o, "ttl", v_num(ttl)); item = v_obj(o); }
            else item = v_str(ip);
        } else if (type == 5 || type == 2 || type == 12) {
            char nm[512]; int np = rdoff;
            if (dn_read_name(resp, rlen, &np, nm, sizeof(nm)) == 0) {
                if (with_ttl) { Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "value", v_str(nm)); obj_set(o, "ttl", v_num(ttl)); item = v_obj(o); }
                else item = v_str(nm);
            }
        } else if (type == 15 && rdlen >= 3) {
            int pref = dn_read_u16(resp, rlen, rdoff);
            char ex[512]; int np = rdoff + 2;
            if (dn_read_name(resp, rlen, &np, ex, sizeof(ex)) == 0) {
                Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "priority", v_num(pref)); obj_set(o, "exchange", v_str(ex)); item = v_obj(o);
            }
        } else if (type == 52 && rdlen >= 4) {
            Obj *o = obj_new(OBJ_OBJECT);
            obj_set(o, "usage", v_num((unsigned)resp[rdoff]));
            obj_set(o, "selector", v_num((unsigned)resp[rdoff + 1]));
            obj_set(o, "matchingType", v_num((unsigned)resp[rdoff + 2]));
            int clen = rdlen - 3;
            Value cert = modb_alloc_raw(vm, clen);
            if (cert.t == V_OBJ && cert.u.o) for (int ci = 0; ci < clen; ci++) modb_byte_set(cert.u.o, ci, resp[rdoff + 3 + ci]);
            obj_set(o, "certificate", cert);
            item = v_obj(o);
        } else if (type == 16) {
            dn_append_txt(vm, arr, resp, rdlen, rdoff);
            saw_match = 1;
            continue;
        } else if (type == 33 && rdlen >= 7) {
            int pri = dn_read_u16(resp, rlen, rdoff), wt = dn_read_u16(resp, rlen, rdoff + 2), port = dn_read_u16(resp, rlen, rdoff + 4);
            char nm[512]; int np = rdoff + 6;
            if (dn_read_name(resp, rlen, &np, nm, sizeof(nm)) == 0) {
                Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "priority", v_num(pri)); obj_set(o, "weight", v_num(wt));
                obj_set(o, "port", v_num(port)); obj_set(o, "name", v_str(nm)); item = v_obj(o);
            }
        } else if (type == 6) {
            char mname[512], rname[512]; int np = rdoff;
            if (dn_read_name(resp, rlen, &np, mname, sizeof(mname)) == 0 && dn_read_name(resp, rlen, &np, rname, sizeof(rname)) == 0 && np + 20 <= rlen) {
                Obj *o = obj_new(OBJ_OBJECT);
                obj_set(o, "nsname", v_str(mname)); obj_set(o, "hostmaster", v_str(rname));
                obj_set(o, "serial", v_num((double)dn_read_u32(resp, rlen, np)));
                obj_set(o, "refresh", v_num((double)dn_read_u32(resp, rlen, np + 4)));
                obj_set(o, "retry", v_num((double)dn_read_u32(resp, rlen, np + 8)));
                obj_set(o, "expire", v_num((double)dn_read_u32(resp, rlen, np + 12)));
                obj_set(o, "minttl", v_num((double)dn_read_u32(resp, rlen, np + 16)));
                item = v_obj(o);
            }
        } else if (type == 35 && rdlen >= 7) {
            int ord = dn_read_u16(resp, rlen, rdoff), pref = dn_read_u16(resp, rlen, rdoff + 2);
            int np = rdoff + 4;
            char fl[128] = "", sv[128] = "", re[512] = "";
            char *outs[3] = { fl, sv, re }; int caps[3] = { 127, 127, 511 };
            for (int k = 0; k < 3 && np < rdoff + rdlen; k++) {
                int l = resp[np++];
                if (l > caps[k]) l = caps[k];
                if (np + l > rdoff + rdlen) { l = rdoff + rdlen - np; if (l < 0) l = 0; }
                memcpy(outs[k], resp + np, (size_t)l); outs[k][l] = 0; np += l;
            }
            char repl[512] = "";
            if (np < rdoff + rdlen) dn_read_name(resp, rlen, &np, repl, sizeof(repl));
            Obj *o = obj_new(OBJ_OBJECT);
            obj_set(o, "flags", v_str(fl)); obj_set(o, "service", v_str(sv)); obj_set(o, "regexp", v_str(re));
            obj_set(o, "replacement", v_str(repl)); obj_set(o, "order", v_num(ord)); obj_set(o, "preference", v_num(pref));
            item = v_obj(o);
        } else if (type == 257 && rdlen >= 2) {
            int flags = resp[rdoff], tlen = resp[rdoff + 1];
            if (rdoff + 2 + tlen <= rlen) {
                char tag[64]; if (tlen > 60) tlen = 60;
                memcpy(tag, resp + rdoff + 2, (size_t)tlen); tag[tlen] = 0;
                char val[512]; int vlen = rdlen - 2 - tlen; if (vlen > 500) vlen = 500;
                if (vlen < 0) vlen = 0;
                memcpy(val, resp + rdoff + 2 + tlen, (size_t)vlen); val[vlen] = 0;
                Obj *o = obj_new(OBJ_OBJECT);
                obj_set(o, "critical", v_bool((flags & 0x80) != 0));
                obj_set(o, "tag", v_str(tag));
                obj_set(o, "value", v_str(val));
                item = v_obj(o);
            }
        }
        if (item.t != V_UNDEF) { array_push_raw(arr, item); saw_match = 1; }
    }
    (void)dn_qtype_label;
    if (rcode != 0) {
        const char *code = "EBADRESP"; dn_rcode_error(rcode, &code);
        *out = dn_make_err(vm, code, "queryA", host, host);
        return -1;
    }
    if (!saw_match) {
        if (cname[0] && qtype != 5 && depth < 4) {
            Value sub = v_undef();
            int r = dn_exec_query(vm, res, cname, qtype, with_ttl, &sub, depth + 1);
            if (r == 0) { *out = sub; return 0; }
        }
        *out = dn_make_err(vm, "ENODATA", "queryA", host, host);
        return -1;
    }
    *out = v_obj(arr);
    return 0;
}
static DnRes *dn_resolver_new(VM *vm, Obj *obj) {
    if (dns_resolver_count >= DN_MAX_RESOLVERS) return NULL;
    DnRes *r = xmalloc(sizeof(DnRes));
    memset(r, 0, sizeof(*r));
    r->obj = obj; r->timeout_ms = 3000;
    dns_load_resolv();
    r->nservers = dns_default_res.nservers;
    for (int i = 0; i < r->nservers; i++) snprintf(r->servers[i], 64, "%s", dns_default_res.servers[i]);
    int idx = dns_resolver_count++;
    dns_resolvers[idx] = r;
    obj_set(obj, "\001dn_id", v_num(idx));
    return r;
}
static DnRes *dn_resolver_find(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return NULL;
    Value iv = get_property(vm, thisv, "\001dn_id");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return NULL; }
    if (iv.t != V_NUM) return NULL;
    int idx = (int)iv.u.n;
    if (idx < 0 || idx >= dns_resolver_count) return NULL;
    return dns_resolvers[idx];
}
static DnRes *dn_get_default(VM *vm) {
    dns_load_resolv();
    (void)vm;
    return &dns_default_res;
}
/* options parsing for lookup: returns family, sets all */
static int dn_parse_lookup_opts(VM *vm, Value opt, int *all) {
    int family = 0;
    if (all) *all = 0;
    if (opt.t == V_NUM) { family = (int)opt.u.n; if (family != 4 && family != 6) family = 0; return family; }
    if (opt.t == V_OBJ && opt.u.o) {
        Value f = get_property(vm, opt, "family");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (f.t == V_NUM) { family = (int)f.u.n; if (family != 4 && family != 6) family = 0; }
        else if (f.t == V_STR && f.u.s) { if (!strcmp(f.u.s, "IPv4")) family = 4; else if (!strcmp(f.u.s, "IPv6")) family = 6; }
        Value a = get_property(vm, opt, "all");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (a.t == V_BOOL && all) *all = a.u.b ? 1 : 0;
    }
    return family;
}
/* Compute lookup; on success sets err=v_undef and returns array/addr/family via out_arr and out_addr/out_fam */
static Value dn_lookup_compute(VM *vm, const char *host, int family, int all, Value *out_addr, Value *out_fam, Value *out_arr) {
    *out_addr = v_undef(); *out_fam = v_undef(); *out_arr = v_undef();
    if (!host || !*host) return dn_make_err(vm, "ENOTFOUND", "getaddrinfo", host ? host : "", host ? host : "");
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = family == 4 ? AF_INET : (family == 6 ? AF_INET6 : AF_UNSPEC);
    hints.ai_socktype = SOCK_STREAM;
    int gr = getaddrinfo(host, NULL, &hints, &res);
    if (gr != 0 || !res) {
        const char *code = "ENOTFOUND";
        if (gr == EAI_AGAIN) code = "EAI_AGAIN";
        else if (gr == EAI_FAIL) code = "EAI_FAIL";
        else if (gr == EAI_MEMORY) code = "ENOMEM";
        if (res) freeaddrinfo(res);
        return dn_make_err(vm, code, "getaddrinfo", host, host);
    }
    Obj *arr = obj_new(OBJ_ARRAY);
    char first_addr[128] = ""; int first_fam = 0;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        char buf[128] = "";
        int fam = 0;
        if (ai->ai_family == AF_INET) {
            struct sockaddr_in *s = (struct sockaddr_in *)ai->ai_addr;
            inet_ntop(AF_INET, &s->sin_addr, buf, sizeof(buf)); fam = 4;
        } else if (ai->ai_family == AF_INET6) {
            struct sockaddr_in6 *s = (struct sockaddr_in6 *)ai->ai_addr;
            inet_ntop(AF_INET6, &s->sin6_addr, buf, sizeof(buf)); fam = 6;
        } else continue;
        if (!first_addr[0]) { snprintf(first_addr, sizeof(first_addr), "%s", buf); first_fam = fam; }
        if (all) {
            Obj *o = obj_new(OBJ_OBJECT);
            obj_set(o, "address", v_str(buf));
            obj_set(o, "family", v_num(fam));
            array_push_raw(arr, v_obj(o));
        }
    }
    freeaddrinfo(res);
    if (!first_addr[0]) return dn_make_err(vm, "ENOTFOUND", "getaddrinfo", host, host);
    *out_addr = v_str(first_addr);
    *out_fam = v_num(first_fam);
    *out_arr = v_obj(arr);
    return v_undef();
}
static Value dn_reverse_name(VM *vm, const char *ip, char *out, size_t outsz) {
    unsigned char b[16];
    if (inet_pton(AF_INET, ip, b) == 1) {
        snprintf(out, outsz, "%u.%u.%u.%u.in-addr.arpa", b[3], b[2], b[1], b[0]);
        return v_undef();
    }
    if (inet_pton(AF_INET6, ip, b) == 1) {
        static const char hex[] = "0123456789abcdef";
        size_t pos = 0;
        out[0] = 0;
        for (int i = 15; i >= 0; i--) {
            char nib[4];
            nib[0] = hex[b[i] & 0xF]; nib[1] = '.'; nib[2] = 0;
            if (pos + 2 < outsz) { memcpy(out + pos, nib, 2); pos += 2; out[pos] = 0; }
            nib[0] = hex[(b[i] >> 4) & 0xF];
            if (pos + 2 < outsz) { memcpy(out + pos, nib, 2); pos += 2; out[pos] = 0; }
        }
        if (pos + 9 < outsz) snprintf(out + pos, outsz - pos, "ip6.arpa");
        return v_undef();
    }
    return dn_make_err(vm, "EINVAL", "reverse", ip, ip);
}
static Value dn_lookup_service_compute(VM *vm, const char *addr, int port, Value *out_host, Value *out_svc) {
    *out_host = v_undef(); *out_svc = v_undef();
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_DGRAM;
    char ps[32]; snprintf(ps, sizeof(ps), "%d", port);
    if (getaddrinfo(addr, ps, &hints, &res) != 0 || !res) { if (res) freeaddrinfo(res); return dn_make_err(vm, "ENOTFOUND", "getaddrinfo", addr, addr); }
    char host[512] = "", serv[128] = "";
    int gr = getnameinfo(res->ai_addr, res->ai_addrlen, host, sizeof(host), serv, sizeof(serv), 0);
    if (gr != 0) {
        gr = getnameinfo(res->ai_addr, res->ai_addrlen, host, sizeof(host), serv, sizeof(serv), NI_NUMERICHOST | NI_NUMERICSERV);
    }
    int fam = res->ai_family;
    if (gr != 0) { freeaddrinfo(res); return dn_make_err(vm, "ENOTFOUND", "getnameinfo", addr, addr); }
    char numip[128] = "";
    if (fam == AF_INET) inet_ntop(AF_INET, &((struct sockaddr_in *)res->ai_addr)->sin_addr, numip, sizeof(numip));
    else inet_ntop(AF_INET6, &((struct sockaddr_in6 *)res->ai_addr)->sin6_addr, numip, sizeof(numip));
    freeaddrinfo(res);
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "hostname", v_str(host));
    obj_set(o, "service", v_str(serv));
    obj_set(o, "address", v_str(numip));
    obj_set(o, "family", v_str(fam == AF_INET6 ? "IPv6" : "IPv4"));
    obj_set(o, "port", v_num(port));
    *out_host = v_str(host); *out_svc = v_str(serv);
    return v_undef();
}
/* Execute one callback/promise operation. */
static Value dn_op(VM *vm, DnRes *res, const char *fn, int argc, Value *argv, int promise, Value ctor_promise_ignored) {
    (void)ctor_promise_ignored;
    const char *nm = fn ? fn : "";
    Value cb = v_undef();
    int na = argc;
    if (!promise) {
        if (na > 0 && value_is_callable_value(argv[na - 1])) { cb = argv[na - 1]; na--; }
    }
    Value err = v_undef();
    Value vals[3] = { v_undef(), v_undef(), v_undef() };
    int nvals = 0;
    Value promise_val = v_undef();
    if (!strcmp(nm, "lookup")) {
        char *host = na > 0 ? modn_arg(vm, na, argv, 0) : xstrdup("");
        int all = 0;
        int fam = 0;
        if (na > 1 && argv[1].t != V_UNDEF) fam = dn_parse_lookup_opts(vm, argv[1], &all);
        Value addr, fv, arr;
        err = dn_lookup_compute(vm, host, fam, all, &addr, &fv, &arr);
        free(host);
        if (err.t == V_UNDEF) {
            if (all) {
                if (promise) promise_val = arr; else { vals[0] = arr; nvals = 1; }
            } else if (promise) {
                Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "address", addr); obj_set(o, "family", fv); promise_val = v_obj(o);
            } else { vals[0] = addr; vals[1] = fv; nvals = 2; }
        }
    } else if (!strcmp(nm, "lookupService")) {
        char *addr = na > 0 ? modn_arg(vm, na, argv, 0) : xstrdup("");
        int port = 0;
        if (na > 1) { port = (int)value_to_number(argv[1]); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } }
        Value hv, sv;
        err = dn_lookup_service_compute(vm, addr, port, &hv, &sv);
        free(addr);
        if (err.t == V_UNDEF) {
            if (promise) {
                Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "hostname", hv); obj_set(o, "service", sv); promise_val = v_obj(o);
            } else { vals[0] = hv; vals[1] = sv; nvals = 2; }
        }
    } else if (!strcmp(nm, "reverse")) {
        char *ip = na > 0 ? modn_arg(vm, na, argv, 0) : xstrdup("");
        char arpa[256] = "";
        err = dn_reverse_name(vm, ip, arpa, sizeof(arpa));
        if (err.t == V_UNDEF) {
            Value arr;
            if (dn_exec_query(vm, res, arpa, 12, 0, &arr, 0) == 0) {
                if (promise) promise_val = arr; else { vals[0] = arr; nvals = 1; }
            } else err = arr;
        }
        free(ip);
    } else {
        /* resolve / resolve4 / resolve6 / resolveAny / resolveCname / resolveMx / resolveNs / resolvePtr / resolveSoa / resolveSrv / resolveTxt / resolveCaa */
        char *host = na > 0 ? modn_arg(vm, na, argv, 0) : xstrdup("");
        int qtype = 1;
        int with_ttl = 0;
        if (!strcmp(nm, "resolve")) {
            if (na > 1 && argv[1].t != V_UNDEF) {
                char *rt = modn_arg(vm, na, argv, 1);
                qtype = dn_qtype_from_name(rt);
                free(rt);
                if (qtype < 0) {
                    free(host);
                    modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The argument 'rrtype' is invalid");
                    return v_undef();
                }
            }
            Value arr;
            if (dn_exec_query(vm, res, host, qtype, 0, &arr, 0) == 0) { if (promise) promise_val = arr; else { vals[0] = arr; nvals = 1; } } else err = arr;
        } else {
            if (!strcmp(nm, "resolve4")) qtype = 1;
            else if (!strcmp(nm, "resolve6")) qtype = 28;
            else if (!strcmp(nm, "resolveAny")) qtype = 255;
            else if (!strcmp(nm, "resolveCname")) qtype = 5;
            else if (!strcmp(nm, "resolveMx")) qtype = 15;
            else if (!strcmp(nm, "resolveNs")) qtype = 2;
            else if (!strcmp(nm, "resolvePtr")) qtype = 12;
            else if (!strcmp(nm, "resolveSoa")) qtype = 6;
            else if (!strcmp(nm, "resolveSrv")) qtype = 33;
            else if (!strcmp(nm, "resolveTxt")) qtype = 16;
            else if (!strcmp(nm, "resolveCaa")) qtype = 257;
            else if (!strcmp(nm, "resolveNaptr")) qtype = 35;
            else if (!strcmp(nm, "resolveTlsa")) qtype = 52;
            if ((qtype == 1 || qtype == 28) && na > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
                Value tv = get_property(vm, argv[1], "ttl");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else if (tv.t == V_BOOL && tv.u.b) with_ttl = 1;
            }
            if (err.t == V_UNDEF) {
                Value arr;
                if (dn_exec_query(vm, res, host, qtype, with_ttl, &arr, 0) == 0) { if (promise) promise_val = arr; else { vals[0] = arr; nvals = 1; } } else err = arr;
            }
        }
        free(host);
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (promise) {
        Obj *p = promise_new(vm);
        if (err.t != V_UNDEF) dn_settle_promise_job(vm, v_obj(p), err, v_undef());
        else dn_settle_promise_job(vm, v_obj(p), v_undef(), promise_val);
        return v_obj(p);
    }
    if (err.t != V_UNDEF) dn_schedule_cb_job(vm, cb, err, 0, NULL);
    else dn_schedule_cb_job(vm, cb, v_null(), nvals, vals);
    return v_undef();
}
static Value moddn_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    Value data = (fn && mode >= 12590) ? modx_fn_data(vm, fn) : v_undef();
    if (mode >= 12590 && mode < 12591) {
        if (data.t == V_OBJ && data.u.o) {
            Value cb = get_property(vm, data, "cb");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            Value av = get_property(vm, data, "args");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            Value args[8]; int n = 0;
            if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) {
                Obj *arr = av.u.o;
                for (int i = 0; i < arr->len && n < 8; i++) args[n++] = arr->items[i];
            }
            if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), n, args);
        }
        return v_undef();
    }
    if (mode >= 12591 && mode < 12592) {
        if (data.t == V_OBJ && data.u.o) {
            Value pv = get_property(vm, data, "promise");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) {
                Value ev = get_property(vm, data, "err");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
                if (ev.t != V_UNDEF) promise_settle(vm, pv.u.o, 2, ev);
                else {
                    Value val = get_property(vm, data, "value");
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
                    promise_resolve_value(vm, pv.u.o, val);
                }
            }
        }
        return v_undef();
    }
    if ((mode >= 12504 && mode < 12505) || (mode >= 12506 && mode < 12507)) {
        Obj *o = obj_new(OBJ_OBJECT);
        const char *pkey = (mode >= 12506) ? "\001dns_PromResolver_proto" : "\001dns_Resolver_proto";
        Value pv = env_get(vm->global, pkey);
        if (pv.t == V_OBJ && pv.u.o) o->proto = pv.u.o;
        DnRes *r = dn_resolver_new(vm, o);
        if (!r) { vm_throw_named(vm, "Error", "too many Resolver instances"); return v_undef(); }
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            Value tv = get_property(vm, argv[0], "timeout");
            if (!vm_stopped(vm) && tv.t == V_NUM) r->timeout_ms = (int)tv.u.n;
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            Value sv = get_property(vm, argv[0], "servers");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY) {
                Obj *arr = sv.u.o; r->nservers = 0;
                for (int i = 0; i < arr->len && r->nservers < DN_MAX_SERVERS; i++) {
                    if (arr->items[i].t == V_STR && arr->items[i].u.s) snprintf(r->servers[r->nservers++], 64, "%s", arr->items[i].u.s);
                }
                if (r->nservers == 0) { r->nservers = 1; snprintf(r->servers[0], 64, "127.0.0.1"); }
            }
        }
        return v_obj(o);
    }
    if (mode >= 12507 && mode < 12508) {
        DnRes *r = dn_resolver_find(vm, thisv);
        if (!r) { vm_throw_type(vm, "The \"this\" value must be a Resolver"); return v_undef(); }
        if (!strcmp(name, "getServers")) {
            Obj *arr = obj_new(OBJ_ARRAY);
            for (int i = 0; i < r->nservers; i++) array_push_raw(arr, v_str(r->servers[i]));
            return v_obj(arr);
        }
        if (!strcmp(name, "setServers")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"servers\" argument must be an instance of Array");
                return v_undef();
            }
            Obj *arr = argv[0].u.o; r->nservers = 0;
            for (int i = 0; i < arr->len && r->nservers < DN_MAX_SERVERS; i++) {
                if (arr->items[i].t == V_STR && arr->items[i].u.s) {
                    if (!dn_is_ip(arr->items[i].u.s, NULL)) { modn_throw_code(vm, "Error", "ERR_INVALID_IP_ADDRESS", "Invalid IP address"); return v_undef(); }
                    snprintf(r->servers[r->nservers++], 64, "%s", arr->items[i].u.s);
                }
            }
            return v_undef();
        }
        if (!strcmp(name, "cancel")) return v_undef();
        const char *ops[] = {"resolve","resolve4","resolve6","resolveAny","resolveCname","resolveMx","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","resolveCaa","resolveNaptr","reverse"};
        for (int i = 0; i < (int)(sizeof(ops)/sizeof(ops[0])); i++) if (!strcmp(name, ops[i])) return dn_op(vm, r, name, argc, argv, 1, v_undef());
        return v_undef();
    }
    if (mode >= 12505 && mode < 12506) {
        DnRes *r = dn_resolver_find(vm, thisv);
        if (!r) { vm_throw_type(vm, "The \"this\" value must be a Resolver"); return v_undef(); }
        if (!strcmp(name, "getServers")) {
            Obj *arr = obj_new(OBJ_ARRAY);
            for (int i = 0; i < r->nservers; i++) array_push_raw(arr, v_str(r->servers[i]));
            return v_obj(arr);
        }
        if (!strcmp(name, "setServers")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"servers\" argument must be an instance of Array");
                return v_undef();
            }
            Obj *arr = argv[0].u.o; r->nservers = 0;
            for (int i = 0; i < arr->len && r->nservers < DN_MAX_SERVERS; i++) {
                if (arr->items[i].t == V_STR && arr->items[i].u.s) {
                    if (!dn_is_ip(arr->items[i].u.s, NULL)) { modn_throw_code(vm, "Error", "ERR_INVALID_IP_ADDRESS", "Invalid IP address"); return v_undef(); }
                    snprintf(r->servers[r->nservers++], 64, "%s", arr->items[i].u.s);
                }
            }
            return v_undef();
        }
        if (!strcmp(name, "cancel")) return v_undef();
        const char *ops[] = {"resolve","resolve4","resolve6","resolveAny","resolveCname","resolveMx","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","resolveCaa","resolveNaptr","reverse"};
        for (int i = 0; i < (int)(sizeof(ops)/sizeof(ops[0])); i++) if (!strcmp(name, ops[i])) return dn_op(vm, r, name, argc, argv, 0, v_undef());
        return v_undef();
    }
    if (mode >= 12503 && mode < 12504) {
        DnRes *r = dn_get_default(vm);
        if (!strcmp(name, "getDefaultResultOrder")) return v_str(dn_result_order);
        if (!strcmp(name, "setDefaultResultOrder")) {
            if (argc < 1 || argv[0].t != V_STR || !argv[0].u.s || (strcmp(argv[0].u.s, "verbatim") && strcmp(argv[0].u.s, "ipv4first") && strcmp(argv[0].u.s, "ipv6first"))) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The argument 'order' must be a string. Received undefined");
                return v_undef();
            }
            snprintf(dn_result_order, sizeof(dn_result_order), "%s", argv[0].u.s);
            return v_undef();
        }
        if (!strcmp(name, "getServers")) {
            Obj *arr = obj_new(OBJ_ARRAY);
            for (int i = 0; i < r->nservers; i++) array_push_raw(arr, v_str(r->servers[i]));
            return v_obj(arr);
        }
        if (!strcmp(name, "setServers")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"servers\" argument must be an instance of Array");
                return v_undef();
            }
            Obj *arr = argv[0].u.o; r->nservers = 0;
            for (int i = 0; i < arr->len && r->nservers < DN_MAX_SERVERS; i++) if (arr->items[i].t == V_STR && arr->items[i].u.s) snprintf(r->servers[r->nservers++], 64, "%s", arr->items[i].u.s);
            return v_undef();
        }
        const char *ops[] = {"lookup","lookupService","resolve","resolve4","resolve6","resolveAny","resolveCname","resolveMx","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","resolveCaa","resolveNaptr","reverse"};
        for (int i = 0; i < (int)(sizeof(ops)/sizeof(ops[0])); i++) if (!strcmp(name, ops[i])) return dn_op(vm, r, name, argc, argv, 1, v_undef());
        return v_undef();
    }
    if (mode >= 12502 && mode < 12503) {
        DnRes *r = dn_get_default(vm);
        const char *ops[] = {"lookup","lookupService","resolve","resolve4","resolve6","resolveAny","resolveCname","resolveMx","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","resolveCaa","resolveNaptr","reverse"};
        for (int i = 0; i < (int)(sizeof(ops)/sizeof(ops[0])); i++) if (!strcmp(name, ops[i])) return dn_op(vm, r, name, argc, argv, 0, v_undef());
        return v_undef();
    }
    if (mode >= 12501 && mode < 12502) {
        DnRes *r = dn_get_default(vm);
        if (!strcmp(name, "getServers")) {
            Obj *arr = obj_new(OBJ_ARRAY);
            for (int i = 0; i < r->nservers; i++) array_push_raw(arr, v_str(r->servers[i]));
            return v_obj(arr);
        }
        if (!strcmp(name, "setServers")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"servers\" argument must be an instance of Array");
                return v_undef();
            }
            Obj *arr = argv[0].u.o; r->nservers = 0;
            for (int i = 0; i < arr->len && r->nservers < DN_MAX_SERVERS; i++) {
                if (arr->items[i].t == V_STR && arr->items[i].u.s) {
                    if (!dn_is_ip(arr->items[i].u.s, NULL)) { modn_throw_code(vm, "Error", "ERR_INVALID_IP_ADDRESS", "Invalid IP address"); return v_undef(); }
                    snprintf(r->servers[r->nservers++], 64, "%s", arr->items[i].u.s);
                }
            }
            return v_undef();
        }
        if (!strcmp(name, "getDefaultResultOrder")) return v_str(dn_result_order);
        if (!strcmp(name, "setDefaultResultOrder")) {
            if (argc < 1 || argv[0].t != V_STR || !argv[0].u.s || (strcmp(argv[0].u.s, "verbatim") && strcmp(argv[0].u.s, "ipv4first") && strcmp(argv[0].u.s, "ipv6first"))) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The argument 'order' must be a string. Received undefined");
                return v_undef();
            }
            snprintf(dn_result_order, sizeof(dn_result_order), "%s", argv[0].u.s);
            return v_undef();
        }
        const char *ops[] = {"lookup","lookupService","resolve","resolve4","resolve6","resolveAny","resolveCname","resolveMx","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","resolveCaa","resolveNaptr","reverse"};
        for (int i = 0; i < (int)(sizeof(ops)/sizeof(ops[0])); i++) if (!strcmp(name, ops[i])) return dn_op(vm, r, name, argc, argv, 0, v_undef());
        return v_undef();
    }
    return v_undef();
}
static Obj *moddn_resolver_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001dns_Resolver_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    const char *meths[] = {"resolve","resolve4","resolve6","resolveAny","resolveCname","resolveMx","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","resolveCaa","resolveNaptr","reverse","getServers","setServers","cancel",NULL};
    for (int i = 0; meths[i]; i++) modn_def(p, meths[i], 12505);
    Value ctor = modx_fn(vm, "Resolver", 12504, v_undef());
    if (ctor.t == V_OBJ && ctor.u.o) { obj_set(p, "constructor", ctor); obj_set(ctor.u.o, "prototype", v_obj(p)); }
    env_define(vm->global, "\001dns_Resolver_proto", v_obj(p));
    return p;
}
static void dn_add_error_consts(Obj *m) {
    static const struct { const char *n; const char *v; } ec[] = {
        {"NODATA","ENODATA"},{"FORMERR","EFORMERR"},{"SERVFAIL","ESERVFAIL"},{"NOTFOUND","ENOTFOUND"},
        {"NOTIMP","ENOTIMP"},{"REFUSED","EREFUSED"},{"BADQUERY","EBADQUERY"},{"BADNAME","EBADNAME"},
        {"BADFAMILY","EBADFAMILY"},{"BADRESP","EBADRESP"},{"CONNREFUSED","ECONNREFUSED"},{"TIMEOUT","ETIMEOUT"},
        {"EOF","EOF"},{"FILE","EFILE"},{"NOMEM","ENOMEM"},{"DESTRUCTION","EDESTRUCTION"},{"BADSTR","EBADSTR"},
        {"BADFLAGS","EBADFLAGS"},{"NONAME","ENONAME"},{"BADHINTS","EBADHINTS"},{"NOTINITIALIZED","ENOTINITIALIZED"},
        {"LOADIPHLPAPI","ELOADIPHLPAPI"},{"ADDRGETNETWORKPARAMS","EADDRGETNETWORKPARAMS"},{"CANCELLED","ECANCELLED"},
        {NULL,NULL}
    };
    for (int i = 0; ec[i].n; i++) obj_set(m, ec[i].n, v_str(ec[i].v));
}
static Obj *moddn_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    const char *pre[] = {"lookup","lookupService",NULL};
    for (int i = 0; pre[i]; i++) modn_def(m, pre[i], 12501);
    Value pv = v_obj(moddn_resolver_proto(vm));
    Value ctor = get_property(vm, pv, "constructor");
    if (!vm_stopped(vm) && ctor.t == V_OBJ) obj_set(m, "Resolver", ctor);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    const char *mid[] = {"getDefaultResultOrder","setDefaultResultOrder","setServers",NULL};
    for (int i = 0; mid[i]; i++) modn_def(m, mid[i], 12501);
    obj_set(m, "ADDRCONFIG", v_num(32));
    obj_set(m, "ALL", v_num(16));
    obj_set(m, "V4MAPPED", v_num(8));
    dn_add_error_consts(m);
    const char *post[] = {"getServers","resolve","resolve4","resolve6","resolveAny","resolveCaa","resolveCname","resolveMx","resolveNaptr","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","reverse",NULL};
    for (int i = 0; post[i]; i++) modn_def(m, post[i], 12501);
    Obj *pm = moddn_make_promises_module(vm);
    obj_set(m, "promises", v_obj(pm));
    return m;
}
static Obj *moddn_prom_resolver_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001dns_PromResolver_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    const char *meths[] = {"resolve","resolve4","resolve6","resolveAny","resolveCname","resolveMx","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","resolveCaa","resolveNaptr","reverse","getServers","setServers","cancel",NULL};
    for (int i = 0; meths[i]; i++) modn_def(p, meths[i], 12507);
    Value ctor = modx_fn(vm, "Resolver", 12506, v_undef());
    if (ctor.t == V_OBJ && ctor.u.o) { obj_set(p, "constructor", ctor); obj_set(ctor.u.o, "prototype", v_obj(p)); }
    env_define(vm->global, "\001dns_PromResolver_proto", v_obj(p));
    return p;
}
static Obj *moddn_make_promises_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    const char *pre[] = {"lookup","lookupService",NULL};
    for (int i = 0; pre[i]; i++) modn_def(m, pre[i], 12503);
    Value pp = v_obj(moddn_prom_resolver_proto(vm));
    Value ctor = get_property(vm, pp, "constructor");
    if (!vm_stopped(vm) && ctor.t == V_OBJ) obj_set(m, "Resolver", ctor);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    const char *mid[] = {"getDefaultResultOrder","setDefaultResultOrder","setServers",NULL};
    for (int i = 0; mid[i]; i++) modn_def(m, mid[i], 12503);
    dn_add_error_consts(m);
    const char *post[] = {"getServers","resolve","resolve4","resolve6","resolveAny","resolveCaa","resolveCname","resolveMx","resolveNaptr","resolveNs","resolvePtr","resolveSoa","resolveSrv","resolveTlsa","resolveTxt","reverse",NULL};
    for (int i = 0; post[i]; i++) modn_def(m, post[i], 12503);
    return m;
}
