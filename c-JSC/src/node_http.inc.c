/* c-JSC Node http builtin on top of net: server, request/get, IncomingMessage,
 * ServerResponse, ClientRequest. Pure C99/libc, event-driven via net pump. */
static void mhe_validate_value(VM *vm, Value namev, Value valv);
static const char *mhe_status_message(int status);
typedef struct HttpConn {
    Value hsrvv;
    Value sockv;
    Value reqv;
    Value resv;
    Buf buf;
    Buf body;
    Buf res_body;
    int hdr_parsed;
    int body_ready;
    int delivered;
    int body_start;
    int content_length;
    int chunked;
    int req_complete;
    int sock_end;
    int res_finished;
} HttpConn;
typedef struct HttpCli {
    Value creqv;
    Value sockv;
    Value respv;
    Buf buf;
    Buf body;
    int hdr_parsed;
    int content_length;
    int chunked;
    int got_len;
    int resp_emitted;
    int resp_ended;
    int sock_ended;
} HttpCli;
static HttpConn *http_conns[128];
static int http_conn_count = 0;
static HttpCli *http_clis[128];
static int http_cli_count = 0;
static void modhttp_gc_mark(void) {
    for (int i = 0; i < http_conn_count; i++) if (http_conns[i]) {
        gc_mark_value(http_conns[i]->hsrvv); gc_mark_value(http_conns[i]->sockv);
        gc_mark_value(http_conns[i]->reqv); gc_mark_value(http_conns[i]->resv);
    }
    for (int i = 0; i < http_cli_count; i++) if (http_clis[i]) {
        gc_mark_value(http_clis[i]->creqv); gc_mark_value(http_clis[i]->sockv); gc_mark_value(http_clis[i]->respv);
    }
}

static Obj *modhttp_server_proto(VM *vm);
static Obj *modhttp_req_proto(VM *vm);
static Obj *modhttp_res_proto(VM *vm);
static Obj *modhttp_creq_proto(VM *vm);
static Value modhttp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void net_emit(VM *vm, Value self, const char *ev, int argc, Value *argv);
static Value net_sock_end(VM *vm, Value thisv, NetSock *ns, int argc, Value *argv);

static Obj *http_ee_proto(VM *vm) {
    Value ev = mod_node_builtin_exports(vm, "events");
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = get_property(vm, ev, "EventEmitter");
        if (!vm_stopped(vm) && ee.t == V_OBJ && ee.u.o) {
            Value p = get_property(vm, ee, "prototype");
            if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) return p.u.o;
        }
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return vm->object_proto;
}
static void http_emit(VM *vm, Value self, const char *ev, int argc, Value *argv) { net_emit(vm, self, ev, argc, argv); }
static Value http_task_fn(VM *vm, const char *name, double mode, Value data) {
    return modx_fn(vm, name, mode, data);
}
static void http_task(VM *vm, const char *name, double mode, Value data) {
    task_push_fn(vm, http_task_fn(vm, name, mode, data), 0, NULL);
}
static void http_add_listener(VM *vm, Value self, const char *ev, Value fn) {
    Value a[2] = { v_str(ev), fn };
    modn_events_method(vm, self, 2, a, 4001, "on");
}
static void http_add_once(VM *vm, Value self, const char *ev, Value fn) {
    Value a[2] = { v_str(ev), fn };
    modn_events_method(vm, self, 2, a, 4001, "once");
}
static void http_bytes(VM *vm, Value v, Buf *b) {
    if (v.t == V_STR) {
        char *s = value_to_cstring(vm, v);
        if (!vm_stopped(vm) && s) buf_append_n(b, s, strlen(s));
        free(s); return;
    }
    unsigned char *p = NULL; int n = 0;
    if (modb_get_ta_bytes(vm, v, &p, &n)) { if (n > 0) buf_append_n(b, (const char *)p, (size_t)n); free(p); return; }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value bv = modb_from_value(vm, v, 0, NULL);
    if (!vm_stopped(vm) && bv.t == V_OBJ && modb_get_ta_bytes(vm, bv, &p, &n)) { if (n > 0) buf_append_n(b, (const char *)p, (size_t)n); free(p); }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
}
static Value http_buf_val(VM *vm, const char *p, int n) {
    Value out = modb_alloc_raw(vm, n);
    if (out.t == V_OBJ && out.u.o) for (int i = 0; i < n; i++) modb_byte_set(out.u.o, i, (unsigned char)p[i]);
    return out;
}
static char *http_lc_trim(const char *p, size_t n) {
    while (n && (p[0] == ' ' || p[0] == '\t')) { p++; n--; }
    while (n && (p[n-1] == ' ' || p[n-1] == '\t' || p[n-1] == '\r')) n--;
    char *s = xmalloc(n + 1);
    for (size_t i = 0; i < n; i++) s[i] = (p[i] >= 'A' && p[i] <= 'Z') ? (char)(p[i] + 32) : p[i];
    s[n] = 0; return s;
}
static char *http_strndup_val(const char *p, size_t n) {
    char *s = xmalloc(n + 1); memcpy(s, p, n); s[n] = 0; return s;
}
static Value http_parse_headers(VM *vm, const char *hdrs, size_t n, Obj *raw) {
    Obj *h = obj_new(OBJ_OBJECT);
    h->proto = NULL; h->proto_is_null_explicit = 1;
    size_t pos = 0;
    while (pos < n) {
        size_t line_end = pos;
        while (line_end < n && hdrs[line_end] != '\n') line_end++;
        size_t len = line_end - pos;
        if (len > 0 && hdrs[pos + len - 1] == '\r') len--;
        if (len > 0) {
            size_t colon = 0; while (colon < len && hdrs[pos + colon] != ':') colon++;
            if (colon < len) {
                char *key = http_lc_trim(hdrs + pos, colon);
                char *val = http_lc_trim(hdrs + pos + colon + 1, len - colon - 1);
                if (raw) {
                    array_push_raw(raw, v_str(http_strndup_val(hdrs + pos, colon)));
                    array_push_raw(raw, v_str(hdrs + pos + colon + 1));
                }
                Value prev = get_property(vm, v_obj(h), key);
                if (!vm_stopped(vm) && prev.t == V_STR && prev.u.s) {
                    char *comb = xmalloc(strlen(prev.u.s) + strlen(val) + 3);
                    sprintf(comb, "%s, %s", prev.u.s, val);
                    obj_set(h, key, v_str(comb)); free(comb);
                } else obj_set(h, key, v_str(val));
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                free(key); free(val);
            }
        }
        pos = line_end + 1;
    }
    if (raw) {
        if (raw->len >= 2) { /* keep raw array */ }
    }
    return v_obj(h);
}
static int http_decode_chunked(VM *vm, const char *p, size_t n, Buf *out, int *complete) {
    *complete = 0; size_t pos = 0;
    Buf b; buf_init(&b);
    while (pos < n) {
        size_t ls = pos;
        while (pos < n && p[pos] != '\n') pos++;
        if (pos >= n) { free(b.data); return 0; }
        size_t len = pos - ls; if (len > 0 && p[ls + len - 1] == '\r') len--;
        char *hs = http_strndup_val(p + ls, len);
        char *endp = NULL; long sz = strtol(hs, &endp, 16); free(hs);
        if (!endp || sz < 0) { free(b.data); return 0; }
        pos++;
        if (sz == 0) {
            /* consume trailers until blank line or just need final CRLF */
            *complete = 1;
            if (out) { if (b.len) buf_append_n(out, b.data, b.len); }
            free(b.data); return 1;
        }
        if (pos + (size_t)sz > n) { free(b.data); return 0; }
        buf_append_n(&b, p + pos, (size_t)sz);
        pos += (size_t)sz;
        if (pos < n && p[pos] == '\r') pos++;
        if (pos < n && p[pos] == '\n') pos++;
    }
    free(b.data);
    return 0;
}
static int http_content_length_from(VM *vm, Value headers) {
    Value cl = get_property(vm, headers, "content-length");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (cl.t == V_STR && cl.u.s) return atoi(cl.u.s);
    if (cl.t == V_NUM) return (int)cl.u.n;
    return 0;
}
static int http_is_chunked(VM *vm, Value headers) {
    Value te = get_property(vm, headers, "transfer-encoding");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (te.t == V_STR && te.u.s && strstr(te.u.s, "chunked")) return 1;
    return 0;
}
/* ---------- ServerResponse ---------- */
static Value http_res_get_headers(VM *vm, Value resv) {
    Value hv = get_property(vm, resv, "\001headers");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (hv.t == V_OBJ && hv.u.o) return hv;
    Obj *h = obj_new(OBJ_OBJECT); h->proto = NULL; h->proto_is_null_explicit = 1;
    obj_set(resv.u.o, "\001headers", v_obj(h));
    return v_obj(h);
}
static void http_res_set_header_impl(VM *vm, Value resv, Value nv, Value vv) {
    mhe_validate_value(vm, nv, vv);
    if (vm_stopped(vm)) return;
    Value hv = http_res_get_headers(vm, resv);
    if (hv.t != V_OBJ) return;
    char *name = value_to_cstring(vm, nv);
    if (!name) return;
    char *lc = http_lc_trim(name, strlen(name)); free(name);
    char *val;
    if (vv.t == V_OBJ && vv.u.o && vv.u.o->type == OBJ_ARRAY) {
        Buf b; buf_init(&b);
        for (int i = 0; i < vv.u.o->len; i++) { char *x = value_to_cstring(vm, vv.u.o->items[i]); if (i) buf_append_n(&b, ", ", 2); if (x) { buf_append_n(&b, x, strlen(x)); free(x); } }
        val = buf_take(&b);
    } else { val = value_to_cstring(vm, value_to_string(vm, vv)); }
    if (val) { obj_set(hv.u.o, lc, v_str(val)); free(val); }
    free(lc);
}
static void http_send_response(VM *vm, Value resv) {
    Value sockv = get_property(vm, resv, "socket");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (sockv.t != V_OBJ || !sockv.u.o) return;
    NetSock *ns = net_find(vm, sockv);
    if (!ns || ns->destroyed) return;
    Value stv = get_property(vm, resv, "statusCode");
    int status = stv.t == V_NUM ? (int)stv.u.n : 200;
    Value smv = get_property(vm, resv, "statusMessage");
    const char *smsg = NULL; char *smowned = NULL;
    if (smv.t == V_STR && smv.u.s && smv.u.s[0]) smowned = xstrdup(smv.u.s); else smowned = xstrdup("");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (!smowned[0]) {
        const char *std = mhe_status_message(status);
        smsg = (std && std[0]) ? std : "unknown";
    } else smsg = smowned;
    Value hv = http_res_get_headers(vm, resv);
    Value bodyv = get_property(vm, resv, "\001body");
    Obj *body = (bodyv.t == V_OBJ && bodyv.u.o) ? bodyv.u.o : NULL;
    Buf out; buf_init(&out);
    char line[512]; snprintf(line, sizeof(line), "HTTP/1.1 %d %s\r\n", status, smsg);
    buf_append_n(&out, line, strlen(line));
    int has_cl = 0, has_conn = 0;
    if (hv.t == V_OBJ && hv.u.o) {
        for (Prop *p = hv.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001') continue;
            char *v = value_to_cstring(vm, p->val);
            if (!vm_stopped(vm)) {
                buf_append_n(&out, p->key, strlen(p->key)); buf_append_n(&out, ": ", 2);
                if (v) buf_append_n(&out, v, strlen(v)); buf_append_n(&out, "\r\n", 2);
                if (!strcmp(p->key, "content-length")) has_cl = 1;
                if (!strcmp(p->key, "connection")) has_conn = 1;
            }
            free(v);
        }
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (!has_conn) buf_append_n(&out, "Connection: close\r\n", 19);
    if (!has_cl) {
        char cl[64]; int blen = 0;
        if (body) { Value lv = get_property(vm, v_obj(body), "\001len"); if (lv.t == V_NUM) blen = (int)lv.u.n; }
        snprintf(cl, sizeof(cl), "Content-Length: %d\r\n", blen);
        buf_append_n(&out, cl, strlen(cl));
    }
    buf_append_n(&out, "\r\n", 2);
    if (body) {
        Value bv = get_property(vm, v_obj(body), "\001data");
        if (bv.t == V_OBJ) { unsigned char *p = NULL; int n = 0; if (modb_get_ta_bytes(vm, bv, &p, &n)) { buf_append_n(&out, (const char *)p, (size_t)n); free(p); } }
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); free(out.data); free(smowned); return; }
    if (ns->fd >= 0 && out.len > 0) buf_append_n(&ns->wbuf, out.data, out.len);
    free(out.data); free(smowned);
    obj_set(resv.u.o, "headersSent", v_bool(1));
    net_sock_end(vm, sockv, ns, 0, NULL);
}
static Value http_make_res(VM *vm, Value sockv) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = modhttp_res_proto(vm);
    obj_set(o, "\001http_kind", v_str("res"));
    obj_set(o, "statusCode", v_num(200)); obj_set(o, "statusMessage", v_undef());
    obj_set(o, "headersSent", v_bool(0)); obj_set(o, "finished", v_bool(0));
    obj_set(o, "writableEnded", v_bool(0)); obj_set(o, "writableFinished", v_bool(0));
    obj_set(o, "socket", sockv); obj_set(o, "connection", sockv);
    Obj *hb = obj_new(OBJ_OBJECT); hb->proto = NULL; hb->proto_is_null_explicit = 1;
    obj_set(o, "\001headers", v_obj(hb));
    obj_set(o, "\001body", v_obj(obj_new(OBJ_OBJECT)));
    return v_obj(o);
}
/* ---------- IncomingMessage ---------- */
static Value http_make_incoming(VM *vm, int is_response) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = modhttp_req_proto(vm);
    obj_set(o, "\001http_kind", v_str("req"));
    obj_set(o, "method", v_null()); obj_set(o, "url", v_str(""));
    obj_set(o, "statusCode", v_null()); obj_set(o, "statusMessage", v_null());
    obj_set(o, "httpVersion", v_null());
    obj_set(o, "httpVersionMajor", v_null()); obj_set(o, "httpVersionMinor", v_null());
    obj_set(o, "headers", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(o, "rawHeaders", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(o, "rawTrailers", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(o, "trailers", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(o, "complete", v_bool(0)); obj_set(o, "aborted", v_bool(0));
    obj_set(o, "upgrade", v_null()); obj_set(o, "socket", v_null());
    obj_set(o, "joinDuplicateHeaders", v_bool(0));
    obj_set(o, "readable", v_bool(1)); obj_set(o, "destroyed", v_bool(0));
    return v_obj(o);
}
/* ---------- server connection data handler ---------- */
static HttpConn *http_find_conn(VM *vm, Value sockv) {
    for (int i = 0; i < http_conn_count; i++) if (http_conns[i]) {
        Value sv = http_conns[i]->sockv;
        if (sv.t == V_OBJ && sockv.t == V_OBJ && sv.u.o == sockv.u.o) return http_conns[i];
    }
    return NULL;
}
static HttpConn *http_conn_for(VM *vm, Value hsrv, Value sockv) {
    HttpConn *hc = http_find_conn(vm, sockv);
    if (hc) return hc;
    if (http_conn_count >= 128) return NULL;
    hc = xmalloc(sizeof(HttpConn)); memset(hc, 0, sizeof(*hc));
    buf_init(&hc->buf); buf_init(&hc->body); buf_init(&hc->res_body);
    hc->hsrvv = hsrv; hc->sockv = sockv; hc->reqv = v_undef(); hc->resv = v_undef();
    http_conns[http_conn_count++] = hc;
    return hc;
}
static void http_parse_request(VM *vm, HttpConn *hc) {
    char *p = hc->buf.data ? hc->buf.data : "";
    size_t n = hc->buf.len;
    char *hend = NULL;
    for (size_t i = 0; i + 3 < n; i++) if (p[i] == '\r' && p[i+1] == '\n' && p[i+2] == '\r' && p[i+3] == '\n') { hend = p + i; break; }
    if (!hend) return;
    size_t hlen = (size_t)(hend - p);
    int body_start = (int)hlen + 4;
    /* request line */
    size_t le = 0; while (le < hlen && p[le] != '\n') le++;
    size_t llen = le; if (llen && p[llen-1] == '\r') llen--;
    size_t s1 = 0; while (s1 < llen && p[s1] != ' ') s1++;
    size_t s2 = s1 + 1; while (s2 < llen && p[s2] != ' ') s2++;
    char *method = http_strndup_val(p, s1);
    char *url = http_strndup_val(p + (s1 < llen ? s1 + 1 : llen), s2 > s1 + 1 ? s2 - s1 - 1 : 0);
    char *ver = http_strndup_val(p + (s2 < llen ? s2 + 1 : llen), llen > s2 + 1 ? llen - s2 - 1 : 0);
    size_t hs = le + 1;
    Obj *raw = obj_new(OBJ_ARRAY);
    Value hdrs = http_parse_headers(vm, p + hs, hlen > hs ? hlen - hs : 0, raw);
    int cl = http_content_length_from(vm, hdrs);
    int chunked = http_is_chunked(vm, hdrs);
    int body_len = -1;
    if (chunked) {
        int complete = 0; Buf decoded; buf_init(&decoded);
        if (http_decode_chunked(vm, p + body_start, n - (size_t)body_start, &decoded, &complete) && complete) {
            buf_append_n(&hc->body, decoded.data, decoded.len);
            body_len = (int)hc->body.len;
            free(decoded.data);
        } else { free(decoded.data); return; }
    } else if (cl > 0) {
        if (n < (size_t)body_start + (size_t)cl) { free(method); free(url); free(ver); return; }
        buf_append_n(&hc->body, p + body_start, (size_t)cl);
        body_len = cl;
    } else body_len = 0;
    hc->hdr_parsed = 1; hc->body_start = body_start;
    hc->content_length = cl; hc->chunked = chunked;
    Value reqv = http_make_incoming(vm, 0);
    Value resv = http_make_res(vm, hc->sockv);
    obj_set(reqv.u.o, "method", v_str(method));
    obj_set(reqv.u.o, "url", v_str(url));
    char vbuf[32]; snprintf(vbuf, sizeof(vbuf), "%s", ver);
    char *vp = vbuf; if (!strncmp(vp, "HTTP/", 5)) vp += 5;
    obj_set(reqv.u.o, "httpVersion", v_str(vp));
    { int mj = 1, mn = 1; if (sscanf(vp, "%d.%d", &mj, &mn) == 2) { obj_set(reqv.u.o, "httpVersionMajor", v_num(mj)); obj_set(reqv.u.o, "httpVersionMinor", v_num(mn)); } }
    obj_set(reqv.u.o, "headers", hdrs);
    obj_set(reqv.u.o, "rawHeaders", v_obj(raw));
    obj_set(reqv.u.o, "socket", hc->sockv);
    obj_set(reqv.u.o, "connection", hc->sockv);
    Value hcnum = v_num((double)(hc - http_conns[0]));
    (void)hcnum;
    int idx = 0; for (int i = 0; i < http_conn_count; i++) if (http_conns[i] == hc) { idx = i; break; }
    obj_set(reqv.u.o, "\001http_conn", v_num(idx));
    obj_set(resv.u.o, "\001http_conn", v_num(idx));
    hc->reqv = reqv; hc->resv = resv;
    hc->body_ready = 1;
    free(method); free(url); free(ver);
    /* deliver request after handler attaches body listeners */
    http_task(vm, "httpDeliverReq", 12260, reqv);
    Value args[2] = { reqv, resv };
    http_emit(vm, hc->hsrvv, "request", 2, args);
    (void)body_len;
}
static Value http_conn_data(VM *vm, Value sockv, Value hsrv, Value chunk) {
    HttpConn *hc = http_conn_for(vm, hsrv, sockv);
    if (!hc) return v_undef();
    http_bytes(vm, chunk, &hc->buf);
    if (!hc->hdr_parsed) http_parse_request(vm, hc);
    return v_undef();
}
static void http_conn_end(VM *vm, Value sockv) {
    HttpConn *hc = http_find_conn(vm, sockv);
    if (!hc) return;
    hc->sock_end = 1;
    if (hc->reqv.t == V_OBJ && !hc->delivered) {
        hc->delivered = 1;
        Value reqv = hc->reqv;
        if (hc->body.len > 0) {
            Value d = http_buf_val(vm, hc->body.data, (int)hc->body.len);
            http_emit(vm, reqv, "data", 1, &d);
        }
        if (!vm_stopped(vm)) http_emit(vm, reqv, "end", 0, NULL);
    }
}
/* ---------- client helpers ---------- */
static HttpCli *http_cli_find(VM *vm, Value creqv) {
    for (int i = 0; i < http_cli_count; i++) if (http_clis[i]) {
        if (http_clis[i]->creqv.t == V_OBJ && creqv.t == V_OBJ && http_clis[i]->creqv.u.o == creqv.u.o) return http_clis[i];
    }
    return NULL;
}
static HttpCli *http_cli_new(VM *vm, Value creqv, Value sockv) {
    if (http_cli_count >= 128) return NULL;
    HttpCli *c = xmalloc(sizeof(HttpCli)); memset(c, 0, sizeof(*c));
    buf_init(&c->buf); buf_init(&c->body);
    c->creqv = creqv; c->sockv = sockv; c->respv = v_undef();
    http_clis[http_cli_count++] = c; return c;
}
static void http_cli_emit_end(VM *vm, HttpCli *c) {
    if (!c || c->resp_ended) return;
    if (c->respv.t != V_OBJ) return;
    c->resp_ended = 1;
    Value respv = c->respv;
    if (c->body.len > 0) {
        Value d = http_buf_val(vm, c->body.data, (int)c->body.len);
        http_emit(vm, respv, "data", 1, &d);
    }
    if (!vm_stopped(vm)) {
        obj_set(respv.u.o, "complete", v_bool(1));
        obj_set(respv.u.o, "readable", v_bool(0));
        http_emit(vm, respv, "end", 0, NULL);
    }
}
static void http_cli_parse(VM *vm, HttpCli *c) {
    char *p = c->buf.data ? c->buf.data : "";
    size_t n = c->buf.len;
    char *hend = NULL;
    for (size_t i = 0; i + 3 < n; i++) if (p[i] == '\r' && p[i+1] == '\n' && p[i+2] == '\r' && p[i+3] == '\n') { hend = p + i; break; }
    if (!hend) return;
    size_t hlen = (size_t)(hend - p);
    int body_start = (int)hlen + 4;
    size_t le = 0; while (le < hlen && p[le] != '\n') le++;
    size_t llen = le; if (llen && p[llen-1] == '\r') llen--;
    /* HTTP/1.1 200 OK */
    size_t s1 = 0; while (s1 < llen && p[s1] != ' ') s1++;
    size_t s2 = s1 + 1; while (s2 < llen && p[s2] != ' ') s2++;
    char *ver = http_strndup_val(p, s1);
    char *code = http_strndup_val(p + (s1 < llen ? s1 + 1 : llen), s2 > s1 + 1 ? s2 - s1 - 1 : 0);
    char *msg = http_strndup_val(p + (s2 < llen ? s2 + 1 : llen), llen > s2 + 1 ? llen - s2 - 1 : 0);
    size_t hs = le + 1;
    Obj *raw = obj_new(OBJ_ARRAY);
    Value hdrs = http_parse_headers(vm, p + hs, hlen > hs ? hlen - hs : 0, raw);
    int cl = http_content_length_from(vm, hdrs);
    int chunked = http_is_chunked(vm, hdrs);
    c->hdr_parsed = 1; c->content_length = cl; c->chunked = chunked;
    Value respv = http_make_incoming(vm, 1);
    obj_set(respv.u.o, "statusCode", v_num(atoi(code)));
    obj_set(respv.u.o, "statusMessage", v_str(msg));
    obj_set(respv.u.o, "headers", hdrs);
    obj_set(respv.u.o, "rawHeaders", v_obj(raw));
    obj_set(respv.u.o, "socket", c->sockv);
    obj_set(respv.u.o, "connection", c->sockv);
    char *vp = ver; if (!strncmp(vp, "HTTP/", 5)) vp += 5;
    obj_set(respv.u.o, "httpVersion", v_str(vp));
    { int mj = 1, mn = 1; if (sscanf(vp, "%d.%d", &mj, &mn) == 2) { obj_set(respv.u.o, "httpVersionMajor", v_num(mj)); obj_set(respv.u.o, "httpVersionMinor", v_num(mn)); } }
    c->respv = respv; c->resp_emitted = 1;
    http_emit(vm, c->creqv, "response", 1, &respv);
    free(ver); free(code); free(msg);
    if (vm_stopped(vm)) return;
    size_t avail = n - (size_t)body_start;
    if (chunked) {
        int complete = 0; Buf dec; buf_init(&dec);
        if (http_decode_chunked(vm, p + body_start, avail, &dec, &complete) && complete) {
            buf_append_n(&c->body, dec.data, dec.len);
            free(dec.data);
            http_cli_emit_end(vm, c);
        } else free(dec.data);
    } else if (cl > 0) {
        size_t take = avail < (size_t)cl ? avail : (size_t)cl;
        if (take) buf_append_n(&c->body, p + body_start, take);
        c->got_len = (int)take;
        if (c->got_len >= cl) http_cli_emit_end(vm, c);
    } else if (c->sock_ended) http_cli_emit_end(vm, c);
}
static void http_cli_data(VM *vm, Value creqv, Value chunk) {
    HttpCli *c = http_cli_find(vm, creqv);
    if (!c || c->resp_ended) return;
    if (!c->hdr_parsed) {
        http_bytes(vm, chunk, &c->buf);
        http_cli_parse(vm, c);
        return;
    }
    if (c->chunked) {
        http_bytes(vm, chunk, &c->buf);
        size_t body_start = 0;
        for (size_t i = 0; i + 3 < c->buf.len; i++) if (c->buf.data[i] == '\r' && c->buf.data[i+1] == '\n' && c->buf.data[i+2] == '\r' && c->buf.data[i+3] == '\n') { body_start = i + 4; break; }
        int complete = 0; Buf dec; buf_init(&dec);
        if (http_decode_chunked(vm, c->buf.data + body_start, c->buf.len - body_start, &dec, &complete) && complete) {
            buf_append_n(&c->body, dec.data, dec.len);
            http_cli_emit_end(vm, c);
        }
        free(dec.data);
        return;
    }
    if (c->content_length > 0) {
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, chunk, &p, &n)) {
            Buf b; buf_init(&b); http_bytes(vm, chunk, &b); p = (unsigned char *)b.data; n = (int)b.len;
            int take = n; if (take > c->content_length - c->got_len) take = c->content_length - c->got_len;
            if (take > 0) buf_append_n(&c->body, (const char *)p, (size_t)take);
            c->got_len += take; free(b.data);
        } else {
            int take = n; if (take > c->content_length - c->got_len) take = c->content_length - c->got_len;
            if (take > 0) buf_append_n(&c->body, (const char *)p, (size_t)take);
            c->got_len += take; free(p);
        }
        if (c->got_len >= c->content_length) http_cli_emit_end(vm, c);
    } else {
        http_bytes(vm, chunk, &c->body);
    }
}
static void http_cli_sock_end(VM *vm, Value creqv) {
    HttpCli *c = http_cli_find(vm, creqv);
    if (!c) return;
    c->sock_ended = 1;
    if (!c->hdr_parsed) { http_cli_parse(vm, c); return; }
    if (c->chunked) {
        size_t body_start = 0;
        for (size_t i = 0; i + 3 < c->buf.len; i++) if (c->buf.data[i] == '\r' && c->buf.data[i+1] == '\n' && c->buf.data[i+2] == '\r' && c->buf.data[i+3] == '\n') { body_start = i + 4; break; }
        int complete = 0; Buf dec; buf_init(&dec);
        if (http_decode_chunked(vm, c->buf.data + body_start, c->buf.len - body_start, &dec, &complete)) buf_append_n(&c->body, dec.data, dec.len);
        free(dec.data); http_cli_emit_end(vm, c); return;
    }
    if (c->content_length <= 0) http_cli_emit_end(vm, c);
    else if (c->got_len >= c->content_length) http_cli_emit_end(vm, c);
}
/* ---------- object constructors ---------- */
static Obj *modhttp_server_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    const char *ms[] = {"listen","close","address","ref","unref","setTimeout",NULL};
    for (int i = 0; ms[i]; i++) modn_def(proto, ms[i], 12201);
    return proto;
}
static Obj *modhttp_req_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    const char *ms[] = {"setEncoding","pause","resume","destroy","pipe","read","setTimeout","_read","_destroy","_addHeaderLines","_addHeaderLine","_addHeaderLineDistinct","_dump",NULL};
    for (int i = 0; ms[i]; i++) modn_def(proto, ms[i], 12201);
    return proto;
}
static Obj *modhttp_res_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    const char *ms[] = {"writeHead","setHeader","getHeader","getHeaders","getHeaderNames","hasHeader","removeHeader",
        "write","end","flushHeaders","writeContinue","setTimeout","addTrailers",NULL};
    for (int i = 0; ms[i]; i++) modn_def(proto, ms[i], 12201);
    return proto;
}
static Obj *modhttp_creq_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    const char *ms[] = {"write","end","setHeader","getHeader","getHeaders","hasHeader","removeHeader","abort","destroy",
        "flushHeaders","setTimeout","setNoDelay","setSocketKeepAlive",NULL};
    for (int i = 0; ms[i]; i++) modn_def(proto, ms[i], 12201);
    return proto;
}
static Value http_make_server_obj(VM *vm, Value listener) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = modhttp_server_proto(vm);
    obj_set(o, "\001http_kind", v_str("server"));
    obj_set(o, "listening", v_bool(0));
    obj_set(o, "maxHeadersCount", v_num(2000));
    Value netm = mod_node_builtin_exports(vm, "net");
    Value nsrv = v_undef();
    if (netm.t == V_OBJ && netm.u.o) {
        Value cs = get_property(vm, netm, "createServer");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (value_is_callable_value(cs)) nsrv = call_value(vm, cs, netm, 0, NULL);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    if (nsrv.t != V_OBJ || !nsrv.u.o) { nsrv = v_obj(obj_new(OBJ_OBJECT)); }
    obj_set(o, "\001net_server", nsrv);
    Value ns_this = v_obj(o);
    Value onconn = http_task_fn(vm, "httpConn", 12230, ns_this);
    http_add_listener(vm, nsrv, "connection", onconn);
    Value onerr = http_task_fn(vm, "httpSrvErr", 12233, ns_this);
    http_add_listener(vm, nsrv, "error", onerr);
    if (value_is_callable_value(listener)) {
        Value a[2] = { v_str("request"), listener };
        modn_events_method(vm, v_obj(o), 2, a, 4001, "on");
    }
    return v_obj(o);
}
static Value http_make_creq(VM *vm, Value methodv, Value host, int port, Value pathv, Value headers, Value cb) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = modhttp_creq_proto(vm);
    obj_set(o, "\001http_kind", v_str("creq"));
    obj_set(o, "method", v_str("GET")); obj_set(o, "path", v_str("/"));
    obj_set(o, "host", v_str("localhost")); obj_set(o, "protocol", v_str("http:"));
    obj_set(o, "aborted", v_bool(0)); obj_set(o, "destroyed", v_bool(0));
    obj_set(o, "finished", v_bool(0)); obj_set(o, "headersSent", v_bool(0));
    obj_set(o, "reusedSocket", v_bool(0)); obj_set(o, "maxHeadersCount", v_num(2000));
    if (methodv.t == V_STR && methodv.u.s) obj_set(o, "method", methodv);
    if (host.t == V_STR && host.u.s) obj_set(o, "host", host);
    obj_set(o, "port", v_num(port));
    if (pathv.t == V_STR && pathv.u.s) obj_set(o, "path", pathv);
    Obj *hb = obj_new(OBJ_OBJECT); hb->proto = NULL; hb->proto_is_null_explicit = 1;
    obj_set(hb, "host", v_str("localhost"));
    char hostline[320];
    if (port != 80) snprintf(hostline, sizeof(hostline), "%s:%d", (host.t == V_STR && host.u.s) ? host.u.s : "localhost", port);
    else snprintf(hostline, sizeof(hostline), "%s", (host.t == V_STR && host.u.s) ? host.u.s : "localhost");
    obj_set(hb, "host", v_str(hostline));
    obj_set(o, "\001headers", v_obj(hb));
    obj_set(o, "\001body", v_obj(obj_new(OBJ_OBJECT)));
    if (headers.t == V_OBJ && headers.u.o) {
        Value keys = v_obj(obj_new(OBJ_ARRAY));
        (void)keys;
        for (Prop *pr = headers.u.o->props; pr; pr = pr->next) {
            if (!pr->key || pr->key[0] == '\001') continue;
            Value vv = get_property(vm, headers, pr->key);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            if (!strcasecmp(pr->key, "host")) obj_set(o, "host", vv);
            http_res_set_header_impl(vm, v_obj(o), v_str(pr->key), vv);
        }
        obj_set(o, "\001headers", v_obj(hb));
    }
    if (value_is_callable_value(cb)) {
        Value a[2] = { v_str("response"), cb };
        modn_events_method(vm, v_obj(o), 2, a, 4001, "once");
    }
    Value netm = mod_node_builtin_exports(vm, "net");
    Value sockv = v_undef();
    if (netm.t == V_OBJ && netm.u.o) {
        Value conn = get_property(vm, netm, "connect");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (value_is_callable_value(conn)) {
            Value argv2[2]; argv2[0] = v_num(port); argv2[1] = v_str((host.t == V_STR && host.u.s) ? host.u.s : "localhost");
            sockv = call_value(vm, conn, netm, 2, argv2);
        }
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    if (sockv.t != V_OBJ || !sockv.u.o) sockv = v_obj(obj_new(OBJ_OBJECT));
    obj_set(o, "socket", sockv);
    http_cli_new(vm, v_obj(o), sockv);
    Value ondata = http_task_fn(vm, "httpCliData", 12270, v_obj(o));
    http_add_listener(vm, sockv, "data", ondata);
    Value onend = http_task_fn(vm, "httpCliEnd", 12271, v_obj(o));
    http_add_listener(vm, sockv, "end", onend);
    Value onerr = http_task_fn(vm, "httpCliErr", 12272, v_obj(o));
    http_add_listener(vm, sockv, "error", onerr);
    return v_obj(o);
}
static void http_serialize_request(VM *vm, Value creqv) {
    Value sockv = get_property(vm, creqv, "socket");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (sockv.t != V_OBJ || !sockv.u.o) return;
    NetSock *ns = net_find(vm, sockv);
    if (!ns) return;
    char *method = value_to_cstring(vm, get_property(vm, creqv, "method"));
    char *path = value_to_cstring(vm, get_property(vm, creqv, "path"));
    char *host = value_to_cstring(vm, get_property(vm, creqv, "host"));
    Value portv = get_property(vm, creqv, "port");
    int port = portv.t == V_NUM ? (int)portv.u.n : 80;
    Value hv = get_property(vm, creqv, "\001headers");
    Value bodyv = get_property(vm, creqv, "\001body");
    Buf body; buf_init(&body);
    if (bodyv.t == V_OBJ) {
        Value bv = get_property(vm, bodyv, "\001data");
        if (bv.t == V_OBJ) { unsigned char *p = NULL; int n = 0; if (modb_get_ta_bytes(vm, bv, &p, &n)) { if (n > 0) buf_append_n(&body, (const char *)p, (size_t)n); free(p); } }
    }
    Buf out; buf_init(&out);
    char line[1024];
    snprintf(line, sizeof(line), "%s %s HTTP/1.1\r\n", method ? method : "GET", path ? path : "/");
    buf_append_n(&out, line, strlen(line));
    int has_host = 0, has_conn = 0, has_cl = 0, has_te = 0;
    if (hv.t == V_OBJ && hv.u.o) {
        for (Prop *p = hv.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001') continue;
            char *v = value_to_cstring(vm, p->val);
            if (v && !strcmp(p->key, "host")) has_host = 1;
            if (v && !strcmp(p->key, "connection")) has_conn = 1;
            if (v && !strcmp(p->key, "content-length")) has_cl = 1;
            if (v && !strcmp(p->key, "transfer-encoding")) has_te = 1;
            buf_append_n(&out, p->key, strlen(p->key)); buf_append_n(&out, ": ", 2);
            if (v) buf_append_n(&out, v, strlen(v)); buf_append_n(&out, "\r\n", 2);
            free(v);
        }
    }
    if (!has_host) {
        if (port != 80) snprintf(line, sizeof(line), "Host: %s:%d\r\n", host ? host : "localhost", port);
        else snprintf(line, sizeof(line), "Host: %s\r\n", host ? host : "localhost");
        buf_append_n(&out, line, strlen(line));
    }
    if (!has_conn) buf_append_n(&out, "Connection: close\r\n", 19);
    if (!has_cl && !has_te) {
        if (body.len > 0) {
            snprintf(line, sizeof(line), "Content-Length: %zu\r\n", body.len);
            buf_append_n(&out, line, strlen(line));
        } else {
            buf_append_n(&out, "Content-Length: 0\r\n", 19);
        }
    }
    buf_append_n(&out, "\r\n", 2);
    if (body.len > 0) buf_append_n(&out, body.data, body.len);
    if (ns->fd >= 0) buf_append_n(&ns->wbuf, out.data, out.len);
    obj_set(creqv.u.o, "headersSent", v_bool(1));
    free(method); free(path); free(host); free(body.data); free(out.data);
    net_sock_end(vm, sockv, ns, 0, NULL);
}
static Value http_parse_url_or_opts(VM *vm, int argc, Value *argv, char **method, char **host, int *port, char **path, Value *headers, Value *cb) {
    *method = xstrdup("GET"); *host = xstrdup("localhost"); *port = 80; *path = xstrdup("/");
    *headers = v_undef(); *cb = v_undef();
    for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) *cb = argv[i];
    int start = 0;
    if (argc > 0 && argv[0].t == V_STR && argv[0].u.s) {
        const char *u = argv[0].u.s;
        const char *p = u;
        if (!strncasecmp(p, "http://", 7)) p += 7;
        else if (!strncasecmp(p, "https://", 8)) p += 8;
        const char *slash = strchr(p, '/');
        const char *q = strchr(p, '?');
        const char *hend = slash ? slash : (q ? q : p + strlen(p));
        char hostbuf[256]; size_t hn = (size_t)(hend - p); if (hn >= sizeof(hostbuf)) hn = sizeof(hostbuf) - 1;
        memcpy(hostbuf, p, hn); hostbuf[hn] = 0;
        char *colon = strrchr(hostbuf, ':');
        if (colon && strchr(hostbuf, ']') != colon + 1) { *port = atoi(colon + 1); *colon = 0; }
        free(*host); *host = xstrdup(hostbuf[0] ? hostbuf : "localhost");
        free(*path);
        if (slash) *path = xstrdup(slash);
        else if (q) { char *pp = xmalloc(strlen(q) + 2); sprintf(pp, "/%s", q); *path = pp; }
        start = 1;
    }
    for (; start < argc; start++) {
        Value o = argv[start];
        if (o.t != V_OBJ || !o.u.o || value_is_callable_value(o)) continue;
        Value mv = get_property(vm, o, "method"); if (!vm_stopped(vm) && mv.t == V_STR && mv.u.s) { free(*method); *method = xstrdup(mv.u.s); }
        Value pv = get_property(vm, o, "port"); if (!vm_stopped(vm) && pv.t == V_NUM) *port = (int)pv.u.n;
        Value hv = get_property(vm, o, "hostname"); if (!vm_stopped(vm) && hv.t == V_STR && hv.u.s) { free(*host); *host = xstrdup(hv.u.s); }
        Value hh = get_property(vm, o, "host"); if (!vm_stopped(vm) && hh.t == V_STR && hh.u.s) {
            char *x = xstrdup(hh.u.s); char *c = strrchr(x, ':'); int pnum = *port;
            if (c && atoi(c + 1) > 0) { pnum = atoi(c + 1); *c = 0; }
            if (start == 0 || *port == 80) { free(*host); *host = xstrdup(x); *port = pnum; }
            free(x);
        }
        Value pth = get_property(vm, o, "path"); if (!vm_stopped(vm) && pth.t == V_STR && pth.u.s) { free(*path); *path = xstrdup(pth.u.s); }
        Value hd = get_property(vm, o, "headers"); if (!vm_stopped(vm) && hd.t == V_OBJ) *headers = hd;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return v_undef();
}
/* ---------- native dispatch ---------- */
static Value modhttp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    Value data = modx_fn_data(vm, fn);
    const char *nm = name ? name : "";
    if (mode >= 12230 && mode < 12231) { /* connection handler: data=http server, argv[0]=net socket */
        if (data.t != V_OBJ || !data.u.o || argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) return v_undef();
        Value sockv = argv[0];
        HttpConn *hc = http_conn_for(vm, data, sockv);
        if (!hc) return v_undef();
        Value ondata = http_task_fn(vm, "httpSrvData", 12240, data);
        http_add_listener(vm, sockv, "data", ondata);
        Value onend = http_task_fn(vm, "httpSrvEnd", 12241, data);
        http_add_listener(vm, sockv, "end", onend);
        Value onerr = http_task_fn(vm, "httpSrvSockErr", 12242, data);
        http_add_listener(vm, sockv, "error", onerr);
        http_emit(vm, data, "connection", 1, &sockv);
        return v_undef();
    }
    if (mode >= 12240 && mode < 12241) {
        if (data.t != V_OBJ || argc < 1) return v_undef();
        http_conn_data(vm, thisv, data, argv[0]);
        return v_undef();
    }
    if (mode >= 12241 && mode < 12242) {
        if (data.t != V_OBJ) return v_undef();
        http_conn_end(vm, thisv);
        return v_undef();
    }
    if (mode >= 12242 && mode < 12243) {
        if (data.t != V_OBJ || thisv.t != V_OBJ) return v_undef();
        if (argc > 0) http_emit(vm, data, "clientError", 2, (Value[]){ argv[0], thisv });
        return v_undef();
    }
    if (mode >= 12233 && mode < 12234) {
        if (data.t == V_OBJ && argc > 0) http_emit(vm, data, "error", 1, &argv[0]);
        return v_undef();
    }
    if (mode >= 12260 && mode < 12261) { /* deliver request body */
        if (data.t != V_OBJ || !data.u.o) return v_undef();
        Value hcv = get_property(vm, data, "\001http_conn");
        int idx = hcv.t == V_NUM ? (int)hcv.u.n : -1;
        if (idx < 0 || idx >= http_conn_count) return v_undef();
        HttpConn *hc = http_conns[idx];
        if (!hc || hc->reqv.t != V_OBJ || hc->delivered) return v_undef();
        hc->delivered = 1;
        if (hc->body.len > 0) {
            Value d = http_buf_val(vm, hc->body.data, (int)hc->body.len);
            http_emit(vm, hc->reqv, "data", 1, &d);
        }
        if (!vm_stopped(vm)) {
            obj_set(hc->reqv.u.o, "complete", v_bool(1));
            obj_set(hc->reqv.u.o, "readable", v_bool(0));
            http_emit(vm, hc->reqv, "end", 0, NULL);
        }
        return v_undef();
    }
    if (mode >= 12231 && mode < 12232) { /* net server listening -> http server */
        if (data.t == V_OBJ && data.u.o) {
            obj_set(data.u.o, "listening", v_bool(1));
            http_emit(vm, data, "listening", 0, NULL);
        }
        return v_undef();
    }
    if (mode >= 12232 && mode < 12233) { /* net server close -> http server */
        if (data.t == V_OBJ && data.u.o) {
            obj_set(data.u.o, "listening", v_bool(0));
            http_emit(vm, data, "close", 0, NULL);
        }
        return v_undef();
    }
    if (mode >= 12270 && mode < 12271) { /* client socket data */
        if (data.t == V_OBJ && argc > 0) http_cli_data(vm, data, argv[0]);
        return v_undef();
    }
    if (mode >= 12271 && mode < 12272) { /* client socket end */
        if (data.t == V_OBJ) http_cli_sock_end(vm, data);
        return v_undef();
    }
    if (mode >= 12272 && mode < 12273) { /* client socket error */
        if (data.t == V_OBJ && argc > 0) http_emit(vm, data, "error", 1, &argv[0]);
        return v_undef();
    }
    if (mode >= 12200 && mode < 12201) {
        if (!strcmp(nm, "createServer")) {
            Value listener = v_undef();
            if (argc > 0 && value_is_callable_value(argv[0])) listener = argv[0];
            else if (argc > 1 && value_is_callable_value(argv[1])) listener = argv[1];
            return http_make_server_obj(vm, listener);
        }
        if (!strcmp(nm, "request") || !strcmp(nm, "get")) {
            char *method = NULL, *host = NULL, *path = NULL; int port = 80;
            Value headers = v_undef(), cb = v_undef();
            http_parse_url_or_opts(vm, argc, argv, &method, &host, &port, &path, &headers, &cb);
            if (vm_stopped(vm)) { free(method); free(host); free(path); return v_undef(); }
            Value creq = http_make_creq(vm, v_str(method), v_str(host), port, v_str(path), headers, cb);
            free(method); free(host); free(path);
            if (!strcmp(nm, "get")) {
                Value em = get_property(vm, creq, "end");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                if (value_is_callable_value(em)) call_value(vm, em, creq, 0, NULL);
            }
            return creq;
        }
        if (!strcmp(nm, "Server")) return http_make_server_obj(vm, v_undef());
        if (!strcmp(nm, "IncomingMessage")) { return http_make_incoming(vm, 0); }
        if (!strcmp(nm, "ClientRequest")) return v_obj(obj_new(OBJ_OBJECT));
        return v_undef();
    }
    if (mode >= 12201 && mode < 12202) {
        Value kind = get_property(vm, thisv, "\001http_kind");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        const char *k = (kind.t == V_STR && kind.u.s) ? kind.u.s : "";
        if (!strcmp(k, "server")) {
            Value nsv = get_property(vm, thisv, "\001net_server");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            if (!strcmp(nm, "listen")) {
                Value lm = get_property(vm, nsv, "listen");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i]) && i == argc - 1) http_add_once(vm, thisv, "listening", argv[i]);
                Value listenCb = http_task_fn(vm, "httpListening", 12231, thisv);
                Value nargs[8]; int na = argc;
                for (int i = 0; i < na && i < 7; i++) nargs[i] = argv[i];
                nargs[na++] = listenCb;
                if (value_is_callable_value(lm)) call_value(vm, lm, nsv, na, nargs);
                return thisv;
            }
            if (!strcmp(nm, "close")) {
                Value cb = (argc > 0 && value_is_callable_value(argv[0])) ? argv[0] : v_undef();
                Value cm = get_property(vm, nsv, "close");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                if (value_is_callable_value(cb)) http_add_once(vm, thisv, "close", cb);
                Value closeCb = http_task_fn(vm, "httpSrvClosed", 12232, thisv);
                if (value_is_callable_value(cm)) call_value(vm, cm, nsv, 1, &closeCb);
                return thisv;
            }
            if (!strcmp(nm, "address")) {
                Value am = get_property(vm, nsv, "address");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                if (value_is_callable_value(am)) return call_value(vm, am, nsv, 0, NULL);
                return v_null();
            }
            return thisv;
        }
        if (!strcmp(k, "creq")) {
            if (!strcmp(nm, "write")) {
                Value bv = get_property(vm, thisv, "\001body");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                if (argc > 0 && bv.t == V_OBJ && bv.u.o) {
                    Buf b; buf_init(&b);
                    Value dv = get_property(vm, bv, "\001data");
                    if (dv.t == V_OBJ) { unsigned char *p = NULL; int n = 0; if (modb_get_ta_bytes(vm, dv, &p, &n)) { if (n > 0) buf_append_n(&b, (const char *)p, (size_t)n); free(p); } }
                    http_bytes(vm, argv[0], &b);
                    Value bufv = http_buf_val(vm, b.data ? b.data : "", (int)b.len);
                    obj_set(bv.u.o, "\001data", bufv); obj_set(bv.u.o, "\001len", v_num((double)b.len));
                    free(b.data);
                }
                for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) {
                    Value z = v_null(); call_value(vm, argv[i], v_undef(), 1, &z);
                }
                return v_bool(1);
            }
            if (!strcmp(nm, "end")) {
                if (argc > 0 && !value_is_callable_value(argv[0]) && argv[0].t != V_NULL && argv[0].t != V_UNDEF) {
                    Value wm = get_property(vm, thisv, "write");
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                    if (value_is_callable_value(wm)) call_value(vm, wm, thisv, 1, &argv[0]);
                }
                http_serialize_request(vm, thisv);
                obj_set(thisv.u.o, "finished", v_bool(1));
                http_emit(vm, thisv, "finish", 0, NULL);
                for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) call_value(vm, argv[i], v_undef(), 0, NULL);
                return thisv;
            }
            if (!strcmp(nm, "setHeader")) {
                if (argc >= 2) { http_res_set_header_impl(vm, thisv, argv[0], argv[1]); }
                return thisv;
            }
            if (!strcmp(nm, "getHeader")) {
                Value hv = get_property(vm, thisv, "\001headers");
                if (hv.t != V_OBJ) return v_undef();
                char *key = modn_arg(vm, argc, argv, 0); char *lc = http_lc_trim(key, strlen(key)); free(key);
                Value rv = get_property(vm, hv, lc); free(lc); return rv;
            }
            if (!strcmp(nm, "removeHeader")) {
                Value hv = get_property(vm, thisv, "\001headers");
                if (hv.t == V_OBJ && hv.u.o) {
                    char *key = modn_arg(vm, argc, argv, 0); char *lc = http_lc_trim(key, strlen(key)); free(key);
                    Prop **pp = &hv.u.o->props;
                    while (*pp) { if ((*pp)->key && !strcmp((*pp)->key, lc)) { *pp = (*pp)->next; break; } pp = &(*pp)->next; }
                    free(lc);
                }
                return thisv;
            }
            if (!strcmp(nm, "abort") || !strcmp(nm, "destroy")) {
                obj_set(thisv.u.o, "aborted", v_bool(1)); obj_set(thisv.u.o, "destroyed", v_bool(1));
                Value sockv = get_property(vm, thisv, "socket");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                if (sockv.t == V_OBJ && sockv.u.o) {
                    Value dm = get_property(vm, sockv, "destroy");
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                    if (value_is_callable_value(dm)) call_value(vm, dm, sockv, 0, NULL);
                }
                return thisv;
            }
            if (!strcmp(nm, "setTimeout") || !strcmp(nm, "flushHeaders") || !strcmp(nm, "setNoDelay") || !strcmp(nm, "setSocketKeepAlive")) return thisv;
            return thisv;
        }
        if (!strcmp(k, "res")) {
            if (!strcmp(nm, "writeHead")) {
                if (argc > 0 && argv[0].t == V_NUM) {
                    obj_set(thisv.u.o, "statusCode", argv[0]);
                    if (argc > 1 && argv[1].t == V_STR) obj_set(thisv.u.o, "statusMessage", argv[1]);
                    for (int i = 1; i < argc; i++) {
                        if (argv[i].t == V_OBJ && argv[i].u.o) {
                            for (Prop *p = argv[i].u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') {
                                Value vv = get_property(vm, argv[i], p->key);
                                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
                                http_res_set_header_impl(vm, thisv, v_str(p->key), vv);
                            }
                        }
                    }
                }
                return thisv;
            }
            if (!strcmp(nm, "setHeader")) { if (argc >= 2) http_res_set_header_impl(vm, thisv, argv[0], argv[1]); return thisv; }
            if (!strcmp(nm, "getHeader")) {
                Value hv = http_res_get_headers(vm, thisv); if (hv.t != V_OBJ) return v_undef();
                char *key = modn_arg(vm, argc, argv, 0); char *lc = http_lc_trim(key, strlen(key)); free(key);
                Value rv = get_property(vm, hv, lc); free(lc); return rv;
            }
            if (!strcmp(nm, "hasHeader")) {
                Value hv = http_res_get_headers(vm, thisv); if (hv.t != V_OBJ) return v_bool(0);
                char *key = modn_arg(vm, argc, argv, 0); char *lc = http_lc_trim(key, strlen(key)); free(key);
                Value rv = get_property(vm, hv, lc); free(lc); return v_bool(rv.t != V_UNDEF);
            }
            if (!strcmp(nm, "removeHeader")) {
                Value hv = http_res_get_headers(vm, thisv);
                if (hv.t == V_OBJ && hv.u.o) {
                    char *key = modn_arg(vm, argc, argv, 0); char *lc = http_lc_trim(key, strlen(key)); free(key);
                    Prop **pp = &hv.u.o->props;
                    while (*pp) { if ((*pp)->key && !strcmp((*pp)->key, lc)) { *pp = (*pp)->next; break; } pp = &(*pp)->next; }
                    free(lc);
                }
                return thisv;
            }
            if (!strcmp(nm, "getHeaders")) return http_res_get_headers(vm, thisv);
            if (!strcmp(nm, "getHeaderNames")) {
                Value hv = http_res_get_headers(vm, thisv); Obj *a = obj_new(OBJ_ARRAY);
                if (hv.t == V_OBJ && hv.u.o) for (Prop *p = hv.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') array_push_raw(a, v_str(p->key));
                return v_obj(a);
            }
            if (!strcmp(nm, "write")) {
                if (argc > 0) {
                    Value bv = get_property(vm, thisv, "\001body");
                    if (bv.t == V_OBJ && bv.u.o) {
                        Buf b; buf_init(&b);
                        Value dv = get_property(vm, bv, "\001data");
                        if (dv.t == V_OBJ) { unsigned char *p = NULL; int n = 0; if (modb_get_ta_bytes(vm, dv, &p, &n)) { if (n > 0) buf_append_n(&b, (const char *)p, (size_t)n); free(p); } }
                        http_bytes(vm, argv[0], &b);
                        Value bufv = http_buf_val(vm, b.data ? b.data : "", (int)b.len);
                        obj_set(bv.u.o, "\001data", bufv); obj_set(bv.u.o, "\001len", v_num((double)b.len));
                        free(b.data);
                    }
                }
                for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) { Value z = v_null(); call_value(vm, argv[i], v_undef(), 1, &z); }
                return v_bool(1);
            }
            if (!strcmp(nm, "end")) {
                if (argc > 0 && !value_is_callable_value(argv[0]) && argv[0].t != V_NULL && argv[0].t != V_UNDEF) {
                    Value wm = get_property(vm, thisv, "write");
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                    if (value_is_callable_value(wm)) call_value(vm, wm, thisv, 1, &argv[0]);
                }
                if (!get_property(vm, thisv, "headersSent").t || 1) { }
                http_send_response(vm, thisv);
                obj_set(thisv.u.o, "finished", v_bool(1));
                obj_set(thisv.u.o, "writableEnded", v_bool(1));
                obj_set(thisv.u.o, "writableFinished", v_bool(1));
                http_emit(vm, thisv, "finish", 0, NULL);
                for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) call_value(vm, argv[i], v_undef(), 0, NULL);
                return thisv;
            }
            if (!strcmp(nm, "flushHeaders")) { http_send_response(vm, thisv); return thisv; }
            return thisv;
        }
        if (!strcmp(k, "req")) {
            if (!strcmp(nm, "setEncoding") || !strcmp(nm, "pause") || !strcmp(nm, "resume") || !strcmp(nm, "destroy") || !strcmp(nm, "read") || !strcmp(nm, "pipe")) return thisv;
            if (!strcmp(nm, "setTimeout") || !strcmp(nm, "_read") || !strcmp(nm, "_destroy") || !strcmp(nm, "_addHeaderLines") || !strcmp(nm, "_addHeaderLine") || !strcmp(nm, "_addHeaderLineDistinct") || !strcmp(nm, "_dump")) return mhe_native(vm, thisv, argc, argv, 14507, nm, fn);
            return thisv;
        }
        return v_undef();
    }
    return v_undef();
}
static Obj *modhttp_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    modn_def(m, "createServer", 12200);
    modn_def(m, "request", 12200);
    modn_def(m, "get", 12200);
    modn_def(m, "Server", 12200);
    modn_def(m, "IncomingMessage", 12200);
    modn_def(m, "ClientRequest", 12200);
    Obj *meth = obj_new(OBJ_ARRAY);
    static const char *ms[] = {"GET","HEAD","POST","PUT","DELETE","OPTIONS","PATCH","TRACE","CONNECT",NULL};
    for (int i = 0; ms[i]; i++) array_push_raw(meth, v_str(ms[i]));
    obj_set(m, "METHODS", v_obj(meth));
    obj_set(m, "STATUS_CODES", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(m, "globalAgent", v_obj(obj_new(OBJ_OBJECT)));
    return mhe_augment_http(vm, m);
}
